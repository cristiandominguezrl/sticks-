#!/usr/bin/env python3
"""Puts songs into sticks' own storage, where they stay through firmware updates (POST /api/songs,
src/songstore.h). Bakes the song file from the same folder a build bakes from (PARADE_SONGS and
PARADE_SET, tools/parade_bake.py), sends it to each stick, waits for the stick to restart, and reads
back how many songs it has and the file's CRC. Prints counts and CRCs only, never the songs.

  python3 tools/songs_send.py 192.168.4.51 [192.168.4.52 ...]     bake and send
  python3 tools/songs_send.py --file songs.bin 192.168.4.51        send a file baked already
  python3 tools/songs_send.py --clear 192.168.4.51                 no stored songs on the stick
"""
import json
import os
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))


def bake(out):
    r = subprocess.run([sys.executable, os.path.join(HERE, "parade_bake.py"), "--blob", out], capture_output=True, text=True)
    if r.returncode:
        sys.exit("songs_send: the bake failed:\n" + r.stderr)
    return open(out, "rb").read()


def request(method, url, body=None, timeout=60):
    req = urllib.request.Request(url, data=body, method=method, headers={"Content-Type": "application/octet-stream"})
    try:
        with urllib.request.urlopen(req, timeout=timeout) as r:
            return r.status, json.loads(r.read() or b"{}")
    except urllib.error.HTTPError as e:
        try:
            return e.code, json.loads(e.read() or b"{}")
        except ValueError:
            return e.code, {}


def show_of(host, wait_s=60):
    """the stick's show state once it answers again after its restart"""
    time.sleep(3)
    end = time.time() + wait_s
    while time.time() < end:
        try:
            _, sysj = request("GET", f"http://{host}/api/system", timeout=4)
            return sysj.get("show", {})
        except (OSError, ValueError):
            time.sleep(2)
    return None


def main():
    args = sys.argv[1:]
    clear = "--clear" in args
    args = [a for a in args if a != "--clear"]
    data = None
    if "--file" in args:
        i = args.index("--file")
        data = open(args[i + 1], "rb").read()
        del args[i:i + 2]
    if not args:
        sys.exit(__doc__)
    if not clear and data is None:
        with tempfile.TemporaryDirectory() as d:
            data = bake(os.path.join(d, "songs.bin"))
    if data is not None:
        crc = "%08x" % (zlib.crc32(data[32:]) & 0xFFFFFFFF)
        count = int.from_bytes(data[6:8], "little")
        print(f"songs_send: {count} songs, {len(data)} bytes, CRC {crc}")
    bad = 0
    for host in args:
        if clear:
            status, ans = request("DELETE", f"http://{host}/api/songs")
        else:
            status, ans = request("POST", f"http://{host}/api/songs", data)
        if not ans.get("ok"):
            print(f"{host}: refused ({status}, {ans.get('error', '?')})")
            bad += 1
            continue
        show = show_of(host)
        if show is None:
            print(f"{host}: did not come back after its restart")
            bad += 1
            continue
        n = len(show.get("songs", []))
        if clear:
            ok = not show.get("stored")
            print(f"{host}: {'cleared' if ok else 'still has stored songs'}, {n} songs (the firmware's)")
        else:
            ok = show.get("stored") and show.get("crc") == crc and n == count
            print(f"{host}: {'stored' if ok else 'NOT stored'}: {n} songs, CRC {show.get('crc', '-')}" +
                  (f", {show['storeError']}" if show.get("storeError") else ""))
        bad += 0 if ok else 1
    sys.exit(1 if bad else 0)


main()
