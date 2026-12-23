"""GTA III on the T61. Separate color readback stalls from other GPU waits."""
import sys

import phase4_report as p4
import phase5_profile as profile

ROUTES = p4.ROUTES


def select(folder):
    return p4.p3.select(folder, profile)


def summarize(sample):
    result = p4.summarize(sample, profile)
    for row in sample[1:]:
        if (row.read_marks != 1 or row.read_kicks > row.kicks or
                not row.read_bo_waits <= row.read_waits <= row.waits or
                not row.read_bo_wait_cycles <= row.read_wait_cycles <= row.seqwait_cycles or
                row.read_kick_cycles > row.kick_cycles):
            raise ValueError("missing marker or inconsistent readback counters")
    waits = sum(row.seqwait_cycles for row in sample[1:])
    inside = sum(row.read_wait_cycles for row in sample[1:])
    result["wait_in_read_pct"] = round(100 * inside / waits, 3) if waits else None
    return result


def before_vehicle(folder):
    """Cut the street sample before the first scheduled vehicle interaction."""
    sample, events = select(folder)
    if folder.name == "street_active":
        start = int((folder / "route.txt").read_text().splitlines()[0].split()[3])
        stop, = [int(e[-1]) for e in events if e[2:4] == ["down", "70"]]
        sample = [row for row in sample if row.tick_ms - start < stop]
        events = [e for e in events if int(e[-1]) < stop]
    return sample, events


if __name__ == "__main__":
    loader = select
    if "--before-vehicle" in sys.argv:
        sys.argv.remove("--before-vehicle")
        loader = before_vehicle
    p4.p3.main(loader, summarize, __doc__)
