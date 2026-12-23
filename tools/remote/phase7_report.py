"""Compare CPU frame intervals by readback path using the same GTA III input windows."""
import argparse
import csv
import math
from pathlib import Path
import statistics as st
import sys

import phase3_report as routes
import phase7_profile as profile

ROUTES = ("bridge_active", "street_active")
LABELS = ("original", "reuse", "linear")


def select(folder):
    return routes.select(folder, profile)


def window(folder, full):
    rows, events = select(folder)
    t0 = int((folder / 'route.txt').read_text().split()[3])
    if folder.name == 'street_active' and not full:
        stop, = [min(int(e[1]), int(e[-1])) for e in events if e[2:4] == ['down', '70']]
        rows = [r for r in rows if r.tick_ms - t0 < stop]
    return rows, events, t0


def intervals(rows):
    pairs = list(zip(rows, rows[1:]))
    ms = [1000 * (b.qpc - a.qpc) / b.frequency for a, b in pairs]
    cycles = [(b.tsc - a.tsc) & 0xffffffff for a, b in pairs]
    if not pairs or min(ms) <= 0 or min(cycles) <= 0:
        raise ValueError("invalid timer")
    rate = sum(cycles) / sum(ms)
    for (a, b), t, c in zip(pairs, ms, cycles):
        if b.frame != a.frame + 1 or abs(c / rate - t) > t * .1 or b.read_cycles > c:
            raise ValueError(f"discontinuous trace at {b.frame}")
        if b.errors or b.mode >= len(LABELS) or b.mode != b.path or b.pitch != 1280:
            raise ValueError(f"unexpected path or color mismatch at {b}")
    return [(b, t) for (_, b), t in zip(pairs, ms)], rate


def report(pairs, rate, keep_checks=False):
    for mode, label in enumerate(LABELS):
        all_rows = [(r, dt) for r, dt in pairs if r.mode == mode]
        if not all_rows:
            continue
        sample = [(r, dt) for r, dt in all_rows if keep_checks or not r.check]
        rows, times = zip(*sample)
        avg = st.mean(times)
        worst = math.ceil(len(times) / 100)
        result = dict(path=label, intervals=len(times), checks=sum(r.check for r, _ in all_rows),
                      fps=1000 / avg, low1=1000 / st.mean(sorted(times)[-worst:]),
                      frame_ms=avg, p99_ms=sorted(times)[math.ceil(.99 * len(times)) - 1],
                      over50=sum(t > 50 for t in times), draws=st.mean(r.draws for r in rows),
                      addresses=len(set(r.address for r in rows)))
        for key in ("read", "map", "wait"):
            result[key + "_ms"] = st.mean(getattr(r, key + "_cycles") for r in rows) / rate
        yield {k: round(v, 4) if isinstance(v, float) else v for k, v in result.items()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runs", nargs="+", type=Path)
    parser.add_argument("--full-street", action="store_true")
    parser.add_argument("--sections", action="store_true")
    parser.add_argument("--keep-checks", action="store_true")
    args = parser.parse_args()
    signatures = {}
    writer = None
    for run in args.runs:
        for scene in ROUTES:
            rows, events, t0 = window(run / scene, args.full_street)
            signature = [e[2:] for e in events]
            if signatures.setdefault(scene, signature) != signature:
                raise ValueError("different input sequences")
            pairs, rate = intervals(rows)
            groups = {}
            for r, dt in pairs:
                key = 1 + (r.tick_ms - t0 - 200) // 3100 if args.sections else 0
                groups.setdefault(key, []).append((r, dt))
            for section, group in groups.items():
                for metrics in report(group, rate, args.keep_checks):
                    result = dict(run=run.name, scene=scene, section=section, **metrics)
                    if writer is None:
                        writer = csv.DictWriter(sys.stdout, list(result), lineterminator="\n")
                        writer.writeheader()
                    writer.writerow(result)


if __name__ == '__main__':
    main()
