#!/usr/bin/env bash
# Looks for jumps in every effect and how long each takes to repeat (loops.cpp). Needs a C++ compiler.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra "$here/loops.cpp" "$here/../../src/dmxpacket.cpp" -o "$out/loops"
"$out/loops" "$@"
