import Foundation
import CoreImage

@main
struct ConnectTests {
    static func main() {
        let devices = parseDevices("List of devices attached\nabc\tdevice product:x model:Pixel_7\nxyz\tunauthorized\n")
        precondition(devices.count == 2 && devices[0].ready && !devices[1].ready)
        precondition(devices[0].serial == "abc" && devices[0].detail.contains("model:Pixel_7"))
        let services = parseServices("List of discovered mdns services\nwrappy-123\t_adb-tls-pairing._tcp\t192.168.1.5:12345\nadb-xyz\t_adb-tls-connect._tcp\t192.168.1.5:54321\n")
        precondition(services.count == 2 && services[0].host == "192.168.1.5")
        precondition(services[1].type == "_adb-tls-connect._tcp")
        precondition(parseServices("bad\tother\tfoo\n").isEmpty)
        precondition(randomHex(16)?.count == 32)
        let payload = "WIFI:T:ADB;S:wrappy-test;P:00112233445566778899aabbccddeeff;;"
        guard let qr = makeQRCode(payload), let data = qr.tiffRepresentation,
              let image = CIImage(data: data),
              let detector = CIDetector(ofType: CIDetectorTypeQRCode,
                                        context: nil,
                                        options: [CIDetectorAccuracy: CIDetectorAccuracyHigh]) else {
            fatalError("QR generator or detector unavailable")
        }
        let white = CIImage(color: .white).cropped(to: image.extent.insetBy(dx: -32, dy: -32))
        let found = detector.features(in: image.composited(over: white))
            .compactMap { ($0 as? CIQRCodeFeature)?.messageString }
        precondition(found.contains(payload))
        let echo = run("/bin/cat", [], input: "hello\n", timeout: 2)
        precondition(echo.code == 0 && echo.output == "hello\n" && !echo.timedOut)
        let started = Date()
        let timeout = run("/bin/sleep", ["5"], timeout: 0.2)
        precondition(timeout.timedOut && Date().timeIntervalSince(started) < 3)
        let token = Cancellation()
        DispatchQueue.global().asyncAfter(deadline: .now() + 0.2) { token.cancel() }
        let cancelledAt = Date()
        _ = run("/bin/sleep", ["5"], timeout: 4, cancellation: token)
        precondition(Date().timeIntervalSince(cancelledAt) < 3)
        print("Connection parsing, input, timeouts and cancellation passed")
    }
}
