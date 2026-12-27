#!/bin/sh
# Checks the stick's release-signature code (src/fwsig.cpp with lib/micro-ecc) on this computer.
#   test/fwsig/run.sh           the built-in 0.9.30 vector and tampered cases
#   test/fwsig/run.sh --live    also the live beta.json at sticks.party over the .bin it names
set -e
cd "$(dirname "$0")"
OUT="${TMPDIR:-/tmp}/fwsig_test"
U=../../lib/micro-ecc/src
cc -O2 -c -DuECC_SUPPORTS_secp160r1=0 -DuECC_SUPPORTS_secp192r1=0 -DuECC_SUPPORTS_secp224r1=0 \
   -DuECC_SUPPORTS_secp256k1=0 -DuECC_SUPPORT_COMPRESSED_POINT=0 -DuECC_PLATFORM=uECC_arch_other \
   "$U/uECC.c" -o "$OUT-uecc.o"
c++ -std=c++17 -O2 -I"$U" fwsig_test.cpp ../../src/fwsig.cpp ../../src/fwselftest.cpp "$OUT-uecc.o" -o "$OUT"
if [ "$1" = "--live" ]; then
  D=$(mktemp -d)
  curl -sf -o "$D/beta.json" http://sticks.party/firmware/beta.json
  BIN=$(python3 -c 'import json,sys;print(json.load(open(sys.argv[1]))["bin"].replace("https://","http://"))' "$D/beta.json")
  SIG=$(python3 -c 'import json,sys;print(json.load(open(sys.argv[1]))["sig"])' "$D/beta.json")
  curl -sf -o "$D/fw.bin" "$BIN"
  "$OUT" "$(shasum -a 256 "$D/fw.bin" | cut -c1-64)" "$SIG"
  rm -rf "$D"
else
  "$OUT"
fi
