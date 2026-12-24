"""Decode the G86 routing used by the T61, in kHz. Accept nvprobe rd output.
See nvkm/engine/device/base.c and nvkm/subdev/clk/nv50.c in Linux Nouveau.
The result is the nominal PLL rate, not a utilization or residency measurement.
"""
from pathlib import Path
import re
import sys


def decode(text):
    r = {}
    for reg, value in re.findall(r'(?m)^\s*([\da-fA-F]{8}):\s*([\da-fA-F]{8})\b', text):
        addr, val = int(reg,16), int(value,16)
        if r.setdefault(addr,val) != val:
            raise ValueError(f'inconsistent readings at {addr:#x}')
    master = r[0xc040]
    if (master & 0x710033) != 0x600033 or (r[0x4008] & 0x200):
        raise ValueError('unsupported clock routing')
    xtal = {0:13500, 0x40:14318, 0x400000:27000, 0x400040:25000}[r[0x101000] & 0x400040]

    def ratio(ref, coef, ctrl):
        n, m, p = (coef >> 8) & 255, coef & 255, (ctrl >> 16) & 7
        if not n or not m:
            raise ValueError('missing PLL divider')
        return (ref*n//m) >> p

    def pll(base, ref):
        ctrl = r[base]
        if not ctrl & 0x80000000 or (ctrl & 0x40000100) == 0x40000000:
            raise ValueError('disabled or multistage PLL')
        return ratio(ref, r[base+4], ctrl)

    mem_ref = ratio(xtal, r[0xe81c], r[0xe81c])
    return dict(core=pll(0x4028,100000), shader=pll(0x4020,100000), memory=pll(0x4008,mem_ref))


if __name__ == '__main__':
    for name in sys.argv[1:]:
        print(name, decode(Path(name).read_text()))
