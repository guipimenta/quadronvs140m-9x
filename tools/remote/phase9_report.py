"""Report CPU and frame costs for the NV50 client vertex stream experiments."""
import argparse
import csv
import math
from pathlib import Path
import statistics
import sys

import phase3_report
import phase9_profile as profile

ROUTES = ('bridge_active', 'street_active')
LABELS = ('original', 'shared', 'stream', 'shared16')


def select(folder):
    rows, events = phase3_report.select(folder, profile)
    for r in rows:
        if (r.errors or r.mode >= len(LABELS) or r.frequency <= 0
                or (r.mode == 0 and (r.saved or r.groups or r.checks))
                or (r.mode != 2 and r.non_temporal)
                or r.non_temporal > r.uploaded or r.groups > r.copies
                or (r.checks if r.frame % 61 else r.checks < 2*r.groups)):
            raise ValueError(f'invalid upload or byte mismatch at frame {r.frame}')
    return rows, events


def summarize(group, rate):
    for mode, label in enumerate(LABELS):
        samples = [(r, t) for r, t in group if r.mode == mode]
        if not samples:
            continue
        rows, times = zip(*samples)
        times = sorted(times)
        count = len(times)
        result = dict(mode=label, intervals=count, fps=1000/statistics.mean(times),
                      low1=1000/statistics.mean(times[-math.ceil(count / 100):]),
                      ms=statistics.mean(times), p99=times[math.ceil(count * .99)-1],
                      over50=sum(t > 50 for t in times))
        for key in ('draws', 'fifo', 'changes', 'copies', 'groups', 'uploaded', 'saved', 'non_temporal'):
            result[key] = statistics.mean(getattr(r, key) for r in rows)
        for key in ('draw', 'validate', 'refs', 'read', 'copy'):
            result[key + '_ms'] = statistics.mean(getattr(r, key + '_cycles') for r in rows) / rate
        yield {k: round(v, 4) if isinstance(v, float) else v for k, v in result.items()}


def paired(groups):
    # Align observations by complete 16-frame trace blocks. Each path gets
    # four samples per block (eight for a two-way repeat). A positive delta means extra time per frame.
    modes = sorted(set(row.mode for block in groups.values() for row, dt in block))
    if modes not in ([0, 1], [0, 1, 2, 3]):
        raise ValueError('unexpected set of active modes')
    differences = {LABELS[i]: [] for i in modes[1:]}
    for block in groups.values():
        if len(block) != 16:
            continue
        means = []
        for mode in modes:
            times = [dt for row, dt in block if row.mode == mode]
            if len(times) != 16 // len(modes):
                raise ValueError('unbalanced block')
            means.append(statistics.mean(times))
        for label, t in zip(differences, means[1:]):
            differences[label].append(t - means[0])
    for label, delta in differences.items():
        if not delta:
            raise ValueError('no complete paired blocks')
        yield dict(mode=label, blocks=len(delta), faster=sum(d < 0 for d in delta),
                   mean_delta_ms=round(statistics.mean(delta), 4),
                   median_delta_ms=round(statistics.median(delta), 4))


def timed_intervals(folder, full=False, keep_checks=False):
    rows, events = select(folder)
    start = int((folder/'route.txt').read_text().split()[3])
    if folder.name == 'street_active' and not full:
        stop, = [min(int(e[1]), int(e[-1])) for e in events if e[2:4] == ['down', '70']]
        rows = [r for r in rows if r.tick_ms - start < stop]
    if len(rows) < 2 or rows[-1].qpc <= rows[0].qpc:
        raise ValueError('missing or invalid timing interval')
    ms = 1000 * (rows[-1].qpc - rows[0].qpc) / rows[0].frequency
    rate = sum((b.tsc-a.tsc) & 0xffffffff for a, b in zip(rows, rows[1:])) / ms
    samples = []
    for a, b in zip(rows, rows[1:]):
        dt = 1000 * (b.qpc - a.qpc) / b.frequency
        cycles = (b.tsc - a.tsc) & 0xffffffff
        if (b.frame != a.frame + 1 or dt <= 0 or not rate or abs(cycles/rate - dt) > .1 * dt
                or b.mode >= len(LABELS) or b.validate_cycles > b.draw_cycles
                or b.fifo > b.draws or b.changes > b.draws or b.read_cycles > cycles):
            raise ValueError(f'bad interval {b}')
        # Sampling copies data back for comparison. Exclude the full
        # scheduled cadence even on the control path for equal treatment.
        if keep_checks or b.frame % 61:
            samples.append((b, dt))
    return start, rate, samples


def pooled(runs, name, full=False):
    # Group within each route and compare the original and shared paths.
    # Never count the interval between processes.
    paths = {label: [] for label in LABELS[:2]}
    for run in runs:
        _, _, group = timed_intervals(run/name, full)
        for row, dt in group:
            if row.mode < 2:
                paths[LABELS[row.mode]].append(dt)
    for label, times in paths.items():
        times.sort()
        n = len(times)
        worst = math.ceil(n / 100)
        yield dict(runs='+'.join(r.name for r in runs), scene=name, mode=label, n=n,
                   fps=round(1000/statistics.mean(times), 4),
                   low1=round(1000/statistics.mean(times[-worst:]), 4),
                   p95=round(times[math.ceil(.95*n)-1], 4),
                   p99=round(times[math.ceil(.99*n)-1], 4),
                   over50=sum(dt > 50 for dt in times))


def measure(folder, full=False, sections=False, blocks=False, keep_checks=False):
    start, rate, samples = timed_intervals(folder, full, keep_checks)
    groups = {}
    for b, dt in samples:
        section = 1 + (b.tick_ms-start-200)//3100 if sections else 0
        groups.setdefault(b.frame // 16 if blocks else section, []).append((b, dt))
    if blocks:
        for result in paired(groups):
            yield dict(run=folder.parent.name, scene=folder.name, **result)
        return
    for section, group in groups.items():
        for result in summarize(group, rate):
            yield dict(run=folder.parent.name, scene=folder.name, section=section, **result)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('runs', nargs='+', type=Path)
    detail = p.add_mutually_exclusive_group()
    detail.add_argument('--sections', action='store_true')
    detail.add_argument('--blocks', action='store_true')
    detail.add_argument('--pool', action='store_true')
    detail.add_argument('--keep-checks', action='store_true')
    p.add_argument('--full-street', action='store_true')
    args = p.parse_args()
    if args.pool:
        batches = (pooled(args.runs, name, args.full_street) for name in ROUTES)
    else:
        batches = (measure(run/name, args.full_street, args.sections, args.blocks, args.keep_checks)
                   for run in args.runs for name in ROUTES)
    writer = None
    for batch in batches:
        for result in batch:
            if writer is None:
                writer = csv.DictWriter(sys.stdout, list(result), lineterminator='\n')
                writer.writeheader()
            writer.writerow(result)


if __name__ == '__main__':
    main()
