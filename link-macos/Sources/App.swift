import SwiftUI

@main
struct WrappyLinkApp: App {
    @NSApplicationDelegateAdaptor(Delegate.self) private var delegate
    @ObservedObject private var model = Model.shared

    var body: some Scene {
        Window("Wrappy Link", id: "main") {
            MainView(model: model)
                .background(WindowOpener(model: model))
        }
        .windowStyle(.hiddenTitleBar)
        .defaultSize(width: 1060, height: 700)
    }
}

final class Delegate: NSObject, NSApplicationDelegate {
    private var statusBar: StatusBarController?

    func applicationDidFinishLaunching(_ notification: Notification) {
        if let identifier = Bundle.main.bundleIdentifier,
           let existing = NSRunningApplication.runningApplications(withBundleIdentifier: identifier)
               .first(where: { $0.processIdentifier != ProcessInfo.processInfo.processIdentifier && !$0.isTerminated }) {
            existing.activate()
            NSApp.terminate(nil)
            return
        }
        Model.shared.start()
        statusBar = StatusBarController(model: Model.shared)
    }

    func applicationShouldHandleReopen(_ sender: NSApplication, hasVisibleWindows flag: Bool) -> Bool {
        if !flag { Model.shared.showMainWindow() }
        return true
    }

    // it stays in the menu bar, for the notifications and the clipboard
    func applicationShouldTerminateAfterLastWindowClosed(_ application: NSApplication) -> Bool { false }

    func applicationWillTerminate(_ notification: Notification) {
        Model.shared.phones.forEach { $0.disconnect() }
    }
}
