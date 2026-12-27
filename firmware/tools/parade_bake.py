"""Bakes one set of parade songs (../parade/) into src/parade_data.h.

PlatformIO runs this before every build; it also runs on its own:  python3 tools/parade_bake.py
A bad song file stops the build with a message naming the file and the cue. The format is in
firmware/parade/README.md. Effect, cue and colour names are read from src/effects.h, so the
check follows the firmware. The generated header is not kept in Git.

Which songs: PARADE_SET in the environment, "cue" when it is not set.
  PARADE_SET=cue        $PARADE_SONGS/cue-shows/*.json        the cue shows (what the bike build ships)
  PARADE_SET=composer   $PARADE_SONGS/composer-scores/*.json  the Composer scores (score2)
and with either the test songs, parade/test-songs/*.json. The playlist is in file-name order.
The header says which set it holds (PARADE_SET_NAME) and whether any song in it is a score2 song
(PARADE_SCORE2), which is what compiles src/score2.h into the firmware or leaves it out.

  python3 tools/parade_bake.py                              the set, into src/parade_data.h
  python3 tools/parade_bake.py --set composer --out x.h     a set by name, into another header
  python3 tools/parade_bake.py folder x.h                   the *.json of one folder (the tests)
  python3 tools/parade_bake.py --blob songs.bin             the set as a song file for a stick's own
                                                            storage (POST /api/songs, src/songstore.h)

Two kinds of file: a cue song (a list of cues, checked here), and a score2 song ("format":
"sticks-score2", written by tools/score2/compile.mjs), which tools/score2/s2pack.py packs into the
bytes src/score2.h draws from.
"""
import importlib.util, json, os, re, sys

IN_BUILD = True
try:
    Import("env")  # noqa: F821  (provided by PlatformIO)
    ROOT = env["PROJECT_DIR"]  # noqa: F821
except NameError:
    IN_BUILD = False
    ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

PARADE = os.path.join(ROOT, "parade")
# The songs are kept outside the repository: PARADE_SONGS names the folder that holds cue-shows/ and
# composer-scores/. Not set, they are looked for in parade/, and a build that finds none holds no songs.
SONGS = os.environ.get("PARADE_SONGS", "").strip() or PARADE
SETS = {"cue": "cue-shows", "composer": "composer-scores"}   # the set's folder in parade/
COMMON = "test-songs"                                        # baked for the tests (see FOLDERS below)
OUT = os.path.join(ROOT, "src", "parade_data.h")
EFFECTS_H = os.path.join(ROOT, "src", "effects.h")
SET = os.environ.get("PARADE_SET", "").strip() or "cue"
FOLDERS = None   # the folders whose *.json are baked; set below
BLOB = None      # --blob: write the song file instead of the header
# standalone: parade_bake.py [--set cue|composer] [--out header]  or  parade_bake.py folder [header]
if __name__ == "__main__" and len(sys.argv) > 1:
    args = sys.argv[1:]
    plain = []
    while args:
        a = args.pop(0)
        if a in ("--set", "--out", "--blob") and args:
            if a == "--set":
                SET = args.pop(0)
            elif a == "--blob":
                BLOB = args.pop(0)
            else:
                OUT = args.pop(0)
        elif a.startswith("--"):
            raise SystemExit("parade_bake: usage: parade_bake.py [--set cue|composer] [--out header | --blob file] | parade_bake.py folder [header] [--blob file]")
        else:
            plain.append(a)
    if plain:
        FOLDERS = [plain[0]]
        SET = "folder"
        if len(plain) > 1:
            OUT = plain[1]
if FOLDERS is None:
    if SET not in SETS:
        raise SystemExit(f"parade_bake: PARADE_SET is {SET!r}; it must be one of {sorted(SETS)}")
    FOLDERS = [os.path.join(SONGS, SETS[SET])]
    # the test songs: with every bake on a computer (the tests need them); in a firmware build only
    # with PARADE_TESTS=1, so they are not in the list on the sticks
    # (and not in a song file for a stick)
    if (not IN_BUILD and not BLOB) or os.environ.get("PARADE_TESTS", "") == "1":
        FOLDERS.append(os.path.join(PARADE, COMMON))
    for d in FOLDERS:
        if not os.path.isdir(d):
            # the song files are kept out of the repository: a build without them holds no songs
            print(f"parade_bake: no folder {d} for the set {SET!r} (PARADE_SONGS names where the songs are): building with no songs")

PARADE_H = os.path.join(ROOT, "src", "parade.h")
S2PACK = os.path.join(ROOT, "tools", "score2", "s2pack.py")
TYPES = {"look": 0, "cue": 1, "off": 2, "fx": 3}
GROUPS = {"all": 0, "odd": 1, "even": 2, "left": 3, "right": 4}
CUE_KEYS = {"at", "type", "effect", "color", "brightness", "speed", "group", "kind",
            "prog", "a", "b", "beats", "width", "count", "flags", "dark"}
FX_KEYS = {"at", "type", "group", "prog", "a", "b", "beats", "width", "count", "flags", "dark", "brightness"}
FX_FLAGS = {"reverse": 1, "bounce": 2, "hit": 4, "sparkle": 8, "blocks": 16, "down": 32, "base": 64}


def progs_from_parade():
    src = open(PARADE_H, encoding="utf-8").read()
    m = re.search(r"enum Prog : uint8_t \{([^}]*)\}", src)
    names = [x.strip().split("=")[0].strip().lower() for x in m.group(1).split(",")] if m else []
    names = [x for x in names if x and x != "prog_count"]
    if not names:
        raise SystemExit("parade_bake: could not read the show effect names from src/parade.h")
    return names


def rgb_of(v, where, key):
    if not isinstance(v, str) or not re.fullmatch(r"#[0-9a-fA-F]{6}", v):
        raise Bad(f"{where}: {key} must be #rrggbb")
    return [int(v[i:i + 2], 16) for i in (1, 3, 5)]
SONG_KEYS = {"id", "title", "durationMs", "beats", "cues"}


class Bad(Exception):
    pass


def names_from_effects():
    src = open(EFFECTS_H, encoding="utf-8").read()
    table = src[src.index("static const Effect EFFECTS[COUNT] = {"):]
    table = table[: table.index("};")]
    effects = re.findall(r'^\s*\{"([a-z0-9]+)",', table, re.M)
    cues = re.findall(r'"([a-z]+)"', re.search(r"CUE_IDS\[CUE_COUNT\] = \{([^}]*)\}", src).group(1))
    palette = re.findall(r'"([a-z]+)"', re.search(r"PALETTE_IDS\[6\] = \{([^}]*)\}", src).group(1))
    if not effects or not cues or not palette:
        raise SystemExit("parade_bake: could not read the effect, cue or palette names from src/effects.h")
    return effects, cues, palette


def c_str(s):
    if isinstance(s, bytes):   # an fx cue's parameters: every byte as a three-digit octal escape
        return '"' + "".join("\\%03o" % x for x in s) + '"'
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


_s2pack = None


def s2pack():
    global _s2pack
    if _s2pack is None:
        spec = importlib.util.spec_from_file_location("s2pack", S2PACK)
        _s2pack = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(_s2pack)
    return _s2pack


def head_of(song):
    """id, title, durationMs and beats: the same rules for both kinds of song."""
    sid = song.get("id")
    if not isinstance(sid, str) or not re.fullmatch(r"[a-z0-9][a-z0-9-]{0,10}", sid):
        raise Bad("id must be 1 to 11 characters: lower-case letters, digits, '-'")
    title = song.get("title", sid)
    if not isinstance(title, str) or not title or len(title.encode()) > 60 or any(ord(ch) < 32 for ch in title):
        raise Bad("title must be text of at most 60 bytes")
    dur = song.get("durationMs")
    if not isinstance(dur, int) or isinstance(dur, bool) or not 1000 <= dur <= 60 * 60 * 1000:
        raise Bad("durationMs must be a whole number of ms, 1000 to 3600000")

    beats = song.get("beats", [])
    if not isinstance(beats, list) or len(beats) > 65535:
        raise Bad("beats must be a list of at most 65535 times")
    for i, b in enumerate(beats):
        if not isinstance(b, int) or isinstance(b, bool) or b < 0 or b > dur:
            raise Bad(f"beat {i}: {b!r} is not a whole ms inside the song")
        if i and not 0 < b - beats[i - 1] <= 65535:
            raise Bad(f"beat {i}: {b} must come after the beat before ({beats[i - 1]}) and within 65535 ms")
    return sid, title, dur, beats


def bake_song(path, effects, cues, palette, progs=()):
    """A song as (id, title, durationMs, beats, cues, pack): pack is the score2 bytes, or None."""
    try:
        song = json.load(open(path, encoding="utf-8"))
    except (OSError, ValueError) as e:
        raise Bad(f"not valid JSON: {e}")
    if not isinstance(song, dict):
        raise Bad("the file must hold one object")
    if song.get("format") == "sticks-score2":
        sid, title, dur, beats = head_of(song)
        try:
            pack, _ = s2pack().Packer(song).build()
        except (ValueError, KeyError, TypeError, IndexError) as e:
            raise Bad(f"not a score2 song the packer can read ({type(e).__name__}: {e}); write it again with tools/score2/run.sh")
        if len(pack) % 4:
            raise Bad("the packed song is not a whole number of words")
        return sid, title, dur, beats, [], pack
    extra = set(song) - SONG_KEYS
    if extra:
        raise Bad(f"unknown field(s) {sorted(extra)}")
    sid, title, dur, beats = head_of(song)

    raw = song.get("cues")
    if not isinstance(raw, list) or len(raw) > 65535:
        raise Bad("cues must be a list")
    out, last = [], 0
    for i, c in enumerate(raw):
        where = f"cue {i}"
        if not isinstance(c, dict):
            raise Bad(f"{where}: must be an object")
        extra = set(c) - CUE_KEYS
        if extra:
            raise Bad(f"{where}: unknown field(s) {sorted(extra)}")
        at = c.get("at")
        if not isinstance(at, int) or isinstance(at, bool) or not 0 <= at <= dur:
            raise Bad(f"{where}: at must be a whole ms inside the song")
        if at < last:
            raise Bad(f"{where}: at {at} comes before the cue before ({last}); cues must be in time order")
        last = at
        typ = c.get("type")
        if typ not in TYPES:
            raise Bad(f"{where}: type must be one of {sorted(TYPES)}")
        group = c.get("group", "all")
        if group not in GROUPS:
            raise Bad(f"{where}: group must be one of {sorted(GROUPS)}")
        sets, eff, color, bright, speed = 0, 0, "", 0, 0
        if typ == "cue":
            kind = c.get("kind")
            if kind not in cues:
                raise Bad(f"{where}: kind must be one of {cues}")
            eff = cues.index(kind)
            if set(c) - {"at", "type", "group", "kind"}:
                raise Bad(f"{where}: a cue cue takes only at, group and kind")
        elif typ == "off":
            if set(c) - {"at", "type", "group"}:
                raise Bad(f"{where}: an off cue takes only at and group")
        elif typ == "fx":
            extra = set(c) - FX_KEYS
            if extra:
                raise Bad(f"{where}: an fx cue does not take {sorted(extra)}")
            if c.get("prog") not in progs:
                raise Bad(f"{where}: prog must be one of {list(progs)}")
            eff = progs.index(c["prog"])
            ca = rgb_of(c.get("a"), where, "a")
            cb = rgb_of(c.get("b", c.get("a")), where, "b")
            v = c.get("beats", 4)
            if not isinstance(v, (int, float)) or isinstance(v, bool) or not 0.25 <= v <= 63.75:
                raise Bad(f"{where}: beats must be 0.25 to 63.75")
            speed = round(v * 4)
            if "dark" in c:
                if c["prog"] != "build" or "width" in c:
                    raise Bad(f"{where}: dark belongs to prog 'build', in place of width")
                v = c["dark"]
                if not isinstance(v, (int, float)) or isinstance(v, bool) or not 0 <= v <= 8:
                    raise Bad(f"{where}: dark must be 0 to 8 beats")
                width = round(v * 4)
            else:
                v = c.get("width", 0.5)
                if not isinstance(v, (int, float)) or isinstance(v, bool) or not 0 <= v <= 1:
                    raise Bad(f"{where}: width must be 0 to 1")
                width = 0 if c["prog"] == "build" else round(v * 255)
            v = c.get("count", 0)
            if not isinstance(v, int) or isinstance(v, bool) or not 0 <= v <= 15:
                raise Bad(f"{where}: count must be a whole number 0 to 15")
            count = v
            fl = c.get("flags", [])
            if not isinstance(fl, list) or any(x not in FX_FLAGS for x in fl):
                raise Bad(f"{where}: flags must be a list of {sorted(FX_FLAGS)}")
            for x in fl:
                sets |= FX_FLAGS[x]
            v = c.get("brightness", 1)
            if not isinstance(v, (int, float)) or isinstance(v, bool) or not 0 <= v <= 1:
                raise Bad(f"{where}: brightness must be 0 to 1")
            bright = round(v * 255)
            color = bytes(ca + cb + [width])
            out.append((at, TYPES[typ], sets, eff, GROUPS[group] | (count << 4), bright, speed, color))
            continue
        else:
            if "kind" in c:
                raise Bad(f"{where}: kind belongs to type 'cue'")
            if set(c) & (FX_KEYS - {"at", "type", "group", "brightness"}):
                raise Bad(f"{where}: {sorted(set(c) & (FX_KEYS - {'at', 'type', 'group', 'brightness'}))} belong to type 'fx'")
            if "effect" in c:
                if c["effect"] not in effects:
                    raise Bad(f"{where}: unknown effect {c['effect']!r}")
                eff = effects.index(c["effect"]); sets |= 1
            if "color" in c:
                v = c["color"]
                ok = isinstance(v, str) and (v in ("auto", "white") or v in palette or re.fullmatch(r"#[0-9a-fA-F]{6}", v))
                if not ok:
                    raise Bad(f"{where}: color must be auto, white, one of {palette} or #rrggbb")
                color = v; sets |= 2
            if "brightness" in c:
                v = c["brightness"]
                if not isinstance(v, (int, float)) or isinstance(v, bool) or not 0 <= v <= 1:
                    raise Bad(f"{where}: brightness must be 0 to 1")
                bright = round(v * 255); sets |= 4
            if "speed" in c:
                v = c["speed"]
                if not isinstance(v, (int, float)) or isinstance(v, bool) or not 0 <= v <= 2.5:
                    raise Bad(f"{where}: speed must be 0 to 2.5")
                speed = round(v * 100); sets |= 8
            if not sets:
                raise Bad(f"{where}: a look must set at least one of effect, color, brightness, speed")
        out.append((at, TYPES[typ], sets, eff, GROUPS[group], bright, speed, color))
    return sid, title, dur, beats, out, None


def bake_all():
    effects, cues, palette = names_from_effects()
    progs = progs_from_parade()
    # every *.json of the folders, in file-name order whichever folder it is in
    files = sorted((f, d) for d in FOLDERS if os.path.isdir(d) for f in os.listdir(d) if f.endswith(".json"))
    songs, errors, ids = [], [], {}
    for f, d in files:
        try:
            s = bake_song(os.path.join(d, f), effects, cues, palette, progs)
            if s[0] in ids:
                raise Bad(f"id {s[0]!r} is used by {ids[s[0]]} too")
            ids[s[0]] = f
            songs.append(s)
        except Bad as e:
            errors.append(f"  {os.path.basename(d)}/{f}: {e}")
    if errors:
        print("parade_bake: bad song file(s):\n" + "\n".join(errors), file=sys.stderr)
        sys.exit(1)
    return songs


# ---------- the song file (--blob) ----------
#
# The same songs as the header, for a stick's own storage (the "spiffs" data partition, which a
# firmware update does not touch). The stick reads it in place, so every table is laid out as the
# firmware's own structs (src/parade.h) and sits on a 4-byte boundary. Little-endian throughout.
#   header (32 bytes)  "STKS", u16 format, u16 song count, u32 length of the whole file,
#                      u32 CRC-32 of everything after the header, u32 flags (1: score2 songs),
#                      char set[8] (the set's name), u32 kept for the stick (0 here)
#   songs (40 bytes each)  u32 id, u32 title (offsets of NUL-ended strings), u32 durationMs,
#                      u32 cues, u32 cue count, u32 firstBeat, u32 beat gaps, u32 beat count,
#                      u32 pack, u32 pack size (offsets from the start of the file; pack 0: none)
#   then the strings and arrays they point to. src/songfile.h reads it; keep the two together.
BLOB_MAGIC = b"STKS"
BLOB_FORMAT = 1
BLOB_HEADER = 32
BLOB_SONG = 40


def blob_of(songs, set_name):
    import struct
    import zlib
    body = bytearray()
    base = BLOB_HEADER + BLOB_SONG * len(songs)

    def put(data):
        while (base + len(body)) % 4:
            body.append(0)
        at = base + len(body)
        body.extend(data)
        return at

    def cue_bytes(c):
        at, typ, sets, eff, grp, br, sp, col = c
        col = (col if isinstance(col, bytes) else col.encode("utf-8"))[:8]   # fx cues: their parameter bytes
        # struct Cue: u32 at, six u8, char color[8], padded to 20 bytes
        return struct.pack("<I6B8s2x", at, typ, sets, eff, grp, br, sp, col)

    table = bytearray()
    flags = 0
    for sid, title, dur, beats, cl, pack in songs:
        id_at = put(sid.encode("utf-8") + b"\0")
        title_at = put(title.encode("utf-8") + b"\0")
        cues_at = put(b"".join(cue_bytes(c) for c in cl) or cue_bytes((0, 0, 0, 0, 0, 0, 0, "")))
        gaps = [beats[i] - beats[i - 1] for i in range(1, len(beats))]
        beats_at = put(struct.pack("<%dH" % max(1, len(gaps)), *(gaps or [0])))
        pack_at, pack_size = 0, 0
        if pack is not None:
            pack_at, pack_size = put(bytes(pack)), len(pack)
            flags |= 1
        table += struct.pack("<10I", id_at, title_at, dur, cues_at, len(cl), beats[0] if beats else 0,
                             beats_at, len(beats), pack_at, pack_size)
    while (base + len(body)) % 4:
        body.append(0)
    rest = bytes(table) + bytes(body)
    total = BLOB_HEADER + len(rest)
    head = BLOB_MAGIC + struct.pack("<HHIII8sI", BLOB_FORMAT, len(songs), total, zlib.crc32(rest) & 0xFFFFFFFF,
                                    flags, set_name.encode("utf-8")[:8], 0)
    assert len(head) == BLOB_HEADER
    return head + rest


def main():
    songs = bake_all()
    if BLOB:
        data = blob_of(songs, SET)
        open(BLOB, "wb").write(data)
        import zlib
        print(f"parade_bake: set {SET}, {len(songs)} song(s) -> {BLOB} ({len(data)} bytes, CRC {zlib.crc32(data[BLOB_HEADER:]) & 0xFFFFFFFF:08x})")
        return
    score2 = any(s[5] is not None for s in songs)
    L = [f"// Generated by tools/parade_bake.py from firmware/parade (the set {c_str(SET)}). Do not edit.",
         "#pragma once", '#include "parade.h"', "",
         "// The set of songs baked here (PARADE_SET, firmware/parade/README.md), and whether any of them",
         "// is a score2 song: src/score2.h is part of the firmware only then.",
         f"#define PARADE_SET_NAME {c_str(SET)}",
         f"#define PARADE_SCORE2 {1 if score2 else 0}",
         "", "namespace parade {", ""]
    for n, (sid, title, dur, beats, cl, pack) in enumerate(songs):
        if pack is not None:
            # a score2 pack as 32-bit words (both the stick and the computers that test it are
            # little-endian), so the tables in it sit on 4-byte boundaries
            import struct
            words = struct.unpack("<%dI" % (len(pack) // 4), pack)
            L.append(f"static const uint32_t kPack{n}[] = {{")
            for i in range(0, len(words), 16):
                L.append(",".join("0x%x" % w for w in words[i:i + 16]) + ",")
            L.append("};")
        L.append(f"static const Cue kCues{n}[] = {{")
        for at, typ, sets, eff, grp, br, sp, col in cl:
            L.append(f"  {{{at}u, {typ}, {sets}, {eff}, {grp}, {br}, {sp}, {c_str(col)}}},")
        if not cl:
            L.append("  {0u, 0, 0, 0, 0, 0, 0, \"\"},")
        L.append("};")
        gaps = [beats[i] - beats[i - 1] for i in range(1, len(beats))]
        L.append(f"static const uint16_t kBeats{n}[] = {{{','.join(map(str, gaps)) or '0'}}};")
    L.append("")
    L.append(f"static const int SONG_COUNT = {len(songs)};")
    L.append(f"static const Song SONGS[{max(1, len(songs))}] = {{")
    for n, (sid, title, dur, beats, cl, pack) in enumerate(songs):
        pk = f"(const uint8_t*)kPack{n}, {len(pack)}u" if pack is not None else "nullptr, 0u"
        L.append(f"  {{{c_str(sid)}, {c_str(title)}, {dur}u, kCues{n}, {len(cl)}, {beats[0] if beats else 0}u, kBeats{n}, {len(beats)}, {pk}}},")
    if not songs:
        L.append('  {"", "", 0u, nullptr, 0, 0u, nullptr, 0, nullptr, 0u},')
    L += ["};", "", "}  // namespace parade", ""]
    text = "\n".join(L)
    if not os.path.exists(OUT) or open(OUT, encoding="utf-8").read() != text:
        open(OUT, "w", encoding="utf-8").write(text)
    packed = sum(len(s[5]) for s in songs if s[5] is not None)
    where = os.path.relpath(OUT, ROOT)
    print(f"parade_bake: set {SET}, {len(songs)} song(s) -> {OUT if where.startswith('..') else where}" + (f" ({packed} bytes of score2 shows)" if packed else ""))


main()
