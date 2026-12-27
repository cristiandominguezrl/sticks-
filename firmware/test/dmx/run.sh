#!/usr/bin/env bash
# Tests the Art-Net and sACN packets and what a stick's ten channels mean, on a computer. Needs a C++ compiler.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -Werror "$here/dmx_test.cpp" "$here/../../src/dmxpacket.cpp" -o "$out/dmx_test"
"$out/dmx_test"
