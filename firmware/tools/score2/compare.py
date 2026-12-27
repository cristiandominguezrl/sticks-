#!/usr/bin/env python3
"""Pictures and numbers from "s2 frames" files (written by ref_render.mjs and s2_host).

  python3 compare.py sheet <a.frames> <out.png> [--from s] [--to s]
  python3 compare.py pair <composer.frames> <stick.frames> <out.png> [--from s] [--to s] [--row 30]
  python3 compare.py stats <composer.frames> <stick.frames> [--sections <song.json>]

A sheet is a kymograph: time left to right, ROW seconds a row; in a row the sticks are stacked
with stick 1 at the bottom, each with its floor end at the bottom (as tools/parade_preview does).
A pair puts the Composer's picture (top band of each row, marked C) over the stick prototype's
(marked S). Values are linear light shown through gamma 2.2, as the Composer's own stills are.
Simulated pictures, not measurements of sticks.

Needs numpy and Pillow (a study tool, not part of the firmware build).
"""
import json, sys
import numpy as np
from PIL import Image, ImageDraw


def load(path):
    with open(path, "rb") as f:
        head = json.loads(f.readline())
        data = np.frombuffer(f.read(), dtype="<u2")
    n = head["frames"] * head["sticks"] * head["rows"] * 3
    return head, data[:n].reshape(head["frames"], head["sticks"], head["rows"], 3).astype(np.float32) / 65535.0


def opt(args, name, default):
    return type(default)(args[args.index(name) + 1]) if name in args else default


def band(fr, step_ms, t0, t1, col_ms, stick_h):
    """Kymograph of frames [t0, t1) ms: (sticks * stick_h + gaps) x cols x 3, uint8."""
    S, R = fr.shape[1], fr.shape[2]
    cols = int(round((t1 - t0) / col_ms))
    out = np.zeros((S * stick_h + (S - 1) * 2, cols, 3), np.float32)
    per = max(1, int(round(col_ms / step_ms)))
    for c in range(cols):
        k0 = int((t0 + c * col_ms) / step_ms)
        if k0 >= fr.shape[0]:
            break
        seg = fr[k0:k0 + per].mean(axis=0)                      # sticks x rows x 3, linear
        for s in range(S):
            edges = [int(round(k * R / stick_h)) for k in range(stick_h + 1)]
            rows = np.stack([seg[s][edges[k]:max(edges[k] + 1, edges[k + 1])].mean(axis=0) for k in range(stick_h)])[::-1]   # top row first
            y = (S - 1 - s) * (stick_h + 2)
            out[y:y + stick_h, c] = rows
    return (255 * np.clip(out, 0, 1) ** (1 / 2.2) + 0.5).astype(np.uint8)


def sheet(paths, out, args, labels):
    heads, frs = zip(*[load(p) for p in paths])
    step = heads[0]["stepMs"]
    t0 = opt(args, "--from", 0.0) * 1000
    t1 = opt(args, "--to", min(h["frames"] for h in heads) * step / 1000.0) * 1000
    row_s = opt(args, "--row", 30.0)
    col_ms = opt(args, "--col", 40.0)
    stick_h = opt(args, "--stick", 50)
    rows = int(np.ceil((t1 - t0) / (row_s * 1000)))
    W = int(row_s * 1000 / col_ms)
    LW, bh = 46, heads[0]["sticks"] * stick_h + (heads[0]["sticks"] - 1) * 2
    row_h = len(paths) * (bh + 6) + 22
    img = Image.new("RGB", (LW + W + 8, 26 + rows * row_h), (14, 14, 18))
    d = ImageDraw.Draw(img)
    d.text((6, 6), "  |  ".join(f"{l}: {h.get('title', '')}" for l, h in zip(labels, heads)) + "   (simulated, gamma 2.2)", fill=(200, 200, 210))
    for r in range(rows):
        a = t0 + r * row_s * 1000
        b = min(t1, a + row_s * 1000)
        y = 26 + r * row_h
        for k in range(0, int(row_s) + 1, 5):
            x = LW + int(k * 1000 / col_ms)
            if a + k * 1000 <= b:
                d.line([(x, y), (x, y + 5)], fill=(120, 120, 130))
                tt = (a + k * 1000) / 1000
                d.text((x + 2, y - 2), f"{int(tt // 60)}:{int(tt % 60):02d}", fill=(120, 120, 130))
        y += 12
        for fr, label in zip(frs, labels):
            k = band(fr, step, a, b, col_ms, stick_h)
            img.paste(Image.fromarray(k), (LW, y))
            d.text((6, y + bh // 2 - 5), label, fill=(230, 230, 240))
            y += bh + 6
    img.save(out)
    print("wrote", out, img.size)


def stats(pa, pb, args):
    ha, A = load(pa)
    hb, B = load(pb)
    n = min(len(A), len(B))
    A, B = A[:n], B[:n]
    step = ha["stepMs"]
    secs = []
    if "--sections" in args:
        doc = json.load(open(args[args.index("--sections") + 1]))
        secs = [(s["name"], s["from"], s["to"]) for s in (doc.get("sections") or doc.get("scenes", []))]
    secs = [("whole song", 0, n * step)] + secs
    print(f"{'part':28} {'from':>7} {'to':>7} {'mean C':>8} {'mean S':>8} {'|C-S|/C':>8} {'env r':>6} {'px r':>6}")
    for name, a, b in secs:
        k0, k1 = int(max(0, a) / step), int(min(n * step, b) / step)
        if k1 - k0 < 2:
            continue
        x, y = A[k0:k1], B[k0:k1]
        ma, mb = float(x.mean()), float(y.mean())
        err = float(np.abs(x - y).mean()) / max(ma, 1e-9)
        ea, eb = x.mean(axis=(1, 2, 3)), y.mean(axis=(1, 2, 3))
        r_env = float(np.corrcoef(ea, eb)[0, 1]) if ea.std() > 0 and eb.std() > 0 else float("nan")
        xf, yf = x.reshape(-1), y.reshape(-1)
        r_px = float(np.corrcoef(xf, yf)[0, 1]) if xf.std() > 0 and yf.std() > 0 else float("nan")
        print(f"{name[:28]:28} {a / 1000:7.1f} {b / 1000:7.1f} {ma:8.4f} {mb:8.4f} {err:8.3f} {r_env:6.3f} {r_px:6.3f}")


def main():
    args = sys.argv[1:]
    if not args:
        print(__doc__)
        return
    if args[0] == "sheet":
        sheet([args[1]], args[2], args, ["  "])
    elif args[0] == "pair":
        sheet([args[1], args[2]], args[3], args, ["C", "S"])
    elif args[0] == "stats":
        stats(args[1], args[2], args)
    else:
        print(__doc__)


main()
