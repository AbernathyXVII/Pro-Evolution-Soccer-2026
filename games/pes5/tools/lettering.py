"""The letters of Windows's fonts: their outlines, and how much of each pixel an outline covers.

An outline is a list of contours, and a contour a list of points: 1000 is the body of the font, x goes right, y down,
and y 0 is the line the letters stand on.
"""

import ctypes
import itertools
import math
import struct


def letters(text: str, fonts: tuple, bold: bool = False, italic: bool = False) -> dict:
    """{letter: (how far the next one is, its outline)}, in the first of the fonts that this PC has."""
    gdi, handle = ctypes.WinDLL("gdi32"), ctypes.c_void_p
    gdi.CreateCompatibleDC.restype = gdi.CreateFontW.restype = gdi.SelectObject.restype = handle
    screen, face = handle(gdi.CreateCompatibleDC(None)), ctypes.create_unicode_buffer(64)
    for name in fonts:
        font = handle(gdi.CreateFontW(-1000, 0, 0, 0, 700 if bold else 400, italic, 0, 0, 1, 7, 0, 0, 0, name))
        gdi.SelectObject(screen, font)
        gdi.GetTextFaceW(screen, 64, face)
        if face.value == name:                              # else it is one that Windows chose instead
            break
    metrics, upright = ctypes.create_string_buffer(20), struct.pack("<8h", 0, 1, 0, 0, 0, 0, 0, 1)
    found = {}
    for letter in set(text):
        ask = (screen, ord(letter), 0x102, metrics)         # curves, not fitted to any pixels
        data = ctypes.create_string_buffer(gdi.GetGlyphOutlineW(*ask, 0, None, upright))
        gdi.GetGlyphOutlineW(*ask, len(data), data, upright)
        found[letter] = struct.unpack_from("<h", metrics, 16)[0], contours(data.raw)
    gdi.DeleteDC(screen)
    return found


def contours(data: bytes) -> list:
    """An outline from what GetGlyphOutline gives: for each contour its size, a start, then lines and curves."""
    outline, at = [], 0
    while at < len(data):
        end = at + struct.unpack_from("<I", data, at)[0]
        x, y = struct.unpack_from("<2i", data, at + 8)
        contour, at = [(x / 65536, -y / 65536)], at + 16
        while at < end:
            kind, count = struct.unpack_from("<2H", data, at)
            points = [(x / 65536, -y / 65536) for x, y in struct.iter_unpack("<2i", data[at + 4:at + 4 + 8 * count])]
            at += 4 + 8 * count
            if kind == 1:
                contour += points
                continue
            for i, b in enumerate(points[:-1]):             # each bends a curve, that ends half way to the next
                a, c = contour[-1], points[i + 1]
                if i < count - 2:
                    c = (b[0] + c[0]) / 2, (b[1] + c[1]) / 2
                contour += [tuple(a[k] * (1 - t) ** 2 + 2 * b[k] * t * (1 - t) + c[k] * t * t for k in (0, 1))
                            for t in (n / 8 for n in range(1, 9))]
        outline.append([point for i, point in enumerate(contour) if math.dist(point, contour[i - 1]) > 0.5])
    return outline


def line(text: str, fonts: tuple, bold: bool = False, italic: bool = False, gap: float = 0, small: float = 0) -> list:
    """The outline of a line of text, with `gap` more after each letter. If `small` is not 0, small letters are capitals
    that much as large."""
    shown = [(letter.upper(), small) if small and letter.islower() else (letter, 1) for letter in text]
    found, x, outline = letters("".join(letter for letter, _ in shown), fonts, bold, italic), 0, []
    for letter, size in shown:
        if letter == " ":
            x += 300
            continue
        wide, shape = found[letter]
        outline += [[(x + a * size, b * size) for a, b in contour] for contour in shape]
        x += wide * size + gap
    return outline


def bounds(outline: list) -> tuple:
    """(left, top, right, bottom)"""
    x, y = zip(*itertools.chain(*outline))
    return min(x), min(y), max(x), max(y)


def covered(outline: list, box: tuple, width: int, height: int) -> list:
    """How much of each pixel is inside, from 0 to 1: `box` is the part of the outline to see, at width x height."""
    fine = 8                                                # rows to a pixel; along each the cover is exact
    left, top, right, bottom = box
    crossed = [[] for _ in range(height * fine)]
    for contour in outline:
        flat = [((x - left) * width / (right - left), (y - top) * height * fine / (bottom - top)) for x, y in contour]
        for (x, y), (u, v) in zip(flat, flat[1:] + flat[:1]):
            for row in range(max(0, math.ceil(min(y, v) - 0.5)), min(len(crossed), math.ceil(max(y, v) - 0.5))):
                crossed[row].append((x + (u - x) * (row + 0.5 - y) / (v - y), 1 if v > y else -1))
    out = [0.0] * (width * height)
    for row, crossings in enumerate(crossed):
        turns, start = 0, row // fine * width
        crossings.sort()
        for (a, turn), (b, _) in zip(crossings, crossings[1:]):
            turns += turn
            a, b = max(a, 0), min(b, width)
            if turns and b > a:
                for x in range(int(a), math.ceil(b)):
                    out[start + x] += (min(b, x + 1) - max(a, x)) / fine
    return out
