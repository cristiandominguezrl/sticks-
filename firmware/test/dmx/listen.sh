#!/usr/bin/env bash
# Builds and runs listen.cpp: the stick's desk decoder on this computer. See listen.cpp.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="${TMPDIR:-/tmp}/sticks-dmx-listen"
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra "$here/listen.cpp" "$here/../../src/dmxpacket.cpp" -o "$out"
exec "$out" "$@"
