import AudioToolbox
import CoreMedia
import Foundation
import IOKit.ps
import ScreenCaptureKit

/// The battery, the volume, the display, and live audio/health pulses of this Mac, that a paired phone shows and controls.
final class MacStatus: NSObject, SCStreamOutput, SCStreamDelegate {
    var onChange: () -> Void = {}
    /// High-frequency ambient telemetry (audio level, playing state, CPU load, thermal state).
    var onPulse: (JSON) -> Void = { _ in }
    private var device = AudioObjectID(kAudioObjectUnknown)
    private var scheduled = false
    private lazy var listener: AudioObjectPropertyListenerBlock = { [weak self] _, _ in self?.changed() }

    // Ambient pulse monitor (runs only while a phone is connected).
    private var pulseTimer: Timer?
    private var audioStream: SCStream?
    private var audioQueue = DispatchQueue(label: "wrappy.mac.audio", qos: .utility)
    private var audioLevel: Float = 0
    private var audioPeakTime: TimeInterval = 0
    private var lastAudioSent: Float = -1
    private var lastPlayingSent = false
    private var prevCPU: (active: UInt64, total: UInt64)?
    private var lastCPU: Double = 0
    private var lastThermal = 0
    private var pulseTick = 0
    private var active = false
    private var streamStarting = false
    private var lastAudioCheck: TimeInterval = 0

    private static func address(_ selector: AudioObjectPropertySelector,
                                _ scope: AudioObjectPropertyScope = kAudioDevicePropertyScopeOutput)
        -> AudioObjectPropertyAddress {
        AudioObjectPropertyAddress(mSelector: selector, mScope: scope, mElement: kAudioObjectPropertyElementMain)
    }
    private static let main = kAudioHardwareServiceDeviceProperty_VirtualMainVolume

    /// Call onChange when something changes.
    func watch() {
        var output = Self.address(kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal)
        AudioObjectAddPropertyListenerBlock(AudioObjectID(kAudioObjectSystemObject), &output, .main) { [weak self] _, _ in
            self?.watchDevice()
            self?.changed()
        }
        watchDevice()
        let context = Unmanaged.passUnretained(self).toOpaque() // it lives as long as the application
        if let source = IOPSNotificationCreateRunLoopSource({ context in
            guard let context else { return }
            Unmanaged<MacStatus>.fromOpaque(context).takeUnretainedValue().changed()
        }, context)?.takeRetainedValue() {
            CFRunLoopAddSource(CFRunLoopGetMain(), source, .commonModes)
        }
    }

    private func watchDevice() {
        for selector in [Self.main, kAudioDevicePropertyMute] {
            var address = Self.address(selector)
            if device != kAudioObjectUnknown {
                AudioObjectRemovePropertyListenerBlock(device, &address, .main, listener)
            }
        }
        device = Self.output()
        for selector in [Self.main, kAudioDevicePropertyMute] {
            var address = Self.address(selector)
            if device != kAudioObjectUnknown {
                AudioObjectAddPropertyListenerBlock(device, &address, .main, listener)
            }
        }
    }

    // dragging the volume changes it many times
    private func changed() {
        guard !scheduled else { return }
        scheduled = true
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.12) { [weak self] in
            self?.scheduled = false
            self?.onChange()
        }
    }

    /// Start or pause live audio and CPU/thermal sampling so idle Macs use zero extra resources.
    func setActive(_ on: Bool) {
        guard active != on else { return }
        active = on
        if on {
            prevCPU = Self.readCPUTicks()
            lastCPU = 0
            lastThermal = ProcessInfo.processInfo.thermalState.rawValue
            startAudioTapIfAllowed()
            pulseTick = 0
            pulseTimer?.invalidate()
            pulseTimer = Timer.scheduledTimer(withTimeInterval: 0.08, repeats: true) { [weak self] _ in
                self?.emitPulse()
            }
        } else {
            pulseTimer?.invalidate()
            pulseTimer = nil
            stopAudioTap()
            audioLevel = 0
            lastAudioSent = -1
            lastPlayingSent = false
        }
    }

    private func emitPulse() {
        pulseTick += 1
        let now = ProcessInfo.processInfo.systemUptime
        // Periodically try attaching the audio-only SCStream if permission was just granted.
        if audioStream == nil, !streamStarting, now - lastAudioCheck > 8 {
            lastAudioCheck = now
            startAudioTapIfAllowed()
        }
        // Decay the captured RMS smoothly when audio pauses.
        if now - audioPeakTime > 0.14 {
            audioLevel *= 0.72
            if audioLevel < 0.008 { audioLevel = 0 }
        }
        let playing = Self.isOutputRunning()
        let thermal = ProcessInfo.processInfo.thermalState.rawValue
        let refreshHealth = pulseTick % 18 == 1 || thermal != lastThermal
        if refreshHealth {
            lastCPU = sampleCPU()
            lastThermal = thermal
        }
        let hasAudio = audioStream != nil
        let levelOut = hasAudio ? audioLevel : 0
        let audioChanged = abs(levelOut - lastAudioSent) > 0.015 || playing != lastPlayingSent
        if refreshHealth || audioChanged || (levelOut > 0.02 && pulseTick % 2 == 0) {
            lastAudioSent = levelOut
            lastPlayingSent = playing
            onPulse([
                "type": "mac-pulse",
                "audio": Double(levelOut),
                "audioLive": hasAudio,
                "audioPlaying": playing,
                "cpu": lastCPU,
                "thermal": lastThermal,
            ])
        }
    }

    private func startAudioTapIfAllowed() {
        guard active, audioStream == nil, !streamStarting, CGPreflightScreenCaptureAccess() else { return }
        streamStarting = true
        SCShareableContent.getExcludingDesktopWindows(false, onScreenWindowsOnly: false) { [weak self] content, _ in
            DispatchQueue.main.async {
                guard let self else { return }
                defer { self.streamStarting = false }
                guard self.active, self.audioStream == nil, let display = content?.displays.first else { return }
                let cfg = SCStreamConfiguration()
                cfg.capturesAudio = true
                cfg.excludesCurrentProcessAudio = true
                cfg.sampleRate = 24000
                cfg.channelCount = 1
                // Minimal dummy video frame rate so this stream stays near-zero overhead.
                cfg.width = 2
                cfg.height = 2
                cfg.minimumFrameInterval = CMTime(value: 1, timescale: 1)
                let stream = SCStream(filter: SCContentFilter(display: display, excludingWindows: []),
                                      configuration: cfg, delegate: self)
                do {
                    try stream.addStreamOutput(self, type: .audio, sampleHandlerQueue: self.audioQueue)
                    self.audioStream = stream
                    stream.startCapture { [weak self] error in
                        if error != nil {
                            DispatchQueue.main.async { self?.stopAudioTap() }
                        }
                    }
                } catch {
                    self.audioStream = nil
                }
            }
        }
    }

    private func stopAudioTap() {
        let old = audioStream
        audioStream = nil
        old?.stopCapture { _ in }
    }

    func stream(_ stream: SCStream, didStopWithError error: Error) {
        DispatchQueue.main.async { [weak self] in
            if self?.audioStream === stream {
                self?.audioStream = nil
            }
        }
    }

    func stream(_ stream: SCStream, didOutputSampleBuffer sample: CMSampleBuffer, of type: SCStreamOutputType) {
        guard type == .audio, sample.isValid,
              let format = CMSampleBufferGetFormatDescription(sample),
              let asbd = CMAudioFormatDescriptionGetStreamBasicDescription(format)?.pointee,
              asbd.mFormatID == kAudioFormatLinearPCM,
              (asbd.mFormatFlags & kAudioFormatFlagIsFloat) != 0,
              asbd.mBitsPerChannel == 32,
              let block = CMSampleBufferGetDataBuffer(sample) else { return }
        var length = 0
        var pointer: UnsafeMutablePointer<Int8>?
        guard CMBlockBufferGetDataPointer(block, atOffset: 0, lengthAtOffsetOut: nil,
                                          totalLengthOut: &length, dataPointerOut: &pointer) == kCMBlockBufferNoErr,
              let pointer, length >= 4 else { return }
        let count = length / 4
        let floats = UnsafeRawPointer(pointer).bindMemory(to: Float.self, capacity: count)
        var sum: Double = 0
        // Stride by 2 for lightweight RMS estimation across 24 kHz mono buffers.
        var samples = 0
        var i = 0
        while i < count {
            let v = Double(floats[i])
            if v.isFinite {
                sum += v * v
                samples += 1
            }
            i += 2
        }
        guard samples > 0 else { return }
        let rms = sqrt(sum / Double(samples))
        // Perceptual curve so quiet background music still breathes nicely while loud beats pop cleanly.
        let level = Float(min(1, max(0, pow(rms * 3.8, 0.72))))
        let now = ProcessInfo.processInfo.systemUptime
        DispatchQueue.main.async { [weak self] in
            guard let self else { return }
            self.audioPeakTime = now
            self.audioLevel = level > self.audioLevel
                ? self.audioLevel + (level - self.audioLevel) * 0.65
                : self.audioLevel + (level - self.audioLevel) * 0.22
        }
    }

    private func sampleCPU() -> Double {
        guard let current = Self.readCPUTicks() else { return lastCPU }
        defer { prevCPU = current }
        guard let prev = prevCPU, current.total > prev.total else { return lastCPU }
        let dTotal = Double(current.total - prev.total)
        let dActive = Double(current.active - prev.active)
        return min(1, max(0, dActive / dTotal))
    }

    private static func readCPUTicks() -> (active: UInt64, total: UInt64)? {
        var count = mach_msg_type_number_t(MemoryLayout<host_cpu_load_info_data_t>.size / MemoryLayout<integer_t>.size)
        var info = host_cpu_load_info_data_t()
        let result = withUnsafeMutablePointer(to: &info) {
            $0.withMemoryRebound(to: integer_t.self, capacity: Int(count)) {
                host_statistics(mach_host_self(), HOST_CPU_LOAD_INFO, $0, &count)
            }
        }
        guard result == KERN_SUCCESS else { return nil }
        let user = UInt64(info.cpu_ticks.0)
        let sys = UInt64(info.cpu_ticks.1)
        let idle = UInt64(info.cpu_ticks.2)
        let nice = UInt64(info.cpu_ticks.3)
        let active = user + sys + nice
        return (active, active + idle)
    }

    private static func isOutputRunning() -> Bool {
        var address = Self.address(kAudioDevicePropertyDeviceIsRunningSomewhere, kAudioObjectPropertyScopeGlobal)
        return Self.get(Self.output(), &address, UInt32(0)) == 1
    }

    /// The message for the phone. Without a battery or a volume (such as the one of an HDMI display), they are absent.
    var message: JSON {
        var message: JSON = [
            "type": "mac-status",
            "muted": muted,
            "cpu": lastCPU,
            "thermal": ProcessInfo.processInfo.thermalState.rawValue,
            "audioPlaying": Self.isOutputRunning(),
        ]
        if let volume { message["volume"] = Double(volume) }
        if let battery = Self.battery() {
            message["battery"] = battery.level
            message["charging"] = battery.pluggedIn // Older phones use this field for external power.
            if let charging = battery.charging { message["batteryIsCharging"] = charging }
            if let minutes = battery.minutes { message["batteryMinutes"] = minutes }
        }
        return message
    }

    /// Do what a phone asks. Return false if it is not for the Mac.
    func handle(_ message: JSON) -> Bool {
        switch message["type"] as? String {
        case "mac-volume":
            if let value = message["value"] as? Double, value.isFinite {
                volume = Float(min(1, max(0, value)))
                if muted, value > 0 { muted = false }
            }
        case "mac-mute":
            if let on = message["on"] as? Bool { muted = on }
        case "mac-display-off":
            let process = Process()
            process.executableURL = URL(fileURLWithPath: "/usr/bin/pmset")
            process.arguments = ["displaysleepnow"]
            try? process.run()
        default:
            return false
        }
        return true
    }

    // MARK: Sound

    private static func output() -> AudioObjectID {
        var address = address(kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal)
        return get(AudioObjectID(kAudioObjectSystemObject), &address, AudioObjectID(kAudioObjectUnknown))
            ?? AudioObjectID(kAudioObjectUnknown)
    }

    private static func get<T: BitwiseCopyable>(_ object: AudioObjectID, _ address: inout AudioObjectPropertyAddress, _ initial: T) -> T? {
        guard object != kAudioObjectUnknown, AudioObjectHasProperty(object, &address) else { return nil }
        var value = initial
        var size = UInt32(MemoryLayout<T>.size)
        return AudioObjectGetPropertyData(object, &address, 0, nil, &size, &value) == noErr ? value : nil
    }

    private static func set<T: BitwiseCopyable>(_ object: AudioObjectID, _ address: inout AudioObjectPropertyAddress, _ value: T) {
        var settable = DarwinBoolean(false)
        guard object != kAudioObjectUnknown, AudioObjectHasProperty(object, &address),
              AudioObjectIsPropertySettable(object, &address, &settable) == noErr, settable.boolValue else { return }
        var value = value
        AudioObjectSetPropertyData(object, &address, 0, nil, UInt32(MemoryLayout<T>.size), &value)
    }

    private(set) var volume: Float? {
        get {
            var address = Self.address(Self.main)
            return Self.get(Self.output(), &address, Float(0))
        }
        set {
            var address = Self.address(Self.main)
            if let newValue { Self.set(Self.output(), &address, newValue) }
        }
    }

    private(set) var muted: Bool {
        get {
            var address = Self.address(kAudioDevicePropertyMute)
            return Self.get(Self.output(), &address, UInt32(0)) == 1
        }
        set {
            var address = Self.address(kAudioDevicePropertyMute)
            Self.set(Self.output(), &address, UInt32(newValue ? 1 : 0))
        }
    }

    // MARK: Battery

    private static func battery() -> (level: Int, pluggedIn: Bool, charging: Bool?, minutes: Int?)? {
        guard let info = IOPSCopyPowerSourcesInfo()?.takeRetainedValue(),
              let sources = IOPSCopyPowerSourcesList(info)?.takeRetainedValue() as? [CFTypeRef] else { return nil }
        for source in sources {
            guard let values = IOPSGetPowerSourceDescription(info, source)?.takeUnretainedValue() as? JSON,
                  values[kIOPSTypeKey] as? String == kIOPSInternalBatteryType,
                  let level = values[kIOPSCurrentCapacityKey] as? Int,
                  let max = values[kIOPSMaxCapacityKey] as? Int, max > 0 else { continue }
            let pluggedIn = values[kIOPSPowerSourceStateKey] as? String == kIOPSACPowerValue
            let charging = values[kIOPSIsChargingKey] as? Bool
            let minutes = pluggedIn
                ? (charging == true ? values[kIOPSTimeToFullChargeKey] as? Int : nil)
                : values[kIOPSTimeToEmptyKey] as? Int
            return (level * 100 / max, pluggedIn, charging, minutes.flatMap { $0 > 0 ? $0 : nil })
        }
        return nil
    }
}
