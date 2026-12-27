"""tools/emblems.py on a picture made here: python -m unittest games/pes5/tests/test_emblems.py"""

import os
import struct
import sys
import unittest
import zlib

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
import emblems  # noqa: E402


def png(width: int, height: int, pixel) -> bytes:
    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    rows = b"".join(b"\0" + b"".join(bytes(pixel(x, y)) for x in range(width)) for y in range(height))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


class TestEmblems(unittest.TestCase):
    def test_a_square_in_the_middle(self):
        """Red above, blue below, 80 x 80 off the centre of a clear 200 x 200: 62 rows, 7/8 as wide."""
        def pixel(x, y):
            return ((255, 0, 0, 255) if y < 60 else (0, 0, 255, 255)) if 10 <= x < 90 and 20 <= y < 100 else (9, 9, 9, 0)
        crest = emblems.reduced(emblems.read_png(png(200, 200, pixel)), 64)
        self.assertEqual([crest[64 * y + 32] for y in (0, 1, 30, 33, 62, 63)],
                         [(0, 0, 0, 0), (255, 0, 0, 128), (255, 0, 0, 128), (0, 0, 255, 128), (0, 0, 255, 128), (0, 0, 0, 0)])
        self.assertEqual([x for x in range(64) if crest[64 * 20 + x][3] == 128], list(range(5, 59)))

        data = emblems.indexed(crest)
        self.assertEqual(len(data), 64 * 64 + 1024)
        colour = data[64 * 1 + 32]
        self.assertLess(colour, 8)                  # the first eight are where they are in the GS's order too
        self.assertEqual(data[4096 + 4 * colour:4096 + 4 * colour + 4], bytes((255, 0, 0, 128)))


if __name__ == "__main__":
    unittest.main()
