"""tools/relief.py on a cup made here: python -m unittest games/pes5/tests/test_relief.py"""

import math
import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
import relief  # noqa: E402


def strip(number: int, count: int, top: int) -> list:
    """One that goes round the cup, and looks out of it."""
    found = []
    for i in range(count):
        angle = i // 2 * 0.1
        side = math.sin(angle), -math.cos(angle)
        found.append((number, (round(1600 * side[0]), top + 300 * (i & 1), round(1600 * side[1])),
                      (round(-4096 * side[0]), 0, round(-4096 * side[1])), (i, 0)))
    return found


class TestRelief(unittest.TestCase):
    def test_triangles(self):
        """A square with a square hole: eight, none of them over the hole nor the wrong way round."""
        square = [(0, 0), (9, 0), (9, 9), (0, 9)], [(3, 3), (3, 6), (6, 6), (6, 3)]
        points, found = square[0] + square[1], relief.triangles(list(square))
        self.assertEqual(len(found), 8)
        self.assertGreater(min(relief.area([points[i] for i in corners]) for corners in found), 0)
        self.assertEqual(sum(relief.area([points[i] for i in corners]) for corners in found), 81 - 9)
        in_strips = [set(each[i:i + 3]) for each in relief.joined(found) for i in range(len(each) - 2)]
        self.assertCountEqual(in_strips, map(set, found))

    @unittest.skipUnless(sys.platform == "win32", "the letters are Windows's")
    def test_the_cup(self):
        """The 19th of the museum's: the cup stays as it was, and the new letters are where the old ones were."""
        cup, old = [strip(1, 20, -2000), strip(12, 7, -4500)], [strip(number, 40, -3900) for number in (4, 8) * 40]
        parts = relief.packed(bytes(0xB0), cup + old)
        disc = bytes(0x20) + struct.pack("<4I", len(parts), 0x30, 0, 0) + b"".join(parts)
        self.assertEqual(sorted(map(len, relief.strips_of(disc))), [7, 20] + [40] * 80)
        name, model = relief.cup(struct.pack("<21I", 19, 8, *[84] * 19) + disc)
        self.assertEqual((len(name), len(model)), (8, len(disc)))
        found = relief.strips_of(model)                     # some the other way round
        self.assertCountEqual([min(each, each[::-1]) for each in found if each[0][0] in (1, 12)],
                              [min(each, each[::-1]) for each in cup])
        for number, top, bottom, right, triangles in (4, -3942, -3520, -0.35, 60), (8, -3343, -2725, 0.72, 600):
            corners = [vertex[1] for each in found if each[0][0] == number for vertex in each]
            self.assertGreater(len(corners), triangles)
            heights, far = [y for _, y, _ in corners], [math.hypot(x, z) for x, _, z in corners]
            self.assertTrue(top - 30 < min(heights) < top + 9 and bottom - 9 < max(heights) < bottom + 30, number)
            self.assertTrue(1525 - 62 < min(far) and max(far) < 1664 + 39, number)
            self.assertAlmostEqual(max(math.atan2(x, -z) for x, _, z in corners), right, delta=0.03)


if __name__ == "__main__":
    unittest.main()
