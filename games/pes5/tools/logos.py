#!/usr/bin/env python3
"""The competitions' own logos for PES 5: a folder of PNGs -> the logos.bin that port/logos.h reads.

    python games/pes5/tools/logos.py <folder> "<game's folder>/mods/<a name>/logos.bin"

A logo has its competition's name ("FA Cup.png", the names are those in LOGOS and COUNTRIES) and around it is
transparent: it comes out in the disc's own sizes as a club's crest does (emblems.py). With a size after the name ("Serie
A 64.png") it is for that one alone, and stays as it is if it has it already.

The disc also has pictures with a logo or a made-up name inside. The one that takes a picture's place goes by its number
("4F01.png"), in its size. Where the disc has several of one number, the checksum of its pixels follows ("8CAA
1DC94E85.png"); where the Master League shows the player's own league's, the country does ("4EFB Italy.png").

The museum's cups are models: one that takes the disc's place is as long, goes by its checksum ("0C1D2E3F.model") and
goes in as it is.

The logos belong to their competitions: neither the pictures nor logos.bin are ever committed.
"""

import concurrent.futures
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from emblems import indexed, read_png, reduced  # noqa: E402

# The numbers of the disc's pictures of each, by their side.
LOGOS = {
    "World Cup": {64: 0x4E3F, 128: 0x4ED2},
    "UEFA EURO": {64: 0x4E3E, 128: 0x4ECD},
    "Africa Cup of Nations": {64: 0x4E3C, 128: 0x4EC5},
    "Copa America": {64: 0x4E3B, 128: 0x4EC6},
    "Asian Cup": {64: 0x4E3D, 128: 0x4EC7},
    "Champions League": {64: 0x4E54, 128: 0x4EDE},
    "Europa League": {64: 0x4E53, 128: 0x4EE0},
    "Premier League": {32: 0x4E78, 64: 0x4E49, 128: 0x4ECB},
    "Ligue 1": {32: 0x4E79, 64: 0x4E4A, 128: 0x4ECE},
    "Bundesliga": {32: 0x4E7A, 64: 0x4E4B, 128: 0x4ED0},
    "FA Cup": {64: 0x4E56, 128: 0x4ECC},
    "Coupe de France": {64: 0x4E57, 128: 0x4ECF},
    "DFB-Pokal": {64: 0x4E58, 128: 0x4ED1},
    "Coppa Italia": {64: 0x4E59, 128: 0x4ED6},
    "KNVB Beker": {64: 0x4E5A, 128: 0x4EE2},
    "Copa del Rey": {64: 0x4E5B, 128: 0x4EE4},
    "Serie A": {32: 0x4E7B, 64: 0x4E4C, 128: 0x4ED5},
    "Eredivisie": {32: 0x4E7C, 64: 0x4E4D, 128: 0x4EE1},
    "LaLiga": {32: 0x4E7D, 64: 0x4E4E, 128: 0x4EE3},
}

# In the order of port/competitions.h: the first division, the second and the cup.
COUNTRIES = {
    "England": ("Premier League", "Championship", "FA Cup"),
    "France": ("Ligue 1", "Ligue 2", "Coupe de France"),
    "Germany": ("Bundesliga", "2. Bundesliga", "DFB-Pokal"),
    "Italy": ("Serie A", "Serie B", "Coppa Italia"),
    "Netherlands": ("Eredivisie", "Eerste Divisie", "KNVB Beker"),
    "Spain": ("LaLiga", "LaLiga 2", "Copa del Rey"),
}

# The Master League's leagues A to D: small in its menus, large before the season in the division the player is in.
LEAGUES = {64: (0x4E68, 0x4E69, 0x4E6A, 0x4E6B), 128: (0x4ED8, 0x4ED9, 0x4EDA, 0x4EDF)}
# Division 1, Division 2 and their cups, which are the player's league's: which of its country's three each is.
OURS = {64: ((0x4E51, 0), (0x4E4F, 1), (0x4E52, 2), (0x4E50, 2)), 128: ((0x4E53, 0), (0x4F7B, 1), (0x4EC8, 2), (0x4EC9, 2))}

ANY = 5, 0, 2               # no league of the Master League's, whatever the country and the division


def in_rows(number: int) -> bool:
    """The museum's cups' and the ceremonies' have their pixels in rows, not in the order of an upload as 32-bit ones."""
    return 0x73F0 <= number <= 0x73F9 or number >= 0x8CA0


def woven(rows: bytes, width: int, height: int) -> bytes:
    """8-bit pixels in the order the disc's menus have them: uploaded as 32-bit ones, half as wide and as high."""
    out = bytearray(len(rows))
    for y in range(height):
        line = (y & ~15) * width + ((((y & ~3) >> 1) + (y & 1)) & 7) * width * 2 + (y >> 1 & 1)
        swap = ((y + 2) >> 2 & 1) * 4
        for x in range(width):
            out[line + (x & ~15) * 2 + ((x + swap) & 7) * 4 + (x >> 2 & 2)] = rows[y * width + x]
    return bytes(out)


def ready(picture: tuple) -> list:
    return [(*picture[2][i:i + 3], (picture[2][i + 3] * 128 + 127) // 255) if picture[2][i + 3] else (0, 0, 0, 0)
            for i in range(0, len(picture[2]), 4)]


def edged(picture: tuple) -> list:
    """32 x 32 for the team selection: 27 pixels of logo in a dark edge of one and a half, as the disc's own three there."""
    logo = {(i % 29 + 1, i // 29 + 1): colour for i, colour in enumerate(reduced(picture, 29)) if colour[3]}
    near = {0: 1, 1: 1, 2: 0.85, 4: 0.35}                   # how dark, by the square of the distance
    around = [(x, y, near[x * x + y * y]) for x in range(-2, 3) for y in range(-2, 3) if x * x + y * y in near]
    out = []
    for i in range(32 * 32):
        x, y = i % 32, i // 32
        r, g, b, a = logo.get((x, y), (0, 0, 0, 0))
        dark = max(logo.get((x + dx, y + dy), (0, 0, 0, 0))[3] * much for dx, dy, much in around)
        alpha = a + dark * (128 - a) / 128
        out.append((round(r * a / alpha), round(g * a / alpha), round(b * a / alpha), round(alpha)) if alpha >= 0.5
                   else (0, 0, 0, 0))
    return out


def data(path: str, side: int, plain: bool) -> tuple:
    """(pixels, palette) as the disc has them; `side` is 0 for a whole picture, that stays as it is."""
    with open(path, "rb") as file:
        picture = read_png(file.read())
    width, height = picture[:2]
    pixels = (ready(picture) if not side or (width, height) == (side, side) else edged(picture) if side == 32
              else reduced(picture, side))
    if side:
        width = height = side
    if (width, height) == (256, 16):                    # an award banner: 4 bits
        palette = sorted(set(pixels))
        if len(palette) > 16:
            raise ValueError(f"{path}: {len(palette)} colours, more than 16")
        rows = [palette.index(p) for p in pixels]
        return (bytes(a | b << 4 for a, b in zip(rows[::2], rows[1::2])),
                b"".join(map(bytes, palette)).ljust(64, b"\0"))
    both = indexed(pixels)
    rows, palette = both[:-1024], both[-1024:]
    return rows if plain else woven(rows, width, height), palette


def entry(number: int, check: int, whose: tuple, picture: tuple) -> bytes:
    """One of port/logos.h's: `whose` the league (0-3, 4 the player's, 5 none), the country and the division (2 either)."""
    return struct.pack("<II4BII", number, check, *whose, 0, len(picture[0]), len(picture[1])) + b"".join(picture)


def wanted(folder: str) -> list:
    """[(file, side or 0, number, checksum, whose)] for the pictures the folder has."""
    files = {name[:-4] for name in os.listdir(folder) if name.lower().endswith(".png")}
    found = []

    def add(name: str, side: int, number: int, whose: tuple) -> None:
        for file in (f"{name} {side}", name):
            if file in files:
                found.append((file, side, number, 0, whose))
                return
    for name, numbers in LOGOS.items():
        for side, number in numbers.items():
            add(name, side, number, ANY)
    for country, names in enumerate(COUNTRIES.values()):
        for league in range(4):
            add(names[0], 64, LEAGUES[64][league], (league, country, 2))
            add(names[0], 128, LEAGUES[128][league], (league, country, 0))
            add(names[1], 128, LEAGUES[128][league], (league, country, 1))
        for side, pictures in OURS.items():
            for number, part in pictures:
                add(names[part], side, number, (4, country, 2))
    for file in sorted(files):
        if whole := re.fullmatch(r"([0-9A-F]{4})(?: ([0-9A-F]{8}))?(?: (\w+))?", file):
            number, check, country = whole.groups()
            whose = (4, list(COUNTRIES).index(country), 2) if country else ANY
            found.append((file, 0, int(number, 16), int(check or "0", 16), whose))
    return found


def main(folder: str, result: str) -> None:
    entries = wanted(folder)
    pictures = sorted({(file, side, in_rows(number)) for file, side, number, _, _ in entries})
    with concurrent.futures.ProcessPoolExecutor(4) as pool:
        made = dict(zip(pictures, pool.map(data, [os.path.join(folder, file + ".png") for file, _, _ in pictures],
                                           [side for _, side, _ in pictures],
                                           [plain for _, _, plain in pictures])))
    with open(result, "wb") as file:
        for name, side, number, check, whose in entries:
            file.write(entry(number, check, whose, made[name, side, in_rows(number)]))
        models = sorted(name for name in os.listdir(folder) if name.endswith(".model"))
        for name in models:
            with open(os.path.join(folder, name), "rb") as model:
                whole = model.read()
            file.write(entry(int.from_bytes(whole[:4], "little"), int(name[:-6], 16), ANY, (whole, b"")))
    print(f"{len(entries)} pictures from {len(pictures)} and {len(models)} models in {result}")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
