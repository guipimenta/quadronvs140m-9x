"""Check and pool synchronized light-test durations by driver and case."""
import argparse
import csv
from pathlib import Path
import sys
from statistics import median


def durations(path):
    text = path.read_text()
    if 'FAIL' in text or not text.strip().endswith('PASS: 0 failures\n\nexit code 0'):
        raise ValueError(f'{path}: missing pixel or completion check')
    rows = [list(map(int,s.split()[1:])) for s in text.splitlines() if s.startswith('light ')]
    if len(rows)!=24:
        raise ValueError(f'{path}: incomplete run')
    for n,(device,frame,switch,ticks,freq) in enumerate(rows):
        if (divmod(n,12)!=(device,frame) or switch!=(device+frame)%2
                or freq!=rows[0][-1] or min(ticks,freq)<=0):
            raise ValueError(f'{path}: bad timing at {n}')
        yield switch, 1000*ticks/freq


def summarize(folder):
    seen = set()
    data = []
    for names in [('indexbase','index2','index3'),('lit1','lit2','lit3')]:
        modes = ([],[])
        for name in names:
            path = folder/(name+'.txt')
            if path.read_bytes() in seen:
                raise ValueError('duplicate timing capture')
            seen.add(path.read_bytes())
            for switch,ms in durations(path):
                modes[switch].append(ms)
        data.append(modes)
    for i,name in enumerate(('stable','switching')):
        old, new = (median(group[i]) for group in data)
        yield name,len(data[0][i]),round(old,4),round(new,4),round(100*(1-new/old),2)


def variants(folder, tags):
    seen = set()
    for tag in tags:
        cases = ([], [])
        for i in range(1, 4):
            path = folder / f'{tag}-light{i}.txt'
            raw = path.read_bytes()
            if raw in seen:
                raise ValueError('duplicate timing capture')
            seen.add(raw)
            for switch, ms in durations(path):
                cases[switch].append(ms)
        yield (tag, len(cases[0]), *(round(median(case), 4) for case in cases))


if __name__=='__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('folder', type=Path)
    cli.add_argument('tags', nargs='*')
    args = cli.parse_args()
    writer = csv.writer(sys.stdout,lineterminator='\n')
    if args.tags:
        writer.writerow(['run','frames_per_mode','stable_ms','switching_ms'])
        writer.writerows(variants(args.folder, args.tags))
    else:
        writer.writerow(['mode','frames_per_hal','original_ms','reuse_ms','saved_percent'])
        writer.writerows(summarize(args.folder))
