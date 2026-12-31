#!/usr/bin/env python3
"""The crests and the logos as large as their pictures are, where the game is drawn finer than on a PS2.

    python games/pes5/tools/large.py <crests> <logos> <the mod's folder>

The first two are the folders that emblems.py and logos.py have made the mod from. This adds its "textures": each crest
and each logo again, 512 x 512 (256 for the smallest), under the name that PCSX2 gives to the small one's texture
(engine/host/include/ps2host/texture_pack.h). The game goes on loading the small one, and the graphics card draws the
large one in its place. crests_mod.py adds those of the crests and of the flags that the disc has, and what redrawn.py
makes: the walls, the banners and the trophies. They belong to the clubs and to the competitions: never committed, as the
others.
"""

import collections
import concurrent.futures
import math
import os
import statistics
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import logos  # noqa: E402
from emblems import bounds, read_png, write_png  # noqa: E402
from redrawn import resized  # noqa: E402

LOW = (1 << 64) - 1
SECRET = bytes.fromhex(                                     # XXH3's own
    "b8fe6c3923a44bbe7c01812cf721ad1cded46de9839097db7240a4a4b7b3671fcb79e64eccc0e578825ad07dccff7221b8084674f743248ee035"
    "90e6813a264c3c2852bb91c300cb88d0658b1b532ea371644897a20df94e3819ef46a9deacd8a8fa763fe39c343ff9dcbbc7c70b4f1d8a51e04bcd"
    "b45931c89f7ec9d9787364eac5ac8334d3ebc3c581a0fffa1363eb170ddd51b7f0da49d316552629d4689e2b16be587d47a1fc8ff8b8d17ad031ce"
    "45cb3a8f95160428afd7fbcabb4b407e")


def hashed(data: bytes) -> int:
    """XXH3, 64 bits, of more than 240 bytes or of 17 to 128."""
    def mixed(at: int, secret: int) -> int:
        (a, b), (c, d) = struct.unpack_from("<2Q", data, at), struct.unpack_from("<2Q", SECRET, secret)
        return (a ^ c) * (b ^ d) & LOW ^ (a ^ c) * (b ^ d) >> 64

    def ended(out: int) -> int:
        out = (out & LOW ^ (out & LOW) >> 37) * 0x165667919E3779F9 & LOW
        return out ^ out >> 32
    if len(data) <= 128:
        return ended(len(data) * 0x9E3779B185EBCA87 + sum(
            mixed(i, 2 * i) + mixed(len(data) - 16 - i, 2 * i + 16) for i in range(0, (len(data) + 1) // 2, 16)))

    def words(where: bytes, at: int) -> tuple:
        return struct.unpack_from("<8Q", where, at)

    def add(at: int, secret: int) -> None:
        for i, (value, key) in enumerate(zip(words(data, at), words(SECRET, secret))):
            key ^= value
            sums[i ^ 1] += value
            sums[i] += (key & 0xFFFFFFFF) * (key >> 32)
    sums = [0xC2B2AE3D, 0x9E3779B185EBCA87, 0xC2B2AE3D27D4EB4F, 0x165667B19E3779F9, 0x85EBCA77C2B2AE63, 0x85EBCA77,
            0x27D4EB2F165667C5, 0x9E3779B1]
    for at in range(0, len(data) - 64, 64):
        add(at, at % 1024 // 8)
        if at % 1024 == 960 and at + 65 < len(data):
            sums = [((s & LOW) ^ (s & LOW) >> 47 ^ key) * 0x9E3779B1 & LOW for s, key in zip(sums, words(SECRET, 128))]
    add(len(data) - 64, 121)
    out, keys = len(data) * 0x9E3779B185EBCA87, words(SECRET, 11)
    for i in range(0, 8, 2):
        both = ((sums[i] & LOW) ^ keys[i]) * ((sums[i + 1] & LOW) ^ keys[i + 1])
        out += both ^ both >> 64
    return ended(out)


def texture(pixels: bytes, palette: bytes, width: int, rows: bool = False) -> str:
    """PCSX2's name for the texture of these pixels and of this palette. The pixels are in the order the menus' go to the GS
    in, or in rows; with 16 colours there are two in each byte."""
    few = len(palette) == 64
    height = len(pixels) * (2 if few else 1) // width
    if few:                                                 # 32 x 16 a block
        each, blocks = [one for both in pixels for one in (both & 15, both >> 4)], bytearray(len(pixels))
        for i, one in enumerate(each):
            y, x = divmod(i, width)
            at = ((x & 1) << 3 | (x & 2) << 4 | ((x ^ y + 2) & 4) << 4 | (x & 24) >> 2
                  | (y & 1) << 4 | (y & 2) >> 1 | (y & 4) << 5 | (y & 8) << 5)
            blocks[((y // 16) * (width // 32) + x // 32) * 256 + at // 2] |= one << 4 * (at & 1)
    else:                                                   # 32-bit pixels, 8 x 8 a block, in twos from two rows by turns
        sent, line = logos.woven(pixels, width, height) if rows else pixels, 2 * width
        blocks = b"".join(sent[(y + row) * line + x + pair:(y + row) * line + x + pair + 8]
                          for y in range(0, height // 2, 8) for x in range(0, line, 32)
                          for first in (0, 2, 4, 6) for pair in (0, 8, 16, 24) for row in (first, first + 1))
        palette = b"".join(palette[4 * j:4 * j + 4] for j in ((i & ~0x18) | (i & 8) << 1 | (i & 16) >> 1 for i in range(256)))
    return "%x-%x-%08x" % (hashed(bytes(blocks)), hashed(palette), (0x14 if few else 0x13)
                           | (width.bit_length() - 1) << 6 | (height.bit_length() - 1) << 10)


def placed(picture: tuple, side: int, left: int, top: int, right: int, bottom: int) -> tuple:
    """What is drawn in it, in that box of a texture."""
    width, out = right - left, bytearray(4 * side * side)
    for i, (r, g, b, a) in enumerate(resized(picture, width, bottom - top)):
        at = 4 * ((top + i // width) * side + left + i % width)
        out[at:at + 4] = bytes((round(r), round(g), round(b), round(a * 128 / 255)))
    return side, side, bytes(out)


def enlarged(picture: tuple, side: int, free: int) -> tuple:
    """What emblems.reduced() makes, `free` pixels short of the side, with the detail the picture has."""
    left, top, right, bottom = bounds(picture)
    scale = min((side - free) / (bottom - top), (side - free) / ((right - left) * 7 / 8))
    width, height = round((right - left) * 7 / 8 * scale), round((bottom - top) * scale)
    left, top = (side - width) // 2, (side - height) // 2
    return placed(picture, side, left, top, left + width, top + height)


def flat(pixels: list, width: int) -> set:
    """Those with their own colour on all four sides, and nothing seen through."""
    return {i for i in range(width + 1, len(pixels) - width - 1) if 0 < i % width < width - 1 and all(
        pixels[j][3] > 250 and max(abs(a - b) for a, b in zip(pixels[i], pixels[j])) < 24
        for j in (i, i - 1, i + 1, i - width, i + width))}


def toned(picture: tuple, small: tuple) -> tuple:
    """It in the colours of the disc's small one. Each that is flat becomes what the disc has in most of its places, unless
    that is another drawing's, and the others move as those near them do."""
    left, top, right, bottom = bounds(small)
    width, found, tones = right - left, collections.defaultdict(list), []
    ours, disc = resized(picture, width, bottom - top), resized(small, width, bottom - top)
    both = flat(disc, width)
    places = [(*ours[i][:3], *disc[i][:3], i in both) for i in flat(ours, width)]
    for one in places:
        found[tuple(round(c / 32) for c in one[:3])].append(one)
    for same in found.values():
        used = [one for one in same if one[6]]              # where the disc's is flat too
        few = 8 * len(used) < len(same)                     # thin there: then all, if the disc's are of about one colour
        used = same if few else used
        middle = [statistics.median(c) for c in zip(*used)]
        move = [b - a for a, b in zip(middle, middle[3:6])]
        spread = max(statistics.median(abs(one[k] - middle[k]) for one in places if math.dist(one[:3], middle[:3]) < 48)
                     for k in (3, 4, 5)) if few else 0
        if len(used) > 3 and max(map(abs, move)) < 128 and spread < 40:
            tones.append((len(used), middle[:3], move))
    known, out = {}, bytearray(picture[2])
    for i in range(0, len(out), 4):
        colour = picture[2][i:i + 3]
        if colour not in known:
            near = [count / (math.dist(colour, middle) ** 2 + 64) ** 2 for count, middle, _ in tones]
            known[colour] = bytes(min(255, max(0, round(c + sum(n * move[k] for n, (_, _, move) in zip(near, tones))
                                                        / (sum(near) + 1e-6)))) for k, c in enumerate(colour))
        out[i:i + 3] = known[colour]
    return (*picture[:2], bytes(out))


def edged(picture: tuple) -> tuple:
    """What logos.edged() makes, 256 x 256: the logo with all its detail on that dark edge, soft as it is."""
    dark = 32, 32, b"".join(bytes((0, 0, 0, round(colour[3]))) for colour in logos.edged(picture))
    _, _, logo = enlarged(picture, 232, 16)
    out = bytearray()
    for i, (_, _, _, under) in enumerate(resized(dark, 256, 256, (0, 0, 32, 32))):
        x, y = i % 256 - 8, i // 256 - 8
        r, g, b, a = logo[4 * (232 * y + x):4 * (232 * y + x) + 4] if 0 <= x < 232 and 0 <= y < 232 else (0, 0, 0, 0)
        alpha = a + under * (128 - a) / 128
        out += bytes((round(r * a / alpha), round(g * a / alpha), round(b * a / alpha), round(alpha))) if alpha else bytes(4)
    return 256, 256, bytes(out)


def draw(path: str, side: int, club: bool, result: str) -> None:
    with open(path, "rb") as file:
        picture = read_png(file.read())
    if picture[0] != side:                                  # or it is the disc's own: there is no larger one
        write_png(result, enlarged(picture, 256, 16) if side == 32 and club else edged(picture) if side == 32
                  else enlarged(picture, 512, 1024 // side))


def make(result: str, how, *what) -> None:
    """One of redrawn.py's."""
    *pixels, colours = how(*what)
    colours = bytearray(colours)
    colours[3::4] = colours[3::4].translate(bytes(round(alpha * 128 / 255) for alpha in range(256)))
    write_png(result, (*pixels, bytes(colours)))


def over(path: str, small: tuple, *results: str) -> None:
    """In the place of the disc's 64 x 64 one and of its 32 x 32 one, in their colours."""
    with open(path, "rb") as file:
        picture = toned(read_png(file.read()), small)
    for side, result in zip((512, 256), results):
        write_png(result, placed(picture, side, *(edge * side // 64 for edge in bounds(small))))


def main(crests: str, logo: str, mod: str, own: dict | None = None, redrawn: dict | None = None) -> None:
    """`own`: for the names of the disc's own two textures, where its picture is and the disc's 64 x 64. `redrawn`: what makes
    each of redrawn.py's, for the name that logos.py knows it by or for its texture's."""
    wanted, whole, folder = {}, dict(redrawn or {}), os.path.join(mod, "textures")
    with open(os.path.join(mod, "emblems.bin"), "rb") as file:
        paths = {int(name[:2], 16): os.path.join(crests, name) for name in os.listdir(crests)}
        while team := file.read(4):
            for side in (64, 32):
                name = texture(logos.woven(file.read(side * side), side, side), file.read(1024), side)
                wanted[name] = paths[int.from_bytes(team, "little")], side, True
    with open(os.path.join(mod, "logos.bin"), "rb") as file:
        for name, side, number, *_ in logos.wanted(logo):
            pixels, palette = struct.unpack_from("<2I", file.read(20), 12)
            pixels, palette = file.read(pixels), file.read(palette)
            if name in whole:
                width = 256 if len(palette) == 64 else math.isqrt(len(pixels))
                whole[texture(pixels, palette, width, logos.in_rows(number))] = whole.pop(name)
            elif side:
                wanted[texture(pixels, palette, side)] = os.path.join(logo, name + ".png"), side, False
    os.makedirs(folder, exist_ok=True)
    with concurrent.futures.ProcessPoolExecutor(4) as pool:
        for made in [*(pool.submit(draw, *what, os.path.join(folder, name + ".png")) for name, what in wanted.items()),
                     *(pool.submit(over, *what, *(os.path.join(folder, name + ".png") for name in names))
                       for names, what in (own or {}).items()),
                     *(pool.submit(make, os.path.join(folder, name + ".png"), *what) for name, what in whole.items())]:
            made.result()
    print(f"{len(os.listdir(folder))} textures in {folder}")


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(*sys.argv[1:])
