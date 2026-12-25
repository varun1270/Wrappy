import CoreMediaIO
import Foundation
import os

/// The camera which macOS shows to the other apps. It runs in its own process, started by macOS.

private let log = Logger(subsystem: "com.wrappy.link", category: "camera")

final class CameraStream: NSObject, CMIOExtensionStreamSource {
    private(set) var stream: CMIOExtensionStream!
    let formats: [CMIOExtensionStreamFormat]
    private let queue = DispatchQueue(label: "camera", qos: .userInteractive)
    private let picture: TestPicture
    private let format: CMFormatDescription
    private var timer: DispatchSourceTimer?
    private var number = 0

    init?(id: UUID) {
        var description: CMFormatDescription?
        CMVideoFormatDescriptionCreate(allocator: nil, codecType: kCVPixelFormatType_32BGRA,
                                       width: Int32(TestPicture.width), height: Int32(TestPicture.height),
                                       extensions: nil, formatDescriptionOut: &description)
        guard let description, let picture = TestPicture() else { return nil }
        format = description
        self.picture = picture
        let duration = CMTime(value: 1, timescale: TestPicture.rate)
        formats = [CMIOExtensionStreamFormat(formatDescription: description, maxFrameDuration: duration,
                                             minFrameDuration: duration, validFrameDurations: nil)]
        super.init()
        stream = CMIOExtensionStream(localizedName: "Wrappy Camera", streamID: id, direction: .source,
                                     clockType: .hostTime, source: self)
    }

    var availableProperties: Set<CMIOExtensionProperty> { [.streamActiveFormatIndex, .streamFrameDuration] }

    func streamProperties(forProperties properties: Set<CMIOExtensionProperty>) throws -> CMIOExtensionStreamProperties {
        let result = CMIOExtensionStreamProperties(dictionary: [:])
        if properties.contains(.streamActiveFormatIndex) { result.activeFormatIndex = 0 }
        if properties.contains(.streamFrameDuration) {
            result.frameDuration = CMTime(value: 1, timescale: TestPicture.rate)
        }
        return result
    }

    func setStreamProperties(_ properties: CMIOExtensionStreamProperties) throws {} // only one format

    func authorizedToStartStream(for client: CMIOExtensionClient) -> Bool { true } // macOS has asked the user

    // called for the first app only, and stopStream() after the last one
    func startStream() throws {
        queue.sync {
            guard timer == nil else { return }
            let timer = DispatchSource.makeTimerSource(flags: .strict, queue: queue)
            timer.schedule(deadline: .now(), repeating: 1 / Double(TestPicture.rate), leeway: .milliseconds(2))
            timer.setEventHandler { [weak self] in self?.sendFrame() }
            timer.resume()
            self.timer = timer
        }
        log.notice("started")
    }

    func stopStream() throws {
        queue.sync {
            timer?.cancel()
            timer = nil
        }
        log.notice("stopped after \(self.number) frames")
    }

    private func sendFrame() {
        guard let buffer = picture.frame(number) else { return }
        number += 1
        let now = CMClockGetTime(CMClockGetHostTimeClock())
        var timing = CMSampleTimingInfo(duration: CMTime(value: 1, timescale: TestPicture.rate),
                                        presentationTimeStamp: now, decodeTimeStamp: .invalid)
        var sample: CMSampleBuffer?
        CMSampleBufferCreateReadyWithImageBuffer(allocator: nil, imageBuffer: buffer, formatDescription: format,
                                                 sampleTiming: &timing, sampleBufferOut: &sample)
        guard let sample else { return }
        stream.send(sample, discontinuity: [], hostTimeInNanoseconds: UInt64(now.seconds * 1_000_000_000))
    }
}

final class CameraDevice: NSObject, CMIOExtensionDeviceSource {
    private(set) var device: CMIOExtensionDevice!
    private let stream: CameraStream

    // the apps remember the camera by these identifiers: never change them
    init?(_: Void = ()) {
        guard let stream = CameraStream(id: UUID(uuidString: "6E0B3C52-54B8-4A0F-9B0E-0C2F5B1D7A11")!) else { return nil }
        self.stream = stream
        super.init()
        device = CMIOExtensionDevice(localizedName: "Wrappy Camera",
                                     deviceID: UUID(uuidString: "B1C6F6D4-3D0E-4B59-8E55-7A4C1D9E2F10")!,
                                     legacyDeviceID: nil, source: self)
    }

    func addStream() throws { try device.addStream(stream.stream) }

    var availableProperties: Set<CMIOExtensionProperty> { [.deviceTransportType, .deviceModel] }

    func deviceProperties(forProperties properties: Set<CMIOExtensionProperty>) throws -> CMIOExtensionDeviceProperties {
        let result = CMIOExtensionDeviceProperties(dictionary: [:])
        if properties.contains(.deviceTransportType) { result.transportType = 0x76697274 } // "virt"
        if properties.contains(.deviceModel) { result.model = "Wrappy Camera" }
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
        try camera.addStream()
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
