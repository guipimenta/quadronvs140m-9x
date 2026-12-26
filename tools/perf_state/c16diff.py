#!/usr/bin/env python3
"""c16diff.py OLD_DIR NEW_DIR: compare c16test's pictures from two driver builds.

Differences are in RGB565 steps per channel. Scenes without blending or ramps must be equal.
"""
import struct
import sys
from pathlib import Path

NAMES = ['solid colours', 'colour ramps', 'ramps, dithered', 'textured, depth test', '20 blended layers',
         'additive layers', 'destination alpha', 'blended, dithered', 'drawn over last frame']
SIZE = 800 * 600


def pixels(path):
    data = path.read_bytes()
    if len(data) != SIZE * 2:
        raise SystemExit(f'{path}: {len(data)} bytes, expected {SIZE * 2}')
    return struct.unpack(f'<{SIZE}H', data)


def compare(a, b):
    different, worst, total = 0, [0, 0, 0], [0, 0, 0]
    for p, q in zip(a, b):
        if p == q:
            continue
        different += 1
        for i, (shift, mask) in enumerate(((11, 31), (5, 63), (0, 31))):
            d = (q >> shift & mask) - (p >> shift & mask)
            worst[i] = max(worst[i], abs(d))
            total[i] += d
    return different, worst, [t / len(a) for t in total]


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    old, new = map(Path, sys.argv[1:])
    for n, name in enumerate(NAMES):
        a, b = pixels(old / f'c16_{n}.raw'), pixels(new / f'c16_{n}.raw')
        count, worst, mean = compare(a, b)
        print(f'{n} {name:22} colours {len(set(a)):5} -> {len(set(b)):5}  differ {100 * count / SIZE:6.2f}%  '
              f'largest R/G/B step {worst[0]}/{worst[1]}/{worst[2]}  mean {mean[0]:+.2f}/{mean[1]:+.2f}/{mean[2]:+.2f}')


if __name__ == '__main__':
    main()
