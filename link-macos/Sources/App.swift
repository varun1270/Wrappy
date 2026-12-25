import SwiftUI

@main
struct WrappyLinkApp: App {
    @NSApplicationDelegateAdaptor(Delegate.self) private var delegate
    @ObservedObject private var model = Model.shared

    var body: some Scene {
        Window("Wrappy Link", id: "main") { MainView(model: model) }
            .windowStyle(.hiddenTitleBar)
            .defaultSize(width: 1060, height: 700)
        MenuBarExtra("Wrappy Link", systemImage: "link") { MenuView(model: model) }
    }
}

final class Delegate: NSObject, NSApplicationDelegate {
    func applicationDidFinishLaunching(_ notification: Notification) {
        if let identifier = Bundle.main.bundleIdentifier,
           let existing = NSRunningApplication.runningApplications(withBundleIdentifier: identifier)
               .first(where: { $0.processIdentifier != ProcessInfo.processInfo.processIdentifier && !$0.isTerminated }) {
            existing.activate()
            NSApp.terminate(nil)
            return
        }
        Model.shared.start()
    }

    // it stays in the menu bar, for the notifications and the clipboard
    func applicationShouldTerminateAfterLastWindowClosed(_ application: NSApplication) -> Bool { false }

    func applicationWillTerminate(_ notification: Notification) {
        Model.shared.phones.forEach { $0.disconnect() }
    }
}
