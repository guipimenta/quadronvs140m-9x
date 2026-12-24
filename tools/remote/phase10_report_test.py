"""Offline consistency tests for the local T61 timing and clock tools."""
from pathlib import Path
import unittest
from unittest.mock import patch

import phase10_clock as clock
import phase10_report as gl
import phase10_hal_report as hal
import phase3_report as base

ROOT = Path(__file__).resolve().parents[2]
CAP = ROOT/'analysis/t61-remote/gta3/phase10'


class Measurements(unittest.TestCase):
    def test_page_samples(self):
        profile = next(gl.analyze(CAP/'A/bridge_active'))
        self.assertGreater(profile['checked'], 0)
        self.assertEqual(profile['changed'], 0)
        self.assertEqual(profile['tracked'], profile['flips'])
        self.assertLess(profile['copy_ms'], profile['read_ms'])

    def test_bad_clock_or_corrupt_pixels(self):
        path = CAP/'A/bridge_active'
        rows, events = base.select(path, gl.fmt)
        for key, value in [('errors',1), ('qpc',rows[0].qpc), ('frame',rows[0].frame)]:
            data = list(rows)
            data[1] = data[1]._replace(**{key:value})
            with patch.object(base,'select',return_value=(data,events)):
                with self.assertRaises(ValueError):
                    gl.intervals(path)

    def test_reject_mode_drift(self):
        path = CAP/'B/bridge_active'
        rows, events = base.select(path, hal.fmt)
        rows[6] = rows[6]._replace(mode=1-rows[6].mode)
        with patch.object(base,'select',return_value=(rows,events)):
            with self.assertRaises(ValueError):
                hal.select(path)

    def test_do_not_join_blocks_across_runs(self):
        path = CAP/'B'
        single = list(hal.report([path], 'street_active'))
        pooled = list(hal.report([path,path], 'street_active'))
        for a,b in zip(single,pooled):
            self.assertEqual(a['blocks']*2,b['blocks'])
            self.assertEqual(a['frames']*2,b['frames'])
            self.assertEqual(a['fps'],b['fps'])

    def test_g86_registers(self):
        dump = (CAP/'archived-clock.txt').read_text()
        self.assertEqual(clock.decode(dump), dict(core=275000,shader=550000,memory=302400))
        with self.assertRaises(ValueError):
            clock.decode(dump.replace('2EE01B33','2EE01B32'))
        with self.assertRaises(ValueError):
            clock.decode(dump+'\n0000402C: 00000100\n')


if __name__ == '__main__':
    unittest.main()
