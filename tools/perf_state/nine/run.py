"""T61 D3D8 comparison. Run only while holding the project chat's T61 slot.

status, stage baseline|via32|direct16, run VARIANT TEST TRIAL, clean VARIANT.
Downloads the new shim log for each run. Does not write Windows system files.
"""
import hashlib
from pathlib import Path
import re
import sys
import time
import zlib

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / 'tools/remote'))
from t61 import T61, SYSDIR
from phase11_gate import FAULT, LOG, length, temporary

A = ROOT / 'analysis/perf_state/t61/nine'
N = ROOT / 'driver/build/nine-probe-3134'
Q = ROOT / 'driver/build/nine-measure'
REMOTE = r'C:\REMOTE'
DIRS = {'baseline':'N9STD', 'via32':'N9VIA', 'direct16':'N9DIR','flip16':'N9FLIP'}
FILES = ('n9cube.exe','n9grid.exe','n9scene.exe')
TIMES = 'N9TIME.BIN'
RAW = [f'c16_{i}.raw' for i in range(9)] + ['show0.raw','show3.raw','show4.raw']
EXTRA = ['d3d8test.txt','c16test.txt','cube.raw'] + RAW
RUN = {'window':['n9cube.exe','cube','frames','12'],
       'cube':['n9cube.exe','16','cube','frames','120','repeat','2'],
       'flip':['n9flip.exe','16','cube','frames','120','repeat','2'], 'grid':['n9grid.exe'], 'buffered':['n9buf.exe'], 'scene':['n9scene.exe','4']}


def listing(t, folder):
    code, out = t.util('dir', folder, echo=False, check=False)
    if code:
        raise RuntimeError(out)
    return {line.split()[0].lower() for line in out.splitlines() if line.strip() and not line.endswith(" entries")}


def work(v):
    return REMOTE + '\\' + DIRS[v]


def files(v):
    res = {n:Q/'bin'/n for n in FILES}
    if v=='flip16':
        res['n9flip.exe']=Q/'bin/n9flip.exe'
    if v != 'baseline':
        res['n9which.exe'] = Q/'bin/n9which.exe'
        res.update({'d3d8.dll':N/v/'d3d8.dll', 'mesa3d.dll':Q/'mesa3d.dll'})
    return res


def signature(src):
    data = src.read_bytes()
    return len(data), zlib.crc32(data)


def log_range(t, start, output):
    end = length(t)
    if not 0 <= start <= end:
        raise ValueError('unexpected log replacement')
    chunk = 8*1024*1024
    name = temporary(t,'.bin')
    with output.open('wb') as dst:
        for pos in range(start,end,chunk):
            n = min(chunk,end-pos)
            t.util('part',LOG,str(pos),str(n),name,echo=False,timeout=120)
            try:
                t.c.get(name,t.tmp/name)
                data = (t.tmp/name).read_bytes()
                if len(data)!=n:
                    raise ValueError('short log read')
                dst.write(data)
            finally:
                t.util('del',name,echo=False)
    return output.read_bytes()


def ready(t):
    names = listing(t, REMOTE)
    temp = {'t61put.bin', 't61get.bin', TIMES.lower()} | {f't61p{i}.bin' for i in range(10)}
    if temp & names:
        raise RuntimeError(f'occupied staging files: {temp & names}')
    procs = t.util('ps',echo=False)[1]
    if re.search(r'\b(gta3|n9cube|n9grid|n9scene|gtaroute)\.exe\b', procs, re.I):
        raise RuntimeError('a benchmark is already running')
    wins = t.util('wins',echo=False)[1]
    if 'Program Manager' not in wins or 'Enter Network Password' in wins:
        raise RuntimeError('expected the Windows desktop')
    info = t.util('info',echo=False)[1]
    if not re.search(r'screen\s+1024x768, 32 bpp', info):
        raise RuntimeError('desktop changed: ' + info)
    return names


def status(t, label):
    print('ping',t.c.ping())
    names = ready(t)
    print('desktop 1024x768x32, folders',sorted(names & {v.lower() for v in DIRS.values()}))
    info = {}
    for n in ['d3d8.dll','vmhal3d.dll','mesa3d.dll','nvmini.vxd']:
        info[n] = t.crc(SYSDIR+'\\'+n)
    print(info)
    (A/(label+'.txt')).write_text(repr(info)+'\n')


def stage(t,v):
    names = ready(t)
    dest = work(v)
    if DIRS[v].lower() in names:
        raise RuntimeError('folder already exists: '+dest)
    use = files(v)
    manifest = {}
    for n, p in use.items():
        data = p.read_bytes()
        if b'NINE_PROBE_NOMODE' in data:
            raise ValueError('host-only build')
        if n=='mesa3d.dll' and not all(m in data for m in
               (b'N9TIME.BIN',b'WARN pushbuf_data without a matching header',b'nine: RGB565/XRGB blit calls')):
            raise ValueError('missing private measurement build')
        manifest[n] = hashlib.sha256(data).hexdigest()
    (A/(v+'.sha256')).write_text(''.join(f'{h}  {n}\n' for n,h in manifest.items()))
    t.util('mkdir', dest)
    for n,p in use.items():
        target = dest+'\\'+n
        if n=='mesa3d.dll' and DIRS['via32'].lower() in names:
            src = work('via32')+'\\'+n
            if t.crc(src) != signature(p):
                raise RuntimeError('other Mesa copy differs')
            t.util('copy',src,target,timeout=240)
            if t.crc(target)!=signature(p):
                raise RuntimeError('remote copy failed')
        else:
            t.put(p, target)
    print('verified',v)


def run(t,v,test,trial):
    ready(t)
    dest = work(v)
    out = A/test/(v+'-'+trial)
    use = files(v)
    names = listing(t,dest)
    if (names & {'mesa3d.dll','d3d8.dll'}) != (use.keys() & {'mesa3d.dll','d3d8.dll'}):
        raise RuntimeError('unexpected DLLs')
    cmd = RUN[test]
    if not set(use).issubset(names):
        raise RuntimeError('staging incomplete')
    if test=='buffered':
        src=Q/'bin'/cmd[0]
        target=dest+'\\'+cmd[0]
        if cmd[0] not in names:
            t.put(src,target)
            (A/(v+'.buffered')).write_text(hashlib.sha256(src.read_bytes()).hexdigest())
        if not (A/(v+'.buffered')).exists() or t.crc(target)!=signature(src):
            raise RuntimeError('unexpected buffered grid program')
    out.mkdir(parents=True,exist_ok=False)
    pre = length(t)
    (out/'pre').write_text(str(pre)+'\n')
    print(time.strftime('%T'), v, test, trial, flush=True)
    code, text = t.util('exec','0',dest+'\\'+cmd[0],*cmd[1:],echo=False,check=False,timeout=240)
    text = text.replace('\r','')
    (out/'console.txt').write_text(text)
    print('exit', code, text[-170:].strip())
    time.sleep(1)
    info = t.util('info',echo=False)[1]
    (out/'after.txt').write_text(info)
    print([l for l in info.splitlines() if 'screen' in l])
    log = log_range(t,pre,out/'nvshim.log').decode('latin1')
    faults = [l for l in log.splitlines() if ((FAULT.search(l) and 'DllMain DETACH' not in l)
              or re.search(r'FAKE WEDGE|WARN pushbuf_data|GPU HANG',l,re.I))]
    print('shim',len(log),'bytes, faults',len(faults),faults[:2])
    if TIMES.lower() in listing(t,REMOTE):
        t.c.get(TIMES, out/TIMES)
        t.util('del',TIMES,echo=False)
        from report import read_ring
        print('timing',read_ring(out/TIMES)[0])
    if not re.search(r'screen\s+1024x768, 32 bpp', info):
        raise RuntimeError('desktop mode not restored')
    existing = listing(t,dest)
    other = {'window':['d3d8test.txt'],'cube':['d3d8test.txt','cube.raw'],'flip':['d3d8test.txt','cube.raw'],
             'scene':['c16test.txt']+(RAW if trial=='1' and not code else []),
             'grid':[], 'buffered':[]}[test]
    for n in other:
        if n in existing:
            t.get(dest+'\\'+n,out/n)
    if test in ('grid','buffered'):
        (out.parent/(out.name+'.txt')).write_text(text.replace('t61util: exit code','exit code'))
    if (out/'c16test.txt').exists():
        text += (out/'c16test.txt').read_text()
    print('\n'.join(l for l in text.splitlines() if l.startswith(('check ','time ','errors ','screen '))))
    if code or faults or 'exit code 0' not in text:
        raise RuntimeError(f'failed {v} {test} {trial}')
    if test in ('window','cube','flip') and 'RESULT: PASS' not in (out/'d3d8test.txt').read_text():
        raise RuntimeError('cube failed')
    if test in ('grid','buffered') and 'PASS: 0 failures' not in text:
        raise RuntimeError('grid failed')
    if v!='baseline' and test not in ('grid','buffered') and not (out/TIMES).exists():
        raise RuntimeError('no display blit timestamps')
    if not re.search(r'check .*?'+re.escape((SYSDIR if v=='baseline' else dest)+'\\d3d8.dll'),text,re.I):
        raise RuntimeError('check loaded D3D8 module')


def clean(t,v):
    ready(t)
    dest=work(v)
    if not (A/(v+'.sha256')).exists():
        raise RuntimeError('no staging record')
    names=listing(t,dest)-{'.','..'}
    expected=files(v)
    if (A/(v+'.buffered')).exists():
        expected['n9buf.exe']=Q/'bin/n9buf.exe'
    if names - set(expected) - set(EXTRA):
        raise RuntimeError('unexpected files, refusing cleanup: '+str(names))
    for n,p in expected.items():
        if n in names and t.crc(dest+'\\'+n)!=signature(p):
            raise RuntimeError('different file: '+n)
    t.util('sh','60',*[f'del {dest}\\{n}' for n in sorted(names)],'rd '+dest,timeout=80)
    if DIRS[v].lower() in listing(t,REMOTE):
        raise RuntimeError('cleanup incomplete')


if __name__=='__main__':
    A.mkdir(parents=True,exist_ok=True)
    {'status':status,'stage':stage,'run':run,'clean':clean}[sys.argv[1]](T61(),*sys.argv[2:])
