"""The package files (driver/build/ptest/pkg/dlls) in the nine tools: nvd3d8.dll as the game's d3d8.dll, nvnine8.dll, mesa3d.dll.
pkg.py up | run TEST TRIAL | game ACTION [ARGS] (stage launch mode play film finish cleanup)
Folder on the T61: C:\\REMOTE\\N9PKG, results: analysis/perf_state/t61/nine/pkg and .../nine/gta/flip16-pkg[-LABEL] (env PKG_LABEL).
The frame recorder needs C:\\REMOTE\\N9TIME.ON: `up` makes it, `down` removes it."""
import os
import sys
import run
import game
sys.argv.insert(1, 'refs')
import cb
sys.argv.pop(1) if sys.argv[1:2] == ['refs'] else None
V = 'flip16'
P = run.ROOT/'driver/build/ptest/pkg'
OLD = run.ROOT/'driver/build/ptest/nine-refs/bin'
OUT = game.A/'gta'/('flip16-pkg'+('-'+os.environ['PKG_LABEL'] if os.environ.get('PKG_LABEL') else ''))
run.DIRS[V] = 'N9PKG'
run.A = game.A/'pkg'
DLLS = {'d3d8.dll': P/'dlls/nvd3d8.dll', 'nvnine8.dll': P/'dlls/nvnine8.dll', 'mesa3d.dll': P/'dlls/mesa3d.dll'}
ALL = {**{n: OLD/n for n in ('n9cube.exe', 'n9grid.exe', 'n9scene.exe', 'n9flip.exe', 'n9buf.exe', 'n9which.exe')}, **DLLS}
run.files = game.files = lambda v: dict(ALL)
game.DLLS[:] = list(DLLS)


def loaded(t, v, out):
    code, data = t.util('exec', '15', run.work(v)+r'\n9which.exe', echo=False, check=False)
    (out/'modules.txt').write_text(data)
    paths = [r[7:].strip().lower() for r in data.splitlines() if r.startswith('loaded ')]
    print('loaded', paths)
    if code or not {(game.GAME+'\\'+d).lower() for d in ('d3d8.dll', 'mesa3d.dll')} <= set(paths) or any('vmhal3d' in p for p in paths):
        raise ValueError('loaded DLL paths differ from staged files')


game.loaded = loaded


def resume(t, out, num):
    """The film was not skipped: Enter until the player has control, then the two routes."""
    import time
    folder = out/num
    for i in range(12):
        im = game.keys(t, folder/f'r{i}.png', 'enter @4')
        time.sleep(6)
        if game.gameplay(im) and game.gameplay(game.shot(t, folder/f's{i}.png')):
            break
    else:
        raise ValueError('no control')
    time.sleep(10)
    for scene in ('bridge', 'street'):
        game.record(t, folder, scene)


def up(t):
    have = run.listing(t, run.work(V))
    for n, p in ALL.items():
        target = run.work(V)+'\\'+n
        if n not in have or t.crc(target) != run.signature(p):
            t.put(p, target)
    t.util('sh', '10', r'echo yes > C:\REMOTE\N9TIME.ON', echo=False)
    print('package files in place')


if __name__ == '__main__':
    run.A.mkdir(exist_ok=True)
    t, what, args = run.T61(), sys.argv[1], sys.argv[2:]
    if what == 'up':
        up(t)
    elif what == 'down':
        t.util('sh', '10', r'del C:\REMOTE\N9TIME.ON', echo=False)
    elif what == 'run':
        run.run(t, V, *args)
    elif args[0] == 'stage':
        game.stage(t, V, OUT)
    else:
        {'launch': game.launch, 'mode': game.mode, 'play': game.play, 'film': cb.film, 'resume': resume, 'finish': game.finish, 'cleanup': game.cleanup}[args[0]](t, OUT, *args[1:])
