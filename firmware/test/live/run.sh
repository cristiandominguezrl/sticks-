#!/usr/bin/env bash
# Tests the music-driven show (src/ear.h, src/live.h, src/livewire.h) on a computer.
# Needs a C++ compiler and ArduinoJson (see test/mesh/run.sh).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
json="${ARDUINOJSON_DIR:-$here/../../.pio/libdeps/mini/ArduinoJson/src}"
if [ ! -f "$json/ArduinoJson.h" ]; then
  echo "ArduinoJson not found at $json. Run 'pio run' once, or set ARDUINOJSON_DIR." >&2
  exit 2
fi
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -Wno-unused-function -I"$json" -I"$here/../../src" "$here/live_test.cpp" -o "$out/live_test"
"$out/live_test"
