#!/usr/bin/env bash
# Tests the live-frame packet and when a stick shows a frame, on a computer. Needs a C++ compiler.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -Werror "$here/frames_test.cpp" "$here/../../src/frames.cpp" -o "$out/frames_test"
"$out/frames_test"
