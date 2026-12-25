import CryptoKit
import Foundation
import Security

struct LinkError: LocalizedError {
    let errorDescription: String?
    init(_ message: String) { errorDescription = message }
}

func hex<S: Sequence>(_ bytes: S) -> String where S.Element == UInt8 {
    bytes.map { String(format: "%02x", $0) }.joined()
}

func fingerprint(_ certificate: Data) -> String {
    hex(SHA256.hash(data: certificate))
}

func randomSecret(_ count: Int) throws -> String {
    var bytes = [UInt8](repeating: 0, count: count)
    guard SecRandomCopyBytes(kSecRandomDefault, count, &bytes) == errSecSuccess else {
        throw LinkError("No random numbers")
    }
    return hex(bytes)
}

/// Compare without revealing by its duration where the difference is.
func sameSecret(_ a: String, _ b: String) -> Bool {
    let a = Array(a.utf8), b = Array(b.utf8)
    guard a.count == b.count else { return false }
    return zip(a, b).reduce(UInt8(0)) { $0 | ($1.0 ^ $1.1) } == 0
}

/// Same as PairingCode.java: it proves that the phone has seen the QR code of this Mac.
func pairingProof(secret: String, phone: String, mac: String) -> String {
    hex(HMAC<SHA256>.authenticationCode(for: Data("\(phone)|\(mac)".utf8),
                                        using: SymmetricKey(data: Data(secret.utf8))))
}

/// The key of this Mac. The phones only accept the certificate they saw when pairing.
struct MacIdentity {
    let identity: SecIdentity
    let fingerprint: String

    private static let password = "wrappy" // the file is protected by its permissions

    static func load(folder: URL) throws -> MacIdentity {
        let file = folder.appendingPathComponent("identity.p12")
        if !FileManager.default.fileExists(atPath: file.path) {
            try create(file, folder: folder)
        }
        // in memory only: the keychain would ask for a password after each update of the app
        let options: [CFString: Any] = [kSecImportExportPassphrase: password,
                                        kSecImportToMemoryOnly: true]
        var items: CFArray?
        let status = SecPKCS12Import(try Data(contentsOf: file) as CFData, options as CFDictionary, &items)
        guard status == errSecSuccess, let first = (items as? [[CFString: Any]])?.first,
              let value = first[kSecImportItemIdentity] else {
            throw LinkError("The key of this Mac could not be read (\(status))")
        }
        let identity = value as! SecIdentity
        var certificate: SecCertificate?
        SecIdentityCopyCertificate(identity, &certificate)
        guard let certificate else { throw LinkError("The certificate of this Mac could not be read") }
        return MacIdentity(identity: identity,
                           fingerprint: certificateFingerprint(SecCertificateCopyData(certificate) as Data))
    }

    private static func create(_ file: URL, folder: URL) throws {
        let files = FileManager.default
        try files.createDirectory(at: folder, withIntermediateDirectories: true,
                                  attributes: [.posixPermissions: 0o700])
        try files.setAttributes([.posixPermissions: 0o700], ofItemAtPath: folder.path)
        let work = folder.appendingPathComponent("new-\(UUID().uuidString)")
        try files.createDirectory(at: work, withIntermediateDirectories: false,
                                  attributes: [.posixPermissions: 0o700])
        defer { try? files.removeItem(at: work) }
        for arguments in [
            ["ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", "key.pem"],
            ["req", "-new", "-x509", "-sha256", "-key", "key.pem", "-days", "10950",
             "-subj", "/CN=Wrappy Link", "-out", "cert.pem"],
            ["pkcs12", "-export", "-inkey", "key.pem", "-in", "cert.pem",
             "-passout", "pass:\(password)", "-out", "identity.p12"],
        ] {
            let process = Process()
            process.executableURL = URL(fileURLWithPath: "/usr/bin/openssl")
            process.currentDirectoryURL = work
            process.arguments = arguments
            process.standardError = FileHandle.nullDevice
            try process.run()
            process.waitUntilExit()
            guard process.terminationStatus == 0 else { throw LinkError("Could not create the key of this Mac") }
        }
        let created = work.appendingPathComponent("identity.p12")
        try files.setAttributes([.posixPermissions: 0o600], ofItemAtPath: created.path)
        try files.moveItem(at: created, to: file)
    }
}

// the property of the same name hides the function
private func certificateFingerprint(_ data: Data) -> String { fingerprint(data) }
