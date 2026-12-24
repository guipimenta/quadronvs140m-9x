"""Paired indexed draw timings. Timers include nested phases and submissions."""
import argparse
from collections import defaultdict
import csv
import math
from pathlib import Path
from statistics import mean, median
import sys

import phase11_report
import phase12_report as draw
import phase14_index as fmt


def validate(r):
    draw.validate(r)
    if (not r.mode and any((r.short_list, r.inline_state, r.same_program, r.no_setup))
            or r.same_program > r.programs or r.no_setup > r.packed
            or (r.no_setup and not r.frame % 61)
            or r.update_cycles > r.setup_cycles or r.setup_cycles > r.gl_cycles
            or (r.st_array_cycles + r.st_views_cycles + r.st_constants_cycles +
                r.st_sampler_cycles + r.st_other_cycles > r.tracker_cycles)):
        raise ValueError(f'inconsistent indexed draw counters at frame {r.frame}')


def summarize(samples, rate, keep_checks=False):
    for mode, name in enumerate(('control', 'indexed')):
        entries = [(r,t) for r,t in samples if r.mode==mode]
        filtered = [(r,t) for r,t in entries if keep_checks or r.frame%61]
        if not filtered:
            raise ValueError('missing comparison mode')
        rows,times = zip(*filtered)
        times = sorted(times)
        n = len(times)
        result = dict(mode=name,n=n,ms=mean(times),fps=1000/mean(times),
                      low1=1000/mean(times[-math.ceil(n/100):]),
                      p99=times[math.ceil(.99*n)-1],over50=sum(t>50 for t in times),
                      checked=sum(r.checked for r,_ in entries))
        for field in fmt.FIELDS[7:-1]:
            if field in ('checked','errors','eligible','traps'):
                continue
            avg = mean(getattr(r,field) for r in rows)
            if field.endswith('_cycles'):
                result[field[:-7]+'_ms'] = avg/rate
            else:
                result[field] = avg
        yield {k: round(v,5) if isinstance(v,float) else v for k,v in result.items()}


def sections(folder, samples, rate):
    """Group diagnostic samples by readback end time in the route windows."""
    origin = int((folder/'route.txt').read_text().splitlines()[0].split()[3])
    parts = {}
    phase11_report.report(folder, parts)
    for _, start, stop in parts:
        part = [(r,t) for r,t in samples if start <= r.tick_ms - origin < stop]
        for row in summarize(part, rate):
            yield dict(start_ms=start, end_ms=stop, **row)


def paired(samples, rate):
    groups = defaultdict(list)
    for r,t in samples:
        groups[r.frame//16].append((r,t))
    blocks = [group for group in groups.values()
              if len(group)==16 and all(r.frame%61 for r,_ in group)]
    if not blocks or any(sum(r.mode for r,_ in b)!=8 for b in blocks):
        raise ValueError('missing or unbalanced comparison blocks')
    for metric in ('frame', 'gl', 'setup', 'update', 'program', 'texture',
                   'tracker', 'st_array', 'st_views', 'st_sampler', 'bounds',
                   'nv', 'validate', 'arrays', 'fifo', 'emit', 'kick', 'read'):
        def value(r, t):
            return t if metric=='frame' else getattr(r,metric+'_cycles')/rate
        gains = [mean(value(r,t) for r,t in block if not r.mode) -
                 mean(value(r,t) for r,t in block if r.mode) for block in blocks]
        yield dict(metric=metric,blocks=len(blocks),faster=sum(g>0 for g in gains),
                   saved_ms=round(mean(gains),5),median_saved_ms=round(median(gains),5))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('run',type=Path)
    group = parser.add_mutually_exclusive_group()
    group.add_argument('--blocks',action='store_true')
    group.add_argument('--sections', action='store_true')
    group.add_argument('--all-frames',action='store_true')
    args = parser.parse_args()
    writer = None
    for scene in draw.SCENES:
        samples,rate = draw.intervals(args.run/scene,fmt,validate)
        if not any(r.checked for r,_ in samples):
            raise ValueError('no payload comparison during active play')
        if args.blocks:
            records = paired(samples,rate)
        elif args.sections:
            records = sections(args.run/scene,samples,rate)
        else:
            records = summarize(samples,rate,args.all_frames)
        for values in records:
            row = dict(run=args.run.name,scene=scene,**values)
            if not writer:
                writer = csv.DictWriter(sys.stdout,list(row),lineterminator='\n')
                writer.writeheader()
            writer.writerow(row)
