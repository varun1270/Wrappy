import CoreLocation
import CoreWLAN
import Foundation

/// Join the hotspot of a phone. Everything is on the main queue, except the network.
final class Hotspot {
    enum State { case off, starting, on }

    enum Failure: Error, Equatable {
        case notFound // yet
        case notAllowed // to know the names of the networks
        case refused(String)
    }

    /// What is done by macOS, replaced by the tests.
    struct Network {
        var join: (_ name: String, _ password: String?) -> Failure?
        var router: () -> String?
        /// The time between two attempts: macOS gives the same result again if it is asked too soon.
        var pause = 2.0
        var timeout = 50.0
    }

    private final class Attempt {}

    private let network: Network
    private let queue = DispatchQueue(label: "wrappy.hotspot")
    private var attempt: Attempt?

    init(_ network: Network = .mac) { self.network = network }

    /// Give the address of the phone once this Mac has joined its hotspot, or what to tell to the user.
    /// The current address of the phone tells if it is already done.
    func join(_ name: String, _ password: String?, phone: String?, _ handler: @escaping (Result<String, Error>) -> Void) {
        let current = Attempt()
        attempt = current
        let network = network
        func finish(_ result: Result<String, Error>) {
            DispatchQueue.main.async {
                guard self.attempt === current else { return }
                self.attempt = nil
                handler(result)
            }
        }
        queue.async {
            let before = network.router()
            if let before, before == phone { return finish(.success(before)) }
            let end = Date().addingTimeInterval(network.timeout)
            var last = Failure.notFound, refusals = 0
            while Date() < end, DispatchQueue.main.sync(execute: { self.attempt === current }) {
                if let failure = network.join(name, password) {
                    last = failure
                    if case .refused = failure { refusals += 1 }
                    if refusals == 2 { break } // it would be refused again
                } else if let router = Self.wait(for: network, other: before) ?? (phone == nil ? network.router() : nil) {
                    // without a connection to the phone, this Mac may already have been on its hotspot
                    return finish(.success(router))
                } else {
                    last = .refused("no address was received")
                }
                Thread.sleep(forTimeInterval: network.pause)
            }
            finish(.failure(LinkError(Self.explain(last))))
        }
    }

    func cancel() { attempt = nil }

    /// Tell if this Mac is not on this network anymore.
    func left(_ router: String, _ handler: @escaping (Bool) -> Void) {
        let network = network
        queue.async {
            let now = network.router()
            DispatchQueue.main.async { handler(now != router) }
        }
    }

    private static func wait(for network: Network, other: String?) -> String? {
        for _ in 0..<40 {
            if let router = network.router(), router != other { return router }
            Thread.sleep(forTimeInterval: min(0.25, network.pause))
        }
        return nil
    }

    static func explain(_ failure: Failure) -> String {
        switch failure {
        case .notFound: "The hotspot of the phone was not found. Check that it is on, and its name in the settings."
        case .notAllowed: "Allow Wrappy Link in System Settings, Privacy & Security, Location Services: macOS requires it to join a hotspot which has a password."
        case .refused(let reason): "This Mac could not join the hotspot (\(reason)). Check its password in the settings."
        }
    }

    // MARK: Password

    /// Readable by the user only, as the key of this Mac.
    static func password(_ folder: URL, _ phone: String) -> String? {
        (try? String(contentsOf: file(folder, phone), encoding: .utf8)).flatMap { $0.isEmpty ? nil : $0 }
    }

    static func save(_ password: String?, _ folder: URL, _ phone: String) throws {
        let file = file(folder, phone), files = FileManager.default
        if files.fileExists(atPath: file.path) { try files.removeItem(at: file) }
        guard let password, !password.isEmpty else { return }
        guard files.createFile(atPath: file.path, contents: Data(password.utf8), attributes: [.posixPermissions: 0o600])
        else { throw LinkError("The password could not be saved") }
    }

    private static func file(_ folder: URL, _ phone: String) -> URL {
        folder.appendingPathComponent("hotspot-\(phone)")
    }
}

extension Hotspot.Network {
    static let mac = Hotspot.Network(join: join, router: router)

    private static let location = CLLocationManager()
    private static var interface: CWInterface? { CWWiFiClient.shared().interface() }

    private static func run(_ program: String, _ arguments: [String]) -> String {
        let process = Process(), pipe = Pipe()
        process.executableURL = URL(fileURLWithPath: program)
        process.arguments = arguments
        process.standardOutput = pipe
        process.standardError = pipe
        guard (try? process.run()) != nil else { return "\(program) could not be started" }
        let data = pipe.fileHandleForReading.readDataToEndOfFile()
        process.waitUntilExit()
        return String(decoding: data, as: UTF8.self).trimmingCharacters(in: .whitespacesAndNewlines)
    }

    private static func join(_ name: String, _ password: String?) -> Hotspot.Failure? {
        guard let interface, let device = interface.interfaceName else { return .refused("this Mac has no Wi-Fi") }
        if !interface.powerOn() { try? interface.setPower(true) }
        guard let password else {
            // it does not need any permission
            let error = run("/usr/sbin/networksetup", ["-setairportnetwork", device, name])
            return error.isEmpty ? nil : error.hasPrefix("Could not find") ? .notFound : .refused(error)
        }
        // never by networksetup: the other programs of this Mac could see the password
        switch DispatchQueue.main.sync(execute: { location.authorizationStatus }) {
        case .authorizedAlways: break
        case .notDetermined:
            DispatchQueue.main.async { location.requestWhenInUseAuthorization() }
            return .notAllowed
        default: return .notAllowed
        }
        guard let found = (try? interface.scanForNetworks(withName: name))?.max(by: { $0.rssiValue < $1.rssiValue })
        else { return .notFound }
        do {
            try interface.associate(to: found, password: password)
            return nil
        } catch {
            return .refused(error.localizedDescription)
        }
    }

    private static func router() -> String? {
        guard let device = interface?.interfaceName else { return nil }
        let address = run("/usr/sbin/ipconfig", ["getoption", device, "router"])
        return address.isEmpty ? nil : address
    }
}
