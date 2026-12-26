#!/usr/bin/env python3
"""Drive one GTA III session for gtaroute.exe on the T61 (Win98).

    gta_session.py launch DIR [DLL...]  start the game, wait, check, screenshot
                                        (DLL: local copies of test DLLs that must be in the game folder)
    gta_session.py keys DIR/x.png KEYS  menu keys ("down*2 enter"), then screenshot
    gta_session.py route DIR SCENE MODE one route, fetch its files (MODE 800x600)
"""
import re
import sys
import time
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/remote'))
from phase11_launch import GAME, launch      # noqa: E402
from phase11_report import report            # noqa: E402
from t61 import T61, bmp_to_png              # noqa: E402

FILES = {'p11route.txt': 'route.txt', 'p11blit.csv': 'blits.csv', 's1pll.csv': 'pll.csv',
         'gpubusy.txt': 'gpubusy.txt', 'gputick.txt': 'gputick.txt'}


def shot(t, path):
    name = f'gp{int(time.time()) % 100000}.bmp'
    t.util('shot', name, 'shadow', echo=False)
    t.c.get(name, t.tmp / name)
    bmp_to_png(t.tmp / name, path)
    t.util('del', name, echo=False)


class PrivateDlls(T61):
    """The launch refuses any DLL beside the game. Hide only the test DLLs that match ours exactly."""
    def __init__(self, dlls):
        super().__init__()
        self.names = [p.name.lower() for p in dlls]
        for p in dlls:
            data = p.read_bytes()
            if self.crc(f'{GAME}\\{p.name}') != (len(data), zlib.crc32(data)):
                raise SystemExit(f'{p.name} in the game folder is not {p}')

    def util(self, *args, **kw):
        code, text = super().util(*args, **kw)
        if args[:2] == ('dir', GAME):
            text = '\n'.join(x for x in text.splitlines() if not x.lower().startswith(tuple(n + ' ' for n in self.names)))
        return code, text


def main():
    t, what = T61(), sys.argv[1]
    if what == 'launch' and sys.argv[3:]:
        t = PrivateDlls([Path(p) for p in sys.argv[3:]])
    if what == 'launch':
        print(launch(t, Path(sys.argv[2]), capture=True))
    elif what == 'keys':
        for key in sys.argv[3].split():
            if key[0] == '@':
                time.sleep(float(key[1:]))
            else:
                t.util('gkey', key, echo=False)
                time.sleep(0.3)
        shot(t, Path(sys.argv[2]))
    elif what == 'route':
        folder, scene, mode = Path(sys.argv[2]), sys.argv[3], sys.argv[4]
        info = t.util('info', echo=False)[1].splitlines()[-1]
        if f'{mode}, 16 bpp' not in info:
            raise SystemExit(info)
        listing = t.util('dir', r'C:\remote', echo=False)[1].lower()
        old = [n for n in FILES if re.search(rf'^{re.escape(n)}\s', listing, re.M)]
        if old:
            raise SystemExit(f'old files on the T61: {old}')
        folder.mkdir(parents=True)
        shot(t, folder / 'start.png')
        result = t.c.run('gtaroute.exe', [scene], 65)
        shot(t, folder / 'end.png')
        for name, local in FILES.items():
            t.c.get(name, folder / local)
            t.util('del', name, echo=False)
        print(result['exit_code'], report(folder, resolution=mode))


if __name__ == '__main__':
    main()
