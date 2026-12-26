#!/usr/bin/env python3
"""Compare the whole 3D state at every draw of two decoded command streams (tools/nvkick_decode.py) that must draw the same.
state_replay.py REFERENCE.txt NEW.txt [prefix]
State = last value written to each 3D method + constant buffer contents (CB_ADDR/CB_DATA). Also compared: the draw itself
(everything between VERTEX_BEGIN_GL and VERTEX_END_GL). Not state: triggers and ports, listed in PORTS."""
import re, sys
PORTS = ('CB_ADDR', 'CB_DATA', 'VB_ELEMENT', 'VB_DATA', 'VERTEX_BEGIN', 'VERTEX_END', 'VERTEX_ARRAY_FLUSH', 'QUERY_', 'SERIALIZE', 'CODE_CB_FLUSH',
         'STRMOUT_PARAMS_LATCH', 'TIC_FLUSH', 'TSC_FLUSH', 'TEX_CACHE_CTL', 'BIND_TIC', 'BIND_TSC', 'SET_PROGRAM_CB', 'GRAPH.NOP', 'CLEAR_BUFFERS')
LINE = re.compile(r'(\w+):(NV\w+?_3D_[A-Z0-9_x]+(?:\([^)]*\))*)((?:\[\d+\])*) = ([0-9a-f]{8})')

def replay(path):
    regs, mem, binds, addr, buf, draws, draw, words = {}, {}, {}, 0, 0, [], None, 0
    for l in open(path, errors='replace'):
        m = LINE.search(l)
        if not m: continue
        n, v = m[2].split('_3D_', 1)[1] + m[3], int(m[4], 16); words += 1
        if n == 'POLYGON_MODE_FRONT_POINT': n = 'QUERY_ADDRESS_HIGH'     # enum value 0x1b00, the decoder takes it for the method's name
        if draw is not None and not n.startswith('QUERY_'): draw.append((n, v))     # a fence when a submission ends inside the draw
        if n.startswith('CB_ADDR'): buf, addr = v & 0x7f, v >> 8
        elif n.startswith('CB_DATA'): mem[buf, addr] = v; addr += 1
        elif n.startswith(('BIND_TIC', 'BIND_TSC', 'SET_PROGRAM_CB')): binds[n.split('[')[0], v & 0xff0 if n[0] == 'S' else v & 0x1fe if 'TSC' not in n else v & 0xf0] = v
        elif n.startswith('VERTEX_BEGIN'): draw = [(n, v)]
        elif n.startswith('VERTEX_END'):
            if draw is not None: draws.append((dict(regs), dict(mem), dict(binds), draw))
            draw = None
        elif not n.startswith(PORTS): regs[n] = v
    return draws, words

if __name__ == '__main__':
    (a, wa), (b, wb) = replay(sys.argv[1]), replay(sys.argv[2]); bad = 0; seen = {}
    for i, (x, y) in enumerate(zip(a, b)):
        d = {k for k in range(4) if x[k] != y[k]}; bad += bool(d)
        for k in d:
            if k < 3:
                for r in x[k].keys() | y[k].keys():
                    if x[k].get(r) != y[k].get(r): seen.setdefault(str(r), (i, x[k].get(r), y[k].get(r)))
            else: seen.setdefault('the draw itself', (i, len(x[3]), len(y[3])))
    progs = [(d[0].get('VP_START_ID'), d[0].get('FP_START_ID')) for d in a]
    print(f'draws {len(a)} / {len(b)}, different at {bad}; 3D words in the dump {wa} / {wb}; {len(a[0][0]) if a else 0} registers; program pairs {len(set(progs))}, changes {sum(p != q for p, q in zip(progs, progs[1:]))}')
    for r, v in list(seen.items())[:12]: print('  ', r, v)
    raise SystemExit(bool(bad or not a or not b or (len(a) != len(b) and sys.argv[3:] != ['prefix'])))
