"""Offline ratio, HARM and gate conversion checks. Run with python3 tests/test_fm_tone_map.py."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from fm_tone_map import controls, envelope_modes, machine_ratios


class FmToneMap(unittest.TestCase):
    def test_a_steps(self):
        steps = (0.25, 0.5, 0.75, 1, 1.25, 1.5, 1.75, 2, 2.25, 2.5, 2.75, 3,
                 3.25, 3.5, 3.75, 4, 4.25, 4.5, 4.75, 5, 5.5, 6, 6.5, 7, 7.5,
                 8, 8.5, 9, 9.5, 10, 11, 12, 13, 14, 15, 16)
        table = machine_ratios()
        for index, ratio in enumerate(steps):
            with self.subTest(index=index):
                params = controls(index, 63)
                coarse = table[round(params[3] * (len(table) - 1))]
                offset = params.get(239, 0)
                self.assertLessEqual(abs(offset), 0.5)
                self.assertEqual(coarse + offset, ratio)
                if ratio in table:
                    self.assertNotIn(239, params)
                    self.assertEqual(params[3], table.index(ratio) / (len(table) - 1))

    def test_pitch_and_harm_are_independent(self):
        self.assertEqual(controls(9, 63), {3: 7 / 22, 5: 0.5})
        self.assertEqual(controls(23, 63), {3: 13 / 22, 5: 0.5})
        for harm in (37, 62, 63 + 2 / 256, 64, 89):
            self.assertAlmostEqual(controls(9, harm)[5], (harm - 37) / 52)

    def test_operator_modes(self):
        self.assertEqual(envelope_modes(), {})
        self.assertEqual(envelope_modes(0), {228: 1})
        self.assertEqual(envelope_modes(b_trig=1), {229: 0})
        for a in (0, 1):
            for b in (0, 1):
                self.assertEqual(controls(11, 63, a, b),
                                 {3: 8 / 22, 5: 0.5, 228: 1 - a, 229: 1 - b})
        for x in (-1, 0.5, 2):
            with self.assertRaises(ValueError):
                envelope_modes(x, 1)
            with self.assertRaises(ValueError):
                envelope_modes(0, x)

    def test_invalid_values(self):
        for index, harm in ((-1, 63), (9.5, 63), (36, 63), (0, 36), (0, 90), (0, float('nan'))):
            with self.assertRaises(ValueError):
                controls(index, harm)


if __name__ == '__main__':
    unittest.main()
