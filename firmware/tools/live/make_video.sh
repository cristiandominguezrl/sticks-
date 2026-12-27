#!/bin/bash
# Makes the comparison video of one song: the old music mode, the music-driven show and the scored
# show side by side, with the song's sound.
#
#   tools/live/make_video.sh <audio file> <old effect id> <baked song id or -> <out.mp4> [title]
#
# Needs ffmpeg and a C++ compiler. The sound is the file's own; the pictures are a deterministic
# simulation (see sim.cpp), not footage of sticks.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
fw="$here/../.."
audio="$1"; effect="$2"; song="$3"; out="$4"; title="${5:-}"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
python3 "$fw/tools/parade_bake.py" --set cue --out "$tmp/parade_data.h" >/dev/null
"${CXX:-c++}" -std=c++17 -O2 -Wno-unused-function -Wno-unused-variable -I"$tmp" -I"$fw/src" -I"$here" "$here/sim.cpp" -o "$tmp/sim"
ffmpeg -v error -y -i "$audio" -ac 1 -ar 16000 -f s16le "$tmp/song.pcm"
# the words over the picture: drawn once (Pillow), laid over every frame
python3 - "$tmp/labels.png" "$effect" "$title" "$song" <<'PY'
import sys
from PIL import Image, ImageDraw, ImageFont
out, effect, title, song = sys.argv[1:5]
im = Image.new("RGBA", (1280, 720), (0, 0, 0, 0))
d = ImageDraw.Draw(im)
def font(size):
    for f in ("/System/Library/Fonts/Helvetica.ttc", "/System/Library/Fonts/Supplemental/Arial.ttf"):
        try: return ImageFont.truetype(f, size)
        except OSError: pass
    return ImageFont.load_default()
big, small = font(22), font(15)
cols = [(240, "Music mode today", "effect: " + effect), (640, "Music mode, new", "made up as it listens"),
        (1040, "Scored show", "written from the analysis" if song != "-" else "no score for this song")]
for x, a, b in cols:
    d.text((x, 44), a, font=big, fill=(255, 255, 255, 235), anchor="mm")
    d.text((x, 70), b, font=small, fill=(255, 255, 255, 150), anchor="mm")
d.text((40, 694), title + "   simulation from the song file, not footage of sticks", font=small, fill=(255, 255, 255, 130), anchor="lm")
im.save(out)
PY
"$tmp/sim" "$tmp/song.pcm" "$effect" "$song" "${out%.mp4}.log" | ffmpeg -v error -y -f rawvideo -pix_fmt rgb24 -s 1280x720 -r 50 -i - -i "$tmp/labels.png" -i "$audio" \
  -filter_complex "[0:v]format=gbrp,split[a][b];[b]gblur=sigma=9[g];[a][g]blend=all_mode=screen:all_opacity=0.55[l];[l][1:v]overlay,format=yuv420p[v]" \
  -map "[v]" -map 2:a -c:v libx264 -preset veryfast -crf 20 -pix_fmt yuv420p -c:a aac -b:a 160k -shortest "$out"
echo "$out"
