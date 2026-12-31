"""tools/redrawn.py on pictures made here: python -m unittest games/pes5/tests/test_redrawn.py"""

import math
import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
import redrawn  # noqa: E402

GOLD, GROUND = bytes((250, 145, 25, 128)), bytes((9, 9, 9, 0))


def picture(number: int, colours: bytes, pixels: bytes) -> bytes:
    """A 256 x 256 one as the disc has it, after others."""
    head = struct.pack("<4s3I4H", b"\x94\x72\x85\x29", 0, 0, number, 1056, 32, 256, 256).ljust(32, b"\0")
    return b"others" * 6 + head + colours.ljust(1024, b"\0") + pixels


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
        wall, shades = [[100.0] * 512] * 512, [bytes((i, i, i)) for i in range(256)]
        cut = redrawn.engraved(wall, logo, 256, 256, 200)
        self.assertEqual([round(cut[y][256]) for y in (100, 200, 300)], [100, 54, 134])
        width, height, pixels, _ = redrawn.large_wall(wall, shades, logo, 256, 256, 200)
        self.assertEqual((width, height, [pixels[2048 * 4 * y + 1024] for y in (10, 100, 200, 300)]),
                         (2048, 2048, [0, 100, 54, 134]))
        _, _, rgba = redrawn.painted([[100.5] * 512] * 512, shades)
        self.assertEqual(rgba[:4], bytes((0, 0, 0, 255)))                       # above the wall
        row = rgba[4 * 512 * 200:4 * 512 * 208:4]
        self.assertEqual((set(row), round(sum(row) / len(row), 1)), ({100, 101}, 100.5))

    def test_finer(self):
        """Four times as large: an edge takes a pixel of the large one or two, and light that grows goes on growing."""
        def across(values: list) -> list:
            rgba = b"".join(bytes((value, value, value, 255)) for value in values) * 8
            width, height, made = redrawn.finer((8, 8, rgba), 4)
            self.assertEqual((width, height, made[3]), (32, 32, 255))
            return list(made[4 * 32 * 16:4 * 32 * 17:4])
        edge, light = across([0] * 4 + [200] * 4), across([30 * i for i in range(8)])
        self.assertEqual((edge[:15], edge[17:]), ([0] * 15, [200] * 15))
        for x in range(8, 24):
            self.assertAlmostEqual(light[x], (x + 0.5) * 7.5 - 15, delta=1)

    @unittest.skipUnless(sys.platform == "win32", "the letters are Windows's")
    def test_a_plate(self):
        """The two lines go for two others in the same gold; what is above them stays. Also twice as large."""
        pixels = bytes(y in (20, 160) or y == 220 and x > 99 for y in range(256) for x in range(256))
        data = picture(0x73F5, GROUND + GOLD, pixels)
        self.assertEqual(redrawn.picture(data, 0x73F5)[1], redrawn.check(pixels))
        for times in 1, 2:
            width, height, rgba = redrawn.plate(data, times)
            self.assertEqual((width, height), (256 * times, 256 * times))
            rows = [rgba[4 * width * y:4 * width * (y + 1)] for y in range(0, height, times)]
            self.assertLess(max(abs(a - b) for a, b in zip(rows[20][:3] + rows[23][:3], GOLD[:3] + GROUND[:3])), 4)
            golden = [sum(row[4 * x:4 * x + 3] == GOLD[:3] for x in range(width)) for row in rows]
            self.assertFalse(any(golden[140:148] + golden[184:200] + golden[236:]))
            self.assertTrue(all(golden[150:182]) and all(golden[202:234]) and max(golden[140:]) < 200 * times)

    @unittest.skipUnless(sys.platform == "win32", "the letters are Windows's")
    def test_a_shield(self):
        """The gold of the name that was there is metal again, and the new name goes round where that was."""
        metal, gold = bytes((100, 100, 100, 128)), bytes((160, 130, 60, 128))
        pixels = bytes(26 <= y < 29 and 120 <= x < 136 for y in range(256) for x in range(256))
        width, _, rgba = redrawn.shield(picture(0x8CA0, metal + gold, pixels), 2)
        self.assertEqual(rgba[4 * (54 * width + 256):][:4], bytes((100, 100, 100, 255)))
        new = {divmod(i, width) for i in range(len(rgba) // 4) if rgba[4 * i:4 * i + 3] == bytes((255, 170, 75))}
        self.assertGreater(len(new), 500)
        self.assertTrue(all(158 < math.dist(at, (210, 256)) < 196 for at in new))

    @unittest.skipUnless(sys.platform == "win32", "the letters are Windows's")
    def test_a_banner(self):
        """Black on white in the middle, and in the same place when it is larger."""
        ends = []
        for times in 1, 8:
            width, height, rgba = redrawn.banner("SERIE A", redrawn.CAPITALS, 30, 1, times)
            self.assertEqual((width, height, rgba[0], min(rgba)), (256 * times, 16 * times, 255, 0))
            drawn = [i % width for i in range(width * height) if rgba[4 * i] < 128]
            ends.append((min(drawn) / times, max(drawn) / times))
        for one, other in zip(*ends):
            self.assertAlmostEqual(one, other, delta=1.5)


if __name__ == "__main__":
    unittest.main()
