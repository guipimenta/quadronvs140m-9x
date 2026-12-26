#!/usr/bin/env python3
"""Read PTSTAT.BIN, the per-frame counters of the test build (nvstat.h).

ptstat.py FILE                     whole session in ten slices
ptstat.py FILE ROUTE [ROUTE...]    the timed window of saved routes (folders with blits.csv), first to last verified transfer
"""
import csv, struct, sys
from pathlib import Path
F = ('qpc_lo qpc_hi tsc draws verts gdraws gverts odraws vram_kb gart_kb vram_n gart_n tic tic_flush target kick wait wait_rb '
     'hit miss flush live_vram_kb live_gart_kb used_vram_kb used_gart_kb rt1 new_tex new_tex_gart pack_kb pack_used_kb').split()
OLD = len(F) - 1    # words in the first version, without packing
END = {'bridge': 18800, 'street': 15300}


def read(path):
    d = Path(path).read_bytes(); magic, size, total, n, freq, mode, build, _ = struct.unpack_from('<8I', d)
    if magic != 0x5453564e or size not in (4 * len(F), 4 * OLD) or len(d) != 32 + n * size:
        raise ValueError(f'{path}: not a complete counter file')
    r = [dict(zip(F, struct.unpack_from(f'<{size // 4}I', d, 32 + i * size) + (0,))) for i in range(n)]
    if size == 4 * OLD:
        for x in r: x['pack_kb'] = 0
    for x in r:
        x['t'] = (x['qpc_hi'] << 32 | x['qpc_lo']) / freq
    return dict(total=total, freq=freq, mode=mode, build=build), r


def show(name, r, blits=None):
    n = len(r) - 1
    if n < 2:
        print(f'{name}: {len(r)} frames'); return
    sec = r[-1]['t'] - r[0]['t']; x = r[1:]
    m = lambda k: sum(v[k] for v in x) / n
    mhz = sum((b['tsc'] - a['tsc']) & 0xffffffff for a, b in zip(r, r[1:])) / sec / 1e3    # cycles per ms
    tg = [sum(v['target'] == k for v in x) for k in range(4)]
    print(f'{name}: {n} frames, {n / sec:.2f} FPS' + (f', display transfers in the same window {blits}' if blits is not None else ''))
    print(f'   draws {m("draws"):.0f}, with a texture in main memory {m("gdraws"):.0f} = {100 * m("gdraws") / max(m("draws"), 1):.1f}%'
          f' ({100 * m("gverts") / max(m("verts"), 1):.1f}% of vertices), with a texture of another kind {m("odraws"):.1f}')
    print(f'   textures drawn with, per frame: video memory {m("vram_n"):.0f} = {m("vram_kb") / 1024:.1f} MB, main memory {m("gart_n"):.0f} = {m("gart_kb") / 1024:.1f} MB')
    print(f'   textures that exist: video memory {m("live_vram_kb") / 1024:.1f} MB, main memory {m("live_gart_kb") / 1024:.1f} MB; all buffers {m("used_vram_kb") / 1024:.1f} / {m("used_gart_kb") / 1024:.1f} MB;'
          f' new textures {m("new_tex"):.2f} a frame, {m("new_tex_gart"):.2f} in main memory')
    if m('pack_kb'): print(f'   shared pages: {m("pack_kb") / 1024:.1f} MB, {m("pack_used_kb") / 1024:.1f} MB of it textures')
    print(f'   frame buffer for the copy: video memory {tg[1]}, main memory {tg[2]}, direct {tg[3]}, not seen {tg[0]} frames')
    print(f'   CPU ms per frame: submit for the copy {m("kick") / mhz:.2f}, all waits {m("wait") / mhz:.2f}, of these in the copy {m("wait_rb") / mhz:.2f}')
    print(f'   descriptors {m("tic"):.2f}, flushes {m("tic_flush"):.2f}; reuse cache emptied {m("flush"):.2f} times; textures used as a target {m("rt1"):.3f}')


def main():
    head, r = read(sys.argv[1]); print(f'mode {head["mode"]}, shim {head["build"]}, {head["total"]} frames, {len(r)} kept')
    if len(sys.argv) == 2:
        k = max(len(r) // 10, 3)
        for i in range(0, len(r), k): show(f'frames {i}-{min(i + k, len(r)) - 1}', r[i:i + k])
        return
    for d in sys.argv[2:]:
        scene = 'bridge' if 'bridge' in Path(d).name else 'street'
        rows = [x for x in csv.DictReader((Path(d) / 'blits.csv').open()) if 200 <= int(x['target']) <= END[scene]]
        t = [(int(x['qpc0']) + int(x['qpc1'])) / 2 / int(x['frequency']) for x in (rows[0], rows[-1])]
        if t[0] < r[0]['t']:
            raise ValueError(f'{d}: starts before the oldest frame kept')
        show(d, [v for v in r if t[0] <= v['t'] <= t[1]], int(rows[-1]['count']) - int(rows[0]['count']))


if __name__ == '__main__':
    main()
