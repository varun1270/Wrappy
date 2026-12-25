import SwiftUI
import AppKit
import CoreImage.CIFilterBuiltins
import Security
import Darwin

struct AndroidDevice: Identifiable, Equatable {
    let serial: String
    let state: String
    let detail: String
    var id: String { serial }
    var ready: Bool { state == "device" }
}
struct MDNSService {
    let name: String
    let type: String
    let address: String
    var host: String? {
        guard let colon = address.lastIndex(of: ":") else { return nil }
        return String(address[..<colon])
    }
}
enum PairingPhase: Hashable {
    case idle, waiting, pairing, pairRetry, connecting, connectRetry, connected
}
func parseDevices(_ text: String) -> [AndroidDevice] {
    text.components(separatedBy: .newlines).compactMap { line in
        let fields = line.split(whereSeparator: { $0.isWhitespace }).map(String.init)
        guard fields.count >= 2, fields[0] != "List", fields[0] != "*" else { return nil }
        return AndroidDevice(serial: fields[0], state: fields[1],
                             detail: fields.dropFirst(2).joined(separator: " "))
    }
}
func parseServices(_ text: String) -> [MDNSService] {
    text.components(separatedBy: .newlines).compactMap { line in
        let fields = line.split(whereSeparator: { $0.isWhitespace }).map(String.init)
        guard fields.count >= 3, fields[1].hasPrefix("_adb-tls-") else { return nil }
        return MDNSService(name: fields[0], type: fields[1], address: fields[2])
    }
}
func randomHex(_ count: Int) -> String? {
    var bytes = [UInt8](repeating: 0, count: count)
    guard SecRandomCopyBytes(kSecRandomDefault, bytes.count, &bytes) == errSecSuccess else { return nil }
    return bytes.map { String(format: "%02x", $0) }.joined()
}
func makeQRCode(_ value: String) -> NSImage? {
    let filter = CIFilter.qrCodeGenerator()
    filter.message = Data(value.utf8)
    filter.correctionLevel = "M"
    guard let image = filter.outputImage else { return nil }
    let transformed = image.transformed(by: CGAffineTransform(scaleX: 8, y: 8))
    guard let cg = CIContext().createCGImage(transformed, from: transformed.extent) else { return nil }
    return NSImage(cgImage: cg, size: NSSize(width: 240, height: 240))
}

final class ConnectModel: ObservableObject {
    @Published var devices: [AndroidDevice] = []
    @Published var qr: NSImage?
    @Published var status = "Looking for your phones…"
    @Published var detail = "Connect by USB or pair over Wi-Fi."
    @Published var busy = false
    @Published var showPairing = false
    @Published var error: String?
    @Published var bootArt: NSImage?
    @Published var opening = false
    @Published var phase: PairingPhase = .idle
    @Published var reconnecting = false
    private var name = ""
    private var password = ""
    private var pairingHost: String?
    private var pairStarted = false
    private var inFlight = false
    private var generation = 0
    private var operation = Cancellation()
    private var pairingStartedAt = Date()
    private var bootLoading = false
    private var bootSerial: String?
    private var lastReadySerial: String?
    private var lastMDNSName: String?
    private var reconnectInFlight = false
    private var lastReconnectAt = Date.distantPast
    private var timer: Timer?
    private let queue = DispatchQueue(label: "com.wrappy.connect.worker")
    private let adb: String?

    init() {
        let env = ProcessInfo.processInfo.environment
        let home = FileManager.default.homeDirectoryForCurrentUser.path
        let candidates = [env["ADB"], "\(home)/Library/Android/sdk/platform-tools/adb",
                          "/opt/homebrew/bin/adb", "/usr/local/bin/adb", "/usr/bin/adb"]
        adb = candidates.compactMap { $0 }.first { FileManager.default.isExecutableFile(atPath: $0) }
        if adb == nil { error = "Android platform tools were not found. Install adb, then reopen Wrappy Connect." }
        timer = Timer.scheduledTimer(withTimeInterval: 1.5, repeats: true) { [weak self] _ in self?.poll() }
        poll()
    }
    deinit { timer?.invalidate() }

    func startPairing() {
        guard adb != nil, let suffix = randomHex(8), let secret = randomHex(16) else {
            error = "Could not create a secure pairing code. Please try again."; return
        }
        operation.cancel(); operation = Cancellation()
        generation += 1; name = "wrappy-\(suffix)"; password = secret
        pairingStartedAt = Date()
        pairingHost = nil; pairStarted = false; busy = false
        reconnecting = false
        let value = "WIFI:T:ADB;S:\(name);P:\(password);;"
        qr = makeQRCode(value)
        guard qr != nil else {
            error = "Could not create the QR code. Please try again."
            return
        }
        error = nil; showPairing = true
        phase = .waiting
        status = "Scan to connect"; detail = "Waiting for your phone…"
        poll()
    }
    func cancelPairing() {
        operation.cancel(); operation = Cancellation()
        generation += 1; showPairing = false; name = ""; password = ""
        pairingHost = nil; pairStarted = false; busy = false
        phase = .idle
        status = "Your phones"; detail = "Connect by USB or pair over Wi-Fi."
    }
    func poll() {
        guard let adb, !inFlight else { return }
        inFlight = true
        let current = generation
        let wantsPair = showPairing
        let wantsReconnect = reconnecting && !showPairing
        let previousService = lastMDNSName
        let pairingName = name
        let pairedHost = pairingHost
        queue.async { [weak self] in
            let result = run(adb, ["devices", "-l"], timeout: 6)
            let services = wantsPair || wantsReconnect ? run(adb, ["mdns", "services"], timeout: 6) : nil
            let found = parseDevices(result.output)
            let discovered = parseServices(services?.output ?? "")
            DispatchQueue.main.async {
                guard let self else { return }
                self.inFlight = false
                self.devices = found
                self.loadBootArtIfAvailable(found)
                if self.lastReadySerial == nil {
                    if let serial = found.first(where: { $0.ready })?.serial {
                        self.remember(serial)
                    }
                }
                if let remembered = self.lastReadySerial {
                    self.reconnecting = !found.contains(where: { $0.ready && $0.serial == remembered })
                }
                if result.timedOut {
                    self.status = "ADB is taking too long"
                    self.detail = "Check Android platform tools. Wrappy will keep trying."
                } else if result.code != 0 {
                    self.status = "Can’t check phones"
                    self.detail = "Check Android platform tools. Wrappy will keep trying."
                }
                else if !self.showPairing {
                    if !self.opening {
                        self.status = self.reconnecting ? "Looking for your phone…"
                            : found.isEmpty ? "Ready to connect" : "Your phones"
                    }
                }
                if !self.showPairing, self.reconnecting, let previousService,
                   let service = discovered.first(where: {
                       $0.type == "_adb-tls-connect._tcp" && $0.name == previousService
                   }) {
                    self.reconnect(service.address, generation: current)
                }
                if current != self.generation || !self.showPairing || self.phase == .connected { return }
                if !self.pairStarted && Date().timeIntervalSince(self.pairingStartedAt) > 25 {
                    self.detail = "Still waiting? Check the same Wi-Fi, then scan a new code."
                } else if self.pairStarted && self.pairingHost != nil && !self.busy
                            && Date().timeIntervalSince(self.pairingStartedAt) > 25 {
                    self.detail = "Paired, but the phone isn’t discoverable. Check Wi-Fi and try a new code."
                }
                if !self.pairStarted, let service = discovered.first(where: {
                    $0.type == "_adb-tls-pairing._tcp" && $0.name == pairingName
                }) {
                    self.pairStarted = true
                    self.pairingHost = service.host
                    self.pair(service.address, generation: current)
                } else if self.pairStarted, !self.busy, let host = pairedHost,
                          let service = discovered.first(where: {
                              $0.type == "_adb-tls-connect._tcp" && $0.host == host
                          }) {
                    self.connect(service.address, serviceName: service.name, generation: current)
                }
            }
        }
    }
    private func pair(_ address: String, generation current: Int) {
        guard let adb else { return }
        busy = true; phase = .pairing
        status = "Pairing securely…"; detail = "Keep Wireless debugging open on your phone."
        let code = password
        let token = operation
        queue.async { [weak self] in
            let result = run(adb, ["pair", address], input: code + "\n", timeout: 20, cancellation: token)
            DispatchQueue.main.async {
                guard let self, self.generation == current else { return }
                self.busy = false
                guard !result.timedOut, result.code == 0,
                      result.output.localizedCaseInsensitiveContains("successfully paired") else {
                    self.pairStarted = true; self.pairingHost = nil
                    self.phase = .pairRetry
                    self.error = "Pairing didn’t finish. Keep both devices on the same Wi-Fi, then scan a new code."
                    self.status = "Try pairing again"; return
                }
                self.status = "Paired! Finding your phone…"
                self.phase = .connecting
                self.detail = "This can take a few seconds."
                self.pairingStartedAt = Date()
                self.poll()
            }
        }
    }
    private func connect(_ address: String, serviceName: String, generation current: Int) {
        guard let adb else { return }
        busy = true; phase = .connecting
        status = "Connecting…"; detail = "Almost ready."
        let token = operation
        queue.async { [weak self] in
            let result = run(adb, ["connect", address], timeout: 12, cancellation: token)
            let deviceResult = run(adb, ["devices", "-l"], timeout: 6)
            DispatchQueue.main.async {
                guard let self, self.generation == current else { return }
                self.busy = false
                self.devices = parseDevices(deviceResult.output)
                if !result.timedOut && result.code == 0 && (result.output.contains("connected to") || result.output.contains("already connected")) {
                    guard let device = self.devices.first(where: {
                        $0.ready && ($0.serial == address || $0.serial == serviceName ||
                                     $0.serial == serviceName + "._adb-tls-connect._tcp")
                    }) else {
                        self.phase = .connectRetry
                        self.status = "Paired, waiting for your phone"
                        self.detail = "Android is finishing the connection. Retrying automatically."
                        return
                    }
                    self.phase = .connected; self.status = "Your phone is connected"
                    self.detail = "Opening it in Wrappy…"
                    self.lastReadySerial = device.serial; self.lastMDNSName = serviceName
                    self.reconnecting = false
                    DispatchQueue.main.asyncAfter(deadline: .now() + 1.8) { [weak self] in
                        guard let self, self.generation == current, self.phase == .connected else { return }
                        self.showPairing = false
                        self.phase = .idle
                        self.open(device)
                    }
                } else {
                    self.phase = .connectRetry
                    self.status = "Paired, waiting for connection"
                    self.detail = "Check Wi-Fi and keep Wireless debugging on. Retrying automatically."
                }
            }
        }
    }
    private func reconnect(_ address: String, generation current: Int) {
        guard let adb, !reconnectInFlight,
              Date().timeIntervalSince(lastReconnectAt) > 5 else { return }
        reconnectInFlight = true; lastReconnectAt = Date()
        let token = operation
        queue.async { [weak self] in
            let result = run(adb, ["connect", address], timeout: 10, cancellation: token)
            let deviceResult = run(adb, ["devices", "-l"], timeout: 6)
            let found = parseDevices(deviceResult.output)
            DispatchQueue.main.async {
                guard let self else { return }
                self.reconnectInFlight = false
                if self.generation == current {
                    if result.code == 0 && found.contains(where: { $0.serial == address && $0.ready }) {
                        self.lastReadySerial = address
                    }
                    self.poll()
                }
            }
        }
    }
    private func remember(_ serial: String) {
        if let suffix = serial.range(of: "._adb-tls-connect._tcp") {
            lastMDNSName = String(serial[..<suffix.lowerBound])
        } else if serial != lastReadySerial {
            lastMDNSName = nil
        }
        lastReadySerial = serial
    }
    func open(_ device: AndroidDevice) {
        guard device.ready else { error = "Unlock your phone and approve the debugging request, then try again."; return }
        if device.serial != lastReadySerial { remember(device.serial) }
        reconnecting = false
        let env = ProcessInfo.processInfo.environment
        let app = env["WRAPPY_APP_PATH"] ?? "/Applications/Wrappy.app"
        let exe = app + "/Contents/MacOS/wrappy"
        guard FileManager.default.isExecutableFile(atPath: exe) else {
            error = "Wrappy.app was not found in Applications. Install it there and try again."; return
        }
        let process = Process(); process.executableURL = URL(fileURLWithPath: exe)
        process.arguments = ["--phone-3d", "--serial=\(device.serial)"]
        var environment = env
        environment["ADB"] = adb
        environment["WRAPPY_SERVER_PATH"] = app + "/Contents/Resources/wrappy-server"
        environment["WRAPPY_ICON_DIR"] = app + "/Contents/Resources"
        process.environment = environment
        do {
            try process.run(); status = "Opening your phone…"; opening = true
            DispatchQueue.main.asyncAfter(deadline: .now() + 3) { [weak self] in
                self?.opening = false
            }
        }
        catch { self.error = "Could not open Wrappy: \(error.localizedDescription)" }
    }
    private func loadBootArtIfAvailable(_ devices: [AndroidDevice]) {
        guard let adb, !bootLoading,
              let phone = devices.first(where: { $0.ready && $0.detail.contains("model:V2059") }),
              bootSerial != phone.serial else { return }
        bootLoading = true
        bootSerial = phone.serial
        queue.async { [weak self] in
            // Only read the known image entry, never the archive's other files.
            let result = run(adb, ["-s", phone.serial, "exec-out", "unzip", "-p",
                                   "/system/media/bootanimation.zip", "part0/1080-2340.jpg"], timeout: 8)
            let data = result.bytes
            DispatchQueue.main.async {
                guard let self else { return }
                self.bootLoading = false
                if result.code == 0 && data.count <= 2_000_000 {
                    self.bootArt = NSImage(data: data)
                }
            }
        }
    }
}
struct CommandResult {
    let code: Int32
    let output: String
    let timedOut: Bool
    var bytes: Data = Data()
}
final class Cancellation {
    private let lock = NSLock()
    private var process: Process?
    private var cancelled = false
    func attach(_ process: Process) {
        lock.lock(); defer { lock.unlock() }
        self.process = process
        if cancelled && process.isRunning { process.terminate() }
    }
    func cancel() {
        lock.lock(); defer { lock.unlock() }
        cancelled = true
        if let process, process.isRunning { process.terminate() }
    }
}
func run(_ executable: String, _ arguments: [String], input: String? = nil,
         timeout: Double, cancellation: Cancellation? = nil) -> CommandResult {
    let process = Process(); process.executableURL = URL(fileURLWithPath: executable); process.arguments = arguments
    // An unlinked private file avoids a stalled pipe if the adb daemon inherits
    // an output descriptor while it starts in the background.
    var path = Array((NSTemporaryDirectory() + "wrappy-adb-XXXXXX").utf8CString)
    let fd = mkstemp(&path)
    guard fd >= 0 else { return CommandResult(code: -1, output: "", timedOut: false) }
    _ = unlink(path)
    let output = FileHandle(fileDescriptor: fd, closeOnDealloc: true)
    process.standardOutput = output; process.standardError = output
    let inputPipe = Pipe(); process.standardInput = inputPipe
    do { try process.run() } catch { return CommandResult(code: -1, output: "", timedOut: false) }
    cancellation?.attach(process)
    if let input { try? inputPipe.fileHandleForWriting.write(contentsOf: Data(input.utf8)) }
    try? inputPipe.fileHandleForWriting.close()
    let done = DispatchSemaphore(value: 0)
    let lock = NSLock(); var expired = false
    DispatchQueue.global().asyncAfter(deadline: .now() + timeout) {
        lock.lock(); defer { lock.unlock() }
        if process.isRunning { expired = true; process.terminate() }
    }
    DispatchQueue.global().async { process.waitUntilExit(); done.signal() }
    done.wait()
    try? output.seek(toOffset: 0)
    let data = output.readDataToEndOfFile()
    lock.lock(); let timedOut = expired; lock.unlock()
    return CommandResult(code: process.terminationStatus,
                         output: String(data: data, encoding: .utf8) ?? "",
                         timedOut: timedOut, bytes: data)
}

#if !WRAPPY_CONNECT_TEST
private let pageInk = Color(red: 0.037, green: 0.045, blue: 0.075)
private let panelLine = Color.white.opacity(0.13)
private let dimText = Color(red: 0.66, green: 0.70, blue: 0.79)
private let violet = Color(red: 0.57, green: 0.50, blue: 1)
private let cyan = Color(red: 0.48, green: 0.81, blue: 0.98)

struct ConnectView: View {
    @StateObject private var model = ConnectModel()
    @AppStorage("previewPhone") private var previewPhone = "Auto"
    @Environment(\.accessibilityReduceMotion) private var reduceMotion
    @Namespace private var tabSelection
    @State private var previewingMotion = false
    @State private var previewPhase: PairingPhase = .waiting
    @State private var previewGeneration = 0
    private let brands = ["Auto", "vivo", "Samsung", "Google Pixel", "Xiaomi", "OPPO", "Nothing"]

    var body: some View {
        ZStack {
            Color(red: 0.025, green: 0.031, blue: 0.056)
            ambient
            VStack(alignment: .leading, spacing: 0) {
                header
                HStack(alignment: .top, spacing: 18) {
                    preview
                        .frame(width: 328, height: 445)
                    VStack(alignment: .leading, spacing: 14) {
                        if model.showPairing {
                            pairing.transition(.asymmetric(
                                insertion: .opacity.combined(with: .offset(x: 45)),
                                removal: .opacity.combined(with: .offset(x: -25))))
                        } else {
                            home.transition(.asymmetric(
                                insertion: .opacity.combined(with: .offset(x: -35)),
                                removal: .opacity.combined(with: .offset(x: 25))))
                        }
                    }
                    .animation(reduceMotion ? nil : .spring(response: 0.65, dampingFraction: 0.82), value: model.showPairing)
                    .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
                }
                .padding(.top, 22)
                HStack(spacing: 7) {
                    Image(systemName: "lock.shield.fill").foregroundStyle(cyan.opacity(0.85))
                    Text("Android wireless debugging  ·  paired with your approval")
                    Spacer()
                    Text("WRAPPY CONNECT").tracking(1.2).fontWeight(.semibold)
                }
                .font(.system(size: 10)).foregroundStyle(dimText.opacity(0.8))
                .padding(.top, 17)
            }
            .padding(.horizontal, 28).padding(.top, 24).padding(.bottom, 22)
        }
        .frame(width: 900, height: 590)
        .preferredColorScheme(.dark)
        .onChange(of: model.phase) { _ in
            if previewingMotion { stopMotionPreview() }
        }
        .onChange(of: model.showPairing) { open in
            if !open { stopMotionPreview() }
        }
        .alert("Connection help", isPresented: Binding(get: { model.error != nil }, set: { if !$0 { model.error = nil } })) {
            Button("OK") { model.error = nil }
        } message: { Text(model.error ?? "") }
    }
    private var visiblePhase: PairingPhase { previewingMotion ? previewPhase : model.phase }
    private var pairingTitle: String {
        if previewingMotion { return "Connection animation" }
        switch model.phase {
        case .idle, .waiting: return "Scan to connect."
        case .pairing: return "Pairing your phone."
        case .connecting: return "Connecting your phone."
        case .pairRetry, .connectRetry: return "Let’s try again."
        case .connected: return "You’re connected."
        }
    }
    private func stopMotionPreview() {
        previewGeneration += 1
        previewingMotion = false
    }
    private func playMotionPreview() {
        previewGeneration += 1
        let generation = previewGeneration
        previewingMotion = true
        previewPhase = .waiting
        let stages: [(Double, PairingPhase)] = [(1.2, .pairing), (2.8, .connecting), (4.5, .connected)]
        for (delay, stage) in stages {
            DispatchQueue.main.asyncAfter(deadline: .now() + delay) {
                guard previewingMotion, previewGeneration == generation else { return }
                previewPhase = stage
            }
        }
        DispatchQueue.main.asyncAfter(deadline: .now() + 6.2) {
            guard previewingMotion, previewGeneration == generation else { return }
            stopMotionPreview()
        }
    }
    private var ambient: some View {
        GeometryReader { geo in
            Circle().fill(violet.opacity(0.16)).frame(width: 420).blur(radius: 90)
                .offset(x: -140, y: -160)
            Circle().fill(Color.blue.opacity(0.15)).frame(width: 380).blur(radius: 95)
                .offset(x: geo.size.width - 240, y: 300)
        }.allowsHitTesting(false)
    }
    private var header: some View {
        HStack(alignment: .center, spacing: 11) {
            ZStack {
                RoundedRectangle(cornerRadius: 11).fill(LinearGradient(colors: [violet, Color.blue], startPoint: .topLeading, endPoint: .bottomTrailing))
                Image(systemName: "arrow.up.right.and.arrow.down.left").font(.system(size: 13, weight: .bold)).foregroundStyle(.white)
            }.frame(width: 35, height: 35)
            VStack(alignment: .leading, spacing: 1) {
                Text("WRAPPY").font(.system(size: 10, weight: .bold, design: .rounded)).tracking(2.1).foregroundStyle(.white.opacity(0.95))
                Text("PHONE CONNECTION").font(.system(size: 9, weight: .medium)).tracking(1).foregroundStyle(dimText)
            }
            Spacer()
            HStack(spacing: 3) {
                navigationTab("Devices", selected: !model.showPairing) {
                    if model.showPairing { model.cancelPairing() }
                }
                navigationTab("QR pairing", selected: model.showPairing) {
                    if !model.showPairing { model.startPairing() }
                }
            }
            .padding(3).background(.white.opacity(0.055)).clipShape(Capsule())
            .overlay(Capsule().strokeBorder(.white.opacity(0.07)))
            .padding(.trailing, 6)
            HStack(spacing: 7) {
                Circle().fill(Color(red: 0.43, green: 0.90, blue: 0.70)).frame(width: 5, height: 5)
                Text("PRIVATE CONNECTION").font(.system(size: 9, weight: .semibold)).tracking(1.1)
            }.foregroundStyle(dimText).padding(.horizontal, 12).padding(.vertical, 8)
                .background(.white.opacity(0.055)).clipShape(Capsule()).overlay(Capsule().strokeBorder(.white.opacity(0.08)))
        }
    }
    private func navigationTab(_ title: String, selected: Bool,
                               action: @escaping () -> Void) -> some View {
        Button {
            withAnimation(reduceMotion ? nil : .spring(response: 0.48, dampingFraction: 0.76)) {
                action()
            }
        } label: {
            Text(title).font(.system(size: 10, weight: .semibold))
                .foregroundStyle(selected ? .white : dimText)
                .padding(.horizontal, 13).padding(.vertical, 8)
                .background {
                    if selected {
                        Capsule().fill(LinearGradient(colors: [violet.opacity(0.8), Color.blue.opacity(0.65)],
                                                      startPoint: .leading, endPoint: .trailing))
                            .matchedGeometryEffect(id: "tab", in: tabSelection)
                    }
                }
                .contentShape(Capsule())
        }.buttonStyle(.plain)
    }
    private var preview: some View {
        ZStack(alignment: .topLeading) {
            glass(corner: 24)
            VStack(alignment: .leading, spacing: 0) {
                HStack {
                    Text("YOUR PHONE").font(.system(size: 9, weight: .bold)).tracking(1.5).foregroundStyle(dimText)
                    Spacer()
                    Menu {
                        ForEach(brands, id: \.self) { brand in
                            Button(brand) { withAnimation(.easeInOut(duration: 0.3)) { previewPhone = brand } }
                        }
                    } label: {
                        HStack(spacing: 5) {
                            Text(previewPhone == "Auto" ? "Choose phone" : previewPhone)
                            Image(systemName: "chevron.down").font(.system(size: 8, weight: .bold))
                        }.font(.system(size: 10, weight: .medium)).foregroundStyle(.white.opacity(0.85))
                            .padding(.horizontal, 10).padding(.vertical, 7)
                            .background(.white.opacity(0.08)).clipShape(Capsule())
                    }.menuStyle(.borderlessButton).fixedSize()
                }
                PhonePreview(brand: displayBrand,
                             connecting: model.busy || model.opening || model.reconnecting || visiblePhase == .pairing
                                || visiblePhase == .connecting || visiblePhase == .connected,
                             bootArt: displayBrand == "vivo" ? model.bootArt : nil,
                             pairing: model.showPairing, phase: visiblePhase,
                             reduceMotion: reduceMotion, paused: reduceMotion)
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                HStack(alignment: .center, spacing: 9) {
                    Image(systemName: model.showPairing ? "dot.radiowaves.left.and.right" : "sparkles")
                        .font(.system(size: 12)).foregroundStyle(cyan)
                    VStack(alignment: .leading, spacing: 2) {
                        Text(model.reconnecting ? "Finding your phone again"
                             : (model.busy || model.opening || visiblePhase == .pairing
                              || visiblePhase == .connecting || visiblePhase == .connected)
                             ? "Making the connection" : "A little closer to your phone")
                            .font(.system(size: 11, weight: .semibold)).foregroundStyle(.white.opacity(0.9))
                        Text(model.bootArt != nil && displayBrand == "vivo"
                             ? "Real boot image · your phone won’t restart"
                             : "Illustrated preview · your phone won’t restart")
                            .font(.system(size: 9)).foregroundStyle(dimText)
                    }
                    Spacer(minLength: 0)
                }
            }.padding(18)
        }
    }
    private var displayBrand: String {
        if previewPhone != "Auto" { return previewPhone }
        let detail = model.devices.first?.detail.lowercased() ?? ""
        if detail.contains("v2059") || detail.contains("vivo") { return "vivo" }
        if detail.contains("pixel") { return "Google Pixel" }
        if detail.contains("samsung") { return "Samsung" }
        return "Android"
    }
    private var home: some View {
        VStack(alignment: .leading, spacing: 13) {
            HStack {
                VStack(alignment: .leading, spacing: 5) {
                    Text("A better view of your phone.").font(.system(size: 23, weight: .semibold, design: .rounded)).foregroundStyle(.white)
                    Text("Connect once, then pick up right where you left off.")
                        .font(.system(size: 11)).foregroundStyle(dimText)
                }
                Spacer()
            }.padding(.bottom, 3)
            HStack(spacing: 8) {
                Circle().fill(model.devices.contains(where: { $0.ready }) ? Color.green : violet).frame(width: 6, height: 6)
                Text(model.status).font(.system(size: 11, weight: .semibold)).foregroundStyle(.white.opacity(0.84))
                Spacer()
                Text("ADB").font(.system(size: 9, weight: .bold)).tracking(1.2).foregroundStyle(dimText)
            }.padding(.horizontal, 15).padding(.vertical, 13)
                .background(.white.opacity(0.055)).clipShape(RoundedRectangle(cornerRadius: 13))
                .overlay(RoundedRectangle(cornerRadius: 13).strokeBorder(panelLine))
            ScrollView {
                VStack(spacing: 8) {
                    if model.devices.isEmpty {
                        HStack(spacing: 12) {
                            Image(systemName: "iphone.radiowaves.left.and.right").font(.system(size: 18)).foregroundStyle(cyan)
                            VStack(alignment: .leading, spacing: 3) {
                                Text("No phone connected yet").font(.system(size: 12, weight: .semibold)).foregroundStyle(.white)
                                Text("Pair over Wi-Fi or connect a USB cable.").font(.system(size: 10)).foregroundStyle(dimText)
                            }
                            Spacer()
                        }.padding(15)
                    } else {
                        ForEach(model.devices) { device in deviceRow(device) }
                    }
                }
            }.frame(maxHeight: 120)
                .background(.white.opacity(0.045)).clipShape(RoundedRectangle(cornerRadius: 16))
                .overlay(RoundedRectangle(cornerRadius: 16).strokeBorder(panelLine))
            Button(action: {
                withAnimation(reduceMotion ? nil : .spring(response: 0.65, dampingFraction: 0.82)) {
                    model.startPairing()
                }
            }) {
                HStack(spacing: 12) {
                    Image(systemName: "qrcode.viewfinder").font(.system(size: 19)).frame(width: 38, height: 38)
                        .background(.white.opacity(0.16)).clipShape(RoundedRectangle(cornerRadius: 12))
                    VStack(alignment: .leading, spacing: 3) {
                        Text("Connect with QR").font(.system(size: 13, weight: .bold))
                        Text("Pair an Android phone over Wi-Fi").font(.system(size: 10)).opacity(0.8)
                    }
                    Spacer()
                    Image(systemName: "arrow.right").font(.system(size: 13, weight: .semibold))
                }.foregroundStyle(.white).padding(13)
                    .background(LinearGradient(colors: [Color(red: 0.38, green: 0.32, blue: 0.90), Color(red: 0.31, green: 0.48, blue: 0.94)], startPoint: .leading, endPoint: .trailing))
                    .clipShape(RoundedRectangle(cornerRadius: 16))
                    .overlay(RoundedRectangle(cornerRadius: 16).strokeBorder(.white.opacity(0.24)))
            }.buttonStyle(PressableGlass())
            HStack(alignment: .top, spacing: 8) {
                Image(systemName: "cable.connector").foregroundStyle(cyan.opacity(0.9))
                Text("Using USB? Enable USB debugging and approve this Mac on your phone.")
                    .font(.system(size: 10)).foregroundStyle(dimText).fixedSize(horizontal: false, vertical: true)
            }.padding(.horizontal, 2)
        }
    }
    private func deviceRow(_ device: AndroidDevice) -> some View {
        HStack(spacing: 12) {
            Image(systemName: "iphone").font(.system(size: 18)).foregroundStyle(cyan)
                .frame(width: 38, height: 38).background(.white.opacity(0.08)).clipShape(RoundedRectangle(cornerRadius: 11))
            VStack(alignment: .leading, spacing: 3) {
                Text(deviceName(device)).font(.system(size: 12, weight: .semibold)).foregroundStyle(.white)
                Text(device.ready ? "Ready to open" : "Unlock and allow debugging").font(.system(size: 10)).foregroundStyle(dimText)
            }
            Spacer()
            Button("Open") { model.open(device) }.buttonStyle(.borderedProminent).tint(violet).disabled(!device.ready)
        }.padding(12)
    }
    private var pairing: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack {
                VStack(alignment: .leading, spacing: 5) {
                    Text(pairingTitle)
                        .font(.system(size: 23, weight: .semibold, design: .rounded)).foregroundStyle(.white)
                    Text(previewingMotion ? "Preview only · no phone is connecting" : model.detail)
                        .font(.system(size: 11)).foregroundStyle(dimText).lineLimit(2)
                }
                Spacer()
                if model.busy { ProgressView().controlSize(.small).tint(cyan) }
            }.frame(height: 48, alignment: .top)
            ConnectionProgress(phase: visiblePhase)
            HStack(alignment: .center, spacing: 18) {
                VStack(spacing: 9) {
                    if let image = model.qr {
                        AnimatedQRCode(image: image, phase: visiblePhase,
                                       reduceMotion: reduceMotion)
                            .id(visiblePhase)
                    } else { ProgressView().frame(width: 248, height: 248) }
                    Button("New code") { model.startPairing() }.buttonStyle(.link).foregroundStyle(cyan).font(.system(size: 10, weight: .medium))
                }
                PairingInstructions().frame(width: 200, height: 160, alignment: .leading)
            }
            .padding(15).background(.white.opacity(0.045)).clipShape(RoundedRectangle(cornerRadius: 19))
            .overlay(RoundedRectangle(cornerRadius: 19).strokeBorder(panelLine))
            HStack {
                Button(action: {
                    withAnimation(reduceMotion ? nil : .spring(response: 0.65, dampingFraction: 0.82)) {
                        model.cancelPairing()
                    }
                }) {
                    Label("Back", systemImage: "arrow.left").font(.system(size: 11, weight: .semibold))
                        .padding(.horizontal, 14).padding(.vertical, 9).background(.white.opacity(0.08)).clipShape(Capsule())
                }.buttonStyle(.plain)
                Spacer()
                Button(previewingMotion ? "Playing preview…" : "Preview animation") {
                    playMotionPreview()
                }.buttonStyle(.link).font(.system(size: 10, weight: .medium))
                    .foregroundStyle(cyan).disabled(previewingMotion || model.busy)
            }
        }
    }
    private func deviceName(_ device: AndroidDevice) -> String {
        if let value = device.detail.split(separator: " ").first(where: { $0.hasPrefix("model:") }) {
            return String(value.dropFirst(6)).replacingOccurrences(of: "_", with: " ")
        }
        return "Android phone"
    }
}

// Render these static instructions in their own AppKit view, independent of
// the rapidly updating QR and phone layers.
struct PairingInstructions: NSViewRepresentable {
    func makeNSView(context: Context) -> InstructionsView {
        let view = InstructionsView()
        view.wantsLayer = true
        return view
    }
    func updateNSView(_ view: InstructionsView, context: Context) { view.needsDisplay = true }
}

final class InstructionsView: NSView {
    override var isFlipped: Bool { true }
    override var intrinsicContentSize: NSSize { NSSize(width: 200, height: 160) }
    private let rows = [
        ("01", "Same Wi-Fi", "Connect your Mac and phone to the same network."),
        ("02", "Wireless debugging", "Turn it on in Developer options on your phone."),
        ("03", "Scan this code", "Tap Wireless debugging, then Pair device with QR code."),
    ]
    override func draw(_ dirtyRect: NSRect) {
        super.draw(dirtyRect)
        let labelColor = NSColor(calibratedRed: 0.48, green: 0.81, blue: 0.98, alpha: 1)
        let captionColor = NSColor(calibratedRed: 0.66, green: 0.70, blue: 0.79, alpha: 1)
        let numberFont = NSFont.monospacedDigitSystemFont(ofSize: 9, weight: .bold)
        let titleFont = NSFont.systemFont(ofSize: 11, weight: .semibold)
        let bodyFont = NSFont.systemFont(ofSize: 10)
        for (index, row) in rows.enumerated() {
            let y = CGFloat(index) * 53
            NSColor(calibratedRed: 0.48, green: 0.81, blue: 0.98, alpha: 0.10).setFill()
            NSBezierPath(ovalIn: NSRect(x: 0, y: y, width: 24, height: 24)).fill()
            let number = NSAttributedString(string: row.0, attributes: [.font: numberFont, .foregroundColor: labelColor])
            let numberSize = number.size()
            number.draw(at: NSPoint(x: (24 - numberSize.width) / 2, y: y + (24 - numberSize.height) / 2))
            NSAttributedString(string: row.1, attributes: [.font: titleFont, .foregroundColor: NSColor.white.withAlphaComponent(0.95)])
                .draw(at: NSPoint(x: 34, y: y))
            NSAttributedString(string: row.2, attributes: [.font: bodyFont, .foregroundColor: captionColor])
                .draw(with: NSRect(x: 34, y: y + 17, width: max(0, bounds.width - 34), height: 32),
                      options: [.usesLineFragmentOrigin, .usesFontLeading])
        }
    }
    override func isAccessibilityElement() -> Bool { true }
    override func accessibilityLabel() -> String? {
        "Connect both devices to the same Wi-Fi. Turn on Wireless debugging in Developer options. Tap Wireless debugging, then Pair device with QR code."
    }
}

struct PressableGlass: ButtonStyle {
    func makeBody(configuration: Configuration) -> some View {
        HoveringGlass(configuration: configuration)
    }
    private struct HoveringGlass: View {
        let configuration: ButtonStyle.Configuration
        @State private var hovered = false
        var body: some View {
            configuration.label
                .scaleEffect(configuration.isPressed ? 0.965 : hovered ? 1.012 : 1)
                .brightness(configuration.isPressed ? 0.10 : hovered ? 0.045 : 0)
                .shadow(color: violet.opacity(hovered ? 0.34 : 0.10), radius: hovered ? 18 : 6, y: 7)
                .animation(.spring(response: 0.30, dampingFraction: 0.68), value: configuration.isPressed)
                .animation(.easeOut(duration: 0.22), value: hovered)
                .onHover { hovered = $0 }
        }
    }
}

struct ConnectionProgress: View {
    let phase: PairingPhase
    private var current: Int {
        switch phase {
        case .idle, .waiting: return 0
        case .pairing, .pairRetry: return 1
        case .connecting, .connectRetry: return 2
        case .connected: return 3
        }
    }
    var body: some View {
        HStack(spacing: 4) {
            progressItem("SCAN", index: 0)
            progressLine(1)
            progressItem("PAIR", index: 1)
            progressLine(2)
            progressItem("CONNECT", index: 2)
        }
        .animation(.easeInOut(duration: 0.45), value: phase)
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("Connection step: \(phase == .pairRetry || phase == .connectRetry ? "retrying" : ["scan", "pair", "connect", "connected"][current])")
    }
    private func progressItem(_ title: String, index: Int) -> some View {
        HStack(spacing: 5) {
            ZStack {
                Circle().fill(index <= current ? cyan.opacity(0.18) : .white.opacity(0.07)).frame(width: 17, height: 17)
                if index < current {
                    Image(systemName: "checkmark").font(.system(size: 8, weight: .bold)).foregroundStyle(cyan)
                } else {
                    Circle().fill(index == current ? cyan : dimText.opacity(0.6)).frame(width: 5, height: 5)
                }
            }
            Text(title).font(.system(size: 8, weight: .bold)).tracking(0.8)
                .foregroundStyle(index <= current ? .white.opacity(0.87) : dimText.opacity(0.55))
        }
    }
    private func progressLine(_ index: Int) -> some View {
        Capsule().fill(index <= current ? cyan.opacity(0.6) : .white.opacity(0.12))
            .frame(maxWidth: .infinity).frame(height: 1)
    }
}

struct AnimatedQRCode: View {
    let image: NSImage
    let phase: PairingPhase
    let reduceMotion: Bool
    @State private var appeared = false
    var body: some View {
        ZStack {
            TimelineView(.animation(minimumInterval: 1.0 / 60.0, paused: reduceMotion)) { context in
                let t = reduceMotion ? 0 : context.date.timeIntervalSinceReferenceDate
                let glow = 0.24 + 0.16 * (1 + sin(t * 2)) / 2
                RoundedRectangle(cornerRadius: 21).fill(cyan.opacity(glow)).blur(radius: 18).padding(2)
            }
            .frame(width: 258, height: 258)
            // Keep the code itself out of the animation timeline so its pixels
            // remain fixed and do not need to be redrawn on every frame.
            Image(nsImage: image).interpolation(.none).resizable().frame(width: 200, height: 200)
                .padding(24).background(.white).clipShape(RoundedRectangle(cornerRadius: 17))
            TimelineView(.animation(minimumInterval: 1.0 / 60.0, paused: reduceMotion)) { context in
                let t = reduceMotion ? 0 : context.date.timeIntervalSinceReferenceDate
                RoundedRectangle(cornerRadius: 20)
                    .stroke(AngularGradient(gradient: Gradient(colors: [.clear, cyan, violet, .clear]),
                                            center: .center,
                                            angle: .degrees(reduceMotion ? 0 : t * 45)),
                            style: StrokeStyle(lineWidth: 2.5, lineCap: .round))
                    .frame(width: 258, height: 258)
            }
            .frame(width: 258, height: 258)
        }
        .scaleEffect(appeared ? 1 : 0.65)
        .rotation3DEffect(.degrees(appeared ? 0 : -28), axis: (x: 0, y: 1, z: 0))
        .opacity(appeared ? 1 : 0)
        .onAppear {
            if reduceMotion { appeared = true }
            else { withAnimation(.spring(response: 0.85, dampingFraction: 0.72)) { appeared = true } }
        }
        .accessibilityLabel("QR code for Android wireless debugging pairing")
    }
}

private func glass(corner: CGFloat) -> some View {
    RoundedRectangle(cornerRadius: corner)
        .fill(LinearGradient(colors: [.white.opacity(0.12), .white.opacity(0.035)], startPoint: .topLeading, endPoint: .bottomTrailing))
        .overlay(RoundedRectangle(cornerRadius: corner).strokeBorder(LinearGradient(colors: [.white.opacity(0.23), .white.opacity(0.035)], startPoint: .topLeading, endPoint: .bottomTrailing)))
        .shadow(color: .black.opacity(0.2), radius: 18, y: 10)
}

struct PhonePreview: View {
    let brand: String
    let connecting: Bool
    let bootArt: NSImage?
    let pairing: Bool
    let phase: PairingPhase
    let reduceMotion: Bool
    let paused: Bool
    @State private var assembled = false
    @State private var celebrate = false
    var body: some View {
        TimelineView(.animation(minimumInterval: 1.0 / 60.0, paused: paused)) { context in
            let t = reduceMotion ? 0 : context.date.timeIntervalSinceReferenceDate
            let orbitAngle = t.truncatingRemainder(dividingBy: 12) / 12 * 360
            ZStack {
                Circle().fill(violet.opacity(0.24 + 0.08 * sin(t * 1.4))).frame(width: 165).blur(radius: 45)
                Circle().stroke(.white.opacity(0.09), lineWidth: 1).frame(width: 244)
                Circle().trim(from: 0.05, to: 0.46)
                    .stroke(AngularGradient(colors: [.clear, cyan.opacity(0.9), violet.opacity(0.2)], center: .center), style: StrokeStyle(lineWidth: 1.6, lineCap: .round))
                    .frame(width: 244).rotationEffect(.degrees(orbitAngle))
                Circle().trim(from: 0.62, to: 0.78)
                    .stroke(AngularGradient(colors: [.clear, violet.opacity(0.95), .clear], center: .center), style: StrokeStyle(lineWidth: 2, lineCap: .round))
                    .frame(width: 214).rotationEffect(.degrees(-orbitAngle * 0.7))
                phone
                    .rotation3DEffect(.degrees(10 + 15 * sin(t * 0.7)), axis: (x: 0.1, y: 1, z: 0))
                    .rotationEffect(.degrees(-3 + 3 * sin(t * 0.52)))
                    .offset(y: reduceMotion ? 0 : CGFloat(8 * sin(t * 0.95)))
                Circle().fill(cyan).frame(width: 4, height: 4).shadow(color: cyan, radius: 8)
                    .offset(x: 122).rotationEffect(.degrees(orbitAngle))
                if phase == .connected {
                    ForEach(0..<10, id: \.self) { index in
                        let angle = Double(index) * .pi / 5
                        Circle().fill(index.isMultiple(of: 2) ? cyan : violet)
                            .frame(width: index.isMultiple(of: 2) ? 5 : 3)
                            .shadow(color: cyan.opacity(0.8), radius: 7)
                            .offset(x: celebrate ? CGFloat(cos(angle) * 140) : 0,
                                    y: celebrate ? CGFloat(sin(angle) * 140) : 0)
                            .opacity(celebrate ? 0 : 1)
                    }
                }
            }
            .accessibilityElement(children: .ignore)
            .accessibilityLabel("Illustrated \(brand) phone. \(connecting ? "Connecting." : "Ready to pair.")")
        }
        .onAppear { animateAssembly() }
        .onChange(of: pairing) { _ in animateAssembly() }
        .onChange(of: connecting) { active in if active { animateAssembly() } }
        .onChange(of: phase) { value in
            if value == .pairing || value == .connected { animateAssembly() }
            if value == .connected && !reduceMotion {
                celebrate = false
                withAnimation(.easeOut(duration: 1.3)) { celebrate = true }
            } else { celebrate = false }
        }
    }
    private func animateAssembly() {
        if reduceMotion { assembled = true; return }
        assembled = false
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.06) {
            withAnimation(.spring(response: 1.15, dampingFraction: 0.72)) { assembled = true }
        }
    }
    private var phone: some View {
        ZStack {
            RoundedRectangle(cornerRadius: 31).fill(LinearGradient(colors: [.white.opacity(0.5), .white.opacity(0.12), .white.opacity(0.3)], startPoint: .topLeading, endPoint: .bottomTrailing))
                .offset(x: assembled ? 0 : -62, y: assembled ? 0 : 24).opacity(assembled ? 1 : 0.2)
            RoundedRectangle(cornerRadius: 28).fill(Color(red: 0.025, green: 0.03, blue: 0.06)).padding(3)
                .offset(x: assembled ? 0 : 55, y: assembled ? 0 : -20).opacity(assembled ? 1 : 0.1)
            RoundedRectangle(cornerRadius: 25).fill(LinearGradient(colors: [Color(red: 0.11, green: 0.12, blue: 0.23), Color(red: 0.035, green: 0.045, blue: 0.095), Color(red: 0.10, green: 0.09, blue: 0.19)], startPoint: .topLeading, endPoint: .bottomTrailing)).padding(6)
                .scaleEffect(assembled ? 1 : 0.7).opacity(assembled ? 1 : 0)
            if connecting, let bootArt {
                Image(nsImage: bootArt).resizable().scaledToFill()
                    .frame(width: 125, height: 260).clipShape(RoundedRectangle(cornerRadius: 25))
            } else {
                Ellipse().fill(violet.opacity(0.26)).frame(width: 100, height: 180).blur(radius: 38).offset(y: 52)
                VStack(spacing: 12) {
                Spacer()
                Text(connecting ? brand.uppercased() : "W")
                    .font(.system(size: connecting ? 17 : 39, weight: connecting ? .semibold : .ultraLight, design: .rounded))
                    .tracking(connecting ? 1.5 : 0).foregroundStyle(.white.opacity(0.9))
                    .minimumScaleFactor(0.6).lineLimit(1).padding(.horizontal, 10)
                Text(connecting ? "CONNECTING" : (pairing ? "READY TO PAIR" : "YOUR PHONE"))
                    .font(.system(size: 7, weight: .semibold)).tracking(2).foregroundStyle(.white.opacity(0.6))
                Spacer()
                Capsule().fill(.white.opacity(0.45)).frame(width: 42, height: 3).padding(.bottom, 14)
                }
            }
            Circle().fill(.black.opacity(0.8)).frame(width: 7, height: 7).frame(maxHeight: .infinity, alignment: .top).padding(.top, 12)
            RoundedRectangle(cornerRadius: 24).strokeBorder(LinearGradient(colors: [.white.opacity(0.22), .clear, .white.opacity(0.05)], startPoint: .topLeading, endPoint: .bottomTrailing), lineWidth: 1).padding(6)
        }.frame(width: 137, height: 272).shadow(color: .black.opacity(0.55), radius: 20, x: 8, y: 18)
    }
}
@main
struct WrappyConnectApp: App {
    var body: some Scene {
        WindowGroup { ConnectView() }.windowResizability(.contentSize)
    }
}
#endif
