import CoreGraphics
import CoreVideo
import Foundation
import ImageIO

/// What the camera shows without a phone: the logo, without any text, since the apps show it mirrored to the user.
enum IdlePicture {
    static let width = 1920, height = 1080

    static func create() -> CVPixelBuffer? {
        // the frames go to other processes
        let attributes = [kCVPixelBufferIOSurfacePropertiesKey: [:] as CFDictionary] as CFDictionary
        var buffer: CVPixelBuffer?
        CVPixelBufferCreate(nil, width, height, kCVPixelFormatType_32BGRA, attributes, &buffer)
        guard let buffer, let space = CGColorSpace(name: CGColorSpace.sRGB) else { return nil }
        CVPixelBufferLockBaseAddress(buffer, [])
        defer { CVPixelBufferUnlockBaseAddress(buffer, []) }
        guard let context = CGContext(
            data: CVPixelBufferGetBaseAddress(buffer), width: width, height: height, bitsPerComponent: 8,
            bytesPerRow: CVPixelBufferGetBytesPerRow(buffer), space: space,
            bitmapInfo: CGImageAlphaInfo.premultipliedFirst.rawValue | CGBitmapInfo.byteOrder32Little.rawValue)
        else { return nil }
        context.setFillColor(CGColor(colorSpace: space, components: [0.95, 0.97, 1, 1])!)
        context.fill(CGRect(x: 0, y: 0, width: width, height: height))
        if let file = Bundle.main.url(forResource: "wrappy", withExtension: "png"),
           let source = CGImageSourceCreateWithURL(file as CFURL, nil),
           let logo = CGImageSourceCreateImageAtIndex(source, 0, nil) {
            context.interpolationQuality = .high
            context.draw(logo, in: CGRect(x: (width - 360) / 2, y: (height - 360) / 2, width: 360, height: 360))
        }
        return buffer
    }
}
