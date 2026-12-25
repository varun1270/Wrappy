import AppKit
import Combine
import SwiftUI
import UniformTypeIdentifiers

// MARK: - 3-Leaf Wrappy Link Logo (exact silhouette from link-android/src/main/res/drawable/ic_logo.xml)

enum MenuBarLogo {
    /// Three separated curved leaves in a 24x24 unit viewport (Y-down), matching ic_logo.xml and wrappy.png.
    static let leaves: [[(CGFloat, CGFloat)]] = [
        // Back leaf
        [
            (14.50, 2.80), (13.93, 3.70), (13.30, 4.37), (12.60, 4.90), (11.70, 5.36), (10.80, 5.66),
            (9.70, 5.90), (6.00, 6.28), (4.81, 6.50), (3.80, 6.91), (3.39, 7.20), (3.00, 7.62),
            (2.58, 8.30), (2.24, 9.20), (2.01, 10.30), (1.91, 11.50), (1.92, 12.90), (2.03, 14.40),
            (2.26, 16.10), (2.60, 17.94), (2.91, 14.70), (3.43, 12.00), (3.79, 10.80), (4.18, 9.80),
            (4.60, 8.98), (5.10, 8.23), (5.70, 7.59), (6.40, 7.08), (7.20, 6.74), (8.00, 6.60),
            (8.70, 6.58), (9.60, 6.66), (13.50, 7.27), (15.10, 7.29), (15.15, 6.50), (15.04, 5.20),
            (14.83, 4.00)
        ],
        // Middle leaf
        [
            (18.80, 6.34), (18.08, 7.00), (17.30, 7.50), (16.40, 7.86), (15.50, 8.06), (14.50, 8.12),
            (13.40, 8.06), (9.80, 7.49), (8.60, 7.38), (8.00, 7.40), (7.40, 7.52), (6.90, 7.72),
            (6.50, 7.97), (5.90, 8.52), (5.34, 9.30), (4.83, 10.30), (4.43, 11.40), (4.06, 12.80),
            (3.77, 14.40), (3.50, 16.60), (3.44, 17.40), (3.48, 17.60), (4.69, 14.50), (5.83, 12.20),
            (6.45, 11.20), (7.10, 10.34), (7.79, 9.60), (8.40, 9.09), (9.20, 8.61), (10.00, 8.33),
            (10.80, 8.23), (11.60, 8.31), (13.10, 8.77), (16.70, 10.37), (18.22, 10.80), (18.30, 10.77),
            (18.46, 10.20), (18.73, 8.80), (18.84, 7.40)
        ],
        // Front leaf
        [
            (10.30, 9.08), (9.80, 9.22), (9.30, 9.45), (8.40, 10.12), (7.44, 11.20), (6.52, 12.60),
            (5.61, 14.40), (4.74, 16.50), (3.74, 19.50), (3.35, 20.90), (3.40, 21.00), (6.20, 21.20),
            (9.00, 21.11), (10.30, 20.96), (11.60, 20.72), (12.80, 20.42), (14.00, 20.02), (15.10, 19.57),
            (16.10, 19.06), (17.01, 18.50), (17.90, 17.85), (18.70, 17.14), (19.40, 16.40), (20.10, 15.50),
            (20.67, 14.60), (21.14, 13.70), (21.56, 12.70), (21.91, 11.60), (22.05, 10.90), (21.00, 11.38),
            (20.20, 11.60), (19.30, 11.70), (18.30, 11.63), (17.30, 11.41), (16.30, 11.07), (13.10, 9.64),
            (12.10, 9.26), (11.10, 9.05)
        ],
    ]

    /// Path for a single leaf in standard Y-down SwiftUI coordinates.
    static func path(for index: Int, in rect: CGRect) -> Path {
        let scale = min(rect.width, rect.height) / 24.0
        let dx = rect.minX + (rect.width - 24 * scale) / 2
        let dy = rect.minY + (rect.height - 24 * scale) / 2
        var path = Path()
        let points = leaves[index]
        guard let first = points.first else { return path }
        path.move(to: CGPoint(x: dx + first.0 * scale, y: dy + first.1 * scale))
        for point in points.dropFirst() {
            path.addLine(to: CGPoint(x: dx + point.0 * scale, y: dy + point.1 * scale))
        }
        path.closeSubpath()
        return path
    }

    /// Monochrome template NSImage matching macOS menu bar icons (white on dark, black on light).
    static func statusImage(connected: Bool, active: Bool, pulse: CGFloat = 1) -> NSImage {
        let size = NSSize(width: 19, height: 18)
        let image = NSImage(size: size, flipped: true) { _ in
            guard let context = NSGraphicsContext.current?.cgContext else { return false }
            let drawRect = CGRect(x: 0.5, y: 0.25, width: 17.5, height: 17.5)
            let alphas: [CGFloat] = connected ? [0.95, 0.98, 1.0] : [0.30, 0.50, 0.78]
            for index in 0..<leaves.count {
                let leaf = path(for: index, in: drawRect).cgPath
                context.saveGState()
                context.setFillColor(NSColor.black.withAlphaComponent(alphas[index] * pulse).cgColor)
                context.addPath(leaf)
                context.fillPath()
                context.restoreGState()
            }
            if active && connected {
                let dot = CGRect(x: 14.9, y: 1.9, width: 3.1, height: 3.1)
                context.saveGState()
                context.setBlendMode(.clear)
                context.fillEllipse(in: dot.insetBy(dx: -1.05, dy: -1.05))
                context.restoreGState()
                context.setFillColor(NSColor.black.withAlphaComponent(pulse).cgColor)
                context.fillEllipse(in: dot)
            }
            return true
        }
        image.isTemplate = true
        return image
    }

    /// Real app icon (wrappy.png), trimmed of transparent outer margins so it sits flush.
    static let appIcon: NSImage? = {
        let raw: NSImage?
        if let url = Bundle.main.url(forResource: "wrappy", withExtension: "png"),
           let image = NSImage(contentsOf: url) {
            raw = image
        } else if let image = NSApp.applicationIconImage, image.size.width >= 64 {
            raw = image
        } else {
            raw = nil
        }
        guard let raw,
              let cg = raw.cgImage(forProposedRect: nil, context: nil, hints: nil) else {
            return raw
        }
        let rep = NSBitmapImageRep(cgImage: cg)
        let w = rep.pixelsWide, h = rep.pixelsHigh
        var minX = w, minY = h, maxX = 0, maxY = 0
        for y in 0..<h {
            for x in 0..<w {
                if let color = rep.colorAt(x: x, y: y), color.alphaComponent > 0.12 {
                    minX = min(minX, x); minY = min(minY, y)
                    maxX = max(maxX, x); maxY = max(maxY, y)
                }
            }
        }
        guard minX < maxX, minY < maxY else { return raw }
        let crop = CGRect(x: minX, y: minY, width: maxX - minX + 1, height: maxY - minY + 1)
        guard let trimmed = cg.cropping(to: crop) else { return raw }
        return NSImage(cgImage: trimmed, size: NSSize(width: crop.width, height: crop.height))
    }()
}

// MARK: - Popover State & Status Bar Controller (Floating Liquid Glass Panel)

final class PopoverState: ObservableObject {
    @Published var isOpen = false
    @Published var presentationID = 0
}

private final class GlassPanel: NSPanel {
    override var canBecomeKey: Bool { true }
    override var canBecomeMain: Bool { false }
}

final class StatusBarController: NSObject, NSWindowDelegate {
    private let model: Model
    private let statusItem: NSStatusItem
    private let state = PopoverState()
    private var panel: GlassPanel?
    private var hosting: NSHostingController<StatusBarPopoverView>?
    private var cancellable: AnyCancellable?
    private var pulseTimer: Timer?
    private var pulsePhase = 0.0
    private var lastSignature = ""
    private var globalMonitor: Any?
    private var localKeyMonitor: Any?
    private var closing = false

    private lazy var contextMenu: NSMenu = {
        let menu = NSMenu()
        let open = NSMenuItem(title: "Open Wrappy Link", action: #selector(openApp), keyEquivalent: "")
        open.target = self
        let pair = NSMenuItem(title: "Pair another phone…", action: #selector(pairPhone), keyEquivalent: "")
        pair.target = self
        let quit = NSMenuItem(title: "Quit Wrappy Link", action: #selector(quitApp), keyEquivalent: "q")
        quit.target = self
        menu.addItem(open)
        menu.addItem(pair)
        menu.addItem(.separator())
        menu.addItem(quit)
        return menu
    }()

    init(model: Model) {
        self.model = model
        self.statusItem = NSStatusBar.system.statusItem(withLength: NSStatusItem.squareLength)
        super.init()

        if let button = statusItem.button {
            button.image = MenuBarLogo.statusImage(connected: false, active: false)
            button.imagePosition = .imageOnly
            button.target = self
            button.action = #selector(handleClick(_:))
            button.sendAction(on: [.leftMouseUp, .rightMouseUp])
            button.setAccessibilityLabel("Wrappy Link")
        }

        cancellable = model.objectWillChange
            .throttle(for: .milliseconds(80), scheduler: RunLoop.main, latest: true)
            .sink { [weak self] _ in
                DispatchQueue.main.async { self?.updateStatusItem() }
            }
        updateStatusItem()
    }

    deinit {
        pulseTimer?.invalidate()
        removeMonitors()
    }

    private func ensurePanel() -> GlassPanel {
        if let panel { return panel }
        let root = StatusBarPopoverView(model: model, state: state, close: { [weak self] in
            self?.closePanel()
        }, onHeightChange: { [weak self] in
            self?.repositionPanel(animated: true)
        })
        let host = NSHostingController(rootView: root)
        host.sizingOptions = [.preferredContentSize]
        hosting = host

        let panel = GlassPanel(
            contentRect: NSRect(x: 0, y: 0, width: 320, height: 340),
            styleMask: [.borderless, .nonactivatingPanel],
            backing: .buffered,
            defer: false
        )
        panel.isOpaque = false
        panel.backgroundColor = .clear
        panel.hasShadow = false
        panel.level = .statusBar
        panel.collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary, .transient]
        panel.hidesOnDeactivate = false
        panel.contentViewController = host
        panel.delegate = self
        self.panel = panel
        return panel
    }

    private func updateStatusItem() {
        guard let button = statusItem.button else { return }
        let phone = model.phone
        let connected = phone?.connected ?? false
        let active = phone.map {
            $0.mirroring || $0.extending || $0.camera.isOn || $0.ringing || $0.internet != .off
                || $0.transfers.contains(where: { !$0.done })
        } ?? false
        let shouldPulse = phone.map {
            $0.ringing || $0.waitingForConsent || $0.transfers.contains(where: { !$0.done })
        } ?? false

        if shouldPulse && pulseTimer == nil {
            pulsePhase = 0
            pulseTimer = .scheduledTimer(withTimeInterval: 1 / 12, repeats: true) { [weak self] _ in
                guard let self else { return }
                self.pulsePhase += 0.35
                let level = CGFloat(0.62 + 0.38 * (sin(self.pulsePhase) * 0.5 + 0.5))
                self.statusItem.button?.image = MenuBarLogo.statusImage(connected: true, active: true, pulse: level)
            }
        } else if !shouldPulse, let timer = pulseTimer {
            timer.invalidate()
            pulseTimer = nil
            lastSignature = ""
        }

        let batteryText = phone?.battery.map { "\($0)%" } ?? ""
        let tooltip: String
        if let phone {
            if phone.connected {
                tooltip = batteryText.isEmpty ? "Wrappy Link · \(phone.saved.name)" : "Wrappy Link · \(phone.saved.name) (\(batteryText))"
            } else {
                tooltip = "Wrappy Link · Looking for \(phone.saved.name)"
            }
        } else {
            tooltip = "Wrappy Link · No phone paired"
        }
        if button.toolTip != tooltip { button.toolTip = tooltip }

        let signature = "\(connected)|\(active)"
        if !shouldPulse && signature != lastSignature {
            lastSignature = signature
            button.image = MenuBarLogo.statusImage(connected: connected, active: active)
        }
    }

    @objc private func handleClick(_ sender: NSStatusBarButton) {
        if let event = NSApp.currentEvent, event.type == .rightMouseUp || event.modifierFlags.contains(.control) {
            closePanel()
            contextMenu.popUp(positioning: nil, at: NSPoint(x: 0, y: sender.bounds.height + 6), in: sender)
            return
        }
        if let panel, panel.isVisible && !closing {
            closePanel()
        } else {
            showPanel(from: sender)
        }
    }

    private func showPanel(from button: NSStatusBarButton) {
        closing = false
        let panel = ensurePanel()
        state.presentationID += 1
        state.isOpen = true
        button.highlight(true)

        repositionPanel(animated: false)
        panel.alphaValue = 1
        panel.makeKeyAndOrderFront(nil)
        installMonitors()
    }

    private func repositionPanel(animated: Bool) {
        guard let panel, let host = hosting, let button = statusItem.button,
              let buttonWindow = button.window else { return }
        host.view.layoutSubtreeIfNeeded()
        let size = host.view.fittingSize
        guard size.width > 0, size.height > 0 else { return }

        let buttonRect = buttonWindow.convertToScreen(button.convert(button.bounds, to: nil))
        let screenFrame = buttonWindow.screen?.visibleFrame ?? NSScreen.main?.visibleFrame ?? .zero

        // Anchor slightly right-aligned to the menu bar icon with shadow breathing room, clamped to screen.
        var x = buttonRect.midX - size.width / 2
        if screenFrame.width > 0 {
            x = min(max(screenFrame.minX - 6, x), screenFrame.maxX - size.width + 6)
        }
        let y = buttonRect.minY - size.height + 6
        let frame = NSRect(x: round(x), y: round(y), width: size.width, height: size.height)

        if animated && panel.isVisible {
            NSAnimationContext.runAnimationGroup { ctx in
                ctx.duration = 0.22
                ctx.timingFunction = CAMediaTimingFunction(name: .easeOut)
                panel.animator().setFrame(frame, display: true)
            }
        } else {
            panel.setFrame(frame, display: true)
        }
    }

    func closePanel() {
        guard let panel, panel.isVisible, !closing else { return }
        closing = true
        state.isOpen = false
        statusItem.button?.highlight(false)
        removeMonitors()

        DispatchQueue.main.asyncAfter(deadline: .now() + 0.16) { [weak self] in
            guard let self, self.closing else { return }
            self.panel?.orderOut(nil)
            self.closing = false
        }
    }

    func windowDidResignKey(_ notification: Notification) {
        closePanel()
    }

    private func installMonitors() {
        removeMonitors()
        globalMonitor = NSEvent.addGlobalMonitorForEvents(matching: [.leftMouseDown, .rightMouseDown]) { [weak self] _ in
            guard let self, let panel = self.panel, panel.isVisible else { return }
            let location = NSEvent.mouseLocation
            if let button = self.statusItem.button, let win = button.window {
                let rect = win.convertToScreen(button.convert(button.bounds, to: nil))
                if rect.contains(location) { return }
            }
            if !panel.frame.contains(location) {
                self.closePanel()
            }
        }
        localKeyMonitor = NSEvent.addLocalMonitorForEvents(matching: .keyDown) { [weak self] event in
            if event.keyCode == 53 { // Escape
                self?.closePanel()
                return nil
            }
            return event
        }
    }

    private func removeMonitors() {
        if let globalMonitor { NSEvent.removeMonitor(globalMonitor); self.globalMonitor = nil }
        if let localKeyMonitor { NSEvent.removeMonitor(localKeyMonitor); self.localKeyMonitor = nil }
    }

    @objc private func openApp() {
        model.showMainWindow()
    }

    @objc private func pairPhone() {
        model.pair()
        model.showMainWindow()
    }

    @objc private func quitApp() {
        NSApp.terminate(nil)
    }
}

// MARK: - Root Liquid Glass Popover View

struct StatusBarPopoverView: View {
    @ObservedObject var model: Model
    @ObservedObject var state: PopoverState
    var close: () -> Void
    var onHeightChange: () -> Void = {}

    @Environment(\.colorScheme) private var scheme
    @Environment(\.accessibilityReduceMotion) private var still
    @State private var dropping = false

    private var accent: Color {
        scheme == .dark ? Color(red: 0.22, green: 0.50, blue: 1.0) : Theme().accent
    }

    private var panelShape: RoundedRectangle {
        RoundedRectangle(cornerRadius: 22, style: .continuous)
    }

    var body: some View {
        ZStack {
            panelBody
                .padding(.horizontal, 13)
                .padding(.top, 14)
                .padding(.bottom, 10)
                .frame(width: 296)
                .fixedSize(horizontal: false, vertical: true)
                .background {
                    GeometryReader { geo in
                        Color.clear.onChange(of: geo.size.height) { onHeightChange() }
                    }
                }
                .liquidGlassShell(shape: panelShape, scheme: scheme)
                .onDrop(of: [.fileURL], isTargeted: $dropping) { handleDrop($0) }
                .overlay {
                    if dropping, let phone = model.phone, phone.connected {
                        dropOverlay(for: phone.saved.name)
                    }
                }
        }
        // Outer transparent margin so real Liquid Glass shadow never clips against the borderless panel frame.
        .padding(.horizontal, 16)
        .padding(.top, 10)
        .padding(.bottom, 18)
        .scaleEffect(still || state.isOpen ? 1 : 0.96, anchor: .top)
        .opacity(still || state.isOpen ? 1 : 0)
        .animation(still ? .none : .spring(duration: 0.26, bounce: 0.16), value: state.isOpen)
        .animation(still ? .none : .smooth(duration: 0.18), value: dropping)
    }

    @ViewBuilder private var panelBody: some View {
        if let phone = model.phone {
            PhonePopoverContent(model: model, phone: phone, accent: accent, close: close)
                .id(phone.id)
        } else {
            UnpairedContent(model: model, accent: accent, close: close)
        }
    }

    private func dropOverlay(for name: String) -> some View {
        panelShape
            .fill(scheme == .dark ? Color.black.opacity(0.55) : Color.white.opacity(0.72))
            .overlay {
                VStack(spacing: 8) {
                    Image(systemName: "arrow.down.doc.fill")
                        .font(.system(size: 28, weight: .medium))
                        .foregroundStyle(accent)
                        .symbolEffect(.bounce.down, options: .repeating.speed(0.7))
                    Text("Send to \(name)")
                        .font(.system(size: 13, weight: .semibold))
                    Text(Phone.inbox)
                        .font(.system(size: 11))
                        .foregroundStyle(.secondary)
                }
            }
            .overlay {
                panelShape.strokeBorder(accent, style: StrokeStyle(lineWidth: 2, dash: [6, 5]))
            }
            .padding(6)
            .transition(.opacity)
    }

    private func handleDrop(_ providers: [NSItemProvider]) -> Bool {
        guard let phone = model.phone, phone.connected else { return false }
        var handled = false
        for provider in providers where provider.hasItemConformingToTypeIdentifier(UTType.fileURL.identifier) {
            handled = true
            provider.loadItem(forTypeIdentifier: UTType.fileURL.identifier, options: nil) { item, _ in
                let url: URL?
                if let data = item as? Data {
                    url = URL(dataRepresentation: data, relativeTo: nil)
                } else if let direct = item as? URL {
                    url = direct
                } else {
                    url = nil
                }
                guard let url else { return }
                DispatchQueue.main.async { phone.send(file: url) }
            }
        }
        return handled
    }
}

// MARK: - Paired Phone Content

private struct PhonePopoverContent: View {
    @ObservedObject var model: Model
    @ObservedObject var phone: Phone
    let accent: Color
    var close: () -> Void

    @State private var showDisplayText = false
    @Environment(\.colorScheme) private var scheme
    @Environment(\.accessibilityReduceMotion) private var still

    private var activeTransfer: TransferState? { phone.transfers.first { !$0.done } }
    private var mediaTitle: String? {
        (phone.media["title"] as? String).flatMap { $0.isEmpty ? nil : $0 }
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            header
                .padding(.horizontal, 4)
                .padding(.bottom, 12)

            primaryButton
                .padding(.horizontal, 1)
                .padding(.bottom, 12)

            if let activeTransfer {
                transferStrip(activeTransfer)
                    .padding(.horizontal, 4)
                    .padding(.bottom, 12)
                    .transition(.opacity.combined(with: .move(edge: .top)))
            }

            if let mediaTitle {
                mediaStrip(mediaTitle)
                    .padding(.horizontal, 1)
                    .padding(.bottom, 13)
                    .transition(.opacity.combined(with: .move(edge: .top)))
            }

            quickControlsRow
                .padding(.horizontal, 1)
                .padding(.bottom, 11)

            Hairline()

            VStack(spacing: 1) {
                displayTextRow

                MenuRow(icon: "arrow.up.doc", title: "Send files…", enabled: phone.connected) {
                    close()
                    DispatchQueue.main.asyncAfter(deadline: .now() + 0.08) {
                        model.chooseFiles(for: phone)
                    }
                }

                if let latest = phone.notifications.first {
                    MenuRow(
                        icon: "bell",
                        title: phone.notifications.count == 1 ? "1 notification" : "\(phone.notifications.count) notifications",
                        detail: latest.title.isEmpty ? latest.app : latest.title,
                        chevron: true
                    ) {
                        close()
                        model.showMainWindow(page: .notifications)
                    }
                }
            }
            .padding(.vertical, 5)

            Hairline()

            VStack(spacing: 1) {
                ToggleRow(title: "Share clipboard", tint: accent, isOn: $model.shareClipboard)
                ToggleRow(title: "Phone notifications", tint: accent, isOn: $model.showNotifications)
            }
            .padding(.vertical, 5)

            Hairline()

            footerRows
                .padding(.top, 5)
        }
        .animation(still ? .none : .spring(duration: 0.28, bounce: 0.14), value: showDisplayText)
        .animation(still ? .none : .smooth(duration: 0.22), value: activeTransfer?.id)
        .animation(still ? .none : .smooth(duration: 0.22), value: mediaTitle)
        .animation(still ? .none : .smooth(duration: 0.2), value: phone.notifications.count)
    }

    // MARK: Header

    private var header: some View {
        HStack(spacing: 10) {
            AppIconMark(size: 36, dimmed: !phone.connected)

            VStack(alignment: .leading, spacing: 2) {
                if model.phones.count > 1 {
                    Menu {
                        ForEach(model.phones) { other in
                            Button {
                                model.selected = other.id
                            } label: {
                                if other.id == phone.id {
                                    Label(other.saved.name, systemImage: "checkmark")
                                } else {
                                    Text(other.saved.name)
                                }
                            }
                        }
                    } label: {
                        HStack(spacing: 4) {
                            Text(phone.saved.name)
                                .font(.system(size: 14, weight: .semibold))
                            Image(systemName: "chevron.up.chevron.down")
                                .font(.system(size: 9.5, weight: .semibold))
                                .foregroundStyle(.secondary)
                        }
                    }
                    .menuStyle(.borderlessButton)
                    .fixedSize()
                } else {
                    Text(phone.saved.name)
                        .font(.system(size: 14, weight: .semibold))
                        .lineLimit(1)
                }

                statusLine
            }

            Spacer(minLength: 6)

            if phone.connected, let battery = phone.battery {
                BatteryInline(level: battery, charging: phone.charging)
            }
        }
    }

    private var statusLine: some View {
        HStack(spacing: 4) {
            if phone.connected {
                Text(statusText)
                if let rssi = phone.wifiRssi {
                    let wifi = WiFiReading(rssi: rssi)
                    Text("·").foregroundStyle(.tertiary)
                    Image(systemName: "wifi", variableValue: wifi.symbolValue)
                        .font(.system(size: 10, weight: .medium))
                        .help("Wi-Fi signal: \(wifi.strength) (\(wifi.rssi) dBm)")
                }
            } else {
                Image(systemName: "wifi")
                    .font(.system(size: 10, weight: .medium))
                    .symbolEffect(.variableColor.iterative, isActive: !still)
                Text("Searching…")
            }
        }
        .font(.system(size: 11.5))
        .foregroundStyle(.secondary)
        .lineLimit(1)
    }

    private var statusText: String {
        if phone.ringing { return "Ringing" }
        if phone.camera.state == .asking { return "Approve webcam" }
        if case .live(let usb) = phone.camera.state { return usb ? "Webcam · USB" : "Webcam · Wi-Fi" }
        if phone.internet == .starting { return "Joining hotspot…" }
        if phone.internet == .on { return "Hotspot" }
        if phone.extending { return "Display active" }
        if phone.mirroring { return "Screen open" }
        return "Connected"
    }

    // MARK: Primary Glass Action

    private var primaryButton: some View {
        let mirroring = phone.mirroring
        let waiting = phone.waitingForConsent
        let enabled = phone.connected
        let tint: Color = mirroring
            ? (scheme == .dark ? Color(red: 0.19, green: 0.72, blue: 0.42) : Color(red: 0.10, green: 0.58, blue: 0.32))
            : accent

        return Button {
            mirroring || waiting ? phone.hideScreen() : phone.showScreen()
        } label: {
            HStack(spacing: 7) {
                if waiting {
                    ProgressView().controlSize(.small).tint(.white)
                } else {
                    Image(systemName: mirroring ? "macwindow" : "iphone")
                        .font(.system(size: 13, weight: .semibold))
                        .contentTransition(.symbolEffect(.replace))
                }
                Text(mirroring ? "Close phone window"
                     : waiting ? "Accept on phone…"
                     : "Open the phone")
                    .font(.system(size: 13, weight: .semibold))
                    .contentTransition(.interpolate)
            }
            .foregroundStyle(enabled ? .white : Color.secondary)
            .frame(maxWidth: .infinity)
            .frame(height: 36)
        }
        .buttonStyle(GlassCapsuleButtonStyle(tint: enabled ? tint : nil, enabled: enabled))
        .disabled(!enabled)
    }

    // MARK: Active Transfer

    private func transferStrip(_ transfer: TransferState) -> some View {
        VStack(alignment: .leading, spacing: 5) {
            HStack {
                Text(transfer.sending ? "Sending \(transfer.name)" : "Receiving \(transfer.name)")
                    .font(.system(size: 11.5, weight: .medium))
                    .lineLimit(1)
                    .truncationMode(.middle)
                Spacer(minLength: 8)
                Text("\(Int((transfer.progress * 100).rounded()))%")
                    .font(.system(size: 11, weight: .medium))
                    .foregroundStyle(.secondary)
                    .monospacedDigit()
                    .contentTransition(.numericText())
            }
            ProgressView(value: min(1, max(0, transfer.progress)))
                .tint(accent)
        }
    }

    // MARK: Now Playing

    private func mediaStrip(_ title: String) -> some View {
        let playing = phone.media["playing"] as? Bool == true
        let artist = phone.media["artist"] as? String ?? ""
        return HStack(spacing: 10) {
            Cover(phone: phone, size: 34)
                .id(title)

            VStack(alignment: .leading, spacing: 1) {
                Text(title)
                    .font(.system(size: 12.5, weight: .semibold))
                    .lineLimit(1)
                HStack(spacing: 5) {
                    if playing {
                        Equalizer()
                            .foregroundStyle(.secondary)
                            .scaleEffect(0.7, anchor: .leading)
                            .frame(width: 12, height: 9)
                    }
                    Text(artist.isEmpty ? (playing ? "Playing" : "Paused") : artist)
                        .font(.system(size: 11))
                        .foregroundStyle(.secondary)
                        .lineLimit(1)
                }
            }

            Spacer(minLength: 4)

            HStack(spacing: 1) {
                iconButton("backward.fill", size: 11.5, label: "Previous") {
                    phone.send(["type": "media", "command": "previous"])
                }
                iconButton(playing ? "pause.fill" : "play.fill", size: 13.5, label: playing ? "Pause" : "Play") {
                    phone.send(["type": "media", "command": "toggle"])
                }
                iconButton("forward.fill", size: 11.5, label: "Next") {
                    phone.send(["type": "media", "command": "next"])
                }
            }
        }
        .padding(.horizontal, 9)
        .padding(.vertical, 8)
        .liquidGlassInset(cornerRadius: 13, scheme: scheme)
    }

    private func iconButton(_ icon: String, size: CGFloat, label: String, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Image(systemName: icon)
                .font(.system(size: size, weight: .semibold))
                .contentTransition(.symbolEffect(.replace))
                .frame(width: 24, height: 24)
        }
        .buttonStyle(GhostIconStyle())
        .accessibilityLabel(label)
    }

    // MARK: Interactive Liquid Glass Circle Controls

    private struct CircleControl: Identifiable {
        let id: String
        let icon: String
        let label: String
        let active: Bool
        let activeFill: Color
        let activeIcon: Color
        let enabled: Bool
        let spinning: Bool
        let wiggle: Bool
        let action: () -> Void
    }

    private var circleControls: [CircleControl] {
        var list: [CircleControl] = [
            CircleControl(
                id: "display",
                icon: "display",
                label: "Display",
                active: phone.extending,
                activeFill: accent,
                activeIcon: .white,
                enabled: phone.connected,
                spinning: false,
                wiggle: false,
                action: {
                    if phone.extending {
                        phone.stopExtending()
                    } else {
                        if !CGPreflightScreenCaptureAccess() { close() }
                        phone.extend()
                    }
                }
            )
        ]

        if phone.hasCamera {
            let busy: Bool = {
                switch phone.camera.state {
                case .asking, .starting, .waiting: true
                default: false
                }
            }()
            list.append(CircleControl(
                id: "webcam",
                icon: "web.camera.fill",
                label: "Webcam",
                active: phone.camera.isOn,
                activeFill: accent,
                activeIcon: .white,
                enabled: phone.connected,
                spinning: busy,
                wiggle: false,
                action: { phone.camera.isOn ? phone.camera.stop() : phone.camera.start() }
            ))
        }

        list.append(CircleControl(
            id: "ring",
            icon: phone.ringing ? "bell.and.waves.left.and.right.fill" : "bell.fill",
            label: "Ring",
            active: phone.ringing,
            activeFill: scheme == .dark ? Color(red: 1.0, green: 0.27, blue: 0.23) : Color(red: 0.85, green: 0.20, blue: 0.20),
            activeIcon: .white,
            enabled: phone.connected,
            spinning: false,
            wiggle: phone.ringing,
            action: { phone.send(["type": "ring", "on": !phone.ringing]) }
        ))

        let lightFill = scheme == .dark ? Color.white : Color(red: 0.90, green: 0.56, blue: 0.04)
        let lightIcon = scheme == .dark ? Color(red: 0.82, green: 0.44, blue: 0.0) : Color.white
        list.append(CircleControl(
            id: "torch",
            icon: phone.torch ? "flashlight.on.fill" : "flashlight.off.fill",
            label: "Light",
            active: phone.torch,
            activeFill: lightFill,
            activeIcon: lightIcon,
            enabled: phone.connected,
            spinning: false,
            wiggle: false,
            action: {
                phone.torch.toggle()
                phone.send(["type": "torch", "on": phone.torch])
            }
        ))

        if phone.connected ? phone.hasHotspot : phone.saved.hotspot != nil {
            list.append(CircleControl(
                id: "hotspot",
                icon: "personalhotspot",
                label: "Hotspot",
                active: phone.internet != .off,
                activeFill: scheme == .dark ? Color(red: 0.19, green: 0.82, blue: 0.35) : Color(red: 0.11, green: 0.62, blue: 0.32),
                activeIcon: .white,
                enabled: true,
                spinning: phone.internet == .starting,
                wiggle: false,
                action: { phone.switchInternet() }
            ))
        }

        return list
    }

    @ViewBuilder private var quickControlsRow: some View {
        let items = circleControls
        let diameter: CGFloat = items.count >= 5 ? 42 : 46
        if #available(macOS 26, *) {
            GlassEffectContainer(spacing: 12) {
                controlsHStack(items: items, diameter: diameter)
            }
        } else {
            controlsHStack(items: items, diameter: diameter)
        }
    }

    private func controlsHStack(items: [CircleControl], diameter: CGFloat) -> some View {
        HStack(spacing: 0) {
            ForEach(items) { item in
                GlassCircleToggle(
                    icon: item.icon,
                    label: item.label,
                    diameter: diameter,
                    active: item.active,
                    activeFill: item.activeFill,
                    activeIcon: item.activeIcon,
                    spinning: item.spinning,
                    wiggle: item.wiggle,
                    action: item.action
                )
                .disabled(!item.enabled)
                .opacity(item.enabled ? 1 : 0.38)
                .frame(maxWidth: .infinity)
            }
        }
    }

    // MARK: Expandable Display Text Row

    private var displayTextRow: some View {
        VStack(spacing: 0) {
            MenuRow(
                icon: "textformat.size",
                title: "Text on its display",
                detail: shortTitle(phone.displayText),
                chevron: true,
                chevronAngle: showDisplayText ? 90 : 0,
                enabled: phone.connected
            ) {
                withAnimation(still ? .none : .spring(duration: 0.28, bounce: 0.14)) {
                    showDisplayText.toggle()
                }
            }

            if showDisplayText && phone.connected {
                Picker("Text on its display", selection: $phone.displayText) {
                    ForEach(DisplayText.allCases, id: \.self) { Text(shortTitle($0)) }
                }
                .pickerStyle(.segmented)
                .labelsHidden()
                .padding(.horizontal, 6)
                .padding(.top, 2)
                .padding(.bottom, 6)
                .transition(.opacity.combined(with: .move(edge: .top)))
            }
        }
    }

    private func shortTitle(_ value: DisplayText) -> String {
        switch value {
        case .larger: "Larger"
        case .balanced: "Balanced"
        case .smaller: "More space"
        }
    }

    // MARK: Footer Menu Rows

    private var footerRows: some View {
        VStack(spacing: 1) {
            MenuRow(title: "Open Wrappy Link", shortcut: "⌘O") {
                close()
                model.showMainWindow()
            }
            .keyboardShortcut("o", modifiers: .command)

            MenuRow(title: "Settings…", shortcut: "⌘,") {
                close()
                model.showMainWindow(page: .settings)
            }
            .keyboardShortcut(",", modifiers: .command)

            MenuRow(title: "Quit Wrappy Link", shortcut: "⌘Q") {
                close()
                NSApp.terminate(nil)
            }
            .keyboardShortcut("q", modifiers: .command)
        }
    }
}

// MARK: - Unpaired Content

private struct UnpairedContent: View {
    @ObservedObject var model: Model
    let accent: Color
    var close: () -> Void

    var body: some View {
        VStack(spacing: 12) {
            AppIconMark(size: 48, dimmed: false)
                .padding(.top, 6)

            VStack(spacing: 4) {
                Text("No phone paired")
                    .font(.system(size: 14, weight: .semibold))
                Text("Pair your phone over Wi-Fi to mirror its screen, share files, or use it as a display.")
                    .font(.system(size: 11.5))
                    .foregroundStyle(.secondary)
                    .multilineTextAlignment(.center)
                    .padding(.horizontal, 10)
            }

            Button {
                model.pair()
                close()
                model.showMainWindow()
            } label: {
                Text("Pair a phone…")
                    .font(.system(size: 13, weight: .semibold))
                    .foregroundStyle(.white)
                    .frame(maxWidth: .infinity)
                    .frame(height: 36)
            }
            .buttonStyle(GlassCapsuleButtonStyle(tint: accent, enabled: true))
            .padding(.horizontal, 1)
            .padding(.bottom, 4)

            Hairline()

            VStack(spacing: 1) {
                MenuRow(title: "Open Wrappy Link", shortcut: "⌘O") {
                    close()
                    model.showMainWindow()
                }
                .keyboardShortcut("o", modifiers: .command)

                MenuRow(title: "Quit Wrappy Link", shortcut: "⌘Q") {
                    close()
                    NSApp.terminate(nil)
                }
                .keyboardShortcut("q", modifiers: .command)
            }
            .padding(.top, 4)
        }
    }
}

// MARK: - Real Liquid Glass Modifiers (macOS 26+) with Material Fallback (macOS 15)

private extension View {
    @ViewBuilder func liquidGlassShell<S: InsettableShape>(shape: S, scheme: ColorScheme) -> some View {
        let rim = LinearGradient(
            colors: scheme == .dark
                ? [.white.opacity(0.32), .white.opacity(0.08), .white.opacity(0.18)]
                : [.white.opacity(0.95), .white.opacity(0.42), .white.opacity(0.75)],
            startPoint: .topLeading, endPoint: .bottomTrailing
        )
        if #available(macOS 26, *) {
            self
                .glassEffect(.regular, in: shape)
                .overlay(shape.strokeBorder(rim, lineWidth: 0.65).allowsHitTesting(false))
                .shadow(color: .black.opacity(scheme == .dark ? 0.36 : 0.16), radius: 16, y: 8)
        } else {
            self
                .background(.ultraThinMaterial, in: shape)
                .overlay(shape.strokeBorder(rim, lineWidth: 0.75))
                .shadow(color: .black.opacity(scheme == .dark ? 0.38 : 0.16), radius: 16, y: 8)
        }
    }

    @ViewBuilder func liquidGlassInset(cornerRadius: CGFloat, scheme: ColorScheme) -> some View {
        let shape = RoundedRectangle(cornerRadius: cornerRadius, style: .continuous)
        if #available(macOS 26, *) {
            self
                .background(Color.primary.opacity(scheme == .dark ? 0.06 : 0.045), in: shape)
                .glassEffect(.clear, in: shape)
                .overlay(shape.strokeBorder(Color.white.opacity(scheme == .dark ? 0.10 : 0.55), lineWidth: 0.5).allowsHitTesting(false))
        } else {
            self
                .background(Color.primary.opacity(scheme == .dark ? 0.07 : 0.05), in: shape)
        }
    }
}

// MARK: - Native Control Primitives

private struct AppIconMark: View {
    let size: CGFloat
    let dimmed: Bool

    var body: some View {
        Group {
            if let icon = MenuBarLogo.appIcon {
                Image(nsImage: icon)
                    .resizable()
                    .interpolation(.high)
            } else {
                ZStack {
                    RoundedRectangle(cornerRadius: size * 0.24, style: .continuous)
                        .fill(LinearGradient(colors: [.white, Color(red: 0.90, green: 0.94, blue: 1.0)],
                                             startPoint: .topLeading, endPoint: .bottomTrailing))
                    ForEach(0..<3, id: \.self) { index in
                        VectorLeafShape(index: index)
                            .fill(Theme().accent.opacity([0.48, 0.72, 1.0][index]))
                            .padding(size * 0.16)
                    }
                }
            }
        }
        .frame(width: size, height: size)
        .shadow(color: .black.opacity(dimmed ? 0.08 : 0.16), radius: 3, y: 1)
        .opacity(dimmed ? 0.62 : 1)
    }
}

private struct VectorLeafShape: Shape {
    let index: Int
    func path(in rect: CGRect) -> Path { MenuBarLogo.path(for: index, in: rect) }
}

private struct BatteryInline: View {
    let level: Int
    let charging: Bool
    @Environment(\.colorScheme) private var scheme
    @Environment(\.accessibilityReduceMotion) private var still

    private var clamped: CGFloat { CGFloat(min(100, max(0, level))) / 100.0 }
    private var fillColor: Color {
        if charging { return scheme == .dark ? Color(red: 0.19, green: 0.82, blue: 0.35) : Color(red: 0.11, green: 0.62, blue: 0.32) }
        if level <= 15 { return scheme == .dark ? Color(red: 1.0, green: 0.27, blue: 0.23) : Color(red: 0.84, green: 0.16, blue: 0.16) }
        return Color.primary.opacity(0.84)
    }

    var body: some View {
        HStack(spacing: 4) {
            Text("\(level)%")
                .font(.system(size: 11.5, weight: .medium))
                .foregroundStyle(.secondary)
                .monospacedDigit()
                .contentTransition(.numericText())
            HStack(spacing: 1) {
                RoundedRectangle(cornerRadius: 2.5, style: .continuous)
                    .strokeBorder(Color.primary.opacity(0.42), lineWidth: 1)
                    .overlay(alignment: .leading) {
                        RoundedRectangle(cornerRadius: 1.5, style: .continuous)
                            .fill(fillColor)
                            .frame(width: max(2, 18 * clamped))
                            .padding(2)
                            .animation(still ? .none : .smooth(duration: 0.35), value: level)
                    }
                    .overlay {
                        if charging {
                            Image(systemName: "bolt.fill")
                                .font(.system(size: 6.5, weight: .bold))
                                .foregroundStyle(scheme == .dark ? .black : .white)
                        }
                    }
                    .frame(width: 22, height: 11)
                Capsule()
                    .fill(Color.primary.opacity(0.42))
                    .frame(width: 1.5, height: 4)
            }
        }
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("Battery \(level) percent\(charging ? ", charging" : "")")
    }
}

private struct GlassCircleToggle: View {
    let icon: String
    let label: String
    let diameter: CGFloat
    let active: Bool
    let activeFill: Color
    let activeIcon: Color
    let spinning: Bool
    let wiggle: Bool
    let action: () -> Void

    @State private var over = false
    @Environment(\.isEnabled) private var enabled
    @Environment(\.colorScheme) private var scheme
    @Environment(\.accessibilityReduceMotion) private var still

    var body: some View {
        Button(action: action) {
            VStack(spacing: 5) {
                glyphDisc
                Text(label)
                    .font(.system(size: 10.5, weight: active ? .semibold : .medium))
                    .foregroundStyle(active ? Color.primary : Color.secondary)
                    .lineLimit(1)
            }
            .contentShape(Rectangle())
        }
        .buttonStyle(DetentButtonStyle())
        .onHover { over = $0 }
        .animation(still ? .none : .smooth(duration: 0.18), value: active)
        .animation(still ? .none : .smooth(duration: 0.14), value: over)
        .accessibilityLabel(label)
        .accessibilityAddTraits(active ? [.isButton, .isSelected] : .isButton)
    }

    @ViewBuilder private var glyphDisc: some View {
        let base = ZStack {
            if spinning {
                ProgressView()
                    .controlSize(.small)
                    .tint(active ? activeIcon : .primary)
            } else {
                Image(systemName: icon)
                    .font(.system(size: diameter * 0.37, weight: .medium))
                    .foregroundStyle(active ? activeIcon : Color.primary.opacity(0.88))
                    .contentTransition(.symbolEffect(.replace))
                    .symbolEffect(.bounce, value: active)
                    .symbolEffect(.wiggle, options: .repeating.speed(1.05), isActive: wiggle && !still)
            }
        }
        .frame(width: diameter, height: diameter)

        if #available(macOS 26, *) {
            let rim = Color.white.opacity(scheme == .dark ? (active ? 0.32 : 0.15) : (active ? 0.52 : 0.72))
            if active {
                // Place tint behind .clear glass so Liquid Glass keeps true color even in a nonactivating panel.
                base
                    .background(activeFill.opacity(0.92), in: Circle())
                    .glassEffect(.clear.interactive(), in: Circle())
                    .overlay(Circle().strokeBorder(rim, lineWidth: 0.6).allowsHitTesting(false))
            } else {
                base
                    .background(Color.primary.opacity(over && enabled ? 0.11 : 0.055), in: Circle())
                    .glassEffect(.clear.interactive(), in: Circle())
                    .overlay(Circle().strokeBorder(rim, lineWidth: 0.5).allowsHitTesting(false))
            }
        } else {
            base.background(active ? activeFill : Color.primary.opacity(over && enabled ? 0.16 : 0.09), in: Circle())
        }
    }
}

private struct GlassCapsuleButtonStyle: ButtonStyle {
    let tint: Color?
    let enabled: Bool

    func makeBody(configuration: Configuration) -> some View {
        Content(configuration: configuration, tint: tint, enabled: enabled)
    }

    private struct Content: View {
        let configuration: Configuration
        let tint: Color?
        let enabled: Bool
        @State private var over = false
        @Environment(\.colorScheme) private var scheme
        @Environment(\.accessibilityReduceMotion) private var still

        var body: some View {
            let content = configuration.label
                .contentShape(Capsule())
                .scaleEffect(still || !enabled ? 1 : configuration.isPressed ? 0.98 : 1)
                .animation(still ? .none : .spring(duration: 0.22, bounce: 0.2), value: configuration.isPressed)
                .onHover { over = $0 }

            if #available(macOS 26, *) {
                let rim = LinearGradient(
                    colors: scheme == .dark
                        ? [.white.opacity(enabled ? 0.36 : 0.12), .white.opacity(0.08)]
                        : [.white.opacity(enabled ? 0.58 : 0.65), .white.opacity(0.18)],
                    startPoint: .top, endPoint: .bottom
                )
                if let tint, enabled {
                    content
                        .background(tint.opacity(0.90), in: Capsule())
                        .overlay { Capsule().fill(Color.white.opacity(configuration.isPressed ? 0.12 : over ? 0.06 : 0)) }
                        .glassEffect(.clear.interactive(), in: Capsule())
                        .overlay(Capsule().strokeBorder(rim, lineWidth: 0.6).allowsHitTesting(false))
                } else {
                    content
                        .background(Color.primary.opacity(scheme == .dark ? 0.08 : 0.06), in: Capsule())
                        .glassEffect(.clear, in: Capsule())
                        .overlay(Capsule().strokeBorder(rim, lineWidth: 0.5).allowsHitTesting(false))
                }
            } else {
                content
                    .background(tint ?? Color.primary.opacity(0.08), in: Capsule())
                    .overlay {
                        Capsule().fill(Color.white.opacity(configuration.isPressed && enabled ? 0.14 : over && enabled ? 0.07 : 0))
                    }
            }
        }
    }
}

private struct MenuRow: View {
    var icon: String? = nil
    let title: String
    var detail: String? = nil
    var shortcut: String? = nil
    var chevron = false
    var chevronAngle: Double = 0
    var enabled = true
    let action: () -> Void

    @State private var over = false

    var body: some View {
        Button(action: action) {
            HStack(spacing: 8) {
                if let icon {
                    Image(systemName: icon)
                        .font(.system(size: 12.5, weight: .medium))
                        .foregroundStyle(enabled ? .secondary : .tertiary)
                        .frame(width: 16)
                }
                Text(title)
                    .font(.system(size: 13))
                    .foregroundStyle(enabled ? Color.primary : Color.secondary.opacity(0.55))
                    .lineLimit(1)
                Spacer(minLength: 6)
                if let detail {
                    Text(detail)
                        .font(.system(size: 11.5))
                        .foregroundStyle(.secondary)
                        .lineLimit(1)
                        .truncationMode(.tail)
                }
                if let shortcut {
                    Text(shortcut)
                        .font(.system(size: 11.5))
                        .foregroundStyle(.tertiary)
                }
                if chevron {
                    Image(systemName: "chevron.right")
                        .font(.system(size: 9.5, weight: .semibold))
                        .foregroundStyle(.tertiary)
                        .rotationEffect(.degrees(chevronAngle))
                }
            }
            .padding(.horizontal, 8)
            .frame(height: 28)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(Color.primary.opacity(over && enabled ? 0.09 : 0),
                        in: RoundedRectangle(cornerRadius: 8, style: .continuous))
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .disabled(!enabled)
        .onHover { over = $0 }
    }
}

private struct ToggleRow: View {
    let title: String
    let tint: Color
    @Binding var isOn: Bool

    var body: some View {
        HStack {
            Text(title)
                .font(.system(size: 13))
                .lineLimit(1)
            Spacer(minLength: 8)
            Toggle(title, isOn: $isOn)
                .labelsHidden()
                .toggleStyle(.switch)
                .controlSize(.mini)
                .tint(tint)
        }
        .padding(.horizontal, 8)
        .frame(height: 28)
    }
}

private struct Hairline: View {
    var body: some View {
        Rectangle()
            .fill(Color.primary.opacity(0.12))
            .frame(height: 0.5)
            .padding(.horizontal, 6)
    }
}

private struct DetentButtonStyle: ButtonStyle {
    func makeBody(configuration: Configuration) -> some View {
        Content(configuration: configuration)
    }

    private struct Content: View {
        let configuration: Configuration
        @Environment(\.isEnabled) private var enabled
        @Environment(\.accessibilityReduceMotion) private var still

        var body: some View {
            configuration.label
                .scaleEffect(still || !enabled ? 1 : configuration.isPressed ? 0.92 : 1)
                .animation(still ? .none : .spring(duration: 0.22, bounce: 0.25), value: configuration.isPressed)
        }
    }
}

private struct GhostIconStyle: ButtonStyle {
    func makeBody(configuration: Configuration) -> some View {
        Content(configuration: configuration)
    }

    private struct Content: View {
        let configuration: Configuration
        @State private var over = false
        @Environment(\.accessibilityReduceMotion) private var still

        var body: some View {
            configuration.label
                .background(Color.primary.opacity(configuration.isPressed ? 0.14 : over ? 0.08 : 0),
                            in: Circle())
                .scaleEffect(still ? 1 : configuration.isPressed ? 0.92 : 1)
                .animation(still ? .none : .smooth(duration: 0.1), value: configuration.isPressed)
                .onHover { over = $0 }
        }
    }
}

// MARK: - Window Opener Bridge

struct WindowOpener: View {
    let model: Model
    @Environment(\.openWindow) private var openWindow

    var body: some View {
        Color.clear
            .frame(width: 0, height: 0)
            .onAppear {
                model.openMainWindow = {
                    openWindow(id: "main")
                }
            }
    }
}
