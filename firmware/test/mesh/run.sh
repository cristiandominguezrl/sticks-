#!/usr/bin/env bash
# Tests how sticks find each other and stay in step, on a computer, with a pretend network.
# Needs a C++ compiler and ArduinoJson. PlatformIO downloads ArduinoJson on the first build
# (`pio run`); to use a copy somewhere else, set ARDUINOJSON_DIR to its src folder.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
json="${ARDUINOJSON_DIR:-$here/../../.pio/libdeps/mini/ArduinoJson/src}"
if [ ! -f "$json/ArduinoJson.h" ]; then
  echo "ArduinoJson not found at $json. Run 'pio run' once, or set ARDUINOJSON_DIR." >&2
  exit 2
fi
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -I"$json" "$here/mesh_test.cpp" "$here/../../src/mesh.cpp" -o "$out/mesh_test"
"$out/mesh_test"
