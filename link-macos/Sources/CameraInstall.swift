import AppKit

/// Add Wrappy Camera and Wrappy Microphone to macOS, from the copies which are in this app.
enum CameraInstall {
    private static let camera = "Wrappy Camera Test.app", microphone = "Wrappy Microphone.driver"

    static var hasCamera: Bool { copy(camera) != nil }
    static var hasMicrophone: Bool { copy(microphone) != nil }

    private static func copy(_ name: String) -> URL? {
        guard let url = Bundle.main.resourceURL?.appendingPathComponent(name),
              FileManager.default.fileExists(atPath: url.path) else { return nil }
        return url
    }

    /// macOS only accepts a camera from an app of /Applications, signed by a paid team: it is a small one, beside this app.
    /// The user then allows it in System Settings.
    static func addCamera(_ done: @escaping (String?) -> Void) {
        guard let source = copy(camera) else { return done("This version of Wrappy Link does not contain the webcam") }
        let target = URL(fileURLWithPath: "/Applications").appendingPathComponent(camera)
        do {
            if version(target) != version(source) {
                if FileManager.default.fileExists(atPath: target.path) {
                    try FileManager.default.trashItem(at: target, resultingItemURL: nil)
                }
                try FileManager.default.copyItem(at: source, to: target)
            }
        } catch {
            return done(error.localizedDescription)
        }
        let options = NSWorkspace.OpenConfiguration()
        options.arguments = ["--install"]
        options.createsNewApplicationInstance = true
        NSWorkspace.shared.openApplication(at: target, configuration: options) { _, error in
            DispatchQueue.main.async { done(error?.localizedDescription) }
        }
    }

    private static func version(_ app: URL) -> String? {
        NSDictionary(contentsOf: app.appendingPathComponent("Contents/Info.plist"))?["CFBundleVersion"] as? String
    }

    /// macOS asks for the password of an administrator. The sound of the Mac stops for a second.
    static func addMicrophone(_ done: @escaping (String?) -> Void) {
        guard let source = copy(microphone) else { return done("This version of Wrappy Link does not contain the microphone") }
        run(microphoneCommand(source.path), "Wrappy Link adds the microphone of your phone to this Mac.", done)
    }

    static func microphoneCommand(_ source: String, folder: String = "/Library/Audio/Plug-Ins/HAL") -> String {
        let target = quoted("\(folder)/\(microphone)")
        return "/bin/mkdir -p \(quoted(folder)) && /bin/rm -rf \(target) && /usr/bin/ditto \(quoted(source)) \(target)"
            + " && /usr/sbin/chown -R root:wheel \(target) && /usr/bin/killall coreaudiod"
    }

    /// For the shell.
    static func quoted(_ text: String) -> String { "'" + text.replacingOccurrences(of: "'", with: "'\\''") + "'" }

    private static func run(_ command: String, _ reason: String, _ done: @escaping (String?) -> Void) {
        func literal(_ text: String) -> String {
            "\"" + text.replacingOccurrences(of: "\\", with: "\\\\").replacingOccurrences(of: "\"", with: "\\\"") + "\""
        }
        let process = Process(), errors = Pipe()
        process.executableURL = URL(fileURLWithPath: "/usr/bin/osascript")
        process.arguments = ["-e", "do shell script \(literal(command)) with prompt \(literal(reason)) with administrator privileges"]
        process.standardOutput = FileHandle.nullDevice
        process.standardError = errors
        process.terminationHandler = { process in
            let text = String(decoding: errors.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
            DispatchQueue.main.async {
                // -128: the user has canceled
                done(process.terminationStatus == 0 || text.contains("-128") ? nil : "The microphone was not added. \(text)")
            }
        }
        do { try process.run() } catch { done(error.localizedDescription) }
    }
}
