#!/usr/bin/env python3
"""Writes cue shows (firmware/parade/cue-shows/<id>.json) from the show analysis (*.features.json).

A whole album, in order (each song starts in the colours the one before ended in):

  python3 tools/parade_from_analysis.py --album <album>.show.json \
      --features <features folder>

One analysed track:

  python3 tools/parade_from_analysis.py --features <features folder> \
      --track my-song --id my-song --title "My Song" [--after parade/cue-shows/<the song before>.json]

Fields used from a features file: durationMs, beatsMs, barsMs, sections[] (startMs, label, energy,
group, stems), moments[] (build, drop, peak), harmony.key. Any analysed song works; nothing is
written per song by hand.

What the show is made of (the show effects of src/parade.h; the four sticks are one picture):

- Every section gets a class from its energy and drums: still, calm, mid, high. Each class has a
  pool of looks; a section takes three of them, picked by its group letter, so the same music gets
  the same looks when it returns. In mid and high sections two of the three are light that travels
  the line (chase, sweep, rise, firework).
- Inside a section the look changes every 2 bars (4 in calm sections): A, B, A the other way round
  with the colours swapped, then the third look as a turnaround; the next 8 bars start from B.
- Before a section that lands (a drop, or a rise into high energy) the last bars are a build: a
  climbing fill and faster and faster bands, dark for the last beat, then a flash of the whole
  line exactly on the landing, and the pulse under sparkle for the landing's first two bars. A
  smaller step up into a mid or high section gets one bar of build and half a beat of dark. A mid
  or high section longer than 16 bars builds and lands again every 16 (pulse, then firework).
- The owner's favourites on the sticks (firework, build into drop, pulse under sparkle) are leaned
  on in mid and high sections: about two high groups in three end their phrases with the firework,
  about three in five fill with the pulse under sparkle; the rest keep other looks, and two
  neighbouring sections never open with the same one.
- Brightness follows the section's energy; the loudest bars (the analysis' peak) are full.
- Colours: two neighbouring hues from the song's key (the rule of Composer's _starter.js). Each
  group of sections sits a step further round from them, inside one family; the first three
  sections walk from the previous song's last colours to the song's own, so no song starts with a cut.
"""
import argparse, bisect, colorsys, json, os, re, sys

NOTE = {"C": 0, "C#": 1, "Db": 1, "D": 2, "D#": 3, "Eb": 3, "E": 4, "F": 5, "F#": 6, "Gb": 6, "G": 7,
        "G#": 8, "Ab": 8, "A": 9, "A#": 10, "Bb": 10, "B": 11}

# The looks of each class. beats: the period; see src/parade.h for what width and count mean.
STILL = [
    dict(prog="wash", beats=16, width=0.8, flags=["sparkle"]),
    dict(prog="twinkle", beats=4, width=0.07),
]
CALM = [
    dict(prog="wash", beats=16, width=0.5),
    dict(prog="twinkle", beats=2, width=0.12),
    dict(prog="sweep", beats=16, width=0.9, flags=["bounce", "base"]),
    dict(prog="rise", beats=16, count=1, width=0.9, flags=["base"]),
    dict(prog="wash", beats=32, width=1.0, flags=["sparkle"]),
    dict(prog="chase", beats=16, width=1.0, flags=["bounce", "base"]),
]
MID = [
    dict(prog="pulse", beats=1, width=0.55),
    dict(prog="sweep", beats=4, width=0.3, flags=["bounce"]),
    dict(prog="rise", beats=4, count=2, width=0.6),
    dict(prog="chase", beats=8, width=0.6, flags=["bounce"]),
    dict(prog="stack", beats=4),
    dict(prog="ping", beats=2),
    dict(prog="checker", beats=2),
    dict(prog="sweep", beats=8, width=0.2, count=2),
    dict(prog="firework", beats=2),
]
HIGH = [
    dict(prog="pulse", beats=1, width=1.0),
    dict(prog="chase", beats=4, width=0.5, count=2),
    dict(prog="rise", beats=2, count=3, width=0.7),
    dict(prog="sweep", beats=1, flags=["blocks", "bounce"]),
    dict(prog="firework", beats=1),
    dict(prog="ping", beats=1),
    dict(prog="checker", beats=1),
    dict(prog="rise", beats=4, count=2, flags=["blocks"]),
    dict(prog="stack", beats=2),
    dict(prog="chase", beats=4, width=0.8, flags=["bounce"]),
]
TRAVEL = ("chase", "sweep", "rise", "firework")
# What the owner singled out on the sticks (2026-12-11: firework, the build into a drop, pulse under
# sparkle): the pulse that lands a drop, and how often a mid or high section takes each as its own.
SPARKLE_PULSE = {"mid": dict(prog="pulse", beats=1, width=0.8, flags=["sparkle"]),
                 "high": dict(prog="pulse", beats=1, width=1.0, flags=["sparkle"])}
LANDING_FIREWORK = dict(prog="firework", beats=1)
FIREWORK_SHARE = {"mid": 0.4, "high": 0.65}     # sections whose turnaround is the firework
PULSE_SHARE = {"mid": 0.5, "high": 0.6}         # sections whose filling look is the pulse under sparkle
INNER_BARS = 16                                  # a long mid or high section builds and lands again this often
POOL = {"still": STILL, "calm": CALM, "mid": MID, "high": HIGH}
UNIT = {"still": 8, "calm": 4, "mid": 2, "high": 2}           # bars a look is held
HUE_STEP = [0, 16, -12, 28, -22, 8, 36, -30]                  # degrees from the song's hue, per group of sections


def hsl(h, s, l):
    r, g, b = colorsys.hls_to_rgb((h % 360) / 360.0, l, s)
    return "#%02x%02x%02x" % (round(r * 255), round(g * 255), round(b * 255))


def hash_str(s):
    h = 2166136261
    for ch in s:
        h = ((h ^ ord(ch)) * 16777619) & 0xFFFFFFFF
    return h / 4294967296


def song_hue(d, sid):
    key = d.get("harmony", {}).get("key") or {}
    if key.get("tonic") in NOTE and key.get("confidence", 1) >= 0.5:
        minor, idx = key.get("mode") == "minor", NOTE[key["tonic"]]
    else:
        minor, idx = hash_str(sid) < 0.35, int(hash_str(sid + "k") * 12)
    return (205 + idx * (95 / 11) if minor else 345 + idx * (75 / 11)) % 360


def toward(a, b, w):
    """Hue a moved the share w of the short way round to hue b."""
    d = ((b - a + 180) % 360) - 180
    return (a + d * w) % 360


def klass(s):
    e, drums = s.get("energy", 0.5), (s.get("stems") or {}).get("drums", 0.5)
    if s.get("label") == "silence" or e < 0.15:
        return "still"
    if s.get("label") == "drop" or e >= 0.8:
        return "high"
    if e < 0.45 or (drums < 0.3 and e < 0.62):
        return "calm"
    return "mid"


def build(d, sid, title, prev_hues=None):
    dur = int(round(d["durationMs"]))
    beats = []
    for b in d.get("beatsMs", []):
        b = int(round(b))
        if (not beats or b > beats[-1]) and 0 <= b <= dur:
            beats.append(b)
    fixed = beats[:1]
    for b in beats[1:]:   # a beatless stretch longer than the format's 65535 ms: carried on at the tempo before
        while b - fixed[-1] > 65535:
            fixed.append(fixed[-1] + (fixed[-1] - fixed[-2] if len(fixed) > 1 else 500))
        fixed.append(b)
    beats = fixed
    bars = sorted({int(round(x)) for x in d.get("barsMs", []) if 0 <= x < dur})
    if len(bars) < 2:      # no bar grid: every fourth beat, or 2 s
        bars = beats[::4] if len(beats) >= 8 else list(range(0, dur, 2000))
    nbars = len(bars)

    def bar_of(ms):  # the bar start nearest to ms
        i = bisect.bisect_left(bars, ms)
        if i == 0:
            return 0
        if i >= nbars:
            return nbars - 1
        return i if bars[i] - ms < ms - bars[i - 1] else i - 1

    # sections on the bar grid; one shorter than 2 bars joins the one before
    secs = []
    for s in d.get("sections") or [{"startMs": 0, "label": "main", "energy": 0.6, "group": "A"}]:
        sb = 0 if not secs else bar_of(s["startMs"])
        if secs and sb - secs[-1]["sb"] < 2:
            if sb <= secs[-1]["sb"] or secs[-1]["cls"] == klass(s):
                continue
            # the short one before is swallowed by its own predecessor
            if len(secs) > 1:
                secs.pop()
        secs.append({"sb": sb, "cls": klass(s), "label": s.get("label", "main"), "energy": float(s.get("energy", 0.5)),
                     "group": s.get("group") or s.get("label", "A")})
    secs[0]["sb"] = 0
    for i, s in enumerate(secs):
        s["eb"] = secs[i + 1]["sb"] if i + 1 < len(secs) else nbars
    secs = [s for s in secs if s["eb"] > s["sb"]]

    moments = d.get("moments") or []
    drops = [m["tMs"] for m in moments if m.get("kind") == "drop"]
    builds = [(m["tMs"], m.get("endMs", m["tMs"])) for m in moments if m.get("kind") == "build"]
    peaks = [(m["tMs"], m.get("endMs", m["tMs"] + 8000)) for m in moments if m.get("kind") == "peak"]

    # landings: where a section arrives with a hit, and the bars before it that build to it
    for i, s in enumerate(secs):
        s["landing"], s["build_from"] = False, None
        if i == 0:
            continue
        p = secs[i - 1]
        s["dark"] = 1
        rises = s["cls"] == "high" and (p["cls"] != "high" or p["label"] == "build")
        if s["cls"] in ("still", "calm"):
            continue
        if not (s["label"] == "drop" or rises):
            # not a drop, but the music steps up: one bar of build, half a beat dark, a hit
            if s["energy"] >= p["energy"] + 0.08 and p["eb"] - p["sb"] >= 4:
                s["landing"], s["build_from"], s["dark"], s["at"] = "soft", s["sb"] - 1, 0.5, bars[s["sb"]]
            continue
        s["landing"] = True
        t = bars[s["sb"]]
        near = [x for x in drops if abs(x - t) <= 350]
        s["at"] = min(near, key=lambda x: abs(x - t)) if near else t
        n = 2
        for b0, b1 in builds:   # the analysis heard a build that ends here: use its length
            if abs(b1 - t) <= 1500:
                n = max(1, min(8, s["sb"] - bar_of(b0)))
        if p["label"] == "build":
            n = max(n, min(8, p["eb"] - p["sb"]))
        n = min(n, max(0, p["eb"] - p["sb"] - (0 if p["label"] == "build" else 2)))
        if n >= 1:
            s["build_from"] = s["sb"] - n

    # colours: the song's own pair, and each group of sections a step round from it
    hue = song_hue(d, sid)
    groups = []
    for s in secs:
        if s["group"] not in groups:
            groups.append(s["group"])

    def pair(i, s):
        h = hue + HUE_STEP[groups.index(s["group"]) % len(HUE_STEP)]
        gap = {"still": 26, "calm": 26, "mid": 32, "high": 42}[s["cls"]]
        h2 = h + gap
        if prev_hues and i < 3:           # the first three sections walk over from the song before
            w = (1.0, 0.6, 0.25)[i]
            # the pair walks as one: its first hue toward the old first, its gap toward the old gap
            # (each hue walked on its own can go opposite ways round and end as green with red)
            old_gap = (prev_hues[1] - prev_hues[0] + 180) % 360 - 180
            h = toward(h, prev_hues[0], w)
            h2 = h + gap + (old_gap - gap) * w
        light = {"still": 0.5, "calm": 0.5, "mid": 0.52, "high": 0.55}[s["cls"]]
        return (h % 360, h2 % 360), (hsl(h, 0.9, light), hsl(h2, 0.95, light + 0.03))

    cues = []
    last_hues = None
    last_first, last_group = None, None
    for i, s in enumerate(secs):
        hues, (A, B) = pair(i, s)
        last_hues = hues
        cls, pool, unit = s["cls"], POOL[s["cls"]], UNIT[s["cls"]]
        # three looks for this group of sections, the same whenever it returns
        seed = int(hash_str(f"{sid}/{s['group']}/{cls}") * 1e6)
        order = sorted(range(len(pool)), key=lambda j: hash_str(f"{seed}/{j}"))
        looks = [pool[order[j % len(order)]] for j in range(3)]
        if cls in ("mid", "high"):
            # light that travels the line comes first and last; between them one that fills the sticks
            travel = [pool[j] for j in order if pool[j]["prog"] in TRAVEL and pool[j]["prog"] != "firework"]
            body = [pool[j] for j in order if pool[j]["prog"] not in TRAVEL]
            fire = next(pool[j] for j in order if pool[j]["prog"] == "firework")
            opener = travel[0]
            if (opener["prog"], cls) == last_first and s["group"] != last_group:   # not the neighbour's opening look again
                opener = next(x for x in travel[1:] if x["prog"] != opener["prog"])
            third = fire if hash_str(f"{seed}/fire") < FIREWORK_SHARE[cls] else next(x for x in travel if x["prog"] != opener["prog"])
            fill = SPARKLE_PULSE[cls] if hash_str(f"{seed}/pulse") < PULSE_SHARE[cls] else body[0]
            looks = [opener, fill, third]
            last_first, last_group = (opener["prog"], cls), s["group"]
        e = s["energy"]
        level = {"still": 0.45, "calm": 0.42 + 0.4 * e, "mid": 0.5 + 0.4 * e, "high": 0.6 + 0.4 * e}[cls]
        nxt = secs[i + 1] if i + 1 < len(secs) else None
        end_bar = nxt["build_from"] if nxt and nxt["build_from"] is not None else s["eb"]
        # a long mid or high section builds and lands again every 16 bars, where at least 4 bars follow
        inner = [b for b in range(s["sb"] + INNER_BARS, end_bar - 3, INNER_BARS)] if cls in ("mid", "high") else []
        k, bar, landed = 0, s["sb"], 0
        while bar < end_bar:
            if bar + unit in inner:
                cues.append({"at": bars[bar], "type": "fx", "prog": "build", "a": A, "b": B, "beats": 4, "dark": 0.5,
                             "brightness": round(min(1.0, max(level, 0.75)), 2), "flags": ["sparkle"]})
                bar += unit
                continue
            if bar in inner or (bar == s["sb"] and s["landing"] is True):
                # the landing: the pulse under sparkle, or (every second one inside a section) the firework
                landed += 1
                look = LANDING_FIREWORK if bar in inner and landed % 2 == 0 else SPARKLE_PULSE[cls]
                flags = list(look.get("flags", [])) + ["hit"]
                cue = {"at": s["at"] if bar == s["sb"] else bars[bar], "type": "fx", "prog": look["prog"], "a": A, "b": B,
                       "beats": look["beats"], "brightness": round(max(level, 0.95), 2), "flags": flags}
                if "width" in look:
                    cue["width"] = look["width"]
                cues.append(cue)
                bar += unit
                continue
            block, step = divmod(k, 4)
            if cls in ("still", "calm"):
                look, prime = looks[k % 2], (k // 2) % 2 == 1
            else:
                seq = [(0, False), (1, False), (0, True), (2, False)] if block % 2 == 0 else [(1, True), (0, False), (1, False), (2, True)]
                look, prime = looks[seq[step][0]], seq[step][1]
            flags = list(look.get("flags", []))
            if prime:
                flags.append("reverse")
            if block >= 2 and block % 2 == 0 and look["prog"] == "rise" and "blocks" not in flags:
                flags.append("down")
            a, b = (B, A) if prime else (A, B)
            t = bars[bar] if bar > 0 else 0
            br = level
            first = bar == s["sb"]
            if first and s["landing"] == "soft":
                flags += ["hit", "sparkle"]
                br = max(br, 0.9)
            elif first and i > 0 and cls in ("mid", "high") and e >= secs[i - 1]["energy"] + 0.08:
                flags.append("hit")
            if cls == "high" and any(p0 - 400 <= bars[bar] < p1 for p0, p1 in peaks):
                br = 1.0
                if "sparkle" not in flags and look["prog"] not in ("firework", "twinkle"):
                    flags.append("sparkle")
            if cls in ("mid", "high") and step == 3:
                br = min(1.0, br + 0.05)
            cue = {"at": t, "type": "fx", "prog": look["prog"], "a": a, "b": b, "beats": look["beats"],
                   "brightness": round(br, 2)}
            if "width" in look:
                cue["width"] = look["width"]
            if look.get("count"):
                cue["count"] = look["count"]
            if flags:
                cue["flags"] = sorted(set(flags), key=flags.index)
            cues.append(cue)
            bar += unit
            k += 1
        if nxt and nxt["build_from"] is not None:
            nh, (nA, nB) = pair(i + 1, nxt)
            cues.append({"at": bars[nxt["build_from"]], "type": "fx", "prog": "build", "a": nA, "b": B, "beats": 4,
                         "dark": nxt["dark"], "brightness": round(min(1.0, max(level, 0.75)), 2), "flags": ["sparkle"]})
    # times must rise: a landing a little before its bar line may meet the build's start
    cues.sort(key=lambda c: c["at"])
    out = []
    for c in cues:
        if out and c["at"] <= out[-1]["at"]:
            if c["prog"] == "build":
                continue
            out.pop()
        out.append(c)
    song = {"id": sid, "title": title, "durationMs": dur, "beats": beats, "cues": out}
    info = [(s["cls"], s["label"], s["sb"], s["eb"], s["landing"], s["build_from"]) for s in secs]
    return song, last_hues, info, hue


def write(song, path):
    """One cue a line, the beats in rows: the file stays readable and small."""
    L = ["{", f' "id": {json.dumps(song["id"])},', f' "title": {json.dumps(song["title"], ensure_ascii=False)},',
         f' "durationMs": {song["durationMs"]},', ' "beats": [']
    b = song["beats"]
    rows = [", ".join(map(str, b[i:i + 16])) for i in range(0, len(b), 16)]
    L.append(",\n".join("  " + r for r in rows))
    L.append(" ],")
    L.append(' "cues": [')
    L.append(",\n".join("  " + json.dumps(c) for c in song["cues"]))
    L.append(" ]")
    L.append("}")
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(L) + "\n")


def hues_of_last(path):
    """The two hues of a song file's last cue, to carry on from."""
    try:
        cues = json.load(open(path, encoding="utf-8"))["cues"]
    except (OSError, ValueError, KeyError):
        return None
    for c in reversed(cues):
        if c.get("type") == "fx":
            hs = []
            for key in ("a", "b"):
                v = c.get(key, c["a"])
                r, g, b = (int(v[i:i + 2], 16) / 255 for i in (1, 3, 5))
                hs.append(colorsys.rgb_to_hls(r, g, b)[0] * 360)
            return tuple(hs)
    return None


def report(sid, title, song, info, hue):
    kinds = {}
    for c in song["cues"]:
        kinds[c["prog"]] = kinds.get(c["prog"], 0) + 1
    gaps = [b["at"] - a["at"] for a, b in zip(song["cues"], song["cues"][1:])]
    mean = sum(gaps) / len(gaps) / 1000 if gaps else 0
    print(f"{sid:12} {title:22} {song['durationMs'] / 1000:6.1f}s beats {len(song['beats']):4} cues {len(song['cues']):3} "
          f"(one every {mean:.1f}s) sections {len(info)} landings {sum(1 for x in info if x[4])} hue {hue:.0f}")
    print("             " + " ".join(f"{k}:{v}" for k, v in sorted(kinds.items())))


def main():
    here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--features", required=True, help="folder of <track>.features.json")
    ap.add_argument("--album", help="a .show.json list of tracks: all of them, in order")
    ap.add_argument("--track", help="one track (the name before .features.json)")
    ap.add_argument("--id", help="with --track: the song id (at most 11 of a-z 0-9 -)")
    ap.add_argument("--title", help="with --track: the title")
    ap.add_argument("--after", help="with --track: the song file played before it, to carry its colours on")
    ap.add_argument("--out", default=os.path.join(os.environ.get("PARADE_SONGS", "").strip() or os.path.join(here, "parade"), "cue-shows"))
    ap.add_argument("--prefix", default="s", help="with --album: what the song ids start with")
    a = ap.parse_args()
    feat = os.path.expanduser(a.features)

    def load(track):
        return json.load(open(os.path.join(feat, track + ".features.json"), encoding="utf-8"))

    if a.track:
        d = load(a.track)
        sid = a.id or re.sub(r"[^a-z0-9-]", "", a.track.lower())[:11].strip("-")
        title = a.title or re.sub(r"\s*\(.*\)$", "", d.get("title") or a.track)
        prev = hues_of_last(os.path.expanduser(a.after)) if a.after else None
        song, _, info, hue = build(d, sid, title, prev)
        write(song, os.path.join(a.out, sid + ".json"))
        report(sid, title, song, info, hue)
        return
    if not a.album:
        sys.exit("give --album or --track")
    album = json.load(open(os.path.expanduser(a.album), encoding="utf-8"))
    prev = None
    for n, e in enumerate(album["songs"], 1):
        t = e["track"]
        d = load(t)
        auto = re.sub(r"[^a-z0-9-]", "", f"{a.prefix}{n}-{t}".lower())[:11].strip("-")
        sid, title = auto, re.sub(r"\s*\(.*\)$", "", d.get("title") or t)
        song, prev, info, hue = build(d, sid, title, prev)
        write(song, os.path.join(a.out, sid + ".json"))
        report(sid, title, song, info, hue)


if __name__ == "__main__":
    main()
