"""Replay the recorded phase 11 control and corrupt individual measurements."""
import csv
from pathlib import Path
import shutil
from tempfile import TemporaryDirectory
import unittest

from phase11_report import report

CONTROL = Path(__file__).resolve().parents[2] / 'analysis/t61-remote/gta3/phase11/d'


class TransferTest(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name) / 'street_active'
        self.folder.mkdir()
        src = CONTROL / self.folder.name
        shutil.copyfile(src/'route.txt', self.folder/'route.txt')
        self.data = self.folder/'blits.csv'
        with (src/'blits.csv').open() as f:
            self.rows = list(csv.DictReader(f))

    def run_report(self, **kwargs):
        with self.data.open('w', newline='') as f:
            w = csv.DictWriter(f, list(self.rows[0]))
            w.writeheader()
            w.writerows(self.rows)
        return report(self.folder, **kwargs)

    def test_800x600_requires_exact_transfers(self):
        with self.assertRaisesRegex(ValueError, 'non-frame'):
            self.run_report(resolution='800x600')
        origin = int(self.rows[0]['count'])
        for row in self.rows:
            count = int(row['count']) - origin
            row['pixels'] = (0xfffffff0 + 480000 * count) & 0xffffffff
            row['last'] = 480000
        self.assertEqual(self.run_report(resolution='800x600')['frames'], 562)
        with self.assertRaisesRegex(ValueError, 'non-frame'):
            self.run_report()
        self.rows[2]['pixels'] -= 1
        with self.assertRaisesRegex(ValueError, 'non-frame'):
            self.run_report(resolution='800x600')

    def test_timed_windows(self):
        self.assertEqual(report(CONTROL/'bridge_active')['frames'], 721)
        self.assertEqual(self.run_report()['frames'], 562)
        self.assertEqual(self.run_report()['fps'], 37.233)

    def test_wrap(self):
        for key in ('count','pixels','fast'):
            first = int(self.rows[0][key])
            for row in self.rows:
                row[key] = (int(row[key])-first-1) & 0xffffffff
        self.assertEqual(self.run_report()['frames'], 562)

    def test_missing_sample(self):
        self.rows.pop(5)
        with self.assertRaisesRegex(ValueError, 'incomplete'):
            self.run_report()

    def test_bad_transfer(self):
        for key in ('pixels','count','fast','last'):
            with self.subTest(key=key):
                saved = self.rows[5][key]
                self.rows[5][key] = int(saved)-1
                with self.assertRaisesRegex(ValueError, 'non-frame'):
                    self.run_report()
                self.rows[5][key] = saved

    def test_street_entry(self):
        row, = (r for r in self.rows if r['target']=='15300')
        row['elapsed'] = '15312'
        with self.assertRaisesRegex(ValueError, 'entry'):
            self.run_report()

    def test_overlap(self):
        self.rows[1]['qpc0'] = self.rows[0]['qpc1']
        with self.assertRaisesRegex(ValueError, 'overlap'):
            self.run_report()


if __name__ == '__main__':
    unittest.main()
