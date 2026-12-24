"""Check complete two-device logs and reject partial or corrupt grid results."""
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from phase11_grid_report import read, summarize

RUNS = Path(__file__).resolve().parents[2] / 'analysis/t61-remote/gta3/phase11/grid'


class GridTest(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.log = Path(tmp.name)/'candidate-1.txt'
        self.lines = (RUNS/'surface-1.txt').read_text().splitlines()
        self.first = next(i for i,s in enumerate(self.lines) if s.startswith('grid '))

    def validate(self):
        self.log.write_text('\n'.join(self.lines))
        return list(read(self.log))

    def test_coverage(self):
        self.assertEqual(len(self.validate()),80)
        rows = list(summarize([self.log,self.log]))
        self.assertEqual([r[2] for r in rows],[40]*4)
        self.assertTrue(all(r[-1] > max(r[-2], r[-3]) for r in rows))

    def test_incomplete(self):
        del self.lines[self.first]
        with self.assertRaisesRegex(ValueError,'expected two devices'):
            self.validate()

    def test_wrong_order(self):
        i = self.first
        self.lines[i],self.lines[i+1]=self.lines[i+1],self.lines[i]
        with self.assertRaisesRegex(ValueError,'inconsistent'):
            self.validate()

    def test_bad_pixel(self):
        self.lines.append('FAIL device 1 frame 12 mode 1 wrong 1')
        with self.assertRaisesRegex(ValueError,'did not pass'):
            self.validate()

    def test_frequency_changed(self):
        self.lines[self.first]=self.lines[self.first].rsplit(' ',1)[0]+' 2'
        with self.assertRaisesRegex(ValueError,'inconsistent'):
            self.validate()


if __name__ == '__main__':
    unittest.main()
