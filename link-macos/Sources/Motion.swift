import SwiftUI

struct Equalizer: View {
    @Environment(\.accessibilityReduceMotion) private var still

    var body: some View {
        TimelineView(.animation(minimumInterval: 1 / 20, paused: still)) { time in
            bars(time.date.timeIntervalSinceReferenceDate)
        }.accessibilityHidden(true)
    }

    private func bars(_ t: Double) -> some View {
        HStack(alignment: .bottom, spacing: 2) {
            ForEach(0..<4, id: \.self) { Capsule().frame(width: 2.5, height: Self.height($0, t)) }
        }.frame(height: 13, alignment: .bottom)
    }

    private static func height(_ index: Int, _ t: Double) -> CGFloat {
        let speed: Double = 5 + Double(index) * 1.3
        let wave: Double = sin(t * speed + Double(index) * 2)
        return CGFloat(4 + 4.5 * (wave + 1))
    }
}

extension AnyTransition {
    static var arriving: AnyTransition {
        .asymmetric(insertion: .scale(scale: 0.96, anchor: .top).combined(with: .opacity).combined(with: .offset(y: -10)),
                    removal: .offset(x: 40).combined(with: .opacity))
    }
}
