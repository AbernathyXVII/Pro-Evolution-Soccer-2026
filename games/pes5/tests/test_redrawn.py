"""tools/redrawn.py on pictures made here: python -m unittest games/pes5/tests/test_redrawn.py"""

import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
import redrawn  # noqa: E402

GOLD, GROUND = bytes((250, 145, 25, 128)), bytes((9, 9, 9, 0))


class TestRedrawn(unittest.TestCase):
    def test_a_wall(self):
        """Lit from its right, with a white logo in the middle: that goes, and one half black, half white is cut in it."""
        def lit(x: int, y: int) -> float:
            return 40 + x / 4 + y / 8
        inside = [redrawn.is_logo(0x4F02, i % 512, i >> 9) for i in range(512 * 512)]
        even = redrawn.smooth([255 if hidden else lit(i % 512, i >> 9) for i, hidden in enumerate(inside)], inside)
        for x, y in (256, 225), (180, 180), (330, 300), (20, 470):
            self.assertAlmostEqual(even(x, y), lit(x, y), delta=1.5)
        logo = 8, 4, bytes((0, 0, 0, 255)) * 16 + bytes((255, 255, 255, 255)) * 16
        cut = redrawn.engraved([100.0] * 512 * 512, logo, 256, 256, 200)
        self.assertEqual([round(cut[512 * y + 256]) for y in (100, 200, 300)], [100, 54, 134])
        _, _, rgba = redrawn.painted([100.5] * 512 * 512, [bytes((i, i, i)) for i in range(256)])
        self.assertEqual(rgba[:4], bytes((0, 0, 0, 255)))                       # above the wall
        row = rgba[4 * 512 * 200:4 * 512 * 208:4]
        self.assertEqual((set(row), round(sum(row) / len(row), 1)), ({100, 101}, 100.5))

    @unittest.skipUnless(sys.platform == "win32", "the letters are Windows's")
    def test_a_plate(self):
        """The two lines go for two others in the same gold; what is above them stays."""
        pixels = bytes(y in (20, 160) or y == 220 and x > 99 for y in range(256) for x in range(256))
        head = struct.pack("<4s3I4H", b"\x94\x72\x85\x29", 0, 0, 0x73F5, 1056, 32, 256, 256).ljust(32, b"\0")
        data = b"others" * 6 + head + GROUND + GOLD + bytes(1016) + pixels
        (name, (width, height, rgba)), = redrawn.plate(data).items()
        self.assertEqual((name, width, height), ("73F5 " + redrawn.check(pixels), 256, 256))
        rows = [rgba[1024 * y:1024 * y + 1024] for y in range(256)]
        self.assertEqual((rows[20][:3], rows[21][:3]), (GOLD[:3], GROUND[:3]))
        golden = [sum(row[4 * x:4 * x + 3] == GOLD[:3] for x in range(256)) for row in rows]
        self.assertFalse(any(golden[140:148] + golden[184:200] + golden[236:]))
        self.assertTrue(all(golden[150:182]) and all(golden[202:234]) and max(golden[140:]) < 200)


if __name__ == "__main__":
    unittest.main()
