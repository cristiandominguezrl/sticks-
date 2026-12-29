#!/usr/bin/env python3
"""Packs a score2 song (firmware/parade/composer-scores/<id>.json, written by compile.mjs) into the bytes
src/score2.h reads, and says how big each part is. tools/parade_bake.py packs the songs with this
file's Packer for the firmware.

  python3 s2pack.py <song.json> [<out.s2b>]     one song -> out (default: tools/score2/out/<id>.s2b)
  python3 s2pack.py --sizes <song.json> ...     the size table only
  python3 s2pack.py --tables                    writes src/score2_*.inc (the tables score2.h reads)

The layout is in score2.h ("the pack"): a header of 32-bit words (counts and offsets), then
tables of fixed-size records, all little-endian and aligned to 4 bytes so the stick reads them
straight from flash. Vals and key lists are shared between layers that use the same ones.
Needs nothing but Python.
"""
import base64, json, math, os, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(os.path.dirname(os.path.dirname(HERE)), "src")
SHAPES = {"fill": 0, "band": 1, "full": 2, "voice": 3, "points": 4, "sparkle": 5, "noise": 6, "collapse": 7, "scalar": 8,
          "blocks": 9, "rows": 10, "slats": 11, "sparks": 12, "blob": 13, "streak": 14, "twinkle": 15, "marks": 16}
MARK_SHAPES = {"block": 0, "ring": 1, "pair": 2, "span": 3}
MARK_MOVES = {"linear": 0, "square": 1, "smooth": 2}
MARK_FADES = {"linear": 0, "exp": 1, "hold": 2, "half": 3}
STICKS = {"all": 0, "one": 1, "cycle": 2, "bounce": 3, "alternate": 4}
MODS = {"hit": 1, "ripple": 2, "sweep": 3, "inout": 4, "slam": 5, "val": 6, "flips": 7, "spin": 8, "wave": 9}
BLENDS = {"add": 0, "mask": 1, "over": 2}
(H_MAGIC, H_DURATION, H_KNEE, H_SCENES, H_OFF_SCENES, H_LAYERS, H_OFF_LAYERS, H_MASTER, H_VALS, H_OFF_VALS,
 H_MODS, H_OFF_MODS, H_KEYLISTS, H_OFF_KEYLISTS, H_OFF_KEYS, H_CURVES, H_OFF_CURVES, H_TRACKS, H_OFF_TRACKS,
 H_BARS, H_OFF_BARS, H_OFF_PALETTE, H_OFF_PALETTE_FROM, H_HANDOVER_MS, H_COLORS, H_OFF_COLORS, H_SIZE,
 H_BEATS, H_OFF_BEATS, H_PALETTES, H_OFF_PALETTES, H_CELLS, H_OFF_CELLS, H_PARTS, H_OFF_PARTS, H_STICKS, H_WORDS) = range(37)
H_ROW0, H_ROWLEN, H_WORDS2 = H_WORDS, H_WORDS + 1, H_WORDS + 2   # a song with a row band ("row") has the longer header, "S2B2"


def q16(x):
    return int(round(x * 65536))


def fail(msg):
    raise ValueError("s2pack: " + msg)


class Packer:
    def __init__(self, doc):
        self.doc = doc
        self.vals, self.val_index = [], {}
        self.keylists, self.keylist_index, self.keys = [], {}, []
        self.mods, self.colors, self.color_index = [], [], {}
        self.palette = list(struct.unpack("<768H", base64.b64decode(doc["palette"])))

    def keylist(self, pts):
        key = tuple((int(t), q16(v)) for t, v in pts)
        if key not in self.keylist_index:
            self.keylist_index[key] = len(self.keylists)
            self.keylists.append((len(self.keys), len(key)))
            self.keys.extend(key)
        return self.keylist_index[key]

    def val(self, v):
        if v is None:
            return -1
        if isinstance(v, (int, float)):
            v = {"b": v}
        keys = self.keylist(v["k"]) if "k" in v else -1
        flags = (1 if v.get("mul") else 0) | (2 if v.get("dir", 1) < 0 else 0) | (4 if v.get("centre") else 0)
        rec = (q16(v.get("b", 0)), q16(v.get("g", 0)), keys, int(v.get("lx", 0)), int(v["c"]) if "c" in v else -1, flags, int(round(v.get("taper", 0) * 4096)))
        if not -32768 <= rec[3] <= 32767:
            fail("a lag of %d ms does not fit" % rec[3])
        if rec not in self.val_index:
            self.val_index[rec] = len(self.vals)
            self.vals.append(rec)
        return self.val_index[rec]

    def color(self, rgb):
        c = tuple(min(65535, max(0, int(round(x * 65535)))) for x in rgb)
        if c not in self.color_index:
            # where in the song's palette this colour sits (the nearest entry): during a hand-over
            # from the song before, the colour is taken from that song's palette at the same place
            best = min(range(256), key=lambda i: sum((self.palette[i * 3 + k] - c[k]) ** 2 for k in range(3)))
            if self.doc.get("handoverSolids") is False:
                best = 65535      # this song's single colours are its own from the first frame
            self.color_index[c] = len(self.colors)
            self.colors.append(c + (best,))
        if len(self.colors) > 255:
            fail("more than 255 colours")
        return self.color_index[c]

    def mod(self, m):
        kind = MODS[m["kind"]]
        mode, track, a, b, c, seed, val = 0, -1, 0, 0, 0, 0, -1
        if m["kind"] == "hit":
            mode, track, a, seed = STICKS[m["sticks"]], m["track"], int(m["decay"]), m["seed"]
        elif m["kind"] == "ripple":
            track, a, b, c, seed = m["track"], int(m["decay"]), q16(m["speed"]), q16(m["w"]), m["seed"]
        elif m["kind"] == "sweep":
            mode, a = (0, int(m["bars"])) if m.get("bars") else (1, int(m["div"]))
            b, c = q16(m["w"]), q16(m["soft"])
        elif m["kind"] == "inout":
            val, c = self.val(m["p"]), q16(m["soft"])
        elif m["kind"] == "slam":
            mode, track, a, b, c = STICKS[m["sticks"]], m["track"], int(m["hold"]), int(m["cut"]), int(m.get("first", 0))
        elif m["kind"] == "val":
            val = self.val(m["p"])
        elif m["kind"] == "flips":
            track, a, b, c = m["track"], int(m["dur"]), int(m["lag"]), int(m["rows"])
        elif m["kind"] == "spin":
            mode, a, b, c = (1 if m["counter"] else 0), q16(m["beats"]), q16(m["wave"]), q16(m["rowWave"])
        elif m["kind"] == "wave":
            mode, a, b = (1 if m["dir"] < 0 else 0), q16(m["amp"]), q16(m["period"])
        rec = struct.pack("<BBhiiiIhh", kind, mode, track, a, b, c, seed & 0xFFFFFFFF, val, 0)
        self.mods.append(rec)
        return len(self.mods) - 1

    def layer(self, l):
        s = l["shape"]
        shape = SHAPES[s["kind"]]
        p0 = p1 = p2 = -1
        soft = a = b = c = d = 0
        k = s["kind"]
        if k == "fill":
            p0, soft, a = self.val(s["h"]), q16(s["soft"]), 1 if s.get("from") == "top" else 0
            if l.get("edge") or l.get("dots") or l.get("row"):
                b = q16(s.get("min", -8))
        elif k == "band":
            p0, p1, soft = self.val(s["y"]), self.val(s["w"]), q16(s["soft"])
        elif k == "voice":
            p0, p1, a = self.val(s["y"]), self.val(s["amp"]), q16(s["size"])
        elif k == "points":
            a, b, c = s["track"], int(s["decay"]), q16(s["size"])
        elif k == "sparkle":
            p0, a, b, c = self.val(s["density"]), int(s["life"]), s["seed"], 1 if s.get("rampY") else 0
        elif k == "noise":
            a, b, c, d = s["seed"], q16(s["speed"]), q16(s["driftY"]), q16(s["contrast"])
        elif k == "collapse":
            a, b = int(round(s["at"])), int(s["dur"])
        elif k == "scalar":
            p0 = self.val(s["v"])
        elif k == "blocks":
            a, b, c, p0, p1, d = s["cells"], s["n"], q16(s["gap"]), self.val(s.get("split")), self.val(s.get("rows")), s.get("rowsOf", 0)
            soft = q16(s.get("rowsGap", 0.18))
        elif k == "rows":
            p0, a, b, c = self.val(s["count"]), {"floor": 0, "top": 1, "middle": 2}[s["from"]], s["n"], q16(s["gap"])
        elif k == "slats":
            a = self.mod(s["angle"]) if s.get("angle") else -1
            d = self.mod(s["shift"]) if s.get("shift") else -1
            b, c, soft = s["n"] | ({"both": 0, "front": 1, "back": 2}[s["face"]] << 8), q16(s["gap"]), q16(s["thin"])
            p0 = self.val(s.get("split"))
        elif k == "sparks":
            a = s["parts"]
        elif k == "blob":
            p0, p1, a, b = self.val(s["x"]), self.val(s["y"]), q16(s["rx"]), q16(s["ry"])
        elif k == "streak":
            a, b, c, d, soft = s["track"], int(s["travel"]), q16(s["length"]), int(s["decay"]) | (0x10000 if s["down"] else 0), s["seed"]
        elif k == "twinkle":
            a, b = s["track"], s["seed"]
        elif k == "marks":
            marks = self.doc["tracks"][s["track"]].get("marks")
            if marks is None:
                fail("layer %s: its track has no marks" % l["name"])
            a, b, c, soft = s["track"], int(s.get("lag", 0)), int(round(max([m["life"] for m in marks] + [1]))) + 1, q16(s.get("width", 0.01))
            d = self.color(s["hot"]) if s.get("hot") else -1
            p0, p1 = self.val(s.get("mid")), self.val(s.get("more"))
            if l.get("twinkle"):
                soft, d = int(l["twinkle"]), -1          # ms a turn; each mark's share is its "share" (0..1)
        col = l["color"]
        mode = idx = off = scale = 0
        if "solid" in col:
            idx = self.color(col["solid"])
        elif col.get("pal") == "y":
            mode, idx, off, scale = 1, col.get("n", 0), int(round(col.get("offset", 0) * 4096)), int(round(col.get("scale", 1) * 4096))
        elif col.get("pal") == "x":
            mode, idx = 3, col["n"]
        else:
            mode, p2 = 2, self.val(col["u"])
        mods = [self.mod(m) for m in l["mods"]]
        if len(mods) > 2:
            fail("layer %s has more than two modifiers" % l["name"])
        mods += [-1] * (2 - len(mods))
        blend = BLENDS[l["blend"]] | (4 if l.get("edge") else 0) | (8 if l.get("dots") else 0) | (16 if l.get("row") else 0) | (32 if l.get("twinkle") else 0)
        if k == "marks":
            if "solid" not in col:
                fail("layer %s: marks take one colour" % l["name"])
            off = int(round(s.get("taper", 0) * 4096))
        if blend & 3 != 1 and k in ("collapse", "scalar"):
            fail("layer %s: %s is for masks" % (l["name"], k))
        return struct.pack("<BBBBhhhhhhhhiiiii", shape, blend, mode, idx, self.val(l["level"]), p0, p1, p2, mods[0], mods[1], off, scale,
                           soft, a, b, c, d)

    def build(self):
        doc = self.doc
        scenes, layers = [], []
        for s in doc["scenes"]:
            first = len(layers)
            layers += [self.layer(l) for l in s["layers"]]
            scenes.append(struct.pack("<iiihHHH", s["from"], s["end"], s["gate"], self.val(s["level"]), first, len(layers) - first,
                                      self.mod(s["mask"]) + 1 if s.get("mask") else 0))
        master = [self.layer(l) for l in doc["master"]]
        layers += master
        parts, sizes = [], {}
        row = doc.get("row")
        words = H_WORDS2 if row else H_WORDS

        def add(name, data):
            off = sum(len(p) for p in parts) + 4 * words
            data += b"\0" * (-len(data) % 4)
            parts.append(data)
            sizes[name] = sizes.get(name, 0) + len(data)
            return off

        head = [0] * words
        if row:
            head[H_ROW0], head[H_ROWLEN] = int(row["from"]), int(row["length"])
        head[H_MAGIC], head[H_DURATION], head[H_KNEE] = 0x32423253 if row else 0x31423253, doc["durationMs"], q16(doc.get("knee", 0.75))
        head[H_SCENES], head[H_OFF_SCENES] = len(scenes), add("scenes and layers", b"".join(scenes))
        head[H_LAYERS], head[H_OFF_LAYERS], head[H_MASTER] = len(layers), add("scenes and layers", b"".join(layers)), len(master)
        head[H_VALS], head[H_OFF_VALS] = len(self.vals), add("vals and keys", b"".join(struct.pack("<iihhbBh", *v) for v in self.vals))
        head[H_MODS], head[H_OFF_MODS] = len(self.mods), add("scenes and layers", b"".join(self.mods))
        head[H_KEYLISTS], head[H_OFF_KEYLISTS] = len(self.keylists), add("vals and keys", b"".join(struct.pack("<II", *k) for k in self.keylists))
        head[H_OFF_KEYS] = add("vals and keys", b"".join(struct.pack("<ii", *k) for k in self.keys))
        # curves: a table, then the bytes
        raw = [base64.b64decode(c["data"]) for c in doc["curves"]]
        table_off = add("curves", b"\0" * (16 * len(raw)))
        table = []
        for c, data in zip(doc["curves"], raw):
            table.append(struct.pack("<IIiHH", add("curves", data), len(data), c["startMs"], c["hopMs"], 0))
        parts[self._part_index(parts, table_off, words)] = b"".join(table)
        head[H_CURVES], head[H_OFF_CURVES] = len(raw), table_off
        # tracks: a table, then events (time << 8 | strength) and, for notes, their places
        table_off = add("events", b"\0" * (12 * len(doc["tracks"])))
        table = []
        for t in doc["tracks"]:
            for (tt, s) in t["events"]:
                if not 0 <= tt < 2 ** 24:
                    fail("an event at %d ms does not fit" % tt)
            ev = b"".join(struct.pack("<I", (tt << 8) | s) for tt, s in t["events"])
            off = add("events", ev)
            off_xy = add("events", bytes(v for xy in t["xy"] for v in xy)) if "xy" in t else 0
            if "marks" in t:
                if len(t["marks"]) != len(t["events"]):
                    fail("a track's marks do not match its events")
                h4 = lambda y: max(-32768, min(32767, int(round(y * 4096))))
                off_xy = add("events", b"".join(struct.pack("<HhhHBbBB", m["sticks"] & 0xFFFF, h4(m["ya"]), h4(m["yb"]), max(1, min(65535, int(round(m["life"])))),
                                                            max(0, min(255, int(round(m.get("hold", 0) / 16.0)))), max(-127, min(127, int(round(m.get("tilt", 0) * 1024)))),
                                                            MARK_SHAPES[m.get("shape", "block")] | (MARK_MOVES[m.get("move", "linear")] << 2) | (MARK_FADES[m.get("fade", "linear")] << 4),
                                                            max(0, min(255, int(round(m["share"] * 255)) if "share" in m else int(round(m.get("cool", 0) / 4.0))))) for m in t["marks"]))
            table.append(struct.pack("<III", off, off_xy, len(t["events"])))
        parts[self._part_index(parts, table_off, words)] = b"".join(table)
        head[H_TRACKS], head[H_OFF_TRACKS] = len(doc["tracks"]), table_off
        head[H_BARS], head[H_OFF_BARS] = len(doc["bars"]), add("bars", struct.pack("<%di" % len(doc["bars"]), *doc["bars"]))
        # beats are only needed by blocks that turn or slide with the beat
        beats = doc["beats"] if any(l["shape"]["kind"] == "slats" for sc in doc["scenes"] for l in sc["layers"]) else []
        head[H_BEATS], head[H_OFF_BEATS] = len(beats), add("bars", struct.pack("<%di" % len(beats), *beats))
        # extra palettes
        pals = doc.get("palettes", [])
        table_off = add("palette and colours", b"\0" * (8 * len(pals)))
        table = [struct.pack("<II", add("palette and colours", base64.b64decode(p_["data"])), p_["n"]) for p_ in pals]
        parts[self._part_index(parts, table_off, words)] = b"".join(table)
        head[H_PALETTES], head[H_OFF_PALETTES] = len(pals), table_off
        # baked block programs: a table, then for each its frame times and frames
        cts = doc.get("cellTracks", [])
        table_off = add("block programs", b"\0" * (16 * len(cts)))
        table = []
        for c in cts:
            off_t = add("block programs", struct.pack("<%di" % len(c["times"]), *c["times"]))
            raw = base64.b64decode(c["data"])
            bits = not c["lerp"] and all(v in (0, 255) for v in raw)
            if bits:
                # every block on or off: one bit a block, each frame starting on a byte
                size, packed = (c["cells"] + 7) // 8, bytearray()
                for f0 in range(0, len(raw), c["cells"]):
                    frame = bytearray(size)
                    for i in range(c["cells"]):
                        if raw[f0 + i]:
                            frame[i >> 3] |= 1 << (i & 7)
                    packed += frame
                raw = bytes(packed)
            off_d = add("block programs", raw)
            table.append(struct.pack("<IIIHBB", off_t, off_d, len(c["times"]), c["cells"], c["n"], (1 if c["lerp"] else 0) | (2 if bits else 0)))
        parts[self._part_index(parts, table_off, words)] = b"".join(table)
        head[H_CELLS], head[H_OFF_CELLS] = len(cts), table_off
        # baked particles
        pts = doc.get("partTracks", [])
        table_off = add("particles", b"\0" * (12 * len(pts)))
        table = []
        for t in pts:
            recs = b"".join(struct.pack("<iHHhBBI", int(round(q["t0"])), int(round(q["life"])), int(round(q["apex"] * 65536)), int(round(q["v"] * 32768)),
                                        q["stick"], (1 if q["rocket"] else 0) | (2 if q["side"] else 0), q["flick"]) for q in t["parts"])
            table.append(struct.pack("<IIi", add("particles", recs), len(t["parts"]), max([int(round(q["life"])) for q in t["parts"]] + [0])))
        parts[self._part_index(parts, table_off, words)] = b"".join(table)
        head[H_PARTS], head[H_OFF_PARTS] = len(pts), table_off
        head[H_STICKS] = doc.get("sticks", 4)
        head[H_OFF_PALETTE] = add("palette and colours", struct.pack("<768H", *self.palette))
        # how long the colours take to leave the song before (the player says which song that was);
        # with compile.mjs --after that song's palette is baked in as well
        head[H_HANDOVER_MS] = int(doc.get("handoverMs", 0))
        if doc.get("handover"):
            head[H_OFF_PALETTE_FROM] = add("palette and colours", base64.b64decode(doc["handover"]["palette"]))
            head[H_HANDOVER_MS] = int(doc["handover"]["untilMs"])
        head[H_COLORS], head[H_OFF_COLORS] = len(self.colors), add("palette and colours", b"".join(struct.pack("<4H", *c) for c in self.colors))
        body = b"".join(parts)
        head[H_SIZE] = 4 * words + len(body)
        sizes["header"] = 4 * words
        return struct.pack("<%dI" % words, *head) + body, sizes

    @staticmethod
    def _part_index(parts, off, words=H_WORDS):
        at, found = 4 * words, None
        for i, p in enumerate(parts):
            if at == off:
                found = i          # the last part that starts here: empty parts before it share its offset
            at += len(p)
        if found is None:
            fail("lost a table")
        return found


def tables():
    vals = [min(65535, int(round(math.exp(-i / 32.0) * 65536))) for i in range(257)]
    with open(os.path.join(SRC, "score2_expn.inc"), "w") as f:
        f.write("// exp(-i / 32) * 65536 for i = 0..256 (entry 0 stands for 65536). Written by s2pack.py --tables.\n")
        for i in range(0, 257, 12):
            f.write("  " + ", ".join(str(v) for v in vals[i:i + 12]) + ",\n")
    cos = [int(round(math.cos(2 * math.pi * i / 256.0) * 32767)) for i in range(257)]
    with open(os.path.join(SRC, "score2_cos.inc"), "w") as f:
        f.write("// cos(2 pi i / 256) * 32767 for i = 0..256. Written by s2pack.py --tables.\n")
        for i in range(0, 257, 12):
            f.write("  " + ", ".join(str(v) for v in cos[i:i + 12]) + ",\n")
    pw = [min(65535, int(round((i / 64.0) ** 1.4 * 65536))) for i in range(65)]
    with open(os.path.join(SRC, "score2_pow14.inc"), "w") as f:
        f.write("// (i / 64) ^ 1.4 * 65536 for i = 0..64 (the last stands for 65536). Written by s2pack.py --tables.\n")
        for i in range(0, 65, 12):
            f.write("  " + ", ".join(str(v) for v in pw[i:i + 12]) + ",\n")
    print("wrote score2_expn.inc, score2_cos.inc, score2_pow14.inc")


def main():
    args = sys.argv[1:]
    if args and args[0] == "--tables":
        return tables()
    only_sizes = bool(args) and args[0] == "--sizes"
    files = args[1:] if only_sizes else args[:1]
    if not files:
        print(__doc__)
        return
    total, total_ms, cols = 0, 0, ["curves", "events", "scenes and layers", "vals and keys", "block programs", "particles", "bars", "palette and colours", "header"]
    if only_sizes:
        print("%-14s %7s %8s  %s" % ("song", "min", "bytes", "  ".join("%s" % c for c in cols)))
    for path in files:
        doc = json.load(open(path))
        blob, sizes = Packer(doc).build()
        total += len(blob)
        total_ms += doc["durationMs"]
        if only_sizes:
            print("%-14s %7.2f %8d  %s" % (doc["id"], doc["durationMs"] / 60000.0, len(blob), "  ".join("%*d" % (len(c), sizes.get(c, 0)) for c in cols)))
        else:
            out = args[1] if len(args) > 1 else os.path.join(HERE, "out", doc["id"] + (".exact" if doc.get("exact") else "") + ".s2b")
            os.makedirs(os.path.dirname(out), exist_ok=True)
            open(out, "wb").write(blob)
            print("%s: %d bytes (%s) -> %s" % (doc["id"], len(blob), ", ".join("%s %d" % (c, sizes.get(c, 0)) for c in cols), out))
    if only_sizes and total_ms:
        print("%-14s %7.2f %8d  = %.0f bytes a minute of music" % ("all", total_ms / 60000.0, total, total / (total_ms / 60000.0)))


if __name__ == "__main__":
    try:
        main()
    except ValueError as e:
        raise SystemExit(str(e))
