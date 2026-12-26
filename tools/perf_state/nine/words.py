"""Command words and submissions per game frame inside the two routes, from final.log and N9TIME.BIN.
words.py NAME [PASSES]   (folder under analysis/perf_state/t61/nine/gta; PASSES 12, or 2 when the recorder has overwritten pass 1). Written by Codex, chat message 184."""
from pathlib import Path
import csv, re, struct, sys
p = Path(sys.argv[1])
if not p.is_dir():
    p = Path('analysis/perf_state/t61/nine/gta') / p
data = (p/'N9TIME.BIN').read_bytes()
magic, ver, hz, attempts, total, n, stride = struct.unpack_from('<IIQIIII', data)
assert (magic, ver, stride) == (0x394d4954, 1, 16) and hz and n == min(total,65536) and n
assert len(data) == 32 + n*stride
ring = list(struct.iter_unpack('<QII', data[32:]))
ring = ring[total%n:] + ring[:total%n]
assert all(t<u and a<b for (t,a,_),(u,b,_) in zip(ring,ring[1:]))
log = (p/'final.log').read_text(encoding='latin1')
reports, seq = [], 0
for line in log.splitlines():
    if 'nine: attempts/16bpp dst blits ' in line:
        seq += int(line.split()[-2],16)
    if 'wgl: stats kicks/kickdw ' in line:
        k,w = (int(s,16) for s in line.split()[-2:])
        assert not reports or seq > reports[-1][0]
        reports.append((seq,k,w,int(line.split(']')[0][1:])))
assert len(reports) == log.count('nine: attempts/16bpp dst blits ') and seq <= attempts
for j in (sys.argv[2] if len(sys.argv) > 2 else '12'):
    for scene,end in [('bridge',18800),('street',15300)]:
        with (p/j/(scene+'_active')/'blits.csv').open() as f:
            rows = {int(r['target']):r for r in csv.DictReader(f)}
        a,b = [rows[t] for t in (200,end)]
        assert all(int(r['frequency'])==hz and 0<=int(r['elapsed'])-int(r['target'])<=100 for r in (a,b))
        lo,hi = [(int(r['qpc0'])+int(r['qpc1']))/2 for r in (a,b)]
        assert ring[0][0] < lo < hi < ring[-1][0]
        stamps = {i:t for t,i,x in ring if lo<t<=hi}
        assert stamps and max(stamps)-min(stamps)+1==len(stamps)
        group = [r for r in reports if r[0] in stamps]
        assert len(group)>=2
        offsets = [stamps[i]*1000/hz-ms for i,k,w,ms in group]
        assert max(offsets)-min(offsets)<100, 'check report alignment'
        frames = group[-1][0]-group[0][0]
        def per_frame(col):
            return sum((y[col]-x[col]) & 0xffffffff for x,y in zip(group,group[1:]))/frames
        print(j,scene,frames,'frames',round(per_frame(1),2),'kicks/frame',round(per_frame(2)),'dwords/frame')
