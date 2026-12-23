"""Offline checks using the archived GTA III capture and damaged copies."""
from pathlib import Path
from unittest.mock import patch
import unittest

import phase9_report as report


class Capture(unittest.TestCase):
    bridge = (Path(__file__).resolve().parents[2] /
              'analysis/t61-remote/gta3/phase9/A/bridge_active')

    def test_omit_every_scheduled_comparison(self):
        _, _, measured = report.timed_intervals(self.bridge)
        _, _, full = report.timed_intervals(self.bridge, keep_checks=True)
        self.assertTrue(any(row.checks for row, _ in full))
        self.assertTrue(any(row.mode == 0 and row.frame % 61 == 0 for row, _ in full))
        self.assertEqual(measured, [(r, dt) for r, dt in full if r.frame % 61])

    def test_reject_damaged_samples(self):
        rows, events = report.select(self.bridge)
        idx = next(i for i, r in enumerate(rows) if r.checks)
        for damage in (dict(checks=0), dict(errors=1), dict(mode=0),
                       dict(mode=4), dict(groups=rows[idx].copies + 1),
                       dict(non_temporal=rows[idx].uploaded + 1)):
            edited = list(rows)
            edited[idx] = rows[idx]._replace(**damage)
            with self.subTest(damage=damage), patch.object(
                    report.phase3_report, 'select', return_value=(edited, events)):
                with self.assertRaises(ValueError):
                    report.timed_intervals(self.bridge)

    def test_complete_blocks_only(self):
        _, _, samples = report.timed_intervals(self.bridge, keep_checks=True)
        block = samples[:16]
        # Use a known order regardless of where the route starts.
        order = [0, 1, 2, 3] * 4
        data = [(r._replace(mode=i), 40 - i) for (r, _), i in zip(block, order)]
        result = list(report.paired({0: data, 1: data[:-1]}))
        self.assertEqual([r['mean_delta_ms'] for r in result], [-1, -2, -3])
        self.assertTrue(all(r['blocks'] == 1 for r in result))
        with self.assertRaises(ValueError):
            list(report.paired({0: data[:-1] + data[:1]}))


if __name__ == '__main__':
    unittest.main()
