"""Measure the Win98 indexed vertex packet test from complete active routes."""
import argparse
from collections import namedtuple, defaultdict
import csv
import math
from pathlib import Path
from statistics import mean
import sys

import phase3_report
import phase11_report
import phase12_profile as fmt

Row = namedtuple('Row',fmt.FIELDS)
ORDER = (0,0,1,1,0,1,1,0,0,0,1,0,0,1,1,1)
SCENES = ('bridge_active','street_active')


def validate(r):
    if (r.errors or r.traps or r.mode != (ORDER[r.frame%16] ^ ((r.frame//16)&1))
            or r.frequency <= 0 or r.fifo > r.draws or r.eligible > r.packets
            or r.packed != (r.eligible if r.mode else 0)
            or (not r.mode and r.frame%61 and r.eligible)
            or r.checked != (r.eligible if r.frame%61 == 0 else 0)
            or r.validate_cycles > r.nv_cycles or r.fifo_cycles > r.nv_cycles
            or r.emit_cycles > r.fifo_cycles):
        raise ValueError(f'bad counters or failed comparison at frame {r.frame}')


def trim(run, path, layout=fmt, check=validate):
    # Save just the measured routes. Exclude menu frames and startup.
    record = namedtuple("Record",layout.FIELDS)
    data = [record(*v) for v in layout.ROW.iter_unpack(path.read_bytes())]
    if not data or len(data)%16 or any(i != r.frame for i,r in enumerate(data)):
        raise ValueError('incomplete frame blocks or a second process')
    for r in data:
        check(r)
    for scene in SCENES:
        folder = run/scene
        start = int((folder/'route.txt').read_text().splitlines()[0].split()[3])
        buf = b''.join(layout.ROW.pack(*r) for r in data if 200 <= r.tick_ms-start < 18800)
        (folder/'frames.bin').write_bytes(buf)


def intervals(folder, layout=fmt, check=validate):
    transfers = phase11_report.report(folder)
    rows, events = phase3_report.select(folder,layout)
    for r in rows:
        check(r)
    if folder.name=='street_active':
        start = int((folder/'route.txt').read_text().splitlines()[0].split()[3])
        stop, = [min(int(e[1]),int(e[-1])) for e in events if e[2:4]==['down','70']]
        rows = [r for r in rows if r.tick_ms-start < stop]
    if len(rows)<32 or abs(len(rows)-transfers['frames']) > 5:
        raise ValueError('frame samples disagree with the VxD display counters')
    elapsed = 1000*(rows[-1].qpc-rows[0].qpc)/rows[0].frequency
    cycles = [(b.tsc-a.tsc)&0xffffffff for a,b in zip(rows,rows[1:])]
    if elapsed<=0 or not sum(cycles):
        raise ValueError('invalid route timing')
    rate = sum(cycles)/elapsed
    result=[]
    for a,b,ticks in zip(rows,rows[1:],cycles):
        dt=1000*(b.qpc-a.qpc)/b.frequency
        if (a.frame+1!=b.frame or dt<=0 or abs(ticks/rate-dt)>.10*dt
                or b.read_cycles>ticks):
            raise ValueError(f'invalid interval at frame {b.frame}')
        result.append((b,dt))
    return result,rate


def summarize(samples,rate,all_frames=False):
    for mode,name in enumerate(('original','packed')):
        entries = [(r,t) for r,t in samples if r.mode==mode]
        filtered = [(r,t) for r,t in entries if all_frames or r.frame%61]
        if not filtered:
            raise ValueError('missing comparison path')
        rows,times=zip(*filtered)
        times=sorted(times)
        n=len(times)
        values=dict(mode=name,n=n,ms=mean(times),fps=1000/mean(times),
                    low1=1000/mean(times[-math.ceil(n/100):]),
                    p99=times[math.ceil(.99*n)-1],over50=sum(t>50 for t in times),
                    checked=sum(r.checked for r,_ in entries))
        for key in fmt.FIELDS[7:-1]:
            if key in ('checked','errors','eligible','traps'):
                continue
            avg=mean(getattr(r,key) for r in rows)
            if key.endswith('_cycles'):
                values[key[:-7]+'_ms']=avg/rate
            else:
                values[key]=avg
        yield {k:round(v,5) if isinstance(v,float) else v for k,v in values.items()}


def paired(samples):
    # Skip complete blocks containing a scheduled byte comparison.
    # Each remaining block includes eight frames of each implementation.
    groups=defaultdict(list)
    for r,t in samples:
        groups[r.frame//16].append((r,t))
    diff=[]
    for block in groups.values():
        if len(block)!=16 or any(r.frame%61==0 for r,t in block):
            continue
        if sum(r.mode for r,t in block)!=8:
            raise ValueError('unbalanced block')
        diff.append(mean(t for r,t in block if r.mode)-mean(t for r,t in block if not r.mode))
    if not diff:
        raise ValueError('no complete blocks')
    yield dict(blocks=len(diff),faster=sum(d<0 for d in diff),delta_ms=round(mean(diff),5))


if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('run',type=Path)
    group=parser.add_mutually_exclusive_group()
    group.add_argument('--blocks', action='store_true')
    group.add_argument('--all-frames',action='store_true')
    args=parser.parse_args()
    writer=None
    for scene in SCENES:
        samples,rate=intervals(args.run/scene)
        for values in (paired(samples) if args.blocks else summarize(samples,rate,args.all_frames)):
            row=dict(run=args.run.name,scene=scene,**values)
            if not writer:
                writer=csv.DictWriter(sys.stdout,list(row),lineterminator='\n')
                writer.writeheader()
            writer.writerow(row)
