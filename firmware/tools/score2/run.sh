#!/bin/sh
# Writes the shows (score2) of a playlist and checks the stick's drawing against the Composer.
#
#   sh run.sh            every song of the playlist -> firmware/parade/composer-scores/<id>.json,
#                        packed sizes. tools/parade_bake.py packs them into the firmware at the
#                        next build made with PARADE_SET=composer (firmware/parade/README.md).
#   sh run.sh check      also renders the songs that name a Composer score in the Composer and
#                        with the stick's code, with the numbers and side-by-side pictures (out/)
#   LEAN=1 sh run.sh     the same with coarser level curves (see lib.mjs), about a fifth fewer bytes
#
# The playlist and any hand-written scores are yours and stay out of this repository: they live in
# tools/score2/personal/, which git ignores.
#
#   personal/playlist.tsv   one song per line, tab-separated, in playing order:
#                           id, analysis file (the name before .features.json), title, score,
#                           hue (a number, or - to take it from the song's key),
#                           Composer score file (only for "check"; may be left out)
#                           Lines starting with # are skipped. The phone matches music to songs by
#                           title and keeps the queue by id. The ids sort into the playing order,
#                           which is the order the stick lists them in.
#   personal/<score>.mjs    a hand-written score, named in the playlist's score column with - for
#                           _ (my-song -> personal/my_song.mjs). "starter" is the automatic one.
#
# Reads song analyses from the folder FEATURES and, for "check" only, the Composer's engine and
# scores from STAGE (the Composer's app/stage folder), which it never writes to. Writes only into
# firmware/parade/composer-scores/, firmware/src/score2_*.inc and tools/score2/out/. Nothing is
# flashed or sent.
set -e
cd "$(dirname "$0")"
PLAYLIST="${PLAYLIST:-personal/playlist.tsv}"
[ -n "$FEATURES" ] || { echo "set FEATURES to the folder of <song>.features.json files"; exit 2; }
[ -f "$PLAYLIST" ] || { echo "no playlist at $PLAYLIST (see the top of this file)"; exit 2; }
NEXT="${PARADE_SONGS:-../../parade}/composer-scores"
mkdir -p out "$NEXT"
python3 s2pack.py --tables
c++ -std=c++11 -O2 -Wall -Wextra s2_host.cpp -o out/s2_host

TAB="$(printf '\t')"
LIST=""
# Each song's colours start from the song played before it: the stick knows which that was.
while IFS="$TAB" read -r id track title score hue ref; do
  case "$id" in ''|'#'*) continue ;; esac
  [ "$hue" = "-" ] && hue=""
  node compile.mjs --features "$FEATURES" --track "$track" --id "$id" --title "$title" --score "$score" ${hue:+--hue "$hue"} ${LEAN:+--lean} --out "$NEXT"
  python3 s2pack.py "$NEXT/$id.json" "out/$id.s2b" > /dev/null
  LIST="$LIST $NEXT/$id.json"
done < "$PLAYLIST"
python3 s2pack.py --sizes $LIST

if [ "$1" = check ]; then
  [ -n "$STAGE" ] || { echo "set STAGE to the Composer's app/stage folder"; exit 2; }
  while IFS="$TAB" read -r id track title score hue ref; do
    case "$id" in ''|'#'*) continue ;; esac
    [ -n "$ref" ] || continue
    node compile.mjs --features "$FEATURES" --track "$track" --id "$id" --title "$title" --score "$score" --exact --out out > /dev/null
    python3 s2pack.py "out/$id.exact.json" "out/$id.exact.s2b" > /dev/null
    ./out/s2_host frames "out/$id.exact.s2b" "out/$id.exact.frames" > /dev/null
    ./out/s2_host frames "out/$id.s2b" "out/$id.bike.frames" > /dev/null
    node ref_render.mjs --stage "$STAGE" --features "$FEATURES/$track.features.json" --score "$STAGE/scores/$ref" --out "out/$id.ref.frames" 2> /dev/null > /dev/null
    echo "== $id: the Composer's score (C) against the prototype drawing the same score (S)"
    python3 compare.py stats "out/$id.ref.frames" "out/$id.exact.frames" --sections "out/$id.exact.json"
    python3 compare.py pair "out/$id.ref.frames" "out/$id.exact.frames" "out/$id.composer-vs-stick.png"
    python3 compare.py pair "out/$id.ref.frames" "out/$id.bike.frames" "out/$id.composer-vs-bike.png"
    ./out/s2_host bench "out/$id.s2b"
  done < "$PLAYLIST"
fi
