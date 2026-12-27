#!/bin/bash
# The ten new show effects side by side, as a silent video: tools/live/make_reel.sh <out.mp4>
# A deterministic simulation (the firmware's own drawing code), not footage of sticks.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
fw="$here/../.."
json="${ARDUINOJSON_DIR:-$fw/.pio/libdeps/mini/ArduinoJson/src}"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
"${CXX:-c++}" -std=c++17 -O2 -Wno-unused-function -I"$json" -I"$fw/src" "$here/reel.cpp" -o "$tmp/reel"
python3 - "$tmp/labels.png" <<'PY'
import sys
from PIL import Image, ImageDraw, ImageFont
im = Image.new("RGBA", (1280, 720), (0, 0, 0, 0))
d = ImageDraw.Draw(im)
def font(size):
    for f in ("/System/Library/Fonts/Helvetica.ttc", "/System/Library/Fonts/Supplemental/Arial.ttf"):
        try: return ImageFont.truetype(f, size)
        except OSError: pass
    return ImageFont.load_default()
names = ["Helix", "Rain", "Towers", "Snake", "Shatter", "Ladder", "Tide", "Zipper", "Echo", "Sunrise"]
for i, n in enumerate(names):
    d.text(((i % 5) * 256 + 128, (i // 5) * 360 + 40), n, font=font(22), fill=(255, 255, 255, 235), anchor="mm")
im.save(sys.argv[1])
PY
"$tmp/reel" | ffmpeg -v error -y -f rawvideo -pix_fmt rgb24 -s 1280x720 -r 50 -i - -i "$tmp/labels.png" \
  -filter_complex "[0:v]format=gbrp,split[a][b];[b]gblur=sigma=7[g];[a][g]blend=all_mode=screen:all_opacity=0.55[l];[l][1:v]overlay,format=yuv420p[v]" \
  -map "[v]" -c:v libx264 -preset veryfast -crf 20 "$1"
echo "$1"
