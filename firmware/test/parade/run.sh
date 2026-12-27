#!/usr/bin/env bash
# Tests parade shows (src/parade.h) on a computer, with each set of songs baked by
# tools/parade_bake.py, and checks that the bake script refuses a bad song file. Needs a C++ compiler and Python 3.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
fw="$here/../.."
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
cp "$fw/src/parade.h" "$out/"
# both sets of songs (PARADE_SET, firmware/parade/README.md): the cue shows the bike build ships,
# and the Composer scores; the test songs are in both
for set in cue composer; do
  python3 "$fw/tools/parade_bake.py" --set "$set" --out "$out/parade_data.h" >/dev/null
  "${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror -I"$out" "$here/parade_test.cpp" -o "$out/parade_test"
  printf '%s set: ' "$set"
  "$out/parade_test"
done
# the set is chosen by PARADE_SET too, and a name that is no set stops the bake
PARADE_SET=composer python3 "$fw/tools/parade_bake.py" --out "$out/env.h" >/dev/null
grep -q '#define PARADE_SET_NAME "composer"' "$out/env.h" && grep -q '#define PARADE_SCORE2 1' "$out/env.h" || { echo "FAIL: PARADE_SET=composer did not bake the Composer scores"; exit 1; }
python3 "$fw/tools/parade_bake.py" --out "$out/env.h" >/dev/null
grep -q '#define PARADE_SET_NAME "cue"' "$out/env.h" && grep -q '#define PARADE_SCORE2 0' "$out/env.h" || { echo "FAIL: the default set is not the cue shows"; exit 1; }
if PARADE_SET=nope python3 "$fw/tools/parade_bake.py" --out "$out/env.h" >/dev/null 2>&1; then echo "FAIL: bake accepted a set that does not exist"; exit 1; fi

# the bake script: an empty folder gives an empty table that compiles; bad files fail the build
mkdir "$out/empty" "$out/bad"
python3 "$fw/tools/parade_bake.py" "$out/empty" "$out/empty.h" >/dev/null
printf '#include "empty.h"\nint main() { return parade::SONG_COUNT; }\n' > "$out/e.cpp"
"${CXX:-c++}" -std=c++11 -Wall -Wextra -Werror -I"$out" "$out/e.cpp" -o "$out/e" && "$out/e"
bad=0
check_bad() {   # name, json
  rm -f "$out/bad/"*.json
  printf '%s' "$2" > "$out/bad/x.json"
  if python3 "$fw/tools/parade_bake.py" "$out/bad" "$out/bad.h" >/dev/null 2>&1; then echo "FAIL: bake accepted $1"; bad=$((bad + 1)); fi
}
ok='"id":"x","title":"X","durationMs":10000'
check_bad "unsorted cues" "{$ok,\"cues\":[{\"at\":500,\"type\":\"off\"},{\"at\":100,\"type\":\"off\"}]}"
check_bad "unknown effect" "{$ok,\"cues\":[{\"at\":0,\"type\":\"look\",\"effect\":\"nope\"}]}"
check_bad "unknown cue kind" "{$ok,\"cues\":[{\"at\":0,\"type\":\"cue\",\"kind\":\"zap\"}]}"
check_bad "long id" "{\"id\":\"abcdefghijkl\",\"durationMs\":10000,\"cues\":[]}"
check_bad "bad colour" "{$ok,\"cues\":[{\"at\":0,\"type\":\"look\",\"color\":\"#12\"}]}"
check_bad "bad group" "{$ok,\"cues\":[{\"at\":0,\"type\":\"look\",\"speed\":1,\"group\":\"top\"}]}"
check_bad "unsorted beats" "{$ok,\"beats\":[0,500,400],\"cues\":[]}"
check_bad "typo field" "{$ok,\"cues\":[{\"at\":0,\"type\":\"look\",\"efect\":\"fire\"}]}"
check_bad "not JSON" "{$ok,"
check_bad "unknown show effect" "{$ok,\"cues\":[{\"at\":0,\"type\":\"fx\",\"prog\":\"zoom\",\"a\":\"#ff0000\"}]}"
check_bad "fx without colour" "{$ok,\"cues\":[{\"at\":0,\"type\":\"fx\",\"prog\":\"chase\"}]}"
check_bad "fx flag typo" "{$ok,\"cues\":[{\"at\":0,\"type\":\"fx\",\"prog\":\"chase\",\"a\":\"#ff0000\",\"flags\":[\"bounc\"]}]}"
check_bad "fx field on a look" "{$ok,\"cues\":[{\"at\":0,\"type\":\"look\",\"effect\":\"fire\",\"beats\":4}]}"
check_bad "look field on an fx" "{$ok,\"cues\":[{\"at\":0,\"type\":\"fx\",\"prog\":\"chase\",\"a\":\"#ff0000\",\"speed\":1}]}"
check_bad "dark outside a build" "{$ok,\"cues\":[{\"at\":0,\"type\":\"fx\",\"prog\":\"chase\",\"a\":\"#ff0000\",\"dark\":1}]}"
if [ "$bad" -ne 0 ]; then exit 1; fi
echo "parade_bake: empty folder and 15 bad files handled"
