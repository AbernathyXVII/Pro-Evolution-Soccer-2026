"""tools/lettering.py: python -m unittest games/pes5/tests/test_lettering.py"""

import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
import lettering  # noqa: E402


class TestLettering(unittest.TestCase):
    def test_covered(self):
        """A square with a square hole that ends in the middle of pixels."""
        ring = [[(0, 0), (0, 10), (10, 10), (10, 0)], [(2.5, 2.5), (7.5, 2.5), (7.5, 7.5), (2.5, 7.5)]]
        cover = lettering.covered(ring, (0, 0, 10, 10), 10, 10)
        self.assertEqual([cover[10 * y + x] for x, y in ((0, 0), (2, 5), (2, 2), (5, 5))], [1, 0.5, 0.75, 0])

    @unittest.skipUnless(sys.platform == "win32", "they are Windows's")
    def test_letters(self):
        """Times, for the first font is on no PC: a capital is 662 high, O has a hole and small ones are capitals too."""
        fonts = ("No Such Font", "Times New Roman"), True
        found = lettering.letters("IO", *fonts)
        self.assertEqual([len(found[letter][1]) for letter in "IO"], [1, 2])
        self.assertAlmostEqual(lettering.bounds(found["I"][1])[1], -662, delta=5)
        ring = found["O"][1]
        self.assertAlmostEqual(lettering.covered(ring, lettering.bounds(ring), 1, 1)[0], 0.44, delta=0.02)
        written = lettering.line("Ii i", *fonts, gap=100, small=0.5)
        self.assertEqual([round(lettering.bounds([contour])[1] / -331) for contour in written], [2, 1, 1])
        starts, wide = [lettering.bounds([contour])[0] for contour in written], found["I"][0]
        inside = lettering.bounds(found["I"][1])[0]
        self.assertAlmostEqual(starts[1] - starts[0], wide + 100 - inside / 2, delta=1)
        self.assertAlmostEqual(starts[2] - starts[1], wide / 2 + 100 + 300, delta=1)


if __name__ == "__main__":
    unittest.main()
