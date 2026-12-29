"""The VU programs' list made from the executable (tools/microcode.py)."""

import importlib.util
import os
import struct
import unittest

PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools", "microcode.py")
spec = importlib.util.spec_from_file_location("microcode", PATH)
microcode = importlib.util.module_from_spec(spec)
spec.loader.exec_module(microcode)

NOP = (0x8000033C, 0x000002FF)


def pairs(*code):
    return b"".join(struct.pack("<2I", *pair) for pair in code)


class Microcode(unittest.TestCase):
    # 00: IBNE to 20 (its delay slot at 08), 10: E, 18: after the E, 20: B to 40, 28: its slot,
    # 30, 38: nothing reaches them, 40: E, 48: after the E.
    first = pairs((0x29 << 25 | 3, 0x2FF), NOP, (NOP[0], 0x400002FF), NOP)
    second = pairs((0x20 << 25 | 3, 0x2FF), NOP, NOP, NOP, (NOP[0], 0x400002FF), NOP)

    def test_uploads_make_one_image(self):
        """Two uploads with a NOP between them; what follows is none."""
        data = struct.pack("<I", 0x4A040000) + self.first + struct.pack("<2I", 0, 0x4A060004) + self.second
        memory = microcode.instruction_memory(data + struct.pack("<2I", 0, 0x12345678), 0, 0x80)
        self.assertEqual(memory, (self.first + self.second).ljust(0x80, b"\0"))

    def test_a_program_is_what_a_run_can_reach(self):
        memory = (self.first + self.second).ljust(0x80, b"\0")
        self.assertEqual(microcode.reachable(memory, 0), [0, 8, 0x10, 0x18, 0x20, 0x28, 0x40, 0x48])
        self.assertEqual(microcode.program(1, 0x20, memory),
                         "vu1 20 20:40000003,2FF,8000033C,2FF;40:8000033C,400002FF,8000033C,2FF")

    def test_a_branch_back_is_followed_once(self):
        memory = pairs(NOP, (0x20 << 25 | 0x7FE, 0x2FF), NOP).ljust(0x40, b"\0")      # 08: B to 00
        self.assertEqual(microcode.reachable(memory, 0), [0, 8, 0x10])


if __name__ == "__main__":
    unittest.main()
