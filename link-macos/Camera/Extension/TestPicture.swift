import CoreGraphics
import CoreText
import CoreVideo
import Foundation

/// What the camera shows without a phone: the colours of Wrappy, and a bar which moves so that a
/// frozen picture is noticed.
final class TestPicture {
    static let width = 1920, height = 1080
    static let rate: Int32 = 30

    private let pool: CVPixelBufferPool
    private let space = CGColorSpace(name: CGColorSpace.sRGB)!

    init?() {
        let attributes: [CFString: Any] = [
            kCVPixelBufferPixelFormatTypeKey: kCVPixelFormatType_32BGRA,
            kCVPixelBufferWidthKey: Self.width,
            kCVPixelBufferHeightKey: Self.height,
            // the frames go to other processes
            kCVPixelBufferIOSurfacePropertiesKey: [:] as CFDictionary,
        ]
        var pool: CVPixelBufferPool?
        CVPixelBufferPoolCreate(nil, nil, attributes as CFDictionary, &pool)
        guard let pool else { return nil }
        self.pool = pool
    }

    func frame(_ number: Int) -> CVPixelBuffer? {
        var buffer: CVPixelBuffer?
        CVPixelBufferPoolCreatePixelBuffer(nil, pool, &buffer)
        guard let buffer else { return nil }
        CVPixelBufferLockBaseAddress(buffer, [])
        defer { CVPixelBufferUnlockBaseAddress(buffer, []) }
        guard let context = CGContext(
            data: CVPixelBufferGetBaseAddress(buffer), width: Self.width, height: Self.height, bitsPerComponent: 8,
            bytesPerRow: CVPixelBufferGetBytesPerRow(buffer), space: space,
            bitmapInfo: CGImageAlphaInfo.premultipliedFirst.rawValue | CGBitmapInfo.byteOrder32Little.rawValue)
        else { return nil }
        let width = CGFloat(Self.width), height = CGFloat(Self.height)
        context.setFillColor(color(0.95, 0.97, 1))
        context.fill(CGRect(x: 0, y: 0, width: width, height: height))
        let step = CGFloat(number % (Int(Self.rate) * 4)) / CGFloat(Self.rate * 4)
        context.setFillColor(color(0.16, 0.45, 0.95))
        context.fill(CGRect(x: step * (width + 240) - 240, y: 0, width: 240, height: 60))
        write("Wrappy Camera", size: 120, y: height / 2, context)
        write("Test picture · \(number)", size: 48, y: height / 2 - 110, context)
        return buffer
    }

    private func color(_ red: CGFloat, _ green: CGFloat, _ blue: CGFloat) -> CGColor {
        CGColor(colorSpace: space, components: [red, green, blue, 1])!
    }

    private func write(_ text: String, size: CGFloat, y: CGFloat, _ context: CGContext) {
        let font = CTFontCreateUIFontForLanguage(.system, size, nil) ?? CTFontCreateWithName("Helvetica" as CFString, size, nil)
        let line = CTLineCreateWithAttributedString(NSAttributedString(string: text, attributes: [
            .init(kCTFontAttributeName as String): font,
            .init(kCTForegroundColorAttributeName as String): color(0.05, 0.10, 0.22),
        ]))
        context.textPosition = CGPoint(x: (CGFloat(Self.width) - CTLineGetTypographicBounds(line, nil, nil, nil)) / 2, y: y)
        CTLineDraw(line, context)
    }
}
