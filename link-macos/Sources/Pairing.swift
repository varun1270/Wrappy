import Foundation
import Network

/// Wait for the phone which scans the code of this Mac.
///
/// The phone only answers to the Mac whose certificate is in the code; it is trusted if it
/// proves that it knows the secret of the code, which is used once and expires.
final class Pairing: ObservableObject {
    static let duration = 180.0

    let code: String
    let expiration = Date().addingTimeInterval(duration)
    private let secret: String
    private let identity: MacIdentity
    private let done: (Phone.Saved) -> Void
    private var trying = Set<String>()
    private var finished = false

    init(identity: MacIdentity, name: String, done: @escaping (Phone.Saved) -> Void) throws {
        secret = try randomSecret(16)
        self.identity = identity
        self.done = done
        let name = name.replacingOccurrences(of: "\n", with: " ").prefix(40)
        code = "WRAPPYLINK:1:\(identity.fingerprint):\(secret):\(name)"
    }

    var expired: Bool { Date() > expiration }

    func cancel() { finished = true }

    /// To be called regularly with the phones found on the network.
    func attempt(_ endpoints: [NWEndpoint]) {
        for endpoint in endpoints where trying.insert("\(endpoint)").inserted {
            attempt(endpoint) { [weak self] in self?.trying.remove("\(endpoint)") }
        }
    }

    private func attempt(_ endpoint: NWEndpoint, end: @escaping () -> Void) {
        let connection = Connection(to: endpoint, identity: identity, expecting: nil, queue: .main)
        func stop() {
            connection.close()
            end()
        }
        connection.start { error in
            guard error == nil, let phone = connection.peer else { return stop() }
            connection.send(["open": "pair"])
            connection.readLine(max: 1 << 14) { [weak self] answer in
                guard let self, !self.finished, !self.expired, let proof = answer?["proof"] as? String,
                      sameSecret(proof, pairingProof(secret: self.secret, phone: phone,
                                                     mac: self.identity.fingerprint)) else { return stop() }
                connection.send(["ok": true])
                connection.readLine(max: 1 << 14) { confirmation in
                    defer { stop() }
                    guard confirmation?["ok"] as? Bool == true, !self.finished else { return }
                    self.finished = true
                    self.done(Phone.Saved(fingerprint: phone,
                                          name: String((answer?["name"] as? String ?? "Phone").prefix(60)),
                                          address: connection.address))
                }
            }
        }
    }
}
