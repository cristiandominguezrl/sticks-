#!/usr/bin/env python3
"""Compares the multiply-adds the ESP32 compiler fuses in firmware 0.9.8's effects and in the current
ones. Usage:
  fma_compare.py <old widening_mul dump> <new widening_mul dump> [--strict]
  fma_compare.py --stub <effects.h> <out.h>   writes effects.h with the approximations' bodies taken out

GCC fuses a * b + c into one madd.s only when every use of the product is an addition in the same
basic block, so moving work out of the pixel loop could change which ones are fused, and with them
the rounding. The host test builds without fusion; this checks the fusion itself. GCC 8 prints a
fused statement as `x = a * b + c`. For every function (an effect's prep counted with the effect),
the fused statements, with variables blanked and constants kept, must be the same in both: none of
0.9.8's may be lost. Effects changed on purpose or new since 0.9.8 (CHANGED) are left out, and so
are the V2 effects (namespace v2): their arithmetic is new, and the simulator checks them within a
tolerance that rounding cannot reach (test/effects); 0.9.8's code that no effect draws any more is
listed, not compared. New ones are allowed only in the approximations (namespace approx, pix::), in
the long stick's inlined copies (flat<>) and in effects that inline an approximation. --strict, for a
build of the stub (no approximation code to inline): nothing may be added either, outside flat<>.
"""
import collections
import os
import re
import sys

FAST_ONLY = re.compile(r'^fx::(approx::|pix::|flat<)')
V2 = re.compile(r'^fx::(flat<fx::)?(v2|kinetic|dark)::')
# effects whose arithmetic was changed on purpose since 0.9.8 (0.9.13: christmas, thanksgiving,
# candle, valentine, newyear; the sparkle helper glint is inlined into them), and those new since
# (livingday, with its helpers): not compared
CHANGED = re.compile(r'christmas|thanksgiving|candle|valentine|newyear|glint|livingday|celebrate')


def parse(path):
    funcs = collections.defaultdict(collections.Counter)
    seen = set()                     # every function in the dump, fused statements or not
    cur = None
    for line in open(path):
        m = re.match(r'^;; Function (\S+)', line)
        if m:
            cur = re.sub(r'^fx098::', 'fx::', m.group(1))
            if cur.endswith('Prep'):
                cur = cur[:-4]
            if cur.endswith('Short'):    # a short stick's copy of the effect (chaseShort)
                cur = cur[:-5]
            seen.add(cur)
            continue
        m = re.match(r'^(\S+) = (\S+) \* (\S+) ([+-]) (\S+);$', line.strip())
        if not m or cur is None or 'MEM' in line:
            continue

        def blank(t):
            t = re.sub(r'\(D\)$', '', t)
            return t if re.match(r'^-?[0-9]', t) else ('-X' if t.startswith('-') else 'X')
        funcs[cur]['%s * %s %s %s' % (blank(m.group(2)), blank(m.group(3)), m.group(4), blank(m.group(5)))] += 1
    return funcs, seen


def stub(src, dst):
    s = open(src).read()
    # the V2 effects stay where they are: point the copy's include at them
    s = s.replace('#include "fx2.h"', '#include "%s"' % os.path.join(os.path.dirname(os.path.abspath(src)), 'fx2.h'))
    s = s.replace('#include "kinetic.h"', '#include "%s"' % os.path.join(os.path.dirname(os.path.abspath(src)), 'kinetic.h'))
    s = s.replace('#include "darkroom.h"', '#include "%s"' % os.path.join(os.path.dirname(os.path.abspath(src)), 'darkroom.h'))
    a, b = s.index('namespace approx {'), s.index('}  // namespace approx')
    decl = ('namespace approx {\nfloat sinCos(float x, bool cosine); float sin(float x); float cos(float x);\n'
            'float exp2(float y); float exp(float x); float log2(float x); float pow(float x, float y);\n'
            'float sqrt(float x); float div(float a, float b);\n'
            'struct Cell { int32_t xi, yi; float a, b, c, d; bool ok; }; float noise2(float x, float y, Cell& k);\n')
    open(dst, 'w').write(s[:a] + decl + s[b:])


def main():
    if sys.argv[1] == '--stub':
        stub(sys.argv[2], sys.argv[3])
        return 0
    strict = '--strict' in sys.argv
    (old, _), (new, newSeen) = parse(sys.argv[1]), parse(sys.argv[2])
    lost = 0
    skipped = sorted(n for n in set(old) | set(new) if CHANGED.search(n))
    # 0.9.8's effects (and helpers) that no effect draws any more: the V2 effects replaced them
    replaced = set(n for n in old if n not in newSeen and not CHANGED.search(n))
    v2 = sorted(n for n in new if V2.match(n))
    for name in sorted(set(old) | set(new)):
        if CHANGED.search(name) or name in replaced or V2.match(name):
            continue
        gone = old[name] - new[name]
        added = new[name] - old[name]
        if gone:
            lost += 1
            print('LOST in %s: %s' % (name, dict(gone)))
        if added and not FAST_ONLY.match(name):
            if strict:
                lost += 1
                print('ADDED in %s: %s' % (name, dict(added)))
            else:
                print('  added in %s (an approximation inlined): %d' % (name, sum(added.values())))
    n_old = sum(sum(v.values()) for k, v in old.items() if not CHANGED.search(k) and k not in replaced)
    kept = sum(sum((old[k] & new[k]).values()) for k in old if not CHANGED.search(k) and k not in replaced)
    if skipped:
        print('  changed on purpose or new since 0.9.8, not compared: %s' % ', '.join(skipped))
    if replaced:
        print('  0.9.8 code no effect draws now (the V2 effects replaced it): %s' % ', '.join(sorted(replaced)))
    if v2:
        print('  V2 functions with fused multiply-adds, checked against the simulator instead: %d' % len(v2))
    print('ESP32 compiler%s: %d of %d fused multiply-adds of 0.9.8 kept, function by function%s' %
          (' (approximations stubbed)' if strict else '', kept, n_old, ', none added' if strict and not lost else ''))
    if lost:
        print('FAILED: fusion changed in %d function(s)' % lost)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
