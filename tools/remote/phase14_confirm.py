"""Compare a single tested DLL pair against the corrected phase 13 builds."""
import argparse
import csv
from pathlib import Path
import sys

from phase11_report import diff
from phase12_confirm import pool
from phase13_report import results, section_results, validate


def full_street(controls, trials):
    # Existing route validation checks all samples, including those after F.
    validate(controls, trials)
    def span(run):
        path = run/'street_active'/'blits.csv'
        with path.open() as f:
            rows = [{k: int(v) for k, v in row.items()} for row in csv.DictReader(f)]
        a, b = rows[0], rows[-1]
        seconds = (b['qpc0'] + b['qpc1'] - a['qpc0'] - a['qpc1']) / (2*a['frequency'])
        frames = diff(a, b, 'count')
        if (not frames or b['elapsed'] - b['target'] > 100 or
                abs(seconds - (b['elapsed'] - a['elapsed'])/1000) > .1):
            raise ValueError(f'{path}: invalid full street interval')
        return dict(frames=frames, seconds=seconds)

    old = [span(run) for run in controls]
    fps = sum(r['frames'] for r in old) / sum(r['seconds'] for r in old)
    yield dict(scene='street_with_entry', baseline_fps=round(fps, 3),
               **pool(dict(fps=fps, ms=1000/fps), [span(run) for run in trials]))


def compare(folder, names, sections=False, full=False):
    with (folder/'builds.csv').open() as f:
        builds = list(csv.DictReader(f))
    if not names or len(names) != len(set(names)):
        raise ValueError('provide distinct test runs')
    selected = [r for r in builds if r['run'] in names]
    if sorted(r['run'] for r in selected) != sorted(names):
        raise ValueError('missing or duplicate build record')
    if any(r['instrumented'] != 'no' for r in selected):
        raise ValueError('exclude profiling builds from release-speed comparisons')
    if len({(r['mesa_sha256'], r['hal_sha256']) for r in selected}) != 1:
        raise ValueError('different DLL pairs cannot be pooled')
    controls = [folder.parent/'phase13'/name for name in ('p13c', 'p13d')]
    report = full_street if full else section_results if sections else results
    return list(report(controls, [folder/name for name in names]))


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    group = cli.add_mutually_exclusive_group()
    group.add_argument('--sections', action='store_true')
    group.add_argument('--full-street', action='store_true')
    cli.add_argument('folder', type=Path)
    cli.add_argument('runs', nargs='+')
    args = cli.parse_args()
    rows = compare(args.folder, args.runs, args.sections, args.full_street)
    writer = csv.DictWriter(sys.stdout, rows[0].keys(), lineterminator='\n')
    writer.writeheader()
    writer.writerows(rows)
