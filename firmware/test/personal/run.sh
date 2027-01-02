#!/bin/sh
# Checks on this computer that a personal effect's file is played as the app plays it, and that a
# damaged or hostile one is refused or draws nothing worse than an ugly picture (src/fxvm.h).
set -e
cd "$(dirname "$0")"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
c++ -std=c++11 -O1 -g -fsanitize=address,undefined -fno-sanitize=float-cast-overflow -fno-sanitize-recover=all \
  -Wall -Wextra -Wno-unused-function -I../../src personal_test.cpp -o "$OUT/personal_test"
"$OUT/personal_test"
