#!/usr/bin/env bash
# Tests the score2 songs (src/score2.h, and what src/parade.h adds for them) on a computer, with
# the Composer scores (the set "composer" of firmware/parade, whichever set the firmware is built
# with) baked by tools/parade_bake.py, and checks that the bake script
# refuses a damaged score2 song. Needs a C++ compiler and Python 3. Built with the address
# sanitizer when the compiler has one, so a read outside a pack stops the test.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
fw="$here/../.."
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
python3 "$fw/tools/parade_bake.py" --set composer --out "$out/parade_data.h" >/dev/null
cxx="${CXX:-c++}"
san="-fsanitize=address"
printf 'int main() { return 0; }\n' > "$out/san.cpp"
"$cxx" $san "$out/san.cpp" -o "$out/san" >/dev/null 2>&1 && "$out/san" >/dev/null 2>&1 || san=""
[ -n "$san" ] || echo "score2: no address sanitizer here; the damaged packs are drawn without it"
"$cxx" -std=c++11 -O2 -g $san -Wall -Wextra -Werror -I"$out" -I"$fw/src" "$here/score2_test.cpp" -o "$out/score2_test"
"$out/score2_test"
# the same with a floor built in, as a build that sets S2_FLOOR has it
"$cxx" -std=c++11 -O2 -DS2_FLOOR=8 -Wall -Wextra -Werror -I"$out" -I"$fw/src" -fsyntax-only "$here/score2_test.cpp"

# the bake script: a score2 song the packer cannot read stops the build
mkdir "$out/bad"
bad=0
check_bad() {   # name, python that damages the song `d`
  python3 - "${PARADE_SONGS:-$fw/parade}/composer-scores" "$out/bad/x.json" "$2" <<'PY'
import json, os, sys
src = sorted(f for f in os.listdir(sys.argv[1]) if f.endswith(".json") and not f.startswith("test-"))[0]
d = json.load(open(os.path.join(sys.argv[1], src)))
exec(sys.argv[3])
json.dump(d, open(sys.argv[2], "w"))
PY
  if python3 "$fw/tools/parade_bake.py" "$out/bad" "$out/bad.h" >/dev/null 2>&1; then echo "FAIL: bake accepted $1"; bad=$((bad + 1)); fi
}
check_bad "a score2 song without its curves" 'del d["curves"]'
check_bad "a score2 song without a palette" 'd["palette"] = ""'
check_bad "a score2 song with a long id" 'd["id"] = "abcdefghijkl"'
check_bad "a score2 song with beats out of order" 'd["beats"][3] = d["beats"][1]'
check_bad "a score2 layer of an unknown shape" 'd["scenes"][0]["layers"][0]["shape"]["kind"] = "zigzag"'
check_bad "a score2 song with no length" 'd["durationMs"] = 0'
if [ "$bad" -ne 0 ]; then exit 1; fi
echo "parade_bake: 6 damaged score2 songs refused"
