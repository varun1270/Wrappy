import Foundation
import Network

/// The USB cable, which is much steadier than the Wi-Fi. It is only used if the USB debugging was
/// already allowed on the phone. The connection is the same: encrypted, and only with the paired phone.
final class Cable {
    let endpoint: NWEndpoint
    private let adb: URL, device: String, port: UInt16

    private init(adb: URL, device: String, port: UInt16) {
        self.adb = adb
        self.device = device
        self.port = port
        endpoint = .hostPort(host: "127.0.0.1", port: NWEndpoint.Port(rawValue: port)!)
    }

    func close() {
        DispatchQueue.global().async { [adb, device, port] in
            _ = Self.run(adb, ["-s", device, "forward", "--remove", "tcp:\(port)"])
        }
    }

    /// Give the cable of the phone with this fingerprint, or nil, on the main queue.
    static func find(port: UInt16, identity: MacIdentity, expecting: String, _ handler: @escaping (Cable?) -> Void) {
        DispatchQueue.global(qos: .userInitiated).async {
            var cables: [Cable] = []
            if let adb = executable {
                cables = devices(run(adb, ["devices", "-l"]) ?? "").compactMap { device in
                    run(adb, ["-s", device, "forward", "tcp:0", "tcp:\(port)"])
                        .flatMap { UInt16($0.trimmingCharacters(in: .whitespacesAndNewlines)) }
                        .flatMap { $0 == 0 ? nil : Cable(adb: adb, device: device, port: $0) }
                }
            }
            DispatchQueue.main.async { check(cables[...], identity, expecting, handler) }
        }
    }

    // only the certificate tells which one is the paired phone
    private static func check(_ cables: ArraySlice<Cable>, _ identity: MacIdentity, _ expecting: String,
                              _ handler: @escaping (Cable?) -> Void) {
        guard let cable = cables.first else { return handler(nil) }
        let connection = Connection(to: cable.endpoint, identity: identity, expecting: expecting, queue: .main)
        connection.start { error in
            connection.close()
            if error == nil {
                cables.dropFirst().forEach { $0.close() }
                return handler(cable)
            }
            cable.close()
            check(cables.dropFirst(), identity, expecting, handler)
        }
    }

    /// The serial numbers of the phones connected by USB, in the output of "adb devices -l".
    static func devices(_ output: String) -> [String] {
        output.split(separator: "\n").compactMap { line in
            let words = line.split(whereSeparator: \.isWhitespace)
            guard words.count > 2, words[1] == "device", words.contains(where: { $0.hasPrefix("usb:") }) else { return nil }
            return String(words[0])
        }
    }

    private static var executable: URL? {
        let home = FileManager.default.homeDirectoryForCurrentUser.path
        return [ProcessInfo.processInfo.environment["ADB"], "\(home)/Library/Android/sdk/platform-tools/adb",
                "/opt/homebrew/bin/adb", "/usr/local/bin/adb"].compactMap { $0 }
            .first { FileManager.default.isExecutableFile(atPath: $0) }.map { URL(fileURLWithPath: $0) }
    }

    private static func run(_ program: URL, _ arguments: [String]) -> String? {
        let process = Process(), output = Pipe()
        process.executableURL = program
        process.arguments = arguments
        process.standardOutput = output
        process.standardError = FileHandle.nullDevice
        guard (try? process.run()) != nil else { return nil }
        // a phone which does not answer must not block the display
        let limit = DispatchWorkItem { process.terminate() }
        DispatchQueue.global().asyncAfter(deadline: .now() + 4, execute: limit)
        process.waitUntilExit()
        limit.cancel()
        guard process.terminationStatus == 0 else { return nil }
        return String(decoding: output.fileHandleForReading.availableData, as: UTF8.self)
    }
}
