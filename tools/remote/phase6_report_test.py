"""Regression tests for the interleaved readback report. No T61 needed."""
from collections import Counter, namedtuple
import unittest

import phase6_profile as profile
import phase6_report as report


def fixture():
    """10 ms frames. Include a 32-bit cycle wrap and one late observation."""
    row = namedtuple("Row", profile.Both.FIELDS)
    rows = []
    for i in range(127):
        mode = profile.MODES[i % len(profile.MODES)]
        drained = mode == 2
        queued = mode == 1
        rows.append(row(qpc=i*10000, frequency=1000000, tick_ms=i*10, width=640,
                        height=480, frame=i, mode=mode, copies=1, draws=900,
                        bytes=614400, prepare=150, kick=100 if mode else 0,
                        drain=2000 if drained else 0, transfer=1500 if drained else 3500,
                        tail=250, wait_before=1900 if drained else 0,
                        wait_copy=1100 if drained else 3000,
                        boundary=(3200 if i == 2 else 2000) if queued else 0,
                        seen=(2 if i == 2 else 1) if queued else 0,
                        marker=i*4+1, last=i*4+3, flags=0x10300,
                        tsc=(i*10000 - 5000) & 0xffffffff,
                        blit_prepare=50 if drained else 0, blit_kick=100 if drained else 0,
                        blit_wait=350 if drained else 0))
    return rows


class TimingTests(unittest.TestCase):
    def test_accounting(self):
        rows = fixture()
        control, queued, drained = report.measure(rows)
        self.assertEqual(control["read_ms"], 3.9)
        self.assertEqual(queued["missed"], 1)
        self.assertEqual(queued["intervals"], 42)
        self.assertEqual(queued["observed"], 41)
        self.assertEqual(queued["mean_prior_ms"], 2)
        self.assertEqual(queued["mean_after_ms"], 1.5)
        self.assertEqual(drained["map_ms"], 1)
        self.assertEqual(drained["read_ms"], 4)
        self.assertEqual(drained["fps"], 100)

    def test_layout_and_mode_balance(self):
        binary = profile.Both.ROW.pack(*fixture()[0])
        self.assertIs(report.layout(binary), profile.Both)
        basic = fixture()[0]._replace(flags=0)
        self.assertIs(report.layout(profile.ROW.pack(*basic[:-3])), profile)
        order = profile.MODES
        self.assertEqual(len(Counter(zip(order, order[1:] + order[:1]))), 9)

    def test_reject_corrupt_data(self):
        for change in (dict(copies=2), dict(bytes=0), dict(mode=0), dict(frame=123),
                       dict(blit_wait=1700), dict(flags=0x10308), dict(tsc=1),
                       dict(wait_copy=2000), dict(marker=19)):
            with self.subTest(change=change):
                rows = fixture()
                rows[4] = rows[4]._replace(**change)
                with self.assertRaises(ValueError):
                    report.validate(rows)


if __name__ == "__main__":
    unittest.main()
