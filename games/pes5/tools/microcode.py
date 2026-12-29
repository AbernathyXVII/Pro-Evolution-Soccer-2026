#!/usr/bin/env python3
"""PES 5's VU programs, from the player's executable: build/vu_programs.txt for port.py.

    python games/pes5/tools/microcode.py

The host runs the microprograms it was compiled with (engine/tools/vurecomp.py)
and interprets any other, far more slowly. The list of them is what runs with
--vu-record write. PES 5 uploads one image of instruction memory for each unit,
both in its executable, and runs have shown where the programs in them start: so
the list can be made from the disc, without a run.
"""

import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
GAME = os.path.dirname(HERE)
ENGINE = os.path.join(GAME, "..", "..", "engine")
sys.path[:0] = [os.path.join(ENGINE, "tools"), ENGINE]

import port  # noqa: E402
from ps2decomp import game as game_config  # noqa: E402

# For each unit, the address of the image's first upload (a VIFcode MPG), the size of the
# instruction memory, and where its programs start.
IMAGES = {
    0: (0x00387D54, 0x1000, "0 10"),
    1: (0x00389514, 0x4000,
        "10 130 140 150 1C48 1D0 1F08 2810 2AE0 2B8 2EF8 2FC0 3088 3150 328 3358 3368 3378 358 35E0 35F8 3618 3630 "
        "3650 3668 3720 3790 3D30 478 488 498 4A8 4B8 4F8 508 518 60 70 90 D0 E0 A0 100 24E8 B0"),
}


def instruction_memory(data: bytes, at: int, size: int) -> bytes:
    """Instruction memory after the uploads that follow each other from `at`, up to a NOP apart."""
    memory = bytearray(size)
    while True:
        code, = struct.unpack_from("<I", data, at)
        if not code:
            at += 4
            code, = struct.unpack_from("<I", data, at)
        if code >> 24 != 0x4A:                      # MPG: count (0 is 256) and address, in instructions
            return bytes(memory)
        length, target = 8 * ((code >> 16 & 0xFF) or 256), 8 * (code & 0xFFFF)
        memory[target:target + length] = data[at + 4:at + 4 + length]
        at += 4 + length


def reachable(memory: bytes, entry: int) -> list:
    """The addresses a run from `entry` can reach, as the host's recorder has them (vu.cpp, Reachable)."""
    mask = len(memory) - 1
    followed, work = {}, [(entry, True)]
    while work:
        pc, follow = work.pop()
        if followed.get(pc) or (pc in followed and not follow):
            continue
        followed[pc] = follow
        if not follow:                              # a delay slot, or the pair after an E bit
            continue
        lower, upper = struct.unpack_from("<2I", memory, pc)
        after, op = (pc + 8) & mask, lower >> 25
        conditional = op in (0x28, 0x29) or 0x2C <= op <= 0x2F
        to_address = conditional or op in (0x20, 0x21)
        if upper & 0x40000000:                      # E: ends after the next pair
            work.append((after, False))
        elif not upper & 0x80000000 and (to_address or op in (0x24, 0x25)):
            work.append((after, False))
            if to_address:
                work.append(((pc + 8 + 8 * ((lower & 0x7FF ^ 0x400) - 0x400)) & mask, True))
            if conditional:
                work.append(((pc + 16) & mask, True))
        else:
            work.append((after, True))
    return sorted(followed)


def program(unit: int, entry: int, memory: bytes) -> str:
    """The program's line in the list."""
    runs, last = [], None
    for pc in reachable(memory, entry):
        if last is None or pc != last + 8:
            runs.append((pc, []))
        runs[-1][1].append("%X,%X" % struct.unpack_from("<2I", memory, pc))
        last = pc
    return "vu%d %X %s" % (unit, entry, ";".join("%X:%s" % (pc, ",".join(words)) for pc, words in runs))


def main() -> int:
    game = game_config.load(GAME)
    elf = game.load_elf()
    section = elf.exec_sections[0]
    data = elf.section_data(section)
    lines = []
    for unit, (address, size, entries) in IMAGES.items():
        memory = instruction_memory(data, address - section.addr, size)
        lines += [program(unit, int(entry, 16), memory) for entry in entries.split()]
    path = port.vu_manifest_path(game)
    recorded = []
    if os.path.exists(path):                        # with what this PC's own runs recorded
        with open(path, encoding="utf-8") as handle:
            recorded = handle.read().splitlines()
    with open(path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write("\n".join(recorded + [line for line in lines if line not in recorded]) + "\n")
    print("%d VU programs in %s" % (len(lines), path))
    return 0


if __name__ == "__main__":
    sys.exit(main())
