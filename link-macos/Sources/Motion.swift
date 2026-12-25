import CoreBluetooth
import SwiftUI

struct WiFiReading {
    let rssi: Int

    private var bars: Int {
        switch rssi {
        case (-58)...: 3
        case (-69)...: 2
        case (-78)...: 1
        default: 0
        }
    }

    var strength: String { ["Weak", "Fair", "Good", "Strong"][bars] }
    var symbolValue: Double { Double(bars + 1) / 4 }
}

/// Telemetry for the visible model. It does not invalidate the rest of the phone's pages.
final class PhonePresence: NSObject, ObservableObject, CBCentralManagerDelegate {
    struct Pose: Equatable {
        /// Positive when the top of the phone leans to the right, as seen from its screen.
        let lean: Double
        let pitch: Double
        private let roll: Double?
        private let yaw: Double?

        init?(_ message: JSON) {
            guard let x = message["x"] as? Double, let z = message["z"] as? Double,
                  x.isFinite, z.isFinite else { return nil }
            let y = message["y"] as? Double ?? sqrt(max(0, 1 - x * x - z * z))
            let horizontal = hypot(x, y)
            let magnitude = hypot(horizontal, z)
            guard magnitude.isFinite, magnitude > 0.05 else { return nil }
            lean = -x / magnitude
            pitch = atan2(z, horizontal)
            roll = horizontal / magnitude > 0.22 ? atan2(-x, y) : nil
            // Android's east/north bearing increases clockwise. The renderer's positive yaw turns the face right.
            if let heading = message["headingRadians"] as? Double, heading.isFinite {
                yaw = -heading.remainder(dividingBy: 2 * .pi)
            } else if let heading = message["heading"] as? Double, heading.isFinite {
                yaw = -asin(min(1, max(-1, heading)))
            } else {
                yaw = nil
            }
        }

        var displayPitch: Double {
            // Keep measured angles through 45°. Ease toward 60° so a flat phone still shows its screen.
            let start = Double.pi / 4
            let range = Double.pi / 12
            let magnitude = abs(pitch)
            guard magnitude > start else { return pitch }
            return (pitch < 0 ? -1 : 1) * (start + range * (1 - exp(-(magnitude - start) / range)))
        }

        func roll(near previous: Double) -> Double? {
            roll.map { previous + ($0 - previous).remainder(dividingBy: 2 * .pi) }
        }

        func yaw(near previous: Double) -> Double? {
            yaw.map { previous + ($0 - previous).remainder(dividingBy: 2 * .pi) }
        }
    }

    enum Nearby: Equatable {
        case off, permission, waiting, scanning, phoneUnavailable, macUnavailable

        var label: String {
            switch self {
            case .off: "Off"
            case .permission: "Allow Bluetooth on the Mac"
            case .waiting: "Waiting for the phone"
            case .scanning: "Looking for a signal"
            case .phoneUnavailable: "Check Bluetooth on the phone"
            case .macUnavailable: "Check Bluetooth on the Mac"
            }
        }
    }

    @Published private(set) var pose: Pose?
    @Published private(set) var wifi: Int?
    @Published private(set) var signal: Int?
    @Published private(set) var nearby: Nearby = .off
    var requestNearby: (Bool) -> Void = { _ in }
    private(set) var followsMotion = false
    private(set) var tracksNearby = false
    private var central: CBCentralManager?
    private var beacon: CBUUID?
    private var expiry: Timer?
    private var average: Double?
    private var requested = false
    private var lastReading: TimeInterval = 0
    private var lastPublished: TimeInterval = 0

    var proximity: Double? { signal.map { min(1, max(0, (Double($0) + 92) / 44)) } }

    var proximityLabel: String {
        guard let signal else { return nearby.label }
        return signal >= -62 ? "Very close" : signal >= -76 ? "Nearby" : "Farther away"
    }

    func follow(_ enabled: Bool) {
        followsMotion = enabled
        if !enabled { pose = nil }
    }

    func track(_ enabled: Bool) {
        guard tracksNearby != enabled else { return }
        tracksNearby = enabled
        if enabled {
            nearby = CBCentralManager.authorization == .notDetermined ? .permission : .waiting
            if let central {
                centralManagerDidUpdateState(central)
            } else if CBCentralManager.authorization == .allowedAlways {
                central = CBCentralManager(delegate: self, queue: .main)
            } else if CBCentralManager.authorization != .notDetermined {
                nearby = .macUnavailable
            }
        } else {
            nearby = .off
            request(false)
            clearBeacon()
        }
    }

    func allowBluetooth() {
        guard tracksNearby, central == nil else { return }
        switch CBCentralManager.authorization {
        case .notDetermined, .allowedAlways:
            central = CBCentralManager(delegate: self, queue: .main)
        default:
            nearby = .macUnavailable
        }
    }

    func receivePose(_ message: JSON) {
        guard followsMotion, let next = Pose(message), next != pose else { return }
        pose = next
    }

    func receiveWiFi(_ message: JSON) {
        let next = (message["wifiRssi"] as? Int).flatMap { (-126 ... -1).contains($0) ? $0 : nil }
        if next != wifi { wifi = next }
    }

    func receiveBeacon(_ service: String?) {
        guard tracksNearby, requested else { return }
        guard let service, let uuid = UUID(uuidString: service) else {
            clearBeacon()
            nearby = .phoneUnavailable
            return
        }
        let id = CBUUID(nsuuid: uuid)
        guard id != beacon else { return }
        clearBeacon()
        beacon = id
        if let central { centralManagerDidUpdateState(central) }
    }

    func reset() {
        follow(false)
        track(false)
        wifi = nil
    }

    private func clearBeacon() {
        if central?.isScanning == true { central?.stopScan() }
        expiry?.invalidate()
        expiry = nil
        beacon = nil
        clearSignal()
    }

    private func clearSignal() {
        average = nil
        if signal != nil { signal = nil }
    }

    private func request(_ enabled: Bool) {
        guard requested != enabled else { return }
        requested = enabled
        requestNearby(enabled)
    }

    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        guard tracksNearby else { return }
        guard central.state == .poweredOn else {
            request(false)
            clearBeacon()
            if central.state == .unauthorized || central.state == .unsupported || central.state == .poweredOff {
                nearby = .macUnavailable
            }
            return
        }
        if !requested {
            nearby = .waiting
            request(true)
        }
        guard let beacon, !central.isScanning else { return }
        nearby = .scanning
        central.scanForPeripherals(withServices: [beacon], options: [CBCentralManagerScanOptionAllowDuplicatesKey: true])
        expiry?.invalidate()
        expiry = .scheduledTimer(withTimeInterval: 1, repeats: true) { [weak self] _ in
            guard let self, ProcessInfo.processInfo.systemUptime - self.lastReading > 4 else { return }
            self.clearSignal()
        }
    }

    func centralManager(_ central: CBCentralManager, didDiscover peripheral: CBPeripheral,
                        advertisementData: [String: Any], rssi: NSNumber) {
        guard let beacon, let services = advertisementData[CBAdvertisementDataServiceUUIDsKey] as? [CBUUID],
              services.contains(beacon) else { return }
        sample(rssi.intValue, at: ProcessInfo.processInfo.systemUptime)
    }

    func sample(_ rssi: Int, at time: TimeInterval) {
        guard (-125 ... -1).contains(rssi) else { return }
        let strength = Double(rssi)
        let elapsed = max(0.1, time - lastReading)
        let weight = 1 - exp(-elapsed / 0.9)
        let filtered = average.map { $0 + (strength - $0) * weight } ?? strength
        average = filtered
        lastReading = time
        if signal == nil || time - lastPublished >= 0.2 {
            let reading = Int(filtered.rounded())
            if reading != signal { signal = reading }
            lastPublished = time
        }
    }
}

struct Equalizer: View {
    @Environment(\.accessibilityReduceMotion) private var still

    var body: some View {
        TimelineView(.animation(minimumInterval: 1 / 20, paused: still)) { time in
            bars(time.date.timeIntervalSinceReferenceDate)
        }.accessibilityHidden(true)
    }

    private func bars(_ t: Double) -> some View {
        HStack(alignment: .bottom, spacing: 2) {
            ForEach(0..<4, id: \.self) { Capsule().frame(width: 2.5, height: Self.height($0, t)) }
        }.frame(height: 13, alignment: .bottom)
    }

    private static func height(_ index: Int, _ t: Double) -> CGFloat {
        let speed: Double = 5 + Double(index) * 1.3
        let wave: Double = sin(t * speed + Double(index) * 2)
        return CGFloat(4 + 4.5 * (wave + 1))
    }
}

extension AnyTransition {
    static var arriving: AnyTransition {
        .asymmetric(insertion: .scale(scale: 0.96, anchor: .top).combined(with: .opacity).combined(with: .offset(y: -10)),
                    removal: .offset(x: 40).combined(with: .opacity))
    }
}
