"""Offline checks for four-way interleaved draw experiments."""
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch
import unittest

from phase8_report import paired, pooled


def block():
    order = (0,0,1,0,2,0,3,1,1,2,1,3,2,2,3,3)
    return [(SimpleNamespace(mode=mode), 30 - mode) for mode in order]


class Blocks(unittest.TestCase):
    def test_ignore_partial_blocks(self):
        rows = list(paired({7: block()[:4], 8: block(), 9: block()[3:]}))
        self.assertEqual([r['mean_delta_ms'] for r in rows], [-1, -2, -3])
        self.assertEqual([r['faster'] for r in rows], [1, 1, 1])

    def test_two_way_repeat(self):
        rows = list(paired({7: [item for item in block() if item[0].mode < 2] * 2}))
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0]['mean_delta_ms'], -1)

    def test_pool_each_interval_once(self):
        first = [(SimpleNamespace(mode=0), 40), (SimpleNamespace(mode=1), 32)]
        second = [(SimpleNamespace(mode=0), 25), (SimpleNamespace(mode=1), 30)] * 2
        with patch('phase8_report.timed_intervals',
                   side_effect=[(0, 1, first), (500000, 1, second)]):
            control, candidate = pooled([Path('B'), Path('C')], 'street_active')
        self.assertEqual(control['n'], 3)
        self.assertEqual(control['fps'], 33.3333)
        self.assertEqual(control['low1'], 25)
        self.assertEqual(candidate['p99'], 32)

    def test_reject_unbalanced(self):
        with self.assertRaises(ValueError):
            list(paired({42: block()[:1] * 16}))


if __name__ == '__main__':
    unittest.main()
