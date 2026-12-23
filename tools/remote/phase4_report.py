"""GTA III frame intervals and inclusive Mesa / Nouveau timings on the T61."""
import statistics

import phase3_report as p3
import phase4_profile as profile

ROUTES = p3.ROUTES


def select(folder):
    return p3.select(folder, profile)


def summarize(sample, fmt=profile):
    result = p3.summarize(sample)
    frames = sample[1:]
    if not sum(r.nv_draws for r in frames) or any(
        r.nv_draws != r.validate_calls or r.fifo_draws > r.nv_draws or
        r.draw_waits > r.waits for r in frames
    ):
        raise ValueError("missing or inconsistent Nouveau counters")
    ticks = sum((b.tsc - a.tsc) & 0xffffffff for a, b in zip(sample, frames))
    ms = 1000 * (sample[-1].qpc - sample[0].qpc) / sample[0].frequency
    for field in fmt.COUNTS:
        result[field] = round(statistics.mean(getattr(r, field) for r in frames), 3)
    for field in fmt.TIMERS:
        avg = statistics.mean(getattr(r, field + "_cycles") for r in frames)
        result[field + "_ms"] = round(avg * ms / ticks, 4)
    return result


if __name__ == "__main__":
    p3.main(select, summarize, __doc__)
