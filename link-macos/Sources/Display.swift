import CoreMedia
import Foundation
import Network
import QuartzCore
import ScreenCaptureKit
import VideoToolbox

/// How long the frames take, from the window server to the screen of the phone.
struct DisplayDelay {
    /// In milliseconds, sorted.
    private(set) var frames: [Double] = []
    var skipped = 0
    private var offset = 0.0 // clock of the phone - clock of this Mac
    private var shortest = Double.infinity

    /// A frame sent at a time of this Mac was received at a time of the phone, known here now.
    mutating func received(sent: Double, phone: Double, now: Double) {
        // the fastest answer gives the most precise difference between the clocks
        guard now - sent < shortest else { return }
        shortest = now - sent
        offset = phone - (sent + now) / 2
    }

    mutating func shown(captured: Double, phone: Double) {
        let value = (phone - offset - captured) * 1000
        frames.insert(value, at: frames.firstIndex { $0 > value } ?? frames.count)
    }

    func percentile(_ part: Double) -> Double {
        frames.isEmpty ? 0 : frames[min(frames.count - 1, Int(Double(frames.count) * part))]
    }
}

/// How big everything is on the display.
enum DisplayText: String, CaseIterable {
    case larger, balanced, smaller

    var title: String {
        switch self {
        case .larger: "Larger text"
        case .balanced: "Balanced"
        case .smaller: "More space"
        }
    }

    /// The size in points for a screen in pixels: the same for all the phones, which have about the same size. A
    /// tablet is bigger, so it shows more.
    func points(_ width: Int, _ height: Int, density: Double) -> (width: Int, height: Int) {
        let short = min(width, height)
        // below 540, macOS refuses to use it
        let phone = self == .larger ? 540 : self == .balanced ? 630 : 720
        let tablet = Double(short) / density * (self == .larger ? 110 : self == .balanced ? 130 : 160)
        let wanted = min(short, max(phone, Int(tablet)))
        func scaled(_ value: Int) -> Int { Int((Double(value * wanted) / Double(short) / 2).rounded()) * 2 }
        return (scaled(width), scaled(height))
    }
}

/// The virtual monitor of a phone. It outlives the connections, so that the windows stay on it when
/// the phone is away for a moment. Everything is on the main queue.
final class Monitor {
    struct Mode {
        let id: CGDirectDisplayID
        let width: Int, height: Int // in points
        let pixels: Int // of the width
        let changed: Bool
    }

    private let name: String
    private let serial: UInt32
    private var display: OpaquePointer?
    private var size = (width: 0, height: 0) // in points
    var text: DisplayText

    /// The serial number must always be the same for a phone, for macOS to remember its position.
    init(name: String, serial: UInt32, text: DisplayText) {
        self.name = name
        self.serial = serial
        self.text = text
    }

    deinit { link_display_destroy(display) }

    /// Add it, or change it if it already exists. The size is the one of the screen, in pixels.
    func show(_ width: Int, _ height: Int, density: Double) -> Mode? {
        if display == nil {
            // above, macOS finds no mode for a monitor which is not Retina, and remembers it for this serial
            let density = min(200, max(100, density))
            let size = CGSize(width: Double(width) / density * 25.4, height: Double(height) / density * 25.4)
            display = link_display_create(name, serial, UInt32(max(width, height) * 2), size)
        }
        guard let display else { return nil }
        let (points, lines) = text.points(width, height, density: density)
        let retina = points < width
        // the same size again would move the windows, and lose a size chosen in the settings of macOS
        let changed = size != (points, lines)
        guard !changed || link_display_set_size(display, UInt32(points), UInt32(lines), 60, retina) else {
            remove()
            return nil
        }
        size = (points, lines)
        return Mode(id: link_display_get_id(display), width: points, height: lines,
                    pixels: retina ? points * 2 : points, changed: changed)
    }

    func remove() {
        link_display_destroy(display)
        display = nil
        size = (0, 0)
    }
}

/// The video of the monitor of a phone, during one connection.
///
/// The connection starts with {"open": "display"}. The phone answers with the size of its screen, or
/// with an error, and "gone" if the user closed the display. Then the Mac sends the video in the format of
/// Wrappy (see PacketWriter.java), with a new session each time the size changes, and an empty packet every
/// two seconds. The phone sends 17 bytes: what happened and two numbers.
///  - 0: a frame is received, 1: it is given to the screen; the time of the frame, and the clock of the
///    phone, in microseconds;
///  - 2: answer to an empty packet;
///  - 3: the screen has rotated; its width and its height;
///  - 4: the pen, see PenState.
final class Display: NSObject, SCStreamOutput, SCStreamDelegate {
    enum End {
        case stopped // by stop()
        case gone // closed by the user on the phone
        case lost(String?) // it can be tried again
        case failed(String)
    }

    private let queue = DispatchQueue(label: "display", qos: .userInteractive)
    private let connection: Connection
    private let show: (Int, Int, Double) -> Monitor.Mode?
    private var size = (width: 0, height: 0)
    private var density = 200.0
    private var version = 0 // of the size
    private var stream: SCStream?
    private var encoder: VTCompressionSession?
    private var times: [Int64: (captured: Double, sent: Double)] = [:]
    private var waiting: (CVPixelBuffer, Double)? // the last frame, when the network is late
    private var sending = 0
    private var heard = 0.0
    private var stopped = false
    private(set) var delay = DisplayDelay()
    private let pen = Pen()
    private var screen: CGDirectDisplayID? // while it is captured
    private var penAllowed = false
    private var penChecked = 0.0

    /// Called on the main queue.
    var onStart: (CGDirectDisplayID) -> Void = { _ in }
    var onPenRefused: () -> Void = {}
    var onEnd: (End) -> Void = { _ in }

    static var available: Bool { link_display_available() }

    /// How many frames can be on their way: more would only add delay.
    private static let limit = 3

    /// Show the monitor with a size in pixels and a density: called on the main queue.
    init(open: (DispatchQueue) -> Connection, show: @escaping (Int, Int, Double) -> Monitor.Mode?) {
        self.show = show
        connection = open(queue)
    }

    func start() {
        connection.start { error in
            if let error { return self.end(.lost(error.localizedDescription)) }
            self.connection.send(["open": "display"])
            self.heard = CACurrentMediaTime()
            self.watch()
            self.connection.readLine(max: 1 << 12) { answer in
                if answer?["gone"] as? Bool == true { return self.end(.gone) }
                guard let width = answer?["width"] as? Int, let height = answer?["height"] as? Int,
                      Self.accepts(width, height) else {
                    return self.end(.lost(answer?["error"] as? String ?? "The phone can not be used as a display"))
                }
                if let density = answer?["dpi"] as? Double, (100...800).contains(density) { self.density = density }
                var codec = Data()
                codec.append(big: UInt32(0x68323634)) // H.264
                self.connection.send(codec)
                self.heard = CACurrentMediaTime()
                self.resize(width, height)
                self.readTimes()
            }
        }
    }

    func stop() { queue.async { self.end(.stopped) } }

    /// The size of the text has changed.
    func update() {
        queue.async { if self.size.width > 0 { self.resize(self.size.width, self.size.height) } }
    }

    private static func accepts(_ width: Int, _ height: Int) -> Bool {
        (320...4096).contains(width) && (320...4096).contains(height)
    }

    private func end(_ reason: End) {
        guard !stopped else { return }
        stopped = true
        connection.close()
        stopVideo()
        DispatchQueue.main.async { self.onEnd(reason) }
    }

    private func stopVideo() {
        pen.leave()
        screen = nil
        stream?.stopCapture { _ in }
        stream = nil
        if let encoder { VTCompressionSessionInvalidate(encoder) }
        encoder = nil
        waiting = nil
        times = [:]
        sending = 0
    }

    // a Wi-Fi which disappears does not close the connection
    private func watch() {
        queue.asyncAfter(deadline: .now() + 2) { [weak self] in
            guard let self, !self.stopped else { return }
            if CACurrentMediaTime() - self.heard > 5 { return self.end(.lost("The phone does not answer")) }
            if self.size.width > 0 { self.connection.send(Data(count: 12)) }
            self.pen.leaveIfIdle()
            self.watch()
        }
    }

    // MARK: Monitor

    private func resize(_ width: Int, _ height: Int) {
        version += 1
        let version = version
        stopVideo()
        size = (width & ~1, height & ~1)
        let size = size, density = density
        DispatchQueue.main.async {
            let mode = self.show(size.width, size.height, density)
            self.queue.async {
                guard !self.stopped, version == self.version else { return }
                guard let mode else { return self.end(.failed("This version of macOS can not add a display")) }
                guard self.createEncoder(size.width, size.height) else {
                    return self.end(.failed("The video could not be encoded"))
                }
                self.capture(mode, version, attempts: 40)
            }
        }
    }

    // the monitor and its mode are known only after a moment
    private func capture(_ mode: Monitor.Mode, _ version: Int, attempts: Int) {
        let ready = !mode.changed || Self.use(mode)
        SCShareableContent.getExcludingDesktopWindows(false, onScreenWindowsOnly: true) { content, error in
            self.queue.async {
                guard !self.stopped, version == self.version else { return }
                if let error { return self.end(.lost(error.localizedDescription)) }
                let display = content?.displays.first { $0.displayID == mode.id }
                if let display, ready || attempts == 0 { return self.capture(display) }
                if attempts == 0 { return self.end(.lost("macOS did not add the display")) }
                self.queue.asyncAfter(deadline: .now() + 0.1) {
                    guard !self.stopped, version == self.version else { return }
                    self.capture(mode, version, attempts: attempts - 1)
                }
            }
        }
    }

    // macOS may prefer another mode, which would be blurred
    private static func use(_ mode: Monitor.Mode) -> Bool {
        func matches(_ other: CGDisplayMode) -> Bool {
            other.width == mode.width && other.height == mode.height && other.pixelWidth == mode.pixels
        }
        if let current = CGDisplayCopyDisplayMode(mode.id), matches(current) { return true }
        let options = [kCGDisplayShowDuplicateLowResolutionModes: true] as CFDictionary
        if let modes = CGDisplayCopyAllDisplayModes(mode.id, options) as? [CGDisplayMode],
           let wanted = modes.first(where: { matches($0) && $0.isUsableForDesktopGUI() }) {
            CGDisplaySetDisplayMode(mode.id, wanted, nil)
        }
        return false // look again
    }

    private func capture(_ display: SCDisplay) {
        let configuration = SCStreamConfiguration()
        configuration.width = size.width
        configuration.height = size.height
        configuration.minimumFrameInterval = CMTime(value: 1, timescale: 60)
        configuration.pixelFormat = kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange
        configuration.colorSpaceName = CGColorSpace.sRGB
        configuration.colorMatrix = CGDisplayStream.yCbCrMatrix_ITU_R_709_2
        configuration.showsCursor = true
        configuration.queueDepth = 5
        let stream = SCStream(filter: SCContentFilter(display: display, excludingWindows: []),
                              configuration: configuration, delegate: self)
        do {
            try stream.addStreamOutput(self, type: .screen, sampleHandlerQueue: queue)
        } catch {
            return end(.lost(error.localizedDescription))
        }
        self.stream = stream
        var session = Data()
        session.append(big: UInt32(1) << 31)
        session.append(big: UInt32(size.width))
        session.append(big: UInt32(size.height))
        connection.send(session)
        stream.startCapture { error in
            self.queue.async {
                guard stream === self.stream else { return }
                if let error { return self.end(.lost(error.localizedDescription)) }
                self.screen = display.displayID
                DispatchQueue.main.async { self.onStart(display.displayID) }
            }
        }
    }

    func stream(_ stream: SCStream, didStopWithError error: Error) {
        queue.async { if stream === self.stream { self.end(.lost(error.localizedDescription)) } }
    }

    func stream(_ stream: SCStream, didOutputSampleBuffer sample: CMSampleBuffer, of type: SCStreamOutputType) {
        guard !stopped, stream === self.stream, type == .screen, let image = sample.imageBuffer,
              let info = (CMSampleBufferGetSampleAttachmentsArray(sample, createIfNecessary: false)
                  as? [[SCStreamFrameInfo: Any]])?.first,
              info[.status] as? Int == SCFrameStatus.complete.rawValue else { return }
        encode(image, captured: sample.presentationTimeStamp.seconds)
    }

    // MARK: Video

    private func createEncoder(_ width: Int, _ height: Int) -> Bool {
        let options = [kVTVideoEncoderSpecification_EnableLowLatencyRateControl: true] as CFDictionary
        var session: VTCompressionSession?
        VTCompressionSessionCreate(allocator: nil, width: Int32(width), height: Int32(height),
                                   codecType: kCMVideoCodecType_H264, encoderSpecification: options,
                                   imageBufferAttributes: nil, compressedDataAllocator: nil, outputCallback: nil,
                                   refcon: nil, compressionSessionOut: &session)
        guard let session else { return false }
        for (key, value) in [
            kVTCompressionPropertyKey_RealTime: kCFBooleanTrue!,
            kVTCompressionPropertyKey_AllowFrameReordering: kCFBooleanFalse!,
            kVTCompressionPropertyKey_ProfileLevel: kVTProfileLevel_H264_High_AutoLevel,
            kVTCompressionPropertyKey_AverageBitRate: 12_000_000 as CFNumber,
            kVTCompressionPropertyKey_ExpectedFrameRate: 60 as CFNumber,
            // nothing is lost by the connection: only the first frame has to be complete
            kVTCompressionPropertyKey_MaxKeyFrameInterval: 1_000_000 as CFNumber,
            kVTCompressionPropertyKey_ColorPrimaries: kCMFormatDescriptionColorPrimaries_ITU_R_709_2,
            kVTCompressionPropertyKey_TransferFunction: kCMFormatDescriptionTransferFunction_ITU_R_709_2,
            kVTCompressionPropertyKey_YCbCrMatrix: kCMFormatDescriptionYCbCrMatrix_ITU_R_709_2,
        ] as [CFString: CFTypeRef] {
            VTSessionSetProperty(session, key: key, value: value)
        }
        encoder = session
        return true
    }

    private func encode(_ image: CVPixelBuffer, captured: Double) {
        guard let encoder else { return }
        if sending >= Self.limit {
            if waiting != nil { delay.skipped += 1 }
            waiting = (image, captured) // replaces the older one
            return
        }
        sending += 1
        let version = version
        let time = CMTime(seconds: captured, preferredTimescale: 1_000_000)
        let result = VTCompressionSessionEncodeFrame(
            encoder, imageBuffer: image, presentationTimeStamp: time, duration: .invalid, frameProperties: nil,
            infoFlagsOut: nil) { [weak self] status, _, sample in
            self?.queue.async {
                guard let self, version == self.version else { return }
                self.send(status == noErr ? sample : nil, time.value, captured)
            }
        }
        if result != noErr { sending -= 1 }
    }

    private func send(_ sample: CMSampleBuffer?, _ time: Int64, _ captured: Double) {
        guard !stopped else { return }
        guard let sample, let video = Self.annexB(sample) else {
            sending -= 1
            return
        }
        var packet = Data(capacity: video.data.count + 12)
        packet.append(big: UInt64(time) | (video.key ? 1 << 61 : 0))
        packet.append(big: UInt32(video.data.count))
        packet.append(video.data)
        times[time] = (captured, CACurrentMediaTime())
        connection.send(packet)
    }

    /// The format of the decoders of Android: start codes, and the parameters before the key frames.
    static func annexB(_ sample: CMSampleBuffer) -> (data: Data, key: Bool)? {
        guard let block = sample.dataBuffer, let format = sample.formatDescription else { return nil }
        let info = (CMSampleBufferGetSampleAttachmentsArray(sample, createIfNecessary: false) as? [[CFString: Any]])?.first
        let key = !(info?[kCMSampleAttachmentKey_NotSync] as? Bool ?? false)
        let mark = Data([0, 0, 0, 1])
        var result = Data()
        if key {
            for index in 0..<2 {
                var bytes: UnsafePointer<UInt8>?
                var size = 0
                guard CMVideoFormatDescriptionGetH264ParameterSetAtIndex(
                    format, parameterSetIndex: index, parameterSetPointerOut: &bytes, parameterSetSizeOut: &size,
                    parameterSetCountOut: nil, nalUnitHeaderLengthOut: nil) == noErr, let bytes else { return nil }
                result += mark
                result.append(bytes, count: size)
            }
        }
        guard let units = try? block.dataBytes() else { return nil }
        var position = 0
        while position + 4 <= units.count {
            let size = units[position..<position + 4].reduce(0) { $0 << 8 | Int($1) }
            position += 4
            guard size > 0, position + size <= units.count else { return nil }
            result += mark
            result += units[position..<position + size]
            position += size
        }
        return (result, key)
    }

    // MARK: Times

    private func readTimes() {
        connection.read(exactly: 17) { data in
            guard !self.stopped else { return }
            guard let data else { return self.end(.lost(nil)) }
            let now = CACurrentMediaTime()
            self.heard = now
            if let state = PenState(data) {
                self.draw(state, now)
                return self.readTimes()
            }
            let values = [1, 9].map { start in
                data.dropFirst(start).prefix(8).reduce(UInt64(0)) { $0 << 8 | UInt64($1) }
            }
            if data.first == 3 {
                let width = Int(clamping: values[0]), height = Int(clamping: values[1])
                if Self.accepts(width, height) { self.resize(width, height) }
            }
            let time = Int64(truncatingIfNeeded: values[0]), phone = Double(values[1]) / 1_000_000
            if let kind = data.first, kind < 2, let known = self.times[time] {
                if kind == 0 {
                    self.sending -= 1
                    self.delay.received(sent: known.sent, phone: phone, now: now)
                    if let (image, captured) = self.waiting {
                        self.waiting = nil
                        self.encode(image, captured: captured)
                    }
                } else {
                    self.times = self.times.filter { $0.key > time }
                    self.delay.shown(captured: known.captured, phone: phone)
                }
            }
            self.readTimes()
        }
    }

    // MARK: Pen

    private func draw(_ state: PenState, _ now: Double) {
        guard let screen else { return }
        if !penAllowed {
            guard now - penChecked > 1 else { return }
            penChecked = now
            penAllowed = Pen.allowed // it can be allowed meanwhile
            if !penAllowed { return DispatchQueue.main.async { self.onPenRefused() } }
        }
        pen.move(state, in: CGDisplayBounds(screen))
    }
}

/// The USB cable, which is much steadier than the Wi-Fi. It is only used if the USB debugging was
/// already allowed on the phone. The connection is the same: encrypted, and only with the paired phone.
final class Cable {
    let endpoint: NWEndpoint
    private let adb: URL, device: String, port: UInt16

    private init(adb: URL, device: String, port: UInt16) {
        self.adb = adb
        self.device = device
        self.port = port
        endpoint = .hostPort(host: "127.0.0.1", port: NWEndpoint.Port(rawValue: port)!)
    }

    func close() {
        DispatchQueue.global().async { [adb, device, port] in
            _ = Self.run(adb, ["-s", device, "forward", "--remove", "tcp:\(port)"])
        }
    }

    /// Give the cable of the phone with this fingerprint, or nil, on the main queue.
    static func find(port: UInt16, identity: MacIdentity, expecting: String, _ handler: @escaping (Cable?) -> Void) {
        DispatchQueue.global(qos: .userInitiated).async {
            var cables: [Cable] = []
            if let adb = executable {
                cables = devices(run(adb, ["devices", "-l"]) ?? "").compactMap { device in
                    run(adb, ["-s", device, "forward", "tcp:0", "tcp:\(port)"])
                        .flatMap { UInt16($0.trimmingCharacters(in: .whitespacesAndNewlines)) }
                        .flatMap { $0 == 0 ? nil : Cable(adb: adb, device: device, port: $0) }
                }
            }
            DispatchQueue.main.async { check(cables[...], identity, expecting, handler) }
        }
    }

    // only the certificate tells which one is the paired phone
    private static func check(_ cables: ArraySlice<Cable>, _ identity: MacIdentity, _ expecting: String,
                              _ handler: @escaping (Cable?) -> Void) {
        guard let cable = cables.first else { return handler(nil) }
        let connection = Connection(to: cable.endpoint, identity: identity, expecting: expecting, queue: .main)
        connection.start { error in
            connection.close()
            if error == nil {
                cables.dropFirst().forEach { $0.close() }
                return handler(cable)
            }
            cable.close()
            check(cables.dropFirst(), identity, expecting, handler)
        }
    }

    /// The serial numbers of the phones connected by USB, in the output of "adb devices -l".
    static func devices(_ output: String) -> [String] {
        output.split(separator: "\n").compactMap { line in
            let words = line.split(whereSeparator: \.isWhitespace)
            guard words.count > 2, words[1] == "device", words.contains(where: { $0.hasPrefix("usb:") }) else { return nil }
            return String(words[0])
        }
    }

    private static var executable: URL? {
        let home = FileManager.default.homeDirectoryForCurrentUser.path
        return [ProcessInfo.processInfo.environment["ADB"], "\(home)/Library/Android/sdk/platform-tools/adb",
                "/opt/homebrew/bin/adb", "/usr/local/bin/adb"].compactMap { $0 }
            .first { FileManager.default.isExecutableFile(atPath: $0) }.map { URL(fileURLWithPath: $0) }
    }

    private static func run(_ program: URL, _ arguments: [String]) -> String? {
        let process = Process(), output = Pipe()
        process.executableURL = program
        process.arguments = arguments
        process.standardOutput = output
        process.standardError = FileHandle.nullDevice
        guard (try? process.run()) != nil else { return nil }
        // a phone which does not answer must not block the display
        let limit = DispatchWorkItem { process.terminate() }
        DispatchQueue.global().asyncAfter(deadline: .now() + 4, execute: limit)
        process.waitUntilExit()
        limit.cancel()
        guard process.terminationStatus == 0 else { return nil }
        return String(decoding: output.fileHandleForReading.availableData, as: UTF8.self)
    }
}

private extension Data {
    mutating func append<T: FixedWidthInteger>(big value: T) {
        Swift.withUnsafeBytes(of: value.bigEndian) { append(contentsOf: $0) }
    }
}
