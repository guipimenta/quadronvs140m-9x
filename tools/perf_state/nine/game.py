"""Nine-only counterpart of the two_pass T61 scripts.

Launch after a clean boot and confirm the real VRAM menu before navigating.
Check captures between phases. Only quit from gameplay. Clock and frame
validation happens after normal process exit, when the timing file is closed.
"""
import json
import re
import sys
import time

from run import (T61, A, ROOT, REMOTE, TIMES, FAULT, files, work,
                 ready, length, listing, log_range, temporary, signature)
from t61 import bmp_to_png
from phase11_launch import GAME, QUIET_SECONDS
from PIL import Image, ImageChops

P = ROOT/'tools/perf_state'
sys.path.insert(0,str(P))
sys.path.insert(0,str(P/'two_pass'))
from gta_after import FOLDER
from gta_session import FILES
import menu

DLLS = ['d3d8.dll','mesa3d.dll']
ROUTE = 'gtaroute.exe'


def save_state(t):
    return {n:t.crc(FOLDER+'\\'+n) for n in listing(t,FOLDER)
            if re.fullmatch(r'gta3sf\d+\.b',n)}


def stage(t,v,out):
    names=ready(t)
    folder=listing(t,GAME)
    if v not in ('via32','direct16','flip16') or set(DLLS+['vmhal3d.dll']) & folder:
        raise ValueError('unexpected game files')
    if set(FILES) & names:
        raise ValueError('old route files')
    out.mkdir(parents=True,exist_ok=False)
    state={'save':save_state(t),'variant':v,'added_route':ROUTE not in names}
    t.get(FOLDER+r'\gta3.set',out/'original.set')
    (out/'before.json').write_text(json.dumps(state))
    exe=P/'out'/ROUTE
    if ROUTE not in names:
        t.c.put(exe,ROUTE)
    if t.crc(REMOTE+'\\'+ROUTE)!=signature(exe):
        raise ValueError('route helper differs')
    for dll in DLLS:
        if t.crc(work(v)+'\\'+dll)!=signature(files(v)[dll]):
            raise ValueError(f'wrong source {dll}')
    for dll in DLLS:
        if dll in listing(t,GAME):
            raise ValueError('game folder changed')
        target=GAME+'\\'+dll
        t.util('copy',work(v)+'\\'+dll,target,timeout=300)
        if t.crc(target)!=signature(files(v)[dll]):
            raise ValueError('copy mismatch')
    print('both game DLLs verified')


def verify(t,v):
    folder=listing(t,GAME)
    if not set(DLLS)<=folder or 'vmhal3d.dll' in folder:
        raise ValueError('test DLL missing or unexpected vmhal3d.dll')
    for dll in DLLS:
        if t.crc(GAME+'\\'+dll)!=signature(files(v)[dll]):
            raise ValueError('wrong game DLL '+dll)


def loaded(t,v,out):
    code,data=t.util('exec','15',work(v)+r'\n9which.exe',echo=False,check=False)
    (out/'modules.txt').write_text(data)
    paths=[r[7:].strip().lower() for r in data.splitlines() if r.startswith('loaded ')]
    print('loaded',paths)
    if code or sorted(paths)!=sorted((GAME+'\\'+dll).lower() for dll in DLLS):
        raise ValueError('loaded DLL paths differ from staged files')


def launch(t,out):
    ready(t)
    before=json.loads((out/'before.json').read_text())
    v=before['variant']
    if (out/'pre').exists():
        raise ValueError('launch already attempted')
    verify(t,v)
    t.util('move','10','0',echo=False)
    (out/'pre').write_text(str(length(t)))
    t.util('start',GAME+r'\gta3.exe')
    time.sleep(QUIET_SECONDS)
    t.c.ping()
    log=log_range(t,int((out/'pre').read_text()),out/'first.log').decode('latin1')
    faults=[line for line in log.splitlines() if FAULT.search(line) or 'WARN pushbuf_data' in line]
    print('kicks',log.count('kick ok cnt/put/pgi'),'faults',faults[:3])
    if faults or log.count('kick ok cnt/put/pgi')<4:
        raise ValueError('inspect driver log before input')
    loaded(t,v,out)
    shot(t,out/'menu.png')


def shot(t,path):
    wins=t.util('wins',echo=False)[1]
    if not re.search(r'Grand theft auto 3\s.*\(0,0\)-\((640,480|800,600)\) "GTA3"',wins,re.I):
        raise ValueError('game window not found')
    name=temporary(t,'.bmp')
    info=t.util('shot',name,echo=False)[1]
    try:
        if 'read from VRAM' not in info:
            raise ValueError(info)
        t.c.get(name,t.tmp/name)
        bmp_to_png(t.tmp/name,path)
    finally:
        t.util('del',name,echo=False)
    return menu.load(path)


def keys(t,out,seq):
    for key in seq.split():
        if key.startswith('@'):
            time.sleep(float(key[1:]))
        else:
            t.util('gkey',key,echo=False)
            time.sleep(.3)
    return shot(t,out)


def select(t,folder,want):
    folder.mkdir()
    now=menu.row(keys(t,folder/'m0.png','esc @2'))
    for i in range(1,4):
        if now is None:
            raise ValueError('pause menu not found')
        if now==want:
            return
        key='down' if want>now else 'up'
        if abs(want-now)>1:
            key+=f'*{abs(want-now)}'
        now=menu.row(keys(t,folder/f'm{i}.png',key+' @1'))
    if now!=want:
        raise ValueError('wrong selected row')


def confirm_screen(im, reference):
    expected=menu.load(A/'gta'/reference)
    a,b=[x.convert('L').resize((80,60)) for x in (im,expected)]
    if im.size!=expected.size or max(ImageChops.difference(a,b).tobytes())>=12:
        raise ValueError(f'unexpected menu or selection, expected {reference}')


def mode(t,out):
    # Verify Options before Enter. A pointer over Start Game can override
    # the keyboard and lead to the save-slot menus instead.
    t.util('move','10','0',echo=False)
    confirm_screen(keys(t,out/'options.png','down @0.5'),'flip16/main.png')
    # Nine enumerates all three 32-bit modes before the 16-bit ones.
    im=keys(t,out/'resolution.png','enter @1 down*2 enter @1 down*7 right*4 @1')
    confirm_screen(im,'flip16/mode16.png')
    keys(t,out/'k2.png','enter @4')
    if '800x600, 16 bpp' not in t.util('info',echo=False)[1]:
        raise ValueError('wrong display mode')
    im=keys(t,out/'k3.png','esc @1 esc @1 up enter @1')
    confirm_screen(im,'direct16/k3.png')


def gameplay(im):
    return (im.size==(800,600) and not menu.is_menu(im)
            and min(im.convert('L').crop((0,0,800,40)).resize((8,1)).tobytes())>8)


def record(t,folder,name):
    if name not in ('bridge','street'):
        raise ValueError(name)
    if '800x600, 16 bpp' not in t.util('info',echo=False)[1]:
        raise ValueError('display mode changed')
    if set(FILES) & listing(t,REMOTE):
        raise ValueError('old route files')
    d=folder/(name+'_active')
    d.mkdir()
    if not gameplay(shot(t,d/'start.png')):
        raise ValueError('not in control of the player')
    result=t.c.run(ROUTE,[name],65)
    im=shot(t,d/'end.png')
    for n,local in FILES.items():
        t.c.get(n,d/local)
        t.util('del',n,echo=False)
    print(name,result,flush=True)
    if result['exit_code'] or not gameplay(im):
        raise ValueError('route failed')


def play(t,out,num):
    v=json.loads((out/'before.json').read_text())['variant']
    loaded(t,v,out)
    folder=out/num
    if num=='2':
        select(t,folder,1)
        if not menu.confirm(keys(t,folder/'a.png','enter @1 enter @2')):
            raise ValueError('new game confirmation missing')
        seq='down enter @1'
    elif num=='1':
        folder.mkdir()
        confirm_screen(shot(t,folder/'new.png'),'direct16/k3.png')
        seq='enter @1'
    else:
        raise ValueError('pass number')
    keys(t,folder/'b.png',seq)
    time.sleep(22)
    shot(t,folder/'c.png')
    keys(t,folder/'d.png','enter @4')
    time.sleep(40)
    if not gameplay(shot(t,folder/'e.png')):
        raise ValueError('no control')
    for scene in ('bridge','street'):
        record(t,folder,scene)


def finish(t,out):
    select(t,out/'quit',5)
    if not menu.confirm(keys(t,out/'confirm.png','enter @1')):
        raise ValueError('quit confirmation missing')
    t.util('gkey','down',echo=False)
    time.sleep(.5)
    t.util('gkey','enter',echo=False)
    for i in range(20):
        time.sleep(1.5)
        if 'gta3.exe' not in t.util('ps',echo=False)[1].lower():
            return
    raise ValueError('game has not closed')


def cleanup(t,out):
    if 'gta3.exe' in t.util('ps',echo=False)[1].lower():
        raise ValueError('game still open')
    before=json.loads((out/'before.json').read_text())
    v=before['variant']
    for dll in DLLS:
        target=GAME+'\\'+dll
        if dll in listing(t,GAME):
            if t.crc(target)!=signature(files(v)[dll]):
                raise ValueError('unknown file')
            t.util('sh','30',f'del "{target}"',echo=False)
            if dll in listing(t,GAME):
                raise ValueError('DLL removal failed')
    names=listing(t,REMOTE)
    if TIMES.lower() in names:
        t.c.get(TIMES,out/TIMES)
        t.util('del',TIMES,echo=False)
    if before['added_route'] and ROUTE in names and t.crc(REMOTE+'\\'+ROUTE)==signature(P/'out'/ROUTE):
        t.util('del',ROUTE,echo=False)
    opt=FOLDER+r'\gta3.set'
    t.get(opt,out/'after.set')
    a,b=[(out/x).read_bytes() for x in ('original.set','after.set')]
    if len(a)!=len(b) or any(x!=y and i not in (1379,1392) for i,(x,y) in enumerate(zip(a,b))):
        raise ValueError('unexpected settings change')
    if a!=b:
        t.put(out/'original.set',opt)
    if t.crc(opt)!=signature(out/'original.set') or json.dumps(save_state(t),sort_keys=True)!=json.dumps(before['save'],sort_keys=True):
        raise ValueError('check saved state')
    print('game DLLs removed, settings and saves CRC verified')
    if (out/'pre').exists():
        data=log_range(t,int((out/'pre').read_text()),out/'final.log').decode('latin1')
        print('detached','DllMain DETACH' in data,'faults',
              [l for l in data.splitlines() if FAULT.search(l) and 'DllMain DETACH' not in l][:3])
    ready(t)


if __name__=='__main__':
    action,v,*args=sys.argv[1:]
    t=T61()
    out=A/'gta'/v
    if action=='stage':
        stage(t,v,out)
    elif action=='keys':
        keys(t,out/args[0],args[1])
    else:
        {'launch':launch,'mode':mode,'play':play,'finish':finish,'cleanup':cleanup}[action](t,out,*args)
