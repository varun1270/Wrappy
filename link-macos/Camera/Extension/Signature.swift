import Foundation

@_silgen_name("csops")
private func csops(_ process: pid_t, _ operation: UInt32, _ result: UnsafeMutableRawPointer, _ size: Int) -> Int32

/// Who signed a running app, according to the kernel (the names and the numbers are in cs_blobs.h and codesign.h of XNU).
///
/// The usual ways do not work in a camera: macOS gives "unknown" as the signingID of its clients, and SecCode must read
/// the files of the app, which the sandbox refuses. The exception for these files makes the extension crash: the
/// profile of macOS for cameras (cmioextension.sb) has a mistake there.
struct Signature {
    let id: String, team: String
    let flags: UInt32, category: UInt32

    init?(of process: pid_t) {
        guard let flags = Self.number(process, 0), // CS_OPS_STATUS
              let category = Self.number(process, 17), // CS_OPS_VALIDATION_CATEGORY
              let id = Self.text(process, 11), // CS_OPS_IDENTITY
              let team = Self.text(process, 14) else { return nil } // CS_OPS_TEAMID
        (self.id, self.team, self.flags, self.category) = (id, team, flags, category)
    }

    /// The app which installs this camera, signed by the same team, or Wrappy Link, which may be signed by another one:
    /// only a paid team can sign a camera.
    var isOurs: Bool {
        guard let mine = Signature(of: getpid()), !team.isEmpty else { return false }
        let other = Bundle.main.object(forInfoDictionaryKey: "WrappyLinkTeam") as? String
        guard team == mine.team || (id == "com.wrappy.link" && team == other) else { return false }
        return flags & 1 == 1 && flags & 2 == 0 // CS_VALID, and not CS_ADHOC
            && [3, 6].contains(category) // checked by Apple's certificates: development, or Developer ID
            && ["com.wrappy.link", "com.wrappy.link.cameratest"].contains(id)
    }

    private static func number(_ process: pid_t, _ operation: UInt32) -> UInt32? {
        var result: UInt32 = 0
        return csops(process, operation, &result, 4) == 0 ? result : nil
    }

    // after a header of 8 bytes
    private static func text(_ process: pid_t, _ operation: UInt32) -> String? {
        var bytes = [UInt8](repeating: 0, count: 1024)
        guard csops(process, operation, &bytes, bytes.count) == 0 else { return nil }
        return String(decoding: bytes.dropFirst(8).prefix { $0 != 0 }, as: UTF8.self)
    }
}
