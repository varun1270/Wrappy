// Run by screens.sh: save a picture of every page, with a simulated phone.
import AppKit
import SwiftUI

func wait(_ seconds: Double, until ready: () -> Bool = { false }) {
    let end = Date().addingTimeInterval(seconds)
    while !ready() && Date() < end { RunLoop.main.run(until: Date().addingTimeInterval(0.02)) }
}
let folder = URL(fileURLWithPath: CommandLine.arguments[1]), out = CommandLine.arguments[2]
let tests = URL(fileURLWithPath: #filePath).deletingLastPathComponent().path
func start(_ program: String, _ arguments: [String], wait: Bool = true, demo: Bool = false) -> Process {
    let process = Process()
    process.executableURL = URL(fileURLWithPath: program)
    process.arguments = arguments
    if demo { process.environment = ProcessInfo.processInfo.environment.merging(["DEMO": "1"]) { $1 } }
    process.standardOutput = FileHandle.nullDevice
    try! process.run()
    if wait { process.waitUntilExit() }
    return process
}
NSApplication.shared.setActivationPolicy(.accessory)
let identity = try MacIdentity.load(folder: folder)
_ = start("/bin/sh", ["-c", "/usr/bin/openssl pkcs12 -in '\(folder.path)/identity.p12' -passin pass:wrappy -nokeys 2>/dev/null | /usr/bin/openssl x509 -out '\(folder.path)/mac.pem'"])
let model = Model.shared
model.identity = identity
let window = NSWindow(contentRect: NSRect(x: 60, y: 60, width: 1060, height: 700),
                      styleMask: [.titled, .closable, .miniaturizable, .resizable, .fullSizeContentView],
                      backing: .buffered, defer: false)
window.titlebarAppearsTransparent = true
window.titleVisibility = .hidden
window.contentView = NSHostingView(rootView: MainView(model: model))
window.orderBack(nil) // behind what the user is doing
func save(_ name: String, after delay: Double = 1.3) {
    wait(delay)
    _ = start("/usr/sbin/screencapture", ["-x", "-o", "-l", "\(window.windowNumber)", "\(out)/\(name).png"])
}
model.pair()
save("pairing")
var paired: Phone.Saved?
let pairing = try Pairing(identity: identity, name: "Test") { paired = $0 }
let server = start("/usr/bin/env", ["python3", "\(tests)/fake_phone.py", folder.path, "\(folder.path)/mac.pem",
                                    String(pairing.code.split(separator: ":")[3]), "47261"], wait: false, demo: true)
defer { server.terminate() }
for _ in 0..<80 where paired == nil {
    pairing.attempt([parseAddress("127.0.0.1:47261")!])
    wait(0.5) { paired != nil }
}
guard let paired else { print("not paired"); server.terminate(); exit(1) }
model.cancelPairing()
var used = false
PhoneCamera.System.standard = .init(cameraUsed: { used }, microphoneUsed: { false }, showPicture: { nil }, playSound: { nil },
                                    findCable: { _, _, _, found in DispatchQueue.main.async { found(nil) } })
model.add(paired)
model.phone!.downloads = folder.appendingPathComponent("downloads")
save("disconnected")
model.phone!.saveHotspot("Home", password: nil)
save("disconnected-hotspot")
model.phone!.connect([])
wait(4) { model.phone!.notifications.count == 4 }
for page in Page.allCases {
    model.page = page
    save("\(page)")
}
// the webcam, as if an app of this Mac used it
let camera = model.phone!.camera
used = true
model.page = .home
wait(0.3)
model.page = .camera
camera.start()
save("camera-asking", after: 0.1)
wait(12) { camera.state == .live(usb: false) }
save("camera-live", after: 2)
print("the webcam is shown:", camera.state == .live(usb: false))
camera.stop()
// the same calls as AppKit, without moving the pointer of the user
final class Drag: NSObject, NSDraggingInfo {
    let draggingPasteboard = NSPasteboard(name: .init("wrappy-screens")), draggingDestinationWindow: NSWindow? = window
    let draggingSourceOperationMask: NSDragOperation = [.copy, .move], draggingLocation: NSPoint
    let draggedImageLocation = NSPoint.zero, draggedImage: NSImage? = nil, draggingSource: Any? = nil, draggingSequenceNumber = 1
    var draggingFormation = NSDraggingFormation.default, animatesToDestination = false, numberOfValidItemsForDrop = 1
    let springLoadingHighlight = NSSpringLoadingHighlight.none
    convenience init(_ files: [URL], _ view: NSView) {
        self.init(files, at: view.convert(NSPoint(x: view.bounds.midX, y: view.bounds.midY), to: nil))
    }
    init(_ files: [URL], at point: NSPoint) {
        draggingLocation = point
        draggingPasteboard.clearContents()
        draggingPasteboard.writeObjects(files as [NSURL])
    }
    func slideDraggedImage(to point: NSPoint) {}
    func enumerateDraggingItems(options: NSDraggingItemEnumerationOptions, for view: NSView?, classes: [AnyClass],
                                searchOptions: [NSPasteboard.ReadingOptionKey: Any], using block: (NSDraggingItem, Int, UnsafeMutablePointer<ObjCBool>) -> Void) {}
    func resetSpringLoading() {}
}
func areas(_ view: NSView) -> [FileAreaView] { ((view as? FileAreaView).map { [$0] } ?? []) + view.subviews.flatMap(areas) }
func row(_ path: String) -> FileAreaView? { areas(window.contentView!).first { $0.area.folder?.path == path && $0.area.drag != nil } }
model.page = .files
wait(1)
let file = folder.appendingPathComponent("report.pdf")
try Data("x".utf8).write(to: file)
// AppKit gives a drop to one view only: ask it which one, at the middle of every folder and beside the list
func receiver(at point: NSPoint) -> FileAreaView? {
    let name = Selector(("_findDragTargetFrom:"))
    typealias Find = @convention(c) (AnyObject, Selector, AnyObject) -> AnyObject?
    guard window.responds(to: name) else { print("this macOS can not tell where a drop goes"); return nil }
    let view = unsafeBitCast(window.method(for: name), to: Find.self)(window, name, Drag([folder], at: point))
    return (view as? DropView)?.area(at: point)
}
var wrong = 0
for area in areas(window.contentView!) where area.area.folder != nil && area.area.drag != nil && !area.bounds.intersection(area.visibleRect).isEmpty {
    if receiver(at: area.convert(NSPoint(x: area.bounds.midX, y: area.bounds.midY), to: nil)) !== area {
        wrong += 1
        print("a drop does not reach a row of", area.area.folder!.path)
    }
}
if receiver(at: NSPoint(x: 150, y: 300))?.area.folder?.onlyFiles != true { wrong += 1; print("a drop beside the list is lost") }
if receiver(at: NSPoint(x: 600, y: 60))?.area.folder?.path != "" { wrong += 1; print("a drop under the rows is lost") }
print("wrong places for a drop:", wrong)
if let download = row("Download") {
    let drag = Drag([file], download)
    print("over Download:", download.draggingEntered(drag) == .copy)
    save("files-drop-on-folder", after: 0.5) // before it opens by itself
    wait(1)
    print("the folder opened by itself:", areas(window.contentView!).contains { $0.area.folder?.path == "Download" && $0.area.folder?.open == nil })
}
model.page = .home
wait(0.5)
model.page = .files
wait(1)
if let area = areas(window.contentView!).first(where: { $0.area.folder?.path == "" && $0.area.drag != nil }) {
    let drag = Drag([file, folder], area)
    _ = area.draggingEntered(drag)
    save("files-drop-in-list")
    area.leave()
    let rows = areas(window.contentView!).filter { $0.area.drag != nil }
    rows[1].area.click?(.command)
    wait(0.2)
    areas(window.contentView!).filter { $0.area.drag != nil }[6].area.click?(.shift)
    save("files-selected")
}
let chip = MainActor.assumeIsolated { DragChip(name: "holiday.mp4", icon: fileIcon("holiday.mp4", folder: false)).image }
try NSBitmapImageRep(data: chip.tiffRepresentation!)!.representation(using: .png, properties: [:])!
    .write(to: URL(fileURLWithPath: "\(out)/drag-image.png"))
UserDefaults.standard.removePersistentDomain(forName: ProcessInfo.processInfo.processName)
server.terminate()
exit(wrong == 0 ? 0 : 1)
