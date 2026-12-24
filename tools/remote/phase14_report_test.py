"""Regression checks for the captured indexed-draw experiment."""
from collections import namedtuple
from pathlib import Path
import unittest

import phase12_report as draw
import phase14_index as fmt
import phase14_light_report as light
from phase14_confirm import compare
from phase14_report import paired, sections, summarize, validate

ROOT = Path(__file__).resolve().parents[2]/'analysis/t61-remote/gta3/phase14'


class IndexedTest(unittest.TestCase):
    def test_telemetry(self):
        row = namedtuple('Row',fmt.FIELDS)
        logs = (ROOT/'validation/p14a-check.bin').read_bytes()
        records = [row(*values) for values in fmt.ROW.iter_unpack(logs)]
        self.assertEqual(len(records),512)
        for r in records:
            validate(r)
        self.assertEqual(sum(r.checked for r in records),1920)
        original = next(r for r in records if not r.mode)
        for delta in (dict(errors=1), dict(short_list=1), dict(traps=1), dict(no_setup=1),
                      dict(update_cycles=original.setup_cycles+1),
                      dict(st_views_cycles=original.tracker_cycles+1)):
            with self.assertRaises(ValueError):
                validate(original._replace(**delta))

    def test_active_windows(self):
        total = 0
        for scene, expected in zip(draw.SCENES,[34,26]):
            samples, rate = draw.intervals(ROOT/'p14a'/scene,fmt,validate)
            controls, candidate = summarize(samples,rate)
            self.assertEqual(controls['packed'],0)
            self.assertGreater(candidate['no_setup'],700)
            total += controls['checked']+candidate['checked']
            self.assertEqual(next(paired(samples, rate))['blocks'], expected)
            self.assertEqual(sum(r['n'] for r in summarize(samples,rate,True)),len(samples))
            parts = list(sections(ROOT/'p14a'/scene, samples, rate))
            self.assertEqual(len(parts), 12 if scene=='bridge_active' else 10)
            for overall in (controls, candidate):
                selected = [r for r in parts if r['mode']==overall['mode']]
                self.assertEqual(sum(r['n'] for r in selected), overall['n'])
                self.assertEqual(sum(r['checked'] for r in selected), overall['checked'])
        self.assertEqual(total,14843)

    def test_colors(self):
        stable, switching = light.summarize(ROOT/'validation')
        self.assertEqual(stable[1],36)
        self.assertEqual(switching[1],36)
        self.assertAlmostEqual(stable[-1],43.19)
        self.assertAlmostEqual(switching[-1],25.81)
        runs = list(light.variants(ROOT/'validation', ['p14c', 'p14d']))
        self.assertEqual(runs[0], ('p14c', 36, 6.0159, 10.1238))
        with self.assertRaises(ValueError):
            list(light.variants(ROOT/'validation', ['p14d', 'p14d']))

    def test_repeated_runs(self):
        bridge, street = compare(ROOT, ['p14b'])
        self.assertEqual((bridge['fps'], street['fps']), (46.025, 42.255))
        self.assertEqual(bridge['max_input_delay_ms'], 102)
        self.assertEqual(len(compare(ROOT, ['p14b'], True)), 11)
        self.assertEqual(compare(ROOT, ['p14b'], full=True)[0]['frames'], 774)
        both = ['p14c', 'p14d']
        self.assertEqual([r['frames'] for r in compare(ROOT, both)], [1741, 1307])
        self.assertEqual(compare(ROOT, both, full=True)[0]['frames'], 1559)
        for bad in ([], ['p14a'], ['p14b', 'p14b'], ['p14b', 'p14c'], ['missing']):
            with self.assertRaises(ValueError):
                compare(ROOT, bad)


if __name__=='__main__':
    unittest.main()
