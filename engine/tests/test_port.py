"""The port's generated dispatch table."""
import os
import sys
import tempfile
import unittest
from types import SimpleNamespace
from unittest import mock

sys.path[:0] = [os.path.join(os.path.dirname(__file__), "..", "tools"),
                os.path.join(os.path.dirname(__file__), "..")]

import port  # noqa: E402


class TestDispatch(unittest.TestCase):
    def test_translated_functions_are_found(self):
        folder = tempfile.mkdtemp()
        with open(os.path.join(folder, "lifted_000.cpp"), "w") as handle:
            handle.write("void F_00100010(lifted::Context& c) {\n}\n"
                         "void F_00100008(lifted::Context& c) {\n}\n"
                         "/* void F_00100020(lifted::Context& c) { in a comment */\n")
        self.assertEqual(port.translated_functions(folder), [0x100008, 0x100010])

    def test_table_is_sorted_and_names_what_has_no_translation(self):
        text = port.dispatch_source([0x100010, 0x100008], {0x100008: "_start"}, [0x100004],
                                    {0x100008: 528})
        rows = [line.strip() for line in text.splitlines() if line.strip().startswith("{0x")]
        self.assertEqual(rows, ['{0x00100004u, nullptr, nullptr, 0u},',
                                '{0x00100008u, F_00100008, "_start", 528u},',
                                '{0x00100010u, F_00100010, nullptr, 0u},'])
        self.assertIn("kGuestFunctionCount = 3;", text)
        self.assertIn("void F_00100008(lifted::Context& c);", text)
        self.assertIn("{0, 0, nullptr},", text)          # no code from RAM: an empty CodeCheck table
        self.assertIn("kGuestCodeCheckCount = 0;", text)

    def test_code_from_ram_keeps_the_bytes_it_was_translated_from(self):
        code = bytes.fromhex("f0ffbd27" "0800e003")       # addiu sp,sp,-16; jr ra
        text = port.dispatch_source([0x008B3908], {}, (), {}, {0x008B3908: 8}, {0x008B3908: code})
        self.assertIn("static const u32 kCode_008B3908[] = {\n    0x27BDFFF0u, 0x03E00008u,\n};", text)
        self.assertIn("{0x008B3908u, 8u, kCode_008B3908},", text)
        self.assertIn("kGuestCodeCheckCount = 1;", text)


class TestRuntimeCopies(unittest.TestCase):
    def test_relocated_tail_keeps_the_complete_runtime_function(self):
        """A loader may adjust a copied routine after its matching entry prefix."""
        import struct

        run, source = 0x40, 0x100
        words = [0x27BDFFF0, 0xFFBF0008, 0x0000102D, 0, 0, 0, 0, 0,
                 0x24020009, 0xDFBF0008, 0x03E00008, 0x27BD0010]
        source_words = list(words)
        source_words[8] = 0x24020007          # relocated at the run address
        ram = bytearray(0x200)
        struct.pack_into("<%dI" % len(words), ram, run, *words)
        struct.pack_into("<%dI" % len(source_words), ram, source, *source_words)
        # Keep the matching range exactly to the first eight (32) bytes.
        ram[run - 1], ram[source - 1] = 0xA1, 0xB2
        ram[run + 4 * len(words)], ram[source + 4 * len(words)] = 0xC3, 0xD4

        self.assertEqual(port.runtime_copy_sections(bytes(ram), [(run, source)]),
                         [(bytes(ram[run:run + 4 * len(words)]), run)])

    def test_direct_runtime_routine_is_retained_outside_the_executable(self):
        """A directly loaded overlay needs a durable source for the next run."""
        import struct

        run = 0x80
        words = [0x27BDFFF0, 0xFFBF0008, 0x24020009, 0xDFBF0008, 0x03E00008, 0x27BD0010]
        ram = bytearray(0x200)
        struct.pack_into("<%dI" % len(words), ram, run, *words)

        self.assertEqual(port.runtime_direct_sections(bytes(ram), [(run, run)], [(0, 0x40)]),
                         [(bytes(ram[run:run + 4 * len(words)]), run)])
        self.assertEqual(port.runtime_direct_sections(bytes(ram), [(run, run)], [(run, run + 0x40)]), [])

    def test_a_function_another_overlay_begins_alike_is_checked_whole(self):
        """The host's first 16 bytes cannot tell apart two overlays' functions that begin alike."""
        head = b"\x01" * 16
        own = (0x00500000, b"\0" * 0x20 + head + b"\x02" * 16)
        alike = (0x00500000, b"\0" * 0x20 + head + b"\x03" * 16)
        other = (0x00500000, b"\0" * 0x20 + b"\x04" * 32)
        self.assertTrue(port.needs_whole_check(own, [other, alike], 0x00500020, 32))
        self.assertFalse(port.needs_whole_check(own, [other], 0x00500020, 32))
        self.assertFalse(port.needs_whole_check(own, [alike], 0x00500020, 16))     # 16 bytes: all of it
        self.assertFalse(port.needs_whole_check(own, [(0x00500030, head * 2)], 0x00500020, 32))

    def test_a_function_is_translated_from_its_own_capture_first(self):
        """Another overlay's function can cover the address with other code."""
        other = (b"\x01" * 0x40, 0x00800000)
        own = (b"\x02" * 0x10, 0x00800020)
        self.assertEqual(port.covering_sections([other, own], 0x00800020), [own, other])
        self.assertEqual(port.covering_sections([other, own], 0x00800010), [other])
        self.assertEqual(port.covering_sections([other, own], 0x00800040), [])


class TestRunSettings(unittest.TestCase):
    def test_game_setting_is_forwarded_before_an_explicit_override(self):
        """A discovery run must retain a port's Windows-launch compatibility policy."""
        root = tempfile.mkdtemp()
        extracted = os.path.join(root, "extracted")
        os.makedirs(extracted)
        os.makedirs(os.path.join(root, "build", "port"))
        with open(os.path.join(extracted, "GAME.ELF"), "wb") as handle:
            handle.write(b"ELF")

        class Game:
            iso = ""
            extracted = "extracted"
            build = "build"
            executable = "GAME.ELF"
            run_settings = {"mcserv.present_as_existing": "on"}

            def path(self, relative):
                return os.path.join(root, relative)

        executable = os.path.join(root, "game.exe")
        with mock.patch("port.subprocess.run", return_value=SimpleNamespace(returncode=0)) as run:
            self.assertEqual(port.run(Game(), executable, ["--setting", "mcserv.present_as_existing=off"]), 0)
        command = run.call_args.args[0]
        setting = [i for i, value in enumerate(command) if value == "--setting"]
        self.assertEqual([command[i + 1] for i in setting],
                         ["mcserv.present_as_existing=on", "mcserv.present_as_existing=off"])


if __name__ == "__main__":
    unittest.main()
