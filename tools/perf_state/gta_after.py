#!/usr/bin/env python3
"""gta_after.py LAUNCHDIR ORIGINAL.set: after a normal quit, check the driver log and
saves, and restore the game's settings file (only resolution bytes may differ)."""
import re
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/remote'))
from phase11_gate import FAULT, read_new     # noqa: E402
from t61 import T61                          # noqa: E402

FOLDER = r'C:\My Documents\GTA3 User Files'
SAVES = {'gta3sf1.b': 201820}


def main():
    t, launch, original = T61(), Path(sys.argv[1]), Path(sys.argv[2])
    if re.search(r'gta3\.exe', t.util('ps', echo=False)[1], re.I):
        raise SystemExit('the game is still running')
    print(t.util('info', echo=False)[1].splitlines()[-1])
    log = read_new(t, int((launch / 'pre').read_text()), launch / 'final.log').decode('latin1')
    faults = [x for x in log.splitlines() if FAULT.search(x) and 'DllMain DETACH' not in x]
    print('driver detached cleanly:', 'DllMain DETACH' in log, '| faults:', faults[:3] or 'none')
    listing = t.util('dir', FOLDER, echo=False)[1].lower()
    sizes = {n: int(s) for n, s in re.findall(r'^(gta3sf\d\.b)\s+(\d+)', listing, re.M)}
    print('saved games unchanged:', sizes == SAVES)
    want, live = original.read_bytes(), FOLDER + r'\gta3.set'
    t.get(live, launch / 'after.set')
    now = (launch / 'after.set').read_bytes()
    diff = {i for i, (a, b) in enumerate(zip(want, now)) if a != b}
    if len(want) != len(now) or not diff <= {1379, 1392}:
        raise SystemExit(f'settings differ in unexpected bytes {sorted(diff)[:20]}; not touched')
    if diff:
        t.put(original, live)
    print('settings restored:', t.crc(live) == (len(want), zlib.crc32(want)))


if __name__ == '__main__':
    main()
