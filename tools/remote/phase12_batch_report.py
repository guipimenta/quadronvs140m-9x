"""Summarize submission thresholds and latency on an unmodified NV50 draw path."""
import argparse
from collections import defaultdict
import csv
import math
from pathlib import Path
from statistics import mean, median
import sys

import phase12_batches as fmt
import phase12_report as draw


def validate(r):
    expected = (fmt.ORDER[r.frame%16] + r.frame//16) % 4
    if (r.faults or r.mode != expected or r.limit != fmt.LIMITS[expected]
            or r.frequency <= 0 or (not r.kicks and r.kick_dw)):
        raise ValueError(f'bad batch or GPU fault at frame {r.frame}')


def trim(run,path):
    draw.trim(run,path,fmt,validate)


def summarize(samples,rate):
    for i,limit in enumerate(fmt.LIMITS):
        values=[(r,t) for r,t in samples if r.mode==i]
        if not values:
            raise ValueError(f'no frames for {limit}')
        rows,times=zip(*values)
        times=sorted(times)
        n=len(rows)
        data=dict(limit_dw=limit,n=n,ms=mean(times),fps=1000/mean(times),
                  low1=1000/mean(times[-math.ceil(n/100):]),p99=times[math.ceil(n*.99)-1],
                  max_ms=max(times),over50=sum(t>50 for t in times))
        for key in ('draws','kicks','kick_dw','waits','refs_cycles','kick_cycles',
                    'wait_cycles','flush_cycles','read_cycles'):
            avg=mean(getattr(r,key) for r in rows)
            if key.endswith('_cycles'):
                data[key[:-7]+'_ms']=avg/rate
            else:
                data[key]=avg
        yield {k:round(v,5) if isinstance(v,float) else v for k,v in data.items()}


def paired(samples):
    groups=defaultdict(list)
    for r,t in samples:
        groups[r.frame//16].append((r.mode,t))
    deltas=[[] for _ in fmt.LIMITS]
    for block in groups.values():
        if len(block)!=16:
            continue
        modes=[[t for mode,t in block if mode==i] for i in range(4)]
        if any(len(group)!=4 for group in modes):
            raise ValueError('unbalanced batch block')
        for i,group in enumerate(modes):
            deltas[i].append(mean(group)-mean(modes[0]))
    for i,delta in enumerate(deltas):
        if not delta:
            raise ValueError('no complete blocks')
        if i:
            yield dict(limit_dw=fmt.LIMITS[i],blocks=len(delta),faster=sum(d<0 for d in delta),
                       mean_delta=round(mean(delta),5),median_delta=round(median(delta),5))


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('run',type=Path)
    parser.add_argument('--blocks',action='store_true')
    args=parser.parse_args()
    writer=None
    for scene in draw.SCENES:
        samples,rate=draw.intervals(args.run/scene,fmt,validate)
        for values in (paired(samples) if args.blocks else summarize(samples,rate)):
            row=dict(run=args.run.name,scene=scene,**values)
            if not writer:
                writer=csv.DictWriter(sys.stdout,list(row),lineterminator='\n')
                writer.writeheader()
            writer.writerow(row)
