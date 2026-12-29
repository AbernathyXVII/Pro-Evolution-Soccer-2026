"""tools/lift.py --emit leaves the functions a game translates by hand to their sources."""
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))

import lift  # noqa: E402  (tools/lift.py)


class HandTranslated(unittest.TestCase):
    def test_only_the_other_sources_count(self):
        with tempfile.TemporaryDirectory() as directory:
            for name, text in (
                    ("lifted_000.cpp", "void F_00100000(lifted::Context& c) {\n}\n"),
                    ("manual_00100010.cpp", "void F_00100010(lifted::Context& c) {\n}\n"
                                            "void F_00100020(lifted::Context& c) {\n}\n"
                                            "    lifted::Call(c, 0x00100040u);  // F_00100040(c)\n"),
                    ("notes.txt", "void F_00100030(lifted::Context& c) {\n}\n")):
                with open(os.path.join(directory, name), "w", encoding="utf-8") as handle:
                    handle.write(text)
            self.assertEqual(lift.hand_translated(directory, "lifted"), {0x00100010, 0x00100020})

    def test_no_directory_yet(self):
        self.assertEqual(lift.hand_translated(os.path.join(tempfile.gettempdir(), "no-such-dir-x"),
                                              "lifted"), set())


class WriteChunks(unittest.TestCase):
    def test_what_has_not_changed_is_left_alone(self):
        """Or every build would compile everything again."""
        text = "void F_%08X(lifted::Context& c) {\n}\n"
        lifted = {a: text % a for a in range(0x100000, 0x100000 + 4 * (lift.CHUNK + 1), 4)}
        with tempfile.TemporaryDirectory() as directory:
            first, second = lift.write_chunks(lifted, directory, "lifted")
            for path in (first, second):
                os.utime(path, (1, 1))
            lifted[max(lifted)] += "/* longer */\n"
            lift.write_chunks(lifted, directory, "lifted")
            self.assertEqual([os.path.getmtime(path) == 1 for path in (first, second)], [True, False])
            self.assertEqual(lift.write_chunks({0x100000: text % 0x100000}, directory, "lifted"), [first])
            self.assertEqual(os.listdir(directory), ["lifted_000.cpp"])


if __name__ == "__main__":
    unittest.main()
