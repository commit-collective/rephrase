"""A stand-in for the stems' service, for the emulator checks: `stems_stub.py PORT TOKEN`, until its input closes.

It splits a take of four beats into its beats instead of its instruments: DRUMS holds beat 1, BASS beat 2, VOCALS
beat 3 and OTHER beat 4. So the beats MAIN plays tell which stems are on. It prints a line for each take it is sent to split
ahead ("ahead"), to forget ("forget"), and to split now ("split", or "kept" when it had been sent ahead). Standard
library only.
"""

import hashlib
import os
import socketserver
import struct
import sys
import threading
import time

NAMES = ("drums", "bass", "vocals", "other")
STEP = 0.6  # seconds a stem takes, so that a check sees the take being split


def split(file):
    """The four stems of a WAV file, each the file with the other beats silent. A beat starts a little early, as its
    click may."""
    start = file.index(b"data") + 8
    size = struct.unpack_from("<I", file, start - 4)[0]
    align = struct.unpack_from("<H", file, 32)[0]
    frames = size // align
    early = frames // 40
    for k in range(4):
        out = bytearray(file)
        for quarter in range(4):
            if quarter == k:
                continue
            a, b = quarter * frames // 4 - early, (quarter + 1) * frames // 4 - early
            for x, y in ((max(a, 0), b), (a + frames, frames) if a < 0 else (0, 0)):
                out[start + x * align:start + y * align] = bytes((y - x) * align)
        yield bytes(out)


def text(kind, value):
    data = value.encode("utf-8")
    return kind + struct.pack(">H", len(data)) + data


class Handler(socketserver.StreamRequestHandler):
    def words(self):
        return self.rfile.read(struct.unpack(">H", self.rfile.read(2))[0]).decode("utf-8")

    def handle(self):
        head = self.rfile.read(6)
        if head not in (b"DJST\x01\x04", b"DJST\x02\x04", b"DJST\x02\x00"):
            return
        token, name = self.words(), self.words()
        file = self.rfile.read(struct.unpack(">I", self.rfile.read(4))[0])
        if token != sys.argv[2]:
            self.wfile.write(text(b"E", "wrong token"))
            return
        key = hashlib.sha256(file).hexdigest()
        if head[4] == 2:
            print("ahead" if head[5] else "forget", flush=True)
            if head[5]:
                self.server.kept.add(key)
                self.wfile.write(text(b"K", key))
            else:
                self.server.kept.discard(name)
            self.wfile.write(b"D")
            return
        print("kept" if key in self.server.kept else "split", flush=True)
        self.server.kept.discard(key)
        for k, (name, stem) in enumerate(zip(NAMES, split(file))):
            self.wfile.write(text(b"P", "separating %d%%" % (25 * k)))
            time.sleep(STEP)
            self.wfile.write(text(b"S", name) + struct.pack(">I", len(stem)) + stem)
        self.wfile.write(b"D")


class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True
    kept = set()  # the takes split ahead


if __name__ == "__main__":
    server = Server(("127.0.0.1", int(sys.argv[1])), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    print("ready", flush=True)
    sys.stdin.read()
    os._exit(0)
