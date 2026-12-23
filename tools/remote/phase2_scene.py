"""Extract a geometry-only DX6 workload from the existing c1a0 DP2 trace.

Keep each indexed list's original order, sharing and fan boundaries. Use
constant per-texture colours instead of game textures. No game files needed.
"""
import argparse
from pathlib import Path
import struct
import zlib

from dp2replay import records, RS_SCENECAPTURE, RS_CULL, RS_ZENABLE, RS_ZWRITE, RS_ZFUNC


def extract(path, scene=1):
    state = {RS_CULL: 3, RS_ZENABLE: 1, RS_ZWRITE: 1, RS_ZFUNC: 4}
    tex = current = 0
    for _, cmd, vb, stride, _, _, vfirst in records(path):
        p = 0
        while p < len(cmd):
            op, _, count = struct.unpack_from("<BBH", cmd, p)
            p += 4
            if op == 8:
                for _ in range(count):
                    rs, value = struct.unpack_from("<II", cmd, p)
                    p += 8
                    state[rs] = value
                    if rs == RS_SCENECAPTURE and not value:
                        current += 1
                continue
            if op == 25:
                for _ in range(count):
                    unit, key, value = struct.unpack_from("<HHI", cmd, p)
                    p += 8
                    if unit == key == 0:
                        tex = value
                continue
            if op in (28, 29, 32, 42):
                p += {28: 16*count, 29: 8*count, 32: 8*count, 42: 16+16*count}[op]
                continue
            if op == 23:
                p = (p + 7) & ~3
                src, offset, n = cmd, p, count+2
                p += n*stride
                ix = []
            elif op == 26:
                base, = struct.unpack_from("<H", cmd, p)
                p += 2
                raw = struct.unpack_from(f"<{3*count}H", cmd, p)
                p += 6*count
                if not raw:
                    continue
                lo = min(raw)
                src, offset, n = vb, (base+lo-vfirst)*stride, max(raw)-lo+1
                ix = [i-lo for i in raw]
            else:
                raise ValueError(f"unknown DP2 opcode {op}")
            if current != scene:
                continue
            if stride < 28 or offset < 0 or offset+n*stride > len(src):
                raise ValueError("vertex range outside capture")
            color = 0xff404040 | (zlib.crc32(struct.pack("<I", tex)) & 0x7f7f7f)
            data = bytearray(struct.pack("<6I", n, len(ix), state[RS_CULL],
                                         state[RS_ZENABLE], state[RS_ZWRITE], state[RS_ZFUNC]))
            for k in range(offset, offset+n*stride, stride):
                data.extend(src[k:k+16] + struct.pack("<I", color) + src[k+20:k+28])
            data.extend(struct.pack(f"<{len(ix)}H", *ix))
            yield data, len(ix)//3 if ix else n-2


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    batches, triangles = zip(*extract(args.trace))
    args.out.write_bytes(struct.pack("<I", len(batches)) + b"".join(batches))
    print(len(batches), "draws,", sum(triangles), "triangles")
