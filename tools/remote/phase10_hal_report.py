"""Within-game timing for the private sampler HAL with stock Mesa 3132."""
import argparse
import csv
import math
from pathlib import Path
import statistics
import sys

import phase3_report
import phase10_hal as fmt
from phase10_report import ROUTES


def select(folder, full=False):
    rows, events = phase3_report.select(folder, fmt)
    start = int((folder/'route.txt').read_text().split()[3])
    if folder.name == ROUTES[1] and not full:
        stop, = [min(int(e[1]), int(e[-1])) for e in events if e[2:4] == ['down', '70']]
        rows = [r for r in rows if r.tick_ms - start < stop]
    result = []
    for a, b in zip(rows, rows[1:]):
        if (b.frequency <= 0 or b.frame != a.frame+1 or b.qpc <= a.qpc or
                not 0 <= b.readback_ticks <= b.qpc-a.qpc or
                b.mode != (fmt.ORDER[b.frame % 16] ^ ((b.frame >> 4) & 1)) or
                (not b.mode and (b.defaults or b.filters or b.texgen))):
            raise ValueError(f'invalid sampler measurement at frame {b.frame}')
        result.append((b, 1000*(b.qpc-a.qpc)/b.frequency))
    if {b.mode for b,t in result} != {0,1}:
        raise ValueError('missing comparison path')
    return result


def blocks(samples):
    groups = {}
    for row, dt in samples:
        groups.setdefault(row.frame // 16, [[], []])[row.mode].append(dt)
    return [statistics.mean(b) - statistics.mean(a)
            for a,b in groups.values() if len(a) == len(b) == 8]


def report(runs, route, full=False):
    sets = [select(run/route, full) for run in runs]
    deltas = [dt for s in sets for dt in blocks(s)]
    if not deltas:
        raise ValueError('no complete 16-frame blocks')
    for mode in (0,1):
        rows, times = zip(*[(r,t) for s in sets for r,t in s if r.mode == mode])
        n = len(rows)
        times = sorted(times)
        avg = statistics.mean
        frame = avg(times)
        result = dict(run='+'.join(run.name for run in runs), scene=route,
                      path=('original', 'sampler')[mode], frames=n, fps=1000/frame,
                      low1=1000/avg(times[-math.ceil(n/100):]), ms=frame,
                      p95=times[math.ceil(n*.95)-1], p99=times[math.ceil(n*.99)-1],
                      over50=sum(t>50 for t in times),
                      read_ms=avg(1000*r.readback_ticks/r.frequency for r in rows))
        for f in ('draws','uploads','updates','combines','defaults','filters','texgen'):
            result[f] = avg(getattr(r,f) for r in rows)
        result.update(blocks=len(deltas), faster=sum(t<0 for t in deltas) if mode else '',
                      delta_ms=avg(deltas) if mode else '')
        yield {k:round(v,5) if isinstance(v,float) else v for k,v in result.items()}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('runs', type=Path, nargs='+')
    p.add_argument('--full-street', action='store_true')
    p.add_argument('--pool', action='store_true')
    args = p.parse_args()
    writer = None
    for runs in ([args.runs] if args.pool else [[r] for r in args.runs]):
        for route in ROUTES:
            for row in report(runs, route, args.full_street):
                if writer is None:
                    writer = csv.DictWriter(sys.stdout, list(row), lineterminator='\n')
                    writer.writeheader()
                writer.writerow(row)


if __name__ == '__main__':
    main()
