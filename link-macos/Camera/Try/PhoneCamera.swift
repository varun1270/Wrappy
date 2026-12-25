import CoreImage
import Foundation
import Network
import os

/// Use the camera of the phone paired with Wrappy Link, with the key of Wrappy Link.
final class PhoneCamera: ObservableObject {
    private struct Saved: Decodable { let fingerprint: String, name: String, address: String? }

    @Published private(set) var state: String?
    private let log = Logger(subsystem: "com.wrappy.link", category: "camera")
    private var main: Connection?
    private var webcam: Webcam?
    private var output: WebcamOutput?
    private var cable: Cable?
    private var timer: Timer?

    func start() {
        stop()
        do {
            let folder = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
                .appendingPathComponent("Wrappy Link")
            guard FileManager.default.fileExists(atPath: folder.appendingPathComponent("identity.p12").path),
                  let data = UserDefaults(suiteName: "com.wrappy.link")?.data(forKey: "phones"),
                  let phone = try JSONDecoder().decode([Saved].self, from: data).first, let address = phone.address,
                  let endpoint = parseAddress(address) else { throw LinkError("Pair a phone in Wrappy Link first") }
            let identity = try MacIdentity.load(folder: folder)
            output = try WebcamOutput()
            tell("Connecting to \(phone.name)…")
            guard case .hostPort(_, let port) = endpoint else { return }
            Cable.find(port: port.rawValue, identity: identity, expecting: phone.fingerprint) { cable in
                self.cable = cable
                self.connect(cable?.endpoint ?? endpoint, identity, phone.fingerprint)
            }
        } catch {
            tell(error.localizedDescription)
        }
    }

    func stop() {
        timer?.invalidate()
        main?.send(["type": "camera-stop"])
        webcam?.stop()
        (webcam, output) = (nil, nil)
        // once the message is sent
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.5) { [main, cable] in
            main?.close()
            cable?.close()
        }
        (main, cable) = (nil, nil)
    }

    /// Without a phone, to check what the camera does with the pictures.
    func showColors() {
        stop()
        do {
            let output = try WebcamOutput()
            self.output = output
            var buffer: CVPixelBuffer?
            CVPixelBufferCreate(nil, WebcamPicture.width, WebcamPicture.height, kCVPixelFormatType_32BGRA,
                                [kCVPixelBufferIOSurfacePropertiesKey: [:] as CFDictionary] as CFDictionary, &buffer)
            guard let buffer else { return }
            CIContext().render(CIImage(color: CIColor(red: 0.1, green: 0.4, blue: 1)), to: buffer)
            tell("Showing a color")
            var count = 0
            timer = .scheduledTimer(withTimeInterval: 1 / 30, repeats: true) { _ in
                output.show(buffer)
                count += 1
                if count == 150 { self.tell("150 pictures given, \(output.skipped) skipped") }
            }
        } catch {
            tell(error.localizedDescription)
        }
    }

    private func connect(_ endpoint: NWEndpoint, _ identity: MacIdentity, _ fingerprint: String) {
        let main = Connection(to: endpoint, identity: identity, expecting: fingerprint, queue: .main)
        self.main = main
        main.start { error in
            if let error { return self.tell(error.localizedDescription) }
            main.send(["open": "main"])
            main.send(["type": "camera"])
            self.timer = .scheduledTimer(withTimeInterval: 15, repeats: true) { _ in main.send(["type": "ping"]) }
            self.receive(main) { Connection(to: endpoint, identity: identity, expecting: fingerprint, queue: $0) }
        }
    }

    private func receive(_ main: Connection, _ open: @escaping (DispatchQueue) -> Connection) {
        main.readLine { message in
            guard main === self.main else { return }
            guard let message else { return self.tell("The phone is not connected") }
            switch message["type"] as? String {
            case "camera-ready": self.show(open)
            case "camera-end": self.tell("Stopped on the phone")
            case "message": self.tell(message["text"] as? String ?? "")
            default: break
            }
            self.receive(main, open)
        }
    }

    private func show(_ open: (DispatchQueue) -> Connection) {
        guard webcam == nil, let output else { return }
        let webcam = Webcam(open: open)
        self.webcam = webcam
        webcam.onFrame = { output.show($0) }
        webcam.onStart = { self.tell("The camera of the phone is on, by \(self.cable == nil ? "Wi-Fi" : "USB")") }
        webcam.onEnd = { [weak webcam] reason in
            guard let webcam, self.webcam === webcam else { return }
            (self.webcam, self.output) = (nil, nil) // the camera shows its logo again
            self.tell("Ended: \(reason), \(webcam.frames) frames, \(output.skipped) skipped")
        }
        webcam.start()
    }

    private func tell(_ text: String) {
        state = text
        log.notice("\(text, privacy: .public)")
    }
}
