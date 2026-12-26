#!/usr/bin/env python3
"""gta_report.py DIR=MODE...   GPU load and frame time of gtaroute.exe runs."""
import re
import sys
from pathlib import Path

import decode

sys.path.insert(0, str(decode.ROOT / 'tools/remote'))
from phase11_report import report            # noqa: E402

END = {'bridge': 18800, 'street': 15300}


def window(folder, scene):
    """Samples inside the timed part of the route, by the two tick counts."""
    capture = decode.Capture(folder / 'gpubusy.txt')
    tick = int(re.search(r'tick (\d+)', (folder / 'gputick.txt').read_text())[1])
    start = int(re.search(r'tick0 (\d+)', (folder / 'route.txt').read_text())[1])
    lo, hi = ((start - tick + ms) * 1000 for ms in (200, END[scene]))
    return capture, [(t, s) for t, s in capture.samples if lo <= t < hi]


def main():
    levels = decode.load_levels()
    total = {}
    for spec in sys.argv[1:]:
        path, mode = spec.split('=')
        folder = Path(path)
        scene = folder.name.split('_')[0]
        stats = report(folder, resolution=mode, unrounded=True)
        capture, samples = window(folder, scene)
        share = sum(s & 1 for _, s in samples) / len(samples)
        gaps = [b[0] - a[0] for a, b in zip(samples, samples[1:])]
        busy = share * stats['ms']
        print(f"{folder.parent.name}/{scene} {mode}: {stats['fps']:.2f} FPS, {stats['ms']:.2f} ms per frame, "
              f"GPU busy {share:.1%} = {busy:.2f} ms ({len(samples)} samples, longest gap {max(gaps) / 1000:.1f} ms)")
        print('   by unit: ' + ', '.join(f'{name} {sum(s >> bit & 1 for _, s in samples) / len(samples):.0%}'
                                         for bit, name in decode.UNITS.items()))
        states = {(decode.vid(r)[0], r[0x402c], r[0x4024], r[0x400c]) for _, r in capture.levels}
        print(f"   voltage ID and clock registers: {len(states)} state(s) {[tuple(map(hex, s)) for s in states]}")
        total.setdefault(mode, []).append((stats['frames'], stats['seconds'], share))
    low, high = levels[1], levels[2]
    for mode, runs in total.items():
        frames, seconds = sum(r[0] for r in runs), sum(r[1] for r in runs)
        ms = seconds / frames * 1000
        busy = sum(r[1] * r[2] for r in runs) / frames * 1000
        print(f'{mode} pooled: {frames / seconds:.2f} FPS, {ms:.2f} ms, GPU busy {busy:.2f} ms')
        for what in ('core', 'memory'):
            save = busy * (1 - low[what + '_MHz'] / high[what + '_MHz'])
            print(f'   most that 0x22 {what} clock could save: {save:.2f} ms -> {1000 / (ms - save):.1f} FPS')
        print(f'   highest rate with today\'s GPU work and clocks, however fast the CPU: {1000 / busy:.1f} FPS')


if __name__ == '__main__':
    main()
