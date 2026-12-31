#!/usr/bin/env python3
"""The clubs' own crests for PES 5: a folder of PNGs -> the emblems.bin that port/clubs.h reads.

    python games/pes5/tools/emblems.py <folder> "<game's folder>/mods/<a name>/emblems.bin"

A picture's name begins with its club's number in port/clubs.h ("41 Aston Villa.png"), and around the crest it is
transparent. Each comes out in the disc's own two sizes and the way its artists made theirs: 62 of the 64 rows - or
columns, if wide - and 30 of the 32; 7/8 as wide as it is, for the game's 512x448 fills a 4:3 screen; 256 colours, soft
edges. The crests belong to their clubs: neither the pictures nor emblems.bin are ever committed.
"""

import collections
import concurrent.futures
import os
import struct
import sys
import zlib


def read_png(data: bytes) -> tuple:
    """(width, height, RGBA bytes) of a PNG that is not interlaced."""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG")
    at, chunks = 8, collections.defaultdict(bytes)
    while at < len(data):
        size, kind = struct.unpack_from(">I4s", data, at)
        chunks[kind] += data[at + 8:at + 8 + size]
        at += 12 + size
    width, height, depth, colour, _, _, interlaced = struct.unpack(">IIBBBBB", chunks[b"IHDR"])
    if interlaced:
        raise ValueError("an interlaced PNG")
    samples = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[colour]
    raw, stride, step = zlib.decompress(chunks[b"IDAT"]), (width * samples * depth + 7) // 8, max(1, samples * depth // 8)
    before, rows = bytearray(stride), []
    for y in range(height):
        kind, row = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride) if kind else ():
            left, up, corner = row[i - step] if i >= step else 0, before[i], before[i - step] if i >= step else 0
            if kind == 4:
                a, b, c = abs(up - corner), abs(left - corner), abs(left + up - 2 * corner)
                row[i] = (row[i] + (left if a <= b and a <= c else up if b <= c else corner)) & 255
            else:
                row[i] = (row[i] + (left, up, (left + up) >> 1)[kind - 1]) & 255
        rows.append(row)
        before = row
    palette, clear, out = chunks[b"PLTE"], chunks[b"tRNS"], bytearray()
    for row in rows:
        if depth < 8:
            row = [row[i * depth // 8] >> 8 - depth - i * depth % 8 & (1 << depth) - 1 for i in range(width)]
        elif depth == 16:
            row = row[::2]
        if colour == 3:
            for i in row[:width]:
                out += palette[3 * i:3 * i + 3] + bytes((clear[i] if i < len(clear) else 255,))
        else:
            grey = 255 // ((1 << min(depth, 8)) - 1)
            for i in range(0, width * samples, samples):
                rgb = row[i:i + 3] if samples > 2 else [row[i] * grey] * 3
                hidden = clear and depth == 8 and bytes(rgb[:samples]) == clear[1::2]
                out += bytes((*rgb, row[i + samples - 1] if samples in (2, 4) else 0 if hidden else 255))
    return width, height, bytes(out)


def write_png(path: str, picture: tuple) -> None:
    """(width, height, RGBA), or (width, height, a byte for each pixel, the RGBA of the 256 colours)."""
    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    width, height, pixels, *palette = picture
    line = width if palette else 4 * width
    rows = b"".join(b"\0" + pixels[line * y:line * (y + 1)] for y in range(height))
    colours = b"".join(chunk(b"PLTE", b"".join(c[i:i + 3] for i in range(0, 1024, 4))) + chunk(b"tRNS", c[3::4]) for c in palette)
    with open(path, "wb") as file:
        file.write(b"\x89PNG\r\n\x1a\n"
                   + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 3 if palette else 6, 0, 0, 0)) + colours
                   + chunk(b"IDAT", zlib.compress(rows, 1)) + chunk(b"IEND", b""))


def bounds(picture: tuple) -> tuple:
    """(left, top, right, bottom) of what is drawn in it."""
    width, height, rgba = picture
    seen = [divmod(i, width) for i in range(width * height) if rgba[4 * i + 3] > 24]
    return (min(x for _, x in seen), min(y for y, _ in seen), max(x for _, x in seen) + 1, max(y for y, _ in seen) + 1)


def mixed(picture: tuple, across: list, down: list) -> list:
    """It at another size, (r, g, b, a) each: `across` and `down` say which columns and rows, and how much of each."""
    width, _, rgba = picture
    out = []
    for rows in down:
        for columns in across:
            r = g = b = a = 0.0
            for y, much in rows:
                for x, wide in columns:
                    i = 4 * (y * width + x)
                    alpha = rgba[i + 3] * much * wide
                    r, g, b, a = r + rgba[i] * alpha, g + rgba[i + 1] * alpha, b + rgba[i + 2] * alpha, a + alpha
            out.append((r / a, g / a, b / a, a) if a else (0, 0, 0, 0))
    return out


def reduced(picture: tuple, side: int) -> list:
    """The crest alone, side - 2 pixels high or wide in the middle of side x side: (r, g, b, a), a from 0 to 128."""
    left, top, right, bottom = bounds(picture)
    scale = min((side - 2) / (bottom - top), (side - 2) / ((right - left) * 7 / 8))

    def spans(first: int, last: int, scale: float) -> list:
        """For each pixel of the result, the pixels of the picture it covers and how much of each."""
        middle, result = (first + last) / 2, []
        for i in range(side):
            a, b = middle + (i - side / 2) / scale, middle + (i + 1 - side / 2) / scale
            a, b = max(a, first), min(b, last)
            result.append([(p, min(b, p + 1) - max(a, p)) for p in range(int(a), -int(-b // 1))] if b > a else [])
        return result

    area, out = 1 / scale / (scale * 7 / 8), []
    for r, g, b, a in mixed(picture, spans(left, right, scale * 7 / 8), spans(top, bottom, scale)):
        alpha = min(128, round(a / area * 128 / 255))
        out.append((round(r), round(g), round(b), alpha) if alpha else (0, 0, 0, 0))
    return out


def indexed(pixels: list) -> bytes:
    """The pixels at 8 bits each, then their palette in the GS's order (blocks 8-15 and 16-23 of each 32 swapped)."""
    counts = collections.Counter(pixels)
    counts.pop((0, 0, 0, 0), None)

    def measured(box: list) -> tuple:
        wide, axis = max((max(c[k] for c in box) - min(c[k] for c in box), k) for k in range(4))
        return wide * sum(counts[c] for c in box) ** 0.5, axis, box
    boxes = [measured(list(counts))]
    while len(boxes) < 255:                         # median cut: the widest box, by how many pixels it is of, in two
        at = max(range(len(boxes)), key=lambda i: boxes[i][0])
        if not boxes[at][0]:
            break
        _, axis, box = boxes.pop(at)
        box.sort(key=lambda c: c[axis])
        half, total, cut = sum(counts[c] for c in box) / 2, 0, 0
        while cut < len(box) - 1 and (not cut or total < half):
            total += counts[box[cut]]
            cut += 1
        boxes += [measured(box[:cut]), measured(box[cut:])]
    palette, index = [(0, 0, 0, 0)], {(0, 0, 0, 0): 0}
    for _, _, box in boxes:
        weight = sum(counts[c] for c in box)
        index.update((c, len(palette)) for c in box)
        palette.append(tuple(round(sum(c[k] * counts[c] for c in box) / weight) for k in range(4)))
    palette += [(0, 0, 0, 0)] * (256 - len(palette))
    order = [(i & ~0x18) | (i & 8) << 1 | (i & 16) >> 1 for i in range(256)]
    return bytes(index[p] for p in pixels) + b"".join(bytes(palette[i]) for i in order)


def crest(path: str) -> bytes:
    with open(path, "rb") as file:
        picture = read_png(file.read())
    return struct.pack("<I", int(os.path.basename(path)[:2], 16)) + b"".join(indexed(reduced(picture, n)) for n in (64, 32))


def main(folder: str, result: str) -> None:
    paths = sorted(os.path.join(folder, name) for name in os.listdir(folder) if name.lower().endswith(".png"))
    with concurrent.futures.ProcessPoolExecutor(4) as pool:
        crests = list(pool.map(crest, paths))
    with open(result, "wb") as file:
        file.write(b"".join(crests))
    print(f"{len(crests)} crests in {result}")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
