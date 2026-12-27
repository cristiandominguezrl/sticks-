#!/usr/bin/env bash
# Checks the firmware's games (src/gamecore.h, src/gamemore.h, src/gamehost.h) against the Sticks! Games program's JavaScript, on a
# computer. Needs a C++ compiler, Node, and the games' puff.js: set GAMES_DIR to the games folder
# (the one with shared/ in it) if it is not beside this repository's checkout.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
games="${GAMES_DIR:-$here/../../../games}"
if [ ! -f "$games/shared/games/puff.js" ]; then
  echo "puff.js not found under $games. Set GAMES_DIR to the games folder." >&2
  exit 2
fi
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
node "$here/gen_vectors.mjs" "$games/shared/games/puff.js" > "$out/vectors.txt"
"${CXX:-c++}" -std=c++17 -O2 -ffp-contract=off -Wall -Wextra "$here/puff_test.cpp" -o "$out/puff_test"
"$out/puff_test" "$out/vectors.txt"
node "$here/gen_landing.mjs" "$games/shared/games/landing.js" > "$out/landing.txt"
"${CXX:-c++}" -std=c++17 -O2 -ffp-contract=off -Wall -Wextra "$here/landing_test.cpp" -o "$out/landing_test"
"$out/landing_test" "$out/landing.txt"
"${CXX:-c++}" -std=c++17 -O2 -ffp-contract=off -Wall -Wextra "$here/more_test.cpp" -o "$out/more_test"
for g in upandover baton bonfire; do
  node "$here/gen_$g.mjs" "$games/shared/games/$g.js" > "$out/$g.txt"
  "$out/more_test" "$g" "$out/$g.txt"
done
json="${ARDUINOJSON_DIR:-$here/../../.pio/libdeps/mini/ArduinoJson/src}"
if [ ! -f "$json/ArduinoJson.h" ]; then
  echo "ArduinoJson not found at $json. Run 'pio run' once, or set ARDUINOJSON_DIR." >&2
  exit 2
fi
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -I"$json" "$here/host_test.cpp" -o "$out/host_test"
"$out/host_test"
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -I"$json" "$here/host_more_test.cpp" -o "$out/host_more_test"
"$out/host_more_test"
