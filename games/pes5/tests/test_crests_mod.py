"""tools/crests_mod.py without Wikipedia and without the disc: python -m unittest games/pes5/tests/test_crests_mod.py"""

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
import urllib.parse
import zlib
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..", "tools")]
import crests_mod  # noqa: E402
import emblems  # noqa: E402
import large  # noqa: E402
import logos  # noqa: E402
from test_emblems import png  # noqa: E402

LIST, FINER = ([line.split("|") for line in lines.split("\n") if line]
               for lines in (crests_mod.PICTURES, crests_mod.SHARPER))
FEW = [one for one in FINER if one[0] in ("F00", "F05", "7B")]
RED, GREEN = (png(20, 20, lambda x, y: colour) for colour in ((255, 0, 0, 255), (0, 255, 0, 255)))
PALETTE = bytes(4) + bytes((200, 40, 40, 128)) + bytes(1016)
RED_AGAIN = tuple, (8, 8, bytes((255, 0, 0, 255)) * 64)         # what makes one of redrawn.py's, larger


def emblem(key: str, side: int) -> bytes:
    """The disc's own: a box of a duller red, and a pixel above it that no other has."""
    own = [key for key, _, _ in FEW].index(key)
    return bytes(2 if i == own else side // 8 <= i // side < side * 7 // 8 for i in range(side * side))


def on_disc() -> bytes:
    """An archive with the pictures of ON_DISC, all yellow, those of FEW and the cups."""
    def packed(data: bytes) -> bytes:
        data = zlib.compress(data)
        return struct.pack("<2I24x", 1 << 16, len(data)) + data
    entries = {724: struct.pack("<3I", 0, 0, 12)}
    for entry, number in crests_mod.ON_DISC.values():
        entries[entry] = struct.pack("<4I", 1, 0, 12, 16) + packed(
            struct.pack("<4s3I4H", b"\x94\x72\x85\x29", 0, 0, number, 32, 32 + 128 * 128, 128, 128).ljust(32, b"\0")
            + bytes(128 * 128) + bytes((255, 255, 0, 128)) + bytes(1020))
    for entry, side in (466, 64), (464, 32):
        pixels, table = [zlib.compress(emblem(key, side)) for key, _, _ in FEW], b""
        for i, (key, _, _) in enumerate(FEW):
            table += struct.pack("<2HI", int(key[-2:], 16) - (0x40 if len(key) == 2 else 0), len(pixels[i]),
                                 1084 + sum(map(len, pixels[:i])))
        entries[entry] = bytes(12) + struct.pack("<6I", 2, 36, 1060, 1, 36, 1076) + PALETTE + table + b"".join(pixels)
    head, body = bytearray(b"AFS\0" + struct.pack("<I", 1023) + bytes(8 * 1023)), b""
    for entry, data in entries.items():
        group = packed(data)
        struct.pack_into("<2I", head, 8 + 8 * entry, len(head) + len(body), len(group))
        body += group + bytes(-len(group) % 2048)
    return bytes(head) + body


class TestCrestsMod(unittest.TestCase):
    def test_the_list(self):
        """Each club that port/clubs.h names and each competition of logos.py, once; then the disc's flags and the rest."""
        with open(os.path.join(HERE, "..", "port", "clubs.h"), encoding="utf-8") as file:
            clubs = re.findall(r'\{0x([0-9A-F]{2}), (?:u8)?"[^"]+", "', file.read())
        self.assertEqual(sorted(key for key, _, _ in LIST if len(key) == 2), sorted(clubs))
        names = set(logos.LOGOS).union(*logos.COUNTRIES.values())
        self.assertEqual(sorted([key for key, _, _ in LIST if len(key) > 2] + list(crests_mod.SAME)), sorted(names))
        self.assertEqual([key for key, _, _ in FINER], ["F%02X" % i for i in range(108)]
                         + [club for club in ("%02X" % i for i in range(0x40, 0xC8)) if club not in clubs])
        self.assertLessEqual({crests_mod.SHORT, *crests_mod.SAME.values()}.union(*(getattr(crests_mod, name) for name in (
            "LOOSE", "CUT", "CLEAR", "RING", "PARTS", "UNDER", "SYMBOL", "ON_DISC"))), {key for key, _, _ in LIST + FINER})

    def test_taking(self):
        """One is there from before, one is taken, one Wikipedia does not know and one it can't give."""
        page = [{"title": "Fichier:A b.svg", "imageinfo": [{"url": "x", "thumburl": "small"}]},
                {"title": "Fichier:Wide.svg", "imageinfo": [{"url": "x", "thumburl": "large"}]},
                {"title": "Fichier:Gone.svg", "missing": True}, {"title": "Fichier:C.png", "imageinfo": [{"url": "none"}]}]
        renamed = [{"from": "File:" + p["title"][8:], "to": p["title"]} for p in page]
        asked = []

        def fetch(url):
            asked.append(url)
            if url == "none":
                raise urllib.error.HTTPError(url, 404, "", {}, io.BytesIO())
            return RED if url in ("small", "large") else json.dumps(
                {"query": {"normalized": renamed, "pages": page}}).encode()
        with tempfile.TemporaryDirectory() as folder, contextlib.redirect_stdout(None), \
                mock.patch.multiple(crests_mod, TAKEN=folder, fetch=fetch, WIDE={"Wide.svg": 1280}):
            with open(crests_mod.taken("it", "Old.svg"), "wb") as file:
                file.write(RED)
            missing = crests_mod.take([("it", "Old.svg"), ("fr", "A b.svg"), ("fr", "Gone.svg"), ("fr", "C.png"),
                                       ("fr", "Wide.svg")])
            self.assertEqual(missing, [("fr", "Gone.svg"), ("fr", "C.png")])
            self.assertEqual(sorted(os.listdir(folder)), ["fr A b.png", "fr Wide.png", "it Old.png"])
        self.assertEqual(asked[1:3] + asked[4:], ["small", "none", "large"])
        for url, wide, name in (asked[0], 500, "A.b"), (asked[3], 1280, "Wide"):
            self.assertRegex(url, "//fr.wikipedia.org/.*%s.*iiurlwidth=%d&" % (name, wide))
        self.assertNotIn("Old", asked[0])

    def test_fifty_at_once(self):
        """The API answers for no more."""
        asked = []

        def fetch(url):
            if url == "x":
                return RED
            names = urllib.parse.parse_qs(url)["titles"][0].split("|")
            asked.append(len(names))
            pages = [{"title": name, "imageinfo": [{"url": "x"}]} for name in names]
            return json.dumps({"query": {"pages": pages}}).encode()
        with tempfile.TemporaryDirectory() as folder, contextlib.redirect_stdout(None), \
                mock.patch.multiple(crests_mod, TAKEN=folder, fetch=fetch):
            self.assertEqual(crests_mod.take([("en", "%d.svg" % i) for i in range(120)]), [])
            self.assertEqual((asked, len(os.listdir(folder))), ([50, 50, 20], 120))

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

    def test_set_right(self):
        """What a file has otherwise than the disc: the width, the white, a ring, what is under it, the ball's colours."""
        def at(picture, x, y):
            return tuple(picture[2][4 * (picture[0] * y + x):][:4])
        flag = emblems.read_png(png(8, 4, lambda x, y: (x, 0, 0, 255)))
        self.assertEqual([at(crests_mod.three_by_two(flag, first), x, 3)[0] for first in (1, -2) for x in (0, 5)],
                         [1, 6, 0, 3])
        half = crests_mod.without_white(emblems.read_png(png(2, 2, lambda x, y: (51 + 204 * x,) * 3 + (255,))), 1)
        self.assertEqual([at(half, x, y) for x, y in ((0, 0), (0, 1))] + [at(half, 1, 1)[3]],
                         [(51, 51, 51, 255), (0, 0, 0, 204), 0])
        ring = crests_mod.with_ring(emblems.read_png(png(20, 20, lambda x, y: (255, 255, 255 * (y > 10), 255))), 5, 9)
        self.assertEqual([at(ring, *place)[:3] for place in ((10, 18), (10, 2), (10, 12))],
                         [(139, 133, 135), (255, 255, 255), (255, 255, 255)])
        clear = 40, 40, bytes(6400)
        self.assertEqual([at(crests_mod.under(clear, (1, 2, 3), lambda x, y: x - 20), x, 9) for x in (10, 30)],
                         [(0, 0, 0, 0), (1, 2, 3, 255)])
        self.assertTrue(crests_mod.star(250, 40) > 0 > max(crests_mod.star(150, 40), crests_mod.star(250, 270)))
        grey = emblems.read_png(png(20, 20, lambda x, y: (99, 99, 99, 255) if x < 9 else (99, 0, 0, 255 if x > 10 else 0)))
        ball = crests_mod.ball(grey, (128, 128, bytes((1, 2, 3, 255)) * 128 * 128))
        self.assertEqual([at(ball, x, 9)[:3] for x in (4, 15)], [(1, 2, 3), (99, 0, 0)])

    def test_the_mod(self):
        """The whole of it, with a red square for every picture but one; then it is left alone."""
        def drawn(disc, logo):
            self.assertEqual(sorted(name for name in logo if "Champions " in name),
                             ["Champions League", "Champions League 64"])
            return {"4F01": (64, 64, bytes((0, 255, 0, 255)) * 64 * 64)}, {"Champions League 128": RED_AGAIN}

        def cup(models):
            self.assertEqual(models, struct.pack("<3I", 0, 0, 12))
            return "0C1D2E3F", struct.pack("<2I", 0xFFFF0003, 7)
        with tempfile.TemporaryDirectory() as folder, contextlib.redirect_stdout(None), \
                mock.patch.multiple(crests_mod, TAKEN=os.path.join(folder, "taken"),
                                    fetch=lambda url: b'{"query": {"pages": []}}', SHARPER="\n".join(map("|".join, FEW)),
                                    LOOSE={"B5": (50, 0, 0, 20, 20)}, CLEAR={}, PARTS={}, UNDER={},
                                    SYMBOL={"Champions League": {64: 10}}), \
                mock.patch.multiple(crests_mod.redrawn, pictures=drawn,
                                    others=lambda disc: {(bytes(4096), PALETTE, 128): RED_AGAIN}), \
                mock.patch.object(crests_mod.relief, "cup", cup), \
                mock.patch.object(crests_mod.iso9660.Iso9660, "open") as image:
            disc, data = image.return_value.__enter__.return_value, on_disc()
            disc.find.return_value.lba = 7
            disc.read_sectors.side_effect = lambda first, count: data[2048 * (first - 7):2048 * (first - 7 + count)]
            os.mkdir(crests_mod.TAKEN)
            for key, language, name in LIST + FEW:
                if key != "F05":                            # which Wikipedia no longer has
                    with open(crests_mod.taken(language, name), "wb") as file:
                        file.write(GREEN if key == "LaLiga" else RED)
            mod = os.path.join(folder, "mods", crests_mod.NAME)
            for _ in range(2):
                self.assertEqual(crests_mod.main("image", folder), 0)
            self.assertEqual(image.call_count, 1)
            self.assertEqual(sorted(os.listdir(mod)), ["emblems.bin", "logos.bin", "textures"])
            self.assertEqual(os.path.getsize(os.path.join(mod, "emblems.bin")), 69 * (4 + 4096 + 1024 + 1024 + 1024))
            for key, side in ("F00", 64), ("7B", 32), ("F05", 64):
                name = large.texture(logos.woven(emblem(key, side), side, side), PALETTE, side) + ".png"
                self.assertEqual(name in os.listdir(os.path.join(mod, "textures")), key != "F05")
                if key != "F05":                            # as large and in that box, in the disc's red
                    with open(os.path.join(mod, "textures", name), "rb") as file:
                        width, height, rgba = emblems.read_png(file.read())
                    self.assertEqual((width, height, rgba[4 * (width * width // 2 + width // 2):][:4]),
                                     (8 * side, 8 * side, bytes((200, 40, 40, 128))))
                    self.assertEqual([rgba[4 * width * y + 3] for y in (side - 1, side, 7 * side - 1, 7 * side)],
                                     [0, 128, 128, 0])
            textures = {name[:-4] for name in os.listdir(os.path.join(mod, "textures"))}
            with open(os.path.join(mod, "logos.bin"), "rb") as file:
                data = file.read()
        self.assertIn(large.texture(bytes(4096), PALETTE, 128, True), textures)
        at, found = 0, {}
        while at < len(data):
            number, check, league, country, _, _, pixels, palette = struct.unpack_from("<II4BII", data, at)
            at += 20 + pixels + palette
            found[number, league, country] = data[at - pixels - palette:at - palette], data[at - palette:at], check
            if pixels == 128 * 128:
                self.assertIn(large.texture(*found[number, league, country][:2], 128), textures)
        self.assertEqual(found[0xFFFF0003, 5, 0], (struct.pack("<2I", 0xFFFF0003, 7), b"", 0x0C1D2E3F))
        self.assertIn(bytes((0, 255, 0, 128)), found[0x4F01, 5, 0][1])
        for league in 4, 5:                                         # Division 1 has LaLiga's where the player's is Spain's
            self.assertEqual(bytes((0, 255, 0, 128)) in found[0x4E51, 4, league][1], league == 5)


if __name__ == "__main__":
    unittest.main()
