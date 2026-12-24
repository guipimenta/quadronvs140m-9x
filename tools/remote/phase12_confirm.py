"""Compare repeated active play with one control using the T61 display counters."""
import argparse
import csv
from pathlib import Path
import sys

import phase10_clock
from phase11_report import report, route_marks


def pool(control, trials):
    # Weight by elapsed time. Averaging the rates can overweight a short run.
    frames = sum(v['frames'] for v in trials)
    seconds = sum(v['seconds'] for v in trials)
    if not frames or seconds <= 0:
        raise ValueError('no timed transfers')
    ms = 1000 * seconds / frames
    return dict(runs=len(trials), frames=frames, seconds=round(seconds, 4),
                fps=round(frames / seconds, 3), ms=round(ms, 4),
                gain_pct=round((frames / seconds / control['fps'] - 1) * 100, 2),
                saved_ms=round(control['ms'] - ms, 4),
                gap60_ms=round(max(0, ms - 1000 / 60), 4),
                gap100_ms=round(max(0, ms - 10), 4))


def compare(control, trials):
    roots = [control, *trials]
    if not trials or len(set(p.resolve() for p in roots)) != len(roots):
        raise ValueError('use distinct paths for the control and each trial')
    clocks = [phase10_clock.decode((root/'clocks.txt').read_text()) for root in roots]
    if any(c != clocks[0] for c in clocks):
        raise ValueError('nominal clock settings changed')
    for scene in ('bridge_active', 'street_active'):
        runs, sections, inputs, seen = [], [], [], set()
        for root in roots:
            folder = root/scene
            samples = (folder/'blits.csv').read_text()
            if samples in seen:
                raise ValueError('duplicate transfer recording')
            seen.add(samples)
            sections.append({})
            runs.append(report(folder, sections[-1], unrounded=True))
            inputs.append([e[2:] for e in route_marks(folder)])
        if any(seq != inputs[0] for seq in inputs):
            raise ValueError('route inputs changed')
        wins = [sum(s[key] > fps for key, fps in sections[0].items())
                for s in sections[1:]]
        yield dict(route=scene, control_fps=round(runs[0]['fps'], 3),
                   **pool(runs[0], runs[1:]),
                   sections_per_run=len(sections[0]),
                   faster_in_all_runs=sum(all(s[k] > fps for s in sections[1:])
                                          for k, fps in sections[0].items()),
                   faster_sections=sum(wins))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('control', type=Path)
    parser.add_argument('trials', type=Path, nargs='+')
    args = parser.parse_args()
    data = list(compare(args.control, args.trials))
    writer = csv.DictWriter(sys.stdout, list(data[0]), lineterminator='\n')
    writer.writeheader()
    writer.writerows(data)
