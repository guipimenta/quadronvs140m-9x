"""Aggregate validated times from the T61 comparison. Review end captures separately."""
import sys
from pathlib import Path
import csv
from statistics import median
from report import A, route, read_ring, scene
from phase11_grid_report import summarize
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from gta_report import window as gpu_window

def game(name,path,ring):
    rows=[route(path/(key+'_active'),ring) for key in ('bridge','street')]
    busy=0
    for row in rows:
        d=path/row['route']
        capture,samples=gpu_window(d,row['route'].split('_')[0])
        if {(r[0x400c],r[0x402c]) for _,r in capture.levels}!={(0x2707,0x1002)}:
            raise ValueError('GPU clocks changed')
        busy+=row['seconds']*sum(s&1 for _,s in samples)/len(samples)
    seconds=sum(row['seconds'] for row in rows)
    frames=sum(row['frames'] for row in rows)
    return [name,*[round(row['fps'],3) for row in rows],frames,round(seconds,5),
            round(frames/seconds,3),round(1000*seconds/frames,3),round(1000*busy/frames,3),
            '/'.join(str(row.get('src','WRAM')) for row in rows)]

def results():
    yield ['session','bridge_fps','street_fps','frames','seconds','combined_fps','ms_per_frame','gpu_busy_ms_est','source']
    for name in ('A1-1','A1-2','A2-2','B1-1','B1-2','E1-1','E1-2','E2-2'):
        yield game(name,A.parent/'ptest'/name,None)
    for v in ['via32','direct16','flip16']:
        path=A/'gta'/v
        if (path/'N9TIME.BIN').exists():
            ring=read_ring(path/'N9TIME.BIN')
            for n in ('1','2'):
                yield game(v+'-'+n,path/n,ring)

def write(name,rows):
    with (A/name).open('w') as f:
        writer=csv.writer(f,lineterminator='\n')
        for row in rows:
            writer.writerow(row)

if __name__=='__main__':
    write('gta.csv',results())
    print((A/'gta.csv').read_text())
    for test in ('grid','buffered'):
        logs=sorted((A/test).glob('*.txt'))
        if logs:
            for p in logs:
                if p.read_text().count('640x480x16 core=00002707 mem=00001002')!=4:
                    raise ValueError('check grid mode/clocks: '+str(p))
            write(test+'.csv',[['variant','mode','frames','median_batch_ms','median_copy_lock_ms','median_total_ms'],*summarize(logs)])
    timings=[['variant','test','ms_per_present_median','presents','display_transfers','source']]
    for v in ['baseline','via32','direct16','flip16']:
        if not (A/'scene'/(v+'-3')).exists(): continue
        groups=list(zip(*(list(scene(A/'scene'/f'{v}-{i}')) for i in range(1,4))))
        for g in groups:
            assert len({row[2] for row in g})==1 and len({row[1] for row in g})==1
            timings.append([v,g[0][1],round(median(r[-1] for r in g),3),sum(r[3] for r in g),sum(r[5] for r in g),g[0][2]])
    write('scene.csv',timings)
