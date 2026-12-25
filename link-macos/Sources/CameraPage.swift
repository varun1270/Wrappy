import CoreVideo
import SwiftUI

/// The phone as a webcam: its picture, and what can be changed during a call.
struct CameraView: View {
    @ObservedObject var phone: Phone
    @ObservedObject var camera: PhoneCamera
    @State private var hasMicrophone = MicrophoneOutput.isInstalled
    @State private var installing = false
    @Environment(\.theme) private var theme

    private var lens: Lens? { camera.lenses.first { $0.id == camera.lens } }

    var body: some View {
        if phone.hasCamera {
            ScrollView {
                VStack(alignment: .leading, spacing: 26) {
                    preview
                    if !camera.installed || camera.settings.microphone && !hasMicrophone { install }
                    picture
                    sound
                }.padding(.horizontal, 28).padding(.top, 20).padding(.bottom, 28)
            }
            .onAppear(perform: refresh)
            // back from the settings of macOS
            .onReceive(NotificationCenter.default.publisher(for: NSApplication.didBecomeActiveNotification)) { _ in refresh() }
            .animation(.smooth(duration: 0.3), value: camera.state)
        } else {
            Empty(icon: "web.camera", title: "Update the phone", text: "Install the latest Wrappy Link on it to use its camera.")
        }
    }

    private func refresh() {
        hasMicrophone = MicrophoneOutput.isInstalled
        camera.check()
    }

    // MARK: Picture

    private var preview: some View {
        let shape = RoundedRectangle(cornerRadius: 20, style: .continuous)
        return ZStack {
            switch camera.state {
            case .off:
                about("Use this phone as a webcam", "It is listed as Wrappy Camera in FaceTime, Zoom, Meet and other apps.",
                      ("Use it as a webcam", camera.start))
            case .asking:
                about("Look at the phone", "If it shows a notification of Wrappy Link, tap it.", ("Cancel", camera.stop))
            case .waiting(let reason):
                about("Trying again", reason, ("Stop", camera.stop))
            case .ready, .starting, .live:
                PhonePicture(camera: camera).background(.black)
                if case .live = camera.state {} else { ProgressView().controlSize(.large).tint(.white) }
            }
        }
        .frame(maxWidth: .infinity).aspectRatio(16 / 9, contentMode: .fit).clipShape(shape)
        .overlay(alignment: .bottom) { bar }
        .group().frame(maxHeight: 320).frame(maxWidth: .infinity)
    }

    private func about(_ title: String, _ text: String, _ action: (String, () -> Void)) -> some View {
        Empty(icon: "web.camera", title: title, text: text, action: action)
    }

    @ViewBuilder private var bar: some View {
        if case .live(let usb) = camera.state {
            HStack {
                Label(usb ? "USB" : "Wi-Fi", systemImage: usb ? "cable.connector" : "wifi")
                    .font(.system(size: 12.5, weight: .semibold)).padding(.horizontal, 12).frame(height: 30)
                    .glass(Capsule(), white: 0.7)
                if camera.listening {
                    Label("Microphone", systemImage: "mic.fill")
                        .font(.system(size: 12.5, weight: .semibold)).padding(.horizontal, 12).frame(height: 30)
                        .glass(Capsule(), white: 0.7)
                }
                Spacer()
                Button(action: camera.stop) {
                    Label("Stop", systemImage: "stop.fill").font(.system(size: 12.5, weight: .semibold))
                        .padding(.horizontal, 12).frame(height: 30)
                }.buttonStyle(Pressable(radius: 15)).glass(Capsule(), white: 0.7)
            }.padding(12)
        }
    }

    private var picture: some View {
        section("Picture") {
            if camera.lenses.count > 1 {
                row("Lens", "Those which the phone gives to the apps") {
                    Picker("Lens", selection: Binding(get: { camera.lens }, set: { camera.settings.lens = $0 })) {
                        ForEach(camera.lenses) { Text($0.name).tag($0.id) }
                    }.labelsHidden().fixedSize()
                }
            }
            if let lens, lens.zoom > 1 {
                row("Zoom", String(format: "%.1f times", min(camera.settings.zoom, lens.zoom))) {
                    Slider(value: $camera.settings.zoom, in: 1...lens.zoom) { Text("Zoom") }.labelsHidden().frame(width: 220)
                }
            }
            row("Brightness", "When the light is behind you, for example") {
                HStack(spacing: 8) {
                    if camera.settings.exposure != 0 { SmallButton("Reset") { camera.settings.exposure = 0 } }
                    Slider(value: $camera.settings.exposure, in: -1...1) { Text("Brightness") }.labelsHidden().frame(width: 220)
                }
            }
            if lens?.light == true {
                toggle("Light", "The flashlight of the phone", Binding(get: { phone.torch }, set: {
                    phone.torch = $0
                    phone.send(["type": "torch", "on": $0])
                }))
            }
            toggle("Keep me in the middle", "The picture follows the faces, best with the phone held sideways", $camera.settings.framed)
            toggle("Mirror", "The others also see it turned over", $camera.settings.mirrored)
        }
    }

    private var sound: some View {
        section("Sound") {
            toggle("Use its microphone", "It is listed as Wrappy Microphone in the apps", $camera.settings.microphone)
        }
    }

    // MARK: On this Mac

    private var install: some View {
        section("Add it to this Mac") {
            if !camera.installed {
                row("Wrappy Camera", "Then allow it in System Settings, General, Login Items & Extensions") {
                    SmallButton("Add the webcam") { add(CameraInstall.addCamera) }.disabled(installing || !CameraInstall.hasCamera)
                }
            }
            if camera.settings.microphone && !hasMicrophone {
                row("Wrappy Microphone", "macOS asks for your password. The sound of the Mac stops for a second") {
                    SmallButton("Add the microphone") { add(CameraInstall.addMicrophone) }
                        .disabled(installing || !CameraInstall.hasMicrophone)
                }
            }
        }
    }

    private func add(_ action: (@escaping (String?) -> Void) -> Void) {
        installing = true
        action { error in
            installing = false
            if let error { phone.onMessage(error) }
            // macOS needs a moment to list it
            DispatchQueue.main.asyncAfter(deadline: .now() + 2, execute: refresh)
        }
    }
}

/// The picture which the apps receive. The camera of the phone is on while it is visible.
private struct PhonePicture: NSViewRepresentable {
    let camera: PhoneCamera

    func makeNSView(context: Context) -> PictureView { PictureView(camera) }
    func updateNSView(_ view: PictureView, context: Context) {}
    static func dismantleNSView(_ view: PictureView, coordinator: ()) { view.stop() }
}

private final class PictureView: NSView {
    private let camera: PhoneCamera
    private var shown: [CVPixelBuffer] = [] // not used again while macOS may still draw them
    private var observer: NSObjectProtocol?

    init(_ camera: PhoneCamera) {
        self.camera = camera
        super.init(frame: .zero)
        wantsLayer = true
        layer?.contentsGravity = .resizeAspect
        setAccessibilityElement(true)
        setAccessibilityRole(.image)
        setAccessibilityLabel("The picture of the webcam")
        camera.onPicture = { [weak self] picture in
            guard let self else { return }
            self.layer?.contents = CVPixelBufferGetIOSurface(picture)?.takeUnretainedValue()
            self.shown = self.shown.suffix(2) + [picture]
        }
    }

    required init?(coder: NSCoder) { nil }

    override func viewDidMoveToWindow() {
        observer.map(NotificationCenter.default.removeObserver)
        observer = window.map {
            NotificationCenter.default.addObserver(forName: NSWindow.didChangeOcclusionStateNotification, object: $0,
                                                   queue: .main) { [weak self] _ in self?.update() }
        }
        update()
    }

    private func update() {
        let visible = window?.occlusionState.contains(.visible) == true
        // not while SwiftUI draws the page
        DispatchQueue.main.async { [camera, weak self] in if self?.window != nil || !visible { camera.watching = visible } }
    }

    func stop() {
        observer.map(NotificationCenter.default.removeObserver)
        observer = nil
        camera.onPicture = nil
        DispatchQueue.main.async { [camera] in camera.watching = false }
    }
}
