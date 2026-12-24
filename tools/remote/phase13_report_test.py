"""Check the paired reference and launch comparisons on the archived T61 runs."""
from pathlib import Path
import csv
import shutil
import tempfile
import unittest

from phase13_report import results, section_results


class ReportTest(unittest.TestCase):
    def setUp(self):
        root = Path(__file__).resolve().parents[2]/'analysis/t61-remote/gta3'
        self.controls = [root/'phase12'/tag for tag in ('c', 'd')]
        self.hal = root/'phase13/p13a'

    def test_reference(self):
        bridge, street = results(self.controls, [self.hal])
        self.assertEqual(bridge['baseline_fps'], 40.596)
        self.assertEqual(street['baseline_fps'], 38.411)
        self.assertEqual(bridge['frames'], 788)
        self.assertEqual(street['frames'], 606)
        self.assertEqual(bridge['max_sample_delay_ms'], 124)
        self.assertEqual(street['max_input_delay_ms'], 46)
        self.assertEqual(bridge['faster_than_both'] + street['faster_than_both'], 11)

    def test_control_order(self):
        self.assertEqual(list(results(self.controls, [self.hal])),
                         list(results(self.controls[::-1], [self.hal])))

    def test_repeat_is_distinct(self):
        for trials in ([], [self.hal, self.hal], [self.controls[1]]):
            for summary in (results, section_results):
                with self.assertRaises(ValueError):
                    list(summary(self.controls, trials))

    def test_sections_cover_timed_frames(self):
        runs = [self.hal, self.hal.parent/'p13c']
        parts = list(section_results(self.controls, runs))
        self.assertEqual(len(parts), 11)
        self.assertEqual(parts, list(section_results(self.controls[::-1], runs[::-1])))
        for summary, base in zip(results(self.controls, runs), [1510, 1160]):
            rows = [p for p in parts if p['scene'] == summary['scene']]
            self.assertEqual(sum(p['baseline_frames'] for p in rows), base)
            self.assertEqual(sum(p['frames'] for p in rows), summary['frames'])
            self.assertEqual(rows[0]['start_ms'], 200)
            self.assertEqual(rows[-1]['end_ms'], 18800 if base == 1510 else 15300)
            self.assertTrue(all(a['end_ms'] == b['start_ms'] for a,b in zip(rows, rows[1:])))

    def test_display_counter_wrap(self):
        run = self.hal.parent/'p13c'
        rows = list(section_results(self.controls, [run]))
        self.assertEqual(rows[0]['fps'], 34.661)
        self.assertEqual(rows[0]['blit_ticks'], 1107485)
        self.assertEqual(rows[0]['baseline_blit_ticks'], 1026670)
        with tempfile.TemporaryDirectory() as tmp:
            stage = Path(tmp)/'wrap'
            shutil.copytree(run, stage, ignore=shutil.ignore_patterns('*.png'))
            path = stage/'bridge_active/blits.csv'
            with path.open() as stream:
                samples = list(csv.DictReader(stream))
            delta = 0xffffffff - int(samples[0]['cycles'])
            for sample in samples:
                sample['cycles'] = (int(sample['cycles']) + delta) & 0xffffffff
            self.assertLess(samples[1]['cycles'], samples[0]['cycles'])
            with path.open('w') as stream:
                writer = csv.DictWriter(stream, samples[0].keys())
                writer.writeheader()
                writer.writerows(samples)
            self.assertEqual(rows, list(section_results(self.controls, [stage])))


if __name__ == '__main__':
    unittest.main()
