#!/usr/bin/env python3
"""Sends a stick's desk channels by Art-Net or sACN, as a lighting desk would, in the Standard
mode's order (docs/interface.md, "Lighting desks"). For trying desk mode without a desk.

  send_test_dmx.py 192.168.8.101                     rainbow, full and red, Art-Net universe 1, address 1
  send_test_dmx.py 192.168.8.101 --address 17 --channels 255 255 0 0 255 255 0 0 0 0 128
  send_test_dmx.py 192.168.8.101 --sacn --universe 2 --seconds 30
  send_test_dmx.py 192.168.8.101 --walk              steps the effect channel through every effect

Sends 30 packets a second until --seconds have passed (10 by default), then stops. A stick in
Auto goes back to the app's scene 10 s later (at once with --sacn, whose last packet says the
stream has ended); a stick in Desk mode holds the last look.
"""
import argparse
import socket
import time
import uuid

EFFECTS = 33                                    # numbered 1 to 33 on the effect channel


def artnet(universe, values, seq):
    port = universe - 1                         # Art-Net counts universes from 0
    head = b"Art-Net\x00" + bytes([0x00, 0x50, 0, 14, seq, 0, port & 0xFF, (port >> 8) & 0x7F, len(values) >> 8, len(values) & 0xFF])
    return head + bytes(values)


def sacn(universe, values, seq, cid, end=False):
    n = 126 + len(values)
    p = bytearray(n)
    p[0:2] = b"\x00\x10"
    p[4:16] = b"ASC-E1.17\x00\x00\x00"
    p[16:18] = (0x7000 | (n - 16)).to_bytes(2, "big")
    p[18:22] = (4).to_bytes(4, "big")
    p[22:38] = cid
    p[38:40] = (0x7000 | (n - 38)).to_bytes(2, "big")
    p[40:44] = (2).to_bytes(4, "big")
    p[44:44 + 14] = b"send_test_dmx\x00"
    p[108] = 100
    p[111] = seq
    p[112] = 0x40 if end else 0
    p[113:115] = universe.to_bytes(2, "big")
    p[115:117] = (0x7000 | (n - 115)).to_bytes(2, "big")
    p[117] = 0x02
    p[118] = 0xA1
    p[121:123] = (1).to_bytes(2, "big")
    p[123:125] = (len(values) + 1).to_bytes(2, "big")
    p[126:] = bytes(values)
    return bytes(p)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("stick", help="the stick's address on the Wi-Fi")
    a.add_argument("--universe", type=int, default=1)
    a.add_argument("--address", type=int, default=1, help="the stick's first channel")
    a.add_argument("--channels", type=int, nargs="+", default=[255, 255, 255, 255, 0, 0, 0, 0, 0, 1, 128],
                   help="up to 13 values: dimmer (2), red (2), green (2), blue (2), strobe, effect, rate, then palette and clock")
    a.add_argument("--sacn", action="store_true", help="sACN instead of Art-Net")
    a.add_argument("--seconds", type=float, default=10)
    a.add_argument("--walk", action="store_true", help="a new effect on channel 5 every two seconds")
    o = a.parse_args()

    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    port = 5568 if o.sacn else 6454
    cid = uuid.uuid4().bytes
    ten = (o.channels + [0] * 13)[:13]
    start = time.monotonic()
    seq = 0
    while time.monotonic() - start < o.seconds:
        if o.walk:
            ten[9] = 1 + int((time.monotonic() - start) / 2) % EFFECTS
        values = [0] * 512
        values[o.address - 1:o.address - 1 + 13] = ten
        values = values[:512]
        seq = (seq + 1) & 0xFF
        s.sendto(sacn(o.universe, values, seq, cid) if o.sacn else artnet(o.universe, values, seq), (o.stick, port))
        time.sleep(1 / 30)
    if o.sacn:
        s.sendto(sacn(o.universe, [0] * 512, (seq + 1) & 0xFF, cid, end=True), (o.stick, port))


if __name__ == "__main__":
    main()
