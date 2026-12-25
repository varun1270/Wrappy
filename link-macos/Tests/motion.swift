// Run by link-macos/screens.sh --motion. No Android device or Bluetooth permission is needed.
import AppKit
import SwiftUI

final class MotionSettings: ObservableObject {
    @Published var follow = true
    @Published var nearby = false
    @Published var showSignal = false
    var signalSize = CGSize.zero
}

struct MotionFixture: View {
    @ObservedObject var presence: PhonePresence
    @ObservedObject var settings: MotionSettings
    let screen: CGImage

    var body: some View {
        HStack {
            TrackedPhone(presence: presence, state: .init(connected: true), screen: screen, open: {})
                .frame(width: 280, height: 410)
        }
        .padding(20)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .overlay {
            if settings.showSignal {
                SignalPanel(presence: presence, followMotion: $settings.follow, trackNearby: $settings.nearby,
                            close: { settings.showSignal = false })
                    .background {
                        GeometryReader { geometry in
                            Color.clear
                                .onChange(of: geometry.size, initial: true) { settings.signalSize = geometry.size }
                                .onDisappear { settings.signalSize = .zero }
                        }
                    }
            }
        }
    }
}

func require(_ condition: @autoclosure () -> Bool, _ message: String) {
    guard condition() else {
        fputs("FAIL: \(message)\n", stderr)
        exit(1)
    }
}

func wait(_ seconds: TimeInterval, until ready: () -> Bool = { false }) {
    let end = Date().addingTimeInterval(seconds)
    while !ready() && Date() < end {
        RunLoop.main.run(until: Date().addingTimeInterval(0.02))
    }
}

func phoneView(in view: NSView) -> Phone3DView? {
    (view as? Phone3DView) ?? view.subviews.lazy.compactMap { phoneView(in: $0) }.first
}

// Distinct bands on the screen let the test measure perspective in the actual GPU frame.
let width = 96, height = 208
var pixels = [UInt8](repeating: 255, count: width * height * 4)
for y in 0..<height {
    for x in 0..<width {
        let index = (y * width + x) * 4
        pixels[index] = (24..<47).contains(y) ? 250 : 22
        pixels[index + 1] = (161..<184).contains(y) ? 250 : 22
        pixels[index + 2] = 22
    }
}
let alpha = CGBitmapInfo(rawValue: CGImageAlphaInfo.premultipliedLast.rawValue)
let color = CGColorSpace(name: CGColorSpace.sRGB)!
let screen = CGImage(width: width, height: height, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: width * 4,
    space: color, bitmapInfo: alpha, provider: CGDataProvider(data: Data(pixels) as CFData)!,
    decode: nil, shouldInterpolate: false, intent: .defaultIntent)!

struct Band {
    var left: Int = .max, right = 0, top: Int = .max, bottom = 0

    mutating func add(_ x: Int, _ y: Int) {
        left = min(left, x)
        right = max(right, x)
        top = min(top, y)
        bottom = max(bottom, y)
    }

    var width: Double { Double(right - left + 1) }
    var centerY: Double { Double(top + bottom) / 2 }
}

func bands(in view: Phone3DView) -> (top: Band, bottom: Band)? {
    guard let content = view.layer?.sublayers?.first?.contents else { return nil }
    let image = content as! CGImage // Phone3DView publishes the GPU frame as a CGImage.
    let width = image.width, height = image.height
    guard let context = CGContext(data: nil, width: width, height: height, bitsPerComponent: 8, bytesPerRow: width * 4,
        space: color, bitmapInfo: alpha.union(.byteOrder32Big).rawValue), let data = context.data else { return nil }
    context.draw(image, in: CGRect(x: 0, y: 0, width: width, height: height))
    let bytes = data.assumingMemoryBound(to: UInt8.self)
    var red = Band(), green = Band()
    for y in stride(from: 0, to: height, by: 2) {
        for x in stride(from: 0, to: width, by: 2) {
            let index = (y * width + x) * 4
            let r = Int(bytes[index]), g = Int(bytes[index + 1]), b = Int(bytes[index + 2])
            if r > 125 && r - max(g, b) > 75 { red.add(x, y) }
            if g > 125 && g - max(r, b) > 75 { green.add(x, y) }
        }
    }
    guard red.left < red.right, green.left < green.right else { return nil }
    return (red, green)
}

let app = NSApplication.shared
app.setActivationPolicy(.accessory)
app.finishLaunching()
require(!NSWorkspace.shared.accessibilityDisplayShouldReduceMotion,
        "The motion test needs Reduce Motion off so the preview can follow the simulated phone")
let presence = PhonePresence()
let settings = MotionSettings()
presence.follow(true)
let window = NSWindow(contentRect: NSRect(x: 30, y: 40, width: 560, height: 490),
                      styleMask: [.titled, .closable], backing: .buffered, defer: false)
let host = NSHostingView(rootView: MotionFixture(presence: presence, settings: settings, screen: screen))
window.contentView = host
window.orderBack(nil)

func sendPitch(_ degrees: Double) {
    let radians = degrees * .pi / 180
    presence.receivePose(["type": "phone-pose", "x": 0.0, "y": cos(radians), "z": sin(radians), "headingRadians": 0.0])
}

sendPitch(0)
wait(3) { phoneView(in: host)?.layer?.sublayers?.first?.contents != nil }
guard let view = phoneView(in: host) else {
    require(false, "The 3D phone did not appear")
    exit(1)
}

func renderedBands(_ description: String, degrees: Double) -> (top: Band, bottom: Band) {
    sendPitch(degrees)
    wait(0.8) // Let the animated model settle and publish its GPU frame.
    guard let frame = bands(in: view) else {
        require(false, "Both screen markers should be visible at \(description)")
        exit(1)
    }
    return frame
}

let upright = renderedBands("upright", degrees: 0)
let flat = renderedBands("screen-up flat", degrees: 90)
let up = renderedBands("tilt up", degrees: -30)
let down = renderedBands("tilt down", degrees: 30)
let flatAgain = renderedBands("flat again", degrees: 90)
let uprightSpacing = abs(upright.top.centerY - upright.bottom.centerY)
let flatSpacing = abs(flat.top.centerY - flat.bottom.centerY)
require(abs(upright.top.width / upright.bottom.width - 1) < 0.04, "The upright frame should have equal perspective")
require(flatSpacing > uprightSpacing * 0.32 && flatSpacing < uprightSpacing * 0.70,
        "The flat screen should be foreshortened and remain visible")
require(up.bottom.width > up.top.width * 1.04, "Up tilt should bring the bottom edge closer")
require(down.top.width > down.bottom.width * 1.04, "Down tilt should bring the top edge closer")
require(abs(abs(flatAgain.top.centerY - flatAgain.bottom.centerY) - flatSpacing) < uprightSpacing * 0.04,
        "Returning to flat should restore the original perspective")
sendPitch(0)
let separation = uprightSpacing - flatSpacing
var animated = false
wait(1.5) {
    if let frame = bands(in: view) {
        let spacing = abs(frame.top.centerY - frame.bottom.centerY)
        animated = spacing > flatSpacing + separation * 0.15 && spacing < uprightSpacing - separation * 0.15
    }
    return animated
}
require(animated, "The renderer should show intermediate poses while moving from flat to upright")
print("PASS: upright, flat, up, down, back to flat, and smooth interpolation in rendered GPU frames")

settings.showSignal = true
wait(2) { settings.signalSize != .zero }
require(settings.signalSize != .zero && window.attachedSheet == nil, "The signal panel should open in the main window")
let panelSize = settings.signalSize
for step in 0..<50 {
    settings.nearby = step.isMultiple(of: 2)
    presence.receiveWiFi(["wifiRssi": step.isMultiple(of: 2) ? -51 : -81])
    presence.sample(step.isMultiple(of: 2) ? -53 : -86, at: Double(step))
    sendPitch(sin(Double(step) * 0.23) * 90)
    wait(0.06)
    require(settings.signalSize == panelSize && window.attachedSheet == nil,
            "The Glass signal panel changed size or presented a sheet during live updates")
}
settings.showSignal = false
wait(2) { settings.signalSize == .zero }
require(settings.signalSize == .zero, "The Glass signal panel did not close")
let resumed = renderedBands("tilt down after closing the panel", degrees: 30)
require(resumed.top.width > resumed.bottom.width * 1.04, "Tracking should resume after closing the signal panel")
print("PASS: the in-window Glass panel stayed stable through 50 live updates, closed normally, and tracking resumed")
