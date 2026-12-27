#!/usr/bin/env bash
# Checks that the app's show effects (app/web/js/showfx.js) draw exactly what the firmware's do
# (src/parade.h showDraw, showPixel): 2,544 cases over every effect and flag. Needs node and a
# C++ compiler.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++17 -O2 -I"$here/../../src" "$here/../../tools/live/fx_dump.cpp" -o "$out/fx_dump"
"$out/fx_dump" > "$out/dump.txt"
result="$(node "$here/../../tools/live/showfx_test.mjs" "$out/dump.txt" | tail -1)"
echo "showfx: $result"
case "$result" in *"mismatching 0 "*) ;; *) exit 1 ;; esac
"$out/fx_dump" --held > "$out/held.txt"
held="$(node "$here/../../tools/live/showfx_test.mjs" "$out/held.txt" --held | tail -1)"
echo "standalone presets: $held"
case "$held" in *"mismatching 0 "*) ;; *) exit 1 ;; esac
