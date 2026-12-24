"""Check only the new shim session before requesting any GTA III screen grab."""
import argparse
from pathlib import Path
import re
from uuid import uuid4

OPEN = '==== shim log open, instance'
FAULT = re.compile(r'\bTRAP\b|GPU DEAD|fence wait SLOW|KICK WARN|wait FAIL|'
                   r'WARN fence word behind|bo_new FAIL|kick FAIL|kick refused|'
                   r'DllMain DETACH', re.I)
KICK = re.compile(r'^\[(\d+)\] kick ok cnt/put/pgi ([0-9a-f]{8}) '
                  r'[0-9a-f]{8} ([0-9a-f]{8})$', re.I | re.M)
LOG = r'C:\nvshim.log'


def ready(data):
    """Accept a single fresh, active session. A kick alone isn't a rendered frame."""
    log = data.rsplit(b'\n', 1)[0].decode('latin1').replace('\r', '') if b'\n' in data else ''
    if not log:
        return None
    # nvshim_logn sets the origin to GetTickCount() | 1. On an even
    # tick the first unsigned subtraction can legitimately yield -1.
    # The header is logged recursively after CreateFileA, so it can
    # also be one tick later than the outer call (phase 12 A).
    if log.count(OPEN) != 1 or not log.lstrip().startswith(
            ('[0] ' + OPEN, '[1] ' + OPEN, '[4294967295] ' + OPEN)):
        raise ValueError('expected a fresh log offset and exactly one launch')
    match = FAULT.search(log)
    if match:
        raise ValueError('stop before capture, found ' + match[0])
    kicks = list(KICK.findall(log))
    if any(int(status, 16) for _, _, status in kicks):
        raise ValueError('unexpected PGRAPH status')
    if len(kicks) < 16:
        return None
    if [int(k[1],16) for k in kicks[:3]] != [0x261, 0x27, 0x70]:
        raise ValueError('unexpected GTA III startup sequence')
    if 'GPU channel acquired ok/owner 00000001' not in log:
        raise ValueError('channel acquisition missing')
    if any(int(b[0]) < int(a[0]) for a,b in zip(kicks,kicks[1:])):
        raise ValueError('non-monotonic shim times')
    return int(kicks[2][0]), len(kicks)


def length(t):
    _, listing = t.util('dir', LOG, echo=False)
    name, size, *_ = listing.split()
    if name.lower() != 'nvshim.log':
        raise ValueError('missing shim log')
    return int(size)


def temporary(t, extension):
    name = 'g' + uuid4().hex[:7] + extension
    _, listing = t.util('dir', r'C:\REMOTE', echo=False)
    if name in listing.lower():
        raise ValueError('temporary file already exists')
    return name


def read_new(t, offset, dst):
    """Take a bounded prefix of the fresh log. No display query during startup."""
    size = length(t) - offset
    if not 0 <= size <= 1024*1024:
        raise ValueError('unexpected log size change')
    if not size:
        return b''
    name = temporary(t, '.bin')
    t.util('part', LOG, str(offset), str(size), name, echo=False)
    try:
        t.c.get(name, dst)
        data = dst.read_bytes()
        if len(data) != size:
            raise ValueError('incomplete shim log')
        return data
    finally:
        t.util('del', name, echo=False)


def check_game(t, offset, output, capture=None):
    status = ready(read_new(t, offset, output))
    if status is None:
        raise ValueError('No sustained submissions yet. Do not capture or send input.')
    _, windows = t.util('wins', echo=False)
    if not re.search(r'Grand theft auto 3\s.*\(0,0\)-\(640,480\) "GTA3"', windows, re.I):
        raise ValueError('Expected GTA III window missing')
    if capture:
        from t61 import bmp_to_png
        name = temporary(t, '.bmp')
        _, result = t.util('shot', name, 'shadow', echo=False)
        try:
            if '640x480' not in result or 'GDI shadow' not in result:
                raise ValueError('unexpected capture mode')
            bmp = t.tmp / name
            t.c.get(name, bmp)
            bmp_to_png(bmp, capture)
        finally:
            t.util('del', name, echo=False)
    return status


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('offset', type=int, nargs='?', help='before-launch length, omit to print length')
    p.add_argument('--output', type=Path)
    p.add_argument('--capture', type=Path, help='optional shadow PNG after the checks')
    args = p.parse_args()
    from t61 import T61
    t = T61()
    if args.offset is None:
        if args.output or args.capture:
            p.error('an offset is required for a launch check')
        print(length(t))
        return
    if not args.output or args.output.exists() or args.offset < 0:
        p.error('supply a new --output file and nonnegative offset')
    if args.capture and (args.capture.exists() or args.capture.resolve() == args.output.resolve()):
        p.error('supply a separate, new --capture file')
    status = check_game(t, args.offset, args.output, args.capture)
    print(f'GTA III resumed submissions at {status[0]} ms, {status[1]} successful submits')


if __name__ == '__main__':
    main()
