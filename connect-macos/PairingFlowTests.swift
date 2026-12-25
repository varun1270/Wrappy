import AppKit
import CoreImage
import Foundation

@main
struct PairingFlowTests {
    static func main() throws {
        let dir = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: dir) }
        let script = dir.appendingPathComponent("adb")
        let shell = """
        #!/bin/sh
        case "$1" in
          devices)
            printf 'List of devices attached\\n'
            if [ -f "$WRAPPY_MOCK_DIR/connected" ]; then
              printf 'phone-01._adb-tls-connect._tcp\\tdevice product:test model:TestPhone\\n'
            fi ;;
          mdns)
            if [ -f "$WRAPPY_MOCK_DIR/paired" ]; then
              printf 'phone-01\\t_adb-tls-connect._tcp\\t192.168.40.2:34567\\n'
            elif [ -f "$WRAPPY_MOCK_DIR/name" ]; then
              printf '%s\\t_adb-tls-pairing._tcp\\t192.168.40.2:45678\\n' "$(cat "$WRAPPY_MOCK_DIR/name")"
            fi ;;
          pair)
            IFS= read -r secret
            if [ "$secret" != "$(cat "$WRAPPY_MOCK_DIR/password")" ]; then exit 1; fi
            touch "$WRAPPY_MOCK_DIR/paired"
            printf 'Successfully paired to %s\\n' "$2" ;;
          connect)
            touch "$WRAPPY_MOCK_DIR/connected"
            printf 'connected to %s\\n' "$2" ;;
        esac
        """
        try shell.write(to: script, atomically: true, encoding: .utf8)
        try FileManager.default.setAttributes([.posixPermissions: 0o700], ofItemAtPath: script.path)
        setenv("ADB", script.path, 1)
        setenv("WRAPPY_MOCK_DIR", dir.path, 1)
        setenv("WRAPPY_APP_PATH", dir.appendingPathComponent("not-installed.app").path, 1)
        let model = ConnectModel()
        model.startPairing()
        guard let qr = model.qr, let tiff = qr.tiffRepresentation,
              let image = CIImage(data: tiff),
              let detector = CIDetector(ofType: CIDetectorTypeQRCode, context: nil,
                                        options: [CIDetectorAccuracy: CIDetectorAccuracyHigh]) else {
            fatalError("Could not inspect pairing QR")
        }
        let white = CIImage(color: .white).cropped(to: image.extent.insetBy(dx: -32, dy: -32))
        guard let value = detector.features(in: image.composited(over: white))
                .compactMap({ ($0 as? CIQRCodeFeature)?.messageString }).first else {
            fatalError("Pairing QR did not decode")
        }
        let fields = value.split(separator: ";")
        guard let name = fields.first(where: { $0.hasPrefix("S:") }),
              let password = fields.first(where: { $0.hasPrefix("P:") }) else {
            fatalError("Pairing QR fields missing")
        }
        try String(name.dropFirst(2)).write(to: dir.appendingPathComponent("name"), atomically: true, encoding: .utf8)
        try String(password.dropFirst(2)).write(to: dir.appendingPathComponent("password"), atomically: true, encoding: .utf8)
        let deadline = Date().addingTimeInterval(12)
        while Date() < deadline && model.showPairing {
            RunLoop.current.run(until: Date().addingTimeInterval(0.1))
        }
        precondition(!model.showPairing, "Pairing did not reach connected state")
        precondition(model.devices.contains(where: { $0.serial == "phone-01._adb-tls-connect._tcp" && $0.ready }))
        try FileManager.default.removeItem(at: dir.appendingPathComponent("connected"))
        let reconnectDeadline = Date().addingTimeInterval(12)
        var sawReconnect = false
        while Date() < reconnectDeadline {
            RunLoop.current.run(until: Date().addingTimeInterval(0.1))
            if model.reconnecting { sawReconnect = true }
            if sawReconnect && !model.reconnecting
                    && FileManager.default.fileExists(atPath: dir.appendingPathComponent("connected").path) {
                break
            }
        }
        precondition(sawReconnect && !model.reconnecting, "Automatic reconnection did not complete")
        print("Simulated scan, pairing, connection and reconnection passed")
    }
}
