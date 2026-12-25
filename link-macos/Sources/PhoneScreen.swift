import SwiftUI

/// The glass leaves on porcelain, behind what the phone shows.
private struct Wallpaper: View {
    let size: CGSize

    var body: some View {
        ZStack(alignment: .bottomLeading) {
            LinearGradient(colors: [Color(red: 0.97, green: 0.98, blue: 1), Color(red: 0.84, green: 0.90, blue: 1),
                                    Color(red: 0.55, green: 0.72, blue: 1)], startPoint: .top, endPoint: .bottom)
            // from the bottom left corner, up to below the clock
            StillLeaves(size: size.height * 0.66, angles: [-30, -9, 13])
                .offset(x: -size.height * 0.15, y: size.height * 0.13)
        }
        .frame(width: size.width, height: size.height, alignment: .bottomLeading).clipped()
    }

    /// As it is, and seen through frosted glass. It is slow to draw, and only depends on the model of the phone.
    struct Pictures {
        let size: CGSize
        let clear, frosted: CGImage?
    }
    @MainActor private static var last: Pictures?

    @MainActor static func pictures(_ size: CGSize) -> Pictures {
        if let last, last.size == size { return last }
        func picture(_ content: some View) -> CGImage? {
            let renderer = ImageRenderer(content: content)
            renderer.scale = 3
            return renderer.cgImage
        }
        let clear = picture(Wallpaper(size: size))
        let new = Pictures(size: size, clear: clear, frosted: clear.flatMap {
            picture(Image(decorative: $0, scale: 3).blur(radius: 9, opaque: true).saturation(1.15).clipped())
        })
        last = new
        return new
    }
}

/// What is common to everything the phone shows: the wallpaper, the bar of the top and the one of the gestures.
private struct Lock<Content: View>: View {
    let size: CGSize
    var name = ""
    var frosted = false
    var phone: Phone?
    @ViewBuilder let content: Content

    /// The middle of the hole of the camera, and how far from the sides the round corners are over.
    private var bar: (middle: CGFloat, side: CGFloat) {
        switch PhoneLook.shared.choice.model {
        case "iphone-17-pro": (15.5, 17)
        case "pixel-10-pro": (15.5, 15)
        default: (11.5, 12)
        }
    }

    var body: some View {
        let wallpaper = Wallpaper.pictures(size)
        ZStack(alignment: .top) {
            if let picture = frosted ? wallpaper.frosted : wallpaper.clear {
                Image(decorative: picture, scale: 3)
            }
            if frosted { Color.white.opacity(0.5) }
            VStack(spacing: 0) {
                content
            }.padding(.horizontal, 9).padding(.top, bar.middle * 2 + 6).padding(.bottom, 17)
            status.frame(height: bar.middle * 2)
            Capsule().fill(frosted ? Theme.ink : .white).frame(width: 62, height: 3)
                .frame(maxHeight: .infinity, alignment: .bottom).padding(.bottom, 6)
        }
        .foregroundStyle(Theme.ink).frame(width: size.width, height: size.height).clipped()
        .coordinateSpace(.named("phone"))
    }

    private var status: some View {
        HStack(spacing: 0) {
            ViewThatFits(in: .horizontal) {
                Text(name).lineLimit(1).fixedSize()
                Image(systemName: "lock.fill")
            }.frame(maxWidth: .infinity, alignment: .leading)
            Color.clear.frame(width: size.width * 0.34) // for the camera
            HStack(spacing: 4) {
                if let phone, phone.connected {
                    Image(systemName: "wifi", variableValue: phone.wifiRssi.map { WiFiReading(rssi: $0).symbolValue })
                        .font(.system(size: 9.5, weight: .bold))
                }
                if let phone, phone.connected, let level = phone.battery { Battery(level: level, charging: phone.charging) }
            }.frame(maxWidth: .infinity, alignment: .trailing)
        }.font(.system(size: 9.5, weight: .semibold)).padding(.horizontal, bar.side)
    }
}

/// The level is written in the battery, as on the recent phones.
private struct Battery: View {
    let level: Int
    let charging: Bool

    var body: some View {
        HStack(spacing: 1) {
            HStack(spacing: 0.5) {
                if charging { Image(systemName: "bolt.fill").font(.system(size: 6.5, weight: .bold)) }
                Text("\(level)").font(.system(size: 9, weight: .bold)).monospacedDigit()
            }
            .foregroundStyle(.white).frame(width: charging ? 27 : 22, height: 12)
            .background(alignment: .leading) {
                GeometryReader { area in
                    (level <= 15 && !charging ? Theme.bad : Theme.ink).frame(width: area.size.width * CGFloat(level) / 100)
                }
            }
            .background(Theme.ink.opacity(0.62)).clipShape(RoundedRectangle(cornerRadius: 4, style: .continuous))
            Capsule().fill(Theme.ink.opacity(0.62)).frame(width: 1.5, height: 5)
        }
    }
}

private extension View {
    /// Frosted glass. The real one of glass() needs a window, which a picture does not have.
    func frost<S: InsettableShape>(_ shape: S, size: CGSize, white: Double = 0.58) -> some View {
        background {
            GeometryReader { area in
                let place = area.frame(in: .named("phone"))
                if let picture = Wallpaper.pictures(size).frosted {
                    Image(decorative: picture, scale: 3).offset(x: -place.minX, y: -place.minY)
                }
            }.overlay(.white.opacity(white)).overlay(Gloss.shine).clipShape(shape)
                .shadow(color: Color(red: 0.02, green: 0.10, blue: 0.45).opacity(0.28), radius: 7, y: 4)
        }.overlay(shape.strokeBorder(Gloss.edge, lineWidth: 1))
    }
}

/// What the phone shows to scan the code, for the page of the pairing.
struct ScanScreen: View {
    let code: NSImage

    static func picture(_ code: NSImage) -> CGImage? {
        let renderer = ImageRenderer(content: ScanScreen(code: code))
        renderer.scale = 3
        return renderer.cgImage
    }

    var body: some View {
        let size = PhoneLook.shared.screen
        Lock(size: size, frosted: true) {
            Spacer(minLength: 0)
            Image(nsImage: code).interpolation(.none).resizable().frame(width: 112, height: 112).padding(9)
                .background(.white, in: RoundedRectangle(cornerRadius: 13, style: .continuous))
                .padding(15).overlay(Finder().stroke(Theme().accent, style: StrokeStyle(lineWidth: 4.5, lineCap: .round)))
            Text("Point at the code\non your Mac").font(.system(size: 15, weight: .bold)).multilineTextAlignment(.center)
                .padding(.top, 24)
            Spacer(minLength: 0)
        }
    }

    /// The four corners around what is scanned.
    private struct Finder: Shape {
        func path(in rect: CGRect) -> Path {
            var path = Path()
            let radius: CGFloat = 22, arm: CGFloat = 34
            for (x, y) in [(0.0, 0.0), (1, 0), (1, 1), (0, 1)] {
                let corner = CGPoint(x: rect.minX + x * rect.width, y: rect.minY + y * rect.height)
                let dx: CGFloat = x == 0 ? 1 : -1, dy: CGFloat = y == 0 ? 1 : -1
                path.move(to: CGPoint(x: corner.x, y: corner.y + dy * arm))
                path.addArc(tangent1End: corner, tangent2End: CGPoint(x: corner.x + dx * arm, y: corner.y), radius: radius)
                path.addLine(to: CGPoint(x: corner.x + dx * arm, y: corner.y))
            }
            return path
        }
    }
}

/// The screen of the model, drawn as a picture.
struct PhoneScreen: View {
    @ObservedObject var phone: Phone
    let transfer: TransferState?
    let size: CGSize
    var now = Date()

    var body: some View {
        Lock(size: size, name: phone.connected ? phone.saved.name : "", frosted: !phone.connected, phone: phone) {
            if phone.connected {
                clock
                Spacer(minLength: 6)
                middle
                shortcuts.padding(.top, 12)
            } else {
                Spacer(minLength: 0)
                symbol("wifi", 30).frame(width: 76, height: 76).background(Theme().accent, in: Circle())
                    .overlay(Circle().strokeBorder(Gloss.edge, lineWidth: 1.5))
                    .shadow(color: Theme().accent.opacity(0.35), radius: 10, y: 6)
                Text("Looking for\nyour phone").font(.system(size: 17, weight: .bold)).multilineTextAlignment(.center)
                    .padding(.top, 18)
                Text("Use the same Wi-Fi").font(.system(size: 11.5, weight: .medium)).foregroundStyle(Theme.dim).padding(.top, 5)
                Spacer(minLength: 0)
            }
        }
    }

    /// In the blue glass of the leaves. The sizes follow the width of the screen, and the long names of days are reduced.
    private var clock: some View {
        let unit = size.width / 194
        let deep = Color(red: 0.02, green: 0.09, blue: 0.46)
        let blue = LinearGradient(colors: [deep, Theme().accent, Color(red: 0.13, green: 0.40, blue: 0.98)],
                                  startPoint: .top, endPoint: .bottom)
        return VStack(spacing: -1 * unit) {
            HStack(spacing: 6 * unit) {
                Text(now, format: .dateTime.weekday(.wide)).font(.system(size: 11.5 * unit, weight: .bold))
                    .foregroundStyle(.white).padding(.horizontal, 9 * unit).frame(height: 20 * unit)
                    .background(Gloss.shine, in: Capsule()).background(Theme().accent, in: Capsule())
                    .overlay(Capsule().strokeBorder(Gloss.edge.opacity(0.7)))
                    .shadow(color: Theme().accent.opacity(0.3), radius: 4, y: 2)
                Text(now, format: .dateTime.day().month(.wide)).font(.system(size: 13 * unit, weight: .bold))
                    .foregroundStyle(deep)
            }
            Text(now, format: .dateTime.hour(.defaultDigits(amPM: .omitted)).minute())
                .font(.system(size: 62 * unit, weight: .bold, design: .rounded)).tracking(-1.5 * unit)
                .foregroundStyle(blue)
                .shadow(color: .white.opacity(0.9), radius: 0.4, y: 0.8) // the light on the lower edge
                .shadow(color: deep.opacity(0.22), radius: 4, y: 3)
        }.lineLimit(1).minimumScaleFactor(0.6).padding(.top, 6)
    }

    private var title: String { phone.media["title"] as? String ?? "" }
    /// How many notifications there is room for.
    private var shown: Int {
        phone.mirroring || phone.waitingForConsent || phone.ringing ? 0 : transfer == nil && title.isEmpty ? 3 : 2
    }

    /// What happens now, or else what has been received.
    @ViewBuilder private var middle: some View {
        if phone.mirroring {
            notice("macwindow", "Shown in its own window")
        } else if phone.waitingForConsent {
            notice("hand.tap.fill", "Unlock the phone\nand accept")
        } else if phone.ringing {
            notice("bell.fill", "Ringing")
        } else {
            VStack(spacing: 6) {
                if let transfer { sending(transfer) } else if !title.isEmpty { music }
                ForEach(phone.notifications.prefix(shown)) { card($0, lines: shown == 3 && phone.notifications.count < 3 ? 2 : 1) }
            }
        }
    }

    /// As on the lock screen of a phone: the flashlight and the camera.
    private var shortcuts: some View {
        HStack {
            shortcut(phone.torch ? "flashlight.on.fill" : "flashlight.off.fill", on: phone.torch)
            Spacer()
            if shown > 0, phone.notifications.count > shown {
                Text("\(phone.notifications.count - shown) more").font(.system(size: 10.5, weight: .bold)).padding(.horizontal, 11).frame(height: 24)
                    .frost(Capsule(), size: size)
            }
            Spacer()
            shortcut("camera.fill", on: false)
        }.padding(.horizontal, 7)
    }

    private func shortcut(_ icon: String, on: Bool) -> some View {
        Image(systemName: icon).font(.system(size: 15, weight: .semibold)).foregroundStyle(on ? Theme().accent : Theme.ink)
            .frame(width: 36, height: 36).frost(Circle(), size: size, white: on ? 1 : 0.58)
    }

    private func symbol(_ name: String, _ size: CGFloat) -> some View {
        Image(systemName: name).font(.system(size: size, weight: .semibold)).foregroundStyle(.white)
    }

    private func panel(_ content: some View) -> some View {
        content.frame(maxWidth: .infinity).frost(RoundedRectangle(cornerRadius: 19, style: .continuous), size: size)
    }

    private func notice(_ icon: String, _ text: String) -> some View {
        panel(VStack(spacing: 10) {
            symbol(icon, 19).frame(width: 44, height: 44).background(Theme().accent, in: Circle())
                .overlay(Circle().strokeBorder(Gloss.edge))
            Text(text).font(.system(size: 13, weight: .bold)).multilineTextAlignment(.center)
                .fixedSize(horizontal: false, vertical: true)
        }.padding(14))
    }

    private func sending(_ transfer: TransferState) -> some View {
        panel(VStack(alignment: .leading, spacing: 9) {
            HStack(spacing: 8) {
                symbol(transfer.sending ? "arrow.down" : "arrow.up", 13).frame(width: 30, height: 30)
                    .background(Theme().accent, in: Circle())
                VStack(alignment: .leading, spacing: 1) {
                    Text(transfer.sending ? "From your Mac" : "To your Mac")
                        .font(.system(size: 10, weight: .medium)).foregroundStyle(Theme.dim)
                    Text(transfer.name).font(.system(size: 11.5, weight: .bold)).truncationMode(.middle)
                }.lineLimit(1)
                Spacer(minLength: 0)
            }
            HStack(spacing: 8) {
                GeometryReader { area in
                    Capsule().fill(Theme.ink.opacity(0.16))
                    Capsule().fill(Theme().accent).frame(width: max(6, area.size.width * min(1, transfer.progress)))
                }.frame(height: 6)
                Text("\(Int(transfer.progress * 100))%").font(.system(size: 12.5, weight: .bold)).monospacedDigit()
            }
        }.padding(11))
    }

    private var music: some View {
        panel(VStack(spacing: 8) {
            row(cached(phone, "cover", title), "music.note", title, phone.media["artist"] as? String ?? "", side: 38)
            HStack(spacing: 26) {
                Image(systemName: "backward.fill")
                Image(systemName: phone.media["playing"] as? Bool ?? false ? "pause.fill" : "play.fill").font(.system(size: 19))
                Image(systemName: "forward.fill")
            }.font(.system(size: 13)).frame(height: 18)
        }.padding(9))
    }

    private func card(_ notification: PhoneNotification, lines: Int) -> some View {
        panel(row(cached(phone, "icon", notification.package), "bell.fill",
                  notification.title.isEmpty ? notification.app : notification.title, notification.text, side: 27, lines: lines).padding(8))
    }

    private func row(_ image: NSImage?, _ icon: String, _ title: String, _ text: String, side: CGFloat, lines: Int = 1) -> some View {
        HStack(spacing: 7) {
            Group {
                if let image { Image(nsImage: image).resizable().scaledToFill() } else {
                    symbol(icon, side * 0.45).frame(maxWidth: .infinity, maxHeight: .infinity).background(Theme().accent)
                }
            }.frame(width: side, height: side).clipShape(RoundedRectangle(cornerRadius: side * 0.27, style: .continuous))
            VStack(alignment: .leading, spacing: 1) {
                Text(title).font(.system(size: 11.5, weight: .bold)).tracking(-0.15).lineLimit(1)
                if !text.isEmpty {
                    Text(text).font(.system(size: 10.5, weight: .medium)).tracking(-0.1).foregroundStyle(Theme.dim)
                        .lineLimit(lines).fixedSize(horizontal: false, vertical: true)
                }
            }
            Spacer(minLength: 0)
        }
    }
}
