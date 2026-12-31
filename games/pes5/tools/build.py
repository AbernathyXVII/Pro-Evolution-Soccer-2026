#!/usr/bin/env python3
"""Build the game from your own disc image, into the folder PES5.

    build.bat                                       double click, or drop the image on it
    python games/pes5/tools/build.py "<image>"

Here on your PC, the program on the disc is translated to C++ and compiled. After an
update, or an error, the same again compiles only what changed.
"""

import concurrent.futures
import hashlib
import json
import os
import shutil
import subprocess
import sys
import time

if sys.version_info < (3, 10):
    sys.exit("Python 3.10 or later is needed, and this is %d.%d:  winget install Python.Python.3.13"
             % sys.version_info[:2])

HERE = os.path.dirname(os.path.abspath(__file__))
GAME = os.path.dirname(HERE)
ROOT = os.path.dirname(os.path.dirname(GAME))
TOOLS = os.path.join(ROOT, "engine", "tools")
PLAY = os.path.join(ROOT, "PES5")
sys.path[:0] = [HERE, TOOLS, os.path.dirname(TOOLS)]

import microcode  # noqa: E402
import overlays  # noqa: E402
import port  # noqa: E402
from ps2decomp import cppcheck, game as game_config, iso9660  # noqa: E402


def check_pc() -> None:
    """Stops at what the build needs and can't get by itself."""
    missing = []
    if not shutil.which("git"):
        missing.append("Git\n    winget install Git.Git")
    try:
        compiler = os.path.exists(port._visual_studio_tool("CMake", "bin", "cmake.exe"))
    except cppcheck.CompilerUnavailable:
        compiler = False
    if not compiler:
        missing.append("Visual Studio's C++ compiler, with its CMake\n    winget install "
                       'Microsoft.VisualStudio.2022.BuildTools --override "--wait --passive --add '
                       'Microsoft.VisualStudio.Workload.VCTools --includeRecommended"')
    if missing:
        sys.exit("Missing on this PC, with the command that installs it:\n\n  " + "\n\n  ".join(missing))
    if len(ROOT) > 90 or not ROOT.isascii():
        sys.exit("The compiler can't work here: this folder's path is too long, or has accented letters. Move the "
                 "folder, to C:\\PES5 say.\n  " + ROOT)


def choose_image() -> str:
    import tkinter.filedialog

    tkinter.Tk().withdraw()
    return tkinter.filedialog.askopenfilename(
        title="Your disc image of Pro Evolution Soccer 5",
        filetypes=[("Disc images", "*.iso *.cue *.bin"), ("All files", "*")])


def take_program(image: str) -> None:
    """The executable and the overlays from the disc, in extracted/, if it is the disc the port is made for."""
    with open(os.path.join(GAME, "game.json"), encoding="utf-8") as handle:
        described = json.load(handle)
    try:
        with iso9660.Iso9660.open(image) as disc:
            executable = disc.read_file(disc.find(described["executable"]))
            archive = disc.read_file(disc.find("OVER.AFS"))
    except (OSError, iso9660.IsoError) as error:
        sys.exit("This is not an image of %s:\n  %s\n  (%s)" % (described["name"], image, error))
    if hashlib.sha256(executable).hexdigest() != described["executable_sha256"]:
        sys.exit("The program on this disc is not the original one of %s, or it is damaged:\n  %s"
                 % (described["name"], image))
    files = os.path.join(GAME, "extracted")
    os.makedirs(os.path.join(files, "afs"), exist_ok=True)
    for name, data in ((described["executable"], executable), (os.path.join("afs", "OVER.AFS"), archive)):
        with open(os.path.join(files, name), "wb") as handle:
            handle.write(data)
    overlays.main([])


def translate(part: str) -> str:
    """The executable, or an overlay, analysed and translated to C++."""
    for tool, *options in (("analyze.py", "-q"), ("lift.py", "--emit", "--unchecked")):
        result = subprocess.run([sys.executable, os.path.join(TOOLS, tool), "--game", part] + options,
                                capture_output=True, text=True)
        if result.returncode:
            sys.exit("%s stopped on %s:\n%s" % (tool, part, (result.stdout + result.stderr)[-3000:]))
    return part


def date_sources(folders, record: str) -> None:
    """The compiler goes by dates: it builds again what is newer than its last work. A file from the installer's zip has
    the hour that was made, maybe before it, or still to come further west. So each source gets the date its content was
    first seen here, kept in `record`."""
    known = {}
    if os.path.exists(record):
        with open(record, encoding="utf-8") as handle:
            known = json.load(handle)
    now, seen = time.time_ns(), {}
    for folder in folders:
        for directory, _folders, names in os.walk(folder):
            for path in (os.path.join(directory, name) for name in names):
                with open(path, "rb") as handle:
                    content = hashlib.sha256(handle.read()).hexdigest()
                old, date = known.get(path, (None, None))
                if old != content:
                    date = now if known else min(now, os.stat(path).st_mtime_ns)
                os.utime(path, ns=(date, date))
                seen[path] = content, date
    os.makedirs(os.path.dirname(record), exist_ok=True)
    with open(record, "w", encoding="utf-8") as handle:
        json.dump(seen, handle)


def main(argv) -> int:
    started = time.time()
    check_pc()
    image = argv[1] if len(argv) > 1 and argv[1] else choose_image()
    if not image:
        sys.exit("No disc image chosen.")
    print("\nReading the program from the disc...", flush=True)
    take_program(image)

    print("\nTranslating it to C++ (a few minutes)...", flush=True)
    game = game_config.load(GAME)
    parts = [GAME] + [game.path(directory) for directory in game.overlays]
    # One takes up to half a GB, a compiler over two.
    with concurrent.futures.ThreadPoolExecutor(min(os.cpu_count() or 4, 4 * port._build_jobs())) as pool:
        for done, work in enumerate(concurrent.futures.as_completed([pool.submit(translate, p) for p in parts]), 1):
            print("  %d of %d: %s" % (done, len(parts), os.path.basename(work.result())), flush=True)
    microcode.main()
    generated = port.generate(game)

    print("\nCompiling it (this is the long part: leave the PC on)...", flush=True)
    os.environ["PS2_COMPILER"] = "msvc"         # what the game has been tried with
    date_sources([os.path.join(ROOT, "engine"), os.path.join(GAME, "port")],
                 os.path.join(GAME, "build", "sources.json"))
    executable = port.build(game, generated)
    os.makedirs(PLAY, exist_ok=True)
    try:
        shutil.copy(executable, PLAY)
    except PermissionError:
        sys.exit("The game is open. Close it, then build again.")
    shutil.copy(os.path.join(GAME, "port", "release", "README.txt"), PLAY)
    if not os.path.exists(os.path.join(PLAY, "pc_settings.ini")):
        shutil.copy(os.path.join(GAME, "port", "pc_settings.ini"), PLAY)
    print("\nDone in %d minutes. The game is here:\n  %s" % ((time.time() - started) / 60,
                                                           os.path.join(PLAY, "pes5.exe")), flush=True)
    subprocess.run([sys.executable, os.path.join(HERE, "crests_mod.py"), image, PLAY])
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
