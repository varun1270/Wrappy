import AudioToolbox
import Foundation
import IOKit.ps

/// The battery, the volume and the display of this Mac, that a paired phone shows and controls.
final class MacStatus {
    var onChange: () -> Void = {}
    private var device = AudioObjectID(kAudioObjectUnknown)
    private var scheduled = false
    private lazy var listener: AudioObjectPropertyListenerBlock = { [weak self] _, _ in self?.changed() }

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

    /// The message for the phone. Without a battery or a volume (such as the one of an HDMI display), they are absent.
    var message: JSON {
        var message: JSON = ["type": "mac-status", "muted": muted]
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
