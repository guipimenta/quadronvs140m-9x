"""Check archived D3D8 readbacks against projection and clipping predictions."""
from pathlib import Path
import re
import unittest


def expected(device, frame, *, invert_y=False, clip=True):
    colors = []
    for y in range(24):
        for x in range(32):
            i = (23 - y if invert_y else y) * 32 + x
            if clip and frame and i % 7 == 2:
                color = 0  # cleared black
            elif i % 13 == 6:
                color = 0x001f
            else:
                left_green = (i // 3 + device + frame) % 2
                right_half = (i // 5) % 2
                color = 0x07e0 if left_green != right_half else 0xf800
            colors.append(color)
    return colors


class ProjectionTest(unittest.TestCase):
    directory = Path(__file__).resolve().parents[2]/'analysis/t61-remote/gta3/phase13/validation'

    def check_records(self, name, fixed):
        text = (self.directory/name).read_text()
        predictions = []
        for d in range(2):
            for f in range(3):
                mapped = fixed or f == 2
                correct = expected(d, f)
                drawn = expected(d, f, invert_y=not mapped, clip=mapped)
                errors = [i for i in range(768) if correct[i] != drawn[i]]
                for i in errors[:4]:
                    predictions.append(f'tile {i} expected {correct[i]:04x} got {drawn[i]:04x}')
                status = 'FAIL' if errors else 'ok'
                predictions.append(f'{status} device={d} frame={f} tiles=768 wrong={len(errors)}')
        self.assertEqual(re.findall(r'^(?:tile |(?:ok|FAIL) device=).*$', text, re.M), predictions)
        self.assertTrue(text.strip().endswith('exit code 0' if fixed else 'exit code 1'))
        self.assertIn('PASS: 0 failures' if fixed else 'FAIL: 4 failures', text)

    def test_original_projection(self):
        for name in ('sceneBase.txt', 'sceneBind.txt'):
            with self.subTest(name=name):
                self.check_records(name, False)

    def test_converted_projection(self):
        self.check_records('sceneProject.txt', True)


if __name__ == '__main__':
    unittest.main()
