#!/usr/bin/env python3
"""PES 5's code overlays: unpack OVER.AFS and describe each one for the engine.

    python engine/tools/isotool.py extract <iso> OVER.AFS -o games/pes5/extracted/afs
    python games/pes5/tools/overlays.py [OVER.AFS]

OVER.AFS is an AFS archive of 35 overlays, each stored as it lies in memory
from its load address: a 0x80-byte header the game loads with it, then the
code, the data, and (not stored) the BSS.

    +0x00 "MWo3"     +0x08 load address      +0x10 size of the data
    +0x04 number     +0x0C end of the code   +0x14 size of the BSS
    +0x18 end of the image                   +0x20 name ("select.ovl")

Every overlay with code gets its image in extracted/overlays/<name>.bin and a
directory overlays/<name>/ with the game.json ps2decomp/overlay.py reads; the
game's game.json lists those directories. Eleven entries hold only data.
"""

import json
import os
import struct
import sys

HEADER = 0x80
GAME = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))


def overlays(archive: bytes) -> list:
    """(name, load address, image, end of its code, BSS size) of each overlay with code."""
    assert archive[:4] == b"AFS\0", "not an AFS archive"
    count, = struct.unpack_from("<I", archive, 4)
    found = []
    for index in range(count):
        offset, size = struct.unpack_from("<II", archive, 8 + 8 * index)
        magic, _number, load, code_end, _data, bss, image_end = struct.unpack_from("<4s6I", archive, offset)
        assert magic == b"MWo3", "entry %d is not an overlay" % index
        assert HEADER <= code_end <= image_end - load <= size, "entry %d: sizes out of order" % index
        name = archive[offset + 0x20:offset + 0x40].split(b"\0")[0].decode("ascii")
        image = archive[offset:offset + image_end - load]
        if any(image[HEADER:code_end]):
            found.append((name, load, image, code_end, bss))
    return found


def write(path: str, value) -> None:
    """Only if it changes: git, which may have given the file other line ends, would see it modified and refuse a pull."""
    if os.path.exists(path):
        with open(path, encoding="utf-8") as handle:
            if json.load(handle) == value:
                return
    with open(path, "w", encoding="utf-8", newline="\n") as handle:
        json.dump(value, handle, indent=2)
        handle.write("\n")


def main(argv) -> int:
    source = argv[1] if len(argv) > 1 else os.path.join(GAME, "extracted", "afs", "OVER.AFS")
    with open(source, "rb") as handle:
        found = overlays(handle.read())
    images = os.path.join(GAME, "extracted", "overlays")
    os.makedirs(images, exist_ok=True)
    listed = []
    for name, load, image, code_end, bss in found:
        stem = name[:-len(".ovl")] if name.endswith(".ovl") else name
        with open(os.path.join(images, stem + ".bin"), "wb") as handle:
            handle.write(image)
        directory = os.path.join(GAME, "overlays", stem)
        os.makedirs(directory, exist_ok=True)
        description = {"name": "Pro Evolution Soccer 5: " + name, "overlay": {
            "of": "../..",
            "image": "../../extracted/overlays/%s.bin" % stem,
            "address": "0x%08X" % load,
            "size": "0x%X" % (len(image) + bss),
            "code": [["0x%08X" % (load + HEADER), "0x%08X" % (load + code_end)]]}}
        write(os.path.join(directory, "game.json"), description)
        listed.append("overlays/" + stem)
        print("%-24s 0x%08X  %8d bytes of code" % (name, load, code_end - HEADER))
    path = os.path.join(GAME, "game.json")
    with open(path, encoding="utf-8") as handle:
        game = json.load(handle)
    game["overlays"] = listed
    write(path, game)
    print("%d overlays with code, listed in %s" % (len(listed), path))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
