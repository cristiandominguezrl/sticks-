#!/usr/bin/env bash
# Tests the 0.9.9 speed-ups (fastpath_test.cpp): the exact path is bit for bit firmware 0.9.8, the
# long stick's fast path stays within its bounds.
#
# The host build has no fused multiply-add (-ffp-contract=off), so it checks every other operation.
# The ESP32 compiler does fuse, and only where a product's every use is an addition in the same
# block, so it is checked separately: both versions are compiled with the ESP32 toolchain, if it is
# there, and the multiply-adds it fuses are compared (fma_compare.py). Set XTENSA_GXX to its g++.
# (Clang's -ffp-contract=fast fuses by other rules, so it is no stand-in.)
#
# `run.sh --bench` also prints a rough cost comparison (bench.cpp): host only, not an ESP32 timing.
# Needs a C++ compiler; set CXX for another.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
cxx="${CXX:-c++}"
"$cxx" -std=c++11 -O2 -ffp-contract=off -Wall -Wextra -Wdouble-promotion -Werror "$here/fastpath_test.cpp" -o "$out/fastpath"
"$out/fastpath"

xgxx="${XTENSA_GXX:-$HOME/.cache/stick-mini/platformio/packages/toolchain-xtensa-esp32/bin/xtensa-esp32-elf-g++}"
if [ -x "$xgxx" ]; then
  # the flags Arduino-ESP32 2.0.18 compiles the firmware with
  flags=(-Os -mlongcalls -std=gnu++11 -ffunction-sections -fdata-sections -fno-exceptions -fno-rtti
         -fstrict-volatile-bitfields -fno-jump-tables -fno-tree-switch-conversion -freorder-blocks
         -fstack-protector -c -fdump-tree-widening_mul)
  printf '#include "%s/effects_098.h"\nvoid* keep[fx098::COUNT]; void init() { for (int e = 0; e < fx098::COUNT; e++) keep[e] = (void*)fx098::EFFECTS[e].fn; }\nvoid cue(int k, float e, float s, int i, int g, const float* c, float* o) { fx098::cuePixel(k, e, s, i, g, c, o); }\n' "$here" > "$out/old.cpp"
  printf '#include "%s/../../src/effects.h"\nvoid* keep[2 * fx::COUNT]; void init() { for (int e = 0; e < fx::COUNT; e++) { keep[e] = (void*)fx::EFFECTS[e].fn; keep[fx::COUNT + e] = (void*)fx::EFFECTS[e].prep; } }\nvoid cue(int k, float e, float s, int i, int g, const float* c, float* o) { fx::cuePixel(k, e, s, i, g, c, o); }\n' "$here" > "$out/new.cpp"
  # the same with the approximations' bodies taken out: the exact path alone, nothing may change
  python3 "$here/fma_compare.py" --stub "$here/../../src/effects.h" "$out/effects_stub.h"
  sed "s#$here/../../src/effects.h#$out/effects_stub.h#" "$out/new.cpp" > "$out/stub.cpp"
  (cd "$out" && "$xgxx" "${flags[@]}" old.cpp -o old.o && "$xgxx" "${flags[@]}" new.cpp -o new.o &&
   "$xgxx" "${flags[@]}" stub.cpp -o stub.o)
  python3 "$here/fma_compare.py" "$out"/old.cpp.*widening_mul "$out"/new.cpp.*widening_mul
  python3 "$here/fma_compare.py" "$out"/old.cpp.*widening_mul "$out"/stub.cpp.*widening_mul --strict
else
  echo "ESP32 toolchain not found ($xgxx): fused multiply-adds not compared"
fi

if [ "${1:-}" = "--bench" ]; then
  echo "== bench (host only, not an ESP32 measurement)"
  "$cxx" -std=c++11 -O2 -ffp-contract=off -fno-fast-math -Wall -Wextra "$here/bench.cpp" -o "$out/bench"
  "$out/bench"
fi
