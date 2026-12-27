#!/usr/bin/env bash
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
json="${ARDUINOJSON_DIR:-$here/../../.pio/libdeps/mini/ArduinoJson/src}"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -I"$here" -I"$json" "$here/recall_test.cpp" "$here/../../src/mesh.cpp" -o "$out/recall"
"$out/recall"
