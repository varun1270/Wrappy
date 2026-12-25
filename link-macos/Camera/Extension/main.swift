import CoreMediaIO
import Foundation
import os

/// The camera which macOS shows to the other apps. It runs in its own process, started by macOS.

private let log = Logger(subsystem: "com.wrappy.link", category: "camera")

private let rate: Int32 = 30

private func createFormat() -> CMIOExtensionStreamFormat? {
    var description: CMFormatDescription?
    CMVideoFormatDescriptionCreate(allocator: nil, codecType: kCVPixelFormatType_32BGRA, width: Int32(IdlePicture.width),
                                   height: Int32(IdlePicture.height), extensions: nil, formatDescriptionOut: &description)
    guard let description else { return nil }
    let duration = CMTime(value: 1, timescale: rate)
    return CMIOExtensionStreamFormat(formatDescription: description, maxFrameDuration: duration, minFrameDuration: duration,
                                     validFrameDurations: nil)
}

/// What the apps receive: the pictures of the phone, or the idle one.
final class CameraStream: NSObject, CMIOExtensionStreamSource {
    private(set) var stream: CMIOExtensionStream!
    let formats: [CMIOExtensionStreamFormat]
    private let queue = DispatchQueue(label: "camera", qos: .userInteractive)
    private let idle: CVPixelBuffer
    private var timer: DispatchSourceTimer?
    private var last = 0.0 // time of the last picture of the phone
    private var sent = (phone: 0, idle: 0)
    /// Whether an app shows the camera.
    var onUse: (Bool) -> Void = { _ in }

    init?(id: UUID) {
        guard let format = createFormat(), let idle = IdlePicture.create() else { return nil }
        formats = [format]
        self.idle = idle
        super.init()
        stream = CMIOExtensionStream(localizedName: "Wrappy Camera", streamID: id, direction: .source,
                                     clockType: .hostTime, source: self)
    }

    var availableProperties: Set<CMIOExtensionProperty> { [.streamActiveFormatIndex, .streamFrameDuration] }

    func streamProperties(forProperties properties: Set<CMIOExtensionProperty>) throws -> CMIOExtensionStreamProperties {
        let result = CMIOExtensionStreamProperties(dictionary: [:])
        if properties.contains(.streamActiveFormatIndex) { result.activeFormatIndex = 0 }
        if properties.contains(.streamFrameDuration) { result.frameDuration = CMTime(value: 1, timescale: rate) }
        return result
    }

    func setStreamProperties(_ properties: CMIOExtensionStreamProperties) throws {} // only one format

    func authorizedToStartStream(for client: CMIOExtensionClient) -> Bool { true } // macOS has asked the user

    // called for the first app only, and stopStream() after the last one
    func startStream() throws {
        queue.sync {
            guard timer == nil else { return }
            sent = (0, 0)
            let timer = DispatchSource.makeTimerSource(queue: queue)
            timer.schedule(deadline: .now(), repeating: 1 / Double(rate))
            timer.setEventHandler { [weak self] in
                guard let self, CMClockGetTime(CMClockGetHostTimeClock()).seconds - self.last > 2.5 else { return } // longer than a change of lens
                self.sent.idle += 1
                self.send(self.idle)
            }
            timer.resume()
            self.timer = timer
        }
        log.notice("started")
        onUse(true)
    }

    func stopStream() throws {
        let sent = queue.sync {
            timer?.cancel()
            timer = nil
            return self.sent
        }
        log.notice("stopped after \(sent.phone) frames of the phone, \(sent.idle) idle")
        onUse(false)
    }

    /// A picture of the phone.
    func show(_ picture: CVPixelBuffer) {
        guard CVPixelBufferGetWidth(picture) == IdlePicture.width, CVPixelBufferGetHeight(picture) == IdlePicture.height,
              CVPixelBufferGetPixelFormatType(picture) == kCVPixelFormatType_32BGRA else { return }
        queue.async {
            self.last = CMClockGetTime(CMClockGetHostTimeClock()).seconds
            guard self.timer != nil else { return } // no app uses the camera
            self.sent.phone += 1
            self.send(picture)
        }
    }

    private func send(_ picture: CVPixelBuffer) {
        let now = CMClockGetTime(CMClockGetHostTimeClock())
        var timing = CMSampleTimingInfo(duration: CMTime(value: 1, timescale: rate), presentationTimeStamp: now,
                                        decodeTimeStamp: .invalid)
        // the one of the picture itself: it must describe its colours too
        var format: CMFormatDescription?
        CMVideoFormatDescriptionCreateForImageBuffer(allocator: nil, imageBuffer: picture, formatDescriptionOut: &format)
        guard let format else { return }
        var sample: CMSampleBuffer?
        CMSampleBufferCreateReadyWithImageBuffer(allocator: nil, imageBuffer: picture, formatDescription: format,
                                                 sampleTiming: &timing, sampleBufferOut: &sample)
        guard let sample else { return }
        stream.send(sample, discontinuity: [], hostTimeInNanoseconds: UInt64(now.seconds * 1_000_000_000))
    }
}

/// Where Wrappy Link puts the pictures of the phone.
final class PhoneStream: NSObject, CMIOExtensionStreamSource {
    private(set) var stream: CMIOExtensionStream!
    let formats: [CMIOExtensionStreamFormat]
    private let onPicture: (CVPixelBuffer) -> Void
    private let lock = NSLock()
    private var client: CMIOExtensionClient?

    init?(id: UUID, onPicture: @escaping (CVPixelBuffer) -> Void) {
        guard let format = createFormat() else { return nil }
        formats = [format]
        self.onPicture = onPicture
        super.init()
        stream = CMIOExtensionStream(localizedName: "Phone", streamID: id, direction: .sink, clockType: .hostTime,
                                     source: self)
    }

    var availableProperties: Set<CMIOExtensionProperty> {
        [.streamActiveFormatIndex, .streamFrameDuration, .streamSinkBufferQueueSize, .streamSinkBuffersRequiredForStartup]
    }

    func streamProperties(forProperties properties: Set<CMIOExtensionProperty>) throws -> CMIOExtensionStreamProperties {
        let result = CMIOExtensionStreamProperties(dictionary: [:])
        if properties.contains(.streamActiveFormatIndex) { result.activeFormatIndex = 0 }
        if properties.contains(.streamFrameDuration) { result.frameDuration = CMTime(value: 1, timescale: rate) }
        if properties.contains(.streamSinkBufferQueueSize) { result.sinkBufferQueueSize = 3 }
        if properties.contains(.streamSinkBuffersRequiredForStartup) { result.sinkBuffersRequiredForStartup = 1 }
        return result
    }

    func setStreamProperties(_ properties: CMIOExtensionStreamProperties) throws {}

    // another app must not be able to change what the camera shows
    func authorizedToStartStream(for client: CMIOExtensionClient) -> Bool {
        let signature = Signature(of: client.pid)
        guard let signature, signature.isOurs else {
            log.error("refused the process \(client.pid): \(String(describing: signature), privacy: .public)")
            return false
        }
        lock.withLock { self.client = client }
        return true
    }

    func startStream() throws {
        log.notice("the phone is connected")
        if let client = lock.withLock({ client }) { receive(from: client) }
    }

    func stopStream() throws {
        lock.withLock { client = nil }
        log.notice("the phone is away")
    }

    private func receive(from client: CMIOExtensionClient) {
        guard lock.withLock({ self.client?.clientID == client.clientID }) else { return }
        stream.consumeSampleBuffer(from: client) { [weak self] sample, number, _, _, error in
            guard let self else { return }
            if let sample {
                if let picture = sample.imageBuffer { self.onPicture(picture) }
                let time = UInt64(CMClockGetTime(CMClockGetHostTimeClock()).seconds * 1_000_000_000)
                self.stream.notifyScheduledOutputChanged(
                    CMIOExtensionScheduledOutput(sequenceNumber: number, hostTimeInNanoseconds: time))
            }
            if sample != nil, error == nil { return self.receive(from: client) }
            // nothing yet: it does not wait for the next one, so do not ask in a loop
            DispatchQueue.global().asyncAfter(deadline: .now() + 0.01) { self.receive(from: client) }
        }
    }
}

final class CameraDevice: NSObject, CMIOExtensionDeviceSource {
    private(set) var device: CMIOExtensionDevice!
    private let stream: CameraStream
    private let phone: PhoneStream
    private let lock = NSLock()
    private var used = false
    /// Read by Wrappy Link, which only turns on the camera of the phone for an app.
    private static let used = CMIOExtensionProperty(rawValue: "4cc_used_glob_0000")

    // the apps remember the camera by these identifiers: never change them
    init?(_: Void = ()) {
        guard let stream = CameraStream(id: UUID(uuidString: "6E0B3C52-54B8-4A0F-9B0E-0C2F5B1D7A11")!),
              let phone = PhoneStream(id: UUID(uuidString: "0D7E4B1A-9C35-4E0B-8F52-3A6D1C7B9E24")!, onPicture: stream.show)
        else { return nil }
        self.stream = stream
        self.phone = phone
        super.init()
        device = CMIOExtensionDevice(localizedName: "Wrappy Camera",
                                     deviceID: UUID(uuidString: "B1C6F6D4-3D0E-4B59-8E55-7A4C1D9E2F10")!,
                                     legacyDeviceID: nil, source: self)
        stream.onUse = { [weak self] used in
            guard let self else { return }
            self.lock.withLock { self.used = used }
            self.device.notifyPropertiesChanged([Self.used: CMIOExtensionPropertyState(value: (used ? "1" : "0") as NSString as AnyObject)])
        }
    }

    func addStreams() throws {
        try device.addStream(stream.stream)
        try device.addStream(phone.stream)
    }

    var availableProperties: Set<CMIOExtensionProperty> { [.deviceTransportType, .deviceModel, Self.used] }

    func deviceProperties(forProperties properties: Set<CMIOExtensionProperty>) throws -> CMIOExtensionDeviceProperties {
        let result = CMIOExtensionDeviceProperties(dictionary: [:])
        if properties.contains(.deviceTransportType) { result.transportType = 0x76697274 } // "virt"
        if properties.contains(.deviceModel) { result.model = "Wrappy Camera" }
        if properties.contains(Self.used) {
            let value = lock.withLock { used } ? "1" : "0"
            result.setPropertyState(CMIOExtensionPropertyState(value: value as NSString as AnyObject), forProperty: Self.used)
        }
        return result
    }

    func setDeviceProperties(_ properties: CMIOExtensionDeviceProperties) throws {}
}

final class CameraProvider: NSObject, CMIOExtensionProviderSource {
    private(set) var provider: CMIOExtensionProvider!
    private let camera: CameraDevice

    init(camera: CameraDevice) throws {
        self.camera = camera
        super.init()
        provider = CMIOExtensionProvider(source: self, clientQueue: nil)
        try camera.addStreams()
        try provider.addDevice(camera.device)
    }

    func connect(to client: CMIOExtensionClient) throws {}
    func disconnect(from client: CMIOExtensionClient) {}

    var availableProperties: Set<CMIOExtensionProperty> { [.providerManufacturer] }

    func providerProperties(forProperties properties: Set<CMIOExtensionProperty>) throws -> CMIOExtensionProviderProperties {
        let result = CMIOExtensionProviderProperties(dictionary: [:])
        if properties.contains(.providerManufacturer) { result.manufacturer = "Wrappy" }
        return result
    }

    func setProviderProperties(_ properties: CMIOExtensionProviderProperties) throws {}
}

guard let camera = CameraDevice(), let source = try? CameraProvider(camera: camera) else {
    log.error("The camera could not be created")
    exit(1)
}
CMIOExtensionProvider.startService(provider: source.provider)
CFRunLoopRun()
