import Foundation

/// The names given by the phone must not escape the folder, nor hide the file.
func safeName(_ name: String) -> String {
    let last = name.replacingOccurrences(of: "\\", with: "/").split(separator: "/").last.map(String.init) ?? ""
    var safe = String(last.unicodeScalars.map { scalar in
        // the last ones could display the extension in reverse
        CharacterSet.controlCharacters.contains(scalar) || scalar == ":" || scalar.properties.isBidiControl
            ? "_" : Character(scalar)
    })
    while safe.hasPrefix(".") { safe.removeFirst() }
    if safe.count > 120 { safe = String(safe.prefix(80) + safe.suffix(40)) }
    return safe.isEmpty ? "File" : safe
}

/// A file which does not exist yet: "name.txt", "name (2).txt"...
func freeFile(_ name: String, in folder: URL) -> URL {
    let base = (name as NSString).deletingPathExtension, type = (name as NSString).pathExtension
    var file = folder.appendingPathComponent(name)
    var index = 2
    while FileManager.default.fileExists(atPath: file.path) {
        file = folder.appendingPathComponent(type.isEmpty ? "\(base) (\(index))" : "\(base) (\(index)).\(type)")
        index += 1
    }
    return file
}

enum Transfer {
    /// Send a file, into this folder of the phone or the one of the files received. The progress is
    /// from 0 to 1. Give the path of the file on the phone, if it is known.
    static func put(_ file: URL, into folder: String? = nil, to connection: Connection,
                    progress: @escaping (Double) -> Void, done: @escaping (Result<String?, Error>) -> Void) {
        let handle: FileHandle
        let size: Int
        do {
            handle = try FileHandle(forReadingFrom: file)
            size = Int(try handle.seekToEnd())
            try handle.seek(toOffset: 0)
        } catch {
            connection.close()
            return done(.failure(error))
        }
        func finish(_ error: Error?, _ path: String? = nil) {
            try? handle.close()
            connection.close()
            done(error.map { .failure($0) } ?? .success(path))
        }
        var sent = 0
        func next() {
            guard sent < size else {
                return connection.readLine { answer in
                    finish(answer?["ok"] as? Bool == true ? nil
                           : LinkError(answer?["error"] as? String ?? "The phone did not save the file"),
                           answer?["path"] as? String)
                }
            }
            guard let data = try? handle.read(upToCount: min(1 << 18, size - sent)), !data.isEmpty else {
                return finish(LinkError("The file has changed"))
            }
            connection.send(data) { error in
                if let error { return finish(error) }
                sent += data.count
                progress(Double(sent) / Double(size))
                next()
            }
        }
        var request: JSON = ["open": "put", "name": file.lastPathComponent, "size": size]
        if let folder { request["folder"] = folder }
        connection.send(request) { error in
            if let error { return finish(error) }
            guard folder != nil else { return next() }
            connection.readLine { answer in // it may refuse this folder
                guard answer?["ready"] as? Bool == true else {
                    return finish(LinkError(answer?["error"] as? String ?? "The phone did not accept the file"))
                }
                next()
            }
        }
    }

    /// Receive a file into this folder, where it only appears once it is complete.
    static func get(_ request: JSON, from connection: Connection, folder: URL, name chosen: String? = nil,
                    progress: @escaping (Double) -> Void, done: @escaping (Result<URL, Error>) -> Void) {
        var request = request
        request["open"] = "get"
        connection.send(request)
        connection.readLine { header in
            guard let header, let name = header["name"] as? String, let size = header["size"] as? Int else {
                connection.close()
                return done(.failure(LinkError(header?["error"] as? String ?? "The phone did not send the file")))
            }
            let files = FileManager.default
            let partial = files.temporaryDirectory.appendingPathComponent("wrappy-\(UUID().uuidString)")
            let handle: FileHandle
            do {
                try files.createDirectory(at: folder, withIntermediateDirectories: true)
                guard files.createFile(atPath: partial.path, contents: nil, attributes: [.posixPermissions: 0o600])
                else { throw LinkError("Could not write the file") }
                handle = try FileHandle(forWritingTo: partial)
            } catch {
                connection.close()
                return done(.failure(error))
            }
            func finish(_ error: Error?) {
                connection.close()
                try? handle.close()
                do {
                    if let error { throw error }
                    let file = freeFile(chosen ?? safeName(name), in: folder)
                    try files.moveItem(at: partial, to: file)
                    try files.setAttributes([.posixPermissions: 0o644], ofItemAtPath: file.path)
                    done(.success(file))
                } catch {
                    try? files.removeItem(at: partial)
                    done(.failure(error))
                }
            }
            func write(_ data: Data) -> Bool {
                do {
                    try handle.write(contentsOf: data)
                    return true
                } catch {
                    finish(error)
                    return false
                }
            }
            let interrupted = LinkError("The transfer was interrupted")
            if size >= 0 {
                var left = size
                func next() {
                    if left == 0 { return finish(nil) }
                    connection.read { data in
                        guard let data, data.count <= left else { return finish(interrupted) }
                        guard write(data) else { return }
                        left -= data.count
                        progress(1 - Double(left) / Double(size))
                        next()
                    }
                }
                next()
            } else { // by blocks, each after its length
                func next() {
                    connection.read(exactly: 4) { data in
                        guard let data else { return finish(interrupted) }
                        let count = data.reduce(0) { $0 << 8 | Int($1) }
                        if count == 0 { return finish(nil) }
                        guard count <= 1 << 20 else { return finish(interrupted) }
                        connection.read(exactly: count) { data in
                            guard let data else { return finish(interrupted) }
                            if write(data) { next() }
                        }
                    }
                }
                next()
            }
        }
    }
}
