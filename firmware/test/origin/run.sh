#!/bin/sh
# Checks on this computer which pages and names a stick answers (src/origin.h).
set -e
cd "$(dirname "$0")"
OUT="${TMPDIR:-/tmp}/origin_test"
c++ -std=c++17 -O2 -Wall -I../../src origin_test.cpp -o "$OUT"
"$OUT"
