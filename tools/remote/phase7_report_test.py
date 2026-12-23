"""Offline regression checks for interleaved readback measurements."""
from collections import namedtuple
import unittest

import phase7_report as report

Row = namedtuple('Row', report.profile.FIELDS)


def frame(i, mode=0, **overrides):
    values = dict.fromkeys(Row._fields, 0)
    values.update(frame=i, mode=mode, path=mode, pitch=1280, frequency=1000,
                  qpc=25*i, tsc=(45000000*i - 1) & 0xffffffff, read_cycles=5400000)
    values.update(overrides)
    return Row(**values)


class ReadbackTests(unittest.TestCase):
    def test_cycle_wrap_and_comparison_cost(self):
        rows = [frame(0), frame(1, 2), frame(2, 2, check=1), frame(3)]
        data, rate = report.intervals(rows)
        old, direct = report.report(data, rate)
        self.assertEqual((old['intervals'], old['fps'], old['read_ms']), (1, 40, 3))
        self.assertEqual((direct['intervals'], direct['checks']), (1, 1))
        self.assertEqual(list(report.report(data, rate, True))[1]['intervals'], 2)

    def test_reject_mismatches_even_when_checks_excluded(self):
        for bad in (frame(1, 2, check=1, errors=1), frame(1, 2, path=0),
                    frame(1, pitch=640), frame(1, tsc=1234), frame(2)):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                report.intervals([frame(0), bad])


if __name__ == '__main__':
    unittest.main()
