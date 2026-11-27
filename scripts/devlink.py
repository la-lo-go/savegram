"""PC side of the SaveGram test link (source/devlink.hpp).

It waits for the app on port 28771, prints the app log, saves each screenshot as a PNG,
and sends to the app each new line of the command file.

Usage: python scripts/devlink.py [dir]   (default dir: build/devlink)
  dir/log.txt    the app log
  dir/in.txt     add commands here, one per line: A, B, UP, "tap 640 360", "shot", ...
  dir/shot-N.png the screenshots, N = 1, 2, 3...
"""
import os
import socket
import struct
import sys
import threading
import time
import zlib

PORT = 28771


def png(path, w, h, rgba):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    rows = b"".join(b"\0" + rgba[y * w * 4:(y + 1) * w * 4] for y in range(h))  # filter 0 on each row
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(rows, 6)) + chunk(b"IEND", b""))


def send_commands(conn, path):
    """Sends each line that is added to path after the start."""
    open(path, "a").close()
    pos = os.path.getsize(path)
    while True:
        with open(path, "rb") as f:
            f.seek(pos)
            data = f.read()
        if data.endswith(b"\n"):
            conn.sendall(data)
            pos += len(data)
        time.sleep(0.2)


def receive(conn, out):
    stream = conn.makefile("rb")
    shots = len([n for n in os.listdir(out) if n.startswith("shot-")])
    with open(os.path.join(out, "log.txt"), "ab") as log:
        for line in stream:
            if line.startswith(b"#SHOT "):
                w, h, size = map(int, line.split()[1:4])
                shots += 1
                path = os.path.join(out, f"shot-{shots}.png")
                png(path, w, h, zlib.decompress(stream.read(size)))
                line = f"[devlink] saved {path}\n".encode()
            sys.stdout.buffer.write(line)  # bytes: the Windows console encoding cannot show all UTF-8
            sys.stdout.flush()
            log.write(line)
            log.flush()


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join("build", "devlink")
    os.makedirs(out, exist_ok=True)
    server = socket.create_server(("", PORT))
    print(f"[devlink] waiting for the app on port {PORT}", flush=True)
    conn, addr = server.accept()
    print(f"[devlink] app connected from {addr[0]}. Commands: {os.path.join(out, 'in.txt')}", flush=True)
    threading.Thread(target=send_commands, args=(conn, os.path.join(out, "in.txt")), daemon=True).start()
    receive(conn, out)
    print("[devlink] the app closed the link", flush=True)


main()
