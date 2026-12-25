import Foundation
import Network

/// A Wrappy window which shows the screen of a phone.
///
/// Wrappy connects to a port of this Mac only, with a secret given in its environment. Each
/// of its streams is copied to an encrypted connection to the phone.
final class Mirror {
    private let queue = DispatchQueue(label: "mirror")
    private let secret: String
    private let open: (DispatchQueue) -> Connection?
    private let listener: NWListener
    private var used = Set<UInt8>()
    private var connections: [Connection] = []
    private var process: Process?
    private var stopped = false

    /// Called on the main queue.
    var onDroppedFile: (URL) -> Void = { _ in }
    var onEnd: (String?) -> Void = { _ in }

    init(open: @escaping (DispatchQueue) -> Connection?) throws {
        secret = try randomSecret(16)
        self.open = open
        let parameters = NWParameters.tcp
        (parameters.defaultProtocolStack.transportProtocol as? NWProtocolTCP.Options)?.noDelay = true
        parameters.requiredLocalEndpoint = .hostPort(host: "127.0.0.1", port: .any)
        listener = try NWListener(using: parameters)
    }

    func start(executable: URL, resources: URL, title: String, arguments: [String] = []) {
        listener.newConnectionHandler = { [weak self] raw in self?.accept(raw) }
        listener.stateUpdateHandler = { [weak self] state in
            guard let self else { return }
            switch state {
            case .ready:
                self.launch(executable, resources, title, arguments)
            case .failed(let error):
                self.end(error.localizedDescription)
            default:
                break
            }
        }
        listener.start(queue: queue)
    }

    func stop() {
        queue.async {
            if let process = self.process, process.isRunning {
                process.terminate() // onEnd is called once it has exited
            } else {
                self.end(nil)
            }
        }
    }

    private func end(_ error: String?) {
        guard !stopped else { return }
        stopped = true
        listener.cancel()
        connections.forEach { $0.close() }
        connections = []
        DispatchQueue.main.async { self.onEnd(error) }
    }

    private func launch(_ executable: URL, _ resources: URL, _ title: String, _ arguments: [String]) {
        guard process == nil, !stopped, let port = listener.port else { return }
        let process = Process()
        process.executableURL = executable
        process.arguments = ["--phone-3d", "--link=\(port.rawValue)", "--prefer-text",
                             "--window-title=\(title)"] + arguments
        process.environment = ProcessInfo.processInfo.environment.merging([
            "WRAPPY_LINK_TOKEN": secret,
            "WRAPPY_ICON_DIR": resources.path,
        ]) { $1 }
        let output = Pipe()
        var pending = Data()
        var errors: [String] = []
        output.fileHandleForReading.readabilityHandler = { [weak self] handle in
            let data = handle.availableData
            if data.isEmpty { handle.readabilityHandler = nil }
            self?.queue.async {
                pending.append(data)
                while let end = pending.firstIndex(of: 10) {
                    let line = String(decoding: pending[pending.startIndex..<end], as: UTF8.self)
                    pending = Data(pending[(end + 1)...])
                    if line.hasPrefix("link-file:") {
                        let file = URL(fileURLWithPath: String(line.dropFirst(10)))
                        DispatchQueue.main.async { self?.onDroppedFile(file) }
                    } else if line.hasPrefix("ERROR:") || line.hasPrefix("dyld") {
                        errors.append(line)
                    }
                }
            }
        }
        process.standardOutput = output
        process.standardError = output
        process.terminationHandler = { [weak self] process in
            // let the last lines arrive
            self?.queue.asyncAfter(deadline: .now() + 0.2) {
                self?.end(process.terminationStatus == 1 ? errors.first ?? "The window could not open" : nil)
            }
        }
        do {
            try process.run()
            self.process = process
        } catch {
            end(error.localizedDescription)
        }
    }

    private func accept(_ raw: NWConnection) {
        let local = Connection(raw, queue: queue)
        connections.append(local)
        local.start { [weak self] error in
            guard error == nil else { return }
            local.read(exactly: 33) { data in
                guard let self, !self.stopped, let data,
                      sameSecret(String(decoding: data.prefix(32), as: UTF8.self), self.secret),
                      let type = data.last, self.used.insert(type).inserted,
                      let name = ["v": "video", "a": "audio", "c": "control"][String(UnicodeScalar(type))],
                      let remote = self.open(self.queue) else { return local.close() }
                self.connections.append(remote)
                let close = {
                    local.close()
                    remote.close()
                }
                remote.start { error in
                    if error != nil { return close() }
                    remote.send(["open": name])
                    remote.pipe(to: local, end: close)
                    local.pipe(to: remote, end: close)
                }
            }
        }
    }
}
