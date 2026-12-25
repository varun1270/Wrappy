import AppKit
import Combine
import Network
import ServiceManagement
import UserNotifications

/// The application: the paired phones, and what they share with this Mac.
final class Model: NSObject, ObservableObject, UNUserNotificationCenterDelegate {
    static let shared = Model()

    @Published private(set) var phones: [Phone] = []
    @Published var selected: String?
    @Published var page = Page.home
    @Published private(set) var pairing: Pairing?
    @Published var message: String? {
        didSet {
            guard message == nil, !messages.isEmpty else { return }
            // once the window has closed the previous one
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.5) { [weak self] in
                guard let self, self.message == nil, !self.messages.isEmpty else { return }
                self.message = self.messages.removeFirst()
            }
        }
    }
    private var messages: [String] = [] // which wait until the one of a phone is closed
    @Published private(set) var found = 0
    @Published private(set) var networkDenied = false
    @Published var shareClipboard = UserDefaults.standard.object(forKey: "clipboard") as? Bool ?? true {
        didSet { UserDefaults.standard.set(shareClipboard, forKey: "clipboard") }
    }
    @Published var showNotifications = UserDefaults.standard.object(forKey: "notifications") as? Bool ?? true {
        didSet { UserDefaults.standard.set(showNotifications, forKey: "notifications") }
    }
    @Published private(set) var openAtLogin = SMAppService.mainApp.status == .enabled
    var openMainWindow: (() -> Void)?

    var identity: MacIdentity?
    private var browser: NWBrowser?
    private var endpoints: [NWEndpoint] = []
    private var timers: [Timer] = []
    private var clipboardCount = NSPasteboard.general.changeCount
    private var categories: [String: UNNotificationCategory] = [:]
    private var manual: NWEndpoint?
    private var observers: [String: AnyCancellable] = [:]
    private var ring: NSSound?
    private let mac = MacStatus()

    static let folder = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        .appendingPathComponent("Wrappy Link")

    var phone: Phone? { phones.first { $0.id == selected } ?? phones.first }
    var name: String { Host.current().localizedName ?? "Mac" }

    func start() {
        do {
            identity = try MacIdentity.load(folder: Self.folder)
        } catch {
            message = error.localizedDescription
            return
        }
        if let data = UserDefaults.standard.data(forKey: "phones"),
           let saved = try? JSONDecoder().decode([Phone.Saved].self, from: data) {
            saved.forEach { add($0) }
        }
        if Bundle.main.bundleIdentifier != nil {
            let center = UNUserNotificationCenter.current()
            center.delegate = self
            center.requestAuthorization(options: [.alert, .sound]) { _, _ in }
        }
        mac.onChange = { [weak self] in
            guard let self else { return }
            self.phones.forEach { $0.send(self.mac.message) }
        }
        mac.onPulse = { [weak self] pulse in
            guard let self else { return }
            self.phones.filter(\.connected).forEach { $0.send(pulse) }
        }
        mac.watch()
        browse()
        if phones.isEmpty { pair() }
        timers = [
            .scheduledTimer(withTimeInterval: 2, repeats: true) { [weak self] _ in self?.tick() },
            .scheduledTimer(withTimeInterval: 15, repeats: true) { [weak self] _ in
                self?.phones.forEach { $0.keepAlive() }
            },
            .scheduledTimer(withTimeInterval: 0.7, repeats: true) { [weak self] _ in self?.checkClipboard() },
        ]
        NSWorkspace.shared.notificationCenter.addObserver(forName: NSWorkspace.didWakeNotification, object: nil,
                                                          queue: .main) { [weak self] _ in
            self?.phones.forEach { $0.keepAlive() }
            self?.browse()
        }
        for (name, on) in [(NSWorkspace.screensDidSleepNotification, false), (NSWorkspace.screensDidWakeNotification, true)] {
            NSWorkspace.shared.notificationCenter.addObserver(forName: name, object: nil, queue: .main) { [weak self] _ in
                self?.phones.forEach { on ? $0.resumeDisplay() : $0.pauseDisplay() }
            }
        }
        // the screen can not be captured while it is locked
        DistributedNotificationCenter.default().addObserver(forName: .init("com.apple.screenIsUnlocked"), object: nil,
                                                            queue: .main) { [weak self] _ in
            self?.phones.forEach { $0.resumeDisplay() }
        }
    }

    private func say(_ text: String) {
        if message == nil {
            message = text
        } else if message != text, !messages.contains(text) {
            messages.append(text)
        }
    }

    // MARK: Network

    private func browse() {
        browser?.cancel()
        let browser = NWBrowser(for: .bonjour(type: "_wrappylink._tcp", domain: nil), using: .tcp)
        browser.browseResultsChangedHandler = { [weak self] results, _ in
            self?.endpoints = results.map(\.endpoint)
            self?.found = results.count
        }
        browser.stateUpdateHandler = { [weak self] state in
            switch state {
            case .ready: self?.networkDenied = false
            case .waiting: self?.networkDenied = true
            case .failed: DispatchQueue.main.asyncAfter(deadline: .now() + 5) { self?.browse() }
            default: break
            }
        }
        browser.start(queue: .main)
        self.browser = browser
    }

    private func tick() {
        mac.setActive(phones.contains(where: \.connected))
        phones.forEach { $0.connect(endpoints) }
        if let pairing {
            if pairing.expired {
                pair() // a new secret
            } else {
                pairing.attempt(endpoints + (manual.map { [$0] } ?? []))
            }
        }
    }

    func pair() {
        guard let identity else { return }
        pairing?.cancel()
        pairing = try? Pairing(identity: identity, name: name) { [weak self] saved in
            guard let self else { return }
            self.pairing = nil
            self.manual = nil
            self.forget(saved.fingerprint)
            self.add(saved)
            self.selected = saved.fingerprint
            self.save()
            self.tick()
        }
    }

    func cancelPairing() {
        pairing?.cancel()
        pairing = nil
        manual = nil
    }

    func tryAddress(_ text: String) {
        manual = parseAddress(text)
        if manual == nil { message = "This is not an address, such as 192.168.1.20" }
    }

    private func save() {
        UserDefaults.standard.set(try? JSONEncoder().encode(phones.map(\.saved)), forKey: "phones")
    }

    func forget(_ id: String) {
        guard let phone = phones.first(where: { $0.id == id }) else { return }
        phones.removeAll { $0.id == id }
        observers[id] = nil
        phone.stopExtending()
        phone.camera.stop()
        phone.forgetHotspot()
        phone.disconnect()
        save()
        if phones.isEmpty, pairing == nil { pair() }
    }

    func add(_ saved: Phone.Saved) {
        guard let identity else { return }
        let phone = Phone(saved, identity: identity, folder: Self.folder)
        phone.onChange = { [weak self, weak phone] in
            guard let self else { return }
            self.save()
            if let phone, phone.connected { phone.send(self.mac.message) }
        }
        phone.onControl = { [weak self] in _ = self?.mac.handle($0) }
        phone.onMessage = { [weak self] in self?.say($0) }
        phone.onNotification = { [weak self, weak phone] notification, old in
            if let phone, !old { self?.show(notification, phone) }
        }
        phone.onNotificationRemoved = { key in
            guard Bundle.main.bundleIdentifier != nil else { return }
            UNUserNotificationCenter.current().removeDeliveredNotifications(withIdentifiers: [key])
        }
        phone.onClipboard = { [weak self] text in
            guard let self else { return }
            NSPasteboard.general.clearContents()
            NSPasteboard.general.setString(text, forType: .string)
            self.clipboardCount = NSPasteboard.general.changeCount // do not send it back
            self.inform("Copied from \(saved.name)", String(text.prefix(100)))
        }
        phone.onLink = { [weak self] url in
            self?.inform("Link from \(saved.name)", url.absoluteString, ["url": url.absoluteString])
        }
        phone.onReceived = { [weak self] file in
            self?.inform("Received from \(saved.name)", file.lastPathComponent, ["file": file.path])
        }
        phone.onRing = { [weak self] in self?.ringMac(saved.name) }
        observers[phone.id] = phone.objectWillChange.sink { [weak self] in self?.objectWillChange.send() }
        phones.append(phone)
    }

    // MARK: Clipboard

    private func checkClipboard() {
        let pasteboard = NSPasteboard.general
        guard pasteboard.changeCount != clipboardCount else { return }
        clipboardCount = pasteboard.changeCount
        guard shareClipboard, phones.contains(where: \.connected) else { return }
        // the password managers mark what must not be shared
        let types = Set(pasteboard.types?.map(\.rawValue) ?? [])
        guard types.isDisjoint(with: ["org.nspasteboard.ConcealedType", "org.nspasteboard.TransientType",
                                      "org.nspasteboard.AutoGeneratedType"]) else { return }
        guard let text = pasteboard.string(forType: .string), !text.isEmpty, text.utf8.count <= 200_000
        else { return }
        phones.forEach { $0.send(["type": "clipboard", "text": text]) }
    }

    // MARK: Find this Mac

    private func ringMac(_ phone: String) {
        guard ring == nil, let sound = NSSound(named: "Sosumi") else { return }
        ring = sound
        sound.loops = true
        sound.play()
        NSApp.activate(ignoringOtherApps: true)
        let alert = NSAlert()
        alert.messageText = "\(phone) is looking for this Mac"
        alert.addButton(withTitle: "Stop")
        let limit = DispatchWorkItem { NSApp.abortModal() }
        DispatchQueue.main.asyncAfter(deadline: .now() + 60, execute: limit)
        alert.runModal()
        limit.cancel()
        sound.stop()
        ring = nil
    }

    // MARK: Notifications

    private func inform(_ title: String, _ text: String, _ info: [String: String] = [:]) {
        guard Bundle.main.bundleIdentifier != nil else { return }
        let content = UNMutableNotificationContent()
        content.title = title
        content.body = text
        content.userInfo = info
        UNUserNotificationCenter.current().add(
            UNNotificationRequest(identifier: UUID().uuidString, content: content, trigger: nil))
    }

    private func show(_ notification: PhoneNotification, _ phone: Phone) {
        guard showNotifications, Bundle.main.bundleIdentifier != nil else { return }
        let content = UNMutableNotificationContent()
        content.title = notification.title.isEmpty ? notification.app : notification.title
        content.subtitle = notification.title.isEmpty ? "" : notification.app
        content.body = notification.text
        content.sound = .default
        content.threadIdentifier = notification.package
        content.userInfo = ["phone": phone.id, "key": notification.id]
        if !notification.actions.isEmpty {
            let id = notification.actions.map { "\($0.id)\($0.reply)\($0.title)" }.joined(separator: "|")
            if categories[id] == nil {
                categories[id] = UNNotificationCategory(identifier: id, actions: notification.actions.map {
                    $0.reply ? UNTextInputNotificationAction(identifier: "\($0.id)", title: $0.title)
                             : UNNotificationAction(identifier: "\($0.id)", title: $0.title)
                }, intentIdentifiers: [])
                UNUserNotificationCenter.current().setNotificationCategories(Set(categories.values))
            }
            content.categoryIdentifier = id
        }
        UNUserNotificationCenter.current().add(
            UNNotificationRequest(identifier: notification.id, content: content, trigger: nil))
    }

    func userNotificationCenter(_ center: UNUserNotificationCenter, willPresent notification: UNNotification,
                                withCompletionHandler done: @escaping (UNNotificationPresentationOptions) -> Void) {
        done([.banner, .sound, .list])
    }

    func userNotificationCenter(_ center: UNUserNotificationCenter, didReceive response: UNNotificationResponse,
                                withCompletionHandler done: @escaping () -> Void) {
        let info = response.notification.request.content.userInfo
        let action = response.actionIdentifier
        let reply = (response as? UNTextInputNotificationResponse)?.userText
        DispatchQueue.main.async {
            if let path = info["file"] as? String {
                NSWorkspace.shared.activateFileViewerSelecting([URL(fileURLWithPath: path)])
            } else if let link = (info["url"] as? String).flatMap({ URL(string: $0) }) {
                NSWorkspace.shared.open(link)
            } else if let id = info["phone"] as? String, let key = info["key"] as? String,
                      let phone = self.phones.first(where: { $0.id == id }) {
                if let index = Int(action) {
                    phone.act(key, index, reply: reply)
                } else if action == UNNotificationDefaultActionIdentifier {
                    self.selected = id
                    self.page = .notifications
                    NSApp.activate(ignoringOtherApps: true)
                }
            }
            done()
        }
    }

    // MARK: Settings

    func setOpenAtLogin(_ on: Bool) {
        do {
            if on { try SMAppService.mainApp.register() } else { try SMAppService.mainApp.unregister() }
        } catch {
            message = error.localizedDescription
        }
        openAtLogin = SMAppService.mainApp.status == .enabled
    }

    func showMainWindow(page: Page? = nil) {
        if let page { self.page = page }
        if let openMainWindow {
            openMainWindow()
        } else if let window = NSApp.windows.first(where: { $0.identifier?.rawValue == "main" || $0.title == "Wrappy Link" }) {
            window.makeKeyAndOrderFront(nil)
        }
        NSApp.activate(ignoringOtherApps: true)
    }

    func chooseFiles(for phone: Phone) {
        let panel = NSOpenPanel()
        panel.allowsMultipleSelection = true
        NSApp.activate(ignoringOtherApps: true)
        if panel.runModal() == .OK { panel.urls.forEach { phone.send(file: $0) } }
    }
}
