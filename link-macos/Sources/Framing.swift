import CoreVideo
import Foundation
import Vision

/// Keep the people in the middle of the picture: a crop of 16:9, which moves smoothly.
/// It is wider than the picture, with black sides, for somebody very near a phone held upright.
///
/// The rectangles are relative to the upright picture, from its bottom left corner, as in Vision.
struct Framing {
    static let whole = CGRect(x: 0, y: 0, width: 1, height: 1)

    /// A person, found several times.
    private struct Person {
        var face: CGRect
        /// How fast it moves, per second.
        var speed = CGVector.zero
        let since: Double
        var seen: Double

        /// Where it will be when the picture gets there, if it really moves.
        func ahead(_ size: CGSize) -> CGRect {
            let fast = hypot(speed.dx * size.width, speed.dy * size.height) / (face.height * size.height)
            let seconds = 0.3 * min(max(fast - 0.4, 0) / 0.6, 1)
            return face.offsetBy(dx: speed.dx * seconds, dy: speed.dy * seconds)
        }
    }

    /// One value which follows another one as a spring, without going past it.
    private struct Spring {
        var value: Double, speed = 0.0

        mutating func follow(_ target: Double, _ seconds: Double, _ strength: Double) {
            let far = value - target, push = (speed + strength * far) * seconds
            let left = exp(-strength * seconds)
            speed = (speed - strength * push) * left
            value = target + (far + push) * left
        }
    }

    private var people: [Person] = []
    private var target = Self.whole, aim = Self.whole
    private var x: Spring?, y = Spring(value: 0), height = Spring(value: 0)
    private var moving = false, strength = 3.5
    private var updated = 0.0

    /// Where a part of this length starts: in the picture, or around all of it if it is longer.
    private static func start(_ middle: Double, _ length: Double) -> Double {
        min(max(middle - length / 2, min(0, 1 - length)), max(0, 1 - length))
    }

    /// The biggest crop of 16:9 of a picture of this size.
    static func widest(_ size: CGSize) -> CGRect {
        let height = min(1, size.width * 9 / 16 / size.height), width = min(1, size.height * 16 / 9 / size.width)
        // the people are more often at the top of a picture held upright
        return CGRect(x: (1 - width) / 2, y: (1 - height) * 0.6, width: width, height: height)
    }

    /// The crop for these faces: the head and the shoulders, with some space above.
    static func crop(_ faces: [CGRect], _ size: CGSize) -> CGRect? {
        guard let first = faces.first else { return nil }
        let widest = widest(size), all = faces.dropFirst().reduce(first) { $0.union($1) }
        let face = faces.map(\.height).max()!, across = faces.map(\.width).max()!
        // heights relative to the picture; the width of the crop follows its height
        let ratio = widest.width / widest.height
        // no more than the real pixels of the camera can show
        let smallest = max(1200 * 9 / 16 / size.height, widest.height / 3)
        func fit(_ around: Double) -> Double {
            min(max(face * around, all.height + face * (around - 1), (all.width + across * 2) / ratio, smallest), widest.height)
        }
        // closer if somebody is near a side, who would not be in the middle otherwise
        let wide = min(fit(4.6), max(fit(2.4), 2.1 * min(all.midX, 1 - all.midX) / ratio))
        // the whole head, even if the wide part of an upright picture is too low for it
        let height = max(wide, min(1, all.height + face * 1.2)), width = height * ratio
        // the hair is above the face which is found: somebody very near needs more space there, but not without the chin
        let above = min(max(height * 0.4, all.height / 2 + face * 0.45), height - all.height / 2 - face * 0.1)
        return CGRect(x: start(all.midX, width), y: start(all.midY + above - height / 2, height), width: width, height: height)
    }

    /// The faces found in the picture at this time, in seconds. If only bodies are found, the size of the faces is a guess.
    mutating func see(_ faces: [CGRect], _ size: CGSize, at time: Double, guessed: Bool = false) {
        // if there are not more faces than people, somebody far from the last place is the same one, who moved fast
        let nobodyNew = faces.count <= people.count
        var left = people.indices.map { $0 }
        for face in faces.sorted(by: { $0.height > $1.height }) {
            func distance(_ index: Int) -> Double {
                let old = people[index].face
                return hypot((old.midX - face.midX) * size.width, (old.midY - face.midY) * size.height) / (max(old.height, face.height) * size.height)
            }
            if let index = left.min(by: { distance($0) < distance($1) }), distance(index) < 1.5 || nobodyNew && abs(log(face.height / people[index].face.height)) < 0.7 {
                left.removeAll { $0 == index }
                guard distance(index) < 1.5 else {
                    (people[index].face, people[index].speed, people[index].seen) = (face, .zero, time)
                    continue
                }
                let old = people[index].face
                func mix(_ a: Double, _ b: Double, _ part: Double) -> Double { a + (b - a) * part }
                // the place at once, the size slowly
                let width = guessed ? old.width : mix(old.width, face.width, 0.25), height = guessed ? old.height : mix(old.height, face.height, 0.25)
                let x = mix(old.midX, face.midX, 0.7), y = mix(old.midY, face.midY, 0.7)
                let seconds = max(time - people[index].seen, 0.05), speed = people[index].speed
                people[index].speed = CGVector(dx: mix(speed.dx, (x - old.midX) / seconds, 0.4), dy: mix(speed.dy, (y - old.midY) / seconds, 0.4))
                people[index].face = CGRect(x: x - width / 2, y: y - height / 2, width: width, height: height)
                people[index].seen = time
            } else {
                people.append(Person(face: face, since: time, seen: time))
            }
        }
        people.removeAll { time - $0.seen > 2 }
        // not somebody who passes, nor those who are far behind
        let first = people.map(\.since).min()
        let known = people.filter { $0.seen - $0.since > 0.8 || $0.since == first }
        let near = known.map(\.face.height).max() ?? 0
        target = Self.crop(known.filter { $0.face.height > near * 0.6 }.map { $0.ahead(size) }, size) ?? Self.widest(size)
    }

    mutating func rect(_ size: CGSize, at time: Double) -> CGRect {
        let widest = Self.widest(size), ratio = widest.width / widest.height
        guard var x else {
            if target == Self.whole { target = widest }
            x = Spring(value: widest.midX)
            aim = target
            (y, height, updated) = (Spring(value: widest.midY), Spring(value: widest.height), time)
            return widest
        }
        let seconds = min(max(time - updated, 0), 0.2)
        updated = time
        // without the shaking of the faces found
        let part = 1 - exp(-seconds / 0.08)
        aim = CGRect(x: aim.minX + (target.minX - aim.minX) * part, y: aim.minY + (target.minY - aim.minY) * part,
                     width: aim.width + (target.width - aim.width) * part, height: aim.height + (target.height - aim.height) * part)
        let far = max(abs(aim.midX - x.value) / aim.width, abs(aim.midY - y.value) / aim.height)
        let zoom = abs(aim.height / height.value - 1), exact = people.isEmpty
        // a small move of the head does not move the picture, but once it moves, it goes to the middle without a stop
        let fast = hypot(x.speed / aim.width, y.speed / aim.height) > 0.04
        moving = moving && fast || (exact ? max(far, zoom) > 0.0005 : moving ? far > 0.01 || zoom > 0.02 : far > 0.06 || zoom > 0.15)
        // slowly for a small move, fast for somebody who would leave the picture; at rest, it still slows down smoothly
        strength += (3.5 + 4.5 * min(far / 0.2, 1) - strength) * min(seconds * 5, 1)
        x.follow(moving ? aim.midX : x.value, seconds, strength)
        y.follow(moving ? aim.midY : y.value, seconds, strength)
        height.follow(moving ? aim.height : height.value, seconds, strength)
        self.x = x
        let shown = min(max(height.value, 0.05), 1), width = shown * ratio
        return CGRect(x: Self.start(x.value, width), y: Self.start(y.value, shown), width: width, height: shown)
    }
}

/// Look for the people beside the video, so that it is never late.
final class FaceFinder {
    private let queue = DispatchQueue(label: "faces", qos: .userInitiated)
    private let lock = NSLock()
    private var busy = false
    private var last = 0.0
    private var framing = Framing()

    func rect(_ image: CVPixelBuffer, _ orientation: CGImagePropertyOrientation, _ size: CGSize, at time: Double) -> CGRect {
        lock.lock()
        defer { lock.unlock() }
        if !busy, time - last > 0.1 {
            (busy, last) = (true, time)
            queue.async {
                let (faces, guessed) = Self.find(image, orientation)
                self.lock.withLock {
                    self.framing.see(faces, size, at: time, guessed: guessed)
                    self.busy = false
                }
            }
        }
        return framing.rect(size, at: time)
    }

    static func find(_ image: CVPixelBuffer, _ orientation: CGImagePropertyOrientation) -> (faces: [CGRect], guessed: Bool) {
        let faces = VNDetectFaceRectanglesRequest(), people = VNDetectHumanRectanglesRequest()
        people.upperBodyOnly = true
        let handler = VNImageRequestHandler(cvPixelBuffer: image, orientation: orientation)
        try? handler.perform([faces])
        let found = (faces.results ?? []).filter { $0.confidence > 0.5 && $0.boundingBox.height > 0.03 }.map(\.boundingBox)
        if !found.isEmpty { return (found, false) }
        // from behind or from the side: the head is about the top third of the body
        try? handler.perform([people])
        return ((people.results ?? []).filter { $0.confidence > 0.6 }.map {
            let box = $0.boundingBox
            return CGRect(x: box.midX - box.width / 5, y: box.maxY - box.height / 3, width: box.width * 0.4, height: box.height / 3)
        }, true)
    }
}
