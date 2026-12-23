"""GTA III route report from phase1_profile.py's log and gdrive.txt.

The input trace must be: wait 15000 down w wait 12000 up w wait 3500.
The fixed 200 ms margins keep key transitions out of the samples. No
outlier removal. Time is measured at the end of GL color readback.
"""
import argparse
import csv
from collections import namedtuple
import math
from pathlib import Path
import statistics as st
import sys

from phase1_profile import ROW, FIELDS

Row = namedtuple("Row", FIELDS)


def summarize(rows):
    times = [1000 * (b.qpc - a.qpc) / b.frequency for a, b in zip(rows, rows[1:])]
    if len(times) < 100 or min(times) <= 0:
        raise ValueError("missing or invalid readback intervals")
    times.sort()
    frames = rows[1:]
    worst = math.ceil(len(times) / 100)
    data = dict(intervals=len(times), fps=1000/st.mean(times),
                low1=1000/st.mean(times[-worst:]))
    for percent in (50, 95, 99, 100):
        data[f"p{percent}_ms"] = times[math.ceil(len(times)*percent/100)-1]
    data["over50"] = sum(t > 50 for t in times)
    data["readback_ms"] = st.mean(1000*r.readback_ticks/r.frequency for r in frames)
    for field in ("draws", "uploads", "updates", "combines"):
        data[field] = st.mean(getattr(r, field) for r in frames)
    data["skip_pct"] = 100*(1-data["combines"]/data["updates"]) if data["updates"] else 0
    return {key: round(value, 3) for key, value in data.items()}


def windows(folder):
    events = {}
    for line in (folder / "route.txt").read_text().splitlines():
        if not line.startswith("E "):
            continue
        _, ms, action, *arg = line.split()
        if action == "tick0":
            events["start"] = int(arg[0])
        elif arg == ["w"] and action in ("down", "up"):
            events[action] = events["start"] + float(ms)
    if abs(events["down"] - events["start"] - 15000) > 150 or abs(events["up"] - events["down"] - 12000) > 150:
        raise ValueError("unexpected input route")
    rows = [Row(*r) for r in ROW.iter_unpack((folder / "frames.bin").read_bytes())]
    for label, start, end in (("standing", events["start"], events["down"]),
                              ("walking", events["down"], events["up"])):
        sample = [r for r in rows if start + 200 <= r.tick_ms <= end - 200]
        if not sample or sample[0].tick_ms > start + 400 or sample[-1].tick_ms < end - 400:
            raise ValueError(f"{folder}: incomplete {label} sample")
        if any((r.width, r.height) != (640, 480) or r.frequency != sample[0].frequency for r in sample):
            raise ValueError("resolution or counter changed")
        yield label, sample


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path, nargs="+")
    args = parser.parse_args()
    writer = None
    for folder in args.folder:
        for label, sample in windows(folder):
            result = dict(run=folder.name, scene=label, **summarize(sample))
            if writer is None:
                writer = csv.DictWriter(sys.stdout, fieldnames=list(result), lineterminator="\n")
                writer.writeheader()
            writer.writerow(result)


if __name__ == "__main__":
    main()
