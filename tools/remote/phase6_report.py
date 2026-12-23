"""Report interleaved NV50 readback tests on the GTA III routes."""
import argparse
import csv
import math
from pathlib import Path
from statistics import mean, median
import sys

import phase3_report as routes
import phase6_profile as profile

ROUTES = ("bridge_active", "street_active")
LABELS = ("normal", "queued", "drained")
PARTS = ("prepare", "kick", "drain", "transfer", "tail")


def layout(data):
    prefix = profile.ROW.unpack_from(data)
    flags = prefix[profile.FIELDS.index("flags")]
    return profile.Both if flags & 0x200 else profile


def select(folder):
    with (folder / "frames.bin").open("rb") as data:
        fmt = layout(data.read(profile.ROW.size))
    return routes.select(folder, fmt)


def blit_cycles(r):
    return r.blit_prepare + r.blit_kick + r.blit_wait


def validate(rows):
    """Validate each interval before grouping it by its ending readback."""
    if len({r.flags & 0x300 for r in rows}) != 1:
        raise ValueError("mixed timing locations")
    if len(rows) < 100:
        raise ValueError("short sample")
    pairs = list(zip(rows, rows[1:]))
    ticks = [(b.tsc - a.tsc) & 0xffffffff for a, b in pairs]
    elapsed = [1000 * (b.qpc - a.qpc) / b.frequency for a, b in pairs]
    if min(elapsed) <= 0 or min(ticks) <= 0:
        raise ValueError("non-monotonic counter")
    rate = sum(ticks) / sum(elapsed)
    for (a, b), cycles, ms in zip(pairs, ticks, elapsed):
        if b.frame != a.frame + 1 or b.mode != profile.MODES[b.frame % 9]:
            raise ValueError(f"missing record or mode mismatch at {b.frame}")
        if abs(cycles / rate - ms) > 0.1 * ms:
            raise ValueError(f"counter discontinuity at {b.frame}")
        if b.flags & 0x200:
            if (not b.flags & 0x100 or blit_cycles(b) > b.transfer or
                    bool(blit_cycles(b)) != (b.mode == 2)):
                raise ValueError(f"invalid staging counters at {b.frame}")
        if (b.copies != 1 or b.bytes != 640 * 480 * 2 or (b.flags & 0xfcff) or
                sum(getattr(b, k) for k in PARTS) > cycles or
                b.wait_copy > b.transfer or b.last == b.marker or
                (b.mode == 0 and b.kick) or (b.mode != 2 and b.drain) or
                (b.mode == 1 and (b.seen not in (1, 2) or b.boundary > b.transfer)) or
                (b.mode != 1 and (b.seen or b.boundary))):
            raise ValueError(f"invalid copy or fence counters at frame {b.frame}: {b}")
    return rate, list(zip(rows[1:], elapsed))


def measure(rows):
    rate, pairs = validate(rows)
    yield from groups(rate, pairs)


def groups(rate, pairs):
    for mode, name in enumerate(LABELS):
        group = [(r, ms) for r, ms in pairs if r.mode == mode]
        frames, intervals = zip(*group)
        slow = math.ceil(len(group) / 100)
        entry = bool(frames[0].flags & 0x100)
        both = bool(frames[0].flags & 0x200)
        location = "both" if both else ("entry" if entry else "copy")
        result = dict(location=location, mode=name,
                      blits=mean(r.flags >> 16 for r in frames) if entry else None,
                      intervals=len(group), fps=1000 / mean(intervals),
                      low1=1000 / mean(sorted(intervals)[-slow:]),
                      draws=mean(r.draws for r in frames), tsc_mhz=rate / 1000)
        for key in (*PARTS, "wait_before", "wait_copy"):
            result[key + "_ms"] = mean(getattr(r, key) for r in frames) / rate
        result["read_ms"] = sum(result[k + "_ms"] for k in PARTS)
        result["wait_ms"] = result["wait_before_ms"] + result["wait_copy_ms"]
        # In queued mode a later fence may already be visible when polled.
        # Keep these frames in all overall timings, omit only their split.
        valid = [r for r in frames if r.seen == 1]
        result["observed"] = len(valid)
        result["missed"] = sum(r.seen == 2 for r in frames)
        sample = valid if mode == 1 else frames
        prior = [r.boundary if mode == 1 else r.drain for r in sample]
        after = [r.transfer - r.boundary if mode == 1 else r.transfer for r in sample]
        for stat in (mean, median):
            for label, values in (("prior", prior), ("after", after)):
                result[stat.__name__ + "_" + label + "_ms"] = (
                    stat(values) / rate if mode and values else None)
        split = both and mode == 2
        for k in ("blit_prepare", "blit_kick", "blit_wait"):
            result[k + "_ms"] = mean(getattr(r, k) for r in frames) / rate if split else None
        result["map_ms"] = mean(r.transfer - blit_cycles(r) for r in frames) / rate if split else None
        yield {k: round(v, 4) if isinstance(v, float) else v for k, v in result.items()}


def breakdown(rows, start):
    """Bin by the end of each interval, preserving the first pair in each bin."""
    rate, pairs = validate(rows)
    bins = {}
    for row, ms in pairs:
        index = (row.tick_ms - start - 200) // 3100
        bins.setdefault(index, []).append((row, ms))
    for index, part in bins.items():
        for metrics in groups(rate, part):
            yield dict(section=index + 1, **metrics)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runs", nargs="+", type=Path)
    parser.add_argument("--full-street", action="store_true",
                        help="Include the attempted vehicle entry and subsequent movement")
    parser.add_argument("--sections", action="store_true", help="Split at 3.1 second boundaries")
    args = parser.parse_args()
    writer = None
    signatures = {}
    for run in args.runs:
        for scene in ROUTES:
            folder = run / scene
            rows, events = select(folder)
            signature = [e[2:] for e in events]
            if signatures.setdefault(scene, signature) != signature:
                raise ValueError(f"input mismatch in {scene}")
            start = int((folder / "route.txt").read_text().splitlines()[0].split()[3])
            if scene == "street_active" and not args.full_street:
                stop, = [min(int(e[1]), int(e[-1])) for e in events if e[2:4] == ["down", "70"]]
                rows = [r for r in rows if r.tick_ms - start < stop]
            results = breakdown(rows, start) if args.sections else measure(rows)
            for metrics in results:
                result = dict(run=run.name, scene=scene, **metrics)
                if writer is None:
                    writer = csv.DictWriter(sys.stdout, list(result), lineterminator="\n")
                    writer.writeheader()
                writer.writerow(result)


if __name__ == "__main__":
    main()
