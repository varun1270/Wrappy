import Foundation
import Network
import Security

typealias JSON = [String: Any]

/// A TLS 1.3 connection to a phone, or a local connection to a Wrappy window.
///
/// All the callbacks are called on the queue.
final class Connection {
    let raw: NWConnection
    let queue: DispatchQueue
    /// The fingerprint of the certificate of the phone.
    private(set) var peer: String?
    private var buffer = Data()
    private var closed = false

    init(_ raw: NWConnection, queue: DispatchQueue) {
        self.raw = raw
        self.queue = queue
    }

    /// Accept only the phone whose certificate has the expected fingerprint. During the
    /// pairing, it is not known yet (nil): the phone must then give its proof.
    init(to endpoint: NWEndpoint, identity: MacIdentity, expecting: String?, queue: DispatchQueue) {
        self.queue = queue
        let tls = NWProtocolTLS.Options()
        let options = tls.securityProtocolOptions
        sec_protocol_options_set_min_tls_protocol_version(options, .TLSv13)
        sec_protocol_options_set_max_tls_protocol_version(options, .TLSv13)
        // a resumed session would not check the certificate
        sec_protocol_options_set_tls_resumption_enabled(options, false)
        sec_protocol_options_set_tls_tickets_enabled(options, false)
        if let local = sec_identity_create(identity.identity) {
            sec_protocol_options_set_local_identity(options, local)
        }
        final class Box { var peer: String? }
        let box = Box()
        sec_protocol_options_set_verify_block(options, { _, trust, done in
            let reference = sec_trust_copy_ref(trust).takeRetainedValue()
            guard let chain = SecTrustCopyCertificateChain(reference) as? [SecCertificate],
                  let first = chain.first else { return done(false) }
            let found = fingerprint(SecCertificateCopyData(first) as Data)
            box.peer = found
            done(expecting == nil || expecting == found)
        }, queue)
        let tcp = NWProtocolTCP.Options()
        tcp.noDelay = true
        tcp.connectionTimeout = 6
        tcp.enableKeepalive = true
        tcp.keepaliveIdle = 15
        raw = NWConnection(to: endpoint, using: NWParameters(tls: tls, tcp: tcp))
        peerSource = { box.peer }
    }

    /// The address of the phone, to connect to it again.
    var address: String? {
        guard case .hostPort(let host, let port)? = raw.currentPath?.remoteEndpoint else { return nil }
        let text = "\(host)".split(separator: "%")[0]
        return text.contains(":") ? "[\(text)]:\(port)" : "\(text):\(port)"
    }

    private var peerSource: () -> String? = { nil }

    /// Call the handler once: with nil if it is connected, or an error.
    func start(_ handler: @escaping (Error?) -> Void) {
        var pending: ((Error?) -> Void)? = handler
        func finish(_ error: Error?) {
            let handler = pending
            pending = nil
            handler?(error)
        }
        raw.stateUpdateHandler = { [weak self] state in
            guard let self else { return }
            switch state {
            case .ready:
                self.peer = self.peerSource()
                finish(nil)
            case .failed(let error), .waiting(let error):
                self.close()
                finish(error)
            case .cancelled:
                finish(LinkError("Cancelled"))
            default:
                break
            }
        }
        raw.start(queue: queue)
        queue.asyncAfter(deadline: .now() + 8) { [weak self] in
            if pending != nil {
                self?.close()
                finish(LinkError("The phone did not answer"))
            }
        }
    }

    func close() {
        if !closed {
            closed = true
            raw.cancel()
        }
    }

    func send(_ data: Data, _ done: ((Error?) -> Void)? = nil) {
        raw.send(content: data, completion: .contentProcessed { done?($0) })
    }

    func send(_ json: JSON, _ done: ((Error?) -> Void)? = nil) {
        guard var data = try? JSONSerialization.data(withJSONObject: json) else {
            done?(LinkError("Invalid message"))
            return
        }
        data.append(10)
        send(data, done)
    }

    /// Give what is available, or nil at the end.
    func read(_ handler: @escaping (Data?) -> Void) {
        if !buffer.isEmpty {
            let data = buffer
            buffer = Data()
            handler(data)
            return
        }
        raw.receive(minimumIncompleteLength: 1, maximumLength: 1 << 18) { data, _, _, _ in
            handler(data?.isEmpty == false ? data : nil)
        }
    }

    /// Give exactly this number of bytes, or nil.
    func read(exactly count: Int, _ handler: @escaping (Data?) -> Void) {
        if buffer.count >= count {
            let data = Data(buffer.prefix(count))
            buffer = Data(buffer.dropFirst(count))
            handler(data)
            return
        }
        fill { ok in ok ? self.read(exactly: count, handler) : handler(nil) }
    }

    /// Give the next line, or nil at the end.
    func readLine(max: Int = 1 << 24, _ handler: @escaping (JSON?) -> Void) {
        if let end = buffer.firstIndex(of: 10) {
            let line = Data(buffer[buffer.startIndex..<end])
            buffer = Data(buffer[(end + 1)...])
            handler((try? JSONSerialization.jsonObject(with: line)) as? JSON)
            return
        }
        guard buffer.count < max else { return handler(nil) }
        fill { ok in ok ? self.readLine(max: max, handler) : handler(nil) }
    }

    private func fill(_ handler: @escaping (Bool) -> Void) {
        raw.receive(minimumIncompleteLength: 1, maximumLength: 1 << 18) { data, _, _, _ in
            guard let data, !data.isEmpty else { return handler(false) }
            self.buffer.append(data)
            handler(true)
        }
    }

    /// Copy everything to another connection, at the speed it accepts.
    func pipe(to other: Connection, end: @escaping () -> Void) {
        read { data in
            guard let data else { return end() }
            other.send(data) { error in
                if error != nil { return end() }
                self.pipe(to: other, end: end)
            }
        }
    }
}

/// "host", "host:port" or "[IPv6]:port".
func parseAddress(_ text: String) -> NWEndpoint? {
    let text = text.trimmingCharacters(in: .whitespaces)
    var host = text, port = "47150"
    if text.hasPrefix("["), let end = text.firstIndex(of: "]") {
        host = String(text[text.index(after: text.startIndex)..<end])
        let rest = text[text.index(after: end)...]
        if rest.hasPrefix(":") { port = String(rest.dropFirst()) }
    } else if text.filter({ $0 == ":" }).count == 1 {
        let parts = text.split(separator: ":", omittingEmptySubsequences: false)
        host = String(parts[0])
        port = String(parts[1])
    }
    guard !host.isEmpty, !host.contains(" "), let number = UInt16(port), number != 0 else { return nil }
    return .hostPort(host: NWEndpoint.Host(host), port: NWEndpoint.Port(rawValue: number)!)
}
