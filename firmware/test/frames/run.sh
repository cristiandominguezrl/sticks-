#!/usr/bin/env bash
# Tests the live-frame packet, when a stick shows a frame, and the frames held for an even pace, on
# a computer. Needs a C++ compiler.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
for t in frames_test pacer_test; do
  "${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -Werror "$here/$t.cpp" "$here/../../src/frames.cpp" -o "$out/$t"
  "$out/$t"
done
