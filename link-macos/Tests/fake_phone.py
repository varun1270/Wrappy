#!/usr/bin/env python3
"""A phone for the tests: it speaks the protocol of link-android.

Syntax: fake_phone.py <folder> <certificate of the Mac> <secret> <port>
"""
import hashlib, hmac, json, os, socket, ssl, struct, subprocess, sys, threading, time

import demo

folder, mac_cert, secret, port = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4])
key, cert = f"{folder}/phone{port}.key", f"{folder}/phone{port}.pem"
subprocess.run(["openssl", "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:prime256v1", "-nodes",
                "-keyout", key, "-out", cert, "-days", "2", "-subj", "/CN=Wrappy Link"], check=True,
               stderr=subprocess.DEVNULL)


def fingerprint(path):
    return hashlib.sha256(ssl.PEM_cert_to_DER_cert(open(path).read())).hexdigest()


context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
context.minimum_version = ssl.TLSVersion.TLSv1_3
context.load_cert_chain(cert, key)
context.load_verify_locations(mac_cert)  # only this one, as Identity.java
context.verify_mode = ssl.CERT_REQUIRED


def log(*values):
    print(*values, flush=True)


def line(out, value):
    out.write((json.dumps(value) + "\n").encode())
    out.flush()


storage = os.path.realpath(f"{folder}/storage{port}")
os.makedirs(f"{storage}/Download", exist_ok=True)


def resolve(path):
    """As SafeFiles.resolve()."""
    file = os.path.realpath(f"{storage}/{path}")
    if file != storage and not file.startswith(storage + "/"):
        raise OSError("This path is not allowed")
    return file


def free(parent, name):
    base, kind = os.path.splitext(name)
    file, number = f"{parent}/{name}", 2
    while os.path.exists(file):
        file, number = f"{parent}/{base} ({number}){kind}", number + 1
    return file


def browse(message, send):
    """The files, in a folder of this Mac."""
    if message["type"] == "camera":
        return send({"type": "camera-ready"})
    if message["type"] == "hotspot":
        return send({"type": "status", "battery": 72, "hotspot": message["on"], "folders": True,
                     "can": {"control": True, "files": True}})
    if message["type"] != "request":
        return
    reply = {"type": "answer", "id": message["id"]}
    try:
        if message["what"] == "files":
            path = resolve(message["path"])
            reply["list"] = [{"name": n, "folder": os.path.isdir(f"{path}/{n}"), "size": os.path.getsize(f"{path}/{n}")}
                             for n in sorted(os.listdir(path)) if n[0] != "."]
        elif message["what"] == "folder":
            file = free(resolve(message["path"]), message["name"])
            os.makedirs(file)
            reply["path"] = os.path.relpath(file, storage)
        elif message["what"] == "move":
            source, target = resolve(message["path"]), resolve(message["folder"])
            if f"{target}/".startswith(f"{source}/"):
                raise OSError("A folder can not be moved into itself")
            file = free(target, os.path.basename(source))
            os.rename(source, file)
            reply["path"] = os.path.relpath(file, storage)
        else:
            reply["error"] = "Not supported by this phone"
    except OSError as error:
        reply["error"] = str(error)
    send(reply)


def video(out):
    size = 540, 1200
    process = subprocess.Popen(
        ["ffmpeg", "-v", "error", "-re", "-f", "lavfi", "-i", f"testsrc2=size={size[0]}x{size[1]}:rate=30",
         "-c:v", "libx264", "-preset", "ultrafast", "-tune", "zerolatency", "-pix_fmt", "yuv420p", "-g", "30",
         "-bsf:v", "h264_metadata=aud=insert", "-f", "h264", "-"], stdout=subprocess.PIPE)
    out.write(b"Fake phone".ljust(64, b"\0"))
    out.write(struct.pack(">I", 0x68323634) + struct.pack(">III", 1 << 31, *size))
    data, pts, mark = b"", 0, b"\0\0\0\1\x09"
    try:
        while chunk := process.stdout.read1(1 << 16):
            data += chunk
            while (end := data.find(mark, 5)) > 0:
                unit, data = data[:end], data[end:]
                flags = 1 << 61 if b"\0\0\1\x65" in unit else 0
                out.write(struct.pack(">QI", pts | flags, len(unit)) + unit)
                out.flush()
                pts += 33333
    finally:
        process.kill()


def camera(stream, request):
    """A phone held upright: the left of its sensor, in blue, is the top of the picture."""
    size, rotation, count = (1280, 720), 1, 60
    source = ["-f", "lavfi", "-i", f"color=red:s={size[0]}x{size[1]}:r=30,drawbox=w=640:h=720:color=blue:t=fill"]
    if os.environ.get("DEMO"):
        rotation, count = 0, 1 << 30
        with open(f"{folder}/camera.png", "wb") as out:
            out.write(demo.scene())
        source = ["-loop", "1", "-framerate", "30", "-i", f"{folder}/camera.png", "-vf", f"scale={size[0]}:-1,crop={size[0]}:{size[1]}"]
    process = subprocess.Popen(
        ["ffmpeg", "-v", "error", "-re", *source, "-c:v", "libx264", "-preset", "ultrafast", "-tune", "zerolatency",
         "-pix_fmt", "yuv420p", "-g", "30", "-bsf:v", "h264_metadata=aud=insert", "-f", "h264", "-"], stdout=subprocess.PIPE)
    line(stream, {"ready": True, "lens": request.get("lens", "0"), "lenses": demo.LENSES})
    stream.write(struct.pack(">I", 0x68323634) + struct.pack(">III", 1 << 31 | rotation, *size))
    data, sent, mark = b"", 0, b"\0\0\0\1\x09"
    try:
        while sent < count and (chunk := process.stdout.read1(1 << 16)):
            data += chunk
            while (end := data.find(mark, 5)) > 0:
                unit, data = data[:end], data[end:]
                picture = unit.find(b"\0\0\1\x65")
                if picture >= 0:  # as MediaCodec, the parameters are in their own packet
                    stream.write(struct.pack(">QI", 1 << 62, picture) + unit[:picture])
                    unit = unit[picture:]
                stream.write(struct.pack(">QI", sent * 33333 | (1 << 61 if picture >= 0 else 0), len(unit)) + unit)
                stream.flush()
                sent += 1
        log("camera answers", len(stream.read(sent)) == sent)
    finally:
        process.kill()


def microphone(stream):
    """A sound which alternates between two values, 10 ms at a time."""
    line(stream, {"ready": True})
    while True:
        stream.write(struct.pack("<hh", 16384, -8192) * 240)
        stream.flush()
        time.sleep(0.01)


def handle(raw):
    try:
        client = context.wrap_socket(raw, server_side=True)
        stream = client.makefile("rwb")
        request = json.loads(stream.readline())
    except (OSError, ValueError) as error:
        log("rejected", error)
        return
    log("open", json.dumps(request))
    try:
        kind = request["open"]
        if kind == "pair":
            text = f"{fingerprint(cert)}|{fingerprint(mac_cert)}"
            line(stream, {"proof": hmac.new(secret.encode(), text.encode(), hashlib.sha256).hexdigest(),
                          "name": "Fake phone"})
            answer = stream.readline()
            log("pair", answer.decode().strip() or "refused")
            if answer:
                line(stream, {"ok": True})
        elif kind == "main":
            line(stream, {"type": "hello", "name": "Fake phone"})
            line(stream, {"type": "status", "battery": 72, "charging": True, "can": {"control": True, "files": True},
                          "folders": True, "hotspot": False, "camera": True})
            line(stream, {"type": "notification", "key": "k", "app": "Chat", "title": "Hi", "text": "There",
                          "time": 1000, "actions": [{"index": 0, "title": "Reply", "reply": True}]}) if not os.environ.get("DEMO") else None
            line(stream, {"type": "mac-volume", "value": 0.25})
            line(stream, {"type": "display-ready"})  # not asked by the Mac
            line(stream, {"type": "url", "url": "file:///etc/passwd"})
            line(stream, {"type": "offer", "id": 7, "name": "../../evil.txt"})
            if os.environ.get("DEMO"):
                demo.greet(lambda value: line(stream, value))
            while message := stream.readline():
                log("main", message.decode().strip())
                if os.environ.get("DEMO"):
                    demo.answer(json.loads(message), lambda value: line(stream, value))
                else:
                    browse(json.loads(message), lambda value: line(stream, value))
        elif kind == "get":
            name = {"name": "../../evil.txt"}
            if request.get("id") == 7:
                line(stream, {**name, "size": -1})
                for block in (b"abc", b"def", b""):
                    stream.write(struct.pack(">I", len(block)) + block)
            elif os.path.isfile(resolve(request["path"])):
                data = open(resolve(request["path"]), "rb").read()
                line(stream, {"name": os.path.basename(request["path"]), "size": len(data)})
                stream.write(data)
            else:
                line(stream, {**name, "size": 10})
                stream.write(b"only")  # interrupted
            stream.flush()
        elif kind == "put" and "folder" in request:
            try:
                target = resolve(request["folder"])
                if not os.path.isdir(target):
                    raise OSError("This folder does not exist anymore")
            except OSError as error:
                return line(stream, {"error": str(error)})
            line(stream, {"ready": True})
            if request["name"] == "cut.bin":
                return stream.read(request["size"] // 2)  # interrupted
            data = stream.read(request["size"])
            file = free(target, request["name"])
            with open(file, "wb") as out:
                out.write(data)
            line(stream, {"ok": True, "path": os.path.relpath(file, storage)})
        elif kind == "put":
            left, digest = request["size"], hashlib.sha256()
            while left:
                data = stream.read1(min(left, 1 << 16))
                digest.update(data)
                left -= len(data)
            log("put", digest.hexdigest())
            line(stream, {"ok": True})
        elif kind == "video":
            video(stream)
        elif kind == "camera":
            camera(stream, request)
        elif kind == "microphone":
            microphone(stream)
        elif kind == "audio":
            stream.write(struct.pack(">I", 0))
            stream.flush()
            stream.read()
        elif kind == "control":
            while data := stream.read1(1 << 12):
                log("control", data.hex())
    except OSError:
        pass
    finally:
        client.close()


server = socket.create_server(("127.0.0.1", port))
log("ready", fingerprint(cert))
while True:
    threading.Thread(target=handle, args=(server.accept()[0],), daemon=True).start()
