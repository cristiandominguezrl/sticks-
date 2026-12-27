#!/usr/bin/env python3
"""Draws every parade song as the four bike sticks would show it, one PNG a song.

  python3 tools/parade_preview.py            # all songs -> parade/previews/<set>/<id>.png
  python3 tools/parade_preview.py jt2-eyes   # one song

The set of songs is the one a build would take: PARADE_SET=cue (when not set) or composer, see
firmware/parade/README.md. Bakes the songs (tools/parade_bake.py), builds tools/parade_preview.cpp against src/parade.h (the
code the sticks run) and turns its pictures into PNGs. How to read a picture is at the top of
tools/parade_preview.cpp. Needs a C++ compiler; nothing else.
"""
import os, struct, subprocess, sys, tempfile, zlib

FW = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SET = os.environ.get("PARADE_SET", "").strip() or "cue"
OUT = os.path.join(FW, "parade", "previews", SET)


def png(path, w, h, rgb):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    rows = b"".join(b"\x00" + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(rows, 6)) + chunk(b"IEND", b""))


def main():
    os.makedirs(OUT, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.check_call([sys.executable, os.path.join(FW, "tools", "parade_bake.py"), "--set", SET,
                               "--out", os.path.join(tmp, "parade_data.h")], stdout=subprocess.DEVNULL)
        exe = os.path.join(tmp, "preview")
        subprocess.check_call([os.environ.get("CXX", "c++"), "-std=c++11", "-O2", "-I" + tmp, "-I" + os.path.join(FW, "src"),
                               os.path.join(FW, "tools", "parade_preview.cpp"), "-o", exe])
        subprocess.check_call([exe, tmp] + sys.argv[1:2])
        for name in sorted(os.listdir(tmp)):
            if not name.endswith(".ppm"):
                continue
            data = open(os.path.join(tmp, name), "rb").read()
            _, size, _, rest = data.split(b"\n", 3)
            w, h = map(int, size.split())
            png(os.path.join(OUT, name[:-4] + ".png"), w, h, rest)
    print("pictures in", OUT)


main()
