// Check a real phone, with a temporary key: print the code to give to Wrappy Link on the
// phone, wait for the pairing, then use what does not need any permission.
//
// Syntax: real_phone <folder> <address of the phone> [again]
// The second time, it only waits for what the phone sends.
import AppKit
import CryptoKit
import Network

func wait(_ seconds: Double, until ready: () -> Bool = { false }) {
    let end = Date().addingTimeInterval(seconds)
    while !ready() && Date() < end { RunLoop.main.run(until: Date().addingTimeInterval(0.02)) }
}
setvbuf(stdout, nil, _IONBF, 0)
let folder = URL(fileURLWithPath: CommandLine.arguments[1])
let target = parseAddress(CommandLine.arguments[2])!
let identity = try MacIdentity.load(folder: folder.appendingPathComponent("mac"))
let stranger = try MacIdentity.load(folder: folder.appendingPathComponent("stranger"))

func refused(_ who: MacIdentity, _ message: JSON) -> Bool {
    var result: Bool?
    let connection = Connection(to: target, identity: who, expecting: nil, queue: .main)
    connection.start { error in
        guard error == nil else { return result = true }
        connection.send(message)
        connection.readLine { result = $0 == nil }
    }
    wait(9) { result != nil }
    connection.close()
    return result ?? false
}
if CommandLine.arguments.count < 4 { print("before pairing, main refused:", refused(identity, ["open": "main"])) }
let store = folder.appendingPathComponent("phone.json")
var saved = (try? Data(contentsOf: store)).flatMap { try? JSONDecoder().decode(Phone.Saved.self, from: $0) }
let again = saved != nil
let pairing = try Pairing(identity: identity, name: "Test of Wrappy") { saved = $0 }
try pairing.code.write(to: folder.appendingPathComponent("code"), atomically: true, encoding: .utf8)
print("waiting for the pairing")
let end = Date().addingTimeInterval(60)
while saved == nil && Date() < end {
    pairing.attempt([target])
    wait(1.5) { saved != nil }
}
guard let saved else { print("not paired"); exit(1) }
try JSONEncoder().encode(saved).write(to: store)
print("paired:", saved.name, saved.address ?? "")
print("unknown Mac refused:", refused(stranger, ["open": "main"]))

let phone = Phone(saved, identity: identity, folder: folder)
phone.downloads = folder.appendingPathComponent("downloads")
phone.onMessage = { print("message:", $0) }
phone.connect([target])
wait(8) { phone.battery != nil }
print("connected:", phone.connected, "status:", phone.status)
if !again {
    var apps: [JSON]?
    phone.list("apps") { apps = try? $0.get() }
    wait(8) { apps != nil }
    print("apps:", apps?.count ?? -1)
    var icon: NSImage??
    phone.image("icon", ["package": "com.wrappy.link"]) { icon = .some($0) }
    wait(5) { icon != nil }
    print("icon:", (icon ?? nil)?.size ?? .zero)
    var error: Error?
    phone.list("files", ["path": "../../data"]) { if case .failure(let failure) = $0 { error = failure } }
    wait(5) { error != nil }
    print("files without permission:", error?.localizedDescription ?? "NOT REFUSED")
    let file = folder.appendingPathComponent("Wrappy Link test.bin")
    var bytes = Data(count: 20_000_000)
    bytes.withUnsafeMutableBytes { _ = SecRandomCopyBytes(kSecRandomDefault, $0.count, $0.baseAddress!) }
    try bytes.write(to: file)
    print("sha256:", hex(SHA256.hash(data: bytes)))
    let start = Date()
    phone.send(file: file)
    wait(30) { phone.transfers.first?.done == true }
    print("sent:", phone.transfers.first?.error ?? "ok", String(format: "%.1f s", Date().timeIntervalSince(start)))
    phone.send(["type": "clipboard", "text": "Copied by the test of Wrappy Link"])
}
phone.onClipboard = { print("clipboard of the phone:", $0) }
phone.onLink = { print("link:", $0) }
phone.onReceived = { print("received:", $0.lastPathComponent, hex(SHA256.hash(data: (try? Data(contentsOf: $0)) ?? Data()))) }
print("connected, waiting")
wait(30) { !phone.connected }
print("still connected:", phone.connected)
