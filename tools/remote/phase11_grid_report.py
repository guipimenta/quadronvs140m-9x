"""Summarize the independent D3D8 grid measurements. These are not game FPS."""
import argparse
import csv
from pathlib import Path
from statistics import median
import sys

MODES = ('fixed','bind','state','both')


def read(path):
    lines = path.read_text().splitlines()
    if 'PASS: 0 failures' not in lines or 'exit code 0' not in lines or any('FAIL' in l for l in lines):
        raise ValueError(f'{path}: test did not pass')
    rows = [tuple(map(int,l.split()[1:])) for l in lines if l.startswith('grid ')]
    if len(rows) != 80:
        raise ValueError(f'{path}: expected two devices with 40 timed frames each')
    for n,(device,frame,mode,batch,finish,freq) in enumerate(rows):
        f = frame+8
        expected = ((f+f//4+device)%4) ^ (3 if device else 0)
        if ((device,frame) != divmod(n,40) or mode != expected
                or min(batch,finish,freq) <= 0 or freq != rows[0][-1]):
            raise ValueError(f'{path}: inconsistent timing or mode in record {n}')
        yield mode, 1000*batch/freq, 1000*finish/freq


def summarize(paths):
    data = {}
    for path in paths:
        key = path.stem.rsplit('-',1)[0]
        data.setdefault(key, []).extend(read(path))
    for name,rows in data.items():
        for i,mode in enumerate(MODES):
            samples = [(b,c,b+c) for k,b,c in rows if k == i]
            batch,finish,total = map(median,zip(*samples))
            yield (name,mode,len(samples),round(batch,3),round(finish,3),round(total,3))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('logs', nargs='+', type=Path, help='VARIANT-REPEAT.txt')
    writer = csv.writer(sys.stdout,lineterminator='\n')
    writer.writerow(('variant','mode','frames','median_batch_ms','median_copy_lock_ms','median_total_ms'))
    writer.writerows(summarize(parser.parse_args().logs))
