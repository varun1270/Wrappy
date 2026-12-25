import SwiftUI

/// The logo, in one color.
struct Mark: View {
    let size: CGFloat

    var body: some View {
        ZStack {
            ForEach(0..<3) { index in
                Leaf().fill(.white.opacity([0.38, 0.55, 0.95][index]))
                    .rotationEffect(.degrees([-9, 10, 27][index]), anchor: .bottomLeading)
                    .scaleEffect([1, 0.95, 0.88][index], anchor: .bottomLeading)
            }
        }.frame(width: size, height: size)
    }
}

/// The 3D phone which is chosen in Wrappy, with its color and its skin.
final class PhoneLook: ObservableObject {
    struct Choice: Equatable { var model = "", color = "", skin = "" }

    static let shared = PhoneLook()
    @Published private(set) var choice = Choice()

    private static let folder = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        .appendingPathComponent("wrappy/phone-3d")

    /// The size of a picture of its screen, in points.
    var screen: CGSize { CGSize(width: 194, height: (194 * CGFloat(link_phone3d_get_screen_ratio(choice.model))).rounded()) }

    var skin: CGImage? {
        guard !choice.skin.isEmpty else { return nil }
        let file = Self.folder.appendingPathComponent("skins").appendingPathComponent(choice.skin)
        return NSImage(contentsOf: file)?.cgImage(forProposedRect: nil, context: nil, hints: nil)
    }

    private init() {
        load()
        NotificationCenter.default.addObserver(forName: NSApplication.didBecomeActiveNotification, object: nil,
                                               queue: .main) { [weak self] _ in self?.load() }
    }

    /// Read what sc_phone3d_settings_save() has written.
    func load() {
        var values: [String: String] = [:]
        let text = try? String(contentsOf: Self.folder.appendingPathComponent("settings.txt"), encoding: .utf8)
        for line in (text ?? "").split(separator: "\n") {
            let parts = line.split(separator: "=", maxSplits: 1).map(String.init)
            if parts.count == 2 { values[parts[0]] = parts[1] }
        }
        let model = values["model"] ?? ""
        let new = Choice(model: model, color: values["color.\(model)"] ?? "", skin: values["skin"] ?? "")
        if new != choice { choice = new }
    }
}

/// The 3D phone of Wrappy, that the user can take and turn. It shows what the real one has now.
///
/// Nothing is drawn, nor computed, while it does not move.
struct Phone3D: NSViewRepresentable {
    struct State: Equatable {
        var connected = false, ringing = false, torch = false
        /// Changes when a notification arrives.
        var latest: String?
        var pose: PhonePresence.Pose?
        var proximity: Double?
    }

    let state: State
    let screen: CGImage?
    let open: () -> Void
    @ObservedObject private var look = PhoneLook.shared
    @Environment(\.accessibilityReduceMotion) private var still

    init(state: State, screen: CGImage?, open: @escaping () -> Void) {
        self.state = state
        self.screen = screen
        self.open = open
    }

    func makeNSView(context: Context) -> Phone3DView { Phone3DView() }

    func updateNSView(_ view: Phone3DView, context: Context) {
        view.still = still
        view.open = open
        view.wear(look.choice)
        view.show(screen)
        view.set(state)
    }
}

final class Phone3DView: NSView {
    var still = false
    var open: () -> Void = {}

    private static let rest = CGPoint(x: 0.36, y: 0.05) // seen a bit from the side
    private static let margin: CGFloat = 48 // around the view, for its shadow and the light of its flash
    private static let ready = link_phone3d_init()
    /// Drawing takes some milliseconds, that the window does not wait for.
    private static let queue = DispatchQueue(label: "phone-3d", qos: .userInteractive)

    /// Only used in the queue.
    private final class Drawing {
        var phone: OpaquePointer?
        deinit {
            if let phone { Phone3DView.queue.async { link_phone3d_destroy(phone) } }
        }
    }

    private let drawing = Drawing()
    private let picture = CALayer()
    private var busy = false, changed = false
    private var link: CADisplayLink?
    private var last: CFTimeInterval = 0
    private var state: Phone3D.State?
    private var choice: PhoneLook.Choice?
    private var shown: CGImage?
    private var drawn = CGPoint.zero // the angles of the last drawing
    private var drawnRoll: CGFloat = 0

    // angles: x turns it around the vertical axis, y around the horizontal one
    private var angle = CGPoint(x: -2.4, y: 0.25), speed = CGPoint.zero, lean = CGPoint.zero
    private var side: CGFloat = 0 // the half turns: an odd number shows its back
    private var trackedYaw: CGFloat?
    private var trackedRoll: CGFloat?
    private var dragged: CGFloat = 0, dragging = false, lastDrag: TimeInterval = 0
    private var size: CGFloat = 0.8, sizeSpeed: CGFloat = 0
    private var positionX: CGFloat = 0
    private var poseRoll: CGFloat = 0
    private var light: CGFloat = 0 // of the flash

    init() {
        super.init(frame: .zero)
        wantsLayer = true
        layer?.addSublayer(picture)
        picture.contentsGravity = .resizeAspect
        if Self.ready {
            Self.queue.async { [drawing] in drawing.phone = link_phone3d_create() }
        }
        setAccessibilityElement(true)
        setAccessibilityRole(.image)
        setAccessibilityLabel("The phone. Drag to turn it, click to open it.")
    }

    @available(*, unavailable) required init?(coder: NSCoder) { fatalError() }

    // MARK: What it shows

    func wear(_ new: PhoneLook.Choice) {
        guard new != choice else { return }
        choice = new
        let skin = PhoneLook.shared.skin
        Self.queue.async { [drawing] in
            guard let phone = drawing.phone else { return }
            link_phone3d_set_model(phone, new.model, new.color)
            if let skin, let pixels = Self.pixels(skin) {
                link_phone3d_set_skin(phone, pixels, Int32(skin.width), Int32(skin.height))
            } else {
                link_phone3d_set_skin(phone, nil, 0, 0)
            }
        }
        draw()
    }

    func show(_ image: CGImage?) {
        guard let image, image !== shown else { return }
        shown = image
        Self.queue.async { [drawing] in
            guard let phone = drawing.phone, let pixels = Self.pixels(image) else { return }
            link_phone3d_set_screen(phone, pixels, Int32(image.width), Int32(image.height))
        }
        draw()
    }

    func set(_ new: Phone3D.State) {
        guard new != state else { return }
        let old = state
        state = new
        if let yaw = trackingPose?.yaw(near: trackedYaw ?? angle.x - side * .pi) {
            trackedYaw = yaw
        } else if let yaw = trackedYaw {
            side += 2 * (yaw / (2 * .pi)).rounded()
            trackedYaw = nil
        }
        if let pose = trackingPose {
            if let roll = pose.roll(near: trackedRoll ?? poseRoll) { trackedRoll = roll }
        } else {
            trackedRoll = nil
            poseRoll = poseRoll.remainder(dividingBy: 2 * .pi)
        }
        if new.torch != (old?.torch ?? false) { // look at the flash using the shortest turn
            let facing: CGFloat = new.torch ? 1 : 0
            let offset = (trackedYaw ?? 0) + facing * .pi
            side = facing + 2 * ((angle.x - offset) / (2 * .pi)).rounded()
        }
        if new.connected && old?.connected == false { angle.x -= 2 * .pi } // a full turn, to say hello
        if let latest = new.latest, let old, latest != old.latest, new.connected, trackingPose == nil { speed.y += 1.6 }
        move()
    }

    private var trackingPose: PhonePresence.Pose? { state?.torch == true ? nil : state?.pose }

    private static func context(_ width: Int, _ height: Int, _ data: UnsafeMutableRawPointer?) -> CGContext? {
        CGContext(data: data, width: width, height: height, bitsPerComponent: 8, bytesPerRow: 4 * width,
                  space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)
    }

    private static func pixels(_ image: CGImage) -> [UInt8]? {
        var pixels = [UInt8](repeating: 0, count: 4 * image.width * image.height)
        let drawn = pixels.withUnsafeMutableBytes { buffer -> Bool in
            guard let context = context(image.width, image.height, buffer.baseAddress) else { return false }
            context.draw(image, in: CGRect(x: 0, y: 0, width: image.width, height: image.height))
            return true
        }
        return drawn ? pixels : nil
    }

    // MARK: The drawing

    /// Draw it as it is now, once the current drawing is done.
    private func draw() {
        guard !busy else {
            changed = true
            return
        }
        let scale = window?.backingScaleFactor ?? 2
        let margin = Int(Self.margin * scale)
        let width = Int(bounds.width * scale) + 2 * margin, height = Int(bounds.height * scale) + 2 * margin
        guard window != nil, bounds.width > 1, bounds.height > 1 else { return }
        busy = true
        changed = false
        drawn = angle
        drawnRoll = poseRoll
        let yaw = Float(angle.x.remainder(dividingBy: 2 * .pi)), pitch = Float(angle.y), light = Float(light)
        let roll = Float(poseRoll.remainder(dividingBy: 2 * .pi))
        let localPitch = trackingPose != nil
        Self.queue.async { [weak self, drawing] in
            var image: CGImage?
            if let phone = drawing.phone, let context = Self.context(width, height, nil), let data = context.data,
               link_phone3d_draw(phone, Int32(width), Int32(height), Int32(margin), yaw, pitch, roll, localPitch, light,
                                 data.assumingMemoryBound(to: UInt8.self)) {
                image = context.makeImage()
            }
            DispatchQueue.main.async {
                guard let self else { return }
                if let image {
                    CATransaction.begin()
                    CATransaction.setDisableActions(true)
                    self.picture.contents = image
                    CATransaction.commit()
                }
                self.busy = false
                if self.changed { self.draw() }
            }
        }
    }

    override func layout() {
        super.layout()
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        picture.bounds = CGRect(origin: .zero, size: bounds.insetBy(dx: -Self.margin, dy: -Self.margin).size)
        picture.position = CGPoint(x: bounds.midX, y: bounds.midY)
        CATransaction.commit()
        draw()
    }

    override func viewDidChangeBackingProperties() {
        super.viewDidChangeBackingProperties()
        draw()
    }

    // MARK: The movement

    private func move() {
        if still {
            angle = target
            (speed, size, light) = (.zero, 1, state?.torch == true ? 1 : 0)
            positionX = 0
            poseRoll = 0
            place()
        } else if link == nil, window != nil {
            last = 0
            link = displayLink(target: self, selector: #selector(step))
            link?.preferredFrameRateRange = CAFrameRateRange(minimum: 30, maximum: 60, preferred: 60)
            link?.add(to: .main, forMode: .common)
        }
    }

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        link?.invalidate()
        link = nil
        if window != nil { move() }
    }

    private var target: CGPoint {
        let away: CGFloat = state?.connected == true ? 0 : 0.2
        guard let pose = trackingPose else {
            return CGPoint(x: side * .pi + Self.rest.x + away + lean.x * 0.22, y: Self.rest.y + lean.y * 0.14)
        }
        return CGPoint(x: side * .pi + (trackedYaw ?? 0), y: pose.displayPitch)
    }

    private var targetSize: CGFloat {
        let resting = state?.proximity.map { 0.93 + $0 * 0.13 } ?? 1
        return resting + (dragging ? 0.035 : 0)
    }

    @objc private func step(_ link: CADisplayLink) {
        let now = link.targetTimestamp
        let elapsed = last == 0 ? 1 / 120 : min(now - last, 0.05)
        var left = elapsed
        last = now
        let destination = target
        let goalSize = targetSize
        let pose = trackingPose
        let goalPosition = (pose?.lean ?? 0) * 8
        let goalRoll = trackedRoll ?? 0
        let stiffness = CGPoint(x: pose == nil ? 46 : 120, y: pose == nil ? 60 : 120)
        let damping = CGPoint(x: pose == nil ? 9.6 : 22, y: pose == nil ? 10 : 22)
        while left > 0 { // small steps, so that it is the same at any frame rate
            let dt = CGFloat(min(left, 1 / 240))
            left -= Double(dt)
            if !dragging {
                speed.x += ((destination.x - angle.x) * stiffness.x - speed.x * damping.x) * dt
                speed.y += ((destination.y - angle.y) * stiffness.y - speed.y * damping.y) * dt
                angle.x += speed.x * dt
                angle.y += speed.y * dt
            }
            sizeSpeed += ((goalSize - size) * 85 - sizeSpeed * 17) * dt
            size += sizeSpeed * dt
        }
        let lit: CGFloat = state?.torch == true ? 1 : 0
        let blend = 1 - exp(-CGFloat(elapsed) * 7)
        positionX += (goalPosition - positionX) * blend
        poseRoll += (goalRoll - poseRoll) * blend
        light += (lit - light) * min(1, CGFloat(elapsed) * 7)
        if abs(lit - light) < 0.01 { light = lit }
        let ringing = state?.ringing == true
        place(roll: ringing && sin(now * 5) > -0.2 ? CGFloat(sin(now * 46)) * 0.035 : 0)
        let moving = abs(speed.x) + abs(speed.y) + abs(sizeSpeed) > 0.004 || light != lit
            || abs(destination.x - angle.x) + abs(destination.y - angle.y) + abs(goalSize - size) > 0.004
            || abs(goalPosition - positionX) > 0.2
            || abs(goalRoll - poseRoll) > 0.002
        if !dragging && !ringing && !moving {
            link.invalidate()
            self.link = nil
            draw()
        }
    }

    private func place(roll: CGFloat = 0) {
        let lift = (size - 1) * 25
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        picture.setAffineTransform(CGAffineTransform(translationX: positionX, y: lift)
            .rotated(by: roll).scaledBy(x: size, y: size))
        CATransaction.commit()
        // the end of a movement is too slow to be seen in every frame
        if link == nil || abs(angle.x - drawn.x) + abs(angle.y - drawn.y) + abs(poseRoll - drawnRoll) > 0.003
            || (light > 0 && light < 1) { draw() }
    }

    // MARK: The mouse

    override var mouseDownCanMoveWindow: Bool { false }
    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }

    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        trackingAreas.filter { $0.owner === self }.forEach(removeTrackingArea)
        addTrackingArea(NSTrackingArea(rect: .zero, options: [.mouseMoved, .mouseEnteredAndExited, .activeInKeyWindow, .inVisibleRect],
                                       owner: self))
    }

    override func resetCursorRects() { addCursorRect(bounds, cursor: .openHand) }

    override func mouseMoved(with event: NSEvent) {
        let point = convert(event.locationInWindow, from: nil)
        lean = CGPoint(x: point.x / max(1, bounds.width) * 2 - 1, y: 1 - point.y / max(1, bounds.height) * 2)
        if trackingPose == nil { move() }
    }

    override func mouseExited(with event: NSEvent) {
        lean = .zero
        if trackingPose == nil { move() }
    }

    override func mouseDown(with event: NSEvent) {
        dragging = true
        dragged = 0
        speed = .zero
        lastDrag = event.timestamp
        NSCursor.closedHand.push()
        move()
    }

    override func mouseDragged(with event: NSEvent) {
        let dt = CGFloat(max(event.timestamp - lastDrag, 1 / 240))
        lastDrag = event.timestamp
        let delta = CGPoint(x: event.deltaX * 0.0105, y: event.deltaY * 0.006)
        dragged += abs(event.deltaX) + abs(event.deltaY)
        angle.x += delta.x
        angle.y = min(0.7, max(-0.7, angle.y + delta.y))
        speed = CGPoint(x: speed.x * 0.6 + delta.x / dt * 0.4, y: speed.y * 0.6 + delta.y / dt * 0.4)
        if still { place() }
    }

    override func mouseUp(with event: NSEvent) {
        NSCursor.pop()
        dragging = false
        if event.timestamp - lastDrag > 0.08 { speed = .zero } // it was held
        if dragged < 4 {
            if side.truncatingRemainder(dividingBy: 2) != 0 {
                side = 0
                let front = target.x
                angle.x = front + (angle.x - front).remainder(dividingBy: 2 * .pi)
            } else if state?.connected == true { open() }
        } else {
            // it continues, up to the nearest side
            let front = target.x - side * .pi
            side = ((angle.x - front + speed.x * 0.22) / .pi).rounded()
        }
        move()
    }

}
