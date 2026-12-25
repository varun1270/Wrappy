import CoreAudio
import Foundation

/// The sound of the microphone of a phone, during one connection.
///
/// The connection starts with {"open": "microphone"}. The phone answers {"ready": true}, or an error, then sends the
/// samples: 16 bits, 48 kHz, one channel, little endian.
final class Microphone {
    private let queue = DispatchQueue(label: "microphone", qos: .userInteractive)
    private let connection: Connection
    private var stopped = false

    /// Called on a queue of its own.
    var onSound: ([Float]) -> Void = { _ in }
    /// Called on the main queue, with an error if it was not stopped.
    var onEnd: (String?) -> Void = { _ in }

    init(open: (DispatchQueue) -> Connection) { connection = open(queue) }

    func start() {
        connection.start { error in
            if let error { return self.end(error.localizedDescription) }
            self.connection.send(["open": "microphone"])
            self.connection.readLine(max: 1 << 12) { answer in
                guard answer?["ready"] as? Bool == true else {
                    return self.end(answer?["error"] as? String ?? "The microphone of the phone did not start")
                }
                self.read()
            }
        }
    }

    func stop() { queue.async { self.end(nil) } }

    private func read() {
        connection.read(exactly: 960) { data in // 10 ms
            guard !self.stopped else { return }
            guard let data else { return self.end("The phone does not answer") }
            self.onSound(data.withUnsafeBytes { bytes in
                bytes.bindMemory(to: Int16.self).map { Float(Int16(littleEndian: $0)) / 32768 }
            })
            self.read()
        }
    }

    private func end(_ error: String?) {
        guard !stopped else { return }
        stopped = true
        connection.close()
        DispatchQueue.main.async { self.onEnd(error) }
    }
}

/// The sound between the phone and the Mac, whose clocks are not the same: it waits a little at the start, and skips
/// what is too late.
final class SoundBuffer {
    private let lock = NSLock()
    private var samples: [Float]
    private var first = 0, count = 0
    private var playing = false
    static let start = 48 * 40, limit = 48 * 160 // 40 ms, 160 ms

    init() { samples = Array(repeating: 0, count: 48000) }

    var waiting: Int { lock.withLock { count } }

    func write(_ sound: [Float]) {
        lock.lock()
        defer { lock.unlock() }
        for sample in sound {
            samples[(first + count) % samples.count] = sample
            if count < samples.count { count += 1 } else { first = (first + 1) % samples.count }
        }
        if count > Self.limit {
            first = (first + count - Self.start) % samples.count
            count = Self.start
        }
    }

    func read(_ out: UnsafeMutablePointer<Float>, _ size: Int) {
        lock.lock()
        defer { lock.unlock() }
        if !playing, count >= Self.start { playing = true }
        for index in 0..<size {
            if playing, count > 0 {
                out[index] = samples[first]
                first = (first + 1) % samples.count
                count -= 1
            } else {
                playing = false
                out[index] = 0
            }
        }
    }
}

/// Give the sound to "Wrappy Microphone", which macOS shows to the apps (see Microphone/Driver.c).
final class MicrophoneOutput {
    static let microphone = "com.wrappy.microphone", feed = "com.wrappy.microphone.feed"

    private let device: AudioObjectID
    private var proc: AudioDeviceIOProcID?
    private let buffer = SoundBuffer()

    /// Fail if the microphone is not installed.
    init() throws {
        guard let device = Self.device(Self.feed) else { throw LinkError("Wrappy Microphone is not installed") }
        self.device = device
        let buffer = buffer
        var status = AudioDeviceCreateIOProcIDWithBlock(&proc, device, nil) { _, _, _, out, _ in
            for one in UnsafeMutableAudioBufferListPointer(out) {
                guard let data = one.mData?.assumingMemoryBound(to: Float.self) else { continue }
                buffer.read(data, Int(one.mDataByteSize) / 4)
            }
        }
        if status == noErr { status = AudioDeviceStart(device, proc) }
        guard status == noErr else { throw LinkError("Wrappy Microphone did not start (\(status))") }
    }

    deinit {
        AudioDeviceStop(device, proc)
        if let proc { AudioDeviceDestroyIOProcID(device, proc) }
    }

    func play(_ sound: [Float]) { buffer.write(sound) }

    static var isInstalled: Bool { device(microphone) != nil }

    /// Whether an app listens to it.
    static var isUsed: Bool {
        guard let device = device(microphone) else { return false }
        var address = address(kAudioDevicePropertyDeviceIsRunningSomewhere), used: UInt32 = 0, size: UInt32 = 4
        return AudioObjectGetPropertyData(device, &address, 0, nil, &size, &used) == noErr && used != 0
    }

    // the one of the feed is hidden: it is not in the list of the devices
    private static func device(_ name: String) -> AudioObjectID? {
        var address = address(kAudioHardwarePropertyTranslateUIDToDevice)
        var uid = name as CFString, device = AudioObjectID(kAudioObjectUnknown), size = UInt32(MemoryLayout<AudioObjectID>.size)
        let status = withUnsafeMutablePointer(to: &uid) {
            AudioObjectGetPropertyData(AudioObjectID(kAudioObjectSystemObject), &address,
                                       UInt32(MemoryLayout<CFString>.size), $0, &size, &device)
        }
        return status == noErr && device != kAudioObjectUnknown ? device : nil
    }

    private static func address(_ selector: AudioObjectPropertySelector) -> AudioObjectPropertyAddress {
        .init(mSelector: selector, mScope: kAudioObjectPropertyScopeGlobal, mElement: kAudioObjectPropertyElementMain)
    }
}
