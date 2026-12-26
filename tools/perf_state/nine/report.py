"""Verify Nine frame timestamps against timed scene and GTA route windows."""
import bisect
from collections import Counter
import csv
from pathlib import Path
import re
import struct
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / 'tools/remote'))
from phase2_report import route_marks
from phase11_report import report as standard

A = ROOT/'analysis/perf_state/t61/nine'
CLOCK = ('00002707','00001002')


def read_ring(path):
    data = Path(path).read_bytes()
    magic, version, freq, attempts, total, n, stride = struct.unpack_from('<IIQIIII',data)
    if (magic,version,stride)!=(0x394d4954,1,16) or not freq or n!=min(total,65536) or not 0<n<=attempts:
        raise ValueError('bad display timestamp header')
    if len(data)!=32+16*n:
        raise ValueError('truncated display timestamp file')
    records = list(struct.iter_unpack('<QII',data[32:]))
    head = total % n
    records = records[head:]+records[:head]
    if any(t>=u or a>=b for (t,a,_),(u,b,_) in zip(records,records[1:])) or records[-1][1]>attempts:
        raise ValueError('inconsistent display timestamps')
    def fmt(r):
        return (r&4095,(r>>12)&4095,(r>>24&3)*16,(r>>26&3)*16,bool(r>>28&1))
    frames = [(t,a,fmt(r)) for t,a,r in records]
    counts = Counter(r for t,a,r in frames)
    return dict(hz=freq,attempts=attempts,blits=total,retained=n,formats=counts),frames


def window(ring, begin, end, freq, expected=None, size=(800,600)):
    meta, records = ring
    if meta['hz']!=freq or begin>=end or (meta['retained']<meta['blits'] and begin<records[0][0]):
        raise ValueError('timestamp range unavailable')
    times = [r[0] for r in records]
    i,j = bisect.bisect_right(times,begin),bisect.bisect_right(times,end)
    use = records[i:j]
    if not use or use[-1][1]-use[0][1]+1!=len(use):
        raise ValueError('missing presents')
    if expected is not None and len(use)!=expected:
        raise ValueError(f'blits {len(use)} != presents {expected}')
    formats = {r for t,a,r in use}
    if len(formats)!=1:
        raise ValueError(f'mixed display formats {formats}')
    w,h,src,dst,full = next(iter(formats))
    if (w,h,dst,full)!=(*size,16,True) or src not in (16,32):
        raise ValueError(f'wrong display area {formats}')
    return len(use),src


def scene(folder):
    cube=folder.parent.name=='cube'
    data = (folder/('console.txt' if cube else 'c16test.txt')).read_text()
    size=(640,480) if cube else (800,600)
    area=size[0]*size[1]
    if cube and 'RESULT: PASS' not in (folder/'d3d8test.txt').read_text():
        raise ValueError('cube failed')
    if not cube and ('errors 0' not in data or any(f'screen show{i}.raw 1' not in data for i in (0,3,4))):
        raise ValueError('failed test or missing scanout')
    baseline = folder.name.startswith('baseline-')
    if not baseline:
        ring = read_ring(folder/'N9TIME.BIN')
    rows = re.findall(r'^qpc (\d+) (\d+) (\d+) (\d+) (\d+)', data,re.M)
    if [r[0] for r in rows]!=(['0','1'] if cube else ['4','3']):
        raise ValueError('missing timed scene')
    for row in rows:
        n,a,b,f,frames = map(int,row)
        if b<=a or f<=0 or not frames:
            raise ValueError('bad interval')
        points = re.findall(rf'^check (begin|end) {n} (\S+) core=(\w+) mem=(\w+) wram=(\d+) count=(\d+) fast=(\d+) px=(\d+) last=(\d+)',data,re.M)
        if [s[0] for s in points]!=['begin','end'] or any(s[1]!=f'{size[0]}x{size[1]}x16' or s[2:4]!=CLOCK for s in points):
            raise ValueError(f'clock or mode mismatch {points}')
        if baseline:
            delta = [(int(y)-int(x))&0xffffffff for x,y in zip(points[0][5:8],points[1][5:8])]
            # Fast loops on 3135 can finish many more Presents than there
            # are copies. Keep the CPU interval and the copy count separate.
            copies=delta[0]
            if (not 0<copies<=frames or delta!=[copies,copies,copies*area&0xffffffff]
                    or int(points[1][-1])!=area or not all(s[4]=='1' for s in points)):
                raise ValueError(f'unexpected display counters {delta}')
            src='system'
        else:
            copies,src=window(ring,a,b,f,frames,size)
        yield (folder.name, {0:'device1',1:'device2',3:'texture',4:'blend'}[n],src,frames,(b-a)/f,copies,1000*(b-a)/(frames*f))


def route(folder, ring=None):
    with (folder/'pll.csv').open() as stream:
        clocks = [(r['0000400C'],r['0000402C']) for r in csv.DictReader(stream)]
    if not clocks or set(clocks)!={CLOCK}:
        raise ValueError('clock change')
    if ring is None:
        return standard(folder,unrounded=True,resolution='800x600')
    events=route_marks(folder)
    end={'bridge_active':18800,'street_active':15300}[folder.name]
    with (folder/'blits.csv').open() as stream:
        rows=[{k:int(v) for k,v in row.items()} for row in csv.DictReader(stream)]
    if [r['target'] for r in rows]!=sorted([*range(200,18800,250),15300,18800]):
        raise ValueError('incomplete sampling window')
    a,b=rows[0],next(r for r in rows if r['target']==end)
    freq=a['frequency']
    if any(r['frequency']!=freq or r['qpc0']>r['qpc1'] or r['elapsed']<r['target'] for r in rows):
        raise ValueError('clock problem')
    if any(x['qpc1']>=y['qpc0'] for x,y in zip(rows,rows[1:])):
        raise ValueError('time overlap')
    if any(r['elapsed']-r['target']>100 for r in [a,b]):
        raise ValueError('late input')
    if end==15300:
        press,=[int(e[1]) for e in events if e[2:4]==['down','70']]
        if b['elapsed']>press:
            raise ValueError('street window crosses entry')
    start,stop=((r['qpc0']+r['qpc1'])/2 for r in (a,b))
    seconds=(stop-start)/freq
    if abs(seconds-(b['elapsed']-a['elapsed'])/1000)>.10:
        raise ValueError('inconsistent timing')
    if not ring[1][0][0]<start<stop<ring[1][-1][0]:
        raise ValueError('missing interval boundary')
    frames,src=window(ring,start,stop,freq)
    return dict(run=folder.parent.name,route=folder.name,frames=frames,seconds=seconds,
                fps=frames/seconds,ms=1000*seconds/frames,src=src)


if __name__=='__main__':
    if sys.argv[1] in ('scene','cube'):
        for folder in sorted((A/sys.argv[1]).glob('*-*')):
            try:
                for name,test,source,n,t,copies,ms in scene(folder):
                    print(f'{name} {test} {source} {n} {t:.4f}s {copies} transfers {ms:.3f} ms/Present')
            except (ValueError,FileNotFoundError) as e:
                print(folder.name,e)
    if sys.argv[1]=='route':
        for name in sys.argv[2:]:
            folder=Path(name)
            path=folder/'N9TIME.BIN'
            ring=read_ring(path) if path.exists() else None
            for d in sorted(folder.glob('*/*_active')):
                print(route(d,ring))
