#!/bin/sh
# Checks the stick's logbook and check-in timing (src/fleetlog.h) on this computer, then signs one
# check-in the way the stick does (lib/micro-ecc) and has the server's own code accept it
# (fleet/test/sample.mjs), so the two ends cannot drift apart.
set -e
cd "$(dirname "$0")"
OUT="${TMPDIR:-/tmp}/fleet_test"
U=../../lib/micro-ecc/src
cc -O2 -c -DuECC_SUPPORTS_secp160r1=0 -DuECC_SUPPORTS_secp192r1=0 -DuECC_SUPPORTS_secp224r1=0 \
   -DuECC_SUPPORTS_secp256k1=0 -DuECC_SUPPORT_COMPRESSED_POINT=0 -DuECC_PLATFORM=uECC_arch_other \
   "$U/uECC.c" -o "$OUT-uecc.o"
c++ -std=c++17 -O2 -Wall -I"$U" fleet_test.cpp "$OUT-uecc.o" -o "$OUT"
"$OUT"
"$OUT" --sign | node ../../../fleet/test/sample.mjs
