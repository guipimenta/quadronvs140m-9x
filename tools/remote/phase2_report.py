"""Report Direct3D readback intervals from the T61 Phase 2 experiments."""
import argparse
from collections import namedtuple
import csv
from pathlib import Path
import statistics
import sys

import phase1_report
import phase2_profile


def route_marks(folder):
    """Verify complete press/release pairs. Keep late events visible in the report."""
    marks = (folder / "route.txt").read_text().splitlines()
    events = [line.split() for line in marks if " target " in line]
    counts = {"bridge_active": 26, "street_active": 22, "drive_active": 24}
    if len(events) != counts[folder.name] or int(marks[-1].split()[1]) < 19000:
        raise ValueError(f"incomplete route in {folder}")
    held = set()
    for _, _, action, key, _, _ in events:
        if action == "down" and key not in held:
            held.add(key)
        elif action == "up" and key in held:
            held.remove(key)
        else:
            raise ValueError(f"unbalanced key in {folder}")
    if held:
        raise ValueError(f"unreleased key in {folder}")
    return events


def select(folder, candidate):
    fmt = phase2_profile if candidate else phase1_report
    row = namedtuple("Row", fmt.FIELDS)
    rows = [row(*data) for data in fmt.ROW.iter_unpack((folder/"frames.bin").read_bytes())]
    if folder.name == "replay":
        # Select a fixed-size steady-state window of completed scene readbacks.
        sample = [r for r in rows if r.draws == 239][-192:]
        if len(sample) != 192 or sample != rows[-192:]:
            raise ValueError(f"incomplete replay in {folder}")
        size = (640, 480)
    else:
        marks = (folder/"route.txt").read_text().splitlines()
        start, = [int(line.split()[3]) for line in marks if " tick0 " in line]
        end = 14800
        if folder.name.endswith("_active"):
            route_marks(folder)
            end = 18800
        sample = [r for r in rows if 200 <= r.tick_ms-start < end]
        if not sample or sample[0].tick_ms-start > 400 or sample[-1].tick_ms-start < end-200:
            raise ValueError(f"incomplete sample in {folder}")
        size = (800, 600) if folder.name == "level" else (640, 480)
    if any((r.width, r.height) != size or r.frequency != sample[0].frequency for r in sample):
        raise ValueError(f"unexpected resolution or timer change in {folder}")
    return sample


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runs", type=Path, nargs="+", help="A = 3128, remaining folders = candidates")
    args = parser.parse_args()
    writer = None
    for run in args.runs:
        for scene in ("menu", "level", "half_life", "replay", "bridge_active", "street_active", "drive_active"):
            folder = run / scene
            if not folder.exists():
                continue
            candidate = run.name != "A"
            sample = select(folder, candidate)
            result = dict(run=run.name, scene=scene, **phase1_report.summarize(sample))
            for field in phase2_profile.FIELDS[-4:]:
                result[field] = round(statistics.mean(getattr(r, field) for r in sample[1:]), 3) if candidate else 0
            result["max_input_error_ms"] = ""
            if scene.endswith("_active"):
                events = route_marks(folder)
                result["max_input_error_ms"] = max(abs(int(e[1])-int(e[-1])) for e in events)
                if candidate:
                    baseline = args.runs[0] / scene
                    if args.runs[0].name == "A" and baseline.exists():
                        def signature(events):
                            return [event[2:] for event in events]
                        if signature(events) != signature(route_marks(baseline)):
                            raise ValueError(f"different route instructions for {scene}")
            if writer is None:
                writer = csv.DictWriter(sys.stdout, fieldnames=list(result), lineterminator="\n")
                writer.writeheader()
            writer.writerow(result)


if __name__ == "__main__":
    main()
