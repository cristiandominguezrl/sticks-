#!/usr/bin/env bash
# Tests where a stick's lights are and the level lines, on a computer. Needs a C++ compiler.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -I"$here" "$here/level_test.cpp" -o "$out/level_test"
"$out/level_test"
