"""Launch the installed GTA III on the T61 without interacting with the intro."""
import argparse
from pathlib import Path
import re
import time

from phase11_gate import check_game, length

GAME = r'C:\Program Files\Rockstar Games\GTAIII'
QUIET_SECONDS = 145


def launch(t, directory, capture=False):
    directory.mkdir(parents=True, exist_ok=False)
    _, tasks = t.util('ps', echo=False)
    if re.search(r'\b(?:gta3|p11hold|p11start)\.exe\b', tasks, re.I):
        raise ValueError('game or intro experiment is already running')
    _, files = t.util('dir', GAME, echo=False)
    if re.search(r'^(?:vmhal3d|mesa3d)\.dll\s', files, re.I | re.M):
        raise ValueError('unexpected game-local driver')
    _, windows = t.util('wins', echo=False)
    if 'Program Manager' not in windows or 'Enter Network Password' in windows:
        raise ValueError('expected the Windows desktop')
    offset = length(t)
    (directory/'pre').write_text(f'{offset}\n')
    t.util('start', GAME + r'\gta3.exe')
    # The third kick followed a gap of ~111 s on this installation. Neither
    # Escape nor a screenshot is needed. In particular do not launch again
    # on a timeout, or send a close during incomplete initialization.
    time.sleep(QUIET_SECONDS)
    t.c.ping()
    return check_game(t, offset, directory/'check1.log',
                      directory/'menu.png' if capture else None)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path, help='new directory for this launch')
    parser.add_argument('--capture', action='store_true',
                        help='take one shadow PNG after validating the new session')
    args = parser.parse_args()
    from t61 import T61
    ms, count = launch(T61(), args.directory, args.capture)
    print(f'GTA III resumed submissions at {ms} ms, {count} successful submits')
