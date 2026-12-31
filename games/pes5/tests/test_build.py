"""The build from the disc (tools/build.py)."""

import importlib.util
import os
import tempfile
import time
import unittest

PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools", "build.py")
spec = importlib.util.spec_from_file_location("build", PATH)
build = importlib.util.module_from_spec(spec)
spec.loader.exec_module(build)


class Dates(unittest.TestCase):
    def test_a_newer_installer_over_a_built_folder(self):
        """Its files have the day it was made: one that changed is built again all the same, and only that."""
        published = 10 ** 18
        with tempfile.TemporaryDirectory() as folder:
            sources, record = os.path.join(folder, "engine"), os.path.join(folder, "build", "sources.json")
            os.makedirs(sources)

            def extract_and_date(**files):
                for name, text in files.items():
                    path = os.path.join(sources, name)
                    with open(path, "w", encoding="utf-8") as handle:
                        handle.write(text)
                    os.utime(path, ns=(published, published))
                build.date_sources([sources], record)
                return [os.stat(os.path.join(sources, name)).st_mtime_ns for name in sorted(files)]

            self.assertEqual(extract_and_date(one="1", two="2"), [published, published])
            built = time.time_ns()
            changed, same = extract_and_date(one="new", two="2")
            self.assertGreaterEqual(changed, built)
            self.assertEqual(same, published)
            self.assertEqual(extract_and_date(one="new", two="2"), [changed, published])    # the same one again
            self.assertGreaterEqual(extract_and_date(one="new", three="3", two="2")[1], built)

    def test_no_file_is_from_the_future(self):
        """A zip says its files' hour, not where: west of there they are hours ahead, and Ninja would not start."""
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "one")
            open(path, "w").close()
            os.utime(path, (time.time() + 6 * 3600,) * 2)
            build.date_sources([folder], os.path.join(folder, "build", "sources.json"))
            self.assertLessEqual(os.stat(path).st_mtime_ns, time.time_ns())


if __name__ == "__main__":
    unittest.main()
