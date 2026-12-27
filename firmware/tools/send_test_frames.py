#!/usr/bin/env python3
"""Sends live frames to one stick, for trying the frame stream without the desktop tool.

A warm band of light climbs from the floor end to the top and starts again, over a dim blue
background. The last packet carries the last-frame flag, so the stick goes back to its scene at
once. Packet format: docs/interface.md, "Live frames". Standard library only.

    python3 tools/send_test_frames.py 192.168.1.50
    python3 tools/send_test_frames.py 192.168.1.50 --leds 403 --fps 50 --seconds 10

Prints how evenly the frames went out. It does not hear anything back: read GET /api/system
("stream") on the stick to see what arrived.
"""
import argparse
import socket
import struct
import time

PORT = 4878


def frame(seq, n, t, flags=0):
    head = struct.pack(">4sHBBH", b"SKF1", seq & 0xFFFF, flags, 0, n)
    body = bytearray(n * 3)
    pos = (t * 0.5) % 1.3 - 0.15            # the band's middle, 0 = floor end, a lap every 2.6 s
    for i in range(n):
        x = (i + 0.5) / n
        d = abs(x - pos) / 0.08
        w = max(0.0, 1 - d)
        w = w * w
        r = int(255 * w * 1.0 + 0.5)
        g = int(255 * w * 0.55 + 0.5)
        b = int(255 * w * 0.12 + 0.5) + 6
        body[i * 3:i * 3 + 3] = bytes((min(r, 255), min(g, 255), min(b, 255)))
    return head + bytes(body)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("ip", help="the stick's address")
    ap.add_argument("--leds", type=int, default=389, help="pixels per frame (default 389)")
    ap.add_argument("--fps", type=float, default=50, help="frames a second (default 50)")
    ap.add_argument("--seconds", type=float, default=10, help="how long to send (default 10)")
    ap.add_argument("--start", type=int, default=0, help="first sequence number (default 0)")
    ap.add_argument("--port", type=int, default=PORT, help=argparse.SUPPRESS)
    a = ap.parse_args()
    if not 0 <= a.leds <= 487:
        ap.error("--leds must be 0..487: one frame must fit in one Wi-Fi packet (1472 bytes)")

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    period = 1.0 / a.fps
    total = max(1, int(round(a.seconds * a.fps)))
    start = time.perf_counter()
    sent, late, gaps, last = 0, 0, [], None
    seq = a.start
    for k in range(total):
        due = start + k * period
        while True:
            left = due - time.perf_counter()
            if left <= 0:
                break
            time.sleep(min(left, 0.002) if left > 0.003 else 0)
        now = time.perf_counter()
        if now - due > period / 2:
            late += 1
        sock.sendto(frame(seq, a.leds, now - start), (a.ip, a.port))
        if last is not None:
            gaps.append(now - last)
        last = now
        sent += 1
        seq = (seq + 1) & 0xFFFF
    sock.sendto(frame(seq, 0, 0, flags=1), (a.ip, a.port))   # the last frame: back to the scene
    took = time.perf_counter() - start
    size = 10 + a.leds * 3
    print(f"sent {sent} frames of {a.leds} pixels ({size} bytes) to {a.ip}:{a.port} in {took:.2f} s, then the last-frame flag (sequence {seq})")
    if gaps:
        gaps.sort()
        ms = lambda v: f"{v * 1000:.2f}"
        print(f"time between frames: mean {ms(sum(gaps) / len(gaps))} ms, min {ms(gaps[0])}, "
              f"95% under {ms(gaps[int(len(gaps) * 0.95) - 1 if len(gaps) > 1 else 0])}, max {ms(gaps[-1])}; "
              f"{late} frames more than half a frame late")


if __name__ == "__main__":
    main()
