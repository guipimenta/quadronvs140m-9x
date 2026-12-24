"""Compare time-weighted display throughput against both phase 12 controls."""
from pathlib import Path
import argparse
import csv
import sys

from phase11_report import diff, report
from phase12_confirm import compare, pool


def validate(controls, trials):
    # Validate distinct captures, nominal clocks and identical input schedules
    # across the entire comparison before reporting either scene.
    if len(controls) != 2:
        raise ValueError("two phase 12 controls are required")
    if not trials:
        raise ValueError("a candidate run is required")
    list(compare(controls[0], controls[1:] + trials))


def results(controls, trials):
    validate(controls, trials)
    for scene in ('bridge_active', 'street_active'):
        groups = []
        sections = []
        for runs in (controls, trials):
            times, parts = [], []
            for run in runs:
                row = {}
                times.append(report(run/scene, row, unrounded=True))
                parts.append(row)
            groups.append(times)
            sections.append(parts)
        old, new = groups
        seconds = sum(t['seconds'] for t in old)
        frames = sum(t['frames'] for t in old)
        base = dict(ms=1000*seconds/frames, fps=frames/seconds)
        wins = [sum(all(interval[k] > ref[k] for ref in sections[0])
                    for k in interval) for interval in sections[1]]
        yield dict(scene=scene, baseline_fps=round(base['fps'], 3),
                   **pool(base, new),
                   faster_than_both=sum(wins),
                   sections=len(sections[0][0])*len(new),
                   max_input_delay_ms=max(r['max_input_delay_ms'] for r in new),
                   max_sample_delay_ms=max(r['max_sample_delay_ms'] for r in new))


def section_results(controls, trials):
    """Pool both frames and elapsed time. Keep VxD blit ticks separate."""
    validate(controls, trials)
    for scene in ('bridge_active', 'street_active'):
        groups = []
        for runs in (controls, trials):
            totals = {}
            for run in runs:
                folder = run / scene
                intervals = {}
                report(folder, intervals, unrounded=True)
                with (folder / 'blits.csv').open() as f:
                    records = [{k: int(v) for k, v in r.items()} for r in csv.DictReader(f)]
                if any(not 0 <= r['cycles'] <= 0xffffffff for r in records):
                    raise ValueError(f'{folder}: invalid display blit counter')
                # Only the low word is recorded. Accumulate adjacent deltas
                # before pooling segments. Do not turn TSC ticks into GPU time.
                samples = {r['target']: r for r in records}
                ticks = {records[0]['target']: 0}
                for a, b in zip(records, records[1:]):
                    ticks[b['target']] = ticks[a['target']] + diff(a, b, 'cycles')
                for _, start, stop in intervals:
                    a, b = samples[start], samples[stop]
                    sums = totals.setdefault((start, stop), [0, 0.0, 0])
                    sums[0] += diff(a, b, 'count')
                    sums[1] += (b['qpc0'] + b['qpc1'] - a['qpc0'] - a['qpc1']) / (2*a['frequency'])
                    sums[2] += ticks[stop] - ticks[start]
            groups.append(totals)
        old, new = groups
        for (start, stop), (count, seconds, ticks) in new.items():
            base_count, base_seconds, base_ticks = old[start, stop]
            if min(count, base_count) <= 0:
                raise ValueError(f'{scene}: no display transfers in section at {start} ms')
            ms = seconds * 1000 / count
            yield dict(scene=scene, start_ms=start, end_ms=stop,
                       baseline_frames=base_count, frames=count,
                       baseline_fps=round(base_count/base_seconds, 3),
                       fps=round(count/seconds, 3),
                       saved_ms=round(base_seconds*1000/base_count - ms, 4),
                       gap60_ms=round(max(0, ms - 1000/60), 4),
                       baseline_blit_ticks=round(base_ticks/base_count),
                       blit_ticks=round(ticks/count))


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--sections', action='store_true', help='pool matched route sections')
    cli.add_argument('phase12', type=Path)
    cli.add_argument('trials', nargs='+', type=Path)
    args = cli.parse_args()
    summarize = section_results if args.sections else results
    rows = list(summarize([args.phase12/'c', args.phase12/'d'], args.trials))
    writer = csv.DictWriter(sys.stdout, rows[0].keys(), lineterminator='\n')
    writer.writeheader()
    writer.writerows(rows)
