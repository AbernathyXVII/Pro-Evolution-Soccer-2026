#!/usr/bin/env python3
"""The crests and the logos as large as their pictures are, where the game is drawn finer than on a PS2.

    python games/pes5/tools/large.py <crests> <logos> <the mod's folder>

The first two are the folders that emblems.py and logos.py have made the mod from. This adds its "textures": each crest
and each logo again, 512 x 512 (256 for the smallest), under the name that PCSX2 gives to the small one's texture
(engine/host/include/ps2host/texture_pack.h). The game goes on loading the small one, and the graphics card draws the
large one in its place. They belong to the clubs and to the competitions: never committed, as the others.
"""

import concurrent.futures
import math
import os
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
    """XXH3, 64 bits, of more than 240 bytes."""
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
    out &= LOW
    out = (out ^ out >> 37) * 0x165667919E3779F9 & LOW
    return out ^ out >> 32


def texture(sent: bytes, palette: bytes, side: int) -> str:
    """PCSX2's name for the texture of these pixels, in the order the menus' go to the GS in, and of this palette."""
    line = 2 * side                                         # 32-bit pixels, 8 x 8 a block, in twos from two rows by turns
    blocks = b"".join(sent[(y + row) * line + x + pair:(y + row) * line + x + pair + 8]
                      for y in range(0, side // 2, 8) for x in range(0, line, 32)
                      for rows in (0, 2, 4, 6) for pair in (0, 8, 16, 24) for row in (rows, rows + 1))
    colours = b"".join(palette[4 * j:4 * j + 4] for j in ((i & ~0x18) | (i & 8) << 1 | (i & 16) >> 1 for i in range(256)))
    log = side.bit_length() - 1
    return "%x-%x-%08x" % (hashed(blocks), hashed(colours), 0x13 | log << 6 | log << 10)


def enlarged(picture: tuple, side: int, free: int) -> tuple:
    """What emblems.reduced() makes, `free` pixels short of the side, with the detail the picture has."""
    box = left, top, right, bottom = bounds(picture)
    scale = min((side - free) / (bottom - top), (side - free) / ((right - left) * 7 / 8))
    width, height, out = round((right - left) * 7 / 8 * scale), round((bottom - top) * scale), bytearray(4 * side * side)
    first = (side - height) // 2 * side + (side - width) // 2
    for i, (r, g, b, a) in enumerate(resized(picture, width, height, box)):
        at = 4 * (first + i // width * side + i % width)
        out[at:at + 4] = bytes((round(r), round(g), round(b), round(a * 128 / 255)))
    return side, side, bytes(out)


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
        picture = width, _, rgba = read_png(file.read())
    if not side:                                            # redrawn.py's, as it is
        write_png(result, (width, width, bytes(round(c * 128 / 255) if i & 3 == 3 else c for i, c in enumerate(rgba))))
    elif width != side:                                     # or it is the disc's own: there is no larger one
        write_png(result, enlarged(picture, 256, 16) if side == 32 and club else edged(picture) if side == 32
                  else enlarged(picture, 512, 1024 // side))


def main(crests: str, logo: str, mod: str) -> None:
    wanted, folder, ready = {}, os.path.join(mod, "textures"), os.path.join(logo, "large")
    with open(os.path.join(mod, "emblems.bin"), "rb") as file:
        paths = {int(name[:2], 16): os.path.join(crests, name) for name in os.listdir(crests)}
        while team := file.read(4):
            for side in (64, 32):
                name = texture(logos.woven(file.read(side * side), side, side), file.read(1024), side)
                wanted[name] = paths[int.from_bytes(team, "little")], side, True
    with open(os.path.join(mod, "logos.bin"), "rb") as file:
        for name, side, *_ in logos.wanted(logo):
            pixels, palette = struct.unpack_from("<2I", file.read(20), 12)
            pixels, palette, path = file.read(pixels), file.read(palette), os.path.join(ready, name + ".png")
            if os.path.exists(path):
                wanted[texture(pixels, palette, math.isqrt(len(pixels)))] = path, 0, False
            elif side:
                wanted[texture(pixels, palette, side)] = os.path.join(logo, name + ".png"), side, False
    os.makedirs(folder, exist_ok=True)
    with concurrent.futures.ProcessPoolExecutor(4) as pool:
        for made in [pool.submit(draw, *what, os.path.join(folder, name + ".png")) for name, what in wanted.items()]:
            made.result()
    print(f"{len(os.listdir(folder))} textures in {folder}")


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(*sys.argv[1:])
