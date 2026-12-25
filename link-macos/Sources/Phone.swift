import AppKit
import Combine
import Foundation
import Network
import os

struct PhoneNotification: Identifiable {
    struct Action: Identifiable {
        let id: Int
        let title: String
        let reply: Bool
    }
    let id: String
    let package, app, title, text: String
    let time: Date
    let call: Bool
    let actions: [Action]

    init?(_ json: JSON) {
        guard let key = json["key"] as? String else { return nil }
        id = key
        package = json["package"] as? String ?? ""
        app = json["app"] as? String ?? ""
        title = json["title"] as? String ?? ""
        text = json["text"] as? String ?? ""
        time = Date(timeIntervalSince1970: (json["time"] as? Double ?? 0) / 1000)
        call = json["call"] as? Bool ?? false
        actions = (json["actions"] as? [JSON] ?? []).compactMap {
            guard let index = $0["index"] as? Int, let title = $0["title"] as? String, !title.isEmpty
            else { return nil }
            return Action(id: index, title: title, reply: $0["reply"] as? Bool ?? false)
        }
    }
}

struct TransferState: Identifiable {
    let id = UUID()
    let name: String
    let sending: Bool
    var progress = 0.0
    var error: String?
    var file: URL?
    var place: String? // the folder where it is now
    var done = false
}

/// A paired phone. Everything is on the main queue.
final class Phone: ObservableObject, Identifiable {
    struct Saved: Codable {
        let fingerprint: String
        var name: String
        var address: String?
        var displayText: String?
        var hotspot: String? // its name
        var camera: CameraSettings?
    }

    @Published private(set) var saved: Saved
    @Published private(set) var connected = false
    @Published private(set) var status: JSON = [:]
    @Published private(set) var notifications: [PhoneNotification] = []
    @Published private(set) var transfers: [TransferState] = []
    @Published private(set) var mirroring = false
    @Published private(set) var waitingForConsent = false
    @Published private(set) var extending = false // it is a display of this Mac
    @Published private(set) var internet = Hotspot.State.off // of the phone, used by this Mac
    @Published var torch = false

    var id: String { saved.fingerprint }
    var battery: Int? { (status["battery"] as? Int).flatMap { $0 >= 0 ? $0 : nil } }
    var charging: Bool { status["charging"] as? Bool ?? false }
    var wifiRssi: Int? { status["wifiRssi"] as? Int }
    var ringing: Bool { status["ringing"] as? Bool ?? false }
    var media: JSON { status["media"] as? JSON ?? [:] }
    var hasPen: Bool { status["pen"] as? Bool ?? false }
    var hasCamera: Bool { status["camera"] as? Bool ?? false }
    var hasHotspot: Bool { status["hotspot"] != nil }
    func can(_ what: String) -> Bool { (status["can"] as? JSON)?[what] as? Bool ?? false }

    // events for the application
    var onChange: () -> Void = {}
    var onNotification: (PhoneNotification, Bool) -> Void = { _, _ in }
    var onNotificationRemoved: (String) -> Void = { _ in }
    var onClipboard: (String) -> Void = { _ in }
    var onLink: (URL) -> Void = { _ in }
    var onRing: () -> Void = {}
    var onControl: (JSON) -> Void = { _ in }
    var onMessage: (String) -> Void = { _ in }
    var onReceived: (URL) -> Void = { _ in }

    let camera: PhoneCamera
    let presence = PhonePresence()
    private var cameraChanges: AnyCancellable?
    private let identity: MacIdentity
    private var main: Connection?
    private var connecting = false
    private var endpoint: NWEndpoint?
    private var lastMessage = Date()
    private var requests: [Int: (JSON) -> Void] = [:]
    private var lastRequest = 0
    private var mirror: Mirror?
    private var display: Display?
    private var monitor: Monitor?
    private var displayRequest: UUID? // until the phone is ready
    private var openingDisplay = false
    private var displayShown = false
    private var displayPaused = false
    private var displayLost: Date?
    private var penRefused = false // said only once
    private var consentRequest: UUID?
    private var queued: [() -> Void] = [] // transfers
    private let hotspot: Hotspot
    private let bluetooth: Bluetooth
    private let folder: URL
    private var hotspotAddress: String? // of the phone, while this Mac uses its hotspot

    var downloads = FileManager.default.urls(for: .downloadsDirectory, in: .userDomainMask)[0]
        .appendingPathComponent("Wrappy")

    init(_ saved: Saved, identity: MacIdentity, folder: URL, hotspot: Hotspot = Hotspot(),
         bluetooth: Bluetooth = Bluetooth(), camera: PhoneCamera.System = .standard) {
        self.saved = saved
        self.identity = identity
        self.folder = folder
        self.hotspot = hotspot
        self.bluetooth = bluetooth
        self.camera = PhoneCamera(saved.camera ?? .init(), phone: saved.fingerprint, identity: identity, system: camera)
        self.camera.send = { [weak self] in self?.send($0) }
        self.camera.place = { [weak self] in
            guard let self, self.connected, let endpoint = self.endpoint else { return nil }
            return (endpoint, self.displayPort)
        }
        self.camera.onLightOff = { [weak self] in if self?.torch == true { self?.torch = false } }
        self.camera.onMessage = { [weak self] in self?.onMessage($0) }
        self.camera.onSettings = { [weak self] in
            self?.saved.camera = $0
            self?.onChange()
        }
        cameraChanges = self.camera.objectWillChange.sink { [weak self] in self?.objectWillChange.send() }
        presence.requestNearby = { [weak self] enabled in self?.send(["type": "watch-nearby", "on": enabled]) }
    }

    // MARK: Connection

    /// Try these addresses, until one of them is this phone.
    func connect(_ endpoints: [NWEndpoint]) {
        guard !connected, !connecting else { return }
        var candidates = endpoints
        if let address = saved.address, let known = parseAddress(address) { candidates.insert(known, at: 0) }
        if let hotspotAddress, let known = parseAddress(hotspotAddress) { candidates.insert(known, at: 0) }
        connecting = true
        func next() {
            guard !candidates.isEmpty else {
                connecting = false
                return
            }
            let candidate = candidates.removeFirst()
            let connection = Connection(to: candidate, identity: identity, expecting: id, queue: .main)
            connection.start { error in
                if error != nil { return next() }
                self.opened(connection, candidate)
            }
        }
        next()
    }

    private func opened(_ connection: Connection, _ endpoint: NWEndpoint) {
        connecting = false
        main = connection
        self.endpoint = endpoint
        // the address to use when the phone is not advertised on this network
        if let address = connection.address, address != hotspotAddress { saved.address = address }
        lastMessage = Date()
        connection.send(["open": "main"])
        connection.send(["type": "ping"])
        receive(connection)
    }

    private func receive(_ connection: Connection) {
        connection.readLine { message in
            guard connection === self.main else { return }
            guard let message else { return self.disconnect() }
            self.lastMessage = Date()
            if !self.connected {
                self.connected = true // only now: it could have been refused after the handshake
                self.onChange()
                // the phone may still wait for a display which was stopped meanwhile
                if !self.extending {
                    self.send(["type": "display-stop"])
                } else if !self.displayPaused {
                    self.resumeDisplay()
                }
                self.camera.phoneConnected()
            }
            self.handle(message)
            self.receive(connection)
        }
    }

    func disconnect() {
        main?.close()
        main = nil
        presence.reset()
        mirror?.stop()
        requests.values.forEach { $0(["error": "The phone is not connected"]) }
        requests = [:]
        waitingForConsent = false
        consentRequest = nil
        notifications = []
        if connected {
            connected = false
            onChange()
        }
    }

    /// To be called regularly.
    func keepAlive() {
        guard main != nil else { return }
        if Date().timeIntervalSince(lastMessage) > 40 {
            disconnect()
        } else {
            send(["type": "ping"])
        }
    }

    func send(_ message: JSON) {
        main?.send(message)
    }

    func watchPresence(motion: Bool, nearby: Bool) {
        if presence.followsMotion != motion {
            presence.follow(motion)
            send(["type": "watch-pose", "on": motion])
        }
        if presence.tracksNearby != nearby {
            presence.track(nearby)
        }
    }

    func request(_ what: String, _ values: JSON = [:], _ handler: @escaping (JSON) -> Void) {
        guard connected else { return handler(["error": "The phone is not connected"]) }
        lastRequest += 1
        requests[lastRequest] = handler
        var message = values
        message["type"] = "request"
        message["what"] = what
        message["id"] = lastRequest
        send(message)
    }

    private func handle(_ message: JSON) {
        switch message["type"] as? String {
        case "hello":
            if let name = message["name"] as? String { saved.name = String(name.prefix(60)) }
            onChange()
        case "status":
            status = message
            presence.receiveWiFi(message)
        case "phone-signal":
            presence.receiveWiFi(message)
        case "phone-pose":
            presence.receivePose(message)
        case "phone-nearby":
            presence.receiveBeacon(message["service"] as? String)
        case "notification":
            guard let notification = PhoneNotification(message) else { return }
            let known = notifications.first { $0.id == notification.id }
            notifications.removeAll { $0.id == notification.id }
            notifications.insert(notification, at: 0)
            let changed = known.map { $0.text != notification.text || $0.title != notification.title } ?? true
            if changed { onNotification(notification, message["old"] as? Bool ?? false) }
        case "notification-removed":
            guard let key = message["key"] as? String else { return }
            notifications.removeAll { $0.id == key }
            onNotificationRemoved(key)
        case "clipboard":
            if let text = message["text"] as? String { onClipboard(text) }
        case "url":
            if let text = message["url"] as? String, let url = URL(string: text),
               ["http", "https"].contains(url.scheme?.lowercased()) { onLink(url) }
        case "offer":
            if let id = message["id"] as? Int {
                receive(["id": id], name: message["name"] as? String ?? "File")
            }
        case "answer":
            if let id = message["id"] as? Int { requests.removeValue(forKey: id)?(message) }
        case "mirror-ready":
            waitingForConsent = false
            consentRequest = nil
            openWindow()
        case "display-ready":
            guard extending else { return send(["type": "display-stop"]) }
            displayRequest = nil
            if display == nil { displayLost = nil }
            openDisplay()
        case "display-end":
            endDisplay(nil)
        case "camera-ready", "camera-end":
            camera.handle(message["type"] as! String)
        case "message":
            waitingForConsent = false
            consentRequest = nil
            if let text = message["text"] as? String { onMessage(text) }
        case "ring":
            onRing()
        case "mac-volume", "mac-mute", "mac-display-off":
            onControl(message)
        default:
            break // of a newer version
        }
    }

    // MARK: Features

    func list(_ what: String, _ values: JSON = [:], _ handler: @escaping (Result<[JSON], Error>) -> Void) {
        request(what, values) { answer in
            if let error = answer["error"] as? String { return handler(.failure(LinkError(error))) }
            handler(.success(answer["list"] as? [JSON] ?? []))
        }
    }

    func image(_ what: String, _ values: JSON, _ handler: @escaping (NSImage?) -> Void) {
        request(what, values) { answer in
            handler((answer["data"] as? String).flatMap { Data(base64Encoded: $0) }.flatMap { NSImage(data: $0) })
        }
    }

    func act(_ key: String, _ index: Int, reply: String? = nil) {
        var message: JSON = ["type": "notification-act", "key": key, "index": index]
        if let reply { message["reply"] = reply }
        send(message)
    }

    func dismiss(_ key: String) {
        send(["type": "notification-dismiss", "key": key])
        notifications.removeAll { $0.id == key }
    }

    // MARK: Screen

    func showScreen() {
        guard connected, mirror == nil else { return }
        let request = UUID()
        consentRequest = request
        waitingForConsent = true
        send(["type": "mirror"])
        DispatchQueue.main.asyncAfter(deadline: .now() + 45) { [weak self] in
            guard let self, self.consentRequest == request, self.waitingForConsent else { return }
            self.consentRequest = nil
            self.waitingForConsent = false
            self.onMessage("Screen sharing did not start. Open Wrappy Link on your phone and tap Screen, then approve Android’s prompt.")
        }
    }

    func hideScreen() {
        consentRequest = nil
        waitingForConsent = false
        mirror?.stop()
        send(["type": "mirror-stop"])
    }

    private func openWindow() {
        guard mirror == nil, let endpoint else { return }
        guard let program = Bundle.main.url(forAuxiliaryExecutable: "wrappy"),
              let resources = Bundle.main.resourceURL else { return onMessage("Wrappy is missing in this app") }
        do {
            let id = id, identity = identity
            let mirror = try Mirror { Connection(to: endpoint, identity: identity, expecting: id, queue: $0) }
            mirror.onDroppedFile = { [weak self] in self?.send(file: $0) }
            mirror.onEnd = { [weak self] error in
                self?.mirror = nil
                self?.mirroring = false
                self?.send(["type": "mirror-stop"])
                if let error { self?.onMessage(error) }
            }
            self.mirror = mirror
            mirroring = true
            mirror.start(executable: program, resources: resources, title: "\(saved.name) · Wrappy Link")
        } catch {
            onMessage(error.localizedDescription)
        }
    }

    // MARK: Hotspot

    /// Use the mobile internet of the phone. It is asked by Bluetooth if they are not on the same network.
    func useInternet() {
        guard internet == .off else { return }
        guard let name = saved.hotspot else { return onMessage("Type the name of the hotspot of the phone in the settings first.") }
        internet = .starting
        if connected {
            send(["type": "hotspot", "on": true])
            // the phone may leave the Wi-Fi at once: do not wait for its answer
            return join(name, main?.address?.split(separator: ":").first.map(String.init))
        }
        bluetooth.ask(true, phone: id, identity: identity) { [weak self] result in
            guard let self else { return }
            switch result {
            case .success(let tap):
                if tap { self.onMessage("Tap the notification of Wrappy Link on your phone to turn on its hotspot.") }
                self.join(name, nil)
            case .failure(let error):
                self.internet = .off
                self.onMessage(error.localizedDescription)
            }
        }
    }

    private func join(_ name: String, _ address: String?) {
        hotspot.join(name, Hotspot.password(folder, id), phone: address) { [weak self] result in
            guard let self else { return }
            switch result {
            case .success(let router):
                self.internet = .on
                self.hotspotAddress = "\(router):\(self.displayPort)"
                self.disconnect() // the previous network is gone
                self.connect([])
                self.watchHotspot(router)
            case .failure(let error):
                self.internet = .off
                self.turnOffHotspot()
                self.onMessage(error.localizedDescription)
            }
        }
    }

    /// macOS goes back by itself to a network it knows.
    func stopInternet() {
        guard internet != .off else { return }
        hotspot.cancel()
        turnOffHotspot()
        if internet == .starting { internet = .off }
    }

    private func turnOffHotspot() {
        if connected { return send(["type": "hotspot", "on": false]) }
        bluetooth.ask(false, phone: id, identity: identity) { [weak self] result in
            guard let self else { return }
            switch result {
            case .success(true): self.onMessage("Tap the notification of Wrappy Link on your phone to turn off its hotspot.")
            case .failure where self.internet == .on: self.onMessage("The phone does not answer: turn off its hotspot on it.")
            default: break
            }
        }
    }

    func saveHotspot(_ name: String, password: String?) {
        do {
            try Hotspot.save(password, folder, id)
            saved.hotspot = name.isEmpty ? nil : name
            onChange()
        } catch {
            onMessage(error.localizedDescription)
        }
    }

    var hotspotHasPassword: Bool { Hotspot.password(folder, id) != nil }

    /// Nothing about it stays on this Mac.
    func forgetHotspot() {
        hotspot.cancel()
        bluetooth.cancel()
        try? Hotspot.save(nil, folder, id)
    }

    private func watchHotspot(_ router: String) {
        DispatchQueue.main.asyncAfter(deadline: .now() + 2) { [weak self] in
            self?.hotspot.left(router) { [weak self] left in
                guard let self, self.internet == .on else { return }
                guard left else { return self.watchHotspot(router) }
                self.internet = .off
                self.hotspotAddress = nil
                self.disconnect()
            }
        }
    }

    // MARK: Display

    /// Use the phone as a monitor of this Mac, until one of them stops it.
    func extend() {
        guard connected, !extending else { return }
        guard Display.available else { return onMessage("This version of macOS can not add a display") }
        guard CGPreflightScreenCaptureAccess() || CGRequestScreenCaptureAccess() else {
            return onMessage("Allow Wrappy Link in System Settings, Privacy & Security, Screen & System Audio Recording, then try again.")
        }
        let request = UUID()
        displayRequest = request
        displayShown = false
        displayPaused = false
        displayLost = nil
        penRefused = false
        extending = true
        monitor = Monitor(name: saved.name, serial: UInt32(id.prefix(8), radix: 16) ?? 1, text: displayText)
        send(["type": "display"])
        DispatchQueue.main.asyncAfter(deadline: .now() + 45) { [weak self] in
            guard let self, self.displayRequest == request else { return }
            self.stopExtending()
            self.onMessage("The display did not start. Tap the notification of Wrappy Link on your phone, then try again.")
        }
    }

    func stopExtending() {
        guard extending else { return }
        endDisplay(nil)
        send(["type": "display-stop"])
    }

    var displayText: DisplayText {
        get { saved.displayText.flatMap(DisplayText.init) ?? .balanced }
        set {
            saved.displayText = newValue.rawValue
            onChange()
            monitor?.text = newValue
            display?.update()
        }
    }

    /// The screens of the Mac are off: the phone can sleep too. The windows stay on its monitor.
    func pauseDisplay() {
        guard extending else { return }
        displayPaused = true
        displayLost = nil
        display?.stop()
    }

    func resumeDisplay() {
        guard extending, displayRequest == nil else { return }
        displayPaused = false
        displayLost = nil
        openDisplay()
    }

    private func endDisplay(_ message: String?) {
        displayRequest = nil
        displayLost = nil
        extending = false
        display?.stop()
        display = nil
        monitor = nil // removes it
        if let message { onMessage(message) }
    }

    private var displayPort: UInt16 {
        if let address = saved.address, case .hostPort(_, let known)? = parseAddress(address) { return known.rawValue }
        return 47150
    }

    // the cable was connected while the Wi-Fi is used: change to it
    private func waitForCable(_ display: Display) {
        DispatchQueue.main.asyncAfter(deadline: .now() + 5) { [weak self, weak display] in
            guard let self, let display, self.display === display else { return }
            Cable.find(port: self.displayPort, identity: self.identity, expecting: self.id) { [weak self, weak display] cable in
                guard let self, let display, self.display === display else {
                    cable?.close()
                    return
                }
                guard let cable else { return self.waitForCable(display) }
                cable.close() // it is found again, once this connection has ended
                display.stop()
            }
        }
    }

    private func openDisplay() {
        guard extending, !displayPaused, display == nil, !openingDisplay, let endpoint else { return }
        openingDisplay = true
        Cable.find(port: displayPort, identity: identity, expecting: id) { [weak self] cable in
            self?.openingDisplay = false
            guard let self, self.extending, !self.displayPaused, self.display == nil else {
                cable?.close()
                return
            }
            self.openDisplay(cable?.endpoint ?? endpoint, cable)
        }
    }

    private func openDisplay(_ endpoint: NWEndpoint, _ cable: Cable?) {
        let id = id, identity = identity
        weak var current: Display?
        let display = Display(open: { Connection(to: endpoint, identity: identity, expecting: id, queue: $0) },
                              show: { [weak self] width, height, density in
            // it may have been stopped meanwhile
            guard let self, let current, self.display === current else { return nil }
            return self.monitor?.show(width, height, density: density)
        })
        current = display
        display.onStart = { [weak self, weak display] _ in
            guard let self, let display, self.display === display else { return }
            self.displayShown = true
            self.displayLost = nil
            if cable == nil { self.waitForCable(display) }
        }
        display.onPenRefused = { [weak self] in
            guard let self, !self.penRefused else { return }
            self.penRefused = true
            Pen.askPermission()
            self.onMessage("Allow Wrappy Link in System Settings, Privacy & Security, Accessibility, to draw with the pen.")
        }
        display.onEnd = { [weak self, weak display] reason in
            if let delay = display?.delay, !delay.frames.isEmpty {
                // NSLog() would hide the values
                Logger(subsystem: "com.wrappy.link", category: "display").notice("""
                    \(delay.frames.count) frames, \(Int(delay.percentile(0.5))) ms (median), \
                    \(Int(delay.percentile(0.95))) ms (95 %), \(delay.skipped) skipped, \(cable == nil ? "Wi-Fi" : "USB", privacy: .public)
                    """)
            }
            cable?.close()
            guard let self, let display, self.display === display else { return }
            self.display = nil
            switch reason {
            case .stopped: self.openDisplay() // unless it is paused
            case .gone: self.endDisplay(nil)
            case .lost(let error): self.retryDisplay(error)
            case .failed(let error): self.endDisplay(error)
            }
        }
        self.display = display
        display.start()
    }

    // The windows stay on the monitor for some seconds. Later, it comes back with the phone: when it
    // connects again, or when it says that its display is ready.
    private func retryDisplay(_ error: String?) {
        guard extending, !displayPaused else { return }
        let patience = 10.0
        if displayLost == nil {
            let lost = Date()
            displayLost = lost
            DispatchQueue.main.asyncAfter(deadline: .now() + patience) { [weak self] in
                guard let self, self.displayLost == lost else { return }
                if !self.displayShown { return self.endDisplay(error ?? "The phone can not be used as a display") }
                self.monitor?.remove()
            }
        }
        if let displayLost, Date().timeIntervalSince(displayLost) < patience {
            DispatchQueue.main.asyncAfter(deadline: .now() + 1) { [weak self] in self?.openDisplay() }
        }
    }

    // MARK: Files

    // one after the other, so that a big selection does not open many connections
    func enqueue(_ transfer: TransferState, _ run: @escaping (UUID) -> Void) {
        transfers.insert(transfer, at: 0)
        if transfers.count > 30 { transfers.removeAll { $0.done && $0.id != transfer.id } }
        queued.append { run(transfer.id) }
        if queued.count == 1 { queued[0]() }
    }

    /// Another connection, for one file.
    func open(_ handler: @escaping (Result<Connection, Error>) -> Void) {
        guard let endpoint, connected else { return handler(.failure(LinkError("The phone is not connected"))) }
        let connection = Connection(to: endpoint, identity: identity, expecting: id, queue: .main)
        connection.start { error in handler(error.map { .failure($0) } ?? .success(connection)) }
    }

    func update(_ id: UUID, _ change: (inout TransferState) -> Void) {
        if let index = transfers.firstIndex(where: { $0.id == id }) { change(&transfers[index]) }
    }

    func finish(_ id: UUID, error: String? = nil, file: URL? = nil, place: String? = nil) {
        update(id) {
            $0.done = true
            $0.error = error
            $0.file = file
            $0.place = place
        }
        queued.removeFirst()
        queued.first?()
    }

    /// Receive a file: {"photo": id} or {"id": of an offer}.
    func receive(_ request: JSON, name: String) {
        receive(PhoneItem(name: name, request: request))
    }
}
