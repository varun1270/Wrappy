import SwiftUI

/// A sheet of the logo, which turns around its tip: the bottom left corner of the rectangle.
struct Leaf: Shape {
    var bend: CGFloat = 0

    static func path(_ size: CGFloat, bend: CGFloat, tip: CGPoint = .zero) -> CGPath {
        func point(_ x: CGFloat, _ y: CGFloat) -> CGPoint { CGPoint(x: tip.x + x * size, y: tip.y - y * size) }
        let path = CGMutablePath()
        path.move(to: tip)
        path.addCurve(to: point(0.22, 0.90), control1: point(-0.02, 0.40), control2: point(0.06, 0.84 + bend * 0.5))
        path.addCurve(to: point(0.97, 1.02), control1: point(0.44, 0.98 + bend), control2: point(0.76, 0.76 - bend))
        path.addCurve(to: tip, control1: point(1.03 + bend * 0.5, 0.42), control2: point(0.52, 0.10 - bend * 0.5))
        path.closeSubpath()
        return path
    }

    func path(in rect: CGRect) -> Path {
        Path(Self.path(min(rect.width, rect.height), bend: bend, tip: CGPoint(x: rect.minX, y: rect.maxY)))
    }
}

/// The glass leaves, rendered by link-android/art/leaves.py. They are attached at 0.1, 0.9 of their picture.
enum Glass {
    static let pictures: [CGImage] = (0..<3).compactMap { index in
        guard let url = Bundle.main.url(forResource: "leaf_\(index)", withExtension: "webp"),
              let source = CGImageSourceCreateWithURL(url as CFURL, nil) else { return nil }
        return CGImageSourceCreateImageAtIndex(source, 0, [kCGImageSourceShouldCacheImmediately: true] as CFDictionary)
    }
    static let tip = CGPoint(x: 0.1, y: 0.9)
    /// The size of the picture, for a leaf of 1.
    static let side: CGFloat = 1260.0 / 980
}

/// The leaves without movement, for the pictures.
struct StillLeaves: View {
    let size: CGFloat
    var angles: [Double] = [-33, -9, 15]

    var body: some View {
        ZStack {
            ForEach(Array(Glass.pictures.enumerated()), id: \.offset) { index, picture in
                Image(decorative: picture, scale: 1).resizable().interpolation(.high)
                    .rotationEffect(.degrees(angles[index]), anchor: UnitPoint(x: Glass.tip.x, y: Glass.tip.y))
            }
        }.frame(width: size * Glass.side, height: size * Glass.side)
    }
}

/// The large glass leaves behind everything, as on the phone. They open when the phone is connected, always move a
/// bit, and lean toward the pointer.
///
/// They are animated by the window server: the application does not work for it.
struct Leaves: NSViewRepresentable {
    var open = true
    @Environment(\.accessibilityReduceMotion) private var still

    func makeNSView(context: Context) -> LeavesView { LeavesView(still: still) }
    func updateNSView(_ view: LeavesView, context: Context) { view.set(open: open) }
}

final class LeavesView: NSView {
    private struct Sheet {
        let layer = CALayer()
        /// Each one turns in its own space: in the same one, they would cut each other where they cross.
        let space = CALayer()
        let angle, folded, sway, depth: CGFloat
    }

    private let still: Bool
    private var open: Bool?
    private let back = CAGradientLayer(), light = CAGradientLayer()
    /// From the back to the front.
    private let sheets = [
        Sheet(angle: -14, folded: -3, sway: 1.5, depth: 8),
        Sheet(angle: 6, folded: 4, sway: 1.9, depth: 16),
        Sheet(angle: 26, folded: 11, sway: 2.3, depth: 26),
    ]

    init(still: Bool) {
        self.still = still
        super.init(frame: .zero)
        wantsLayer = true
        layer?.masksToBounds = true
        back.colors = [CGColor(srgbRed: 0.98, green: 0.985, blue: 1, alpha: 1),
                       CGColor(srgbRed: 0.84, green: 0.89, blue: 0.99, alpha: 1)]
        light.type = .radial
        light.colors = [CGColor(srgbRed: 0.42, green: 0.62, blue: 1, alpha: 0.55), CGColor(srgbRed: 0.42, green: 0.62, blue: 1, alpha: 0)]
        light.startPoint = CGPoint(x: 0.5, y: 0.5)
        light.endPoint = CGPoint(x: 1, y: 1)
        var far = CATransform3DIdentity
        far.m34 = -1 / 1600
        back.addSublayer(light)
        for (index, sheet) in sheets.enumerated() {
            sheet.layer.anchorPoint = Glass.tip
            sheet.layer.contentsGravity = .resize
            sheet.layer.minificationFilter = .trilinear
            if index < Glass.pictures.count { sheet.layer.contents = Glass.pictures[index] }
            sheet.space.sublayerTransform = far
            sheet.space.addSublayer(sheet.layer)
            back.addSublayer(sheet.space)
        }
        back.isGeometryFlipped = true
        layer?.addSublayer(back)
        addTrackingArea(NSTrackingArea(rect: .zero, options: [.mouseMoved, .mouseEnteredAndExited, .activeInKeyWindow, .inVisibleRect],
                                       owner: self))
    }

    @available(*, unavailable) required init?(coder: NSCoder) { fatalError() }
    override func hitTest(_ point: NSPoint) -> NSView? { nil }

    override func layout() {
        super.layout()
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        back.frame = bounds
        light.frame = CGRect(x: bounds.width * 0.25, y: -bounds.height * 0.5, width: bounds.width, height: bounds.height * 1.4)
        let size = max(bounds.height * 1.1, bounds.width * 0.72)
        for sheet in sheets {
            sheet.space.frame = bounds
            sheet.layer.bounds = CGRect(x: 0, y: 0, width: size * Glass.side, height: size * Glass.side)
            sheet.layer.position = CGPoint(x: -0.03 * bounds.width, y: 1.05 * bounds.height)
        }
        CATransaction.commit()
    }

    // MARK: the pointer

    override func mouseMoved(with event: NSEvent) {
        guard bounds.width > 0, bounds.height > 0 else { return }
        let point = convert(event.locationInWindow, from: nil)
        lean(x: point.x / bounds.width * 2 - 1, y: 1 - point.y / bounds.height * 2, seconds: 0.7)
    }

    override func mouseExited(with event: NSEvent) { lean(x: 0, y: 0, seconds: 1.4) }

    private func lean(x: CGFloat, y: CGFloat, seconds: Double) {
        guard !still else { return }
        CATransaction.begin()
        CATransaction.setAnimationDuration(seconds)
        CATransaction.setAnimationTimingFunction(CAMediaTimingFunction(name: .easeOut))
        for sheet in sheets {
            // the nearer, the more it moves
            sheet.layer.position = CGPoint(x: -0.03 * bounds.width + x * sheet.depth, y: 1.05 * bounds.height + y * sheet.depth * 0.6)
        }
        CATransaction.commit()
    }

    // MARK: their own movements

    private func forever(_ layer: CALayer, _ path: String, _ degrees: CGFloat, _ seconds: Double, late: Double) {
        let animation = CABasicAnimation(keyPath: path)
        animation.fromValue = -degrees * .pi / 180
        animation.toValue = degrees * .pi / 180
        animation.isAdditive = true
        animation.duration = seconds
        animation.autoreverses = true
        animation.repeatCount = .infinity
        animation.timeOffset = seconds * (2 - late) // both ways last twice as long
        animation.isRemovedOnCompletion = false
        animation.timingFunction = CAMediaTimingFunction(name: .easeInEaseOut)
        layer.add(animation, forKey: "sway " + path)
    }

    func set(open: Bool) {
        guard open != self.open else { return }
        let first = self.open == nil
        self.open = open
        for (index, sheet) in sheets.enumerated() {
            let start = first ? (sheet.folded - 6) * .pi / 180 : sheet.layer.value(forKeyPath: "transform.rotation.z") as? CGFloat ?? 0
            let end = (open ? sheet.angle : sheet.folded) * .pi / 180
            CATransaction.begin()
            CATransaction.setDisableActions(true)
            sheet.layer.setValue(end, forKeyPath: "transform.rotation.z")
            CATransaction.commit()
            guard !still else { continue }
            let turn = CASpringAnimation(keyPath: "transform.rotation.z")
            turn.fromValue = start - end // added to the sway
            turn.toValue = 0
            turn.isAdditive = true
            turn.mass = 1
            turn.stiffness = 16
            turn.damping = 5.2
            turn.duration = turn.settlingDuration
            turn.beginTime = CACurrentMediaTime() + Double(index) * 0.12
            turn.fillMode = .backwards
            sheet.layer.add(turn, forKey: "turn")
            if first {
                // the same movement for all, one after the other, so that they stay apart
                let late = Double(index) * 0.22
                forever(sheet.layer, "transform.rotation.z", sheet.sway, 11, late: late)
                // they turn toward us and away, which bends their outline
                forever(sheet.layer, "transform.rotation.y", 5 + sheet.sway, 8.6, late: late)
                forever(sheet.layer, "transform.rotation.x", 4, 13.3, late: late)
            }
        }
    }
}
