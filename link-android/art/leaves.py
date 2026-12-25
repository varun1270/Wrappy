# The glass leaves of the logo: python3 leaves.py <folder> [2]   (needs numpy, the one of Blender has it)
#
# With 2, only the leaves, twice as large: for the Mac, where they are seen from close, so their edges are smoother.
# Then: cwebp -lossless leaf_0.png -o link-macos/Resources/leaf_0.webp
#
# Each leaf has the shape of LeavesView.leaf(), a round rim and a slightly curved face. It is lit by a large window
# at the top left and by a narrow one at the right. Its shadow is in the same picture.
import functools
import struct
import sys
import zlib

import numpy as np

TIMES = int(sys.argv[2]) if len(sys.argv) > 2 else 1
SIZE = 1260 * TIMES
UNIT = 980 * TIMES  # pixels for 1; the tip is at TIP
TIP = (126 * TIMES, 1134 * TIMES)
ANGLES = (-17, -1, 14)
# each pixel is the average of these places around it: the lines of the rim are thinner than a pixel
PLACES = [(x, y) for x in (-0.8, 0, 0.8) for y in (-0.8, 0, 0.8)] if TIMES > 1 else [(0, 0)]


def bezier(*p):
    t = np.linspace(0, 1, 70 * TIMES)[:, None]
    p = [np.array(q, float) for q in p]
    return ((1 - t) ** 3 * p[0] + 3 * (1 - t) ** 2 * t * p[1] + 3 * (1 - t) * t ** 2 * p[2] + t ** 3 * p[3])[:-1]


def outline():
    if TIMES > 1:
        # the same shape, but it bends as much on both sides of the point at the top left, which was a corner
        return np.concatenate([bezier((0, 0), (-0.02, 0.40), (0.0162, 0.8259), (0.22, 0.90)),
                               bezier((0.22, 0.90), (0.404, 0.967), (0.76, 0.76), (0.97, 1.02)),
                               bezier((0.97, 1.02), (1.03, 0.42), (0.52, 0.10), (0, 0))])
    return np.concatenate([bezier((0, 0), (-0.02, 0.40), (0.06, 0.84), (0.22, 0.90)),
                           bezier((0.22, 0.90), (0.44, 0.98), (0.76, 0.76), (0.97, 1.02)),
                           bezier((0.97, 1.02), (1.03, 0.42), (0.52, 0.10), (0, 0))])


def distance(x, y):
    """To the outline, positive inside."""
    points = outline()
    best = np.full(x.shape, 9.0)
    inside = np.zeros(x.shape, bool)
    for a, b in zip(points, np.roll(points, -1, 0)):
        d = b - a
        t = np.clip(((x - a[0]) * d[0] + (y - a[1]) * d[1]) / (d @ d), 0, 1)
        best = np.minimum(best, np.hypot(x - a[0] - t * d[0], y - a[1] - t * d[1]))
        if a[1] != b[1]:
            inside ^= ((a[1] > y) != (b[1] > y)) & (x < (b[0] - a[0]) * (y - a[1]) / (b[1] - a[1]) + a[0])
    return np.where(inside, best, -best)


def smooth(low, high, x):
    t = np.clip((x - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


def mix(a, b, t):
    return a + (b - a) * t[..., None]


def blur(a, radius):
    for _ in range(3):
        for axis in (0, 1):
            pad = [(0, 0), (0, 0)]
            pad[axis] = (radius + 1, radius)
            c = np.cumsum(np.pad(a, pad), axis)
            n = 2 * radius + 1
            a = (np.take(c, range(n, c.shape[axis]), axis) - np.take(c, range(0, c.shape[axis] - n), axis)) / n
    return a


@functools.lru_cache(maxsize=1)
def grid(place):
    px, py = np.meshgrid(np.arange(SIZE) + 0.5 + place[0], np.arange(SIZE) + 0.5 + place[1])
    x, y = (px - TIP[0]) / UNIT, (TIP[1] - py) / UNIT
    return x, y, distance(x, y)


def leaf(index, place):
    x, y, d = grid(place)
    cover = np.clip(d * UNIT / TIMES + 0.5, 0, 1)
    along = (x + y) / 2  # from the tip of the bottom to the one of the top
    across = (x - y) / 1.414

    # the height of the face, then the one of the rim
    height = 0.10 * np.sin(4.2 * along + 0.4 + 0.5 * index) - 0.42 * (across + 0.05) ** 2 + 0.16 * across * along
    rim = np.clip(d / 0.026, 0, 1)
    if TIMES > 1:
        # the slope of the rim is computed, because measured across the outline it makes a dotted line
        round_ = 1 - np.clip(d / 0.026, 0.03, 1)
        slope = 0.023 / 0.026 * round_ / np.sqrt(1 - round_ ** 2)
        (gy, gx), (dy, dx) = np.gradient(height, 1 / UNIT), np.gradient(d, 1 / UNIT)
        gy, gx = gy + slope * dy, gx + slope * dx
    else:
        height = height + 0.023 * np.sqrt(np.clip(1 - (1 - rim) ** 2, 0, 1))
        gy, gx = np.gradient(height, 1 / UNIT)
    normal = np.stack([-gx, gy, np.ones_like(gx)], -1)
    normal /= np.linalg.norm(normal, axis=-1, keepdims=True)
    # what is reflected, seen from the front
    rx, ry = 2 * normal[..., 2] * normal[..., 0], 2 * normal[..., 2] * normal[..., 1]
    window = smooth(0.10, 0.22, ry + 0.45 * rx) * smooth(0.62, 0.44, ry + 0.45 * rx)
    strip = smooth(0.62, 0.72, rx) * smooth(0.98, 0.86, rx)
    fresnel = (1 - normal[..., 2]) ** 1.5

    deep, blue, pale = (np.array(c, float) for c in ((0.010, 0.12, 0.74), (0.09, 0.34, 0.98), (0.56, 0.76, 1.0)))
    color = mix(mix(np.broadcast_to(deep, x.shape + (3,)), blue, smooth(0.0, 0.52, along)), pale,
                smooth(0.46, 1.04, along))
    # light gathers inside, opposite to the window
    gather = np.exp(-((d - 0.055) / 0.035) ** 2) * smooth(-0.15, 0.5, across)
    color = mix(color, np.array((0.50, 0.78, 1.0)), 0.55 * gather)
    # the rim shows the other side
    turned = 1 - rim
    lit = np.clip(-0.6 * normal[..., 0] + 0.8 * normal[..., 1], -1, 1)
    color = mix(color, np.array((0.02, 0.10, 0.62)), 0.55 * turned * smooth(0.1, -0.7, lit))
    white = np.clip(0.30 * window * (0.35 + 0.65 * smooth(0.1, 0.8, along)) + 0.7 * strip * turned
                    + 1.0 * turned ** 1.2 * smooth(0.15, 0.85, lit) + 0.35 * fresnel, 0, 1)
    color = mix(color, np.array((1.0, 1.0, 1.0)), white)
    alpha = 0.93 - 0.40 * smooth(0.15, 1.0, along)
    alpha = np.maximum(alpha, 0.92 * turned ** 0.8)
    alpha = np.maximum(alpha, white) * cover

    shadow = np.roll(np.roll(cover, 40 * TIMES, 0), 14 * TIMES, 1) * (0.45 - 0.2 * np.clip(along, 0, 1))
    shadow = blur(shadow, 18 * TIMES) * 0.75
    shade = np.array((0.03, 0.10, 0.45))
    out = alpha + shadow * (1 - alpha)
    return np.concatenate([color * alpha[..., None] + shade * (shadow * (1 - alpha))[..., None], out[..., None]], -1)


def render():
    images = [0, 0, 0]
    for place in PLACES:
        images = [image + leaf(i, place) / len(PLACES) for i, image in enumerate(images)]
    for image in images:
        image[..., :3] /= np.maximum(image[..., 3:], 1e-4)
    return images


def write(path, pixels):
    data = (np.clip(pixels, 0, 1) * 255 + 0.5).astype(np.uint8)
    h, w, n = data.shape
    raw = np.concatenate([np.zeros((h, 1), np.uint8), data.reshape(h, -1)], 1).tobytes()

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    with open(path, "wb") as file:
        file.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6 if n == 4 else 2, 0, 0, 0))
                   + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def turned(image, degrees, w, h, tip, scale):
    """Rotated clockwise around its tip."""
    a = np.radians(degrees)
    px, py = np.meshgrid(np.arange(w) - tip[0], np.arange(h) - tip[1])
    x = (np.cos(a) * px + np.sin(a) * py) / scale + TIP[0]
    y = (-np.sin(a) * px + np.cos(a) * py) / scale + TIP[1]
    ix, iy = np.clip(x.astype(int), 0, SIZE - 2), np.clip(y.astype(int), 0, SIZE - 2)
    fx, fy = (x - ix)[..., None], (y - iy)[..., None]
    out = ((1 - fy) * ((1 - fx) * image[iy, ix] + fx * image[iy, ix + 1])
           + fy * ((1 - fx) * image[iy + 1, ix] + fx * image[iy + 1, ix + 1]))
    return out * ((x > 0) & (y > 0) & (x < SIZE - 1) & (y < SIZE - 1))[..., None]


folder = sys.argv[1]
leaves = render()
for i, image in enumerate(leaves):
    write(f"{folder}/leaf_{i}.png", image)
if TIMES > 1:
    sys.exit()
x, y = np.meshgrid(np.arange(SIZE) + 0.5, np.arange(SIZE) + 0.5)
white = np.ones((SIZE, SIZE, 4))
white[..., 3] = np.clip(distance((x - TIP[0]) / UNIT, (TIP[1] - y) / UNIT) * UNIT + 0.5, 0, 1)
write(f"{folder}/mask.png", white)
views = []
for angles in ((-6, 0, 6), ANGLES, (-24, 2, 28)):
    back = np.linspace(np.array((0.99, 0.992, 1.0)), np.array((0.87, 0.90, 0.97)), 800)[:, None].repeat(720, 1)
    for image, angle in zip(leaves, angles):
        top = turned(image, angle, 720, 800, (110, 690), 0.57)
        back = back * (1 - top[..., 3:]) + top[..., :3] * top[..., 3:]
    views.append(back)
write(f"{folder}/view.png", np.concatenate(views, 1))

# the mark beside the name, larger rims are not needed there
mark = np.zeros((800, 800, 4))
for image, angle in zip(leaves, (-12, 3, 18)):
    top = turned(image, angle, 800, 800, (62, 720), 0.60)
    a = top[..., 3:] + mark[..., 3:] * (1 - top[..., 3:])
    mark[..., :3] = (top[..., :3] * top[..., 3:] + mark[..., :3] * mark[..., 3:] * (1 - top[..., 3:])) / np.maximum(a, 1e-4)
    mark[..., 3:] = a
write(f"{folder}/mark.png", mark)
