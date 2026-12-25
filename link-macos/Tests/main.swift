// Run by test.sh: check the Mac side with a simulated phone (fake_phone.py).
import AppKit
import CryptoKit
import Network

var failures = 0
func check(_ ok: Bool, _ what: String) {
    print(ok ? "ok    \(what)" : "FAIL  \(what)")
    if !ok { failures += 1 }
}
func wait(_ seconds: Double, until ready: () -> Bool = { false }) {
    let end = Date().addingTimeInterval(seconds)
    while !ready() && Date() < end { RunLoop.main.run(until: Date().addingTimeInterval(0.02)) }
}
func endpoint(_ port: UInt16) -> NWEndpoint { .hostPort(host: "127.0.0.1", port: .init(rawValue: port)!) }

let folder = URL(fileURLWithPath: CommandLine.arguments[1])
let wrappy = URL(fileURLWithPath: CommandLine.arguments[2])
let resources = URL(fileURLWithPath: CommandLine.arguments[3])
let seconds = Double(CommandLine.arguments.count > 4 ? CommandLine.arguments[4] : "6")!

// names and addresses
check(safeName("../../etc/passwd") == "passwd", "the names do not escape")
check(safeName("..") == "File" && safeName("") == "File" && safeName(".zshrc") == "zshrc", "no hidden file")
check(safeName("a\u{202E}gpj.exe") == "a_gpj.exe", "no reversed extension")
check(parseAddress("192.168.1.3") == endpoint(47150).with("192.168.1.3"), "address without port")
check(parseAddress("192.168.1.3:99") != nil && parseAddress("[fe80::1]:99") != nil, "address with port")
check(parseAddress("a b") == nil && parseAddress("host:99999") == nil && parseAddress("") == nil, "invalid address")
check(pairingProof(secret: "secret", phone: "phone", mac: "mac").hasPrefix("829cdbb22ae61816"),
      "same proof as on the phone")
check(Cable.devices("""
    List of devices attached
    USB1       device usb:1-1 product:a model:b
    192.168.1.5:5555 device product:a model:b transport_id:2
    USB2       unauthorized usb:1-2 transport_id:3
    """) == ["USB1"], "only the phones allowed by USB are used")
func points(_ text: DisplayText, _ width: Int, _ height: Int, _ density: Double = 260) -> [Int] {
    let size = text.points(width, height, density: density)
    return [size.width, size.height]
}
check(points(.larger, 2400, 1080) == [1200, 540] && points(.balanced, 720, 1600) == [630, 1400]
      && points(.smaller, 1600, 720) == [1600, 720] && points(.smaller, 1200, 600) == [1200, 600],
      "the display keeps the shape of the phone")
check(points(.balanced, 2560, 1600, 274) == [1214, 760] && points(.smaller, 1600, 2560, 274) == [934, 1494]
      && points(.balanced, 1340, 800, 179) == [1056, 630], "a tablet shows more")

// the display, without adding a monitor
func display(_ answer: JSON) -> (end: String, size: [Int]) {
    let parameters = NWParameters.tcp
    parameters.requiredLocalEndpoint = .hostPort(host: "127.0.0.1", port: .any)
    let listener = try! NWListener(using: parameters)
    var phone: Connection?, end = "", size: [Int] = []
    listener.newConnectionHandler = { raw in
        phone = Connection(raw, queue: .main)
        phone!.start { _ in phone!.readLine { _ in phone!.send(answer) } }
    }
    listener.start(queue: .main)
    wait(3) { (listener.port?.rawValue ?? 0) != 0 }
    let display = Display(open: { Connection(NWConnection(to: endpoint(listener.port!.rawValue), using: .tcp), queue: $0) },
                          show: { width, height, _ in
        size = [width, height]
        return nil
    })
    display.onEnd = { end = "\($0)" }
    display.start()
    wait(4) { !end.isEmpty }
    listener.cancel()
    phone?.close()
    return (end, size)
}
check(display(["error": "closed", "gone": true]).end == "gone", "a display closed on the phone is not opened again")
check(display(["error": "locked"]).end.hasPrefix("lost"), "a locked phone can be tried again")
check(display(["width": 100_000, "height": 720]).end.hasPrefix("lost"), "an invalid size is refused")
let shown = display(["width": 720, "height": 1600, "dpi": 260])
check(shown.end.hasPrefix("failed") && shown.size == [720, 1600], "the monitor has the size of the phone")

// the pen, without posting its events: they are read as an app does. The messages are the ones of PenTest.java
func pen(_ hex: String) -> PenState? {
    PenState(Data(stride(from: 0, to: hex.count, by: 2).map {
        UInt8(hex.dropFirst($0).prefix(2), radix: 16)!
    }))
}
let rest = "00000000000000"
var expected = PenState()
expected.down = true
expected.x = 0x8000 / 65535.0
expected.y = 0x4000 / 65535.0
expected.pressure = 1
check(pen("0401" + "8000" + "4000" + "ffff" + "0000" + rest) == expected, "the pen is read as it was sent")
let leaning = pen("0406" + "0000" + "0000" + "0000" + "d32d" + rest)
check(leaning?.eraser == true && leaning?.button == true && leaning?.down == false
      && leaning?.tiltX == -45 && leaning?.tiltY == 45, "with its eraser, button and tilt")
check(pen("0101" + "8000" + "4000" + "ffff" + "0000" + rest) == nil && PenState(Data([4, 1])) == nil,
      "another message is not a pen")

var posted: [NSEvent] = []
let tablet = Pen { if let event = NSEvent(cgEvent: $0) { posted.append(event) } }
let bounds = CGRect(x: 1000, y: -200, width: 800, height: 500)
func draw(_ change: (inout PenState) -> Void) -> [NSEvent] {
    var state = PenState()
    state.x = 0.5
    state.y = 0.5
    change(&state)
    posted = []
    tablet.move(state, in: bounds)
    return posted
}
var events = draw { _ in }
check(events.map(\.type) == [.tabletProximity, .mouseMoved] && events[0].isEnteringProximity
      && events[0].pointingDeviceType == .pen, "the pen comes near the screen")
check(events[1].cgEvent?.location == CGPoint(x: 1400, y: 50), "it points on the display of the tablet")
events = draw { $0.down = true; $0.pressure = 0.25; $0.tiltX = 30; $0.tiltY = 30 }
check(events.map(\.type) == [.leftMouseDown] && events[0].subtype == .tabletPoint && events[0].clickCount == 1,
      "the tip draws")
// NSEvent has only 256 levels, the field of the tablet has more
check(abs(events[0].pressure - 0.25) < 0.004 && abs(events[0].cgEvent!.getDoubleValueField(.tabletEventPointPressure) - 0.25)
      < 0.0001, "with its pressure: \(events[0].pressure)")
check(abs(events[0].tilt.x - 0.5) < 0.01 && abs(events[0].tilt.y + 0.5) < 0.01, "and its tilt: \(events[0].tilt)")
check(events[0].deviceID == 0x57, "of the same pen")
events = draw { $0.down = true; $0.pressure = 0.75; $0.x = 1; $0.y = 1; $0.button = true }
check(events.map(\.type) == [.leftMouseDragged] && abs(events[0].pressure - 0.75) < 0.004
      && events[0].cgEvent?.location == CGPoint(x: 1799, y: 299), "a line stays on this display, whatever is pressed")
check(draw { _ in }.map(\.type) == [.leftMouseUp], "the line ends")
check(draw { $0.button = true }.map(\.type) == [.rightMouseDown] && draw { $0.button = true; $0.down = true }
      .map(\.type) == [.rightMouseDragged] && draw { $0.down = true }.map(\.type) == [.rightMouseUp]
      && draw { $0.down = true }.map(\.type) == [.mouseMoved] && draw { _ in }.map(\.type) == [.mouseMoved],
      "its button is a right click, which does not draw when it is released")
check(draw { $0.secondButton = true }.map(\.type) == [.otherMouseDown] && draw { _ in }.map(\.type) == [.otherMouseUp],
      "the second one is a middle click")
_ = draw { $0.down = true }
_ = draw { _ in }
check(draw { $0.down = true }.first?.clickCount == 2, "two taps are a double click")
posted = []
tablet.leave()
check(posted.map(\.type) == [.leftMouseUp, .tabletProximity] && posted[1].isEnteringProximity == false,
      "nothing stays pressed when the connection is lost")
_ = draw { _ in }
events = draw { $0.eraser = true }
check(events.map(\.type) == [.tabletProximity, .tabletProximity, .mouseMoved] && events[1].pointingDeviceType == .eraser,
      "the pen is turned to its eraser")
posted = []
tablet.leaveIfIdle()
check(posted.isEmpty, "a pen which moves is near")
wait(1.1)
tablet.leaveIfIdle()
check(posted.map(\.type) == [.tabletProximity], "without news, it is away")

extension NWEndpoint {
    func with(_ host: String) -> NWEndpoint {
        guard case .hostPort(_, let port) = self else { return self }
        return .hostPort(host: .init(host), port: port)
    }
}

// identity
let identity = try MacIdentity.load(folder: folder.appendingPathComponent("mac"))

// the request sent by Bluetooth, whose size is limited to 512 bytes
let number = Data(0..<16), signed = try Bluetooth.sign(true, number: number, phone: "phone", identity: identity)
let split = 2 + Int(signed[1])
check(signed[0] == 1 && signed.count <= 512 && fingerprint(signed[split...]) == identity.fingerprint,
      "the request has the certificate of this Mac")
let publicKey = SecCertificateCreateWithData(nil, Data(signed[split...]) as CFData).flatMap(SecCertificateCopyKey)!
func isSigned(_ text: String) -> Bool {
    SecKeyVerifySignature(publicKey, .ecdsaSignatureMessageX962SHA256, Data(text.utf8) as CFData, Data(signed[2..<split]) as CFData, nil)
}
check(isSigned("WRAPPYHOTSPOT:1:000102030405060708090a0b0c0d0e0f:phone:\(identity.fingerprint):on")
      && !isSigned("WRAPPYHOTSPOT:1:000102030405060708090a0b0c0d0e0f:phone:\(identity.fingerprint):off"),
      "it is signed for this number, this phone and this request")

check(try MacIdentity.load(folder: folder.appendingPathComponent("mac")).fingerprint == identity.fingerprint,
      "the key of the Mac is kept")
let stranger = try MacIdentity.load(folder: folder.appendingPathComponent("stranger"))
let file = folder.appendingPathComponent("mac/identity.p12")
let mode = try FileManager.default.attributesOfItem(atPath: file.path)[.posixPermissions] as? Int
check(mode == 0o600, "the key is private to the user")

func shell(_ command: String) {
    let process = Process()
    process.executableURL = URL(fileURLWithPath: "/bin/sh")
    process.arguments = ["-c", command]
    try! process.run()
    process.waitUntilExit()
}
let certificate = folder.appendingPathComponent("mac.pem").path
shell("/usr/bin/openssl pkcs12 -in '\(file.path)' -passin pass:wrappy -nokeys 2>/dev/null | /usr/bin/openssl x509 -out '\(certificate)'")

// the phones: 47251 has seen the code, 47252 has not
var saved: Phone.Saved?
let pairing = try Pairing(identity: identity, name: "Test") { saved = $0 }
let secret = pairing.code.split(separator: ":")[3]
let tests = URL(fileURLWithPath: #filePath).deletingLastPathComponent().path
var phones: [Process] = []
for (port, known) in [(47251, String(secret)), (47252, String(repeating: "0", count: 32))] {
    let log = folder.appendingPathComponent("\(port).log")
    FileManager.default.createFile(atPath: log.path, contents: nil)
    let process = Process()
    process.executableURL = URL(fileURLWithPath: "/usr/bin/env")
    process.arguments = ["python3", "\(tests)/fake_phone.py", folder.path, certificate, known, "\(port)"]
    process.standardOutput = try FileHandle(forWritingTo: log)
    process.standardError = process.standardOutput
    try process.run()
    phones.append(process)
}
func log(_ port: Int = 47251) -> String {
    (try? String(contentsOf: folder.appendingPathComponent("\(port).log"), encoding: .utf8)) ?? ""
}
wait(10) { log().contains("ready") && log(47252).contains("ready") }

// pairing
pairing.attempt([endpoint(47252)])
wait(3) { log(47252).contains("refused") }
check(saved == nil && log(47252).contains("pair refused"), "a phone which has not seen the code is refused")
pairing.attempt([endpoint(47251)])
wait(5) { saved != nil }
check(saved != nil && log().contains(saved?.fingerprint ?? "-"), "the phone which has seen the code is paired")
guard let saved else { phones.forEach { $0.terminate() }; exit(1) }
check(saved.address == "127.0.0.1:47251", "its address is kept")

// the phone rejects another Mac, even if it knows the phone
var refused = false
let intruder = Connection(to: endpoint(47251), identity: stranger, expecting: saved.fingerprint, queue: .main)
intruder.start { error in
    guard error == nil else { return refused = true }
    intruder.send(["open": "main"])
    intruder.readLine { refused = $0 == nil }
}
wait(4) { refused }
check(refused && log().contains("rejected"), "an unknown Mac is rejected")

// another phone at the address of the paired one
let moved = Phone(.init(fingerprint: saved.fingerprint, name: "Moved"), identity: identity, folder: folder)
moved.connect([endpoint(47252)])
wait(2)
check(!moved.connected && !log(47252).contains("\"main\""), "an impostor receives nothing")

// its camera, without giving it to macOS
check(Webcam.units(Data([0, 0, 0, 1, 0x67, 1, 0, 0, 1, 0x68, 2, 0, 0, 0, 1, 0x65, 0, 0, 3])).map { [UInt8]($0) }
      == [[0x67, 1], [0x68, 2], [0x65, 0, 0, 3]] && Webcam.units(Data([0, 0, 1])).isEmpty && Webcam.units(Data()).isEmpty,
      "the units of a video are found")
var picture: CVPixelBuffer?, cameraEnd: Webcam.End?, cameraStarted = false
let webcam = Webcam { Connection(to: endpoint(47251), identity: identity, expecting: saved.fingerprint, queue: $0) }
webcam.onFrame = { frame in DispatchQueue.main.async { picture = frame } }
webcam.onStart = { cameraStarted = true }
webcam.onEnd = { cameraEnd = $0 }
webcam.start()
wait(8) { cameraEnd != nil }
/// "blue", "red", "black" or another colour.
func color(_ image: CVPixelBuffer, _ x: Int, _ y: Int) -> String {
    CVPixelBufferLockBaseAddress(image, .readOnly)
    defer { CVPixelBufferUnlockBaseAddress(image, .readOnly) }
    let pixel = CVPixelBufferGetBaseAddress(image)! + y * CVPixelBufferGetBytesPerRow(image) + x * 4
    let values = (0..<3).map { pixel.load(fromByteOffset: $0, as: UInt8.self) }.map { $0 > 200 ? "1" : $0 < 40 ? "0" : "?" }.joined()
    return ["100": "blue", "001": "red", "000": "black"][values] ?? values
}
check(cameraStarted && webcam.frames >= 59, "the camera of the phone is received: \(webcam.frames) frames")
if let picture {
    check(CVPixelBufferGetWidth(picture) == 1920 && CVPixelBufferGetHeight(picture) == 1080, "in the size of a webcam")
    check(color(picture, 960, 100) == "blue" && color(picture, 960, 980) == "red" && color(picture, 100, 540) == "black"
          && color(picture, 1820, 540) == "black", "upright, with black sides")
}
check(log().contains("camera answers True"), "each frame is answered")
if case .lost? = cameraEnd {} else { check(false, "a lost camera can be tried again") }
if let picture, let composer = WebcamPicture() {
    // blue above red, on its side: blue is at the left
    if let mirrored = composer.compose(picture, quarters: 3, mirrored: true),
       let plain = composer.compose(picture, quarters: 3) {
        check(color(plain, 700, 540) == "blue" && color(mirrored, 1220, 540) == "blue" && color(mirrored, 700, 540) == "red",
              "the picture can be turned over, as in a mirror")
    }
    if let part = composer.compose(picture, quarters: 0, crop: CGRect(x: 0.45, y: 0.7, width: 0.1, height: 0.1)) {
        check([(5, 5), (1915, 5), (5, 1075), (1915, 1075)].allSatisfy { color(part, $0.0, $0.1) == "blue" },
              "a part of it fills the picture")
    }
}

// the people stay in the middle
let wide = CGSize(width: 2560, height: 1440), upright = CGSize(width: 1440, height: 2560)
func shape(_ crop: CGRect, _ size: CGSize) -> Double { crop.width * size.width / (crop.height * size.height) }
func face(_ x: Double, _ y: Double, _ height: Double = 0.2) -> CGRect { CGRect(x: x - 0.05, y: y - height / 2, width: 0.1, height: height) }
check(Framing.widest(wide) == Framing.whole && abs(shape(Framing.widest(upright), upright) - 16 / 9) < 0.01, "without anyone, all is shown")
let crops = [face(0.5, 0.6), face(0.02, 0.98), face(0.97, 0.03), face(0.5, 0.5, 0.9), face(0.3, 0.5, 0.01)]
    .flatMap { f in [wide, upright].map { (f, $0, Framing.crop([f], $0)!) } }
check(crops.allSatisfy { _, size, crop in
    abs(shape(crop, size) - 16 / 9) < 0.01 && crop.minY > -1e-9 && crop.maxY < 1 + 1e-9 &&
        // black sides only beside all of an upright picture
        (crop.minX > -1e-9 && crop.maxX < 1 + 1e-9 || size == upright && crop.minX < 1e-9 && crop.maxX > 1 - 1e-9)
}, "the part shown stays in the picture, in the shape of a webcam")
let pair = Framing.crop([face(0.3, 0.5), face(0.7, 0.5)], wide)!
check(pair.contains(face(0.3, 0.5)) && pair.contains(face(0.7, 0.5)), "two people are both shown")
func follow(_ rate: Double) -> (Framing, CGRect) {
    var framing = Framing(), rect = CGRect.zero
    for step in 0...Int(rate * 3) {
        let time = Double(step) / rate
        framing.see([face(0.3, 0.6)], wide, at: time)
        rect = framing.rect(wide, at: time)
    }
    return (framing, rect)
}
var (framing, slow) = follow(30)
check(abs(slow.midX - Framing.crop([face(0.3, 0.6)], wide)!.midX) < 0.01 && abs(slow.midX - follow(10).1.midX) < 0.01,
      "it follows them, at the same speed for any number of frames")
let still = framing.rect(wide, at: 3.03)
framing.see([face(0.31, 0.6)], wide, at: 3.03)
check(abs(framing.rect(wide, at: 3.06).midX - still.midX) < 0.002, "a small movement does not move the picture")
framing.see([], wide, at: 4)
for step in 0..<200 { framing.see([], wide, at: 7 + Double(step) / 30); _ = framing.rect(wide, at: 7 + Double(step) / 30) }
check(framing.rect(wide, at: 14).width > 0.99, "all is shown again when they have left")

func watch(_ faces: (Double) -> [CGRect]) -> (rect: CGRect, fastest: Double) {
    var framing = Framing(), rect = Framing.whole, fastest = 0.0
    for step in 0..<240 {
        let time = Double(step) / 30
        if step % 4 == 0 { framing.see(faces(time), wide, at: time) }
        let next = framing.rect(wide, at: time)
        if step > 90 { fastest = max(fastest, abs(next.midX - rect.midX)) }
        rect = next
    }
    return (rect, fastest)
}
let alone = watch { _ in [face(0.4, 0.6, 0.22)] }
let crowd = watch { [face(0.4, 0.6, 0.22)] + (Int($0 * 2) % 2 == 0 ? [face(0.85, 0.75, 0.07)] : []) }
check(abs(alone.rect.midX - crowd.rect.midX) < 0.01 && crowd.fastest < 0.001, "somebody far behind does not move the picture")
let passing = watch { [face(0.4, 0.6, 0.22)] + ((4...4.5).contains($0) ? [face(0.9, 0.6, 0.22)] : []) }
check(passing.fastest < 0.001, "neither does somebody who passes")
check(watch { Int($0 * 2) % 4 == 3 ? [] : [face(0.6, 0.6)] }.fastest < 0.001, "nor a face which is lost for a moment")

func reach(_ faces: (Double) -> CGRect) -> CGRect { // 1.2 seconds after the move at 4
    var framing = Framing(), rect = Framing.whole
    for step in 0...156 {
        let time = Double(step) / 30
        if step % 4 == 0 { framing.see([faces(time)], wide, at: time) }
        rect = framing.rect(wide, at: time)
    }
    return rect
}
let jumped = reach { face($0 < 4 ? 0.35 : 0.65, 0.6) }
check(abs(jumped.midX - 0.65) < jumped.width * 0.08, "somebody who changes the seat is soon in the middle again")
let walked = reach { face(0.3 + max(0, $0 - 4) * 0.2, 0.6) }
check(abs(walked.midX - 0.54) < walked.width * 0.08, "and so is somebody who walks")

let held = CGSize(width: 1440, height: 2560), close = CGRect(x: 0.2, y: 0.45, width: 0.5, height: 0.22)
let nearby = Framing.crop([close], held)!
check(nearby.height > 0.45 && abs(nearby.midX - close.midX) < 0.01 && nearby.maxY - close.maxY > nearby.height * 0.15 && nearby.minY < close.minY, "somebody very near is in the middle, with the hair and the chin")

// the sound, between two clocks
let buffer = SoundBuffer()
func heard(_ size: Int) -> [Float] {
    var out = [Float](repeating: 9, count: size)
    buffer.read(&out, size)
    return out
}
buffer.write([Float](repeating: 0.5, count: 100))
check(heard(50).allSatisfy { $0 == 0 }, "the sound waits for some more")
buffer.write([Float](repeating: 0.5, count: SoundBuffer.start))
check(heard(480).allSatisfy { $0 == 0.5 }, "then it is played")
buffer.write([Float](repeating: 0.25, count: SoundBuffer.limit))
check(buffer.waiting == SoundBuffer.start, "what is too late is skipped")
_ = heard(SoundBuffer.start)
check(heard(480).allSatisfy { $0 == 0 }, "a sound which is missing is silent")
check(CameraInstall.microphoneCommand("/a b/it's.driver").contains(#"'/a b/it'\''s.driver'"#), "the names are safe for the shell")

// messages and files
// the network of this Mac is not changed: only what macOS would answer
var router = "192.168.1.1", answers: [Hotspot.Failure?] = [], asked: [String] = []
let network = Hotspot.Network(join: { name, password in
    DispatchQueue.main.sync {
        asked.append("\(name) \(password ?? "-")")
        let answer = answers.isEmpty ? .notFound : answers.removeFirst()
        if answer == nil { router = "localhost" } // where the simulated phone is
        return answer
    }
}, router: { DispatchQueue.main.sync { router } }, pause: 0.05, timeout: 1)
// neither is its Bluetooth used
final class NoBluetooth: Bluetooth {
    var asked: [Bool] = [], result: Result<Bool, Error> = .success(false)
    override func ask(_ on: Bool, phone: String, identity: MacIdentity, _ handler: @escaping Handler) {
        asked.append(on)
        DispatchQueue.main.async { handler(self.result) }
    }
    override func cancel() {}
}
let bluetooth = NoBluetooth()
let phone = Phone(saved, identity: identity, folder: folder, hotspot: Hotspot(network), bluetooth: bluetooth)
phone.downloads = folder.appendingPathComponent("downloads")
var received: URL?, link: URL?
phone.onReceived = { received = $0 }
phone.onLink = { link = $0 }
var control: JSON = [:]
phone.onControl = { control = $0 } // the volume of this Mac is not changed
phone.connect([])
wait(5) { received != nil }
check(phone.connected && phone.battery == 72 && phone.charging, "connected, with its battery")
check(phone.notifications.first?.actions.first?.reply == true, "its notifications can be answered")
check(link == nil, "a link to a local file is ignored")
check(received?.path == phone.downloads.appendingPathComponent("evil.txt").path
      && (try? String(contentsOf: received!, encoding: .utf8)) == "abcdef", "a shared file is received in its folder")
check(control["value"] as? Double == 0.25, "the phone can ask for a volume")
wait(3) { log().contains("display-stop") }
check(!phone.extending && log().contains("display-stop"), "the phone can not start a display by itself")
let mac = MacStatus()
let state = mac.message
check(JSONSerialization.isValidJSONObject(state) && (0...1).contains(state["volume"] as? Double ?? 0)
      && (0...100).contains(state["battery"] as? Int ?? 0), "the state of the Mac: \(state.filter { $0.key != "type" })")
if let volume = state["volume"] as? Double {
    // the volume it already has
    check(mac.handle(["type": "mac-volume", "value": volume])
          && abs((mac.message["volume"] as? Double ?? -1) - volume) < 0.02, "the volume is set")
}
check(!mac.handle(["type": "clipboard"]) && mac.handle(["type": "mac-volume", "value": "loud"]),
      "other or invalid messages change nothing")
phone.act("k", 0, reply: "Hello \"you\"\n")
let big = folder.appendingPathComponent("big.bin")
var bytes = Data(count: 30_000_000)
bytes.withUnsafeMutableBytes { _ = SecRandomCopyBytes(kSecRandomDefault, $0.count, $0.baseAddress!) }
try bytes.write(to: big)
let start = Date()
phone.send(file: big)
wait(20) { phone.transfers.first?.done == true }
check(phone.transfers.first?.error == nil && log().contains(hex(SHA256.hash(data: bytes))),
      "30 MB are sent intact in \(String(format: "%.1f", Date().timeIntervalSince(start))) s")
phone.receive(["path": "x"], name: "x")
wait(5) { phone.transfers.first?.done == true }
check(phone.transfers.first?.error != nil
      && (try? FileManager.default.contentsOfDirectory(atPath: phone.downloads.path)) == ["evil.txt"],
      "an interrupted file is not kept")
check(log().contains(#"Hello \"you\"\n"#), "a reply is sent")

// its hotspot
func opened() -> Int { log().components(separatedBy: #"open {"open": "main"}"#).count - 1 }
var said = ""
phone.onMessage = { said = $0 }
check(phone.hasHotspot, "the phone has a hotspot")
phone.useInternet()
check(phone.internet == .off && said.contains("settings"), "the name of the hotspot must be known")
phone.saveHotspot("Home", password: "secret 1")
let password = folder.appendingPathComponent("hotspot-\(saved.fingerprint)")
check(phone.saved.hotspot == "Home" && (try? FileManager.default.attributesOfItem(atPath: password.path))?[.posixPermissions] as? Int == 0o600,
      "its password is only readable by the user")
answers = [.notFound, .refused("wrong"), .refused("wrong"), nil]
phone.useInternet()
check(phone.internet == .starting, "it is starting")
wait(5) { phone.internet == .off }
check(phone.internet == .off && asked.count == 3 && said.contains("password"),
      "a wrong password is not tried again and again")
wait(3) { log().contains(#""on":false"#) }
check(log().contains(#""on":false"#), "the hotspot is turned off if it can not be joined")
answers = []
phone.useInternet()
wait(5) { phone.internet == .off }
check(said.contains("not found") && router == "192.168.1.1", "a hotspot which does not appear is an error")
(answers, asked) = ([.notFound, nil], [])
let openings = opened()
phone.useInternet()
wait(5) { phone.internet == .on && phone.connected }
check(phone.internet == .on && asked == ["Home secret 1", "Home secret 1"], "the hotspot is joined once it appears")
check(phone.connected && opened() == openings + 1, "the phone is connected again through its hotspot")
check(phone.saved.address == "127.0.0.1:47251", "its usual address is kept")
phone.stopInternet()
check(phone.internet == .on, "it is used until this Mac has left it")
router = "192.168.1.1"
wait(5) { phone.internet == .off }
check(phone.internet == .off, "this Mac has left the hotspot")
phone.connect([])
wait(5) { phone.connected }
answers = []
phone.useInternet()
phone.stopInternet()
asked = []
wait(0.5)
check(phone.internet == .off && asked.count <= 1, "it can be stopped while it starts")
check(bluetooth.asked.isEmpty, "the Bluetooth is not used while the phone is connected")

// without a network, it is asked by Bluetooth
phone.disconnect()
bluetooth.result = .failure(LinkError("not found by Bluetooth"))
(said, asked) = ("", [])
phone.useInternet()
wait(3) { phone.internet == .off }
check(phone.internet == .off && said.contains("Bluetooth") && asked.isEmpty, "a phone which is not near is an error")
bluetooth.result = .success(true)
(said, answers) = ("", [.notFound, nil])
phone.useInternet()
wait(5) { phone.internet == .on && phone.connected }
check(phone.internet == .on && phone.connected, "the phone is connected without a common network")
check(said.contains("Tap the notification"), "the user is told to tap the notification")
phone.disconnect()
bluetooth.asked = []
phone.stopInternet()
check(bluetooth.asked == [false], "its hotspot is turned off by Bluetooth if the connection is lost")
router = "192.168.1.1"
wait(5) { phone.internet == .off }
answers = [nil]
router = "localhost"
phone.useInternet()
wait(15) { phone.internet != .starting }
check(phone.internet == .on, "this Mac may already be on the hotspot")
router = "192.168.1.1"
wait(5) { phone.internet == .off }
phone.connect([])
wait(5) { phone.connected }
phone.forgetHotspot()
check(!FileManager.default.fileExists(atPath: password.path), "the password is deleted with the phone")
phone.onMessage = { _ in }

// the phone as a webcam, without what macOS has
final class Apps { // which use it
    private let lock = NSLock()
    private var values: (camera: Bool?, microphone: Bool, pictures: Int, sound: [Float]) = (false, false, 0, [])
    var camera: Bool? { get { lock.withLock { values.camera } } set { lock.withLock { values.camera = newValue } } }
    var microphone: Bool { get { lock.withLock { values.microphone } } set { lock.withLock { values.microphone = newValue } } }
    var pictures: Int { lock.withLock { values.pictures } }
    var sound: [Float] { lock.withLock { values.sound } }
    func show() { lock.withLock { values.pictures += 1 } }
    func hear(_ sound: [Float]) { lock.withLock { values.sound = sound } }
}
let apps = Apps()
let caller = Phone(phone.saved, identity: identity, folder: folder, hotspot: Hotspot(network), bluetooth: NoBluetooth(),
                   camera: .init(cameraUsed: { apps.camera }, microphoneUsed: { apps.microphone },
                                 showPicture: { { _ in apps.show() } }, playSound: { { apps.hear($0) } },
                                 findCable: { _, _, _, found in DispatchQueue.main.async { found(nil) } }))
func times(_ text: String) -> Int { log().components(separatedBy: text).count - 1 }
let camera = caller.camera, unused = times(#""open": "camera""#)
caller.connect([])
wait(5) { caller.connected && caller.hasCamera }
camera.start()
check(camera.state == .asking, "the phone is asked for its camera")
wait(5) { camera.state == .ready }
wait(2.5)
check(camera.state == .ready && times(#""open": "camera""#) == unused, "its camera stays off while no app uses it")
apps.camera = true
wait(6) { camera.state == .live(usb: false) && apps.pictures > 5 }
check(camera.state == .live(usb: false) && apps.pictures > 5, "an app turns it on")
check(camera.lenses.map(\.name) == ["Back", "Front", "Back, wide"] && camera.lens == "0", "with its lenses")
for step in 1...20 { camera.settings.zoom = 1 + Double(step) / 10 }
wait(3) { log().contains(#""zoom":3"#) }
check(log().contains(#""zoom":3"#) && times("camera-set") < 5 && caller.saved.camera?.zoom == 3,
      "the zoom is changed without asking for each step, and remembered")
camera.settings.lens = "1"
wait(6) { camera.lens == "1" && camera.state == .live(usb: false) }
check(camera.lens == "1" && log().contains(#""lens": "1""#), "the lens is changed during a call")
// the simulated camera ends after two seconds
let lost = times(#""open": "camera""#), seen = apps.pictures
wait(10) { times(#""open": "camera""#) > lost && apps.pictures > seen + 65 }
check(times(#""open": "camera""#) > lost && apps.pictures > seen + 65, "a lost camera comes back by itself")
camera.settings.microphone = true
wait(2)
check(!camera.listening && !log().contains(#""open": "microphone""#), "the microphone stays off while no app listens")
apps.microphone = true
wait(5) { apps.sound.count == 480 }
check(camera.listening && apps.sound.prefix(2) == [0.5, -0.25], "an app hears the phone")
apps.microphone = false
apps.camera = false
wait(9) { camera.state == .ready && !camera.listening }
check(camera.state == .ready && !camera.listening, "both are off after the call")
caller.disconnect()
let asks = times(#""type":"camera""#) + times(#""type": "camera""#)
caller.connect([])
wait(5) { times(#""type":"camera""#) + times(#""type": "camera""#) > asks }
check(times(#""type":"camera""#) + times(#""type": "camera""#) > asks && camera.isOn, "it is asked again after a lost connection")
let stops = times("camera-stop")
camera.stop()
wait(3) { times("camera-stop") > stops }
check(camera.state == .off && times("camera-stop") > stops, "the user can stop it")
caller.disconnect()
check((try? JSONDecoder().decode(CameraSettings.self, from: Data("{}".utf8))) == CameraSettings(), "old settings can be read")

// a chosen folder of the phone, whose storage is this one
let disk = FileManager.default
let storage = folder.appendingPathComponent("storage47251"), here = folder.appendingPathComponent("here")
func text(_ url: URL) -> String? { try? String(contentsOf: url, encoding: .utf8) }
func write(_ text: String, _ url: URL) throws {
    try disk.createDirectory(at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
    try text.write(to: url, atomically: true, encoding: .utf8)
}
func names(_ url: URL) -> [String] { ((try? disk.subpathsOfDirectory(atPath: url.path)) ?? []).sorted() }
func finished() { wait(10) { phone.transfers.allSatisfy(\.done) } }
check(phone.canChooseFolder, "the phone accepts a chosen folder")
let note = here.appendingPathComponent("note.txt"), photos = storage.appendingPathComponent("Photos")
try disk.createDirectory(at: photos, withIntermediateDirectories: true)
try write("one", note)
phone.send(file: note, to: "Photos")
finished()
try write("two", note)
phone.send(file: note, to: "Photos")
finished()
check(text(photos.appendingPathComponent("note.txt")) == "one" && text(photos.appendingPathComponent("note (2).txt")) == "two"
      && phone.transfers.first?.place == "Photos", "a file goes into the chosen folder, and both are kept")
for (path, reason) in [("../../mac", "not allowed"), ("Missing", "not exist")] {
    phone.send(file: note, to: path)
    finished()
    check(phone.transfers.first?.error?.contains(reason) == true && !names(folder.appendingPathComponent("mac")).contains("note.txt"),
          "the folder \(path) is refused: \(phone.transfers.first?.error ?? "")")
}
let cut = here.appendingPathComponent("cut.bin")
try Data(count: 8_000_000).write(to: cut)
phone.send(file: cut, to: "Photos")
finished()
check(phone.transfers.first?.error != nil && names(photos) == ["note (2).txt", "note.txt"], "an interrupted upload is an error")

// folders
let trip = here.appendingPathComponent("Trip")
try write("a", trip.appendingPathComponent("a.txt"))
try write("", trip.appendingPathComponent("in/deep/empty.txt"))
try write("b", trip.appendingPathComponent("in/b.txt"))
try disk.createDirectory(at: trip.appendingPathComponent("nothing"), withIntermediateDirectories: true)
try disk.createSymbolicLink(at: trip.appendingPathComponent("link"), withDestinationURL: note)
let content = ["a.txt", "in", "in/b.txt", "in/deep", "in/deep/empty.txt", "nothing"]
for _ in 0..<2 {
    phone.send(file: trip, to: "Photos")
    finished()
}
check(names(photos.appendingPathComponent("Trip")) == content && names(photos.appendingPathComponent("Trip (2)")) == content
      && phone.transfers.first?.error == nil, "a folder is sent entirely, except its links, and both are kept")
let desk = folder.appendingPathComponent("desk")
try write("mine", desk.appendingPathComponent("Trip"))
var failure: Error??
phone.receive(PhoneItem(name: "Trip", path: "Photos/Trip", folder: true), as: desk.appendingPathComponent("Trip")) { failure = .some($0) }
finished()
check(names(desk.appendingPathComponent("Trip (2)")) == content && text(desk.appendingPathComponent("Trip (2)/in/b.txt")) == "b"
      && text(desk.appendingPathComponent("Trip")) == "mine", "a folder is received where it is dropped, and both are kept")
try write("x", trip.appendingPathComponent("cut.bin"))
phone.send(file: trip, to: "Photos")
finished()
check(phone.transfers.first?.error?.contains("1 of 4") == true, "an interrupted folder tells what was sent")

// promises, as the Finder asks for them
func drop(_ item: PhoneItem, _ url: URL) {
    let promise = PhonePromise(item, of: phone), provider = promise.provider
    failure = nil
    promise.filePromiseProvider(provider, writePromiseTo: url) { failure = .some($0) }
    wait(10) { failure != nil }
}
drop(PhoneItem(name: "note.txt", path: "Photos/note.txt", folder: false), desk.appendingPathComponent("note.txt"))
check(text(desk.appendingPathComponent("note.txt")) == "one" && (failure ?? nil) == nil, "a file is received where it is dropped")
let before = names(desk)
var told: String?
phone.onMessage = { told = $0 }
drop(PhoneItem(name: "x", path: "x", folder: false), desk.appendingPathComponent("x"))
check((failure ?? nil) != nil && told != nil && names(desk) == before, "an interrupted drop is told, and leaves nothing")
let strange = PhonePromise(PhoneItem(name: "../.a:b", path: "x", folder: false), of: phone)
check(strange.filePromiseProvider(strange.provider, fileNameForType: "") == "a_b", "the name of a promise does not escape")
check(["a.zzz", "a", "a.jpg", "a.app"].allSatisfy { !PhonePromise(PhoneItem(name: $0, path: $0, folder: false), of: phone).provider.fileType.isEmpty },
      "any type can be promised")

// inside the phone
var errors: [String]?
func move(_ paths: [String], _ target: String) -> [String] {
    errors = nil
    phone.move(paths.map { PhoneItem(name: folderName($0), path: $0, folder: false) }, to: target) { errors = $0 }
    wait(5) { errors != nil }
    return errors ?? ["no answer"]
}
try write("three", storage.appendingPathComponent("note.txt"))
check(move(["note.txt", "Photos/Trip (2)"], "Photos/Trip") == [] && !disk.fileExists(atPath: storage.appendingPathComponent("note.txt").path)
      && names(photos.appendingPathComponent("Trip/Trip (2)")) == content, "files and folders are moved")
try write("four", storage.appendingPathComponent("note.txt"))
check(move(["note.txt"], "Photos") == [] && text(photos.appendingPathComponent("note (3).txt")) == "four"
      && text(photos.appendingPathComponent("note.txt")) == "one", "a move keeps both")
check(move(["Photos", "../mac.pem", "Photos/note.txt"], "Photos/Trip").count == 2
      && disk.fileExists(atPath: certificate) && text(photos.appendingPathComponent("Trip/note (2).txt")) == "one",
      "refused moves are told, and the others are done")

// the window
var ended = false, windowError: String?
let mirror = try Mirror { Connection(to: endpoint(47251), identity: identity, expecting: saved.fingerprint, queue: $0) }
mirror.onEnd = {
    windowError = $0
    ended = true
}
mirror.start(executable: wrappy, resources: resources, title: "Wrappy Link test")
wait(12) { log().contains(#""open": "control""#) || ended }
check(["video", "audio", "control"].allSatisfy { log().contains("\"open\": \"\($0)\"") }, "the window opens its streams")
wait(seconds) { ended }
check(!ended, "the window stays open \(windowError ?? "")")
mirror.stop()
wait(5) { ended }
check(ended, "the window is closed")

phone.disconnect()
phones.forEach { $0.terminate() }
print(failures == 0 ? "All passed" : "\(failures) failed")
exit(failures == 0 ? 0 : 1)
