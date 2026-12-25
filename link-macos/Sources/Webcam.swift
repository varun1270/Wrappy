import CoreImage
import CoreMedia
import CoreMediaIO
import Foundation
import QuartzCore
import VideoToolbox

/// The picture of the camera of a phone, during one connection.
///
/// The connection starts with {"open": "camera"} and its settings. The phone answers {"ready": true} and its lenses, or
/// an error, and "gone" if its camera is not shared. Then it sends the video in the format of Wrappy (see PacketWriter.java), with the clockwise
/// rotation to apply in each session. The Mac answers one byte for each frame, so that the phone skips some when the
/// network is late.
final class Webcam {
    enum End {
        case stopped // by stop()
        case gone // stopped on the phone
        case lost(String?) // it can be tried again
    }

    private let queue = DispatchQueue(label: "webcam", qos: .userInteractive)
    private let connection: Connection
    private var decoder: VTDecompressionSession?
    private var format: CMVideoFormatDescription?
    private let composer = WebcamPicture()
    private var rotation = 0
    private var heard = 0.0
    private var stopped = false
    private var shown = false
    private(set) var frames = 0
    private let request: JSON
    private let faces = FaceFinder()
    private let lock = NSLock()
    private var look = (mirrored: false, framed: false)

    /// Called on a queue of its own.
    var onFrame: (CVPixelBuffer) -> Void = { _ in }
    /// Called on the main queue.
    var onLenses: ([Lens], String) -> Void = { _, _ in }
    var onStart: () -> Void = {}
    var onEnd: (End) -> Void = { _ in }

    init(_ settings: JSON = [:], open: (DispatchQueue) -> Connection) {
        request = settings.merging(["open": "camera"]) { $1 }
        connection = open(queue)
    }

    /// Turn it as in a mirror, and follow the people.
    func set(mirrored: Bool, framed: Bool) { lock.withLock { look = (mirrored, framed) } }

    func start() {
        connection.start { error in
            if let error { return self.end(.lost(error.localizedDescription)) }
            self.connection.send(self.request)
            self.heard = CACurrentMediaTime()
            self.watch()
            self.connection.readLine(max: 1 << 14) { answer in
                if answer?["gone"] as? Bool == true { return self.end(.gone) }
                guard answer?["ready"] as? Bool == true else {
                    return self.end(.lost(answer?["error"] as? String ?? "The camera of the phone did not start"))
                }
                let lenses = (answer?["lenses"] as? [JSON] ?? []).compactMap(Lens.init), lens = answer?["lens"] as? String ?? ""
                DispatchQueue.main.async { self.onLenses(lenses, lens) }
                self.connection.read(exactly: 4) { codec in
                    guard codec == Data([0x68, 0x32, 0x36, 0x34]) else { return self.end(.lost("Unknown video")) }
                    self.readPacket()
                }
            }
        }
    }

    func stop() { queue.async { self.end(.stopped) } }

    private func end(_ reason: End) {
        guard !stopped else { return }
        stopped = true
        connection.close()
        if let decoder { VTDecompressionSessionInvalidate(decoder) }
        decoder = nil
        DispatchQueue.main.async { self.onEnd(reason) }
    }

    // a Wi-Fi which disappears does not close the connection
    private func watch() {
        queue.asyncAfter(deadline: .now() + 2) { [weak self] in
            guard let self, !self.stopped else { return }
            // the camera of some phones needs several seconds to open
            if CACurrentMediaTime() - self.heard > (self.shown ? 5 : 12) { return self.end(.lost("The phone does not answer")) }
            self.watch()
        }
    }

    // MARK: Video

    private func readPacket() {
        connection.read(exactly: 12) { header in
            guard !self.stopped else { return }
            guard let header else { return self.end(.lost(nil)) }
            self.heard = CACurrentMediaTime()
            let first = header.big(0)
            if first >> 31 == 1 { // a session
                self.rotation = Int(first & 3)
                return self.readPacket()
            }
            let size = Int(header.big(8))
            guard (1...1 << 24).contains(size) else { return self.end(.lost("Invalid video")) }
            self.connection.read(exactly: size) { data in
                guard !self.stopped else { return }
                guard let data else { return self.end(.lost(nil)) }
                if first >> 30 & 1 == 1 {
                    self.configure(data)
                } else {
                    self.connection.send(Data([0]))
                    self.decode(data)
                }
                self.readPacket()
            }
        }
    }

    private func configure(_ data: Data) {
        let sets = Self.units(data).filter { [7, 8].contains($0.first.map { $0 & 0x1f }) }.map { [UInt8]($0) }
        guard sets.count >= 2 else { return }
        var format: CMVideoFormatDescription?
        sets[0].withUnsafeBufferPointer { sps in
            sets[1].withUnsafeBufferPointer { pps in
                _ = CMVideoFormatDescriptionCreateFromH264ParameterSets(
                    allocator: nil, parameterSetCount: 2, parameterSetPointers: [sps.baseAddress!, pps.baseAddress!],
                    parameterSetSizes: [sps.count, pps.count], nalUnitHeaderLength: 4, formatDescriptionOut: &format)
            }
        }
        guard let format else { return }
        if let known = self.format, decoder != nil, CMFormatDescriptionEqual(known, otherFormatDescription: format) { return }
        self.format = format
        if let decoder { VTDecompressionSessionInvalidate(decoder) }
        decoder = nil
        let attributes = [kCVPixelBufferPixelFormatTypeKey: kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange,
                          kCVPixelBufferMetalCompatibilityKey: true] as CFDictionary
        VTDecompressionSessionCreate(allocator: nil, formatDescription: format, decoderSpecification: nil,
                                     imageBufferAttributes: attributes, outputCallback: nil,
                                     decompressionSessionOut: &decoder)
        if let decoder { VTSessionSetProperty(decoder, key: kVTDecompressionPropertyKey_RealTime, value: kCFBooleanTrue) }
    }

    private func decode(_ data: Data) {
        // the parameters may also be repeated before the complete frames
        let units = Self.units(data).filter { ![7, 8, 9].contains($0.first.map { $0 & 0x1f }) }
        if decoder == nil { configure(data) }
        guard let decoder, let format, !units.isEmpty else { return }
        var bytes = Data(capacity: data.count + 16)
        for unit in units {
            withUnsafeBytes(of: UInt32(unit.count).bigEndian) { bytes.append(contentsOf: $0) }
            bytes.append(unit)
        }
        var block: CMBlockBuffer?
        CMBlockBufferCreateWithMemoryBlock(allocator: nil, memoryBlock: nil, blockLength: bytes.count, blockAllocator: nil,
                                           customBlockSource: nil, offsetToData: 0, dataLength: bytes.count,
                                           flags: kCMBlockBufferAssureMemoryNowFlag, blockBufferOut: &block)
        guard let block else { return }
        bytes.withUnsafeBytes {
            _ = CMBlockBufferReplaceDataBytes(with: $0.baseAddress!, blockBuffer: block, offsetIntoDestination: 0,
                                              dataLength: bytes.count)
        }
        var sample: CMSampleBuffer?, size = bytes.count
        CMSampleBufferCreateReady(allocator: nil, dataBuffer: block, formatDescription: format, sampleCount: 1,
                                  sampleTimingEntryCount: 0, sampleTimingArray: nil, sampleSizeEntryCount: 1,
                                  sampleSizeArray: &size, sampleBufferOut: &sample)
        guard let sample else { return }
        // without the asynchronous flag, the handler is called before it returns
        VTDecompressionSessionDecodeFrame(decoder, sampleBuffer: sample, flags: [], infoFlagsOut: nil) { status, _, image, _, _ in
            guard status == noErr, let image, let picture = self.compose(image) else { return }
            self.frames += 1
            self.onFrame(picture)
            if !self.shown {
                self.shown = true
                DispatchQueue.main.async { self.onStart() }
            }
        }
    }

    private func compose(_ image: CVPixelBuffer) -> CVPixelBuffer? {
        let look = lock.withLock { self.look }
        var crop: CGRect?
        if look.framed {
            let width = CVPixelBufferGetWidth(image), height = CVPixelBufferGetHeight(image)
            crop = faces.rect(image, WebcamPicture.orientation(rotation),
                              rotation % 2 == 0 ? CGSize(width: width, height: height) : CGSize(width: height, height: width),
                              at: CACurrentMediaTime())
        }
        return composer?.compose(image, quarters: rotation, mirrored: look.mirrored, crop: crop)
    }

    /// The units between the start codes of a video from Android.
    static func units(_ data: Data) -> [Data] {
        let bytes = [UInt8](data)
        var result: [Data] = [], start: Int?, position = 0
        while position + 2 < bytes.count {
            guard bytes[position] == 0, bytes[position + 1] == 0, bytes[position + 2] == 1 else {
                position += 1
                continue
            }
            if let start {
                let end = position > start && bytes[position - 1] == 0 ? position - 1 : position
                if end > start { result.append(Data(bytes[start..<end])) }
            }
            position += 3
            start = position
        }
        if let start, start < bytes.count { result.append(Data(bytes[start...])) }
        return result
    }
}

private extension Data {
    func big(_ offset: Int) -> UInt32 { dropFirst(offset).prefix(4).reduce(0) { $0 << 8 | UInt32($1) } }
}

/// A camera of the phone.
struct Lens: Identifiable, Equatable {
    let id, name: String
    let zoom: Double // the biggest
    let light: Bool

    init?(_ json: JSON) {
        guard let id = json["id"] as? String, let name = json["name"] as? String else { return nil }
        self.id = id
        self.name = String(name.prefix(30))
        zoom = max(1, json["zoom"] as? Double ?? 1)
        light = json["light"] as? Bool ?? false
    }
}

/// Turn the picture upright, in the shape and the format which the camera of the Mac expects.
final class WebcamPicture {
    static let width = 1920, height = 1080

    private let context = CIContext(options: [.cacheIntermediates: false])
    private let pool: CVPixelBufferPool
    private let space = CGColorSpace(name: CGColorSpace.sRGB)!

    init?() {
        let attributes: [CFString: Any] = [
            kCVPixelBufferPixelFormatTypeKey: kCVPixelFormatType_32BGRA,
            kCVPixelBufferWidthKey: Self.width,
            kCVPixelBufferHeightKey: Self.height,
            kCVPixelBufferMetalCompatibilityKey: true,
            // the frames go to other processes
            kCVPixelBufferIOSurfacePropertiesKey: [:] as CFDictionary,
        ]
        var pool: CVPixelBufferPool?
        CVPixelBufferPoolCreate(nil, nil, attributes as CFDictionary, &pool)
        guard let pool else { return nil }
        self.pool = pool
    }

    /// The one which rotates clockwise by quarters of a turn.
    static func orientation(_ quarters: Int) -> CGImagePropertyOrientation { [.up, .right, .down, .left][quarters & 3] }

    /// Rotate it clockwise by quarters of a turn, then keep a part of it (see Framing). What is not wide has black sides.
    func compose(_ image: CVPixelBuffer, quarters: Int, mirrored: Bool = false, crop: CGRect? = nil) -> CVPixelBuffer? {
        var buffer: CVPixelBuffer?
        CVPixelBufferPoolCreatePixelBuffer(nil, pool, &buffer)
        guard let buffer else { return nil }
        let turned = CIImage(cvPixelBuffer: image).oriented(Self.orientation(quarters)), size = turned.extent
        var part = size
        if let crop {
            part = CGRect(x: size.minX + crop.minX * size.width, y: size.minY + crop.minY * size.height,
                          width: crop.width * size.width, height: crop.height * size.height)
        }
        let frame = CGRect(x: 0, y: 0, width: Self.width, height: Self.height)
        let scale = min(frame.width / part.width, frame.height / part.height), across = mirrored ? -scale : scale
        // the middle of the part in the middle of the frame
        let placed = turned.cropped(to: part).transformed(by: CGAffineTransform(a: across, b: 0, c: 0, d: scale,
            tx: frame.midX - across * part.midX, ty: frame.midY - scale * part.midY))
        context.render(placed.composited(over: CIImage(color: .black).cropped(to: frame)), to: buffer, bounds: frame,
                       colorSpace: space)
        return buffer
    }
}

/// Give the pictures to "Wrappy Camera", the camera which macOS shows to the apps (see Camera/Extension).
final class WebcamOutput {
    /// Same as in the extension.
    static let camera = "B1C6F6D4-3D0E-4B59-8E55-7A4C1D9E2F10"

    private let device: CMIODeviceID, stream: CMIOStreamID
    private let queue: CMSimpleQueue
    private(set) var skipped = 0

    /// Fail if the camera is not installed or not allowed.
    init() throws {
        guard let device = Self.list(CMIOObjectID(kCMIOObjectSystemObject), kCMIOHardwarePropertyDevices)
            .first(where: { Self.text($0, kCMIODevicePropertyDeviceUID) == Self.camera }) else {
            throw LinkError("Wrappy Camera is not installed")
        }
        // the one which receives: 0 is an output
        guard let stream = Self.list(device, kCMIODevicePropertyStreams)
            .first(where: { Self.number($0, kCMIOStreamPropertyDirection) == 0 }) else {
            throw LinkError("Wrappy Camera must be updated")
        }
        var queue: Unmanaged<CMSimpleQueue>?
        let error = CMIOStreamCopyBufferQueue(stream, { _, _, _ in }, nil, &queue)
        guard error == noErr, let queue else { throw LinkError("Wrappy Camera does not answer (\(error))") }
        self.queue = queue.takeRetainedValue()
        self.device = device
        self.stream = stream
        let status = CMIODeviceStartStream(device, stream)
        guard status == noErr else { throw LinkError("Wrappy Camera did not start (\(status))") }
    }

    deinit {
        CMIODeviceStopStream(device, stream)
        while let sample = CMSimpleQueueDequeue(queue) { Unmanaged<CMSampleBuffer>.fromOpaque(sample).release() }
    }

    func show(_ picture: CVPixelBuffer) {
        guard CMSimpleQueueGetCount(queue) < CMSimpleQueueGetCapacity(queue) else { return skipped += 1 }
        var format: CMFormatDescription?
        CMVideoFormatDescriptionCreateForImageBuffer(allocator: nil, imageBuffer: picture, formatDescriptionOut: &format)
        guard let format else { return }
        var timing = CMSampleTimingInfo(duration: .invalid, presentationTimeStamp: CMClockGetTime(CMClockGetHostTimeClock()),
                                        decodeTimeStamp: .invalid)
        var sample: CMSampleBuffer?
        CMSampleBufferCreateReadyWithImageBuffer(allocator: nil, imageBuffer: picture, formatDescription: format,
                                                 sampleTiming: &timing, sampleBufferOut: &sample)
        guard let sample else { return }
        let reference = Unmanaged.passRetained(sample)
        if CMSimpleQueueEnqueue(queue, element: reference.toOpaque()) != noErr { reference.release() }
    }

    /// Whether an app shows it, or nil if it is not installed, or too old to tell.
    static var isUsed: Bool? {
        guard let device = list(CMIOObjectID(kCMIOObjectSystemObject), kCMIOHardwarePropertyDevices)
            .first(where: { text($0, kCMIODevicePropertyDeviceUID) == camera }) else { return nil }
        return text(device, 0x75736564).map { $0 == "1" } // "used", see the extension
    }

    private static func address(_ property: Int) -> CMIOObjectPropertyAddress {
        .init(mSelector: CMIOObjectPropertySelector(property), mScope: CMIOObjectPropertyScope(kCMIOObjectPropertyScopeWildcard),
              mElement: CMIOObjectPropertyElement(kCMIOObjectPropertyElementWildcard))
    }

    private static func list(_ object: CMIOObjectID, _ property: Int) -> [CMIOObjectID] {
        var address = address(property), size: UInt32 = 0, used: UInt32 = 0
        guard CMIOObjectGetPropertyDataSize(object, &address, 0, nil, &size) == noErr, size > 0 else { return [] }
        var result = [CMIOObjectID](repeating: 0, count: Int(size) / MemoryLayout<CMIOObjectID>.size)
        guard CMIOObjectGetPropertyData(object, &address, 0, nil, size, &used, &result) == noErr else { return [] }
        return result
    }

    private static func number(_ object: CMIOObjectID, _ property: Int) -> UInt32? {
        var address = address(property), used: UInt32 = 0, result: UInt32 = 0
        let error = CMIOObjectGetPropertyData(object, &address, 0, nil, 4, &used, &result)
        return error == noErr ? result : nil
    }

    private static func text(_ object: CMIOObjectID, _ property: Int) -> String? {
        var address = address(property), used: UInt32 = 0, result: Unmanaged<CFString>?
        let size = UInt32(MemoryLayout<Unmanaged<CFString>?>.size)
        let error = CMIOObjectGetPropertyData(object, &address, 0, nil, size, &used, &result)
        return error == noErr ? result?.takeRetainedValue() as String? : nil
    }
}
