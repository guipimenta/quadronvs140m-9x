"""cmp.py REF DIR: cases whose pictures differ by more than 8 of 255 in more than 1 of 1000 pixels"""
import sys
from pathlib import Path
r,d=map(Path,sys.argv[1:3]); bad=[]; n=0
for p in sorted(r.glob('*.raw')):
    q=d/p.name
    if not q.exists(): bad.append((p.stem,'missing')); continue
    a,b=p.read_bytes(),q.read_bytes(); n+=1; c=sum(any(abs(a[i+k]-b[i+k])>8 for k in range(3)) for i in range(0,len(a),4))
    if c>65: bad.append((p.stem,f'{100*c/65536:.1f}%'))
    elif c: print(p.stem,'edge pixels:',c)
print(n,'compared, different:',len(bad),*(f'{x}={y}' for x,y in bad))
