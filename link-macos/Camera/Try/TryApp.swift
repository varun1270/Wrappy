import AVFoundation
import os
import SwiftUI

/// A small app to try the camera extension alone, before it is part of Wrappy Link.
@main
struct TryApp: App {
    @StateObject private var installer = CameraInstaller(identifier: Bundle.main.bundleIdentifier! + ".camera")
    @StateObject private var preview = Preview()
    @StateObject private var phone = PhoneCamera()

    var body: some Scene {
        Window("Wrappy Camera Test", id: "main") {
            VStack(spacing: 14) {
                PreviewView(session: preview.session).frame(width: 640, height: 360)
                    .clipShape(RoundedRectangle(cornerRadius: 14))
                Text(text).multilineTextAlignment(.center).textSelection(.enabled)
                HStack {
                    Button("Install the camera") { installer.install() }
                    Button("Use the phone") { phone.start() }
                    Button("Show it here") { preview.start() }
                    Button("Remove the camera") { phone.stop(); preview.stop(); installer.remove() }
                }
            }.padding(24)
            .onAppear {
                if CommandLine.arguments.contains("--install") { installer.install() }
                if CommandLine.arguments.contains("--phone") { phone.start() }
                if CommandLine.arguments.contains("--colors") { phone.showColors() }
                if CommandLine.arguments.contains("--show") { preview.start() }
            }
            .onReceive(NotificationCenter.default.publisher(for: NSApplication.willTerminateNotification)) { _ in phone.stop() }
        }.windowResizability(.contentSize)
        .onChange(of: installer.state) { _, state in
            Logger(subsystem: "com.wrappy.link", category: "camera").notice("\(String(describing: state), privacy: .public)")
        }
    }

    private var text: String {
        if let error = preview.error { return error }
        if let state = phone.state { return state }
        return switch installer.state {
        case .idle: "Not asked yet"
        case .asking: "Asking macOS…"
        case .waitingForUser: "Allow it in System Settings, General, Login Items & Extensions, Camera Extensions"
        case .installed: "The camera is installed"
        case .removed: "The camera is removed"
        case .needsRestart: "Restart this Mac to finish"
        case .failed(let error): error
        }
    }
}

final class Preview: ObservableObject {
    let session = AVCaptureSession()
    @Published private(set) var error: String?

    func start() {
        AVCaptureDevice.requestAccess(for: .video) { allowed in
            DispatchQueue.main.async { self.open(allowed) }
        }
    }

    func stop() {
        session.stopRunning()
        session.inputs.forEach(session.removeInput)
    }

    private func open(_ allowed: Bool) {
        guard allowed else { return error = "Allow the camera for this app in System Settings, Privacy & Security" }
        let devices = AVCaptureDevice.DiscoverySession(deviceTypes: [.external], mediaType: .video, position: .unspecified).devices
        guard let device = devices.first(where: { $0.localizedName == "Wrappy Camera" }) else {
            return error = "macOS does not list Wrappy Camera"
        }
        stop()
        do {
            session.addInput(try AVCaptureDeviceInput(device: device))
            error = nil
            DispatchQueue.global().async { self.session.startRunning() }
        } catch {
            self.error = error.localizedDescription
        }
    }
}

struct PreviewView: NSViewRepresentable {
    let session: AVCaptureSession

    func makeNSView(context: Context) -> NSView {
        let view = NSView()
        let layer = AVCaptureVideoPreviewLayer(session: session)
        layer.backgroundColor = .black
        view.layer = layer
        view.wantsLayer = true
        return view
    }

    func updateNSView(_ view: NSView, context: Context) {}
}
