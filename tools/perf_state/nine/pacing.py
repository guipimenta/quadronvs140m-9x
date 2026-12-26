"""Driver blit intervals. Do not bridge route boundaries or include menu time."""
import csv
from math import ceil
from statistics import median
from report import read_ring, route, A

def samples(v,k,r):
    folder=A/'gta'/v
    ring=read_ring(folder/'N9TIME.BIN')
    path=folder/str(k)/(r+'_active')
    stats=route(path,ring)
    with (path/'blits.csv').open() as stream:
        ticks={int(x['target']):(int(x['qpc0'])+int(x['qpc1']))/2 for x in csv.DictReader(stream)}
    a,b=ticks[200],ticks[18800 if r=='bridge' else 15300]
    t=[q for q,_,_ in ring[1] if a<q<=b]
    if len(t)!=stats['frames']:
        raise ValueError('wrong window')
    return [1000*(y-x)/ring[0]['hz'] for x,y in zip(t,t[1:])]


if __name__=='__main__':
    with (A/'pacing.csv').open('w') as f:
        table=csv.writer(f,lineterminator='\n')
        table.writerow(['variant','route','intervals','median_ms','p95_ms','p99_ms','over_33.33ms'])
        for vs in (['via32','direct16'], ['flip16']):
            if not all((A/'gta'/v/'N9TIME.BIN').exists() for v in vs):
                continue
            for scene in ('bridge','street'):
                times=sorted(t for v in vs for k in (1,2) for t in samples(v,k,scene))
                table.writerow(['+'.join(vs),scene,len(times),round(median(times),3),
                                *[round(times[ceil(q*len(times))-1],3) for q in (.95,.99)],
                                sum(t>1000/30 for t in times)])
