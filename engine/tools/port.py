#!/usr/bin/env python3
"""Build a game's native port and run it.

    python engine/tools/port.py --game games/<name>            # generate, build, run
    python engine/tools/port.py --game games/<name> build      # generate and build only
    python engine/tools/port.py --game games/<name> run -- --trace
    python engine/tools/port.py --game games/<name> pgo        # a profile-guided build (below)
    python engine/tools/port.py init <name> --iso "<disc image>" --title "..."  # a new game

The port is the game's translated functions (src/lifted, from lift.py --emit) on
the native host (engine/host): guest memory, a dispatch table from guest address
to translated function, the EE kernel's services. This generates the dispatch
table, builds games/<name>/port/ with CMake and Ninja - with LLVM's clang-cl
when it is installed (its code is faster: the VU programs about 17%, the GS
about 20%; the same pictures), else MSVC's own compiler; PS2_COMPILER=msvc
picks MSVC's - and runs the result on the executable from the user's own disc,
printing how far it got.

Some code only exists at run time: kept as data and copied out - a kernel
extension, an overlay - and run where it was copied to. The host records each
such call it meets with its source (--discover), together with an EE RAM
snapshot when the source was an AFS read buffer. This translates those at their
run addresses and builds again, until a run finds nothing new. They are
translated, not verified: nothing tests them against the interpreter, which
never sees them run. What runs have found can be kept with the game, as
addresses alone, in its config/found.csv (found_starts): a build from the disc
then has it all without a run.

Nothing from the disc is built into the port: the executable is loaded at run
time, from the game's extracted/ directory.

`pgo` (clang-cl): a build that counts what its code does, run through the
game's scripted runs (game.json's "pgo_runs", else all of port/runs), the
counts merged into build/port/pgo.profdata - which every build after it is
compiled with (--no-pgo: without), the branches laid out and the inlining
chosen as the game runs: Burnout 3's EE and GS threads 10-12% less CPU in a
race, the pictures the same. game.json's "pgo_env" gives a run environment
variables of its own ({"run": {"NAME": "value"}}, a value's "{game}" the
game's folder): a texture pack's folder, say, where one is on this PC - a
path that does not exist leaves the variable out, the run as without it.
What no run reaches is laid out as cold: train the paths players take
(modern graphics, high frame rates, a pack). A profile from older code still serves: what
changed since is compiled as without one. A game whose game.json says
"lto": true is linked with ThinLTO too (clang-cl; PS2_LTO=on/off overrides):
the host's functions the game's code calls inlined across files - Burnout
3's race in virtual time 12% faster again, its link a minute (RE Outbreak's
took half an hour: a game's choice).
"""

from __future__ import annotations

import argparse
import csv
import json
import os
import re
import shutil
import struct
import subprocess
import sys

# The host stops itself at its --timeout (30 s by default); this long past it,
# it is stuck.
HOST_TIMEOUT_SECONDS = 30
HOST_GRACE_SECONDS = 90
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]

from ps2decomp import cppcheck, gaps, lift, naming, overlay  # noqa: E402
from ps2decomp import game as game_config  # noqa: E402
from ps2decomp.r5900 import DISASM  # noqa: E402
import vurecomp  # noqa: E402

_FUNCTION = re.compile(r"^void F_([0-9A-F]{8})\(lifted::Context& c\) \{$", re.M)
_DIRECT_PREFETCH_LIMIT = 24
_DIRECT_PREFETCH_RECENT = 64
_RUNTIME_DIRECT_PREFETCH_LIMIT = 12
_RUNTIME_DIRECT_CALL = re.compile(r"lifted::(?:Call|TailCall)\(c, 0x([0-9A-F]{8})u")


def translated_functions(directory: str) -> list:
    """Addresses of every translated function in the game's src/lifted."""
    found = set()
    for name in sorted(os.listdir(directory)):
        if name.endswith(".cpp"):
            with open(os.path.join(directory, name), encoding="utf-8") as handle:
                found.update(int(m.group(1), 16) for m in _FUNCTION.finditer(handle.read()))
    return sorted(found)


def dispatch_source(addresses, names: dict, untranslated=(), sizes=None, discovered_sizes=None,
                    checks=None) -> str:
    """The dispatch table: every translated function, by address, with its name
    where one is known; functions with no translation are listed with no code, so
    a call to one is reported by name. `checks`: {address: the bytes} of code
    translated from RAM (ps2host::CodeCheck), which the host compares at a call."""
    entries = sorted(set(addresses) | set(untranslated))
    lines = ['#include "ps2host/host.h"', ""]
    lines += ["void F_%08X(lifted::Context& c);" % a for a in addresses]
    lines += ["", "extern const ps2host::FunctionEntry kGuestFunctions[] = {"]
    present = set(addresses)
    # Functions lifted from run-time RAM have no entry in the static database.
    # Their recovered extent is a byte signature, so FindCopy only reuses a
    # translation when the complete routine is present at a second address.
    # Static functions retain the exact sizes recorded by the analysis.
    discovered_sizes = discovered_sizes or {}
    for address in entries:
        name = names.get(address)
        label = '"%s"' % name.replace('"', "") if name else "nullptr"
        code = "F_%08X" % address if address in present else "nullptr"
        size = (sizes or {}).get(address, 0)
        if not size:
            size = discovered_sizes.get(address, 0)
        lines.append("    {0x%08Xu, %s, %s, %du}," % (address, code, label, size))
    lines += ["};", "extern const std::size_t kGuestFunctionCount = %d;" % len(entries), ""]
    checks = checks or {}
    for address in sorted(checks):
        code = checks[address]
        assert code and len(code) % 4 == 0, "0x%08X: %d bytes of code" % (address, len(code))
        words = ["0x%08Xu" % w for w in struct.unpack("<%dI" % (len(code) // 4), code)]
        lines.append("static const u32 kCode_%08X[] = {" % address)
        lines += ["    " + ", ".join(words[at:at + 8]) + "," for at in range(0, len(words), 8)]
        lines.append("};")
    lines += ["extern const ps2host::CodeCheck kGuestCodeChecks[] = {"]
    lines += ["    {0x%08Xu, %du, kCode_%08X}," % (a, len(checks[a]), a) for a in sorted(checks)]
    lines += [] if checks else ["    {0, 0, nullptr},"]
    lines += ["};", "extern const std::size_t kGuestCodeCheckCount = %d;" % len(checks), ""]
    return "\n".join(lines)


def own_image(part) -> tuple:
    """(load address, image) of an overlay, as its game.json describes it."""
    with open(os.path.join(part.directory, "game.json"), encoding="utf-8") as handle:
        described = json.load(handle)["overlay"]
    with open(part.path(described["image"]), "rb") as handle:
        return int(described["address"], 0), handle.read()


def needs_whole_check(own, others, address: int, size: int) -> bool:
    """Whether the host must compare all of the function at `address` of the
    overlay `own` - (load address, image) - to tell it is the one in memory:
    another overlay's image in `others` has its first 16 bytes there too."""
    if size <= 16:
        return False            # the host's 16 bytes are all of it
    start, image = own
    head = image[address - start:address - start + 16]
    return any(low <= address and address - low + 16 <= len(other)
               and other[address - low:address - low + 16] == head
               for low, other in others)


def found_starts(game) -> dict:
    """{overlay's directory name, "" for the executable: {(run address, source address)}}
    from config/found.csv (module,address,source): the function starts that runs
    found and the analysis does not. `source`, for code the program copies
    elsewhere, is where it copies it from."""
    path = game.path(os.path.join(os.path.dirname(game.status), "found.csv"))
    found = {}
    if os.path.exists(path):
        with open(path, newline="", encoding="utf-8") as handle:
            for row in csv.DictReader(handle):
                run = int(row["address"], 16)
                found.setdefault(row["module"], set()).add((run, int(row["source"], 16) if row["source"] else run))
    return found


def overlays_source(game, out: str, pairs=(), seen=None) -> str:
    """The overlays' dispatch tables (ps2host::OverlayEntry), and in `out` a source
    for each of their translated files - which stay where lift.py wrote them, in
    the overlay's own src/lifted. Overlays loaded at the same address have
    functions of the same names, so each overlay's are compiled in a namespace of
    its own: its files are included inside it, after the header they include
    (guarded, so the inner include is empty).

    Code a run found in an overlay's range (`pairs`, from discovered.txt) is
    translated from each overlay whose code covers it - the run cannot say
    which was loaded - and added to its table; the check bytes pick the one in
    memory. With `seen` ({address: [the bytes runs saw there]}), only from the
    overlays whose code is among them. So is what config/found.csv says is the
    overlay's own. NOT VERIFIED, as the executable's found code.
    A function whose first 16 bytes another overlay has at its address too is
    checked whole."""
    lines = ['#include "ps2host/host.h"', ""]
    entries, wrappers, known = [], set(), found_starts(game)
    parts = [game_config.load(game.path(relative)) for relative in game.overlays]
    images = [own_image(part) for part in parts]
    for relative, part, own in zip(game.overlays, parts, images):
        others = [other for other in images if other is not own]
        space = overlay.namespace(part.directory)
        translated = part.path(os.path.join(os.path.dirname(part.generated), "lifted"))
        if not os.path.isdir(translated):
            print("  overlay %s: no translated sources in %s (lift.py --emit)" % (relative, translated))
            continue
        lifted_here = set(translated_functions(translated))
        # A run saw other code there (`seen`: the bytes there) when it is another
        # overlay's at the same address, or code read with none (PES 5's boot code).
        mine = {(run, source) for run, source in pairs if source == run and run not in lifted_here
                and overlay.in_code(part.code_ranges, run)
                and (seen is None or own[1][run - own[0]:run - own[0] + 16]
                     in [code[:16] for code in seen.get(run, ())])}
        label = os.path.basename(os.path.normpath(part.directory))
        mine |= {pair for pair in known.get(label, ()) if pair[0] not in lifted_here}
        found = discovered_functions(part, "", mine) if mine else {}
        if found:
            wrapper = "%s_discovered.cpp" % space
            wrappers.add(wrapper)
            body = ['#include "ps2rt/lifted.h"', "", "using namespace generated;",
                    "using namespace lifted;", "", "namespace %s {" % space, "",
                    "/* Reached at run time; no function in the overlay's analysis starts "
                    "there. NOT VERIFIED. */", ""]
            body += [found[a][1] for a in sorted(found)]
            _write_if_changed(os.path.join(out, wrapper), "\n".join(body + ["}", ""]))
        for name in sorted(os.listdir(translated)):
            if name.endswith(".cpp"):
                wrapper = "%s_%s" % (space, name)
                wrappers.add(wrapper)
                path = os.path.abspath(os.path.join(translated, name)).replace("\\", "/")
                _write_if_changed(os.path.join(out, wrapper),
                                  '#include "ps2rt/lifted.h"\n\nnamespace %s {\n#include "%s"\n}\n'
                                  % (space, path))
        addresses = sorted(lifted_here | set(found))
        elf = part.load_elf()
        section = elf.exec_sections[0]
        image = elf.section_data(section)
        sizes = {f["addr"]: f["size"] for f in part.load_database()["functions"]}
        names = {a: v[0] for a, v in naming.load(
            part.path(os.path.join(os.path.dirname(part.status), "names.csv"))).items()}
        lines.append("namespace %s {" % space)
        lines += ["void F_%08X(lifted::Context& c);" % a for a in addresses]
        lines += ["}", "", "static const ps2host::FunctionEntry k_%s[] = {" % space]
        for a in addresses:
            text = ("%s: %s" % (label, names[a]) if a in names else label).replace('"', "")
            lines.append('    {0x%08Xu, %s::F_%08X, "%s", %du},' % (a, space, a, text, sizes.get(a, 0)))
        lines += ["};", "static const u32 k_%s_checks[] = {" % space]
        for a in addresses:
            words = struct.unpack_from("<4I", image.ljust(a - section.addr + 16, b"\0"), a - section.addr)
            lines.append("    " + ", ".join("0x%08Xu" % w for w in words) + ",")
        lines += ["};", ""]
        size_of = {a: (sizes.get(a) or (found[a][2] if a in found else 0)) // 4 * 4 for a in addresses}
        whole = [a for a in addresses if needs_whole_check(own, others, a, size_of[a])]
        for a in whole:
            words = struct.unpack_from("<%dI" % (size_of[a] // 4), image, a - section.addr)
            lines.append("static const u32 k_%s_whole_%08X[] = {%s};"
                         % (space, a, ", ".join("0x%08Xu" % w for w in words)))
        if whole:
            lines.append("static const ps2host::CodeCheck k_%s_whole[] = {" % space)
            lines += ["    {0x%08Xu, %du, k_%s_whole_%08X}," % (a, size_of[a], space, a) for a in whole]
            lines += ["};", ""]
        low = min(r[0] for r in part.code_ranges) if part.code_ranges else section.addr
        high = max(r[1] for r in part.code_ranges) if part.code_ranges else section.addr + len(image)
        high = max([high] + [a + 4 for a in addresses])         # found.csv can have one where the known code ends
        entries.append('    {"%s", 0x%08Xu, 0x%08Xu, k_%s, %d, k_%s_checks, %s, %d},'
                       % (label, low, high, space, len(addresses), space,
                          "k_%s_whole" % space if whole else "nullptr", len(whole)))
        print("overlay %s: %d translated functions, %d found at run time"
              % (label, len(addresses) - len(found), len(found)))
    for stale in os.listdir(out):
        if stale.startswith("overlay_") and stale.endswith(".cpp") and stale not in wrappers:
            os.remove(os.path.join(out, stale))
    lines.append("extern const ps2host::OverlayEntry kGuestOverlays[] = {")
    lines += entries or ["    {nullptr, 0, 0, nullptr, 0, nullptr},"]
    lines += ["};", "extern const std::size_t kGuestOverlayCount = %d;" % len(entries), ""]
    return "\n".join(lines)


def discovered_pairs(path: str) -> set:
    """(run address, source address) for each piece of code a run found."""
    if not os.path.exists(path):
        return set()
    with open(path, encoding="utf-8") as handle:
        return {(int(run, 16), int(source, 16)) for run, source in
                (line.split() for line in handle if line.strip())}


def discovered_pairs_in_order(path: str) -> list:
    """Each discovered (run, source) pair, once, in the order a run found it."""
    if not os.path.exists(path):
        return []
    ordered, seen = [], set()
    with open(path, encoding="utf-8") as handle:
        for line in handle:
            if not line.strip():
                continue
            run, source = (int(value, 16) for value in line.split())
            pair = run, source
            if pair not in seen:
                ordered.append(pair)
                seen.add(pair)
    return ordered


def runtime_copy_sections(ram: bytes, pairs) -> list:
    """The run-addressed RAM ranges that are byte-for-byte copies of a source.

    An AFS overlay is usually left in its disc-read buffer, then copied to its
    execution address.  A discovered pair gives one matching point; extend it
    over that one contiguous copy so a lifted function can also see its jump
    tables, without making every lift scan a 32 MB RAM dump.  A loader may
    relocate an immediate after the matching prefix, so retain at least the
    proved runtime function too.
    """
    limit = len(ram)
    spans = set()
    # A single copied module is small in practice.  The cap also prevents two
    # unrelated zero-filled areas from becoming an accidentally huge section.
    maximum_copy = 1 << 20
    for run, source in pairs:
        if run == source or run >= limit or source >= limit or ram[run:run + 32] != ram[source:source + 32]:
            continue
        # A pair whose matching prefix is merely cleared RAM can extend for
        # the whole cap in both directions.  It is not an overlay routine,
        # and would otherwise leave a large, useless cache entry behind.
        try:
            function_size = gaps.function_extent(ram[run:run + gaps.MAX_FUNCTION], run, run)
        except ValueError:
            continue
        back = 0
        while back < maximum_copy and run > back and source > back and ram[run - back - 1] == ram[source - back - 1]:
            back += 1
        forward = 0
        while (forward < maximum_copy and run + forward < limit and source + forward < limit and
               ram[run + forward] == ram[source + forward]):
            forward += 1
        # A load-time relocation can make the byte-for-byte match end inside
        # a real routine.  Its live code is still safe to retain: the matching
        # entry prefix proves provenance and function_extent proved its own
        # exit.  Without this, the next generate sees only the prefix and
        # reports a spurious "no return found".
        start, end = run - back, max(run + forward, run + function_size)
        if end - start >= 32:
            spans.add((start, end))
    return [(ram[start:end], start) for start, end in sorted(spans)]


def runtime_direct_sections(ram: bytes, pairs, static_ranges=()) -> list:
    """The self-addressed RAM routines a disc overlay installs directly.

    A few overlays are read straight to their execution address, so discovery
    records ``run == source`` rather than a byte-for-byte source copy.  Their
    RAM must survive the next run just like ordinary copied overlays: that
    next run may have reused the address before ``port.generate`` sees it.
    Do not retain the executable's normal resident code -- it is already in
    the ELF and would turn the small runtime cache into a second full image.
    """
    limit = len(ram)
    spans = set()
    for run, source in pairs:
        if run != source or run >= limit or any(lo <= run < hi for lo, hi in static_ranges):
            continue
        try:
            extent = gaps.function_extent(ram[run:run + gaps.MAX_FUNCTION], run, run)
        except ValueError:
            continue
        # A real direct call can legitimately be a two-instruction leaf or
        # tail stub.  ``function_extent`` has already proved its control-flow
        # exit, and only addresses outside the static executable reach here.
        if extent >= 8:
            spans.add((run, min(run + extent, limit)))
    return [(ram[start:end], start) for start, end in sorted(spans)]


_RUNTIME_COPY_CACHE = re.compile(r"^([0-9A-F]{8})-([0-9A-F]{8})(?:_\d+)?\.bin$")


def runtime_copy_cache(game) -> str:
    """The durable, small copies of AFS overlays seen at run time.

    ``runtime-ram.bin`` is deliberately just the most recent crash snapshot.
    An overlay can already have been freed or reused by the time a later
    missing routine stops the game, so it must not be the only source for
    translations that a previous run already proved are live code.
    """
    return game.path(os.path.join(game.build, "port", "runtime-code"))


def cached_runtime_copy_sections(game, pairs=()) -> list:
    """Load valid copied or directly executed overlay sections from earlier runs."""
    directory = runtime_copy_cache(game)
    if not os.path.isdir(directory):
        return []
    found = []
    for filename in sorted(os.listdir(directory)):
        match = _RUNTIME_COPY_CACHE.fullmatch(filename)
        if not match:
            continue
        start, end = (int(value, 16) for value in match.groups())
        if end <= start:
            continue
        path = os.path.join(directory, filename)
        try:
            with open(path, "rb") as handle:
                data = handle.read()
        except OSError:
            continue
        if len(data) != end - start:
            continue
        # Older versions could cache a multi-megabyte all-zero range just
        # because its endpoints compared equal.  Do not let such a legacy
        # cache become jump-table evidence for a later translation.
        valid = not pairs
        for run, source in pairs:
            if not start <= run < end:
                continue
            try:
                gaps.function_extent(data[run - start:run - start + gaps.MAX_FUNCTION], run, run)
                valid = True
                break
            except ValueError:
                continue
        if valid:
            found.append((data, start))
    return found


def cache_runtime_copy_sections(game, sections) -> None:
    """Keep each byte-for-byte copied module after its live snapshot is gone. Other
    code at the same addresses goes beside it, in a file with a number."""
    if not sections:
        return
    directory = runtime_copy_cache(game)
    os.makedirs(directory, exist_ok=True)
    for data, start in sections:
        name = "%08X-%08X" % (start, start + len(data))
        path, number = os.path.join(directory, name + ".bin"), 1
        while os.path.exists(path):
            with open(path, "rb") as handle:
                if handle.read() == data:
                    break
            number += 1
            path = os.path.join(directory, "%s_%d.bin" % (name, number))
        else:
            with open(path + ".tmp", "wb") as handle:
                handle.write(data)
            os.replace(path + ".tmp", path)


def code_seen(game, discovered) -> dict:
    """{address: [the bytes runs saw there]}. Two overlays can each have a function
    at an address, and `discovered` (discovered_functions) keeps one of them."""
    seen = {run: [found[3]] for run, found in discovered.items()}
    for code, start in cached_runtime_copy_sections(game):
        seen.setdefault(start, []).append(code)
    return seen


def diagnostic_runtime_copy_sections(game, pairs) -> list:
    """Recover a valid captured overlay from an explicit port diagnostic.

    This is only a bootstrap fallback for a pre-cache build: every returned
    section is still accepted only when its run and source bytes match.  New
    ports do not need diagnostics once ``runtime-code`` has been populated.
    """
    root = game.path(os.path.join(game.build, "port", "diagnostics"))
    if not os.path.isdir(root):
        return []
    found = []
    for directory, _subdirectories, filenames in os.walk(root):
        for filename in sorted(filenames):
            if not filename.endswith(".ram"):
                continue
            try:
                with open(os.path.join(directory, filename), "rb") as handle:
                    found += runtime_copy_sections(handle.read(), pairs)
            except OSError:
                continue
    return found


def covering_sections(sections, run: int) -> list:
    """The (bytes, start) sections holding ``run``: the one captured for it (starting there) first.

    Another function's capture can hold the address too when an overlay loads
    other code at the same addresses (PES 5's title menu over an earlier
    screen's code); its bytes there are not this function's.
    """
    covering = [(data, start) for data, start in sections if start <= run < start + len(data)]
    return sorted(covering, key=lambda section: section[1] != run)


def discovered_functions(game, path: str, pairs=None) -> dict:
    """{run address: (source address, C++, byte extent, the bytes)} for code found copied at run time, translated
    at their run addresses from the executable's bytes, or from the previous
    run's RAM snapshot when an AFS overlay supplied the code."""
    if pairs is None:
        pairs = discovered_pairs(path)
    if not pairs:
        return {}
    elf = game.load_elf()
    section = elf.exec_sections[0]
    image = elf.section_data(section)
    ram_path = game.path(os.path.join(game.build, "port", "runtime-ram.bin"))
    ram = None
    if os.path.isfile(ram_path):
        with open(ram_path, "rb") as handle:
            ram = handle.read()
    # A run is lifted from a slice of the image; its jump tables lie elsewhere
    # in it (Burnout 3's 0x00242AA0 reaches 0x00242BD0 through one).  The
    # compact runtime copy sections provide the same context for an overlay.
    static_ranges = [(section.addr, section.addr + len(image))]
    live_copies = runtime_copy_sections(ram, pairs) if ram is not None else []
    live_direct = runtime_direct_sections(ram, pairs, static_ranges) if ram is not None else []
    cache = cached_runtime_copy_sections(game, pairs)
    captured = live_copies + live_direct + cache
    # Older builds only kept the moving full-RAM dump.  Use a deliberately
    # saved diagnostic once to seed the durable cache, never arbitrary RAM.
    missing = {run for run, source in pairs if source != run and not any(
        start <= run < start + len(data) for data, start in captured)}
    if missing:
        diagnostics = diagnostic_runtime_copy_sections(game, pairs)
        cache_runtime_copy_sections(game, diagnostics)
        captured += diagnostics
    cache_runtime_copy_sections(game, live_copies + live_direct)
    # Exact duplicate sections add no useful jump-table evidence and make
    # pointer discovery needlessly expensive.
    unique_copies, seen_copies = [], set()
    for data, start in captured:
        key = start, len(data), data[:32]
        if key not in seen_copies:
            unique_copies.append((data, start))
            seen_copies.add(key)
    sections = [(image, section.addr)] + [(elf.section_data(s), s.addr) for s in elf.sections
                                           if s.is_alloc and s.size and s is not section and s.type != 8]
    sections += unique_copies
    lift.use_sections(sections)
    found = {}
    for run, source in sorted(pairs):
        if section.addr <= source < section.addr + len(image):
            candidates = [image[source - section.addr:source - section.addr + gaps.MAX_FUNCTION]]
        else:
            # A copied overlay must come from a snapshot where its copy was
            # proved intact, or from the durable cache made from such a
            # snapshot.  Reading arbitrary current RAM here used to erase its
            # translation after the loader reused that memory for a later UI.
            candidates = [data[run - start:run - start + gaps.MAX_FUNCTION]
                          for data, start in covering_sections(unique_copies, run)]
        if not candidates and source == run and ram is not None and run < len(ram):
            # A directly executed runtime routine has no separate source to
            # compare.  Its current bytes remain the best first observation.
            candidates = [ram[run:run + gaps.MAX_FUNCTION]]
        if not candidates:
            print("  cannot translate the code at 0x%08X (from 0x%08X): no captured runtime copy" %
                  (run, source))
            continue
        for code in candidates:
            # A loader can adjust a copied routine after it has been placed at
            # its execution address (for example, replacing the source
            # routine's frame-specific epilogue).  The discovered source is
            # useful provenance, but the target's live bytes are the program
            # that will actually run.
            try:
                length = gaps.function_extent(code, run, run)
                found[run] = (source, lift.lift_function(code, run, run, run + length), length,
                              bytes(code[:length]))
                break
            except (ValueError, lift.Refused) as exc:
                last = exc
        else:
            print("  cannot translate the code at 0x%08X (from 0x%08X): %s" % (run, source, last))
    return found


def direct_call_targets(game, observed, excluded=()) -> dict:
    """A small, one-hop prefetch set for calls from code a run actually reached.

    A run normally stops at the first missing target.  Its previously reached
    routines nevertheless expose a few direct JAL targets in the main ELF.
    Translating only those targets avoids another complete boot for a callee
    that is already statically known to be reachable.  This deliberately does
    not follow calls from prefetched code, touch overlays, or scan the rest of
    the database.
    """
    elf = game.load_elf()
    section = elf.exec_sections[0]
    image = elf.section_data(section)
    functions = {f["addr"]: f for f in game.load_database()["functions"] if f["size"]}
    excluded = set(excluded)
    callers = {}
    for address in observed:
        function = functions.get(address)
        if not function:
            continue
        end = address + function["size"]
        if address < section.addr or end > section.addr + len(image):
            continue
        for at in range(address, end, 4):
            word = struct.unpack_from("<I", image, at - section.addr)[0]
            target = DISASM.decode(word, at).target
            if target in functions and target not in excluded:
                callers.setdefault(target, set()).add(address)
    ordered = sorted(callers, key=lambda target: (-len(callers[target]), target))
    return {target: callers[target] for target in ordered[:_DIRECT_PREFETCH_LIMIT]}


def runtime_direct_call_targets(game, discovered, observed, excluded=()) -> dict:
    """A bounded prefetch set from direct calls in actually reached runtime code.

    Many games call small main-ELF helpers from code that their static analysis
    did not split into named functions.  The lifted text of a reached runtime
    routine still contains those direct calls.  Following a small one-hop set
    avoids another complete boot for each helper, while restricting targets to
    the main executable and retaining the normal ``function_extent`` lift
    validation below.
    """
    elf = game.load_elf()
    section = elf.exec_sections[0]
    first, end = section.addr, section.addr + len(elf.section_data(section))
    excluded = set(excluded)
    callers = {}
    for caller in observed:
        found = discovered.get(caller)
        if not found:
            continue
        for text in _RUNTIME_DIRECT_CALL.findall(found[1]):
            target = int(text, 16)
            if first <= target < end and target not in excluded:
                callers.setdefault(target, set()).add(caller)
    ordered = sorted(callers, key=lambda target: (-len(callers[target]), target))
    return {target: callers[target] for target in ordered[:_RUNTIME_DIRECT_PREFETCH_LIMIT]}


def persisted_prefetch_targets(directory: str) -> set:
    """Direct targets selected in an earlier generation.

    A direct target is not written to ``discovered.txt`` when it runs: it is
    already in the dispatch table.  Forgetting it merely because the moving
    recent-call window no longer contains its caller makes a later boot stop
    at an address that a previous build had already passed.  Keep precisely
    the targets chosen from reached code, not a broad database-derived set.
    """
    state = os.path.join(directory, "prefetched_targets.json")
    if os.path.isfile(state):
        try:
            with open(state, encoding="utf-8") as handle:
                return {int(address) for address in json.load(handle)}
        except (OSError, TypeError, ValueError, json.JSONDecodeError):
            # The generated sources are a compatible fallback for builds
            # made before the state file existed.
            pass
    targets = set()
    for filename in os.listdir(directory):
        match = re.fullmatch(r"prefetched_([0-9A-F]{8})\.cpp", filename)
        if match:
            targets.add(int(match.group(1), 16))
    return targets


def generate(game) -> str:
    """Write the dispatch table; returns its directory."""
    lifted = game.path(os.path.join(os.path.dirname(game.generated), "lifted"))
    if not os.path.isdir(lifted):
        raise SystemExit("no translated sources in %s: run lift.py --emit first" % lifted)
    addresses = translated_functions(lifted)
    database = game.load_database()
    status_dir = os.path.dirname(game.status)
    names = {a: v[0] for a, v in naming.load(game.path(os.path.join(status_dir, "names.csv"))).items()}
    untranslated = [f["addr"] for f in database["functions"]
                    if f["size"] and f["addr"] not in set(addresses)]
    out = game.path(os.path.join(game.build, "port", "generated"))
    os.makedirs(out, exist_ok=True)
    discovered_path = game.path(os.path.join(game.build, "port", "discovered.txt"))
    pairs = discovered_pairs(discovered_path) | found_starts(game).get("", set())
    observed = {run for run, _source in pairs}
    # Code found in an overlay's range is translated from each overlay that
    # covers it, and from the run's RAM for the game's own table as well: the
    # host runs that one where the code in memory is no overlay's (PES 5's boot
    # code, read over its overlays' addresses with its own pack).
    ranges = [r for relative in game.overlays
              for r in game_config.load(game.path(relative)).code_ranges]
    in_overlay = {p for p in pairs if p[0] == p[1] and any(lo <= p[0] < hi for lo, hi in ranges)}
    discovered = discovered_functions(game, "", pairs)
    recent = [run for run, _source in discovered_pairs_in_order(discovered_path)][-_DIRECT_PREFETCH_RECENT:]
    excluded = set(addresses) | observed
    selected_prefetch = direct_call_targets(game, recent, excluded)
    selected_prefetch.update(runtime_direct_call_targets(game, discovered, recent, excluded))
    # A selected direct target is lifted from the executable, as an executed
    # static address would be.  Retain prior selections: calls to one are not
    # recorded as a fresh discovery, and removing it would regress a branch
    # reached again after its caller falls out of the recent-call window.
    prefetched = (persisted_prefetch_targets(out) | set(selected_prefetch)) - set(addresses) - observed
    _write_if_changed(os.path.join(out, "prefetched_targets.json"),
                      json.dumps(sorted(prefetched)) + "\n")
    if prefetched:
        discovered.update(discovered_functions(game, "", {(target, target) for target in prefetched}))
    # What the analysis has since found is translated - and verified - with the rest.
    discovered = {a: v for a, v in discovered.items() if a not in set(addresses)}
    prefetched = set(prefetched) & set(discovered)
    # A single discovered.cpp becomes expensive to recompile as a run grows.
    # Keep completed chunks immutable.  New discoveries go in their own
    # append-only sources, so a compiler never has to overwrite the last
    # large discovered chunk while the port is iterating.
    order, seen = [], set()
    for run, _source in discovered_pairs_in_order(discovered_path):
        if run in discovered and run not in seen:
            order.append(run)
            seen.add(run)
    order += sorted((set(discovered) - seen) - prefetched)
    state = os.path.join(out, "discovered_chunks.json")
    if os.path.exists(state):
        with open(state, encoding="utf-8") as handle:
            completed = json.load(handle)
    else:
        # Complete the existing groups once.  A partial final group becomes
        # append-only files below; it need never be recompiled in place.
        completed = order[:len(order) // 16 * 16]
        _write_if_changed(state, json.dumps(completed) + "\n")

    def write_chunk(filename, runs):
        copies = ['#include "ps2rt/lifted.h"', "", "using namespace generated;",
                  "using namespace lifted;", "",
                  "/* Code found copied at run time, translated at its run address. NOT VERIFIED. */",
                  ""]
        for run in runs:
            source, text = discovered[run][:2]
            if run in prefetched:
                copies += ["/* 0x%08X: direct target of code reached at run time. NOT VERIFIED. */" % run, text]
                names.setdefault(run, "direct target of code reached at run time")
            elif source == run:
                copies += ["/* 0x%08X: reached at run time; no function in the analysis starts "
                           "here. NOT VERIFIED. */" % run, text]
                names.setdefault(run, "found at run time")
            else:
                copies += ["/* 0x%08X: a copy of code at 0x%08X */" % (run, source),
                           text]
                names.setdefault(run, "copy of 0x%08X" % source)
        _write_if_changed(os.path.join(out, filename), "\n".join(copies) + "\n")

    chunks = set()
    completed = [run for run in completed if run in discovered]
    for number, first in enumerate(range(0, len(completed), 16)):
        filename = "discovered_%03d.cpp" % number
        chunks.add(filename)
        write_chunk(filename, completed[first:first + 16])
    completed_set = set(completed)
    for number, run in enumerate(run for run in order if run not in completed_set):
        filename = "discovered_extra_%03d.cpp" % number
        chunks.add(filename)
        write_chunk(filename, [run])
    # A target's own address is a stable filename, so adding a new reached
    # caller does not recompile the direct targets selected by earlier runs.
    for run in sorted(prefetched):
        filename = "prefetched_%08X.cpp" % run
        chunks.add(filename)
        write_chunk(filename, [run])
    for stale in os.listdir(out):
        generated = stale.startswith("discovered_") or stale.startswith("prefetched_")
        if generated and stale.endswith(".cpp") and stale not in chunks:
            os.remove(os.path.join(out, stale))
    legacy = os.path.join(out, "discovered.cpp")
    if os.path.exists(legacy):
        os.remove(legacy)
    path = os.path.join(out, "dispatch.cpp")
    sizes = {f["addr"]: f["size"] for f in database["functions"]}
    discovered_sizes = {address: value[2] for address, value in discovered.items()}
    # Code outside the executable was translated from a run's RAM, where other
    # code can be loaded later (another screen's overlay): the host runs each
    # translation only on the bytes it was made from.
    elf = game.load_elf()
    first = elf.exec_sections[0].addr
    end = first + len(elf.section_data(elf.exec_sections[0]))
    checks = {address: value[3] for address, value in discovered.items() if not first <= address < end}
    text = dispatch_source(sorted(set(addresses) | set(discovered)), names, untranslated, sizes, discovered_sizes,
                           checks)
    _write_if_changed(path, text)
    # Named so that the overlays' own sources (overlay_*.cpp) never take it for one.
    _write_if_changed(os.path.join(out, "dispatch_overlays.cpp"),
                      overlays_source(game, out, in_overlay, code_seen(game, discovered)))
    print("dispatch table: %d translated functions, %d found at run time, %d without a "
          "translation" % (len(addresses), len(discovered), len(untranslated)))
    # The microprograms runs recorded (--vu-record), compiled ahead of time.
    vurecomp.main(["--manifest", vu_manifest_path(game), "--out-dir", out])
    return out


def vu_manifest_path(game) -> str:
    """Where runs record the microprograms they start (--vu-record): game-derived, in build/."""
    return game.path(os.path.join(game.build, "vu_programs.txt"))


def _write_if_changed(path: str, text: str) -> None:
    """Leave an unchanged file untouched, so the build need not recompile it."""
    old = open(path, encoding="utf-8").read() if os.path.exists(path) else None
    if text != old:
        with open(path, "w", encoding="utf-8", newline="\n") as handle:
            handle.write(text)


def _visual_studio_tool(*parts) -> str:
    vcvars = cppcheck.find_vcvars()
    root = os.path.abspath(os.path.join(os.path.dirname(vcvars), "..", "..", ".."))
    return os.path.join(root, "Common7", "IDE", "CommonExtensions", "Microsoft", "CMake", *parts)


def _clang_cl() -> str | None:
    """LLVM's clang-cl, if installed and not turned away (PS2_COMPILER=msvc):
    on the path, in LLVM's own folder, or the one Visual Studio installs."""
    if os.environ.get("PS2_COMPILER", "").lower() == "msvc":
        return None
    candidates = [shutil.which("clang-cl"),
                  os.path.join(os.environ.get("ProgramFiles", r"C:\Program Files"), "LLVM", "bin", "clang-cl.exe")]
    try:
        vc = os.path.abspath(os.path.join(os.path.dirname(cppcheck.find_vcvars()), "..", ".."))
        candidates.append(os.path.join(vc, "Tools", "Llvm", "x64", "bin", "clang-cl.exe"))
    except Exception:
        pass
    for candidate in candidates:
        if candidate and os.path.isfile(candidate):
            return os.path.abspath(candidate)
    return None


def _forget_other_compiler(binary: str, compiler: str | None) -> None:
    """A build folder configured with the other compiler: CMake keeps the
    compiler it found first, so its cache goes (the objects are rebuilt)."""
    cache = os.path.join(binary, "CMakeCache.txt")
    if not os.path.exists(cache):
        return
    text = open(cache, encoding="utf-8", errors="replace").read()
    configured = re.search(r"^CMAKE_CXX_COMPILER:[A-Z]+=(.*)$", text, re.M)
    configured = configured.group(1).strip() if configured else ""
    clang = "clang-cl" in configured.lower()
    if clang == (compiler is not None) and (compiler is None or
                                             os.path.normcase(os.path.abspath(configured)) == os.path.normcase(compiler)):
        return
    print("build: %s now (the folder had %s) - configuring again"
          % (compiler or "MSVC", configured or "another compiler"))
    os.remove(cache)
    shutil.rmtree(os.path.join(binary, "CMakeFiles"), ignore_errors=True)


def _build_jobs() -> int:
    """Compilers at once: by the memory there is, not the processors - a
    file of compiled VU code takes the compiler 2 GB and more, and a build
    from nothing with Ninja's default (processors + 2) ran out of it on 16 GB -
    and by what is free as it starts (an instrumented PGO build ran out with
    other programs holding 11 GB of 16). PS2_BUILD_JOBS=n: n, whatever."""
    if os.environ.get("PS2_BUILD_JOBS", "").isdigit():
        return max(1, int(os.environ["PS2_BUILD_JOBS"]))
    jobs = os.cpu_count() or 4
    if sys.platform == "win32":
        import ctypes

        class MemoryStatus(ctypes.Structure):
            _fields_ = [("length", ctypes.c_ulong), ("load", ctypes.c_ulong),
                        ("total_physical", ctypes.c_ulonglong), ("free_physical", ctypes.c_ulonglong),
                        ("total_page", ctypes.c_ulonglong), ("free_page", ctypes.c_ulonglong),
                        ("total_virtual", ctypes.c_ulonglong), ("free_virtual", ctypes.c_ulonglong),
                        ("free_extended", ctypes.c_ulonglong)]

        status = MemoryStatus()
        status.length = ctypes.sizeof(MemoryStatus)
        if ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(status)):
            jobs = min(jobs, int(status.total_physical / (2.5 * 2 ** 30)),
                       int((status.free_physical + 2 ** 30) / (2.5 * 2 ** 30)))
    return max(1, jobs)


def _game_env(**extra) -> dict:
    """The environment a port runs in: this process's, less what verification
    sets for itself - ps2decomp/cppcheck.py, imported above, makes the runtime
    round to nearest as the interpreter does (PS2RT_EE_ROUND_NEAREST); the
    game itself must round as the console does (a run started here drew
    other pictures, and played so)."""
    env = dict(os.environ, **extra)
    env.pop("PS2RT_EE_ROUND_NEAREST", None)
    return env


def _game_json(game) -> dict:
    """game.json as written (its build options: lto, pgo_runs)."""
    with open(game.path("game.json"), encoding="utf-8") as handle:
        return json.load(handle)


def pgo_profile(game) -> str:
    """Where `pgo` leaves the merged profile every build after it uses (in
    full: the compiler runs in the build's folder)."""
    return os.path.abspath(game.path(os.path.join(game.build, "port", "pgo.profdata")))


def build(game, generated: str, sse4: bool = False, pgo: str = "") -> str:
    """Configure and build the port; returns the executable's path. `sse4`:
    the build for processors without AVX2 (PS2HOST_AVX2=OFF), in a folder of
    its own, copied beside the main build as <name>-sse4.exe - which the main
    build starts on such a processor (engine/host/src/cpu_check.cpp). The
    compiler: clang-cl when installed (_clang_cl), else MSVC's. `pgo`:
    "generate" for the build that counts (a folder of its own: pgo below),
    "off" for none; by default the profile `pgo` made, if there is one."""
    source = game.path("port")
    folder = "cmake-pgo-generate" if pgo == "generate" else "cmake-sse4" if sse4 else "cmake"
    binary = game.path(os.path.join(game.build, "port", folder))
    os.makedirs(binary, exist_ok=True)
    cmake = _visual_studio_tool("CMake", "bin", "cmake.exe")
    ninja = _visual_studio_tool("Ninja", "ninja.exe")
    clang = _clang_cl()
    _forget_other_compiler(binary, clang)
    compilers = (' -DCMAKE_C_COMPILER="%s" -DCMAKE_CXX_COMPILER="%s"' % ((clang.replace("\\", "/"),) * 2)
                 if clang else "")
    # Named every time (CMake keeps what it was last told).
    profile = ""
    if clang and pgo == "generate":
        profile = "generate"
    elif clang and pgo != "off" and os.path.exists(pgo_profile(game)):
        profile = pgo_profile(game).replace("\\", "/")
    # ThinLTO with clang-cl where the game asks for it (game.json's "lto":
    # its link can take long - RE Outbreak's half an hour, Burnout 3's a
    # minute), or PS2_LTO=on/off says; never for the build that only counts.
    wanted = os.environ.get("PS2_LTO", "").lower()
    lto = "ON" if clang and pgo != "generate" and (wanted == "on" or (wanted != "off" and _game_json(game).get("lto"))) \
        else "OFF"
    script = os.path.join(binary, "build.bat")
    with open(script, "w", encoding="utf-8") as handle:
        handle.write('@echo off\ncall "%s" >nul\n' % cppcheck.find_vcvars())
        handle.write('"%s" -S "%s" -B "%s" -G Ninja -DCMAKE_BUILD_TYPE=Release '
                     '-DCMAKE_MAKE_PROGRAM="%s" -DPS2_GENERATED_DIR="%s" -DPS2HOST_AVX2=%s "-DPS2HOST_PGO=%s"'
                     ' -DPS2HOST_LTO=%s -DPS2HOST_LTO_JOBS=%d%s >nul || exit /b 1\n'
                     % (cmake, source, binary, ninja, generated.replace("\\", "/"), "OFF" if sse4 else "ON",
                        profile, lto, _build_jobs(), compilers))
        handle.write('"%s" --build "%s" -j %d || exit /b 1\n' % (cmake, binary, _build_jobs()))
    # Its lines are kept for an error; Ninja's count, [12/900], is shown as it goes.
    lines = []
    with subprocess.Popen(["cmd", "/c", script], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, errors="replace") as process:
        for line in process.stdout:
            lines.append(line.rstrip())
            count = re.match(r"\[(\d+)/(\d+)\]", line)
            if count and sys.stdout.isatty():
                print("\r  compiling: %s of %s " % count.groups(), end="", flush=True)
    if sys.stdout.isatty():
        print()
    if process.returncode:
        errors = [line for line in lines if "error" in line.lower()]
        raise SystemExit("port build failed:\n" + "\n".join(errors[:40] or lines[-40:]))
    target = os.path.basename(os.path.normpath(game.directory))
    executable = os.path.join(binary, target + ".exe")
    if pgo == "generate":
        # (Its tests would count too: the main build's run them.)
        print("built %s (clang-cl, counting what runs)" % executable)
        return executable
    tests = os.path.join(binary, "ps2host", "ps2host_tests.exe")
    result = subprocess.run([tests], capture_output=True, text=True)
    said = result.stdout.strip()
    print(said if result.returncode else said.splitlines()[-1])         # (one makes a fault on purpose, and it is told)
    if result.returncode:
        raise SystemExit("the host's own tests failed")
    if sse4:
        beside = game.path(os.path.join(game.build, "port", "cmake", target + "-sse4.exe"))
        os.makedirs(os.path.dirname(beside), exist_ok=True)
        shutil.copyfile(executable, beside)
        executable = beside
    print("built %s (%s%s%s)" % (executable, "clang-cl" if clang else "MSVC",
                                 ", profile-guided" if profile else "", ", ThinLTO" if lto == "ON" else ""))
    return executable


def pgo_runs(game) -> list:
    """The scripted runs a profile is made from: game.json's "pgo_runs", else
    every one in port/runs."""
    named = _game_json(game).get("pgo_runs")
    if named:
        return list(named)
    runs = game.path(os.path.join("port", "runs"))
    return sorted(name[:-5] for name in os.listdir(runs) if name.endswith(".args")) if os.path.isdir(runs) else []


def pgo(game, generated: str) -> str:
    """The profile-guided build (the module's docstring): the counting build,
    its runs, their counts merged into pgo_profile, and the build with them.
    Returns the last's executable."""
    clang = _clang_cl()
    if not clang:
        raise SystemExit("pgo: a profile-guided build needs LLVM's clang-cl")
    merge = os.path.join(os.path.dirname(clang), "llvm-profdata.exe")
    if not os.path.isfile(merge):
        raise SystemExit("pgo: llvm-profdata.exe not found beside %s" % clang)
    runs = pgo_runs(game)
    if not runs:
        raise SystemExit("pgo: no scripted runs to make a profile from (port/runs/*.args)")
    counting = os.path.abspath(build(game, generated, pgo="generate"))
    raw = game.path(os.path.join(game.build, "port", "pgo"))
    shutil.rmtree(raw, ignore_errors=True)
    os.makedirs(raw)
    # Each run's counts in a file of its own (%p: the process).
    env = _game_env(LLVM_PROFILE_FILE=os.path.join(os.path.abspath(raw), "run-%p.profraw"))
    regress = os.path.join(os.path.dirname(os.path.abspath(__file__)), "regress.py")
    for name in runs:
        gpu = os.path.exists(game.path(os.path.join("port", "runs", name + ".gpu.crc")))
        run_env = dict(env)
        for key, value in (_game_json(game).get("pgo_env") or {}).get(name, {}).items():
            value = value.replace("{game}", os.path.abspath(game.directory))
            if os.sep in value or "/" in value:
                if not os.path.exists(value):
                    print("pgo: %s: %s not here, left out" % (name, value), flush=True)
                    continue
            run_env[key] = value
        print("pgo: %s" % name, flush=True)
        # (Its pictures checked as ever: a difference is reported, the counts kept.)
        subprocess.run([sys.executable, regress, "--game", game.directory, name, "--exe", counting]
                       + (["--gpu"] if gpu else []), env=run_env)
    counts = [os.path.join(raw, f) for f in sorted(os.listdir(raw))
              if f.endswith(".profraw") and os.path.getsize(os.path.join(raw, f))]
    if not counts:
        raise SystemExit("pgo: the runs left no counts in %s" % raw)
    subprocess.run([merge, "merge", "-o", pgo_profile(game)] + counts, check=True)
    print("pgo: %d runs' counts in %s" % (len(counts), pgo_profile(game)))
    return build(game, generated)


def discoveries_path(game) -> str:
    return game.path(os.path.join(game.build, "port", "discovered.txt"))


def runtime_ram_path(game) -> str:
    return game.path(os.path.join(game.build, "port", "runtime-ram.bin"))


def run(game, executable: str, extra) -> int:
    elf = game.path(os.path.join(game.extracted, game.executable))
    if not os.path.exists(elf):
        raise SystemExit("no executable at %s: extract it from your disc first (isotool.py)" % elf)
    report = game.path(os.path.join(game.build, "port", "report.txt"))
    with open(report, "w", encoding="utf-8") as out:
        disc = game.path(game.iso) if game.iso else ""
        options = ["--disc", disc] if disc and os.path.exists(disc) else []
        # Match a normal double-click launch: discovery runs must exercise the
        # same persistent PS2-card adapter, rather than silently reporting
        # every slot absent because no --memcard directory was supplied.
        card = os.path.join(os.path.dirname(os.path.abspath(executable)), "memcard")
        options += ["--memcard", card]
        # A direct discovery run does not execute the Windows launcher's
        # bootstrap, so carry game-specific compatibility policy explicitly.
        # Appending it before `extra` keeps an ad-hoc test --setting authoritative.
        for key, value in sorted(game.run_settings.items()):
            options += ["--setting", "%s=%s" % (key, value)]
        timeout = HOST_TIMEOUT_SECONDS
        extra = list(extra)
        if "--timeout" in extra and extra.index("--timeout") + 1 < len(extra):
            timeout = int(extra[extra.index("--timeout") + 1])
        try:
            capture_ram = [] if "--dump-ram" in extra else ["--dump-ram", runtime_ram_path(game)]
            # A discovery run is non-interactive: a modal Windows error dialog
            # would otherwise keep the old executable open and block the next
            # incremental link.  Normal launches do not receive this flag.
            run_env = _game_env()
            run_env["PS2HOST_NO_ERROR_DIALOG"] = "1"
            result = subprocess.run([executable, elf, "--discover", discoveries_path(game)]
                                    + capture_ram + options + list(extra), stdout=out, stderr=subprocess.STDOUT,
                                    timeout=timeout + HOST_GRACE_SECONDS, env=run_env)
            code = result.returncode
        except subprocess.TimeoutExpired:
            # The host stops itself at its own time limit; outliving it by this
            # much means the host itself is stuck, which is a host bug to report.
            out.write("\n=== host report ===\nkilled: the host outlived its own time limit by "
                      "%ds - a bug in the host, not the game\n" % HOST_GRACE_SECONDS)
            code = 3
    with open(report, encoding="utf-8", errors="replace") as handle:
        text = handle.read()
    print(text[text.find("=== host report ==="):] if "=== host report ===" in text else text[-3000:])
    print("full log: %s" % report)
    return code


def main(argv=None) -> int:
    argv = sys.argv[1:] if argv is None else list(argv)
    if argv[:1] == ["init"]:
        # A new game: there is no game directory yet for --game to name.
        import init_game
        return init_game.main(argv[1:])
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    game_config.add_argument(parser)
    parser.add_argument("action", nargs="?", default="all", choices=("all", "build", "run", "pgo"))
    parser.add_argument("--sse4", action="store_true",
                        help="build: the build for processors without AVX2 (<name>-sse4.exe beside the main one)")
    parser.add_argument("--no-pgo", action="store_true",
                        help="build: without the profile `pgo` made (build/port/pgo.profdata)")
    parser.add_argument("--rounds", type=int, default=60,
                        help="build-and-run rounds to translate code found at run time")
    parser.add_argument("extra", nargs=argparse.REMAINDER,
                        help="options for the port itself, after --")
    args = parser.parse_args(argv)
    game = game_config.from_args(args)
    extra = [a for a in args.extra if a != "--"]
    if args.action == "run":
        target = os.path.basename(os.path.normpath(game.directory))
        executable = game.path(os.path.join(game.build, "port", "cmake", target + ".exe"))
        return run(game, executable, extra)
    if args.action == "build":
        build(game, generate(game), sse4=args.sse4, pgo="off" if args.no_pgo else "")
        return 0
    if args.action == "pgo":
        pgo(game, generate(game))
        return 0
    # Build and run until a run finds no more code copied at run time.
    for _round in range(args.rounds):
        executable = build(game, generate(game))
        before = _count_lines(discoveries_path(game))
        code = run(game, executable, extra)
        if _count_lines(discoveries_path(game)) == before:
            return code
        print("found code copied at run time: translating it and building again\n")
    return code


def _count_lines(path: str) -> int:
    if not os.path.exists(path):
        return 0
    # Distinct entries: code that cannot be translated is met - and recorded -
    # again on every run, and must not count as something new.
    with open(path, encoding="utf-8") as handle:
        return len({line.strip() for line in handle if line.strip()})


if __name__ == "__main__":
    raise SystemExit(main())
