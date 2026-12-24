"""Break down active GTA III frames measured by the private Mesa DLL."""
import argparse
import csv
import math
from pathlib import Path
import statistics as st
import sys

import phase3_report
import phase10_profile as fmt

ROUTES = ('bridge_active', 'street_active')


def intervals(folder, full=False):
    rows, events = phase3_report.select(folder, fmt)
    start = int((folder/'route.txt').read_text().split()[3])
    if folder.name == ROUTES[1] and not full:
        stop, = [min(int(e[1]), int(e[-1])) for e in events if e[2:4] == ['down', '70']]
        rows = [r for r in rows if r.tick_ms - start < stop]
    clocks = [(b.tsc - a.tsc) & 0xffffffff for a, b in zip(rows, rows[1:])]
    if len(rows) < 2 or rows[0].frequency <= 0 or rows[-1].qpc <= rows[0].qpc:
        raise ValueError('incomplete clock data')
    rate = sum(clocks)*rows[0].frequency / (1000*(rows[-1].qpc-rows[0].qpc))
    if not rate:
        raise ValueError('missing cycle counter')
    samples = []
    for a, b, cycles in zip(rows, rows[1:], clocks):
        dt = (b.qpc - a.qpc)*1000/b.frequency
        if (b.frame != a.frame+1 or b.errors or dt <= 0 or abs(cycles/rate-dt) > .1*dt
                or b.ReadPixels < 1 or b.fast > b.blits or b.checked > 1
                or b.changed > b.checked or b.mode > 3):
            raise ValueError(f'invalid timing or transfer at frame {b.frame}')
        samples.append((b, dt, a.dest))
    return rate, samples


def analyze(folder, full=False, detail=False):
    rate, samples = intervals(folder, full)
    for mode in sorted({r.mode for r, _, _ in samples}):
        group = [(r, t, prev) for r, t, prev in samples if r.mode == mode]
        # Exclude both the snapshot and the following comparison on all paths.
        measured = [(r, t) for r, t, prev in group if r.frame % 47 > 1]
        rows, times = zip(*measured)
        def avg(field):
            return st.mean(getattr(r, field) for r in rows)
        def ms(field):
            return avg(field + '_cycles')/rate
        base = dict(run=folder.parent.name, scene=folder.name, mode=mode)
        if detail:
            for func in sorted(fmt.API, key=ms, reverse=True):
                if avg(func):
                    yield dict(**base, api=func, calls=avg(func), ms=ms(func))
            continue
        times = sorted(times)
        n = len(times)
        frame = st.mean(times)
        gl = sum(ms(f) for f in fmt.API)
        yield dict(**base, frames=n, fps=1000/frame, low1=1000/st.mean(times[-math.ceil(n/100):]),
                   p99=times[math.ceil(.99*n)-1], over50=sum(x > 50 for x in times),
                   frame_ms=frame, gl_ms=gl, outside_gl_ms=frame-gl-ms('output'),
                   calls=sum(avg(f) for f in fmt.API), draws=avg('DrawArrays')+avg('DrawElements'),
                   draw_ms=ms('DrawArrays')+ms('DrawElements'), read_ms=ms('ReadPixels'),
                   wait_ms=ms('wait'), copy_ms=ms('copy'), display_ms=ms('blit'),
                   log_ms=ms('output'), first_gl_ms=(avg('first_cycles')-avg('output_cycles'))/rate,
                   first_draw_ms=avg('first_draw')/rate, last_draw_ms=avg('last_draw')/rate,
                   blits=avg('blits'), fast=avg('fast'), pixels=avg('pixels'),
                   eng2d=avg('eng2d'), eng3d=avg('eng3d'),
                   tracked=len(group), flips=sum(0 < prev == r.front != r.dest and r.dest > 0
                                                for r, t, prev in group),
                   checked=sum(r.checked for r, _, _ in group),
                   changed=sum(r.changed for r, _, _ in group))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('runs', type=Path, nargs='+')
    parser.add_argument('--detail', action='store_true')
    parser.add_argument('--full-street', action='store_true')
    args = parser.parse_args()
    writer = None
    for run in args.runs:
        for route in ROUTES:
            for row in analyze(run/route, args.full_street, args.detail):
                if writer is None:
                    writer = csv.DictWriter(sys.stdout, list(row), lineterminator='\n')
                    writer.writeheader()
                writer.writerow({k:round(v, 5) if isinstance(v, float) else v for k,v in row.items()})


if __name__ == '__main__':
    main()
