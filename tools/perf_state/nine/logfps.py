"""FPS and GPU ms of a route from the driver log's 2 s frame counts, for passes the frame recorder has overwritten.
logfps.py NAME...   the log clock is matched to the recorder's on the frames both have; rows with 'recorder' check the method."""
import bisect, csv, re, sys
from pathlib import Path
sys.path[:0] = [str(Path(__file__).resolve().parents[1])]
from report import A, read_ring, route
from gta_report import window as gpu_window
sys.stdout.reconfigure(line_buffering=True)

def log(v):
    out = []
    for l in open(A/'gta'/v/'final.log', encoding='latin1'):
        m = re.match(r'\[(\d+)\] wgl: present frames/ms (\w+) (\w+)', l)
        if m: out.append((int(m[1])/1000, int(m[2], 16), int(m[3], 16)/1000))
    return out

def span(p):
    with (p/'blits.csv').open() as f: r = [{k: int(v) for k, v in x.items()} for x in csv.DictReader(f)]
    e = {'bridge_active': 18800, 'street_active': 15300}[p.name]
    a, b = r[0], next(x for x in r if x['target'] == e)
    return (a['qpc0']+a['qpc1'])/2/a['frequency'], (b['qpc0']+b['qpc1'])/2/a['frequency']

for v in sys.argv[1:]:
    ring = read_ring(A/'gta'/v/'N9TIME.BIN'); t = [x[0]/ring[0]['hz'] for x in ring[1]]; L = log(v)
    def miss(off, rows): return sum(abs(bisect.bisect(t, e+off)-bisect.bisect(t, e+off-d)-n) for e, n, d in rows)/sum(n for _, n, _ in rows)
    late = [r for r in L if r[0]-r[2] > L[-1][0]-(t[-1]-t[0])+40][:-3]
    off = min((o/50 for o in range(int(50*(t[-1]-L[-1][0]-20)), int(50*(t[-1]-L[-1][0]+20)))), key=lambda o: miss(o, late[::6]))
    off = min((off+o/500 for o in range(-20, 21)), key=lambda o: miss(o, late))
    print(f'{v}: clock offset {off:.3f} s, log and recorder differ by {100*miss(off, late):.2f}% of the frames')
    for n in '12':
        tot = [0, 0, 0]
        for k in ('bridge_active', 'street_active'):
            p = A/'gta'/v/n/k; a, b = span(p); f = 0
            for e, c, d in L:
                e += off; f += c*max(0, min(b, e)-max(a, e-d))/d
            _, s = gpu_window(p, k.split('_')[0]); busy = sum(x & 1 for _, x in s)/len(s)
            try: rec = 'recorder %.2f' % route(p, ring)['fps']
            except ValueError: rec = 'recorder overwritten'
            tot[0] += f; tot[1] += b-a; tot[2] += busy*(b-a)
            print(f'  pass {n} {k[:6]} log {f/(b-a):6.2f} FPS, {rec}, GPU busy {100*busy:.1f}%')
        print(f'  pass {n} together {tot[0]/tot[1]:.2f} FPS, GPU {1000*tot[2]/tot[0]:.2f} ms per frame')
