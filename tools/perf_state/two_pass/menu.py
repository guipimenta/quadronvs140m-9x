#!/usr/bin/env python3
"""GTA III's pause menu (800x600) by its picture: the mouse pointer may lie on an entry and select it, so key presses cannot be counted.
menu.py select N OUTDIR   opens the pause menu, selects entry N (0 resume, 1 start game, 2 stats, 3 briefs, 4 options, 5 quit), checks it
menu.py row|play|confirm PICTURE   the selected entry / exit 0 if it is a game picture, not a menu / exit 0 if it is the "new game?" question"""
import subprocess, sys
from PIL import Image
ROWS = [269, 301, 333, 365, 397, 429]
def load(p): return Image.open(p).convert('RGB')
def mean(im, box):
    q = im.crop(box); n = q.size[0] * q.size[1]; b = q.tobytes(); return [sum(b[i::3]) / n for i in range(3)]
def is_menu(im):     # the orange bar at the bottom of every menu
    r, g, b = mean(im, (60, 478, 300, 510)); return im.size == (800, 600) and r > 200 and 130 < g < 200 and b < 110
def green(im, y):
    r, g, b = mean(im, (40, y - 8, 200, y + 8)); return g - (r + b) / 2
def row(im):
    v = [green(im, y) for y in ROWS]; k = max(range(6), key=v.__getitem__); return k if is_menu(im) and v[k] - sorted(v)[-2] > 8 else None
def confirm(im): return is_menu(im) and row(im) is None and green(im, 193) - green(im, 225) > 8
def keys(out, seq): subprocess.run([sys.executable, 'tools/perf_state/gta_session.py', 'keys', out, seq], check=True, timeout=50, stdout=subprocess.DEVNULL); return load(out)
if __name__ == '__main__':
    c = sys.argv[1]
    if c == 'row': print(row(load(sys.argv[2])))
    elif c == 'play': raise SystemExit(is_menu(load(sys.argv[2])))
    elif c == 'confirm': raise SystemExit(not confirm(load(sys.argv[2])))
    elif c == 'select':
        want, out = int(sys.argv[2]), sys.argv[3]; now = row(keys(f'{out}/m0.png', 'esc @2'))
        for i in range(1, 4):
            if now is None: raise SystemExit('pause menu not found')
            if now == want: raise SystemExit(0)
            now = row(keys(f'{out}/m{i}.png', f"{'down' if want > now else 'up'}*{abs(want - now)} @1" if abs(want - now) > 1 else f"{'down' if want > now else 'up'} @1"))
        raise SystemExit(now != want)
