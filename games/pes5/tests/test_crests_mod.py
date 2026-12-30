"""tools/crests_mod.py without Wikipedia and without the disc: python -m unittest games/pes5/tests/test_crests_mod.py"""

import collections
import contextlib
import io
import json
import os
import re
import struct
import sys
import tempfile
import unittest
import urllib.error
import zlib
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..", "tools")]
import crests_mod  # noqa: E402
import emblems  # noqa: E402
import logos  # noqa: E402
from test_emblems import png  # noqa: E402

LIST = [line.split("|") for line in crests_mod.PICTURES.split("\n") if line]
RED = png(20, 20, lambda x, y: (255, 0, 0, 255))


def on_disc() -> bytes:
    """An E_TEXT.AFS with the pictures of ON_DISC, each blue where its pixel is 1 and yellow elsewhere."""
    def packed(data: bytes) -> bytes:
        data = zlib.compress(data)
        return struct.pack("<2I24x", 1 << 16, len(data)) + data
    entries = collections.defaultdict(list)
    for sides in crests_mod.ON_DISC.values():
        for side, (entry, number) in sides.items():
            rows = bytes(x == 5 and y == 9 for y in range(side) for x in range(side))
            entries[entry].append(packed(
                struct.pack("<4s2I I 4H", b"\x94\x72\x85\x29", 0, 0, number, 32, 32 + side * side, side, side).ljust(32, b"\0")
                + logos.woven(rows, side, side) + bytes((255, 255, 0, 128)) + bytes((0, 0, 255, 128)) + bytes(1016)))
    head, body = bytearray(b"AFS\0" + struct.pack("<I", 260) + bytes(8 * 260)), b""
    for entry, parts in entries.items():
        at = [12 + 4 * len(parts) + sum(map(len, parts[:i])) for i in range(len(parts))]
        group = packed(struct.pack("<3I%dI" % len(parts), len(parts), 0, 12, *at) + b"".join(parts))
        struct.pack_into("<2I", head, 8 + 8 * entry, len(head) + len(body), len(group))
        body += group
    return bytes(head) + body


class TestCrestsMod(unittest.TestCase):
    def test_the_list(self):
        """Each club that port/clubs.h names and each competition of logos.py, once; the API answers for 50 at most."""
        with open(os.path.join(HERE, "..", "port", "clubs.h"), encoding="utf-8") as file:
            clubs = re.findall(r'\{0x([0-9A-F]{2}), (?:u8)?"[^"]+", "', file.read())
        self.assertEqual(sorted(key for key, _, _ in LIST if len(key) == 2), sorted(clubs))
        names = set(logos.LOGOS).union(*logos.COUNTRIES.values())
        self.assertEqual(sorted([key for key, _, _ in LIST if len(key) > 2] + [n for own in crests_mod.ON_DISC for n in own]),
                         sorted(names))
        self.assertLessEqual(max(collections.Counter(language for _, language, _ in LIST).values()), 50)

    def test_taking(self):
        """One is there from before, one is taken, one Wikipedia does not know and one it can't give."""
        page = [{"title": "Fichier:A b.svg", "imageinfo": [{"url": "x", "thumburl": "small"}]},
                {"title": "Fichier:Gone.svg", "missing": True}, {"title": "Fichier:C.png", "imageinfo": [{"url": "none"}]}]
        renamed = [{"from": "File:" + p["title"][8:], "to": p["title"]} for p in page]
        asked = []

        def fetch(url):
            asked.append(url)
            if url == "none":
                raise urllib.error.HTTPError(url, 404, "", {}, io.BytesIO())
            return RED if url == "small" else json.dumps({"query": {"normalized": renamed, "pages": page}}).encode()
        with tempfile.TemporaryDirectory() as folder, mock.patch.multiple(crests_mod, TAKEN=folder, fetch=fetch), \
                contextlib.redirect_stdout(None):
            with open(crests_mod.taken("it", "Old.svg"), "wb") as file:
                file.write(RED)
            missing = crests_mod.take([("it", "Old.svg"), ("fr", "A b.svg"), ("fr", "Gone.svg"), ("fr", "C.png")])
            self.assertEqual(missing, [("fr", "Gone.svg"), ("fr", "C.png")])
            self.assertEqual(sorted(os.listdir(folder)), ["fr A b.png", "it Old.png"])
        self.assertEqual(asked[1:], ["small", "none"])
        self.assertIn("fr.wikipedia.org", asked[0])
        self.assertNotIn("Old", asked[0])

    def test_refused(self):
        """Wikipedia refuses: no half of a mod, for the next build would leave it so."""
        refused = mock.Mock(side_effect=urllib.error.HTTPError("", 403, "", {}, io.BytesIO()))
        with tempfile.TemporaryDirectory() as folder, contextlib.redirect_stdout(None), \
                mock.patch.multiple(crests_mod, TAKEN=os.path.join(folder, "taken"), fetch=refused):
            self.assertEqual(crests_mod.main("image", folder), 1)
            self.assertFalse(os.path.exists(os.path.join(folder, "mods")))

    def test_loose_pieces(self):
        """A star over a crest goes and one outside the box stays; the crest has more pixels than what may go."""
        def pixel(x, y):
            return (9, 9, 9, 255 if 10 <= y < 30 or (y < 4 and (x < 4 or x > 30)) else 0)
        _, _, rgba = crests_mod.without_loose(emblems.read_png(png(40, 40, pixel)), 100, 0, 0, 20, 40)
        self.assertEqual([rgba[4 * (40 * y + x) + 3] for x, y in ((1, 1), (35, 1), (20, 20))], [0, 255, 255])

    def test_the_mod(self):
        """The whole of it, with a red square for every picture; then it is left alone."""
        with tempfile.TemporaryDirectory() as folder, contextlib.redirect_stdout(None), \
                mock.patch.multiple(crests_mod, TAKEN=os.path.join(folder, "taken"), fetch=None,
                                    LOOSE={"B5": (50, 0, 0, 20, 20)}, SYMBOL={"Premier League": {32: 10, 64: 10}}), \
                mock.patch.object(crests_mod.iso9660.Iso9660, "open") as image:
            image.return_value.__enter__.return_value.read_file.return_value = on_disc()
            os.mkdir(crests_mod.TAKEN)
            for _, language, name in LIST:
                with open(crests_mod.taken(language, name), "wb") as file:
                    file.write(RED)
            mod = os.path.join(folder, "mods", crests_mod.NAME)
            for _ in range(2):
                self.assertEqual(crests_mod.main("image", folder), 0)
            self.assertEqual(image.call_count, 1)
            self.assertEqual(sorted(os.listdir(mod)), ["emblems.bin", "logos.bin"])
            self.assertEqual(os.path.getsize(os.path.join(mod, "emblems.bin")), 69 * (4 + 4096 + 1024 + 1024 + 1024))
            with open(os.path.join(mod, "logos.bin"), "rb") as file:
                data = file.read()
        at, spain = 0, None
        while at < len(data):
            number, _, league, country, _, _, pixels, palette = struct.unpack_from("<II4BII", data, at)
            at += 20 + pixels + palette
            if (number, league, country) == (0x4E51, 4, 5):         # Division 1 where the player's league is Spain's
                spain = data[at - pixels - palette:at - palette], data[at - palette:at]
        rows = logos.woven(bytes(x == 5 and y == 9 for y in range(64) for x in range(64)), 64, 64)
        self.assertEqual([spain[1][4 * spain[0][rows.index(value)]:][:4] for value in (1, 0)],
                         [bytes((0, 0, 255, 128)), bytes((255, 255, 0, 128))])


if __name__ == "__main__":
    unittest.main()
