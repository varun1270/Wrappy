import AppKit
import UniformTypeIdentifiers

/// Something of the phone which can be received.
struct PhoneItem {
    let name: String
    var folder = false
    /// From the root of the shared storage.
    var path: String?
    /// {"path": ...}, {"photo": id} or {"id": of an offer}
    let request: JSON

    init(name: String, request: JSON) {
        self.name = name
        self.request = request
    }

    init(name: String, path: String, folder: Bool) {
        self.name = name
        self.path = path
        self.folder = folder
        request = ["path": path]
    }
}

/// The folder which contains it, on the phone.
func parentPath(_ path: String) -> String { path.split(separator: "/").dropLast().joined(separator: "/") }

func folderName(_ path: String) -> String { path.split(separator: "/").last.map(String.init) ?? "Storage" }

extension Phone {
    /// Where the files go when no folder is chosen.
    static let inbox = "Download/Wrappy Link"

    /// Older versions of the phone app only save into the inbox.
    var canChooseFolder: Bool { can("files") && status["folders"] as? Bool ?? false }

    // MARK: To the phone

    /// Send a file or a folder into this folder of the phone, or into the inbox.
    func send(file: URL, to folder: String? = nil) {
        var isFolder: ObjCBool = false
        guard FileManager.default.fileExists(atPath: file.path, isDirectory: &isFolder) else {
            return onMessage("\(file.lastPathComponent) does not exist anymore")
        }
        let transfer = TransferState(name: file.lastPathComponent, sending: true)
        if isFolder.boolValue {
            guard canChooseFolder else {
                return onMessage("To send the folder \(file.lastPathComponent), turn on All files in Wrappy Link on the phone, or compress it.")
            }
            return enqueue(transfer) { self.send(folder: file, to: folder ?? Self.inbox, $0) }
        }
        enqueue(transfer) { id in
            self.put(file, folder, progress: { value in self.update(id) { $0.progress = value } }) { result in
                switch result {
                case .success(let path): self.finish(id, place: path.map(parentPath) ?? Self.inbox)
                case .failure(let error): self.finish(id, error: error.localizedDescription)
                }
            }
        }
    }

    private func put(_ file: URL, _ folder: String?, progress: @escaping (Double) -> Void,
                     done: @escaping (Result<String?, Error>) -> Void) {
        open { result in
            switch result {
            case .success(let connection):
                Transfer.put(file, into: folder, to: connection, progress: progress, done: done)
            case .failure(let error): done(.failure(error))
            }
        }
    }

    private func createFolder(_ name: String, in parent: String, _ done: @escaping (Result<String, Error>) -> Void) {
        request("folder", ["path": parent, "name": name]) { done(Self.path($0)) }
    }

    private static func path(_ answer: JSON) -> Result<String, Error> {
        (answer["path"] as? String).map { .success($0) }
            ?? .failure(LinkError(answer["error"] as? String ?? "The phone did not answer"))
    }

    private func send(folder: URL, to parent: String, _ id: UUID) {
        DispatchQueue.global(qos: .userInitiated).async {
            let content = Result { try FolderContent(of: folder) }
            DispatchQueue.main.async {
                switch content {
                case .success(let content): self.send(content, folder, to: parent, id)
                case .failure(let error): self.finish(id, error: error.localizedDescription)
                }
            }
        }
    }

    private func send(_ content: FolderContent, _ folder: URL, to parent: String, _ id: UUID) {
        var folders = content.folders[...], files = content.files[...]
        var paths: [String: String] = [:] // on the phone, where a name may be different
        var sent = 0
        let total = Double(max(1, content.size))
        func fail(_ error: Error) {
            let count = content.files.count - files.count
            finish(id, error: "\(count) of \(content.files.count) files were sent: \(error.localizedDescription)")
        }
        func nextFile() {
            guard let (path, size) = files.first else {
                if content.links > 0 {
                    onMessage("\(folder.lastPathComponent) was sent without its \(content.links) links: the phone can not have any.")
                }
                return finish(id, place: paths[""])
            }
            put(folder.appendingPathComponent(path), paths[parentPath(path)] ?? "", progress: { value in
                self.update(id) { $0.progress = (Double(sent) + value * Double(size)) / total }
            }) { result in
                if case .failure(let error) = result { return fail(error) }
                files.removeFirst()
                sent += size
                nextFile()
            }
        }
        func nextFolder() {
            guard let path = folders.popFirst() else { return nextFile() }
            createFolder(folderName(path), in: paths[parentPath(path)] ?? "") { result in
                switch result {
                case .success(let created):
                    paths[path] = created
                    nextFolder()
                case .failure(let error): fail(error)
                }
            }
        }
        createFolder(folder.lastPathComponent, in: parent) { result in
            switch result {
            case .success(let created):
                paths[""] = created
                nextFolder()
            case .failure(let error): self.finish(id, error: error.localizedDescription)
            }
        }
    }

    // MARK: Inside the phone

    /// Move these files and folders, and give the errors.
    func move(_ items: [PhoneItem], to folder: String, _ done: @escaping ([String]) -> Void) {
        var left = items[...], errors: [String] = []
        func next() {
            guard let item = left.popFirst() else { return done(errors) }
            request("move", ["path": item.path ?? "", "folder": folder]) { answer in
                if case .failure(let error) = Self.path(answer) {
                    errors.append("\(item.name): \(error.localizedDescription)")
                }
                next()
            }
        }
        next()
    }

    // MARK: From the phone

    /// Save a file or a folder of the phone: as this file, or in the downloads.
    func receive(_ item: PhoneItem, as wanted: URL? = nil, _ done: ((Error?) -> Void)? = nil) {
        let folder = wanted?.deletingLastPathComponent() ?? downloads
        let name = wanted?.lastPathComponent
        enqueue(TransferState(name: safeName(item.name), sending: false)) { id in
            func end(_ result: Result<URL, Error>) {
                switch result {
                case .success(let file):
                    self.finish(id, file: file, place: folder.lastPathComponent)
                    if wanted == nil { self.onReceived(file) }
                    done?(nil)
                case .failure(let error):
                    self.finish(id, error: error.localizedDescription)
                    done?(error)
                }
            }
            let progress: (Double) -> Void = { value in self.update(id) { $0.progress = value } }
            if item.folder {
                self.receive(folder: item, into: folder, name: name ?? safeName(item.name), progress, end)
            } else {
                self.get(item.request, folder, name, progress, end)
            }
        }
    }

    private func get(_ request: JSON, _ folder: URL, _ name: String?, _ progress: @escaping (Double) -> Void,
                     _ done: @escaping (Result<URL, Error>) -> Void) {
        open { result in
            switch result {
            case .success(let connection):
                Transfer.get(request, from: connection, folder: folder, name: name, progress: progress, done: done)
            case .failure(let error): done(.failure(error))
            }
        }
    }

    /// The folder only appears once it is complete.
    private func receive(folder item: PhoneItem, into folder: URL, name: String,
                         _ progress: @escaping (Double) -> Void, _ done: @escaping (Result<URL, Error>) -> Void) {
        let disk = FileManager.default
        let partial = disk.temporaryDirectory.appendingPathComponent("wrappy-\(UUID().uuidString)")
        var folders = [(path: item.path ?? "", local: partial)]
        var files: [(path: String, name: String, size: Int, local: URL)] = []
        var total = 0, received = 0
        func fail(_ error: Error) {
            try? disk.removeItem(at: partial)
            done(.failure(error))
        }
        func nextFile() {
            guard let file = files.popLast() else {
                do {
                    try disk.createDirectory(at: folder, withIntermediateDirectories: true)
                    let target = freeFile(name, in: folder)
                    try disk.moveItem(at: partial, to: target)
                    try disk.setAttributes([.posixPermissions: 0o755], ofItemAtPath: target.path)
                    done(.success(target))
                } catch { fail(error) }
                return
            }
            get(["path": file.path], file.local, safeName(file.name), { value in
                progress((Double(received) + value * Double(file.size)) / Double(max(1, total)))
            }) { result in
                if case .failure(let error) = result {
                    return fail(LinkError("\(file.name): \(error.localizedDescription)"))
                }
                received += file.size
                nextFile()
            }
        }
        func nextFolder() {
            guard let (path, local) = folders.popLast() else { return nextFile() }
            guard path.split(separator: "/").count < 64, files.count < 100_000 else {
                return fail(LinkError("This folder is too big"))
            }
            do {
                try disk.createDirectory(at: local, withIntermediateDirectories: false,
                                         attributes: path == item.path ? [.posixPermissions: 0o700] : nil)
            } catch { return fail(error) }
            list("files", ["path": path]) { result in
                switch result {
                case .success(let entries):
                    for entry in entries {
                        guard let name = entry["name"] as? String, !name.contains("/") else { continue }
                        if entry["folder"] as? Bool ?? false {
                            // two names could become the same one
                            let inner = folders.map(\.local.path)
                            var target = local.appendingPathComponent(safeName(name)), index = 2
                            while inner.contains(target.path) {
                                target = local.appendingPathComponent("\(safeName(name)) (\(index))")
                                index += 1
                            }
                            folders.append(("\(path)/\(name)", target))
                        } else {
                            let size = entry["size"] as? Int ?? 0
                            total += size
                            files.append(("\(path)/\(name)", name, size, local))
                        }
                    }
                    nextFolder()
                case .failure(let error): fail(error)
                }
            }
        }
        nextFolder()
    }
}

/// What is in a folder of the Mac, by paths from this folder.
struct FolderContent {
    private(set) var folders: [String] = [] // each one after its parent
    private(set) var files: [(path: String, size: Int)] = []
    private(set) var size = 0
    private(set) var links = 0

    init(of folder: URL) throws { try add(folder, "") }

    private mutating func add(_ folder: URL, _ path: String) throws {
        let keys: Set<URLResourceKey> = [.isSymbolicLinkKey, .isDirectoryKey, .isRegularFileKey, .fileSizeKey]
        for file in try FileManager.default.contentsOfDirectory(at: folder, includingPropertiesForKeys: Array(keys))
            .sorted(by: { $0.lastPathComponent < $1.lastPathComponent }) where file.lastPathComponent != ".DS_Store" {
            let values = try file.resourceValues(forKeys: keys)
            let inner = path.isEmpty ? file.lastPathComponent : "\(path)/\(file.lastPathComponent)"
            if values.isSymbolicLink ?? false {
                links += 1
            } else if values.isDirectory ?? false {
                folders.append(inner)
                try add(file, inner)
            } else if values.isRegularFile ?? false {
                files.append((inner, values.fileSize ?? 0))
                size += values.fileSize ?? 0
            }
        }
    }
}

/// A file of the phone which is dragged to the Finder or to another app: it is only received once it
/// is dropped, where it is dropped.
final class PhonePromise: NSObject, NSFilePromiseProviderDelegate {
    let phone: Phone
    let item: PhoneItem

    init(_ item: PhoneItem, of phone: Phone) {
        self.item = item
        self.phone = phone
    }

    var provider: NSFilePromiseProvider {
        let type = UTType(filenameExtension: (item.name as NSString).pathExtension)
        let known = type.map { $0.conforms(to: .data) } ?? false
        let provider = NSFilePromiseProvider(
            fileType: (item.folder ? .folder : known ? type! : .data).identifier, delegate: self)
        provider.userInfo = self // the delegate is weak
        return provider
    }

    func filePromiseProvider(_ provider: NSFilePromiseProvider, fileNameForType type: String) -> String {
        safeName(item.name)
    }

    func operationQueue(for provider: NSFilePromiseProvider) -> OperationQueue { .main }

    func filePromiseProvider(_ provider: NSFilePromiseProvider, writePromiseTo url: URL,
                             completionHandler: @escaping (Error?) -> Void) {
        phone.receive(item, as: url) { error in
            // the Finder says nothing
            if let error { self.phone.onMessage("\(self.item.name) was not copied: \(error.localizedDescription)") }
            completionHandler(error)
        }
    }
}
