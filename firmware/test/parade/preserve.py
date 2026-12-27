"""Compare K1 and the current firmware using the same bench song and host compiler.

Run python3 firmware/test/parade/preserve.py /path/to/k1/firmware
Add --cue-shows with PARADE_SONGS set to include the external FX cues.
"""
import argparse
import os
from pathlib import Path
from subprocess import PIPE, Popen, run
import sys
import struct
from tempfile import TemporaryDirectory

here = Path(__file__).resolve().parent
current = here.parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('baseline', type=Path, help='K1 firmware directory')
parser.add_argument('--cue-shows', action='store_true', help='also compare external cue shows')
args = parser.parse_args()
if (args.baseline / 'src/parade.h').resolve() == (current / 'src/parade.h').resolve():
    parser.error('baseline and current firmware must be different trees')
if args.cue_shows and not os.getenv('PARADE_SONGS'):
    parser.error('--cue-shows requires PARADE_SONGS')

with TemporaryDirectory() as tmp:
    source = ['--set', 'cue', '--out'] if args.cue_shows else [current / 'parade/test-songs']
    run([sys.executable, current / 'tools/parade_bake.py', *source, Path(tmp) / 'parade_data.h'],
        check=True, stdout=PIPE)
    programs = []
    for name, fw in [('before', args.baseline), ('after', current)]:
        path = Path(tmp) / name
        run([os.getenv('CXX', 'c++'), '-std=c++11', '-O2', '-Wall', '-Wextra', '-Werror',
             '-I', tmp, '-I', fw / 'src', here / 'preserve.cpp', '-o', path], check=True)
        programs.append([path, '--cue-shows'] if args.cue_shows else [path])
    record = struct.calcsize('=5if') + 389 * 3 * 4
    with Popen(programs[0], stdout=PIPE) as old, Popen(programs[1], stdout=PIPE) as new:
        offset = 0
        while True:
            a, b = old.stdout.read(record * 16), new.stdout.read(record * 16)
            if a != b:
                first = next((i for i, pair in enumerate(zip(a, b)) if pair[0] != pair[1]), min(len(a), len(b)))
                start = first // record * record
                if len(a) < start + record or len(b) < start + record:
                    raise SystemExit(f'Frame count differs after {(offset + first) // record} frames')
                tag, n, pos, ms = struct.unpack_from('=4i', a, start)
                raise SystemExit(f'Case {tag}, stick {pos}/{n}, {ms} ms differs at byte {first - start}')
            if not a:
                break
            offset += len(a)
        if any([old.wait(), new.wait()]) or not offset or offset % record:
            raise SystemExit(f'Capture failed ({old.returncode}, {new.returncode})')
        print(f'PASS — {offset // record} matching frames ({offset} bytes) including active state, underlying level and RGB')
