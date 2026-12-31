"""tools/large.py's names and pictures: python -m unittest games/pes5/tests/test_large.py"""

import os
import struct
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..", "tools")]
import emblems  # noqa: E402
import large  # noqa: E402
import logos  # noqa: E402
from test_emblems import png  # noqa: E402


class TestLarge(unittest.TestCase):
    def test_the_hash(self):
        """XXH3's own values for its own bytes: with few, with one block of 1024 and with more, whole and not."""
        value, data = 2654435761, bytearray()
        for _ in range(2367):
            data.append(value >> 56)
            value = value * 11400714785074694797 & large.LOW
        for size, wanted in ((24, 0xA3FE70BF9D3510EB), (48, 0x397DA259ECBA1F11), (80, 0xBCDEFBBB2C47C90A), (403, 0xCDEB804D65C6DEA4), (512, 0x617E49599013CB6B), (2048, 0xDD59E2C3A5F038E0),
                             (2240, 0x6E73A90539CF2948), (2367, 0xCB37AEB9E5D361ED)):
            self.assertEqual(large.hashed(bytes(data[:size])), wanted, size)

    def test_the_name(self):
        """The one the game gives to this texture (TexturePackNamesAsPcsx2 in engine/host/tests/host_tests.cpp)."""
        sent = b"".join(struct.pack("<I", i * 0x9E3779B1 & 0xFFFFFFFF) for i in range(32 * 32))
        colours = [struct.pack("<I", i * 0x01020304 + 5 & 0xFFFFFFFF) for i in range(256)]
        palette = b"".join(colours[(i & ~0x18) | (i & 8) << 1 | (i & 16) >> 1] for i in range(256))
        self.assertEqual(large.texture(sent, palette, 64), "766aa2c60ed376cf-62f45f03aa54a692-00001993")
        rows = bytes(i % 251 for i in range(256 * 128))
        self.assertEqual(large.texture(rows, palette, 256, True), large.texture(logos.woven(rows, 256, 128), palette, 256))
        self.assertRegex(large.texture(rows, palette, 256, True), "-00001e13$")
        self.assertEqual(large.texture(rows[:2048], palette[:64], 256), "8e8952f86d1f64c-5aec4b2d3834cc7-00001214")

    def test_with_a_palette(self):
        """One of redrawn.py's, a byte for each pixel: what is solid is so for the GS."""
        with tempfile.TemporaryDirectory() as folder:
            made = os.path.join(folder, "made.png")
            large.make(made, lambda *what: what, 2, 1, b"\1\0", bytes((1, 2, 3, 255, 4, 5, 6, 0)).ljust(1024, b"\0"))
            with open(made, "rb") as file:
                self.assertEqual(emblems.read_png(file.read()), (2, 1, bytes((4, 5, 6, 0, 1, 2, 3, 128))))

    def test_the_pictures(self):
        """A crest fills its texture as the small one does, and one with no more detail than the disc's has none."""
        with tempfile.TemporaryDirectory() as folder:
            source, made = os.path.join(folder, "source.png"), os.path.join(folder, "made.png")
            for side, pixels, club, wide in ((64, 700, True, 512), (32, 700, True, 256), (32, 700, False, 256), (64, 64, True, 0)):
                with open(source, "wb") as file:
                    file.write(png(pixels, pixels, lambda x, y: (255, 0, 0, 255)))
                large.draw(source, side, club, made)
                self.assertEqual(os.path.exists(made), bool(wide))
                if wide:
                    with open(made, "rb") as file:
                        width, height, rgba = emblems.read_png(file.read())
                    os.remove(made)
                    self.assertEqual((width, height, rgba[4 * (wide * wide // 2 + wide // 2):][:4]), (wide, wide, b"\xFF\0\0\x80"))
                    self.assertEqual(rgba[4 * (wide * wide // 2 + 1) + 3], 0)

    def test_the_disc_s_colours(self):
        """Each becomes the disc's: where that is flat, and where it is thin; not where it is another drawing's."""
        def file(x, y):
            return (200, 20, 20, 255) if y < 80 else (20, 200, 20, 255) if y < 160 else (20, 20, 200, 255)

        def disc(x, y):
            odd = (x + y) % 2
            return ((180, 60, 40, 255) if y < 20 else (40 + 30 * odd, 150 + 30 * odd, 40, 255) if y < 40 else
                    (120 * odd, 120 * odd, 60 + 120 * odd, 255))
        picture, small = emblems.read_png(png(256, 240, file)), emblems.read_png(png(64, 60, disc))
        made = large.toned(picture, small)
        flat, thin, other = (made[2][4 * (256 * y + 128):][:4] for y in (40, 120, 200))
        self.assertEqual((flat, thin), (bytes((180, 60, 40, 255)), bytes((55, 165, 40, 255))))
        self.assertLess(max(abs(a - b) for a, b in zip(other, file(0, 200))), 20)


if __name__ == "__main__":
    unittest.main()
