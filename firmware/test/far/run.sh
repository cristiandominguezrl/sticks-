#!/bin/sh
# Checks what travels between a stick and a phone afar (src/farwire.h) on this computer: the
# sealing against published answers, a whole session, pairing and the WebSocket frames. Then the
# stick's code and the phone's code (far/lib/wire.mjs, Node's own crypto) seal a message for each
# other, with the shared secret worked out the way the stick does it (lib/micro-ecc).
set -e
cd "$(dirname "$0")"
OUT="${TMPDIR:-/tmp}/far_test"
U=../../lib/micro-ecc/src
cc -O2 -c -DuECC_SUPPORTS_secp160r1=0 -DuECC_SUPPORTS_secp192r1=0 -DuECC_SUPPORTS_secp224r1=0 \
   -DuECC_SUPPORTS_secp256k1=0 -DuECC_SUPPORT_COMPRESSED_POINT=0 -DuECC_PLATFORM=uECC_arch_other \
   "$U/uECC.c" -o "$OUT-uecc.o"
c++ -std=c++17 -O2 -Wall -I"$U" far_test.cpp "$OUT-uecc.o" -o "$OUT"
"$OUT"
node ../../../far/test/vectors.mjs | "$OUT" --wire | node ../../../far/test/vectors.mjs --verify
