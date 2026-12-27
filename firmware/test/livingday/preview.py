#!/usr/bin/env python3
"""Before and after pictures of Living Day, simulated on a computer.

Runs two builds of frames.cpp (the effect before and after a change) and draws what each would send
a stick: still pictures of every scene at a few times of day, and a side-by-side video. The same
display mapping is used for both, so they can be compared: an LED's byte is shown as light on the
screen (byte / 255 to the power 1 / 2.2), with a little glow along the stick. These are what the
firmware's drawing code sends the strip, not camera footage of a stick.

  preview.py <frames before> <frames after> <out dir> [--video]
"""
import os
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image, ImageDraw, ImageFont

BEFORE, AFTER, OUT = sys.argv[1], sys.argv[2], sys.argv[3]
VIDEO = "--video" in sys.argv
os.makedirs(OUT, exist_ok=True)

FONT = "/System/Library/Fonts/Helvetica.ttc"
def font(size):
    try:
        return ImageFont.truetype(FONT, size)
    except OSError:
        return ImageFont.load_default()

# (label, brightness) for each build: the Day look as it was (45 %) and as it should now be set
DAY_BEFORE, DAY_AFTER = 0.45, 0.80
SCENES = [("Bands", 90), ("Pools", 270), ("Comet", 385), ("Ribbon", 630)]   # effect seconds into the cycle
TIMES = [("10:00", 600), ("18:00", 1080), ("21:45", 1305)]


def frames(exe, stick, bri, wall, start, secs):
    with tempfile.NamedTemporaryFile(suffix=".bin", delete=False) as f:
        path = f.name
    out = subprocess.run([exe, stick, str(bri), str(wall), str(start), str(secs), path], check=True,
                         capture_output=True, text=True).stdout.split()
    n, count = int(out[0]), int(out[1])
    data = np.fromfile(path, dtype=np.uint8).reshape(count, n, 3)
    os.unlink(path)
    return data


def stick_image(px, height, width=26):
    """One frame (n x 3 bytes, bottom LED first) as a stick picture, top LED at the top."""
    light = (px[::-1].astype(np.float32) / 255.0)
    # a little glow along the stick, as the diffuser spreads each LED
    k = np.exp(-0.5 * (np.arange(-4, 5) / 1.6) ** 2)
    k /= k.sum()
    light = np.stack([np.convolve(light[:, c], k, mode="same") for c in range(3)], axis=1)
    disp = np.power(np.clip(light, 0, 1), 1 / 2.2)
    col = (disp * 255).astype(np.uint8)
    img = Image.fromarray(np.repeat(col[:, None, :], width, axis=1), "RGB")
    img = img.resize((width, height), Image.BILINEAR)
    # rounded ends, like the stick's caps
    a = np.array(img)
    prof = np.clip(1.15 - np.abs(np.linspace(-1, 1, width)) ** 3, 0, 1)
    a = (a * prof[None, :, None]).astype(np.uint8)
    return Image.fromarray(a)


def sheet(stick, n_label, height=620):
    pad, sw, gap = 24, 26, 34
    group = 4 * sw + 3 * gap
    W = pad * 3 + 2 * group + 90
    H_row = height + 70
    img = Image.new("RGB", (W, 70 + H_row * len(TIMES)), (12, 12, 14))
    d = ImageDraw.Draw(img)
    d.text((pad + 90, 18), f"Before  (Day look, {int(DAY_BEFORE * 100)} %)", fill=(230, 230, 230), font=font(18))
    d.text((pad * 2 + 90 + group, 18), f"After  ({int(DAY_AFTER * 100)} %)", fill=(230, 230, 230), font=font(18))
    for r, (tl, wall) in enumerate(TIMES):
        y = 70 + r * H_row
        d.text((pad, y + height // 2), tl, fill=(230, 230, 230), font=font(20))
        for g, (exe, bri) in enumerate([(BEFORE, DAY_BEFORE), (AFTER, DAY_AFTER)]):
            for s, (name, t) in enumerate(SCENES):
                f = frames(exe, stick, bri, wall, t, 1)[0]
                x = pad + 90 + g * (group + pad) + s * (sw + gap)
                img.paste(stick_image(f, height, sw), (x, y))
                if r == len(TIMES) - 1:
                    d.text((x - 6, y + height + 8), name, fill=(170, 170, 170), font=font(12))
    d.text((pad, img.height - 22), f"Simulated, {n_label}: the bytes the firmware's drawing code sends, shown the same way for both.",
           fill=(140, 140, 140), font=font(12))
    return img


def video(stick, path, height=700):
    """Before and after side by side, in real time: each scene for 8 s at 10:00 and at 21:45, then
    the hour's wave at 11:00."""
    clips = []
    for tl, wall in [("10:00", 600), ("21:45", 1305)]:
        for name, t in SCENES:
            clips.append((f"{tl}  {name}", wall, t - 4, 8))
    clips.append(("11:00  the hour's wave", 659.92, 100, 14))
    sw = 34
    W, H = 360, height + 90
    with tempfile.TemporaryDirectory() as tmp:
        k = 0
        for label, wall, start, secs in clips:
            a = frames(BEFORE, stick, DAY_BEFORE, wall, start, secs)
            b = frames(AFTER, stick, DAY_AFTER, wall, start, secs)
            for i in range(len(a)):
                img = Image.new("RGB", (W, H), (12, 12, 14))
                d = ImageDraw.Draw(img)
                img.paste(stick_image(a[i], height, sw), (90, 50))
                img.paste(stick_image(b[i], height, sw), (W - 90 - sw, 50))
                d.text((60, 14), "Before", fill=(230, 230, 230), font=font(18))
                d.text((W - 125, 14), "After", fill=(230, 230, 230), font=font(18))
                d.text((14, H - 32), label + "   (simulated)", fill=(180, 180, 180), font=font(15))
                img.save(os.path.join(tmp, f"f{k:05d}.png"))
                k += 1
        fps = 30 if stick == "big" else 33.3 if stick == "eight" else 50
        subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-framerate", str(fps), "-i", os.path.join(tmp, "f%05d.png"),
                        "-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "16", path], check=True)


sheet("big", "big stick, 1,008 LEDs").save(os.path.join(OUT, "living-day-big-stick.png"))
sheet("short", "party stick, 389 LEDs").save(os.path.join(OUT, "living-day-party-stick.png"))
if VIDEO:
    video("big", os.path.join(OUT, "living-day-big-stick.mp4"))
print("written to", OUT)
