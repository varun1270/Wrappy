import CoreImage.CIFilterBuiltins
import SwiftUI

enum Page: String, CaseIterable, Identifiable {
    case home = "Today", notifications = "Notifications", photos = "Photos", files = "Files", apps = "Apps",
         camera = "Camera", settings = "Settings"
    var id: String { rawValue }
    var icon: String {
        switch self {
        case .home: return "sparkles.rectangle.stack"
        case .notifications: return "bell"
        case .photos: return "photo.on.rectangle"
        case .files: return "folder"
        case .apps: return "square.grid.2x2"
        case .camera: return "web.camera"
        case .settings: return "gearshape"
        }
    }
}

struct MainView: View {
    @ObservedObject var model: Model

    var body: some View {
        Group {
            if let pairing = model.pairing {
                PairingView(model: model, pairing: pairing)
            } else if let phone = model.phone {
                PhoneView(model: model, phone: phone).id(phone.id)
            } else {
                Leaves(open: false).ignoresSafeArea()
            }
        }
        .frame(minWidth: 1020, minHeight: 660)
        .foregroundStyle(Theme.ink)
        .preferredColorScheme(.light)
        .alert(model.message ?? "", isPresented: Binding(get: { model.message != nil },
                                                         set: { if !$0 { model.message = nil } })) {
            Button("OK") {}
        }
    }
}

struct PhoneView: View {
    @ObservedObject var model: Model
    @ObservedObject var phone: Phone
    @State private var dropping = false
    @State private var forward = true
    @Namespace private var tab
    @Environment(\.accessibilityReduceMotion) private var still

    var body: some View {
        let theme = Theme()
        HStack(spacing: 0) {
            PhoneStage(model: model, phone: phone)
            VStack(spacing: 0) {
                tabs(theme).padding(.bottom, 12)
                ZStack {
                    page.id(phone.connected ? model.page.rawValue : model.page == .settings ? "settings" : "none")
                        .transition(still ? .opacity : .asymmetric(
                            insertion: .offset(x: forward ? 36 : -36).combined(with: .opacity),
                            removal: .opacity.animation(.smooth(duration: 0.1))))
                }.frame(maxWidth: .infinity, maxHeight: .infinity)
            }
            .padding([.top, .trailing], 12)
        }
        .background(Leaves(open: phone.connected))
        .ignoresSafeArea()
        .overlay(alignment: .leading) {
            if dropping {
                // the folders of the Files page can also be chosen
                let beside = phone.connected && model.page == .files && phone.canChooseFolder
                VStack(spacing: 16) {
                    Image(systemName: "arrow.down.doc.fill").font(.system(size: 50)).foregroundStyle(theme.accent)
                        .symbolEffect(.bounce.down, options: .repeating.speed(0.6))
                    Text("Drop to send to \(phone.saved.name)").font(.system(size: 24, weight: .bold))
                        .multilineTextAlignment(.center)
                    Label(Phone.inbox, systemImage: "folder.fill").font(.system(size: 14, weight: .medium))
                        .foregroundStyle(Theme.dim)
                }
                .padding(.horizontal, 20)
                .frame(maxWidth: beside ? 316 : .infinity, maxHeight: .infinity)
                .glass(RoundedRectangle(cornerRadius: 26, style: .continuous), white: 0.7)
                .overlay(RoundedRectangle(cornerRadius: 26, style: .continuous)
                    .strokeBorder(theme.accent, style: StrokeStyle(lineWidth: 3, lineCap: .round, dash: [10, 9])))
                .padding(12).ignoresSafeArea().transition(.opacity.combined(with: .scale(scale: 0.98)))
            }
        }
        .background {
            WindowDrop(folder: DropFolder(path: Phone.inbox, phone: phone, over: { dropping = $0 != nil && phone.connected }, drop: {
                guard phone.connected, case .files(let files) = $0 else { return }
                files.forEach { phone.send(file: $0) }
                model.page = .home
            }, onlyFiles: true)).ignoresSafeArea()
        }
        .animation(.smooth(duration: 0.25), value: dropping)
        .environment(\.theme, theme)
        .tint(theme.accent)
    }

    private func tabs(_ theme: Theme) -> some View {
        HStack(spacing: 8) {
            HStack(spacing: 2) {
                ForEach(Page.allCases.filter { $0 != .settings }) { tab($0, theme) }
            }.padding(5).glass(Capsule(), white: 0.62)
            Spacer(minLength: 0)
            tab(.settings, theme).padding(5).glass(Capsule(), white: 0.62)
        }
    }

    private func tab(_ page: Page, _ theme: Theme) -> some View {
        let current = model.page == page
        let index = Page.allCases.firstIndex(of: page)!
        return Button { show(page) } label: {
            HStack(spacing: 6) {
                Image(systemName: page.icon).font(.system(size: 13, weight: .medium))
                if page != .settings { Text(page.rawValue).font(.system(size: 13, weight: .semibold)).fixedSize() }
                if page == .notifications, !phone.notifications.isEmpty {
                    Text("\(phone.notifications.count)").font(.system(size: 11, weight: .bold))
                        .foregroundStyle(current ? theme.accent : .white)
                        .padding(.horizontal, 5).frame(minWidth: 18, minHeight: 18)
                        .background(current ? .white : theme.accent, in: Capsule())
                        .contentTransition(.numericText())
                }
            }
            .foregroundStyle(current ? .white : Theme.ink)
            .padding(.horizontal, 12).frame(height: 34)
            .background {
                if current {
                    Capsule().fill(theme.accent).overlay(Capsule().fill(Gloss.shine))
                        .overlay(Capsule().strokeBorder(Gloss.edge.opacity(0.7)))
                        .shadow(color: theme.accent.opacity(0.35), radius: 8, y: 4)
                        .matchedGeometryEffect(id: "tab", in: tab)
                }
            }
        }
        .buttonStyle(Pressable(radius: 17))
        .keyboardShortcut(page == .settings ? "," : KeyEquivalent(Character("\(index + 1)")), modifiers: .command)
        .help(page.rawValue).accessibilityLabel(page.rawValue)
        .accessibilityAddTraits(current ? .isSelected : [])
    }

    private func show(_ page: Page) {
        forward = Page.allCases.firstIndex(of: page)! >= Page.allCases.firstIndex(of: model.page)!
        withAnimation(.spring(duration: 0.36, bounce: 0.16)) { model.page = page }
    }

    @ViewBuilder private var page: some View {
        if !phone.connected && model.page != .settings {
            Empty(icon: "wifi", title: "Looking for \(phone.saved.name)",
                  text: phone.saved.hotspot == nil ? "Use the same Wi-Fi on both. If it stays here, open Wrappy Link on the phone."
                      : "Use the same Wi-Fi on both, or the hotspot of the phone: this Mac asks for it by Bluetooth.",
                  action: phone.saved.hotspot == nil ? nil : (phone.internetTitle, phone.switchInternet))
                .frame(width: 440, height: 330).glass(RoundedRectangle(cornerRadius: 34, style: .continuous), white: 0.62)
        } else {
            switch model.page {
            case .home: HomeView(model: model, phone: phone)
            case .notifications: NotificationsView(phone: phone).panel()
            case .photos: PhotosView(phone: phone).panel()
            case .files: FilesView(phone: phone).panel()
            case .apps: AppsView(phone: phone).panel()
            case .camera: CameraView(phone: phone, camera: phone.camera).panel()
            case .settings: SettingsView(model: model, phone: phone).panel()
            }
        }
    }
}

// MARK: Today

struct HomeView: View {
    @ObservedObject var model: Model
    @ObservedObject var phone: Phone
    @Environment(\.theme) private var theme
    @State private var text = ""
    @State private var photos: [JSON] = []

    private static let abilities: [(String, String, String, String)] = [
        ("control", "hand.tap", "Control", "Tap, swipe and type from this Mac"),
        ("notifications", "bell", "Notifications and music", "Read and answer them here"),
        ("photos", "photo", "Photos", "See and save the latest ones"),
        ("files", "folder", "All files", "Browse the storage"),
        ("sound", "speaker.wave.2", "Sound", "Hear the phone while its window is open"),
    ]

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 12) {
                composer.card()
                if let title = phone.media["title"] as? String, !title.isEmpty { player(title) }
                if !phone.transfers.isEmpty { transfers.card() }
                if !phone.notifications.isEmpty { latest.card() }
                if !photos.isEmpty { strip.card() }
                if Self.abilities.contains(where: { !phone.can($0.0) }) { setup.card() }
            }.padding(.bottom, 12)
        }
        .scrollClipDisabled().mask { Rectangle().padding([.horizontal, .bottom], -40) } // their shadows, but not under the tabs
        .onAppear(perform: loadPhotos).onChange(of: phone.can("photos")) { loadPhotos() }
    }

    private func loadPhotos() {
        if phone.can("photos") { phone.list("photos") { photos = Array(((try? $0.get()) ?? []).prefix(12)) } }
    }

    // MARK: send something

    private enum Kind { case link(String), number(String), text }

    private var kind: Kind {
        let value = text.trimmingCharacters(in: .whitespacesAndNewlines)
        if value.range(of: "^[+0-9 ()#*-]{3,}$", options: .regularExpression) != nil {
            return .number("tel:" + value.filter { !" ()-".contains($0) }.replacingOccurrences(of: "#", with: "%23"))
        }
        if value.range(of: "^(https?://|tel:|smsto?:|mailto:|geo:)\\S+$",
                       options: [.regularExpression, .caseInsensitive]) != nil { return .link(value) }
        if value.range(of: "^[\\w-]+(\\.[\\w-]+)*\\.[a-zA-Z]{2,}(/\\S*)?$", options: .regularExpression) != nil {
            return .link("https://" + value)
        }
        return .text
    }

    private var action: String {
        switch kind {
        case .link: return "Open"
        case .number: return "Call"
        case .text: return "Copy"
        }
    }

    private var composer: some View {
        VStack(alignment: .leading, spacing: 12) {
            Heading(text: "Send to the phone")
            HStack(spacing: 8) {
                Field(prompt: "A link, a phone number or a text", text: $text, submit: submit)
                if !text.isEmpty {
                    Button(action: submit) {
                        Text(action).font(.system(size: 13.5, weight: .semibold)).foregroundStyle(.white)
                            .padding(.horizontal, 18).frame(height: 38)
                    }.buttonStyle(Pressable(radius: 12, fill: theme.accent, solid: true))
                        .help("Open links, call numbers, copy other texts to its clipboard")
                }
                Button { model.chooseFiles(for: phone) } label: {
                    Label("Files", systemImage: "paperclip").font(.system(size: 13.5, weight: .medium))
                        .padding(.horizontal, 16).frame(height: 38)
                }.buttonStyle(Pressable(radius: 12, fill: Theme.chip)).help("Or drop them in this window")
            }
        }
    }

    private func submit() {
        guard !text.isEmpty else { return }
        switch kind {
        case .link(let url), .number(let url): phone.send(["type": "url", "url": url])
        case .text: phone.send(["type": "clipboard", "text": text])
        }
        text = ""
    }

    // MARK: sections

    private func player(_ title: String) -> some View {
        HStack(spacing: 18) {
            Cover(phone: phone, size: 84).id(title).transition(.scale(scale: 0.8).combined(with: .opacity))
            VStack(alignment: .leading, spacing: 3) {
                Text(title).font(.system(size: 18, weight: .semibold)).lineLimit(1)
                HStack(spacing: 8) {
                    if phone.media["playing"] as? Bool == true { Equalizer().foregroundStyle(theme.accent) }
                    Text(phone.media["artist"] as? String ?? "").font(.system(size: 13.5))
                        .foregroundStyle(Theme.dim).lineLimit(1)
                }
            }
            Spacer(minLength: 8)
            HStack(spacing: 4) {
                control("previous", "backward.fill", "Previous")
                let playing = phone.media["playing"] as? Bool == true
                Button { phone.send(["type": "media", "command": "toggle"]) } label: {
                    Image(systemName: playing ? "pause.fill" : "play.fill").font(.system(size: 19))
                        .contentTransition(.symbolEffect(.replace))
                        .foregroundStyle(.white).frame(width: 48, height: 48)
                }.buttonStyle(Pressable(radius: 24, fill: theme.accent, solid: true)).accessibilityLabel(playing ? "Pause" : "Play")
                control("next", "forward.fill", "Next")
            }
        }.card()
    }

    private func control(_ command: String, _ icon: String, _ label: String) -> some View {
        Button { phone.send(["type": "media", "command": command]) } label: {
            Image(systemName: icon).font(.system(size: 16)).frame(width: 40, height: 40)
        }.buttonStyle(Pressable(radius: 20)).accessibilityLabel(label)
    }

    private var transfers: some View {
        VStack(alignment: .leading, spacing: 10) {
            Heading(text: "Files sent and received")
            VStack(spacing: 0) {
                ForEach(phone.transfers.prefix(5)) { TransferRow(phone: phone, transfer: $0).transition(.arriving) }
            }.padding(.horizontal, -16).animation(.spring(duration: 0.5, bounce: 0.25), value: phone.transfers.map(\.id))
        }
    }

    private var latest: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Heading(text: "Latest notifications")
                Spacer()
                if phone.notifications.count > 3 { SmallButton("See all") { model.page = .notifications } }
            }
            VStack(spacing: 0) {
                ForEach(phone.notifications.prefix(3)) {
                    NotificationRow(phone: phone, notification: $0).transition(.arriving)
                }
            }.padding(.horizontal, -16).animation(.spring(duration: 0.5, bounce: 0.25), value: phone.notifications.map(\.id))
        }
    }

    private var strip: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Heading(text: "Recent photos")
                Spacer()
                SmallButton("See all") { model.page = .photos }
            }
            ScrollView(.horizontal, showsIndicators: false) {
                HStack(spacing: 8) {
                    ForEach(photos.compactMap { $0["id"] as? Int }, id: \.self) { id in
                        let photo = photoItem(id, photos)
                        Button { phone.receive(photo) } label: {
                            PhoneImage(phone: phone, what: "thumbnail", key: "\(id)", values: ["photo": id]) {
                                Theme.chip
                            }.frame(width: 104, height: 132).clipShape(RoundedRectangle(cornerRadius: 14))
                        }.buttonStyle(Pressable(radius: 14, solid: true)).accessibilityLabel("Save this photo")
                            .overlay {
                                FileArea(drag: { startDrag([photo], of: phone, from: $0, $1) }, click: { _ in phone.receive(photo) })
                                    .help("Click to save to this Mac, or drag it anywhere")
                            }
                    }
                }
            }
        }
    }

    private var setup: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Heading(text: "Turn on more")
                Spacer()
                SmallButton("Set up on the phone", icon: "iphone") { phone.send(["type": "setup"]) }
            }
            VStack(spacing: 0) {
                ForEach(Self.abilities.filter { !phone.can($0.0) }, id: \.0) { _, icon, title, detail in
                    HStack(spacing: 14) {
                        Image(systemName: icon).font(.system(size: 15)).foregroundStyle(theme.accent)
                            .frame(width: 36, height: 36).background(theme.accent.opacity(0.10), in: Circle())
                        VStack(alignment: .leading, spacing: 1) {
                            Text(title).font(.system(size: 14, weight: .medium))
                            Text(detail).font(.system(size: 12.5)).foregroundStyle(Theme.dim)
                        }
                        Spacer()
                        Text("Off").font(.system(size: 12.5)).foregroundStyle(Theme.dim)
                    }.padding(.horizontal, 16).padding(.vertical, 8).transition(.arriving)
                }
            }.padding(.horizontal, -16).animation(.spring(duration: 0.5), value: Self.abilities.map { phone.can($0.0) })
        }
    }
}

struct TransferRow: View {
    let phone: Phone
    let transfer: TransferState
    @Environment(\.theme) private var theme

    var body: some View {
        HStack(spacing: 12) {
            Image(systemName: transfer.error != nil ? "exclamationmark" : transfer.sending ? "arrow.up" : "arrow.down")
                .font(.system(size: 13, weight: .semibold))
                .foregroundStyle(transfer.error != nil ? .red : theme.accent).frame(width: 30, height: 30)
                .background((transfer.error != nil ? .red : theme.accent).opacity(0.13), in: Circle())
            VStack(alignment: .leading, spacing: 4) {
                Text(transfer.name).font(.system(size: 13.5, weight: .medium)).lineLimit(1).truncationMode(.middle)
                if transfer.done {
                    Text(transfer.error ?? (transfer.sending ? "On the phone, in \(place)" : "In \(place)"))
                        .font(.system(size: 12)).foregroundStyle(Theme.dim).lineLimit(1).help(transfer.error ?? "")
                } else {
                    ProgressView(value: transfer.progress).tint(theme.accent)
                }
            }
            Spacer(minLength: 8)
            if let file = transfer.file {
                SmallButton("Show") { NSWorkspace.shared.activateFileViewerSelecting([file]) }.hidden()
            }
        }.padding(.horizontal, 16).padding(.vertical, 8)
            .overlay {
                if let file = transfer.file {
                    FileArea(drag: { startDrag(file, of: phone, from: $0, $1) }).help("Drag it to the Finder or to another app")
                }
            }
            .overlay(alignment: .trailing) {
                if let file = transfer.file {
                    SmallButton("Show") { NSWorkspace.shared.activateFileViewerSelecting([file]) }.padding(.trailing, 16)
                }
            }
    }

    private var place: String {
        guard let place = transfer.place else { return transfer.sending ? Phone.inbox : "Downloads" }
        return place.isEmpty ? "Storage" : place
    }
}

// MARK: Notifications

struct NotificationRow: View {
    @ObservedObject var phone: Phone
    let notification: PhoneNotification
    @State private var over = false
    @State private var reply = ""
    @State private var replying = false
    @FocusState private var focused: Bool

    var body: some View {
        HStack(alignment: .top, spacing: 13) {
            AppIcon(phone: phone, package: notification.package, size: 38)
            VStack(alignment: .leading, spacing: 3) {
                HStack(alignment: .firstTextBaseline) {
                    Text(notification.title.isEmpty ? notification.app : notification.title)
                        .font(.system(size: 14, weight: .semibold)).lineLimit(1)
                    Spacer(minLength: 8)
                    Text(notification.time, format: .relative(presentation: .numeric, unitsStyle: .narrow))
                        .font(.system(size: 12)).foregroundStyle(Theme.dim).opacity(over ? 0 : 1)
                        .overlay(alignment: .trailing) {
                            if over {
                                Button { phone.dismiss(notification.id) } label: {
                                    Image(systemName: "xmark").font(.system(size: 11, weight: .semibold))
                                        .frame(width: 24, height: 24)
                                }.buttonStyle(Pressable(radius: 12)).help("Dismiss").accessibilityLabel("Dismiss")
                            }
                        }
                }
                if !notification.text.isEmpty {
                    Text(notification.text).font(.system(size: 13.5)).foregroundStyle(Theme.dim)
                        .lineLimit(over || replying ? 8 : 2).textSelection(.enabled)
                }
                if !notification.actions.isEmpty && (over || replying || notification.call) { actions }
            }
        }
        .padding(.horizontal, 16).padding(.vertical, 10)
        .contentShape(Rectangle()).onHover { over = $0 }
    }

    @ViewBuilder private var actions: some View {
        if replying, let action = notification.actions.first(where: \.reply) {
            Field(prompt: "Reply", text: $reply) {
                guard !reply.isEmpty else { return replying = false }
                phone.act(notification.id, action.id, reply: reply)
                reply = ""
                replying = false
            }.focused($focused).onAppear { focused = true }.onExitCommand { replying = false }.padding(.top, 5)
        } else {
            HStack(spacing: 6) {
                ForEach(notification.actions) { action in
                    SmallButton(action.title, icon: action.reply ? "arrowshape.turn.up.left" : nil) {
                        if action.reply { replying = true } else { phone.act(notification.id, action.id) }
                    }
                }
            }.padding(.top, 5)
        }
    }
}

struct NotificationsView: View {
    @ObservedObject var phone: Phone

    var body: some View {
        if !phone.can("notifications") {
            Empty(icon: "bell", title: "See your notifications here",
                  text: "On the phone, turn on Notifications and music. You can then read, answer and dismiss them from this Mac.",
                  action: ("Set up on the phone", { phone.send(["type": "setup"]) }))
        } else if phone.notifications.isEmpty {
            Empty(icon: "checkmark.circle", title: "Nothing new", text: "New notifications of the phone appear here.")
        } else {
            ScrollView {
                VStack(alignment: .leading, spacing: 10) {
                    HStack {
                        Heading(text: "Notifications")
                        Spacer()
                        SmallButton("Dismiss all") { phone.notifications.forEach { phone.dismiss($0.id) } }
                    }
                    LazyVStack(spacing: 0) {
                        ForEach(phone.notifications) {
                            NotificationRow(phone: phone, notification: $0).transition(.arriving)
                        }
                    }.padding(.vertical, 6).group()
                        .animation(.spring(duration: 0.5, bounce: 0.25), value: phone.notifications.map(\.id))
                }.padding(.horizontal, 28).padding(.top, 14).padding(.bottom, 28)
            }
        }
    }
}

// MARK: Photos

struct PhotosView: View {
    @ObservedObject var phone: Phone
    @Environment(\.theme) private var theme
    @State private var photos: [JSON] = []
    @State private var selection = Selection<Int>()
    @State private var more = true
    @State private var loading = false

    var body: some View {
        if !phone.can("photos") {
            Empty(icon: "photo.on.rectangle", title: "Your photos, without a cable",
                  text: "On the phone, turn on Photos. You can then save them to this Mac in their full size.",
                  action: ("Set up on the phone", { phone.send(["type": "setup"]) }))
        } else {
            ScrollView {
                LazyVGrid(columns: [GridItem(.adaptive(minimum: 128, maximum: 200), spacing: 4)], spacing: 4) {
                    ForEach(photos.compactMap { $0["id"] as? Int }, id: \.self) { cell($0) }
                }
                .clipShape(RoundedRectangle(cornerRadius: 18, style: .continuous))
                .padding(.horizontal, 28).padding(.top, 14).padding(.bottom, 90)
            }
            .overlay(alignment: .bottom) {
                if !selection.isEmpty {
                    SelectionBar(title: selection.ids.count == 1 ? "1 photo" : "\(selection.ids.count) photos",
                                 clear: { selection.clear() }) {
                        chosen.forEach { phone.receive($0) }
                        selection.clear()
                    }
                }
            }
            .animation(.snappy(duration: 0.2), value: selection.isEmpty)
            .onAppear { if photos.isEmpty { load() } }
        }
    }

    private func cell(_ id: Int) -> some View {
        let selected = selection.contains(id)
        return Theme.chip.aspectRatio(1, contentMode: .fit)
            .overlay {
                PhoneImage(phone: phone, what: "thumbnail", key: "\(id)", values: ["photo": id]) { Color.clear }
            }
            .clipped()
            .overlay {
                if selected {
                    ZStack(alignment: .bottomTrailing) {
                        Color.white.opacity(0.35)
                        Rectangle().strokeBorder(theme.accent, lineWidth: 3)
                        Image(systemName: "checkmark.circle.fill").font(.system(size: 20))
                            .foregroundStyle(.white, theme.accent).padding(9)
                    }
                }
            }
            .overlay {
                FileArea(drag: { view, event in
                    let others = selected ? chosen.filter { $0.request["photo"] as? Int != id } : []
                    startDrag([photoItem(id, photos)] + others, of: phone, from: view, event)
                }, click: { select(id, $0) }, menu: [("Save to this Mac", { phone.receive(photoItem(id, photos)) })])
            }
            .accessibilityElement().accessibilityAction { select(id, []) }
            .accessibilityLabel("Photo").accessibilityAddTraits(selected ? [.isButton, .isSelected] : .isButton)
            .onAppear { if id == photos.last?["id"] as? Int { load() } }
    }

    private func select(_ id: Int, _ keys: NSEvent.ModifierFlags) {
        selection.click(id, keys, in: photos.compactMap { $0["id"] as? Int }, toggle: true)
    }

    private var chosen: [PhoneItem] {
        photos.compactMap { $0["id"] as? Int }.filter(selection.contains).map { photoItem($0, photos) }
    }

    private func load() {
        guard more, !loading else { return }
        loading = true
        phone.list("photos", ["offset": photos.count]) { result in
            loading = false
            let new = (try? result.get()) ?? []
            more = !new.isEmpty
            let known = Set(photos.compactMap { $0["id"] as? Int })
            photos += new.filter { !known.contains($0["id"] as? Int ?? 0) }
        }
    }
}

private func photoItem(_ id: Int, _ photos: [JSON]) -> PhoneItem {
    PhoneItem(name: photos.first { $0["id"] as? Int == id }?["name"] as? String ?? "Photo", request: ["photo": id])
}

// MARK: Files

struct FilesView: View {
    @ObservedObject var phone: Phone
    @Environment(\.theme) private var theme
    @State private var path: [String] = []
    @State private var entries: [JSON] = []
    @State private var error: String?
    @State private var selection = Selection<String>()
    /// The folder under what is dragged, and what would happen.
    @State private var target: (path: String, text: String)?

    private var folder: String { path.joined(separator: "/") }

    private var items: [PhoneItem] {
        entries.compactMap { entry in
            (entry["name"] as? String).map {
                PhoneItem(name: $0, path: (path + [$0]).joined(separator: "/"), folder: entry["folder"] as? Bool ?? false)
            }
        }
    }

    var body: some View {
        if !phone.can("files") {
            Empty(icon: "folder", title: "Browse the phone like a disk",
                  text: "On the phone, turn on All files. Sending files to the phone already works: drop them in this window.",
                  action: ("Set up on the phone", { phone.send(["type": "setup"]) }))
        } else {
            VStack(spacing: 0) {
                HStack(spacing: 2) {
                    crumb("Storage", 0)
                    ForEach(path.indices, id: \.self) { index in
                        Image(systemName: "chevron.right").font(.system(size: 10)).foregroundStyle(Theme.dim)
                        crumb(path[index], index + 1)
                    }
                    Spacer()
                    Button(action: load) {
                        Image(systemName: "arrow.clockwise").font(.system(size: 13)).frame(width: 32, height: 32)
                    }.buttonStyle(Pressable(radius: 16)).help("Refresh").accessibilityLabel("Refresh")
                }.padding(.horizontal, 20).padding(.vertical, 8).background { FileArea(folder: here) }
                if let error {
                    Empty(icon: "folder.badge.questionmark", title: "This folder did not open", text: error)
                } else if entries.isEmpty {
                    Empty(icon: "folder", title: "This folder is empty", text: phone.canChooseFolder ? "Drop files here to send them." : "")
                        .background { FileArea(folder: here) }
                } else {
                    GeometryReader { space in
                        ScrollView {
                            LazyVStack(spacing: 0) {
                                ForEach(items, id: \.path) { row($0) }
                            }
                            .padding(.horizontal, 16).padding(.bottom, 76)
                            .frame(minHeight: space.size.height, alignment: .top)
                            .background { FileArea(folder: here, click: { _ in selection.clear() }) }
                        }
                    }
                }
            }
            .overlay {
                if target?.path == folder {
                    RoundedRectangle(cornerRadius: 20, style: .continuous).strokeBorder(theme.accent, lineWidth: 3)
                        .background(theme.accent.opacity(0.07), in: RoundedRectangle(cornerRadius: 20, style: .continuous))
                        .padding(.horizontal, 8).padding(.bottom, 8).allowsHitTesting(false)
                }
            }
            .overlay(alignment: .bottom) { bottom }
            .animation(.snappy(duration: 0.2), value: selection.isEmpty)
            .animation(.snappy(duration: 0.16), value: target?.path)
            .onAppear(perform: load)
            .onChange(of: phone.transfers.filter { $0.sending && $0.done }.map(\.id)) { load() }
        }
    }

    @ViewBuilder private var bottom: some View {
        if let target {
            Label(target.text, systemImage: "folder.fill").font(.system(size: 13.5, weight: .semibold)).lineLimit(1)
                .foregroundStyle(.white).padding(.horizontal, 18).frame(height: 40)
                .background(theme.accent, in: Capsule()).overlay(Capsule().strokeBorder(Gloss.edge.opacity(0.7)))
                .shadow(color: theme.accent.opacity(0.35), radius: 10, y: 5)
                .padding(.horizontal, 28).padding(.bottom, 22).allowsHitTesting(false).transition(.opacity)
        } else if !selection.isEmpty {
            SelectionBar(title: selection.ids.count == 1 ? "1 item" : "\(selection.ids.count) items",
                         clear: { selection.clear() }) {
                chosen.forEach { phone.receive($0) }
                selection.clear()
            }
        } else if let transfer = phone.transfers.first(where: { !$0.done }) {
            TransferRow(phone: phone, transfer: transfer).frame(width: 360)
                .glass(RoundedRectangle(cornerRadius: 18, style: .continuous), white: 0.7)
                .padding(.bottom, 22).transition(.move(edge: .bottom).combined(with: .opacity))
        }
    }

    private var chosen: [PhoneItem] { items.filter { selection.contains($0.name) } }

    private func row(_ item: PhoneItem) -> some View {
        let entry = entries.first { $0["name"] as? String == item.name } ?? [:]
        let selected = selection.contains(item.name)
        let path = item.path ?? ""
        return FileRow(item: item, size: entry["size"] as? Int ?? 0, selected: selected, target: target?.path == path,
                       drop: item.folder ? dropFolder(path) { show(path) } : here,
                       click: { keys in
                           if item.folder && keys.isDisjoint(with: [.command, .shift]) { return show(path) }
                           selection.click(item.name, keys, in: items.map(\.name))
                       }, save: { (selected ? chosen : [item]).forEach { phone.receive($0) } }) { view, event in
            startDrag([item] + (selected ? chosen.filter { $0.name != item.name } : []), of: phone, from: view, event)
        }
    }

    private func crumb(_ name: String, _ depth: Int) -> some View {
        let target = path.prefix(depth).joined(separator: "/")
        let over = self.target?.path == target && depth < path.count
        return Button { show(target) } label: {
            Text(name).font(.system(size: 14, weight: depth == path.count ? .semibold : .regular))
                .foregroundStyle(over ? .white : depth == path.count ? Theme.ink : Theme.dim).lineLimit(1)
                .padding(.horizontal, 8).frame(height: 28)
        }.buttonStyle(Pressable(radius: 14, fill: over ? theme.accent : .clear))
            .overlay { FileArea(folder: dropFolder(target, open: depth < path.count ? { show(target) } : nil), click: { _ in show(target) }) }
    }

    // MARK: drop

    /// The folder which is open.
    private var here: DropFolder? { dropFolder(folder) }

    private func dropFolder(_ path: String, open: (() -> Void)? = nil) -> DropFolder? {
        guard phone.canChooseFolder else { return nil }
        func aim(_ text: String) {
            if target?.path != path || target?.text != text { target = (path, text) }
        }
        return DropFolder(path: path, phone: phone, over: { dragged in
            switch dragged {
            case .files(let files):
                aim("Send \(files.count == 1 ? files[0].lastPathComponent : "\(files.count) items") to \(folderName(path))")
            case .items(let items):
                aim("Move \(items.count == 1 ? items[0].name : "\(items.count) items") to \(folderName(path))")
            case nil:
                if target?.path == path { target = nil }
            }
        }, drop: { dragged in
            switch dragged {
            case .files(let files): files.forEach { phone.send(file: $0, to: path) }
            case .items(let items):
                phone.move(items, to: path) { errors in
                    if !errors.isEmpty { phone.onMessage("Not moved. " + errors.prefix(5).joined(separator: "\n")) }
                    load()
                }
            }
        }, open: open)
    }

    private func show(_ folder: String) {
        path = folder.split(separator: "/").map(String.init)
        selection.clear()
        target = nil
        load()
    }

    private func load() {
        let wanted = path
        phone.list("files", ["path": path.joined(separator: "/")]) { result in
            guard wanted == path else { return }
            switch result {
            case .success(let list): (entries, error) = (list, nil)
            case .failure(let failure): (entries, error) = ([], failure.localizedDescription)
            }
            selection.keep(entries.compactMap { $0["name"] as? String })
        }
    }
}

struct FileRow: View {
    let item: PhoneItem
    let size: Int
    let selected, target: Bool
    let drop: DropFolder?
    let click: (NSEvent.ModifierFlags) -> Void
    let save: () -> Void
    let drag: (NSView, NSEvent) -> Void
    @State private var over = false
    @Environment(\.theme) private var theme

    var body: some View {
        let shape = RoundedRectangle(cornerRadius: 11)
        HStack(spacing: 13) {
            Image(systemName: fileIcon(item.name, folder: item.folder)).font(.system(size: 17))
                .foregroundStyle(target ? .white : item.folder ? theme.accent : Theme.dim).frame(width: 26)
            Text(item.name).font(.system(size: 14, weight: target ? .semibold : .regular)).lineLimit(1).truncationMode(.middle)
            Spacer(minLength: 12)
            if !item.folder && !over {
                Text(size.formatted(.byteCount(style: .file)))
                    .font(.system(size: 12.5)).foregroundStyle(Theme.dim).monospacedDigit()
            }
            if item.folder {
                Image(systemName: "chevron.right").font(.system(size: 11)).foregroundStyle(target ? .white : Theme.dim)
            }
        }
        .foregroundStyle(target ? .white : Theme.ink)
        .padding(.horizontal, 12).frame(height: 42)
        .background(target ? theme.accent : selected ? theme.accent.opacity(0.16) : .white.opacity(over ? 0.6 : 0), in: shape)
        .overlay { if selected && !target { shape.strokeBorder(theme.accent.opacity(0.55), lineWidth: 1.5) } }
        .accessibilityElement(children: .combine).accessibilityAddTraits(selected ? [.isButton, .isSelected] : .isButton)
        .accessibilityAction { click([]) }.accessibilityAction(named: "Save to this Mac", save)
        .overlay {
            FileArea(folder: drop, drag: drag, click: click, hover: { over = $0 },
                     menu: (item.folder ? [("Open", { click([]) })] : []) + [("Save to this Mac", save)])
        }
        .overlay(alignment: .trailing) {
            if over && !target { SmallButton("Save to this Mac", action: save).padding(.trailing, item.folder ? 34 : 12) }
        }
    }
}

// MARK: Apps

struct AppsView: View {
    @ObservedObject var phone: Phone
    @State private var apps: [JSON] = []
    @State private var search = ""

    var body: some View {
        let shown = apps.filter {
            search.isEmpty || ($0["name"] as? String ?? "").localizedCaseInsensitiveContains(search)
        }
        VStack(spacing: 0) {
            Field(prompt: "Search \(apps.count) apps", icon: "magnifyingglass", text: $search) {
                if let first = shown.first { open(first) }
            }.padding(.horizontal, 28).padding(.vertical, 12)
            if shown.isEmpty && !apps.isEmpty {
                Empty(icon: "magnifyingglass", title: "No app has this name", text: "")
            } else {
                ScrollView {
                    LazyVGrid(columns: [GridItem(.adaptive(minimum: 96), spacing: 6)], spacing: 6) {
                        ForEach(shown.indices, id: \.self) { index in
                            let app = shown[index]
                            Button { open(app) } label: {
                                VStack(spacing: 8) {
                                    AppIcon(phone: phone, package: app["package"] as? String ?? "", size: 58)
                                    Text(app["name"] as? String ?? "").font(.system(size: 12)).lineLimit(1)
                                }.padding(.vertical, 11).padding(.horizontal, 4).frame(maxWidth: .infinity)
                            }.buttonStyle(Pressable(radius: 18)).id(app["package"] as? String)
                                .help("Open on the phone")
                        }
                    }.padding(.horizontal, 22).padding(.bottom, 28)
                }
            }
        }.onAppear {
            if apps.isEmpty { phone.list("apps") { apps = (try? $0.get()) ?? [] } }
        }
    }

    private func open(_ app: JSON) { phone.send(["type": "launch", "package": app["package"] as? String ?? ""]) }
}

// MARK: Settings

struct SettingsView: View {
    @ObservedObject var model: Model
    @ObservedObject var phone: Phone
    @State private var forgetting = false
    @State private var penAllowed = Pen.allowed

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 26) {
                section("This Mac") {
                    toggle("Show the notifications of the phone", "As notifications of macOS, with their buttons",
                           $model.showNotifications)
                    toggle("Share the clipboard", "Except what password managers mark as private", $model.shareClipboard)
                    toggle("Open at login", "Stays in the menu bar",
                           Binding(get: { model.openAtLogin }, set: { model.setOpenAtLogin($0) }))
                    row("Received files", "Downloads/Wrappy") {
                        SmallButton("Open the folder") {
                            try? FileManager.default.createDirectory(at: phone.downloads,
                                                                     withIntermediateDirectories: true)
                            NSWorkspace.shared.open(phone.downloads)
                        }
                    }
                }
                section(phone.saved.name) {
                    if let free = phone.status["free"] as? Int, let total = phone.status["total"] as? Int, total > 0 {
                        VStack(alignment: .leading, spacing: 7) {
                            Text("\(free.formatted(.byteCount(style: .file))) free of \(total.formatted(.byteCount(style: .file)))")
                                .font(.system(size: 14, weight: .medium))
                            ProgressView(value: Double(total - free), total: Double(total))
                        }.padding(.horizontal, 16).padding(.vertical, 9)
                    }
                    row("Text on its display", "When this phone is a display of the Mac") {
                        Picker("Text on its display", selection: $phone.displayText) {
                            ForEach(DisplayText.allCases, id: \.self) { Text($0.title) }
                        }.labelsHidden().fixedSize()
                    }
                    if phone.hasPen {
                        row("Pen", "Draws in the apps on its display, with its pressure and its tilt") {
                            if penAllowed {
                                Text("Allowed").font(.system(size: 12.5)).foregroundStyle(Theme.dim)
                            } else {
                                SmallButton("Allow it on this Mac") { Pen.askPermission() }
                            }
                        }
                    }
                    if phone.hasHotspot || phone.saved.hotspot != nil {
                        row("Hotspot", "To use its internet on this Mac") {
                            HotspotFields(phone: phone)
                        }
                    }
                    row("Encryption", "TLS 1.3, only between this phone and this Mac") {
                        Text(phone.id.prefix(16)).font(.system(size: 12, design: .monospaced))
                            .foregroundStyle(Theme.dim).textSelection(.enabled).help("The start of the key of the phone")
                    }
                    row("What this Mac can do", "Choose it on the phone") {
                        SmallButton("Set up on the phone") { phone.send(["type": "setup"]) }.disabled(!phone.connected)
                    }
                }
                HStack {
                    SmallButton("Pair another phone", icon: "plus") { model.pair() }
                    SmallButton("Forget this phone") { forgetting = true }.foregroundStyle(Theme.bad)
                }
            }.padding(.horizontal, 28).padding(.top, 14).padding(.bottom, 28)
        }
        // back from the settings of macOS
        .onReceive(NotificationCenter.default.publisher(for: NSApplication.didBecomeActiveNotification)) { _ in
            penAllowed = Pen.allowed
        }
        .confirmationDialog("Forget \(phone.saved.name)?", isPresented: $forgetting) {
            Button("Forget", role: .destructive) { model.forget(phone.id) }
        } message: { Text("It will have to be paired again. Also forget this Mac on the phone.") }
    }
}

/// What the pages with settings are made of.
extension View {
    func section(_ title: String, @ViewBuilder _ content: () -> some View) -> some View {
        VStack(alignment: .leading, spacing: 10) {
            Heading(text: title)
            VStack(spacing: 0) { content() }.padding(.vertical, 6).group()
        }
    }

    func row(_ title: String, _ detail: String, @ViewBuilder _ end: () -> some View) -> some View {
        HStack {
            VStack(alignment: .leading, spacing: 1) {
                Text(title).font(.system(size: 14, weight: .medium))
                Text(detail).font(.system(size: 12.5)).foregroundStyle(Theme.dim)
            }
            Spacer()
            end()
        }.padding(.horizontal, 16).padding(.vertical, 9)
    }

    func toggle(_ title: String, _ detail: String, _ value: Binding<Bool>) -> some View {
        row(title, detail) { Toggle(title, isOn: value).labelsHidden().toggleStyle(.switch) }
    }
}

private extension Phone {
    var internetTitle: String {
        switch internet {
        case .off: "Use its internet"
        case .starting: "Stop connecting to its hotspot"
        case .on: "Stop using its internet"
        }
    }

    func switchInternet() { internet == .off ? useInternet() : stopInternet() }
}

private struct HotspotFields: View {
    @ObservedObject var phone: Phone
    @State private var name = ""
    @State private var password = ""

    private var changed: Bool { name != phone.saved.hotspot ?? "" || !password.isEmpty }

    var body: some View {
        HStack(spacing: 8) {
            TextField("Name", text: $name).frame(width: 130)
            SecureField(phone.hotspotHasPassword ? "Saved" : "No password", text: $password).frame(width: 110)
            SmallButton("Save") {
                phone.saveHotspot(name, password: password)
                password = ""
            }.disabled(!changed)
        }.textFieldStyle(.roundedBorder).fixedSize().onAppear { name = phone.saved.hotspot ?? "" }
    }
}

// MARK: Pairing

func qrCode(_ text: String) -> NSImage? {
    let filter = CIFilter.qrCodeGenerator()
    filter.message = Data(text.utf8)
    filter.correctionLevel = "L"
    guard let image = filter.outputImage?.transformed(by: CGAffineTransform(scaleX: 8, y: 8)),
          let picture = CIContext().createCGImage(image, from: image.extent) else { return nil }
    return NSImage(cgImage: picture, size: image.extent.size)
}

struct PairingView: View {
    @ObservedObject var model: Model
    @ObservedObject var pairing: Pairing
    @State private var address = ""
    @State private var help = false
    @State private var copied = false
    @State private var shown = false
    @State private var scan: CGImage?
    @Environment(\.theme) private var theme

    var body: some View {
        HStack(spacing: 34) {
            if let image = qrCode(pairing.code) {
                Image(nsImage: image).interpolation(.none).resizable().frame(width: 270, height: 270).padding(20)
                    .background(.white, in: RoundedRectangle(cornerRadius: 34, style: .continuous))
                    .compositingGroup().shadow(color: Theme.ink.opacity(0.10), radius: 26, y: 12)
                    .scaleEffect(shown ? 1 : 0.86).opacity(shown ? 1 : 0)
                    .accessibilityLabel("QR code to scan with Wrappy Link on the phone")
            }
            VStack(alignment: .leading, spacing: 0) {
                Text("Bring your phone closer").font(.system(size: 34, weight: .bold))
                Text("No cable, no debugging, no account.").font(.system(size: 16)).foregroundStyle(Theme.dim)
                    .padding(.top, 5).padding(.bottom, 28)
                step(1, "Use the same Wi-Fi on both")
                step(2, "Open Wrappy Link on the phone")
                step(3, "Tap Scan, and point at this code")
                HStack(spacing: 9) {
                    Image(systemName: model.networkDenied ? "exclamationmark.triangle.fill" : model.found == 0 ? "wifi"
                          : "checkmark.circle.fill")
                        .symbolEffect(.variableColor.iterative, isActive: model.found == 0)
                        .contentTransition(.symbolEffect(.replace))
                    Text(model.networkDenied ? "Allow Wrappy Link in System Settings, Privacy & Security, Local Network"
                         : model.found == 0 ? "Looking for your phone" : "Your phone is ready to scan")
                        .font(.system(size: 13.5))
                }.padding(.top, 20)
                HStack(spacing: 8) {
                    SmallButton("It does not work") { help.toggle() }
                    if !model.phones.isEmpty { SmallButton("Cancel") { model.cancelPairing() } }
                }.padding(.top, 22)
                if help {
                    VStack(alignment: .leading, spacing: 10) {
                        Text("Type the address shown at the bottom of the phone app, or paste the code on the phone.")
                            .font(.system(size: 13))
                        HStack(spacing: 8) {
                            Field(prompt: "192.168.1.20", text: $address) { model.tryAddress(address) }
                            SmallButton(copied ? "Copied" : "Copy the code", action: copy)
                        }
                    }.padding(.top, 14)
                }
            }.frame(width: 300, alignment: .leading)
            Phone3D(state: .init(connected: true), screen: scan, open: {}).frame(width: 220, height: 460)
        }
        .padding(.horizontal, 34).padding(.vertical, 24).glass(RoundedRectangle(cornerRadius: 46, style: .continuous))
        .task(id: pairing.code) { scan = qrCode(pairing.code).flatMap(ScanScreen.picture) }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(Leaves().ignoresSafeArea())
        .animation(.spring(duration: 0.5, bounce: 0.2), value: help)
        .animation(.smooth, value: model.found)
        .onAppear { withAnimation(.spring(duration: 0.9, bounce: 0.3)) { shown = true } }
    }

    private func step(_ number: Int, _ text: String) -> some View {
        HStack(spacing: 13) {
            Text("\(number)").font(.system(size: 13, weight: .bold)).foregroundStyle(.white)
                .frame(width: 28, height: 28).background(theme.accent, in: Circle())
            Text(text).font(.system(size: 15.5))
        }.padding(.vertical, 6)
    }

    private func copy() {
        NSPasteboard.general.clearContents()
        NSPasteboard.general.declareTypes([.string, .init("org.nspasteboard.ConcealedType")], owner: nil)
        NSPasteboard.general.setString(pairing.code, forType: .string)
        copied = true
    }
}

// MARK: Menu bar

struct MenuView: View {
    @ObservedObject var model: Model
    @Environment(\.openWindow) private var openWindow

    var body: some View {
        if let phone = model.phone {
            Text(phone.connected ? "\(phone.saved.name), \(phone.battery.map { "\($0)%" } ?? "")"
                 : "\(phone.saved.name) is not connected")
            Divider()
            Group {
                Button(phone.mirroring ? "Close the phone window" : "Open the phone") {
                    phone.mirroring ? phone.hideScreen() : phone.showScreen()
                }
                Button(phone.extending ? "Stop using it as a display" : "Use it as a display") {
                    phone.extending ? phone.stopExtending() : phone.extend()
                }
                Picker("Text on its display", selection: Binding(get: { phone.displayText },
                                                                 set: { phone.displayText = $0 })) {
                    ForEach(DisplayText.allCases, id: \.self) { Text($0.title) }
                }
                if phone.hasCamera {
                    Button(phone.camera.isOn ? "Stop using it as a webcam" : "Use it as a webcam") {
                        phone.camera.isOn ? phone.camera.stop() : phone.camera.start()
                    }
                }
                Button("Send files...") { model.chooseFiles(for: phone) }
                Button(phone.ringing ? "Stop ringing" : "Make the phone ring") {
                    phone.send(["type": "ring", "on": !phone.ringing])
                }
            }.disabled(!phone.connected)
            if phone.connected ? phone.hasHotspot : phone.saved.hotspot != nil { // asked by Bluetooth if it is not connected
                Button(phone.internetTitle) { phone.switchInternet() }
            }
            Divider()
        }
        Button("Open Wrappy Link") {
            openWindow(id: "main")
            NSApp.activate(ignoringOtherApps: true)
        }
        Button("Quit") { NSApp.terminate(nil) }
    }
}
