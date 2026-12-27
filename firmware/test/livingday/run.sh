#!/usr/bin/env bash
# Living Day as today's firmware draws it (livingday_test.cpp): never at the current limit, the same
# light on every stick, the evening dimming. Needs a C++ compiler; set CXX for another.
#
# preview.py makes before/after pictures from two builds of frames.cpp; survey.cpp prints the light,
# the current and the lowest steps scene by scene. Both are simulations, not measurements.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++11 -O2 -ffp-contract=off -Wall -Wextra -Wdouble-promotion -Werror "$here/livingday_test.cpp" -o "$out/livingday_test"
"$out/livingday_test"
