#!/usr/bin/env python3
"""Replay the constant uploads (CB_ADDR/CB_DATA) of decoded command streams.
cb_replay.py FULL.txt DELTA.txt [prefix]   (outputs of tools/nvkick_decode.py; prefix: dumps cut at different draws)
Both runs must have the same constant buffer contents at every draw; prints the words sent."""
import re, sys

def replay(path):
    mem, addr, buf, states, sent, words, packets = {}, 0, 0, [], [(0, 0)], 0, 0
    for l in open(path, errors='replace'):
        m = re.search(r'NV50_3D_(CB_ADDR|CB_DATA\(0\)|VERTEX_BEGIN_GL)(\[\d+\])? = ([0-9a-f]{8})', l)
        if not m: continue
        v = int(m[3], 16)
        if m[1] == 'CB_ADDR': buf, addr = v & 0x7f, v >> 8; packets += buf in (123, 124, 125)
        elif m[1] == 'VERTEX_BEGIN_GL':
            if not m[2]: states.append({b: dict(d) for b, d in mem.items() if b in (123, 124, 125)}); sent.append((words, packets))
        else:
            mem.setdefault(buf, {})[addr] = v; addr += 1; words += buf in (123, 124, 125)
    return states, sent

a, b = replay(sys.argv[1]), replay(sys.argv[2])
bad = sum(x != y for x, y in zip(a[0], b[0]))
chg = sum(x != y for x, y in zip(a[0], a[0][1:]))
print(f'draws {len(a[0])} / {len(b[0])}, constants differ at {bad} draws, change between {chg} draws')
n = min(len(a[0]), len(b[0]))
print(f'user constant words sent up to draw {n}: {a[1][n][0]} -> {b[1][n][0]}, packets {a[1][n][1]} -> {b[1][n][1]}')
raise SystemExit(bool(bad or (len(a[0]) != len(b[0]) and sys.argv[3:] != ['prefix']) or not a[0] or not b[0] or not chg))
