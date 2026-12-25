import SwiftUI

/// The phone itself, always beside the pages, with what is done the most often.
struct PhoneStage: View {
    @ObservedObject var model: Model
    @ObservedObject var phone: Phone
    @Environment(\.theme) private var theme
    @State private var screen: CGImage?
    @ObservedObject private var look = PhoneLook.shared

    private var active: TransferState? { phone.transfers.first { !$0.done } }

    /// The screen of the model is drawn again only when it changes.
    private var content: [String] {
        [phone.connected ? "on" : "off", phone.mirroring ? "open" : "", phone.waitingForConsent ? "waiting" : "",
         "\(phone.battery ?? -1)", phone.media["title"] as? String ?? "",
         active.map { "\($0.name)\(Int($0.progress * 50))" } ?? ""]
            + phone.notifications.prefix(3).map(\.id) + [look.choice.model]
    }

    var body: some View {
        VStack(spacing: 0) {
            HStack(spacing: 0) {
                Phone3D(state: .init(connected: phone.connected, ringing: phone.ringing, torch: phone.torch,
                                     latest: phone.notifications.first?.id), screen: screen, open: toggle)
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                    .padding(.bottom, 14)
                dock.padding(.trailing, 16)
            }.padding(.top, 26)
            VStack(spacing: 0) {
            VStack(spacing: 5) {
                nameView
                HStack(spacing: 12) {
                    if let active {
                        Text(active.sending ? "Sending \(active.name)" : "Receiving \(active.name)")
                            .lineLimit(1).truncationMode(.middle)
                    } else if phone.connected {
                        Label("Encrypted", systemImage: "lock.fill")
                        if let battery = phone.battery {
                            Label("\(battery)%", systemImage: phone.charging ? "battery.100percent.bolt"
                                  : battery > 60 ? "battery.100percent" : battery > 20 ? "battery.50percent"
                                  : "battery.25percent").contentTransition(.numericText())
                        }
                    } else {
                        Label("Looking for it on this Wi-Fi", systemImage: "wifi").symbolEffect(.variableColor.iterative)
                    }
                }.font(.system(size: 13, weight: .medium)).foregroundStyle(Theme.dim).padding(.horizontal, 24)
            }
            Button(action: toggle) {
                HStack(spacing: 9) {
                    if phone.waitingForConsent { ProgressView().controlSize(.small).tint(.white) }
                    Text(phone.mirroring ? "Close the phone window"
                         : phone.waitingForConsent ? "Accept on the phone" : "Open the phone")
                        .contentTransition(.interpolate)
                }
                .font(.system(size: 15, weight: .semibold)).foregroundStyle(phone.connected ? .white : Theme.dim)
                .frame(maxWidth: .infinity).frame(height: 48)
            }
            .buttonStyle(Pressable(radius: 24, fill: phone.connected ? theme.accent : .white.opacity(0.6), solid: true))
            .shadow(color: theme.accent.opacity(phone.connected ? 0.35 : 0), radius: 14, y: 8)
            .disabled(!phone.connected).padding(.horizontal, 16).padding(.top, 16)
            SmallButton(phone.extending ? "Stop using it as a display" : "Use it as a display", icon: "display") {
                phone.extending ? phone.stopExtending() : phone.extend()
            }
            .disabled(!phone.connected).padding(.top, 12)
            }
            .padding(.vertical, 18).glass(RoundedRectangle(cornerRadius: 26, style: .continuous), white: 0.62)
            .padding([.horizontal, .bottom], 12)
        }
        .frame(width: 340).frame(maxHeight: .infinity)
        .animation(.smooth(duration: 0.3), value: active?.id)
        .animation(.smooth(duration: 0.3), value: phone.waitingForConsent)
        .animation(.smooth(duration: 0.4), value: phone.connected)
        .onChange(of: content, initial: true) { draw() }
        .onReceive(Timer.publish(every: 60, on: .main, in: .common).autoconnect()) { _ in draw() }
        .task(id: content) { loadImages() }
    }

    private func draw() {
        let renderer = ImageRenderer(content: PhoneScreen(phone: phone, transfer: active, size: look.screen).environment(\.theme, theme))
        renderer.scale = 3
        screen = renderer.cgImage
    }

    // the pictures of the screen must be known before it is drawn
    private func loadImages() {
        guard phone.connected else { return }
        for notification in phone.notifications.prefix(3) where cached(phone, "icon", notification.package) == nil {
            phone.image("icon", ["package": notification.package]) { image in
                guard let image else { return }
                imageCache.setObject(image, forKey: imageName(phone, "icon", notification.package))
                draw()
            }
        }
        if let title = phone.media["title"] as? String, !title.isEmpty, cached(phone, "cover", title) == nil {
            phone.image("cover", [:]) { image in
                guard let image else { return }
                imageCache.setObject(image, forKey: imageName(phone, "cover", title))
                draw()
            }
        }
    }

    @ViewBuilder private var nameView: some View {
        if model.phones.count > 1 {
            Menu {
                ForEach(model.phones) { other in Button(other.saved.name) { model.selected = other.id } }
            } label: { Text(phone.saved.name) }
                .menuStyle(.borderlessButton).fixedSize().font(.system(size: 22, weight: .bold))
        } else {
            Text(phone.saved.name).font(.system(size: 22, weight: .bold)).lineLimit(1)
        }
    }

    private func toggle() {
        phone.mirroring || phone.waitingForConsent ? phone.hideScreen() : phone.showScreen()
    }

    // same as the one beside the 3D phone of Wrappy
    private var dock: some View {
        VStack(spacing: 4) {
            key("arrow.up.doc.fill", "Send files to the phone") { model.chooseFiles(for: phone) }
            key("bell.fill", phone.ringing ? "Stop ringing" : "Make the phone ring", on: phone.ringing) {
                phone.send(["type": "ring", "on": !phone.ringing])
            }
            key(phone.torch ? "flashlight.on.fill" : "flashlight.off.fill",
                phone.torch ? "Turn the flashlight off" : "Turn the flashlight on", on: phone.torch) {
                phone.torch.toggle()
                phone.send(["type": "torch", "on": phone.torch])
            }
            key("doc.on.clipboard.fill", model.shareClipboard ? "Stop sharing the clipboard" : "Share the clipboard",
                on: model.shareClipboard) { model.shareClipboard.toggle() }
        }.padding(6).glass(Capsule(), white: 0.62).disabled(!phone.connected)
    }

    private func key(_ icon: String, _ label: String, on: Bool = false, _ action: @escaping () -> Void) -> some View {
        let lit = on && phone.connected
        return Button(action: action) {
            Image(systemName: icon).font(.system(size: 16)).foregroundStyle(lit ? .white : Theme.ink)
                .symbolEffect(.bounce, value: on).contentTransition(.symbolEffect(.replace))
                .frame(width: 40, height: 44)
                .background {
                    Capsule().fill(theme.accent).overlay(Capsule().fill(Gloss.shine)).scaleEffect(lit ? 1 : 0.2).opacity(lit ? 1 : 0)
                }
                .animation(.spring(duration: 0.4, bounce: 0.35), value: lit)
        }.buttonStyle(Pressable(radius: 20)).help(label).accessibilityLabel(label)
    }
}

func cached(_ phone: Phone, _ what: String, _ key: String) -> NSImage? {
    imageCache.object(forKey: imageName(phone, what, key))
}

/// An image which is asked to the phone when it becomes visible.
struct PhoneImage<Placeholder: View>: View {
    let phone: Phone
    let what, key: String
    let values: JSON
    @ViewBuilder let placeholder: Placeholder
    @State private var image: NSImage?

    var body: some View {
        ZStack {
            if let image { Image(nsImage: image).resizable().scaledToFill() } else { placeholder }
        }.task(id: key) {
            let name = imageName(phone, what, key)
            if let known = imageCache.object(forKey: name) { return image = known }
            phone.image(what, values) {
                image = $0
                if let found = $0 { imageCache.setObject(found, forKey: name) }
            }
        }
    }
}

private let imageCache = NSCache<NSString, NSImage>()

private func imageName(_ phone: Phone, _ what: String, _ key: String) -> NSString {
    "\(phone.id)\(what)\(key)" as NSString
}

struct AppIcon: View {
    let phone: Phone
    let package: String
    let size: CGFloat

    var body: some View {
        PhoneImage(phone: phone, what: "icon", key: package, values: ["package": package]) {
            Theme.chip
        }.frame(width: size, height: size).clipShape(RoundedRectangle(cornerRadius: size * 0.26, style: .continuous))
    }
}

struct Cover: View {
    @ObservedObject var phone: Phone
    let size: CGFloat
    @Environment(\.theme) private var theme

    var body: some View {
        PhoneImage(phone: phone, what: "cover", key: phone.media["title"] as? String ?? "", values: [:]) {
            theme.accent
                .overlay(Image(systemName: "music.note").font(.system(size: size * 0.4)).foregroundStyle(.white))
        }.frame(width: size, height: size).clipShape(RoundedRectangle(cornerRadius: size * 0.2, style: .continuous))
    }
}
