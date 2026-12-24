"""Exercise independent replay, aggregation, and disqualifying capture changes."""
from pathlib import Path
import shutil
from tempfile import TemporaryDirectory
import unittest

from phase12_confirm import compare, pool
from phase11_report import report

GTA = Path(__file__).resolve().parents[2]/'analysis/t61-remote/gta3'
CONTROL = GTA/'phase11/h'
FIXED = GTA/'phase12/c'


class ConfirmationTest(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.trial = Path(tmp.name)/'trial'
        shutil.copytree(FIXED, self.trial, ignore=shutil.ignore_patterns('*.png'))

    def test_single_trial(self):
        for row in compare(CONTROL, [self.trial]):
            expected = report(FIXED/row['route'])
            for name in ('frames', 'fps', 'ms', 'seconds'):
                self.assertEqual(row[name], expected[name])
            self.assertEqual(row['faster_in_all_runs'], row['faster_sections'])

    def test_weights(self):
        row = pool(dict(ms=40, fps=25), [dict(seconds=1, frames=30),
                                         dict(seconds=3, frames=150)])
        self.assertEqual(row['fps'], 45)
        self.assertEqual(row['gain_pct'], 80)
        self.assertAlmostEqual(row['gap60_ms'], 5.5556)

    def test_duplicate(self):
        with self.assertRaisesRegex(ValueError, 'distinct'):
            list(compare(CONTROL, [FIXED, FIXED]))
        with self.assertRaisesRegex(ValueError, 'duplicate'):
            list(compare(CONTROL, [FIXED, self.trial]))

    def test_nominal_clocks(self):
        path = self.trial/'clocks.txt'
        path.write_text(path.read_text().replace('00001602', '00001802'))
        with self.assertRaisesRegex(ValueError, 'clock settings'):
            list(compare(CONTROL, [self.trial]))

    def test_changed_route(self):
        path = self.trial/'street_active/route.txt'
        path.write_text(path.read_text().replace(' 87 target ', ' 88 target '))
        with self.assertRaisesRegex(ValueError, 'route inputs'):
            list(compare(CONTROL, [self.trial]))


if __name__ == '__main__':
    unittest.main()
