"""The overlays' descriptions (tools/overlays.py), which are files of this repository."""

import importlib.util
import json
import os
import tempfile
import unittest

PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools", "overlays.py")
spec = importlib.util.spec_from_file_location("overlays", PATH)
overlays = importlib.util.module_from_spec(spec)
spec.loader.exec_module(overlays)


class Descriptions(unittest.TestCase):
    def test_only_a_change_is_written(self):
        """The line ends git gave the file on Windows stay, or the next pull would stop at it."""
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "game.json")
            overlays.write(path, {"name": "one", "code": [1, 2]})
            with open(path, "rb") as handle:
                from_git = handle.read().replace(b"\n", b"\r\n")
            with open(path, "wb") as handle:
                handle.write(from_git)
            overlays.write(path, {"name": "one", "code": [1, 2]})
            with open(path, "rb") as handle:
                self.assertEqual(handle.read(), from_git)
            overlays.write(path, {"name": "two"})
            with open(path, encoding="utf-8") as handle:
                self.assertEqual(json.load(handle), {"name": "two"})


if __name__ == "__main__":
    unittest.main()
