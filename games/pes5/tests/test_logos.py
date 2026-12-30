"""tools/logos.py on pictures made here: python -m unittest games/pes5/tests/test_logos.py"""

import os
import struct
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..", "tools")]
import logos  # noqa: E402
from emblems import read_png  # noqa: E402
from test_emblems import png  # noqa: E402


class TestLogos(unittest.TestCase):
    def test_the_file(self):
        """A cup's logo, an award banner of one country's, a whole picture and a model, as port/logos.h finds them."""
        pictures = {
            "FA Cup.png": png(100, 100, lambda x, y: (255, 0, 0, 255) if y < 50 else (0, 0, 255, 255)),
            "8CAA 1DC94E85 Italy.png": png(256, 16, lambda x, y: (17 * (x % 16),) * 3 + (255,)),
            "4E40.png": png(64, 64, lambda x, y: (4 * x, 4 * y, 0, 255)),
        }
        with tempfile.TemporaryDirectory() as folder:
            for name, data in pictures.items():
                with open(os.path.join(folder, name), "wb") as file:
                    file.write(data)
            with open(os.path.join(folder, "0C1D2E3F.model"), "wb") as file:
                file.write(struct.pack("<2I", 0xFFFF0003, 7))
            logos.main(folder, os.path.join(folder, "logos.bin"))
            with open(os.path.join(folder, "logos.bin"), "rb") as file:
                data = file.read()
        found, at = {}, 0
        while at < len(data):
            number, check, league, country, division, _, pixels, palette = struct.unpack_from("<II4BII", data, at)
            at += 20 + pixels + palette
            found[number] = (check, league, country, division), data[at - pixels - palette:at - palette], data[at - palette:at]
        self.assertEqual(at, len(data))

        # The cup's own two and, where the player's league is England's, the two divisions' cups.
        self.assertEqual({n: whose for n, (whose, _, _) in found.items()}, {
            0x4E56: (0, 5, 0, 2), 0x4ECC: (0, 5, 0, 2), 0x4E52: (0, 4, 0, 2), 0x4E50: (0, 4, 0, 2), 0x4EC8: (0, 4, 0, 2),
            0x4EC9: (0, 4, 0, 2), 0x4E40: (0, 5, 0, 2), 0x8CAA: (0x1DC94E85, 4, 3, 2), 0xFFFF0003: (0x0C1D2E3F, 5, 0, 2)})
        self.assertEqual(found[0xFFFF0003][1:], (struct.pack("<2I", 0xFFFF0003, 7), b""))
        place = [0] * 4096                          # which pixel each byte is, a byte of its number at a time
        for shift in (0, 8):
            for at, part in enumerate(logos.woven(bytes(i >> shift & 255 for i in range(4096)), 64, 64)):
                place[at] |= part << shift
        self.assertEqual(sorted(place), list(range(4096)))
        self.assertEqual(place[:12:2], [0, 8, 1, 9, 2, 10])     # the GS's own order for the first row's
        _, pixels, palette = found[0x4E56]
        colours = {i: palette[4 * pixels[place.index(i)]:][:4] for i in (0, 64 * 8 + 32, 64 * 56 + 32)}
        self.assertEqual(list(colours.values()), [bytes(4), bytes((255, 0, 0, 128)), bytes((0, 0, 255, 128))])
        _, pixels, palette = found[0x8CAA]
        self.assertEqual((len(pixels), pixels[:2], palette[60:]), (2048, b"\x10\x32", bytes((255, 255, 255, 128))))

    def test_the_dark_edge(self):
        """In the team selection a logo is 27 pixels high, and the edge around it fades in its second pixel."""
        logo = logos.edged(read_png(png(100, 100, lambda x, y: (255, 0, 0, 255))))
        self.assertEqual([logo[32 * y + 16] for y in (0, 1, 2, 28, 29, 30, 31)],
                         [(0, 0, 0, 45), (0, 0, 0, 128), (255, 0, 0, 128), (255, 0, 0, 128), (0, 0, 0, 128), (0, 0, 0, 45),
                          (0, 0, 0, 0)])


if __name__ == "__main__":
    unittest.main()
