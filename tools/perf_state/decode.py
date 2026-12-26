#!/usr/bin/env python3
"""Explain perfstat files using the T61's own video BIOS.

    decode.py profiles                 the three levels and what differs
    decode.py show FILE [FILE...]      decode captures, side by side
    decode.py bound FILE --frame-ms F  most a faster GPU could save per frame

The BIOS image is private (driver/build/vbios-t61, git-ignored). Table layout
comes from tools/remote/step2/inspect_vbios.py; register meanings from Nouveau
(clk/nv50.c, fb/ramnv50.c, gpio/nv50.c) and envytools (pgraph.xml).
"""
import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'tools/remote/step2'), str(ROOT / 'tools/remote')]
from inspect_vbios import decode as decode_bios          # noqa: E402
from phase10_clock import decode as decode_clocks        # noqa: E402

ROM = ROOT / 'driver/build/vbios-t61/T61-NVS140M-60.86.3E.00.00.rom'
STRAP = 0x8f44a428          # 0x101000, read earlier on this T61
VID_LINES = (5, 6, 7, 9)    # GPIO lines of voltage ID bits 0-3
UNITS = {1: 'dispatch', 6: 'm2mf copy', 9: 'vertex fetch', 14: 'rasteriser',
         17: '2D engine', 21: 'texture', 23: 'shader', 24: 'ROP'}
MEMORY = {0: 'DDR1', 1: 'DDR2/DDR3', 2: 'GDDR3', 3: 'GDDR4', 4: 'GDDR5'}


# --- video BIOS -------------------------------------------------------------

def script_writes(rom, start, ram):
    """Registers a memory script sets, for this board's RAM option.

    Only the opcodes this BIOS uses. Anything else stops with an error. This
    computes values; it never touches hardware.
    """
    def u32(pos):
        return int.from_bytes(rom[pos:pos + 4], 'little')
    writes = []

    def run(pos, depth):
        if depth > 4:
            raise ValueError('script calls nest too deeply')
        while True:
            op = rom[pos]
            if op == 0x71:                                   # DONE
                return
            if op == 0x5b:                                   # CALL
                run(int.from_bytes(rom[pos + 1:pos + 3], 'little'), depth + 1)
                pos += 3
            elif op == 0x6e:                                 # reg = reg & mask | value
                writes.append((u32(pos + 1), u32(pos + 5), u32(pos + 9)))
                pos += 13
            elif op == 0x7a:                                 # reg = value
                writes.append((u32(pos + 1), 0, u32(pos + 5)))
                pos += 9
            elif op == 0x58:                                 # consecutive registers
                reg, count = u32(pos + 1), rom[pos + 5]
                pos += 6
                for i in range(count):
                    writes.append((reg + 4 * i, 0, u32(pos)))
                    pos += 4
            elif op == 0x8f:                                 # one value per RAM option
                reg, step, count = u32(pos + 1), rom[pos + 5], rom[pos + 6]
                pos += 7
                for i in range(count):
                    writes.append((reg + i * step, 0, u32(pos + 4 * ram)))
                    pos += 4 * 8
            else:
                raise ValueError(f'unknown script opcode {op:#x} at {pos:#x}')
    run(start, 0)
    return writes


def timing_entry(rom, pos):
    names = {'WR': 0, 'WTR': 1, 'CL': 2, 'RC': 3, 'RFC': 5, 'RAS': 7, 'RP': 9,
             'RCDRD': 10, 'RCDWR': 11, 'RRD': 12, 'ODT': 14}
    return {name: rom[pos + at] for name, at in names.items()}


def load_levels():
    rom = ROM.read_bytes()
    bios = decode_bios(rom, STRAP)
    for level in bios['levels']:
        level['timings'] = timing_entry(rom, int(level['timing_offset'], 16))
        level['writes'] = script_writes(rom, int(level['script'], 16), bios['ram_cfg'])
        entry = int(level['offset'], 16) + 29 + 5 * bios['ram_cfg']
        level['ram_option'] = rom[entry:entry + 5].hex(' ')
    return bios['levels']


# --- captures ---------------------------------------------------------------

class Capture:
    def __init__(self, path):
        text = Path(path).read_text()
        if not text.startswith('perfstat 1 ') or not text.endswith('end\n'):
            raise ValueError(f'{path}: not a complete perfstat file')
        self.name = Path(path).name
        self.regs = {int(a, 16): int(b, 16)
                     for a, b in re.findall(r'(?m)^([0-9A-F]{8}): ([0-9A-F]{8})$', text)}
        try:
            self.clocks = decode_clocks('\n'.join(f'{a:08X}: {b:08X}' for a, b in self.regs.items()))
        except ValueError:      # XP's idle level bypasses the memory PLL
            self.clocks = None
        self.samples = [(int(t), int(s, 16)) for t, s in re.findall(r'(?m)^s (\d+) ([0-9A-F]{8})$', text)]
        self.levels = []
        for ms, rest in re.findall(r'(?m)^level ms=(\d+)(.*)$', text):
            self.levels.append((int(ms), {int(a, 16): int(b, 16) for a, b in
                                          (pair.split('=') for pair in rest.split())}))

    def busy(self):
        """Share of samples with any graphics unit busy, by time."""
        if not self.samples:
            return None
        return sum(s & 1 for _, s in self.samples) / len(self.samples)


def vid(regs):
    """(level the pins read back, level being driven, all four are outputs)."""
    sensed = driven = 0
    outputs = True
    for bit, line in enumerate(VID_LINES):
        value = regs[0xe104 if line < 8 else 0xe108] >> ((line & 7) * 4)
        sensed |= (value >> 2 & 1) << bit
        driven |= (value & 1) << bit
        outputs &= bool(value & 2)
    return sensed, driven, outputs


def live_timings(r):
    t0, t2, t3 = r[0x100220], r[0x100228], r[0x10022c]
    return {'CL': (t3 & 0xff) + 1, 'RC': t0 & 0xff, 'RFC': t0 >> 8 & 0xff,
            'RAS': t0 >> 16 & 0xff, 'RP': t0 >> 24, 'RCDRD': t2 & 0xff,
            'RCDWR': t2 >> 8 & 0xff, 'RRD': t2 >> 16 & 0xff}


def matches(capture, level):
    """Which parts of a BIOS level the live registers agree with."""
    clocks, regs = capture.clocks, capture.regs
    wanted = {'core': level['core_MHz'], 'shader': level['shader_MHz'], 'memory': level['memory_MHz']}
    live = live_timings(regs)
    return {
        'clocks': bool(clocks) and all(abs(clocks[k] / 1000 - v) <= max(2, v * 0.01) for k, v in wanted.items()),
        'voltage ID': vid(regs)[0] == int(level['vid'], 16),
        'timings': all(level['timings'][k] == v for k, v in live.items()),
        'script': all(regs.get(a) is not None and regs[a] & ~keep & 0xffffffff == value
                      for a, keep, value in level['writes']),
    }


# --- commands ---------------------------------------------------------------

def show_profiles():
    levels = load_levels()
    for level in levels:
        print(f"{level['id']}: core {level['core_MHz']} shader {level['shader_MHz']} "
              f"memory {level['memory_MHz']} MHz, {level['mV'] / 1000:.2f} V (VID {level['vid']}), "
              f"RAM option {level['ram_option']}")
        print('   timings', ' '.join(f'{k}={v}' for k, v in level['timings'].items()))
        for reg, keep, value in level['writes']:
            print(f'   {reg:#08x} = {value:#010x}' + (f' (keeps bits {keep:#010x})' if keep else ''))
    low, high = levels[1], levels[2]
    print(f"\n{low['id']} -> {high['id']} changes")
    for key in ('core_MHz', 'shader_MHz', 'memory_MHz', 'mV', 'vid'):
        print(f'   {key}: {low[key]} -> {high[key]}')
    print('   timings:', ', '.join(f"{k} {low['timings'][k]}->{high['timings'][k]}" for k in low['timings']
                                   if low['timings'][k] != high['timings'][k]))
    only = sorted({w[0] for w in high['writes']} - {w[0] for w in low['writes']})
    print('   set by the high script and restored by neither lower script:', ' '.join(f'{r:#x}' for r in only))


def show(paths):
    levels = load_levels()
    captures = [Capture(p) for p in paths]
    for c in captures:
        sensed, driven, outputs = vid(c.regs)
        print(f'== {c.name}')
        print('   clocks     ' + (', '.join(f'{k} {v / 1000:.2f} MHz' for k, v in c.clocks.items())
                                  if c.clocks else 'routing not decoded (idle level)'))
        print(f"   voltage ID {sensed:#x} on the pins, {driven:#x} driven"
              + ('' if outputs else ', NOT all outputs: do not trust it'))
        print('   memory     ' + MEMORY.get(c.regs[0x100714] & 7, 'unknown type') + ', '
              + ' '.join(f'{k}={v}' for k, v in live_timings(c.regs).items()))
        print(f'   temperature register 0x20400 = {c.regs[0x20400]:#x} (degrees C only if the sensor is on)')
        for level in levels:
            verdict = matches(c, level)
            print(f"   {level['id']}: " + ', '.join(f"{k} {'yes' if v else 'no'}" for k, v in verdict.items()))
        if c.samples:
            print(f'   graphics busy in {c.busy():.1%} of {len(c.samples)} samples; by unit: '
                  + ', '.join(f'{name} {sum(s >> bit & 1 for _, s in c.samples) / len(c.samples):.0%}'
                              for bit, name in UNITS.items()))
            last = None
            for ms, r in c.levels:
                now = {a: v for a, v in r.items() if a != 0x20400}
                if 0x100220 in r and now != last:       # only changes
                    last = now
                    print(f'   {ms:6} ms: core {r[0x402c]:04x} shader {r[0x4024]:04x} memory {r[0x4008]:08x}/{r[0x400c]:04x} '
                          f'VID {vid(r)[0]:#x} | ' + ' '.join(f'{k}={v}' for k, v in live_timings(r).items()))
            seen = sorted({(vid(r)[0], r[0x402c], r[0x4024], r[0x400c]) for _, r in c.levels})
            print(f'   {len(c.levels)} level checks, {len(seen)} distinct state(s)')
    if len(captures) > 1:
        first = captures[0]
        for other in captures[1:]:
            print(f'\nRegisters that differ, {first.name} -> {other.name}')
            for reg in first.regs:
                a, b = first.regs[reg], other.regs.get(reg)
                if a != b:
                    print(f'   {reg:#08x}: {a:08x} -> {b:08x}')


def bound(path, frame_ms):
    """Amdahl limit. If the GPU works G ms of each frame, running it k times
    faster cannot save more than G * (1 - 1/k), however CPU and GPU overlap."""
    c = Capture(path)
    share = c.busy()
    if share is None:
        raise ValueError('no busy samples in this file; use "perfstat busy"')
    levels = load_levels()
    core = levels[2]['core_MHz'] * 1000 / c.clocks['core']
    memory = levels[2]['memory_MHz'] * 1000 / c.clocks['memory']
    work = share * frame_ms
    print(f'GPU busy {share:.1%} of a {frame_ms:.2f} ms frame = {work:.2f} ms')
    for label, k in ((f'if core speed limits it ({core:.2f}x)', core),
                     (f'if memory speed limits it ({memory:.2f}x)', memory)):
        best = frame_ms - work * (1 - 1 / k)
        print(f'   {label}: at best {best:.2f} ms, {1000 / best:.1f} FPS')
    print('These are limits, not predictions.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    commands = parser.add_subparsers(dest='command', required=True)
    commands.add_parser('profiles')
    commands.add_parser('show').add_argument('files', nargs='+')
    limit = commands.add_parser('bound')
    limit.add_argument('file')
    limit.add_argument('--frame-ms', type=float, required=True)
    options = parser.parse_args()
    if options.command == 'profiles':
        show_profiles()
    elif options.command == 'show':
        show(options.files)
    else:
        bound(options.file, options.frame_ms)
