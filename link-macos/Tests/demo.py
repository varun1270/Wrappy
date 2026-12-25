"""What the simulated phone contains, to look at the interface (see screens.sh)."""
import base64, functools, math, struct, time, zlib


def png(size, pixel):
    rows = b"".join(b"\0" + bytes(c for x in range(size) for c in pixel(x / size, y / size)) for y in range(size))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    return base64.b64encode(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 2, 0, 0, 0))
                            + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b"")).decode()


@functools.cache
def picture(seed, size=96):
    """A landscape: a sky, a sun and two hills."""
    base = [(math.sin(seed * k) + 1) / 2 for k in (1.3, 2.1, 3.7, 4.9)]

    def pixel(x, y):
        if y > 0.72 + 0.08 * math.sin(x * 5 + seed):
            return [int(40 + 60 * v) for v in base[:3]]
        if y > 0.55 + 0.1 * math.sin(x * 4 + seed * 2):
            return [int(70 + 90 * v) for v in base[1:4]]
        if (x - 0.3 - 0.4 * base[3]) ** 2 + (y - 0.3) ** 2 < 0.012:
            return [255, 236, 190]
        return [int(255 * (0.45 + 0.4 * base[i]) * (0.7 + 0.5 * y)) % 256 for i in range(3)]
    return png(size, pixel)


@functools.cache
def icon(seed):
    top, low = [[int(80 + 170 * (math.sin(seed * k + s) + 1) / 2) for k in (1.1, 2.3, 3.1)] for s in (0, 1)]
    return png(64, lambda x, y: [255] * 3 if (x - .5) ** 2 + (y - .5) ** 2 < .045
               else [int(a + (b - a) * y) for a, b in zip(top, low)])


APPS = ["Calculator", "Calendar", "Camera", "Chat", "Clock", "Contacts", "Files", "Gallery", "Mail", "Maps", "Music",
        "Notes", "Phone", "Photos", "Podcasts", "Recorder", "Settings", "Shop", "Translate", "Weather"]


LENSES = [{"id": "0", "name": "Back", "front": False, "zoom": 8.0, "light": True},
          {"id": "1", "name": "Front", "front": True, "zoom": 4.0, "light": False},
          {"id": "2", "name": "Back, wide", "front": False, "zoom": 2.0, "light": False}]


def scene():
    """What the camera sees."""
    return base64.b64decode(picture(3, 480))


def status(can=True):
    return {"type": "status", "battery": 72, "charging": False, "hotspot": False, "free": 40_890_000_000, "total": 115_180_000_000,
            "folders": True, "pen": True, "camera": True, "can": {k: can or k == "control" for k in ("control", "notifications", "files", "photos", "sound")},
            "media": {"title": "Morning Walk", "artist": "The Quiet Hours", "playing": True}}


def greet(send):
    send(status())
    now = time.time() * 1000
    for index, (app, title, text, actions) in enumerate([
        ("Calendar", "Design review", "Starts in 15 minutes", ["Snooze"]),
        ("Shop", "Your order has shipped", "It should arrive on Monday, before noon.", []),
        ("Mail", "Invoice for December", "Hello, please find the invoice of this month attached.", ["Archive"]),
        ("Chat", "Maya", "Are we still meeting at the station? I can bring the tickets.", ["Reply", "Mark as read"]),
    ]):
        send({"type": "notification", "key": f"n{index}", "package": app, "app": app, "title": title, "text": text,
              "time": now - (4 - index) * 420_000, "old": True,
              "actions": [{"index": i, "title": a, "reply": a == "Reply"} for i, a in enumerate(actions)]})


def answer(message, send):
    if message["type"] == "ping":
        return send(status())
    if message["type"] == "camera":
        return send({"type": "camera-ready"})
    if message["type"] != "request":
        return
    reply = {"type": "answer", "id": message["id"]}
    what = message["what"]
    if what == "apps":
        reply["list"] = [{"name": name, "package": name} for name in APPS]
    elif what == "icon":
        reply["data"] = icon(APPS.index(message["package"]) + 1)
    elif what == "photos":
        reply["list"] = [{"id": i, "name": f"IMG_{i}.jpg", "size": 1} for i in range(24)] if not message.get("offset") else []
    elif what in ("thumbnail", "cover"):
        reply["data"] = picture(message.get("photo", 40) + 1)
    elif what == "files":
        reply["list"] = [{"name": n, "folder": True, "size": 0} for n in ("DCIM", "Documents", "Download", "Music", "Pictures")] \
            + [{"name": n, "folder": False, "size": s} for n, s in (("boarding-pass.pdf", 184_320),
               ("holiday.mp4", 84_500_000), ("notes.txt", 2_048), ("ringtone.mp3", 3_400_000))]
    send(reply)
