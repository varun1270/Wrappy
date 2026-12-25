import SwiftUI

/// The colors of the logo, as in Palette.java: porcelain and blue glass.
struct Theme {
    static let ink = Color(red: 0.035, green: 0.05, blue: 0.12)
    static let dim = Color(red: 0.13, green: 0.17, blue: 0.29)
    /// The background of a button on the glass.
    static let chip = Color(red: 0.09, green: 0.29, blue: 0.88).opacity(0.12)
    /// Around what is on the glass, to see it where the glass is white.
    static let line = Color(red: 0.05, green: 0.16, blue: 0.55).opacity(0.16)
    static let bad = Color(red: 0.72, green: 0.05, blue: 0.10)

    let accent = Color(red: 0.09, green: 0.29, blue: 0.88)
}

extension EnvironmentValues {
    @Entry var theme = Theme()
}

extension View {
    /// Real glass, which bends what is behind it. Before macOS 26, only blurred.
    @ViewBuilder func glass<S: InsettableShape>(_ shape: S, white: Double = 0.55) -> some View {
        if #available(macOS 26, *) {
            // over the glass and not in it, where a white tint would be gray
            background(.white.opacity(white), in: shape).glassEffect(.clear, in: shape)
                .overlay(shape.strokeBorder(Gloss.edge).allowsHitTesting(false))
                .shadow(color: Color(red: 0.02, green: 0.10, blue: 0.45).opacity(0.18), radius: 18, y: 8)
        } else {
            background(.white.opacity(white * 0.6), in: shape).background(.ultraThinMaterial, in: shape)
                .overlay(shape.strokeBorder(Gloss.edge))
        }
    }

    /// A piece of glass on the leaves, for one subject.
    func card() -> some View {
        frame(maxWidth: .infinity, alignment: .leading).padding(20)
            .glass(RoundedRectangle(cornerRadius: 26, style: .continuous), white: 0.62)
    }

    /// The glass of a whole page.
    func panel() -> some View {
        let shape = RoundedRectangle(cornerRadius: 26, style: .continuous)
        return padding(.top, 8).frame(maxWidth: .infinity, maxHeight: .infinity).clipShape(shape).glass(shape, white: 0.62).padding(.bottom, 12)
    }

    /// A group of related things, on the glass.
    func group(_ radius: CGFloat = 20) -> some View {
        let shape = RoundedRectangle(cornerRadius: radius, style: .continuous)
        return background(.white.opacity(0.42), in: shape).overlay(shape.strokeBorder(Gloss.edge)).overlay(shape.strokeBorder(Theme.line))
    }
}

enum Gloss {
    /// The light on the edges comes from the top left.
    static let edge = LinearGradient(colors: [.white.opacity(0.95), .white.opacity(0.35), .white.opacity(0.7)],
                                     startPoint: .topLeading, endPoint: .bottomTrailing)
    static let shine = LinearGradient(colors: [.white.opacity(0.26), .white.opacity(0.03), .clear],
                                      startPoint: .top, endPoint: .bottom)
}

/// Darker when the pointer is over it, and smaller while it is pressed.
struct Pressable: ButtonStyle {
    var radius: CGFloat = 12
    var fill = Color.clear
    /// Of blue glass, for the main actions. It keeps its color when it is disabled.
    var solid = false

    func makeBody(configuration: Configuration) -> some View { Content(configuration: configuration, style: self) }

    private struct Content: View {
        let configuration: Configuration
        let style: Pressable
        @State private var over = false
        @Environment(\.isEnabled) private var enabled
        @Environment(\.accessibilityReduceMotion) private var still

        var body: some View {
            let shape = RoundedRectangle(cornerRadius: style.radius, style: .continuous)
            configuration.label
                .background(Theme.ink.opacity(over && enabled ? 0.07 : 0), in: shape)
                .background { if style.solid { shape.fill(Gloss.shine) } }
                .background(style.fill, in: shape)
                .overlay { if style.solid { shape.strokeBorder(Gloss.edge.opacity(0.7)).allowsHitTesting(false) } }
                .contentShape(shape)
                .scaleEffect(still || !enabled ? 1 : configuration.isPressed ? 0.95 : over && style.solid ? 1.02 : 1)
                .opacity(enabled || style.solid ? 1 : 0.55)
                .animation(.spring(duration: 0.28, bounce: 0.4), value: configuration.isPressed)
                .animation(.smooth(duration: 0.18), value: over)
                .onHover { over = $0 }
        }
    }
}

struct SmallButton: View {
    let title: String
    var icon: String?
    let action: () -> Void

    init(_ title: String, icon: String? = nil, action: @escaping () -> Void) {
        self.title = title
        self.icon = icon
        self.action = action
    }

    var body: some View {
        Button(action: action) {
            HStack(spacing: 6) {
                if let icon { Image(systemName: icon) }
                Text(title)
            }.font(.system(size: 12.5, weight: .semibold)).padding(.horizontal, 12).frame(height: 30)
        }.buttonStyle(Pressable(radius: 10, fill: Theme.chip))
    }
}

struct Field: View {
    let prompt: String
    var icon: String?
    @Binding var text: String
    var submit: () -> Void = {}
    @FocusState private var focused: Bool
    @Environment(\.theme) private var theme

    var body: some View {
        HStack(spacing: 9) {
            if let icon { Image(systemName: icon).foregroundStyle(Theme.dim) }
            TextField("", text: $text, prompt: Text(prompt).foregroundStyle(Theme.dim))
                .textFieldStyle(.plain).focused($focused).onSubmit(submit)
        }
        .font(.system(size: 13.5)).padding(.horizontal, 14).frame(height: 38)
        .background(.white.opacity(focused ? 0.95 : 0.66), in: RoundedRectangle(cornerRadius: 12, style: .continuous))
        .overlay(RoundedRectangle(cornerRadius: 12, style: .continuous)
            .strokeBorder(focused ? AnyShapeStyle(theme.accent) : AnyShapeStyle(Theme.line), lineWidth: focused ? 2 : 1))
        .animation(.smooth(duration: 0.2), value: focused)
    }
}

struct Heading: View {
    let text: String
    var body: some View {
        Text(text).font(.system(size: 17, weight: .bold)).accessibilityAddTraits(.isHeader)
    }
}

struct Empty: View {
    let icon, title, text: String
    var action: (String, () -> Void)?
    @Environment(\.theme) private var theme

    var body: some View {
        VStack(spacing: 10) {
            Image(systemName: icon).font(.system(size: 28, weight: .medium)).foregroundStyle(.white)
                .frame(width: 76, height: 76).background(Gloss.shine, in: Circle()).background(theme.accent, in: Circle())
                .overlay(Circle().strokeBorder(Gloss.edge)).shadow(color: theme.accent.opacity(0.3), radius: 14, y: 8)
                .padding(.bottom, 8)
            Text(title).font(.system(size: 20, weight: .semibold))
            Text(text).font(.system(size: 13.5)).foregroundStyle(Theme.dim).multilineTextAlignment(.center)
                .frame(maxWidth: 340)
            if let action {
                Button(action: action.1) {
                    Text(action.0).font(.system(size: 13.5, weight: .semibold)).foregroundStyle(.white)
                        .padding(.horizontal, 20).frame(height: 38)
                }.buttonStyle(Pressable(radius: 12, fill: theme.accent, solid: true)).padding(.top, 8)
            }
        }.frame(maxWidth: .infinity, maxHeight: .infinity).padding(30)
    }
}
