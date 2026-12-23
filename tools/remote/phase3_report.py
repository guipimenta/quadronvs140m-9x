"""Offline GTA III route comparison, including elapsed driver timings."""
import argparse
from collections import namedtuple
import csv
from pathlib import Path
import statistics
import sys

import phase1_report
import phase2_report
import phase3_profile as profile

Row = namedtuple("Row", profile.FIELDS)
ROUTES = ("bridge_active", "street_active", "drive_active")


def select(folder, fmt=profile):
    row = Row if fmt is profile else namedtuple("Row", fmt.FIELDS)
    rows = [row(*r) for r in fmt.ROW.iter_unpack((folder/"frames.bin").read_bytes())]
    events = phase2_report.route_marks(folder)
    marks = (folder/"route.txt").read_text().splitlines()
    start, = [int(line.split()[3]) for line in marks if " tick0 " in line]
    sample = [r for r in rows if 200 <= r.tick_ms - start < 18800]
    if not sample or sample[0].tick_ms-start > 400 or sample[-1].tick_ms-start < 18600:
        raise ValueError(f"incomplete window in {folder}")
    if any((r.width, r.height, r.frequency) != (640, 480, sample[0].frequency) for r in sample):
        raise ValueError(f"unexpected resolution or timer change in {folder}")
    return sample, events


def bridge_splits(folder, rows):
    """Keep each interval once, grouped by the time of its last readback."""
    start = int((folder / "route.txt").read_text().splitlines()[0].split()[3])
    groups = [[] for _ in range(6)]
    for a, b in zip(rows, rows[1:]):
        groups[(b.tick_ms - start - 200) // 3100].append((a, b))
    for i, group in enumerate(groups):
        if not group:
            raise ValueError(f"empty bridge segment in {folder}")
        first, last = group[0][0], group[-1][1]
        seconds = (last.qpc - first.qpc) / first.frequency
        ticks = sum((b.tsc - a.tsc) & 0xffffffff for a, b in group)
        yield dict(segment=i + 1, end_ms=200 + (i + 1) * 3100, intervals=len(group),
                   fps=round(len(group) / seconds, 3),
                   draws=round(statistics.mean(b.draws for _, b in group), 3),
                   refresh_ms=round(1000 * seconds * statistics.mean(
                       b.refresh_ticks for _, b in group) / ticks, 4))


def summarize(sample):
    result = phase1_report.summarize(sample)
    ticks = [(b.tsc - a.tsc) & 0xffffffff for a, b in zip(sample, sample[1:])]
    if not min(ticks) or any(r.arrays > r.draws for r in sample):
        raise ValueError("invalid timing or draw counters")
    frames = sample[1:]
    ms = 1000 * (sample[-1].qpc - sample[0].qpc) / sample[0].frequency
    result["tsc_mhz"] = round(sum(ticks) / (1000 * ms), 2)
    # A counter discontinuity or a stalled frame spanning multiple wraps
    # can make the low 32 bits look like a short interval. Check against QPC.
    ticks_per_qpc = sum(ticks) / (sample[-1].qpc - sample[0].qpc)
    for tick, a, b in zip(ticks, sample, frames):
        expected = (b.qpc - a.qpc) * ticks_per_qpc
        if abs(tick - expected) > 0.1 * expected:
            raise ValueError(f"inconsistent timestamp counter at tick {b.tick_ms}")
    for field in ("refresh", "arrays", "submit"):
        cycles = sum(getattr(r, field + "_ticks") for r in frames)
        result[field + "_ms"] = round(ms * cycles / sum(ticks) / len(frames), 4)
    for field in ("reloads", "lookups", "pointers", "arrays"):
        result[field] = round(statistics.mean(getattr(r, field) for r in frames), 3)
    return result


def main(load=select, measure=summarize, description=__doc__):
    parser = argparse.ArgumentParser(description=description)
    parser.add_argument("--bridge-splits", action="store_true",
                        help="show six consecutive 3.1 second windows on the bridge")
    parser.add_argument("runs", type=Path, nargs="+")
    args = parser.parse_args()
    signatures = {}
    writer = None
    for run in args.runs:
        present = {scene for scene in ROUTES if (run / scene).is_dir()}
        if args.bridge_splits:
            present &= {"bridge_active"}
        if not present or (signatures and present != set(signatures)):
            parser.error(f"incomplete or mismatched route folders in {run}")
        for scene in ROUTES:
            folder = run/scene
            if scene not in present:
                continue
            sample, events = load(folder)
            signature = [e[2:] for e in events]
            if signatures.setdefault(scene, signature) != signature:
                raise ValueError(f"different route instructions for {scene}")
            metrics = measure(sample)
            metrics["max_input_error_ms"] = max(abs(int(e[1])-int(e[-1])) for e in events)
            records = bridge_splits(folder, sample) if args.bridge_splits else [metrics]
            for record in records:
                result = dict(run=run.name, scene=scene, **record)
                if writer is None:
                    writer = csv.DictWriter(sys.stdout, fieldnames=list(result), lineterminator="\n")
                    writer.writeheader()
                writer.writerow(result)


if __name__ == "__main__":
    main()
