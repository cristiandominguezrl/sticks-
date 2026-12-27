#!/usr/bin/env bash
# Builds and runs the effects port test: the C++ in firmware/src/effects.h
# against the JavaScript in app/web/js/effects.js. Needs node and a C++ compiler.
# Set CXX to use a compiler other than `c++`.
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cxx="${CXX:-c++}"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

# The header must be clean with the strictest warnings and safe to include
# from two translation units (no duplicate symbols at link time).
printf '#include "%s/../../src/effects.h"\nint main() { return fx::byId("fire") ? 0 : 1; }\n' "$here" > "$work/a.cpp"
printf '#include "%s/../../src/effects.h"\nfloat other() { return fx::hash(1, 2, 3); }\n' "$here" > "$work/b.cpp"
"$cxx" -std=c++11 -Wall -Wextra -Wdouble-promotion -Werror "$work/a.cpp" "$work/b.cpp" -o "$work/include_twice"
"$work/include_twice"

node "$here/gen_vectors.mjs" "$work/vectors.txt"
"$cxx" -std=c++11 -O2 -Wall -Wextra "$here/effects_test.cpp" -o "$work/effects_test"
"$work/effects_test" "$work/vectors.txt"
