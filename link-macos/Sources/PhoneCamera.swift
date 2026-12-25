import CoreVideo
import Foundation
import Network
import os

/// What the user chose for the camera of a phone.
struct CameraSettings: Codable, Equatable {
    var lens: String?
    var zoom = 1.0
    var exposure = 0.0 // from -1 to 1
    var mirrored = false
    var framed = false
    var microphone = false

    init() {}

    // a setting added later must not make the saved ones unreadable
    init(from decoder: Decoder) throws {
        let values = try decoder.container(keyedBy: CodingKeys.self)
        lens = try? values.decode(String.self, forKey: .lens)
        zoom = (try? values.decode(Double.self, forKey: .zoom)) ?? 1
        exposure = (try? values.decode(Double.self, forKey: .exposure)) ?? 0
        mirrored = (try? values.decode(Bool.self, forKey: .mirrored)) ?? false
        framed = (try? values.decode(Bool.self, forKey: .framed)) ?? false
        microphone = (try? values.decode(Bool.self, forKey: .microphone)) ?? false
    }
}

/// The phone as the webcam and the microphone of this Mac. Everything is on the main queue.
///
/// The user turns it on once. Then the phone only opens its camera while an app of the Mac shows "Wrappy Camera", or
/// while its page is visible, and its microphone while an app listens to "Wrappy Microphone".
final class PhoneCamera: ObservableObject {
    enum State: Equatable {
        case off
        case asking // the phone
        case ready // no app uses it
        case starting
        case live(usb: Bool)
        case waiting(String) // it is tried again
    }

    /// What it needs from this Mac, replaced by the tests.
    struct System {
        static var standard = System()

        var cameraUsed: () -> Bool? = { WebcamOutput.isUsed } // nil if it is not installed
        var microphoneUsed: () -> Bool = { MicrophoneOutput.isUsed }
        var showPicture: () -> ((CVPixelBuffer) -> Void)? = { (try? WebcamOutput()).map { output in { output.show($0) } } }
        var playSound: () -> (([Float]) -> Void)? = { (try? MicrophoneOutput()).map { output in { output.play($0) } } }
        var findCable: (UInt16, MacIdentity, String, @escaping (Cable?) -> Void) -> Void = {
            Cable.find(port: $0, identity: $1, expecting: $2, $3)
        }
    }

    @Published private(set) var state = State.off
    @Published private(set) var lenses: [Lens] = []
    @Published private(set) var lens = "" // in use
    @Published private(set) var listening = false // an app hears the phone
    @Published private(set) var installed = true
    @Published var settings: CameraSettings {
        didSet {
            guard settings != oldValue else { return }
            webcam?.set(mirrored: settings.mirrored, framed: settings.framed)
            changed()
            if settings.lens != oldValue.lens || settings.framed != oldValue.framed && usb { webcam?.stop() } // opened again
            if settings.microphone != oldValue.microphone, isOn { ask() } // Android may have to allow it
            check()
        }
    }
    /// Its page is visible.
    var watching = false { didSet { if watching != oldValue { check() } } }
    var onPicture: ((CVPixelBuffer) -> Void)?

    var onSettings: (CameraSettings) -> Void = { _ in }
    /// The light is off when the camera is opened or closed.
    var onLightOff: () -> Void = {}
    var onMessage: (String) -> Void = { _ in }
    var send: (JSON) -> Void = { _ in }
    /// The address of the phone, if it is connected, and its port.
    var place: () -> (endpoint: NWEndpoint, port: UInt16)? = { nil }

    private let phone: String
    private let identity: MacIdentity
    private let system: System
    private let queue = DispatchQueue(label: "camera-use", qos: .utility)
    private var timer: Timer?
    private var asked: UUID?
    private var ready = false // the phone allows it
    private var opening = false
    private var usb = false
    private var webcam: Webcam?
    private var microphone: Microphone?
    private var cameraNeeded = -100.0, microphoneNeeded = -100.0 // when it was needed for the last time
    private var cameraRetry = 0.0, microphoneRetry = 0.0
    private var failures = 0
    private var changing = false
    /// An app often closes the camera for a moment, such as to change its size.
    private static let patience = 4.0

    init(_ settings: CameraSettings, phone: String, identity: MacIdentity, system: System = System()) {
        self.settings = settings
        self.phone = phone
        self.identity = identity
        self.system = system
    }

    var isOn: Bool { state != .off }

    // MARK: Turn it on and off

    func start() {
        guard !isOn else { return }
        state = .asking
        failures = 0
        ask()
        timer = .scheduledTimer(withTimeInterval: 1, repeats: true) { [weak self] _ in self?.check() }
    }

    func stop() {
        guard isOn else { return }
        end()
        send(["type": "camera-stop"])
    }

    private func end() {
        timer?.invalidate()
        timer = nil
        asked = nil
        ready = false
        state = .off
        webcam?.stop()
        microphone?.stop()
    }

    private func ask() {
        let request = UUID()
        asked = request
        send(values.merging(["type": "camera"]) { $1 })
        DispatchQueue.main.asyncAfter(deadline: .now() + 60) { [weak self] in
            guard let self, self.asked == request, self.state == .asking else { return }
            self.stop()
            self.onMessage("The webcam did not start. Tap the notification of Wrappy Link on your phone, then try again.")
        }
    }

    /// The phone is connected, maybe again: it may have forgotten, or still wait for a webcam which was turned off.
    func phoneConnected() { isOn ? ask() : send(["type": "camera-stop"]) }

    func handle(_ type: String) {
        if type == "camera-end" { return end() }
        guard isOn else { return send(["type": "camera-stop"]) }
        asked = nil
        ready = true
        if state == .asking { state = .ready }
        check()
    }

    private var values: JSON {
        var values: JSON = ["zoom": settings.zoom, "exposure": settings.exposure,
                            "microphone": settings.microphone]
        if let lens = settings.lens { values["lens"] = lens }
        return values
    }

    // a slider changes them many times in a second
    private func changed() {
        guard !changing else { return }
        changing = true
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.08) { [weak self] in
            guard let self else { return }
            self.changing = false
            self.onSettings(self.settings)
            if self.isOn { self.send(self.values.merging(["type": "camera-set"]) { $1 }) }
        }
    }

    // MARK: Only while it is used

    func check() {
        guard isOn else {
            queue.async { [weak self, system] in
                let installed = system.cameraUsed() != nil
                DispatchQueue.main.async { if self?.installed != installed { self?.installed = installed } }
            }
            return
        }
        let wantsSound = settings.microphone
        queue.async { [weak self, system] in
            let camera = system.cameraUsed(), sound = wantsSound && system.microphoneUsed()
            DispatchQueue.main.async { self?.update(camera, sound) }
        }
    }

    private func update(_ camera: Bool?, _ sound: Bool) {
        if installed != (camera != nil) { installed = camera != nil }
        guard isOn, ready else { return }
        let now = ProcessInfo.processInfo.systemUptime
        if watching || camera == true { cameraNeeded = now }
        if sound { microphoneNeeded = now }
        if now - cameraNeeded < 0.5 {
            if webcam == nil, !opening, now >= cameraRetry { openCamera() }
        } else if now - cameraNeeded > Self.patience {
            webcam?.stop()
            if case .waiting = state { state = .ready }
        }
        if now - microphoneNeeded < 0.5 {
            if microphone == nil, now >= microphoneRetry { openMicrophone() }
        } else if now - microphoneNeeded > Self.patience || !settings.microphone {
            microphone?.stop()
        }
    }

    // MARK: Camera

    private func openCamera() {
        guard let place = place() else { return state = .waiting("The phone is not connected") }
        opening = true
        if state == .ready { state = .starting }
        system.findCable(place.port, identity, phone) { [weak self] cable in
            guard let self else { return cable?.close() ?? () }
            self.opening = false
            guard self.isOn, self.webcam == nil else { return cable?.close() ?? () }
            self.openCamera(cable?.endpoint ?? place.endpoint, cable, place.port)
        }
    }

    private func openCamera(_ endpoint: NWEndpoint, _ cable: Cable?, _ port: UInt16) {
        let phone = phone, identity = identity
        // more than what is shown when it is cropped, which is too much for some Wi-Fi
        let request = values.merging(["detail": settings.framed && cable != nil]) { $1 }
        let webcam = Webcam(request) { Connection(to: endpoint, identity: identity, expecting: phone, queue: $0) }
        let show = system.showPicture()
        webcam.set(mirrored: settings.mirrored, framed: settings.framed)
        webcam.onFrame = { [weak self] picture in
            show?(picture)
            DispatchQueue.main.async { self?.onPicture?(picture) }
        }
        webcam.onLenses = { [weak self, weak webcam] lenses, lens in
            guard let self, let webcam, self.webcam === webcam else { return }
            self.lenses = lenses
            self.lens = lens
        }
        webcam.onStart = { [weak self, weak webcam] in
            guard let self, let webcam, self.webcam === webcam else { return }
            self.failures = 0
            self.usb = cable != nil
            self.state = .live(usb: cable != nil)
            self.onLightOff()
            if cable == nil { self.waitForCable(webcam, port) }
        }
        webcam.onEnd = { [weak self] reason in
            cable?.close()
            guard let self else { return }
            self.webcam = nil
            self.usb = false
            self.onLightOff()
            Logger(subsystem: "com.wrappy.link", category: "camera").notice("""
                \(String(describing: reason), privacy: .public), \(cable == nil ? "Wi-Fi" : "USB", privacy: .public)
                """)
            guard self.isOn else { return }
            switch reason {
            case .stopped:
                self.state = .ready
            case .gone: // the phone has forgotten it
                self.ready = false
                self.state = .asking
                return self.ask()
            case .lost(let error):
                self.failures += 1
                self.state = .waiting(error ?? "The connection is lost")
                // another app may use the camera for a long time, such as for a call
                self.cameraRetry = ProcessInfo.processInfo.systemUptime + (self.failures < 5 ? 1 : 3)
            }
            self.check()
        }
        self.webcam = webcam
        webcam.start()
    }

    // the cable was connected while the Wi-Fi is used: change to it, as for the display
    private func waitForCable(_ webcam: Webcam, _ port: UInt16) {
        DispatchQueue.main.asyncAfter(deadline: .now() + 5) { [weak self, weak webcam] in
            guard let self, let webcam, self.webcam === webcam else { return }
            self.system.findCable(port, self.identity, self.phone) { [weak self, weak webcam] cable in
                cable?.close() // it is found again, once this connection has ended
                guard let self, let webcam, self.webcam === webcam else { return }
                cable == nil ? self.waitForCable(webcam, port) : webcam.stop()
            }
        }
    }

    // MARK: Microphone

    private func openMicrophone() {
        guard let place = place(), let play = system.playSound() else { return }
        let phone = phone, identity = identity
        let microphone = Microphone { Connection(to: place.endpoint, identity: identity, expecting: phone, queue: $0) }
        microphone.onSound = play
        microphone.onEnd = { [weak self] error in
            guard let self else { return }
            self.microphone = nil
            self.listening = false
            guard let error else { return }
            self.microphoneRetry = ProcessInfo.processInfo.systemUptime + 3
            Logger(subsystem: "com.wrappy.link", category: "camera").notice("microphone: \(error, privacy: .public)")
        }
        self.microphone = microphone
        listening = true
        microphone.start()
    }
}
