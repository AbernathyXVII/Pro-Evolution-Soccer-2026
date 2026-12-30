"""The Champions League's cup in the museum, with the real name in relief: a part of crests_mod.py.

WEFA, and CHAMPIONSHIP below it, stand out of the disc's. The W and the second line go, and in their place there are a
U and CHAMPIONS LEAGUE, in the same Times and built in the same way: a face as round as the cup, and sides that go back
into it.

A model is a head and its parts. A part is a head of 0xB0 bytes and a VIF packet that fills VU1's buffer: the vertices
of each of its objects, then triangle strips of their indices, with 0x8000 on one that draws no triangle. Here a vertex
is (object, position, normal, texture) and a strip a list of them.
"""

import itertools
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lettering  # noqa: E402
import redrawn  # noqa: E402

BUFFER = 480                                                # VU1's, in vectors of 16 bytes
SIDE = (-3942, 1664), (-3527, 1653), (-3392, 1647), (-3031, 1609), (-2654, 1525)    # the cup's: y, how far out

# The text, the object it takes the place of and its place in the texture, its top and bottom, how wide, where its
# middle is or its right end, and how much simpler than the font's its outline is.
LINES = (
    ("U", 4, (1519, 1552), -3942, -3520, 1, None, -560, 9),
    ("CHAMPIONS", 8, (1536, 1536), -3343, -3063, 0.92, 0, None, 17),
    ("LEAGUE", 8, (1536, 1536), -2980, -2725, 0.92, 0, None, 17),
)


# The disc's model

def codes(data: bytes, at: int, end: int):
    """(code, how many vectors, where they are) of each of a VIF packet's."""
    while at + 4 <= end:
        _, count, code = struct.unpack_from("<HBB", data, at)
        code, at = code & 0x7F, at + 4
        yield code, count, at
        if code >= 0x60:
            at += ((32 >> (code & 3)) * ((code >> 2 & 3) + 1) * count + 31) // 32 * 4
        elif code == 0x20:
            at += 4


def strips_of(model: bytes) -> list:
    strips, (count, at) = [], struct.unpack_from("<2I", model, 0x20)
    for _ in range(count):
        size, objects = struct.unpack_from("<I", model, at)[0], struct.unpack_from("<I", model, at + 0x1C)[0]
        packet = [(many, where) for code, many, where in codes(model, at + 0xB0, at + size)
                  if code in (0x69, 0x65) or code == 0x6D and many != 2]
        vertices, (many, where) = [], packet[-1]
        for i, number in enumerate(struct.unpack_from("<%dH" % objects, model, at + 0x90)):
            columns = ([struct.unpack_from("<%dh" % wide, model, start + 2 * wide * k) for k in range(length)]
                       for (length, start), wide in zip(packet[3 * i:3 * i + 3], (3, 3, 2)))
            vertices += [(number, *vertex) for vertex in zip(*columns)]
        indices = struct.unpack_from("<%dH" % (4 * many), model, where)
        for i, index in enumerate(indices):
            if not index & 0x8000:
                if indices[i - 1] & 0x8000:
                    strips.append(list(indices[i - 2:i]))
                strips[-1].append(index)
        first = 2 + 2 * objects
        done = next((k for k, strip in enumerate(strips) if isinstance(strip[0], int)), len(strips))
        strips[done:] = [[vertices[(index & 0x7FFF) - first >> 2] for index in strip] for strip in strips[done:]]
        at += size
    return strips


def part(head: bytes, groups: dict, indices: list) -> bytes:
    """`groups` the vertices of each object, `indices` (object, which of its vertices, 0x8000 or 0)."""
    def code(kind: int, value: int = 0, count: int = 0) -> bytes:
        return struct.pack("<HBB", value, count, kind)

    def even(data: bytes, size: int = 4) -> bytes:
        return data + bytes(-len(data) % size)
    first, starts = 2 + 2 * len(groups), {}                 # in the buffer: two vectors to an object, four to a vertex
    for number in sorted(groups):
        starts[number] = first
        first += 4 * len(groups[number])
    last, first = first, 2 + 2 * len(groups)
    strips, quads = last + 4 * len(groups), len(indices) // 4
    packet = (code(1, 0x101) + code(5, 1) + code(0x6D, 0xC000, 2)
              + struct.pack("<8H", 0, 0, first, last, 0, 0, strips, strips + quads) + code(5) + code(0x20)
              + struct.pack("<I", 0xFC) + code(0x70, 0xC000, 1) + struct.pack("<I", len(groups)) + code(0x20)
              + struct.pack("<I", 0xF0))
    for i, (number, start) in enumerate(starts.items()):
        count = len(groups[number])
        packet += (code(5, 1) + code(0x6D, 0xC002 + 2 * i, 2)
                   + struct.pack("<8H", 0, 0, start, start + 4 * count, last + 4 * i, 0, 0, 0) + code(5)
                   + code(0x75, 0xC002 + 2 * i, 1) + struct.pack("<2H", count, 0))
    for number, start in starts.items():
        packet += code(1, 0x104)
        for kind, place, column in zip((0x69, 0x69, 0x65), (0x8000, 0x8001, 0x8003), zip(*groups[number])):
            packet += code(kind, place + start, len(column))
            packet += even(b"".join(struct.pack("<%dh" % len(each), *each) for each in column))
    packet += code(5, 1) + code(1, 0x101) + code(0x6D, 0xC000 + strips, quads)
    packet += b"".join(struct.pack("<H", starts[number] + 4 * which | mute) for number, which, mute in indices)
    packet = even(packet + code(5), 16)
    out, objects = bytearray(head), 0x90 + 2 * len(groups)
    struct.pack_into("<5I", out, 0, 0xB0 + len(packet), 0, 0xB0, len(packet) // 16, len(indices))
    struct.pack_into("<I", out, 0x1C, len(groups))
    struct.pack_into("<3I", out, 0x28, objects, last, strips)
    struct.pack_into("<I", out, 0x38, objects)
    out[0x90:0xA0] = even(struct.pack("<%dH" % len(groups), *starts), 16)
    return bytes(out) + packet


def turned(strip: list) -> bool:
    """Whether its first triangle is the wrong way round for the game, which goes by the place of its last index."""
    for i in range(2, len(strip)):
        p, q, r = (vertex[1] for vertex in strip[i - 2:i + 1])
        a, b = [q[k] - p[k] for k in range(3)], [r[k] - p[k] for k in range(3)]
        across = a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]
        inwards = sum(across[k] * vertex[2][k] for vertex in strip[i - 2:i + 1] for k in range(3))
        if abs(inwards) > 1:
            return (inwards > 0) ^ (i & 1)
    raise ValueError("a strip with nothing in it")


def packed(head: bytes, strips: list) -> list:
    """The parts, each with as many strips as the buffer has room for."""
    parts, groups, indices, known = [], {}, [], {}

    def close() -> None:
        indices.extend([(*indices[-1][:2], 0x8000)] * (-len(indices) % 4))
        parts.append(part(head, groups, indices))
    for strip in strips:
        if (len(indices) + turned(strip)) & 1:              # the other way round, if that is another way
            others = [strip[::-1]] + ([[strip[i] for i in (1, 0, 3, 2)]] if len(strip) == 4 else [])
            strip = next((other for other in others if turned(other) != turned(strip)), strip)
        new, objects = set(strip) - set(known), set(groups) | {vertex[0] for vertex in strip}
        odd = (len(indices) + turned(strip)) & 1
        quads = (len(indices) + len(strip) + odd + 3) // 4
        if 2 + 6 * len(objects) + 4 * (len(known) + len(new)) + quads > BUFFER:
            close()
            groups, indices, known, odd = {}, [], {}, turned(strip)
        for vertex in strip:
            if vertex not in known:
                known[vertex] = len(groups.setdefault(vertex[0], []))
                groups[vertex[0]].append(vertex[1:])
        indices += [(vertex[0], known[vertex], 0x8000) for vertex in strip[:1] * odd + strip[:2]]
        indices += [(vertex[0], known[vertex], 0) for vertex in strip[2:]]
    close()
    return parts


# Outlines into strips of triangles

def beside(p: tuple, a: tuple, b: tuple) -> float:
    """Above 0 if p is on the inner side of the line from a to b, of a contour that goes round its letter."""
    return (b[0] - a[0]) * (p[1] - a[1]) - (b[1] - a[1]) * (p[0] - a[0])


def area(contour: list) -> float:
    return sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(contour[-1:] + contour, contour)) / 2


def simpler(contour: list, far: float) -> list:
    """With fewer points, and never further than that from where it was."""
    def between(points: list) -> list:
        if len(points) < 3:
            return points
        a, b = points[0], points[-1]
        off = [abs(beside(p, a, b)) / math.dist(a, b) for p in points[1:-1]]
        i = off.index(max(off)) + 1
        return [a, b] if off[i - 1] <= far else between(points[:i + 1])[:-1] + between(points[i:])
    start = max(range(len(contour)), key=lambda i: contour[i][1] * 3 - contour[i][0])
    contour = contour[start:] + contour[:start]
    end = max(range(len(contour)), key=lambda i: math.dist(contour[i], contour[0]))
    return between(contour[:end + 1])[:-1] + between(contour[end:] + contour[:1])[:-1]


def triangles(contours: list) -> list:
    """The places of the corners of each, in the contours' points in a row; the first contour is the outer one."""
    points, rings, count = [p for contour in contours for p in contour], [], 0
    for contour in contours:
        rings.append(list(range(count, count + len(contour))))
        count += len(contour)
    sides, ring = [(ring[i - 1], v) for ring in rings for i, v in enumerate(ring)], rings[0]

    def crosses(u: int, v: int) -> bool:
        def apart(p: int, q: int, i: int, j: int) -> bool:
            return beside(points[p], points[i], points[j]) * beside(points[q], points[i], points[j]) < 0
        return any(len({u, v, i, j}) == 4 and apart(u, v, i, j) and apart(i, j, u, v) for i, j in sides)
    for hole in sorted(rings[1:], key=lambda ring: -max(points[v][0] for v in ring)):   # a cut to each, the shortest
        _, i, j = min((math.dist(points[u], points[v]), i, j) for i, u in enumerate(ring) for j, v in enumerate(hole)
                      if not crosses(u, v))
        ring = ring[:i + 1] + hole[j:] + hole[:j + 1] + ring[i:]
    found, left = [], ring[:]
    while len(left) > 3:                                    # the corner with nothing in it that is the shortest to cut
        best = None
        for i, v in enumerate(left):
            u, w = left[i - 1], left[(i + 1) % len(left)]
            a, b, c = points[u], points[v], points[w]
            if beside(c, a, b) <= 1e-6 or best and math.dist(a, c) >= best[0]:
                continue
            if not any(min(beside(p, a, b), beside(p, b, c), beside(p, c, a)) >= -1e-9
                       for p in (points[k] for k in left) if p not in (a, b, c)):
                best = math.dist(a, c), i, (u, v, w)
        found.append(best[2])
        del left[best[1]]
    found.append(tuple(left))

    def wide(u: int, corner: int, v: int) -> float:
        (x, y), (z, w) = ([points[end][k] - points[corner][k] for k in (0, 1)] for end in (u, v))
        return abs(math.remainder(math.atan2(y, x) - math.atan2(w, z), math.tau))
    fixed, better = {frozenset(ends) for ends in sides}, True
    while better:                                           # then the better way across each pair of them
        better, pairs = False, {}
        for k, corners in enumerate(found):
            for i in range(3):
                pairs.setdefault(frozenset((corners[i], corners[i - 2])), []).append((k, corners[i - 1]))
        for ends, both in pairs.items():
            if len(both) != 2 or ends in fixed:
                continue
            (k, c), (m, d) = both
            a, b = ends
            p, q = (beside(points[end], points[c], points[d]) for end in (a, b))
            if p * q < -1e-6 and wide(a, c, b) + wide(a, d, b) > math.pi + 1e-6:
                found[k], found[m] = (c, d, a) if p > 0 else (c, a, d), (c, d, b) if q > 0 else (c, b, d)
                better = True
                break
    return found


def joined(found: list) -> list:
    """Triangles into strips, the longest first."""
    pairs, left, strips = {}, set(range(len(found))), []
    for k, corners in enumerate(found):
        for i in range(3):
            pairs.setdefault(frozenset((corners[i], corners[i - 2])), []).append(k)

    def run(k: int, first: int) -> tuple:
        strip, used = [found[k][(first + i) % 3] for i in range(3)], {k}
        while following := [m for m in pairs.get(frozenset(strip[-2:]), ()) if m in left and m not in used]:
            used.add(following[0])
            strip.append(next(v for v in found[following[0]] if v not in strip[-2:]))
        return strip, used

    def neighbours(k: int) -> int:
        return sum(m in left and m != k for i in range(3) for m in pairs[frozenset((found[k][i], found[k][i - 2]))])
    while left:
        strip, used = max((run(k, first) for k in left for first in range(3)),
                          key=lambda each: (len(each[1]), -min(map(neighbours, each[1]))))
        strips.append(strip)
        left -= used
    return strips


# The letters on the cup

def serif(y: float) -> float:
    """Times's are 19 thick, those of the disc's letters 32: what is near the line or the top of a capital moves in."""
    off = -y if y > -331 else y + 662
    if 0 < off < 60:
        off = off * 32 / 19 if off <= 19 else 32 + (off - 19) * 28 / 41
    return -off if y > -331 else off - 662


def on_cup(y: float) -> tuple:
    """How far from the middle the cup's side is there, and how much further for each 1 down."""
    for (a, out), (b, other) in itertools.pairwise(SIDE):
        if y <= b or b == SIDE[-1][0]:
            return out + (other - out) * (y - a) / (b - a), (other - out) / (b - a)


def letter(contours: list, place, number: int, texture: tuple) -> list:
    """Its strips. `place` gives, for a point of it, (the angle round the cup, y, how far out the face is, how far the
    back, the slope of the cup there)."""
    contours = sorted(contours, key=area, reverse=True)     # the outer one first: the others go round the other way

    def vertex(point: tuple, back: bool, along: float, down: float, out: float) -> tuple:
        angle, y, face, behind, _ = place(*point)
        far, long = behind if back else face, math.sqrt(along * along + down * down + out * out) / 4096
        normal = along * math.cos(angle) + out * math.sin(angle), down, along * math.sin(angle) - out * math.cos(angle)
        return (number, (round(math.sin(angle) * far), round(y), round(-math.cos(angle) * far)),
                tuple(round(-k / long) for k in normal), texture)          # which look inwards, as the disc's do
    face = [vertex(point, False, 0, place(*point)[4], 1) for contour in contours for point in contour]
    strips = [[face[v] for v in strip] for strip in joined(triangles(contours))]
    for contour in contours:
        flat, n = [(place(*point)[0] * place(*point)[2], place(*point)[1]) for point in contour], len(contour)
        sides = []                                          # which way the one from each point to the next looks
        for a, b in zip(flat, flat[1:] + flat[:1]):
            sides.append(((b[1] - a[1]) / math.dist(a, b), (a[0] - b[0]) / math.dist(a, b)))
        sharp = [a * c + b * d < math.cos(math.radians(50)) for (a, b), (c, d) in zip(sides[-1:] + sides, sides)]
        starts = [i for i in range(n) if sharp[i]] or [0]
        for start, end in zip(starts, starts[1:] + [starts[0] + n]):
            strip = []
            for i in range(start, end + 1):
                both = i - 1, i
                front = (i,) if i == start and sharp[i] else (i - 1,) if i == end and sharp[end % n] else both
                for back, of in enumerate((front, both)):
                    strip.append(vertex(contour[i % n], back, *map(sum, zip(*(sides[k % n] for k in of))), 0))
            strips.append(strip)
    return strips


def cup(models: bytes, letters: dict = None, looser: float = 1) -> tuple:
    """(the name logos.py knows it by, the model), as long as the disc's, from the museum's 19: it is the last."""
    disc = models[struct.unpack_from("<I", models, struct.unpack_from("<I", models, 4)[0] + 4 * 18)[0]:]
    letters = letters or lettering.letters("".join(line[0] for line in LINES), ("Times New Roman",), True)
    strips = [strip for strip in strips_of(disc) if strip[0][0] not in {line[1] for line in LINES}]
    for text, number, texture, top, bottom, wide, middle, right, far in LINES:
        size = (bottom - top) / 662                         # as high as Times's capitals are
        across = size * wide
        x = middle - sum(letters[each][0] for each in text) * across / 2 if right is None else \
            right - sum(letters[each][0] for each in text) * across
        for each in text:
            def place(u: float, v: float, x: float = x) -> tuple:
                y = bottom + v * size
                out, slope = on_cup(y)
                return (x + u * across) / 1655, y, out + 37, out - 60, -slope
            contours = [simpler([(u, serif(v)) for u, v in contour], far * looser) for contour in letters[each][1]]
            strips += letter(contours, place, number, texture)
            x += letters[each][0] * across
    head = struct.unpack_from("<I", disc, 0x24)[0]
    parts = packed(disc[head:head + 0xB0], sorted(strips, key=lambda strip: strip[0][0]))
    model = bytearray(disc[:head]) + b"".join(parts)
    struct.pack_into("<I", model, 0x20, len(parts))
    struct.pack_into("<I", model, 0x2C, len(model))
    if len(model) > len(disc):                              # no room for it: fewer points
        return cup(models, letters, looser * 1.1)
    return redrawn.check(disc), bytes(model.ljust(len(disc), b"\0"))
