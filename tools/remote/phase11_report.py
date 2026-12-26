"""Measure active gameplay by counting verified full-screen display transfers."""
import argparse
import csv
from pathlib import Path
import sys

from phase2_report import route_marks

PIXELS = 640 * 480
MODES = {'640x480': PIXELS, '800x600': 800 * 600}


def diff(a, b, key):
    return (b[key] - a[key]) & 0xffffffff


def report(folder, sections=None, *, unrounded=False, resolution='640x480'):
    # Use the independently verified mode. Inferring it from the counter
    # would let a partial transfer masquerade as a complete frame.
    pixels = MODES[resolution]
    events = route_marks(folder)
    if folder.name not in ('bridge_active', 'street_active'):
        raise ValueError(f'{folder}: unsupported scene')
    previous = -1
    for _, stamp, _, _, _, target in events:
        if not previous <= int(stamp) or int(stamp) < int(target):
            raise ValueError(f'{folder}: invalid input timing')
        previous = int(stamp)
    with (folder/'blits.csv').open() as stream:
        rows = [{k:int(v) for k,v in row.items()} for row in csv.DictReader(stream)]
    expected = sorted([*range(200,18800,250), 15300, 18800])
    if [r['target'] for r in rows] != expected:
        raise ValueError(f'{folder}: incomplete sampling window')
    freq = rows[0]['frequency']
    for r in rows:
        # Totals use the two measured endpoints. A late intermediate
        # query can reflect a real stall and must not censor that run.
        if (freq <= 0 or r['frequency'] != freq or r['qpc0'] > r['qpc1']
                or r['elapsed'] < r['target']):
            raise ValueError(f'{folder}: invalid clock or early sample {r}')
        if any(not 0 <= r[k] <= 0xffffffff for k in ('pixels','count','fast')):
            raise ValueError(f'{folder}: invalid unsigned counter')
    for a,b in zip(rows,rows[1:]):
        if a['qpc1'] >= b['qpc0']:
            raise ValueError(f'{folder}: overlapping timestamp samples')
        count = diff(a,b,'count')
        if (count > 500 or count != diff(a,b,'fast') or b['last'] != pixels
                or diff(a,b,'pixels') != pixels * count):
            raise ValueError(f'{folder}: non-frame display transfer near {b["target"]} ms')
    first, last = rows[0], rows[-1]
    if folder.name == 'street_active':
        last, = [r for r in rows if r['target']==15300]
        press, = [int(e[1]) for e in events if e[2:4]==['down','70']]
        if last['elapsed'] > press:
            raise ValueError('Street measurement crossed the entry attempt')
    elapsed = (last['qpc0'] + last['qpc1'] - first['qpc0'] - first['qpc1'])/(2*freq)
    frames = diff(first,last,'count')
    if max(r['elapsed'] - r['target'] for r in (first,last)) > 100:
        raise ValueError(f'{folder}: late endpoint')
    if frames == 0 or abs(elapsed-(last['elapsed']-first['elapsed'])/1000)>.10:
        raise ValueError(f'{folder}: inconsistent timing or no frames')
    if sections is not None:
        boundaries = [200,3200,6200,9200,12200]
        boundaries += [15200,18800] if folder.name == 'bridge_active' else [15300]
        samples = {r['target']:r for r in rows}
        for start, stop in zip(boundaries,boundaries[1:]):
            a,b = samples[start],samples[stop]
            seconds = (b['qpc0'] + b['qpc1'] - a['qpc0'] - a['qpc1']) / (2*freq)
            sections[folder.name,start,stop] = diff(a,b,'count')/seconds
    # Pooling several launches requires the original QPC duration.
    return dict(run=folder.parent.name,route=folder.name,frames=frames,
                seconds=elapsed if unrounded else round(elapsed,4),
                fps=frames/elapsed if unrounded else round(frames/elapsed,3),
                ms=elapsed*1000/frames if unrounded else round(elapsed*1000/frames,4),
                max_sample_delay_ms=max(r['elapsed']-r['target'] for r in rows),
                max_input_delay_ms=max(abs(int(e[1])-int(e[-1])) for e in events),
                worst_query_ms=round(1000*max(r['qpc1']-r['qpc0'] for r in rows)/freq,4))


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('runs', type=Path, nargs='+')
    p.add_argument('--resolution', choices=MODES, default='640x480')
    p.add_argument('--sections', action='store_true', help='compare two runs in consecutive intervals')
    args = p.parse_args()
    if args.sections and (len(args.runs)!=2 or args.runs[0].name==args.runs[1].name):
        p.error('--sections requires two distinct run names')
    writer = None
    signatures = {}
    intervals = {}
    for run in args.runs:
        intervals[run.name] = {}
        for scene in ('bridge_active','street_active'):
            folder = run/scene
            signature = [e[2:] for e in route_marks(folder)]
            if signatures.setdefault(scene,signature) != signature:
                raise ValueError('route inputs changed')
            values = report(folder, intervals[run.name] if args.sections else None,
                            resolution=args.resolution)
            if args.sections:
                continue
            if writer is None:
                writer = csv.DictWriter(sys.stdout, list(values), lineterminator='\n')
                writer.writeheader()
            writer.writerow(values)
    if args.sections:
        left,right = intervals
        csv_out = csv.writer(sys.stdout,lineterminator='\n')
        csv_out.writerow(['scene','start_ms','end_ms',left+'_fps',right+'_fps','delta_ms_per_frame'])
        for interval,a in intervals[left].items():
            b = intervals[right][interval]
            delta = round(1000/b-1000/a,4) if a and b else ''
            csv_out.writerow([*interval,round(a,3),round(b,3),delta])
