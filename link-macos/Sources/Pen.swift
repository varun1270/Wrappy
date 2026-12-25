import AppKit

/// Where the pen of a tablet is, in the message of Pen.java.
struct PenState: Equatable {
    var down = false, eraser = false, button = false, secondButton = false
    var x = 0.0, y = 0.0, pressure = 0.0 // from 0 to 1
    var tiltX = 0.0, tiltY = 0.0 // in degrees, to the right and to the bottom

    init() {}

    init?(_ message: Data) {
        let bytes = [UInt8](message)
        guard bytes.count == 17, bytes[0] == 4 else { return nil }
        func part(_ index: Int) -> Double { Double(Int(bytes[index]) << 8 | Int(bytes[index + 1])) / 0xffff }
        down = bytes[1] & 1 != 0
        eraser = bytes[1] & 2 != 0
        button = bytes[1] & 4 != 0
        secondButton = bytes[1] & 8 != 0
        x = part(2)
        y = part(4)
        pressure = part(6)
        tiltX = Double(Int8(bitPattern: bytes[8]))
        tiltY = Double(Int8(bitPattern: bytes[9]))
    }
}

/// The pen of a tablet, for the apps of this Mac: the events are the ones of a graphics tablet, which also move the
/// pointer and click. The button of the pen is a right click, and the second one a middle click.
///
/// It is used on one queue.
final class Pen {
    /// macOS only accepts these events from an app allowed in Accessibility.
    static var allowed: Bool { AXIsProcessTrusted() }

    static func askPermission() {
        AXIsProcessTrustedWithOptions([kAXTrustedCheckOptionPrompt.takeUnretainedValue(): true] as CFDictionary)
    }

    private static let device: Int64 = 0x57 // any number, always the same
    private static let steepest = 60.0 // the tilt that the apps expect for the maximum

    private let post: (CGEvent) -> Void
    private let source = CGEventSource(stateID: .hidSystemState)
    private var last: (state: PenState, point: CGPoint)? // while the pen is near the screen
    private var pressed: CGMouseButton?
    private var finished = false // the button was released before the tip
    private var click = (button: CGMouseButton.left, time: 0.0, point: CGPoint.zero, count: 0)
    private var time = 0.0 // of the last position

    init(post: @escaping (CGEvent) -> Void = { $0.post(tap: .cghidEventTap) }) {
        self.post = post
        source?.localEventsSuppressionInterval = 0 // the mouse still works
    }

    /// The pen is there on this display, with these bounds.
    func move(_ state: PenState, in bounds: CGRect) {
        time = CACurrentMediaTime()
        if let last, last.state.eraser != state.eraser { leave() }
        if last == nil { near(true, eraser: state.eraser) }
        // the last pixel, not the next display
        let point = CGPoint(x: bounds.minX + min(state.x * bounds.width, bounds.width - 1),
                            y: bounds.minY + min(state.y * bounds.height, bounds.height - 1))
        let wanted: CGMouseButton? = state.button ? .right : state.secondButton ? .center : state.down ? .left : nil
        if !state.down { finished = false }
        // a line goes on if a button is pressed meanwhile
        if let button = pressed, button == .left ? !state.down : button != wanted {
            pressed = nil
            finished = state.down
            send(button, .up, state, point)
        } else if let button = pressed {
            send(button, .drag, state, point)
        } else if let wanted, !finished {
            if last?.point != point { send(nil, .drag, state, point) }
            count(wanted, point)
            pressed = wanted
            send(wanted, .down, state, point)
        } else {
            send(nil, .drag, state, point)
        }
        last = (state, point)
    }

    /// The pen is away, or the connection is lost: nothing stays pressed.
    func leave() {
        guard let last else { return }
        if let button = pressed {
            pressed = nil
            var state = last.state
            state.pressure = 0
            send(button, .up, state, last.point)
        }
        self.last = nil
        finished = false
        near(false, eraser: last.state.eraser)
    }

    /// Android does not always tell that the pen is away. To be called regularly.
    func leaveIfIdle() {
        if pressed == nil, CACurrentMediaTime() - time > 1 { leave() }
    }

    private func count(_ button: CGMouseButton, _ point: CGPoint) {
        let again = button == click.button && time - click.time < NSEvent.doubleClickInterval
            && abs(point.x - click.point.x) < 5 && abs(point.y - click.point.y) < 5
        click = (button, time, point, again ? click.count + 1 : 1)
    }

    private func near(_ entering: Bool, eraser: Bool) {
        guard let event = CGEvent(source: source) else { return }
        event.type = .tabletProximity
        event.setIntegerValueField(.tabletProximityEventEnterProximity, value: entering ? 1 : 0)
        event.setIntegerValueField(.tabletProximityEventPointerType, value: Int64(
            (eraser ? NSEvent.PointingDeviceType.eraser : .pen).rawValue))
        // the apps recognize the pen of the next events by these numbers
        for field in [CGEventField.tabletProximityEventDeviceID, .tabletProximityEventTabletID,
                      .tabletProximityEventSystemTabletID, .tabletProximityEventVendorUniqueID] {
            event.setIntegerValueField(field, value: Self.device)
        }
        event.setIntegerValueField(.tabletProximityEventPointerID, value: eraser ? 2 : 1)
        event.setIntegerValueField(.tabletProximityEventCapabilityMask, value: Int64(
            NX_TABLET_CAPABILITY_DEVICEIDMASK | NX_TABLET_CAPABILITY_ABSXMASK | NX_TABLET_CAPABILITY_ABSYMASK
                | NX_TABLET_CAPABILITY_BUTTONSMASK | NX_TABLET_CAPABILITY_TILTXMASK | NX_TABLET_CAPABILITY_TILTYMASK
                | NX_TABLET_CAPABILITY_PRESSUREMASK))
        post(event)
    }

    private enum Step { case down, drag, up }

    private func send(_ button: CGMouseButton?, _ step: Step, _ state: PenState, _ point: CGPoint) {
        let type: CGEventType = switch (button, step) {
        case (nil, _): .mouseMoved
        case (.left, .down): .leftMouseDown
        case (.left, .drag): .leftMouseDragged
        case (.left, .up): .leftMouseUp
        case (.right, .down): .rightMouseDown
        case (.right, .drag): .rightMouseDragged
        case (.right, .up): .rightMouseUp
        case (_, .down): .otherMouseDown
        case (_, .drag): .otherMouseDragged
        case (_, .up): .otherMouseUp
        }
        guard let event = CGEvent(mouseEventSource: source, mouseType: type, mouseCursorPosition: point,
                                  mouseButton: button ?? .left) else { return }
        event.setIntegerValueField(.mouseEventSubtype, value: Int64(CGEventMouseSubtype.tabletPoint.rawValue))
        event.setDoubleValueField(.mouseEventPressure, value: state.pressure)
        event.setDoubleValueField(.tabletEventPointPressure, value: state.pressure)
        event.setIntegerValueField(.tabletEventDeviceID, value: Self.device)
        event.setIntegerValueField(.tabletEventPointX, value: Int64(state.x * 0xffff))
        event.setIntegerValueField(.tabletEventPointY, value: Int64(state.y * 0xffff))
        event.setIntegerValueField(.tabletEventPointButtons, value: (state.down ? 1 : 0) | (state.button ? 2 : 0)
            | (state.secondButton ? 4 : 0))
        // for macOS, the vertical one is positive to the top: Qt and Chromium also read it so
        event.setDoubleValueField(.tabletEventTiltX, value: Self.scaled(state.tiltX))
        event.setDoubleValueField(.tabletEventTiltY, value: Self.scaled(-state.tiltY))
        if button != nil { event.setIntegerValueField(.mouseEventClickState, value: Int64(click.count)) }
        if let last {
            event.setDoubleValueField(.mouseEventDeltaX, value: point.x - last.point.x)
            event.setDoubleValueField(.mouseEventDeltaY, value: point.y - last.point.y)
        }
        post(event)
    }

    private static func scaled(_ degrees: Double) -> Double { max(-1, min(1, degrees / steepest)) }
}
