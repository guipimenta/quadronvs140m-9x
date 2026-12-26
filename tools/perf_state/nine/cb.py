"""The nine tools (run.py, game.py) with another Mesa DLL: flip16's d3d8.dll + mesa3d.dll with patches/nv50-user-constants.patch.
Everything else is Codex's code, unchanged. cb.py cb|bind|refs stage | run TEST TRIAL | clean | game ACTION [ARGS]
cb: constants patch only, bind: also patches/nv50-same-program.patch (nothing for a shader that is bound again),
refs: also patches/nv50-bufctx-refill.patch (list of buffers in use emptied before it is filled again).
game film: a third new game with the whole intro film, which crashed without that patch.
Own folder on the T61 (C:\\REMOTE\\N9CB), own results: analysis/perf_state/t61/nine/NAME and .../nine/gta/flip16-NAME."""
import sys
import time
import run
import game
V = 'flip16'
NAME = sys.argv.pop(1)
BUILD, MARK = {'cb': ('nine-cbm', b'NV50_CB_FULL'), 'bind': ('nine-bind', b'NV50_BIND_ALWAYS'), 'refs': ('nine-refs', b'WARN bufctx list full')}[NAME]
OUT = game.A/'gta'/('flip16-'+NAME)
run.Q = run.ROOT/'driver/build/ptest'/BUILD
run.DIRS[V] = 'N9CB'
run.A = game.A/NAME          # game.A stays: its reference pictures are there
def film(t, out):
    folder = out/'film'
    game.select(t, folder, 1)
    if not game.menu.confirm(game.keys(t, folder/'a.png', 'enter @1 enter @2')):
        raise ValueError('new game confirmation missing')
    game.keys(t, folder/'b.png', 'down enter @1')
    start = time.time()
    while time.time() - start < 300:          # no key: the film runs to its end
        time.sleep(8)
        s = int(time.time() - start)
        if game.gameplay(game.shot(t, folder/f'{s:03}.png')):
            print('film ran to the end,', s, 's'); return
        if 'gta3.exe' not in t.util('ps', echo=False)[1].lower():
            break
    raise ValueError('film did not reach the game')


if __name__ == '__main__':
    assert MARK in (run.Q/'mesa3d.dll').read_bytes()
    run.A.mkdir(exist_ok=True)
    t, what, args = run.T61(), sys.argv[1], sys.argv[2:]
    if what != 'game':
        {'stage': run.stage, 'run': run.run, 'clean': run.clean}[what](t, V, *args)
    elif args[0] == 'stage':
        game.stage(t, V, OUT)
    else:
        {'launch': game.launch, 'mode': game.mode, 'play': game.play, 'film': film, 'finish': game.finish, 'cleanup': game.cleanup}[args[0]](t, OUT, *args[1:])
