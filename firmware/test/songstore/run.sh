#!/usr/bin/env bash
# The song file a stick keeps in its own storage (tools/parade_bake.py --blob, src/songfile.h):
# bakes the test songs both ways and checks the file reads back as the same songs, cues and beats
# as the header, and that damaged files are refused. Needs a C++ compiler and Python 3.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
fw="$here/../.."
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
cp "$fw/src/parade.h" "$fw/src/songfile.h" "$out/"
for set in cue composer; do
  # with no PARADE_SONGS the sets hold the test songs only; with it, the songs it names too
  python3 "$fw/tools/parade_bake.py" --set "$set" --out "$out/parade_data.h" >/dev/null
  PARADE_TESTS=1 python3 "$fw/tools/parade_bake.py" --set "$set" --blob "$out/songs.bin" >/dev/null
  "${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror -I"$out" "$here/songstore_test.cpp" -o "$out/t"
  printf '%s set: ' "$set"
  "$out/t" "$out/songs.bin"
done
python3 "$fw/tools/parade_bake.py" "$fw/parade/test-songs" "$out/parade_data.h" >/dev/null
python3 "$fw/tools/parade_bake.py" "$fw/parade/test-songs" --blob "$out/songs.bin" >/dev/null
"${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror -I"$out" "$here/songstore_test.cpp" -o "$out/t"
printf 'test songs: '
"$out/t" "$out/songs.bin"
