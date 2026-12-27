#!/usr/bin/env bash
# Tests src/compose.h on a computer: a short stick's frame is exactly the 0.9.7 one, and a long
# stick's motion blur lights what a fast comet sweeps. Needs a C++ compiler; set CXX for another.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
# -ffp-contract=off: no fused multiply-add, so both copies of the arithmetic round alike
"${CXX:-c++}" -std=c++11 -O2 -ffp-contract=off -Wall -Wextra -Wdouble-promotion -Werror "$here/compose_test.cpp" -o "$out/compose_test"
"$out/compose_test"
