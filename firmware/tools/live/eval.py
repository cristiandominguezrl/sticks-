#!/usr/bin/env python3
"""Scores the two listening engines against songs whose beats are known (the show analysis).

  python3 tools/live/eval.py <beat_eval binary> <pcm folder> <features folder> [song ids...]

For each song and engine: the share of the song's beats that had a beat of the engine's within
70 ms (hit), the share of the engine's beats that were on one of the song's (right), how long until
the first run of 8 right beats in a row (lock), and the longest stretch of song with no right beat.
A beat on the off-beat or at double/half time counts as wrong.
"""
import bisect, json, os, subprocess, sys

TOL = 70

def score(mine, truth):
    if not mine:
        return 0, 0, None, None
    hit = sum(1 for t in truth if (lambda i: min(abs(mine[j] - t) for j in (i - 1, i) if 0 <= j < len(mine)))(bisect.bisect_left(mine, t)) <= TOL)
    ok = []
    for m in mine:
        i = bisect.bisect_left(truth, m)
        ok.append(min(abs(truth[j] - m) for j in (i - 1, i) if 0 <= j < len(truth)) <= TOL)
    lock, run = None, 0
    for m, o in zip(mine, ok):
        run = run + 1 if o else 0
        if run == 8:
            lock = m; break
    good = [m for m, o in zip(mine, ok) if o]
    gap = max((b - a for a, b in zip([truth[0]] + good, good + [truth[-1]])), default=None)
    return hit / len(truth), sum(ok) / len(mine), lock, gap

def main():
    binary, pcm, feats = sys.argv[1:4]
    ids = sys.argv[4:] or sorted(f[:-4] for f in os.listdir(pcm) if f.endswith(".pcm"))
    tot = {"old": [0, 0], "new": [0, 0]}
    print(f"{'song':34} {'engine':6} {'hit':>5} {'right':>6} {'lock s':>7} {'gap s':>6} {'beats':>6}")
    for sid in ids:
        d = json.load(open(os.path.join(feats, sid + ".features.json")))
        truth = [float(b) for b in d["beatsMs"]]
        out = subprocess.run([binary], stdin=open(os.path.join(pcm, sid + ".pcm"), "rb"), capture_output=True, text=True).stdout
        for eng in ("old", "new"):
            mine = sorted(float(l.split()[1]) for l in out.splitlines() if l.startswith(eng + " "))
            h, r, lock, gap = score(mine, truth)
            tot[eng][0] += h; tot[eng][1] += r
            print(f"{sid[:34]:34} {eng:6} {h:5.2f} {r:6.2f} {(lock or 0) / 1000:7.1f} {(gap or 0) / 1000:6.1f} {len(mine):6d}")
    n = len(ids)
    for eng in ("old", "new"):
        print(f"mean {eng}: hit {tot[eng][0] / n:.3f} right {tot[eng][1] / n:.3f}")

main()
