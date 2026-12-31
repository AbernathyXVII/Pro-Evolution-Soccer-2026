"""The disc's pictures that have a made-up logo or name inside, with the real one instead: a part of crests_mod.py.

They are the Champions League's opening, four walls of the Master League, the banners of the award ceremonies, two
trophies and the plate of a cup in the museum. Each is drawn on the player's own disc's, with the logos that crests_mod.py
has taken, and has the name that logos.py knows it by. large.py makes each again, as fine as those are.
"""

import functools
import itertools
import math
import operator
import os
import re
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lettering  # noqa: E402
import logos  # noqa: E402
from emblems import bounds, mixed  # noqa: E402

# The disc's

def unpacked(data: bytes, at: int = 0) -> bytes:
    kind, size = struct.unpack_from("<2I", data, at)
    part = data[at + 32:at + 32 + size]
    return zlib.decompress(part) if kind >> 16 == 1 else part


def entry(disc, archive: str, number: int) -> bytes:
    """One of an archive's, unpacked."""
    start = disc.find(archive).lba
    at, size = struct.unpack_from("<2I", disc.read_sectors(start, 4), 8 + 8 * number)
    return unpacked(disc.read_sectors(start + at // 2048, (size + 2047) // 2048)[:size])


def check(data: bytes) -> str:
    """What tells one from the others of its number (port/logos.h)."""
    value = 0x811C9DC5
    for word, in struct.iter_unpack("<I", data):
        value = (value ^ word) * 0x01000193 & 0xFFFFFFFF
    return "%08X" % value


@functools.lru_cache
def places(width: int, height: int) -> list:
    """Which pixel of the picture each one is, in the order of logos.woven."""
    parts = (logos.woven(bytes(i >> shift & 255 for i in range(width * height)), width, height) for shift in (0, 8, 16))
    return [low | middle << 8 | high << 16 for low, middle, high in zip(*parts)]


def coloured(pixels: bytes, palette: bytes) -> list:
    """The colour of each, a from 0 to 255."""
    if len(palette) == 64:                                  # 16 colours, and two pixels in each byte
        order, pixels = range(16), [one for both in pixels for one in (both & 15, both >> 4)]
    else:
        order = ((i & ~0x18) | (i & 8) << 1 | (i & 16) >> 1 for i in range(256))
    colours = [palette[4 * i:4 * i + 3] + bytes((min(255, round(palette[4 * i + 3] * 255 / 128)),)) for i in order]
    return [colours[i] for i in pixels]


def emblems(data: bytes, side: int) -> dict:
    """{name: (pixels, palette, picture)} of the flags, "F00" and on, and of the crests, "40" and on, by the club's number:
    entry 466 of 0_TEXT.AFS has them 64 x 64, entry 464 32 x 32."""
    out = {}
    for group, name, first in (0, "F%02X", 0), (1, "%02X", 0x40):
        count, palette, table = struct.unpack_from("<3I", data, 12 + 12 * group)
        palette = data[palette:palette + 1024]
        for i in range(count):
            number, size, at = struct.unpack_from("<2HI", data, table + 8 * i)
            pixels = zlib.decompress(data[at:at + size])
            out[name % (first + number)] = pixels, palette, (side, side, b"".join(coloured(pixels, palette)))
    return out


def stored(data: bytes, number: int) -> tuple:
    """(pixels, palette, width, height) of the picture an entry has of that number, as they are there."""
    if not logos.in_rows(number):                           # those of the menus are each packed once more
        count, _, table = struct.unpack_from("<3I", data)
        data = b"".join(unpacked(data, at) for at in struct.unpack_from("<%dI" % count, data, table))
    at = re.search(rb"\x94\x72\x85\x29.{8}" + re.escape(struct.pack("<I", number)), data, re.DOTALL).start()
    first, palette, width, height = struct.unpack_from("<4H", data, at + 16)
    bits = 4 if data[at + 25] == 0x14 else 8
    return data[at + first:][:width * height * bits // 8], data[at + palette:][:4 << bits], width, height


def picture(data: bytes, number: int) -> tuple:
    """((width, height, RGBA), the checksum of its pixels)"""
    pixels, palette, width, height = stored(data, number)
    colours = coloured(pixels, palette)
    if not logos.in_rows(number):
        colours = [colour for _, colour in sorted(zip(places(width, height), colours))]
    return (width, height, b"".join(colours)), check(pixels)


# Drawing

def cut(whole: tuple, left: int, top: int, right: int, bottom: int) -> tuple:
    rows = (whole[2][4 * (y * whole[0] + left):4 * (y * whole[0] + right)] for y in range(top, bottom))
    return right - left, bottom - top, b"".join(rows)


def spans(first: int, last: int, count: int) -> list:
    """For each of `count` pixels, those it covers from first to last and how much, 1 in all. If they are larger than it,
    the two nearest."""
    step, out = (last - first) / count, []
    for i in range(count):
        if step >= 1:
            a, b = first + i * step, first + (i + 1) * step
            out.append([(p, (min(b, p + 1) - max(a, p)) / step) for p in range(int(a), min(last, math.ceil(b)))])
        else:
            p, much = divmod(first + (i + 0.5) * step - 0.5, 1)
            much = much * much * (3 - 2 * much)             # so that an edge stays one
            out.append([(max(int(p), first), 1 - much), (min(int(p) + 1, last - 1), much)])
    return out


def resized(whole: tuple, width: int, height: int, box: tuple = ()) -> list:
    """What is drawn in it, or what is in the box, at that size: [(r, g, b, a)], a from 0 to 255."""
    left, top, right, bottom = box or bounds(whole)
    return mixed(whole, spans(left, right, width), spans(top, bottom, height))


def averaged(rows: list, count: int) -> list:
    """That many rows of numbers, each the mean of those it covers."""
    out = []
    for near in spans(0, len(rows), count):
        lines, weights = [rows[p] for p, _ in near], [much for _, much in near]
        out.append([sum(map(operator.mul, column, weights)) for column in zip(*lines)])
    return out


def straight(t: float) -> tuple:
    return 0, 1 - t, t, 0


def bent(t: float) -> tuple:
    return t * (t * (2 - t) - 1) / 2, t * t * (3 * t - 5) / 2 + 1, t * (t * (4 - 3 * t) + 1) / 2, t * t * (t - 1) / 2


def larger(rows: list, times: int, curve) -> list:
    """`times` as many rows and columns of numbers. The curve says how much each has of the four nearest, by how far it is
    from the second to the third."""
    for _ in range(2):
        out, last = [], len(rows) - 1
        for i in range(len(rows) * times):
            second, t = divmod((i + 0.5) / times - 0.5, 1)
            a, b, c, d = curve(t)
            near = (rows[min(max(int(second) + k, 0), last)] for k in (-1, 0, 1, 2))
            out.append([a * p + b * q + c * r + d * s for p, q, r, s in zip(*near)])
        rows = list(zip(*out))
    return rows


def around(rows: list, end) -> list:
    """The least or the most, as `end` is, of each number and the eight around it."""
    wide = [[end(row[max(x - 1, 0):x + 2]) for x in range(len(row))] for row in rows]
    return [[end(near) for near in zip(*wide[max(y - 1, 0):y + 2])] for y in range(len(rows))]


def finer(whole: tuple, times: int) -> tuple:
    """One that there is no larger one of, `times` larger and with edges as sharp: there each is near the darkest or the
    lightest of those around it, not between. An edge is where these are apart, and no more so a pixel further: metal that
    goes from dark to light has none."""
    width, height, rgba = whole
    if times == 1:
        return whole
    out = bytearray(b"\xFF" * (len(rgba) * times * times))
    for k in range(3):
        rows, made = [rgba[i:i + 4 * width:4] for i in range(k, len(rgba), 4 * width)], bytearray()
        low, high = around(rows, min), around(rows, max)
        steep = [[1 + 2 * min(1, max(0, (b - a) / 28 - 1)) * min(1, max(0, 3 - 2 * (d - c) / max(1, b - a)))
                  for a, b, c, d in zip(*lines)] for lines in zip(low, high, around(low, min), around(high, max))]
        for lines in zip(larger(rows, times, bent), *(larger(part, times, straight) for part in (low, high, steep))):
            for value, a, b, much in zip(*lines):
                if much > 1:
                    value = a + (b - a) * min(1, max(0, ((value - a) / (b - a) - 0.5) * much + 0.5))
                made.append(min(255, max(0, int(value + 0.5))))
        out[k::4] = made
    return width * times, height * times, bytes(out)


def together(side: int, parts: list, under: bytes = b"") -> tuple:
    """side x side: each part a picture, where it goes and how large, on what is there already."""
    out = bytearray(under.ljust(4 * side * side, b"\0"))
    for part, left, top, width, height in parts:
        for i, colour in enumerate(resized(part, width, height, (0, 0, *part[:2]))):
            at, colour = 4 * ((top + i // width) * side + left + i % width), bytes(map(round, colour))
            if colour[3] > out[at + 3]:
                out[at:at + 4] = colour
    return side, side, bytes(out)


# The Champions League's opening

BALL, ARCH = (340, 0, 940, 593), (400, 610, 876, 876)       # in its logo, 1280 wide


def blurred(rows: list, reach: int) -> list:
    """Each the mean of those up to `reach` away in its row, then in its column, and the same again."""
    for _ in range(4):
        out = []
        for row in rows:
            sums, last = [0, *itertools.accumulate(row)], len(row)
            out.append([(sums[min(x + reach + 1, last)] - sums[max(x - reach, 0)]) / (2 * reach + 1)
                        for x in range(last)])
        rows = list(zip(*out))
    return rows


def glossy(whole: tuple, width: int, height: int, ball: bool, reach: int) -> tuple:
    """Its shape in the dark blue of the disc's ball, lit from the top left; a ball shines and has a violet side."""
    shape = [colour[3] / 255 for colour in resized(whole, width, height)]
    soft = blurred([shape[i:i + width] for i in range(0, width * height, width)], reach)
    out = bytearray()
    for i, alpha in enumerate(shape):
        if alpha < 0.004:
            out += bytes(4)
            continue
        y, x = divmod(i, width)
        rise = ((soft[y][x + 2] if x < width - 2 else 0) - (soft[y][x - 2] if x > 1 else 0)) * 0.55
        rise += ((soft[y + 2][x] if y < height - 2 else 0) - (soft[y - 2][x] if y > 1 else 0)) * 0.83
        rise *= reach / 2.2
        light, violet = max(0, rise * 1.5 - 0.12) ** 1.3, 0
        if ball:
            u, v = 2 * x / width - 1, 2 * y / height - 1
            front = math.sqrt(max(0, 1 - u * u - v * v))
            light += max(0, 0.72 * front - 0.42 * u - 0.55 * v) ** 14 * 0.85
            violet = max(0, 0.55 * u + 0.6 * v - 0.25) * (1 - front)
        light, dark = min(1, light), 1 - min(0.55, max(0, -rise) * 0.9)
        colour = 8 * dark + 70 * violet, 8 * dark, 84 * dark + 20 * violet
        out += bytes(min(255, round(c + (255 - c) * light)) for c in colour) + bytes((round(alpha * 255),))
    return width, height, bytes(out)


def opening(logo: tuple, pieces: tuple) -> tuple:
    """Its four pictures: the ball, large and small, the logo, and the pieces: the name's two shadows and a plate. Then the
    last three again, four times as large."""
    arch = cut(logo, *ARCH)
    left, top, right, bottom = bounds(arch)
    shape = (right - left) / (bottom - top)
    ball, arch = glossy(cut(logo, *BALL), 500, 508, True, 5), glossy(arch, 460, round(460 / shape), False, 3)
    wide = round(29 * shape * 6 / 7)                        # the game's 512 x 448 fill a 4:3 screen

    def small(times: int) -> dict:
        def part(what: tuple, *where) -> tuple:
            return what, *(times * number for number in where)
        side, plate = 128 * times, part(arch, 64 - wide // 2, 98, wide, 29)
        shadows = b"".join(bytes(map(round, colour)) for colour in resized(pieces, side, 90 * times, (0, 0, 128, 90)))
        return {"4EDC": together(side, [part(ball, 11, 1, 105, 126)]), "4EDB": together(side, [plate], shadows),
                "Champions League 128": together(side, [part(ball, 22, 1, 82, 95), plate])}
    return {"4EDD": together(512, [(ball, 6, 2, 500, 508)]), **small(1)}, small(4)


# The walls of the Master League

WALLS = {0x4F01: 145, 0x4F02: 146, 0x4EFB: 140, 0x4EFD: 142}    # where each is in E_TEXT.AFS
TOP, BOTTOM = 32, 480                                       # of its 512 rows: the others are black


def light(r: float, g: float, b: float) -> float:
    return 0.3 * r + 0.59 * g + 0.11 * b


def is_logo(wall: int, x: int, y: int) -> bool:
    """Whether the made-up logo, or its shade, is there."""
    def oval(middle: int, row: int, wide: int, high: int) -> bool:
        return ((x - middle) / wide) ** 2 + ((y - row) / high) ** 2 <= 1
    if wall == 0x4F01:
        return oval(256, 235, 109, 120) or 170 <= x < 330 and 328 <= y < 398
    if wall == 0x4F02:
        return oval(256, 225, 116, 116) or 150 <= x < 360 and 290 <= y < 396
    return x >= 160 and y >= 130 and oval(402, 388, 232, 242)


def smooth(values: list, hidden: list):
    """A function of x and y: a surface through the values that are not hidden, as even as can be over the others."""
    n, sums, counts = 128, [0.0] * 128 * 128, [0] * 128 * 128    # in squares of 4 x 4
    for i in range(512 * TOP, 512 * BOTTOM):
        if not hidden[i]:
            square = (i >> 11) * n + (i % 512 >> 2)
            sums[square] += values[i]
            counts[square] += 1
    known = [i for i in range(n * n) if counts[i] > 7]
    level = [sums[i] / counts[i] if counts[i] > 7 else 0 for i in range(n * n)]
    middle, first, last = sum(level[i] for i in known) / len(known), TOP >> 2, (BOTTOM >> 2) - 1
    unknown = [i for i in range(n * first, n * (last + 1)) if counts[i] <= 7]
    for i in unknown:
        level[i] = middle
    around = [(i, i - 1 if i % n else i + 1, i + 1 if i % n < n - 1 else i - 1, i - n if i // n > first else i + n,
               i + n if i // n < last else i - n) for i in unknown]
    for _ in range(900):                                    # each the mean of its neighbours, and a little further
        for i, a, b, c, d in around:
            level[i] += 1.85 * ((level[a] + level[b] + level[c] + level[d]) / 4 - level[i])

    def at(x: int, y: int) -> float:
        x, y = min(max((x - 1.5) / 4, 0), n - 1.001), min(max((y - 1.5) / 4, first), last - 0.001)
        i, x, y = int(y) * n + int(x), x % 1, y % 1
        return ((level[i] * (1 - x) + level[i + 1] * x) * (1 - y)
                + (level[i + n] * (1 - x) + level[i + n + 1] * x) * y)
    return at


def curve(lights: list, values: list) -> list:
    """The mean of the values, each of several numbers, at every light from 0 to 255; past the last ones it goes on."""
    sums, counts, out = [[0.0] * len(values[0]) for _ in range(256)], [0] * 256, {}
    for level, value in zip(lights, values):
        counts[int(level)] += 1
        for k, number in enumerate(value):
            sums[int(level)][k] += number
    for q in range(256):
        near = [(math.exp(-((q - i) / 5) ** 2) * min(counts[i], 400), [number / counts[i] for number in sums[i]])
                for i in range(max(0, q - 59), min(256, q + 60)) if counts[i]]
        weight = sum(much for much, _ in near)
        if weight > 1e-6:
            out[q] = [sum(much * mean[k] for much, mean in near) / weight for k in range(len(values[0]))]
    first, last = min(out), max(out)
    return [out[q] if q in out else [number * q / first for number in out[first]] if q < first
            else [number + q - last for number in out[last]] for q in range(256)]


def bare_walls(walls: dict) -> dict:
    """{wall: (the rows of its light without the logo, its colour at every light)} from the disc's four, {wall: RGBA}."""
    every, bare = range(512 * TOP, 512 * BOTTOM), {}
    colours = {wall: list(struct.iter_unpack("3Bx", rgba)) for wall, rgba in walls.items()}
    lights = {wall: [light(*colour) for colour in colours[wall]] for wall in walls}
    hidden = {wall: [is_logo(wall, i % 512, i >> 9) for i in range(512 * 512)] for wall in walls}
    for wall in (0x4F01, 0x4F02):                           # light from around it, grain from its right
        even, bare[wall] = smooth(lights[wall], hidden[wall]), lights[wall][:]
        for i in every:
            if hidden[wall][i]:
                y, x = divmod(i, 512)
                beside = 380 + abs((x - 380) % 248 - 124)
                bare[wall][i] = even(x, y) * lights[wall][y * 512 + beside] / max(8, even(beside, y))
    same = bare[0x4F02]                                     # the others are it in another light, and hide more
    for wall in (0x4EFB, 0x4EFD):
        both = [i for i in every if not hidden[wall][i] and not hidden[0x4F02][i]]
        turned = [level for level, in curve([same[i] for i in both], [(lights[wall][i],) for i in both])] + [255]
        seen = [turned[int(a)] + (turned[int(a) + 1] - turned[int(a)]) * (a % 1) for a in same]
        apart = smooth([a / max(8, b) for a, b in zip(lights[wall], seen)], hidden[wall])
        bare[wall] = [seen[i] * apart(i % 512, i >> 9) if hidden[wall][i] and i in every else lights[wall][i]
                      for i in range(512 * 512)]
    out = {}
    for wall in walls:
        clear = [i for i in every if not hidden[wall][i]]
        shades = curve([lights[wall][i] for i in clear], [colours[wall][i] for i in clear])
        out[wall] = ([bare[wall][i:i + 512] for i in range(0, 512 * 512, 512)],
                     [bytes(min(255, max(0, round(c * q / (light(*shade) or 1)))) for c in shade)
                      for q, shade in enumerate(shades)])
    return out


def engraved(wall: list, logo: tuple, middle: int, row: int, height: int, times: int = 1) -> list:
    """The logo in the wall, whose grain stays: its black takes light away, its white adds some. The wall is `times` as
    large as the disc's."""
    left, top, right, bottom = bounds(logo)
    width = round(height * (right - left) / (bottom - top) * 6 / 7)
    if width > 400:
        width, height = 400, round(height * 400 / width)
    drawn = [[(light(*colour) / 255, alpha / 255) for *colour, alpha in struct.iter_unpack("4B", row)]
             for row in (logo[2][4 * (y * logo[0] + left):4 * (y * logo[0] + right)] for y in range(top, bottom))]
    tones = sorted(tone for line in drawn for tone, alpha in line if alpha > 0.9)
    low, high = tones[len(tones) // 50], tones[-len(tones) // 50 - 1]
    if high - low < 0.25:                                   # all of one colour
        low, high = 0, max(1, high)
    much = [[1 + alpha * (min(1, max(0, (tone - low) / (high - low))) * 0.8 - 0.46) for tone, alpha in line]
            for line in drawn]
    much = zip(*averaged(list(zip(*averaged(much, height * times))), width * times))
    out, left = wall[:], round((middle - width / 2) * times)
    for y, line in enumerate(much, round((row - height / 2) * times)):
        out[y] = [*wall[y][:left], *map(operator.mul, wall[y][left:], line), *wall[y][left + width * times:]]
    return out


def painted(wall: list, shades: list) -> tuple:
    """In its colours, as few as a palette has: what a pixel is off by goes to the next ones, so nothing is in steps."""
    out, below = bytearray(), [0.0] * 514
    for y in range(512):
        here, below, right = below, [0.0] * 514, 0.0
        for x in range(512):
            if not TOP <= y < BOTTOM:
                out += b"\0\0\0\xFF"
                continue
            wanted = wall[y][x] + right + here[x + 1]
            level = min(255, max(0, int(wanted + 0.5)))
            off = max(-1.0, min(1.0, wanted - level)) / 16
            right = off * 7
            below[x] += off * 3
            below[x + 1] += off * 5
            below[x + 2] += off
            out += shades[level] + b"\xFF"
    return 512, 512, bytes(out)


def large_wall(wall: list, shades: list, logo: tuple, *where) -> tuple:
    """Four times as large as the disc's, and the logo as fine as it is: (width, height, each pixel's light, its colours)."""
    black = [[0] * 2048] * 4 * TOP
    rows = engraved([*black, *larger(wall[TOP:BOTTOM], 4, bent), *black], logo, *where, 4)
    return (2048, 2048, bytes(min(255, max(0, int(level + 0.5))) for row in rows for level in row),
            b"".join(shade + b"\xFF" for shade in shades))


def walls(disc, logo: dict) -> dict:
    """{name: (the wall without a logo, its colours, the logo, where it goes)}"""
    bare = bare_walls({wall: picture(entry(disc, "E_TEXT.AFS", at), wall)[0][2] for wall, at in WALLS.items()})
    out = {"4F01": (0x4F01, "Champions League 64", 256, 252, 280), "4F02": (0x4F02, "Europa League", 256, 254, 290)}
    for country, (_, _, cup) in logos.COUNTRIES.items():
        out.update({"%X %s" % (wall, country): (wall, cup, 372, 318, 296) for wall in (0x4EFB, 0x4EFD)})
    return {name: (*bare[wall], logo[whose], *where) for name, (wall, whose, *where) in out.items() if whose in logo}


# Names. The first font of each is the one most like the disc's, but comes with Office: the second is always there

PLAIN = ("Baskerville Old Face", "Times New Roman"), False, False
SLANTED = ("Century Schoolbook", "Georgia"), True, True
CAPITALS = ("Goudy Old Style", "Palatino Linotype"), True, False
TROPHY = ("Perpetua", "Palatino Linotype"), True, False
SCRIPT = ("Palace Script MT", "Palatino Linotype"), False, True


def names() -> dict:
    """What banner() writes in the place of the disc's, by the checksum of that."""
    out = {"2F6A9A9F": ("AFRICA CUP OF NATIONS", PLAIN, 20, 1.1), "AD9D685F": ("COPA AMÉRICA", SLANTED, 20, 1.13),
           "E86035DF": ("ASIAN CUP", PLAIN, 20, 1.1), "592B7890": ("UEFA EURO", PLAIN, 50, 1.1),
           "0CE2FE3B": ("UEFA Europa League", CAPITALS, 30, 1)}
    for country, (first, second, cup) in logos.COUNTRIES.items():
        out["CEE63AB8 " + country] = first, CAPITALS, 30, 1
        out["1DC94E85 " + country] = cup, CAPITALS, 30, 1
        out["AEE9FF9E " + country] = "%s (%s)" % (cup, second), CAPITALS, 30, 1
    return {"8CAA " + name: what for name, what in out.items()}


def banner(text: str, font: tuple, gap: int, wider: float, times: int = 1) -> tuple:
    """What is written below who lifts a cup: 256 x 16 in 16 greys, or `times` as large."""
    written = lettering.line(text, *font, gap, 0.8 if font == CAPITALS else 0)
    row = -lettering.bounds(lettering.letters("H", *font)["H"][1])[1] / 12     # a capital is 12 rows high
    left, _, right, _ = lettering.bounds(written)
    side, width = 256 * times, times * min(236, round((right - left) / row * wider))
    greys = bytearray(b"\xFF" * (16 * times * side))
    for i, much in enumerate(lettering.covered(written, (left, -14 * row, right, 2 * row), width, 16 * times)):
        greys[i // width * side + (side - width) // 2 + i % width] -= 17 * round(min(1, much * 1.12) * 15)
    return side, 16 * times, b"".join(bytes((grey, grey, grey, 255)) for grey in greys)


def trophy(data: bytes, times: int = 1) -> tuple:
    """The Champions League's, with its metal made whole where a name was and the real one engraved."""
    (width, height, rgba), _ = picture(data, 0x8CA0)
    out = bytearray(rgba)
    for first, last, top, bottom in (200, 314, 202, 229), (180, 332, 234, 253):
        for x, y in itertools.product(range(first, last), range(top + 1, bottom)):
            much = (y - top) / (bottom - top)
            for k in range(4 * (x % width), 4 * (x % width) + 3):       # the metal goes round
                above, below = rgba[4 * width * top + k], rgba[4 * width * bottom + k]
                out[4 * width * y + k] = round(above * (1 - much) + below * much)
    width, height, rgba = finer((width, height, bytes(out)), times)
    out = bytearray(rgba)
    for text, font, gap, middle, row, wide, high in (("UEFA", CAPITALS, 100, 255.5, 205, 84, 22),
                                                     ("CHAMPIONS LEAGUE", TROPHY, 30, 256, 237, 140, 14)):
        written = lettering.line(text, *font, gap)
        left, top, right, _ = lettering.bounds(written)
        wide, high = wide * times, high * times
        cover = lettering.covered(written, (left, top, right, 0), wide, high)

        def at(x: int, y: int) -> float:
            return cover[y * wide + x] if 0 <= x < wide and 0 <= y < high else 0.0
        for y, x in itertools.product(range(-times, high + times), range(-times, wide + times)):
            edge = (at(x - times, y) - at(x + times, y)) * 0.75 + (at(x, y - times) - at(x, y + times)) * 0.35
            i = 4 * ((row * times + y) * width + (round(middle * times - wide / 2) + x) % width)
            glow = edge * 0.8 * (60 + 0.55 * max(out[i:i + 3]))
            for k in range(i, i + 3):
                out[k] = min(255, max(0, round(out[k] * (1 - 0.3 * at(x, y)) + glow)))
    return width, height, bytes(out)


def thick(thin: list) -> list:
    """An outline, a little wider on every side."""
    round_it = [(14 * math.cos(k * math.pi / 8), 14 * math.sin(k * math.pi / 8)) for k in range(16)]
    return thin + [[(x + a, y + b) for x, y in contour] for a, b in round_it for contour in thin]


def shield(data: bytes, times: int = 1) -> tuple:
    """The Europa League's, as it is lifted: its name goes round above the ball, in gold that shines as the metal does."""
    (width, height, rgba), _ = picture(data, 0x8CA0)
    out = bytearray(rgba)
    golden = {i for i in range(64 * width) if 74 < math.dist(divmod(i, width), (105, 128)) < 103
              and rgba[4 * i] - rgba[4 * i + 2] > 7}
    for i in golden:                                        # the made-up name's: as the metal near it
        near = [(4 * j, math.hypot(x, y) ** -3) for x in range(-7, 8) for y in range(-7, 8)
                if (j := i + y * width + x) not in golden]
        for k in range(3):
            out[4 * i + k] = round(sum(rgba[j + k] * much for j, much in near) / sum(much for _, much in near))
    width, height, rgba = finer((width, height, bytes(out)), times)
    out, name = bytearray(rgba), thick(lettering.line("EUROPA LEAGUE", *SCRIPT, 20))
    left, top, right, bottom = lettering.bounds(name)

    def bent_round(x: float, y: float) -> tuple:
        turn, reach = 1.64 * ((x - left) / (right - left) - 0.5), 80 + 17 * (bottom - y) / (bottom - top)
        return 128 + reach * math.sin(turn), 105 - reach * math.cos(turn)
    name = [[bent_round(*point) for point in contour] for contour in name]
    for i, much in enumerate(lettering.covered(name, (0, 0, 256, 64), width, 64 * times)):
        for k, gold in enumerate((2.55, 1.7, 0.75), 4 * i):
            out[k] = round(out[k] * (1 - much) + min(255, out[k] * gold) * much)
    return width, height, bytes(out)


def plate(data: bytes, times: int = 1) -> tuple:
    """The same cup's in the museum: the two lines of its name, in the disc's gold."""
    (width, height, rgba), _ = picture(data, 0x73F5)
    ground, below = rgba[-4:], [rgba[i:i + 4] for i in range(4 * width * 140, len(rgba), 4)]
    gold = max(set(below) - {ground}, key=below.count)
    width, height, rgba = finer((width, height, rgba[:4 * width * 140] + ground * (width * (height - 140))), times)
    out = bytearray(rgba)
    for text, left, right, top in ("EUROPA", 15, 253, 148), ("LEAGUE", 24, 250, 200):
        name, wide = thick(lettering.line(text, *SCRIPT, 20)), (right - left) * times
        for i, much in enumerate(lettering.covered(name, lettering.bounds(name), wide, 36 * times)):
            at, much = 4 * ((top * times + i // wide) * width + left * times + i % wide), min(1, much * 1.1)
            out[at:at + 3] = bytes(round(a + (b - a) * much) for a, b in zip(ground, gold[:3]))
    return width, height, bytes(out)


def pictures(disc, logo: dict) -> tuple:
    """{the name logos.py knows it by: the picture}, with the logos there are: {competition: its picture}. Then what makes
    each again, larger, for large.py: (a function, what of)."""
    small, large = {}, {}
    for name, (wall, shades, *what) in walls(disc, logo).items():
        small[name], large[name] = painted(engraved(wall, *what), shades), (large_wall, wall, shades, *what)
    for name, what in names().items():
        small[name], large[name] = banner(*what), (banner, *what, 8)
    for at, number, how in (106, 0x8CA0, trophy), (105, 0x8CA0, shield), (725, 0x73F5, plate):
        data = entry(disc, "0_TEXT.AFS", at)
        name = "%X %s" % (number, picture(data, number)[1])
        small[name], large[name] = how(data), (how, data, 4)
    if "Champions League" in logo:
        first, again = opening(logo["Champions League"], picture(entry(disc, "E_TEXT.AFS", 229), 0x4EDB)[0])
        small.update(first)
        large.update((name, (tuple, one)) for name, one in again.items())      # those are made already
    return small, large


def others(disc) -> dict:
    """{(pixels, palette, width): what makes it again, larger} of the banners' grounds, the trophies and the museum's plates
    that stay as the disc has them."""
    out = {}
    for at in *range(94, 113), 725:
        data = entry(disc, "0_TEXT.AFS", at)
        for number in (0x73F2, 0x73F3, 0x73F4, 0x73F6) if at == 725 else (0x8CA9,) if at in (105, 106) else (0x8CA9, 0x8CA0):
            pixels, palette, width, height = stored(data, number)
            out[pixels, palette, width] = finer, picture(data, number)[0], 8 if height == 32 else 4
    return out
