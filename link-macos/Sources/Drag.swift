import SwiftUI

/// The files of the phone, or of this Mac, which are dragged from this app.
final class DragSource: NSObject, NSDraggingSource {
    /// During a drag: the view it started from may disappear, when a folder opens.
    private(set) static var current: DragSource?

    let phone: Phone
    let items: [PhoneItem]

    init(_ items: [PhoneItem], of phone: Phone) {
        self.items = items
        self.phone = phone
    }

    func start(_ writers: [(NSPasteboardWriting, NSImage)], from view: NSView, _ event: NSEvent) {
        let point = view.convert(event.locationInWindow, from: nil)
        let dragged = writers.enumerated().map { index, writer in
            let item = NSDraggingItem(pasteboardWriter: writer.0)
            let size = writer.1.size, shift = CGFloat(min(index, 3)) * 5
            item.setDraggingFrame(NSRect(x: point.x - 24 + shift, y: point.y - size.height / 2 + (view.isFlipped ? shift : -shift),
                                         width: size.width, height: size.height), contents: writer.1)
            return item
        }
        guard !dragged.isEmpty else { return }
        Self.current = self
        view.beginDraggingSession(with: dragged, event: event, source: self).animatesToStartingPositionsOnCancelOrFail = true
    }

    /// Outside, it is always a copy: nothing is removed from the phone.
    func draggingSession(_ session: NSDraggingSession, sourceOperationMaskFor context: NSDraggingContext) -> NSDragOperation {
        context == .outsideApplication ? .copy : [.copy, .move]
    }

    func ignoreModifierKeys(for session: NSDraggingSession) -> Bool { true }

    func draggingSession(_ session: NSDraggingSession, endedAt point: NSPoint, operation: NSDragOperation) {
        Self.current = nil
    }
}

/// What the pointer holds.
enum Dragged {
    case files([URL]) // of this Mac
    case items([PhoneItem]) // of this phone

    init?(_ info: NSDraggingInfo, _ phone: Phone) {
        if let source = DragSource.current, !source.items.isEmpty {
            guard source.phone === phone, source.items.allSatisfy({ $0.path != nil }) else { return nil }
            self = .items(source.items)
        } else {
            let files = info.draggingPasteboard.readObjects(forClasses: [NSURL.self],
                                                            options: [.urlReadingFileURLsOnly: true]) as? [URL] ?? []
            if files.isEmpty { return nil }
            self = .files(files)
        }
    }

    /// A folder does not go into itself, nor something where it already is.
    func canGo(to folder: String) -> Bool {
        guard case .items(let items) = self else { return true }
        return items.allSatisfy { item in
            guard let path = item.path else { return false }
            return parentPath(path) != folder && path != folder && !folder.hasPrefix(path + "/")
        }
    }
}

/// A folder of the phone under the pointer.
struct DropFolder {
    let path: String
    let phone: Phone
    let over: (Dragged?) -> Void
    let drop: (Dragged) -> Void
    /// When the pointer stays over it.
    var open: (() -> Void)?
    /// Files of this Mac, but not those of the phone.
    var onlyFiles = false
}

/// The mouse over a file: SwiftUI can neither promise files to the Finder, nor drag several of them.
struct FileArea: NSViewRepresentable {
    var folder: DropFolder?
    /// Start to drag, from this view.
    var drag: ((NSView, NSEvent) -> Void)?
    var click: ((NSEvent.ModifierFlags) -> Void)?
    var hover: ((Bool) -> Void)?
    var menu: [(String, () -> Void)] = []

    func makeNSView(context: Context) -> FileAreaView { FileAreaView() }

    func updateNSView(_ view: FileAreaView, context: Context) { view.area = self }

    static func dismantleNSView(_ view: FileAreaView, coordinator: ()) { view.leave() }
}

final class FileAreaView: NSView {
    var area = FileArea() {
        didSet {
            if area.folder?.path != oldValue.folder?.path { spring?.invalidate() }
        }
    }
    /// Those which exist, for DropView.
    fileprivate static let all = NSHashTable<FileAreaView>.weakObjects()
    private var pressed: NSEvent?
    private var spring: Timer?
    private var target: DropFolder? // while something is over it

    override init(frame: NSRect) {
        super.init(frame: frame)
        Self.all.add(self)
    }

    required init?(coder: NSCoder) { fatalError() }

    override var mouseDownCanMoveWindow: Bool { false }
    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }
    override func isAccessibilityElement() -> Bool { false } // the row is

    // MARK: Mouse

    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        trackingAreas.filter { $0.owner === self }.forEach(removeTrackingArea)
        addTrackingArea(NSTrackingArea(rect: .zero, options: [.mouseEnteredAndExited, .activeInKeyWindow, .inVisibleRect], owner: self))
    }

    override func mouseEntered(with event: NSEvent) { area.hover?(true) }
    override func mouseExited(with event: NSEvent) { area.hover?(false) }
    override func mouseDown(with event: NSEvent) { pressed = event }

    override func mouseDragged(with event: NSEvent) {
        guard let start = pressed, let drag = area.drag,
              hypot(event.locationInWindow.x - start.locationInWindow.x,
                    event.locationInWindow.y - start.locationInWindow.y) > 4 else { return }
        pressed = nil
        drag(self, start)
    }

    override func mouseUp(with event: NSEvent) {
        if pressed != nil { area.click?(event.modifierFlags) }
        pressed = nil
    }

    override func menu(for event: NSEvent) -> NSMenu? {
        guard !area.menu.isEmpty else { return nil }
        let menu = NSMenu()
        for (index, entry) in area.menu.enumerated() {
            let item = menu.addItem(withTitle: entry.0, action: #selector(choose), keyEquivalent: "")
            item.target = self
            item.tag = index
        }
        return menu
    }

    @objc private func choose(_ item: NSMenuItem) {
        if area.menu.indices.contains(item.tag) { area.menu[item.tag].1() }
    }

    // MARK: Drop, called by DropView

    private func content(_ info: NSDraggingInfo) -> Dragged? {
        guard let folder = area.folder, let dragged = Dragged(info, folder.phone), dragged.canGo(to: folder.path) else { return nil }
        if folder.onlyFiles, case .items = dragged { return nil }
        return dragged
    }

    private func operation(_ dragged: Dragged?) -> NSDragOperation {
        switch dragged {
        case .files: return .copy
        case .items: return .move
        case nil: return []
        }
    }

    override func draggingEntered(_ info: NSDraggingInfo) -> NSDragOperation {
        let dragged = content(info)
        if let dragged {
            target = area.folder
            target?.over(dragged)
        }
        // a folder which can not receive it may contain one which can, unless it is moved itself
        if let folder = area.folder, folder.open != nil, let all = Dragged(info, folder.phone), !Self.moves(folder.path, all) {
            spring?.invalidate()
            let timer = Timer(timeInterval: 0.9, repeats: false) { [weak self] _ in self?.area.folder?.open?() }
            RunLoop.main.add(timer, forMode: .common) // also during a drag
            spring = timer
        }
        return operation(dragged)
    }

    private static func moves(_ path: String, _ dragged: Dragged) -> Bool {
        guard case .items(let items) = dragged else { return false }
        return items.contains { $0.path == path }
    }

    override func draggingUpdated(_ info: NSDraggingInfo) -> NSDragOperation {
        scroll(info)
        let dragged = content(info)
        if let dragged { // again, since another folder may have been opened meanwhile
            target = area.folder
            target?.over(dragged)
        }
        return operation(dragged)
    }

    /// Near the top or the bottom of the list, show what is further.
    private func scroll(_ info: NSDraggingInfo) {
        guard let list = enclosingScrollView, let document = list.documentView else { return }
        let point = list.convert(info.draggingLocation, from: nil)
        let top = list.isFlipped ? point.y - list.bounds.minY : list.bounds.maxY - point.y
        let bottom = list.bounds.height - top
        guard min(top, bottom) < 30 else { return }
        let clip = list.contentView
        let down = (bottom < 30) == document.isFlipped
        var bounds = clip.bounds
        bounds.origin.y += down ? 9 : -9
        clip.scroll(to: clip.constrainBoundsRect(bounds).origin)
        list.reflectScrolledClipView(clip)
    }

    func leave() {
        spring?.invalidate()
        spring = nil
        target?.over(nil)
        target = nil
    }

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        if window == nil { leave() }
    }

    override func performDragOperation(_ info: NSDraggingInfo) -> Bool {
        guard let dragged = content(info), let folder = area.folder else { return false }
        leave()
        folder.drop(dragged)
        return true
    }
}

/// Receives everything which is dropped on the window, behind its content: AppKit does not find the views which are inside
/// a glass card of SwiftUI (a view without a size holds them), so this one gives it to the file area under the pointer.
struct WindowDrop: NSViewRepresentable {
    /// Beside the folders.
    var folder: DropFolder

    func makeNSView(context: Context) -> DropView { DropView() }

    func updateNSView(_ view: DropView, context: Context) { view.rest.area = FileArea(folder: folder) }

    static func dismantleNSView(_ view: DropView, coordinator: ()) { view.rest.leave() }
}

final class DropView: NSView {
    let rest = FileAreaView()
    private weak var over: FileAreaView?

    override init(frame: NSRect) {
        super.init(frame: frame)
        registerForDraggedTypes([.fileURL] + NSFilePromiseReceiver.readableDraggedTypes.map { .init($0) })
    }

    required init?(coder: NSCoder) { fatalError() }

    override func hitTest(_ point: NSPoint) -> NSView? { nil } // not for the mouse

    /// The smallest one: a row is over the list.
    func area(at point: NSPoint) -> FileAreaView {
        func size(_ view: NSView) -> CGFloat { view.bounds.width * view.bounds.height }
        return FileAreaView.all.allObjects.filter {
            $0.window === window && $0 !== rest && $0.area.folder != nil && !$0.isHiddenOrHasHiddenAncestor
                && $0.bounds.intersection($0.visibleRect).contains($0.convert(point, from: nil))
        }.min { size($0) < size($1) } ?? rest
    }

    override func draggingEntered(_ info: NSDraggingInfo) -> NSDragOperation { draggingUpdated(info) }

    override func draggingUpdated(_ info: NSDraggingInfo) -> NSDragOperation {
        let area = area(at: info.draggingLocation)
        if area === over { return area.draggingUpdated(info) }
        over?.leave()
        over = area
        return area.draggingEntered(info)
    }

    private func leave() {
        over?.leave()
        over = nil
    }

    override func draggingExited(_ info: NSDraggingInfo?) { leave() }
    override func draggingEnded(_ info: NSDraggingInfo) { leave() }

    override func performDragOperation(_ info: NSDraggingInfo) -> Bool {
        defer { leave() }
        return area(at: info.draggingLocation).performDragOperation(info)
    }
}

/// What follows the pointer. macOS adds the number of items.
struct DragChip: View {
    let name, icon: String
    var picture: NSImage?
    @Environment(\.theme) private var theme

    var body: some View {
        HStack(spacing: 9) {
            if let picture {
                Image(nsImage: picture).resizable().scaledToFill().frame(width: 40, height: 40)
                    .clipShape(RoundedRectangle(cornerRadius: 9, style: .continuous))
            } else {
                Image(systemName: icon).font(.system(size: 17)).foregroundStyle(theme.accent).frame(width: 30, height: 30)
            }
            Text(name).font(.system(size: 13.5, weight: .semibold)).foregroundStyle(Theme.ink)
                .lineLimit(1).truncationMode(.middle).frame(maxWidth: 190).fixedSize()
        }
        .padding(.leading, 6).padding(.trailing, 12).padding(.vertical, 5)
        .background(.white.opacity(0.94), in: RoundedRectangle(cornerRadius: 13, style: .continuous))
        .overlay(RoundedRectangle(cornerRadius: 13, style: .continuous).strokeBorder(theme.accent.opacity(0.55), lineWidth: 1.5))
        .padding(3)
    }

    @MainActor var image: NSImage {
        let renderer = ImageRenderer(content: self)
        renderer.scale = 2
        return renderer.nsImage ?? NSImage(size: NSSize(width: 40, height: 40))
    }
}

/// Drag these items of the phone, the first one being under the pointer.
@MainActor func startDrag(_ items: [PhoneItem], of phone: Phone, from view: NSView, _ event: NSEvent) {
    let writers = items.enumerated().map { index, item in
        let photo = (item.request["photo"] as? Int).flatMap { cached(phone, "thumbnail", "\($0)") }
        // the ones behind are hidden: do not draw hundreds of them
        let image = index < 4 ? DragChip(name: item.name, icon: fileIcon(item.name, folder: item.folder), picture: photo).image : NSImage(size: NSSize(width: 1, height: 1))
        return (PhonePromise(item, of: phone).provider as NSPasteboardWriting, image)
    }
    DragSource(items, of: phone).start(writers, from: view, event)
}

/// Drag a file which has been received.
@MainActor func startDrag(_ file: URL, of phone: Phone, from view: NSView, _ event: NSEvent) {
    DragSource([], of: phone).start([(file as NSURL, DragChip(name: file.lastPathComponent, icon: "doc",
        picture: NSWorkspace.shared.icon(forFile: file.path)).image)], from: view, event)
}

func fileIcon(_ name: String, folder: Bool) -> String {
    if folder { return "folder.fill" }
    switch (name as NSString).pathExtension.lowercased() {
    case "jpg", "jpeg", "png", "webp", "gif", "heic": return "photo"
    case "mp4", "mkv", "mov", "webm", "3gp": return "film"
    case "mp3", "m4a", "ogg", "opus", "wav", "flac": return "music.note"
    case "zip", "rar", "7z", "apk", "gz": return "shippingbox"
    case "pdf", "txt", "doc", "docx", "md": return "doc.text"
    default: return "doc"
    }
}

/// A list where several things can be selected, as in the Finder.
struct Selection<ID: Hashable>: Equatable {
    private(set) var ids = Set<ID>()
    private var anchor: ID?

    var isEmpty: Bool { ids.isEmpty }
    func contains(_ id: ID) -> Bool { ids.contains(id) }
    mutating func clear() { self = Selection() }
    mutating func keep(_ all: [ID]) { ids.formIntersection(all) }

    /// Shift selects everything from the last click, cmd or toggle change only this one.
    mutating func click(_ id: ID, _ keys: NSEvent.ModifierFlags, in all: [ID], toggle: Bool = false) {
        if keys.contains(.shift), let anchor, let from = all.firstIndex(of: anchor), let to = all.firstIndex(of: id) {
            ids.formUnion(all[min(from, to)...max(from, to)])
            return
        }
        if toggle || !keys.isDisjoint(with: [.command, .shift]) { ids.formSymmetricDifference([id]) } else { ids = [id] }
        anchor = id
    }
}

struct SelectionBar: View {
    let title: String
    let clear, save: () -> Void
    @Environment(\.theme) private var theme

    var body: some View {
        HStack(spacing: 10) {
            Text(title).font(.system(size: 13.5, weight: .medium)).padding(.horizontal, 10)
            SmallButton("Clear", action: clear)
            Button(action: save) {
                Text("Save to this Mac").font(.system(size: 13.5, weight: .semibold)).foregroundStyle(.white)
                    .padding(.horizontal, 18).frame(height: 36)
            }.buttonStyle(Pressable(radius: 18, fill: theme.accent, solid: true))
        }
        .padding(8).glass(Capsule(), white: 0.7)
        .padding(.bottom, 22).transition(.move(edge: .bottom).combined(with: .opacity))
    }
}
