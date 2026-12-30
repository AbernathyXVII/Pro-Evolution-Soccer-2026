#!/usr/bin/env python3
"""The mod "Official crests and logos": the clubs' and the competitions' own, where the disc has made-up ones.

    python games/pes5/tools/crests_mod.py "<disc image>" <game's folder>

They belong to the clubs and to the competitions, so the repository has only the list of where each one is. The
player's PC takes the pictures from Wikipedia, one every three seconds: six minutes, once, at the end of build.py.
Three leagues' are on the disc itself. redrawn.py and relief.py put them, and the names, in what the disc has drawn with
made-up ones. emblems.py and logos.py then make the mod, large.py adds each as large as its picture is, and a mod that
has them already is left alone. A club or a competition whose picture can't be had keeps the disc's.
"""

import contextlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.parse
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..", "..", "..", "engine")]
import emblems  # noqa: E402
import large  # noqa: E402
import logos  # noqa: E402
import redrawn  # noqa: E402
import relief  # noqa: E402
from ps2decomp import iso9660  # noqa: E402

NAME = "Official crests and logos"
TAKEN = os.path.join(HERE, "..", "build", "crests")         # the pictures as they came: a second try goes on from there
AS_OF = "2026-12-28T00:00:00Z"                              # the files as they were then, whatever has replaced them

# The number in port/clubs.h or the name in logos.py, the Wikipedia that has the one of 2005 and its file there.
PICTURES = """
41|it|Aston Villa FC 2000.svg
42|it|Birmingham City FC logo 1976.svg
43|en|Blackburn Rovers.svg
44|fr|Bolton Wanderers FC (2002-2013).svg
45|en|Charlton Athletic FC crest.svg
47|en|Everton FC Crest (2000–13).svg
48|en|Fulham FC (shield).svg
49|en|Liverpool FC.svg
4A|fr|Logo Manchester City FC - 1997.svg
4B|en|Manchester United FC crest.svg
4C|de|Logo FC Middlesbrough 1986-2007.png
4D|fr|Logo Newcastle United FC.svg
4E|fr|Logo Portsmouth FC - 1997.svg
4F|fr|Logo Sunderland AFC 1997.svg
50|en|Tottenham Hotspur old logo.png
51|en|West-Bromwich-Albion-F.C.-old-logo.png
52|fr|Logo West Ham United.svg
53|fr|Wigan athletic logo.png
54|fr|Logo AC Ajaccio avant 2015.svg
55|fr|Logo AS Monaco FC 2002.svg
56|fr|Logo AJ Auxerre (Pantone) 1997.svg
57|it|Girondins de Bordeaux logo 2001.svg
58|fr|Logo Le Mans Union Club 72 1995.svg
59|it|RC Lens logo - 2001.svg
5A|fr|Logo Olympique Lyonnais - 1996.svg
5B|it|FC Metz logo 2000.svg
5C|fr|Logo AS Nancy Lorraine 1996.svg
5D|fr|Logo FC Nantes Atlantique - 2003.svg
5E|it|OGC Nice - 1992.svg
5F|fr|Logo Olympique de Marseille - 2004.svg
60|en|Paris Saint-Germain Football Club logo (2002-2013).svg
61|en|LilleOSC0212.svg
62|it|Logo Stade Rennais FC 2003.svg
63|it|Association Sportive de Saint-Étienne Loire logo 2000.svg
64|it|FC Sochaux-Montbéliard logo (2004-2010).svg
65|fr|Logo RC Strasbourg - 1997.svg
66|fr|Logo Toulouse FC (2001-2010).svg
67|fr|Logo ES Troyes AC - 2000.svg
68|de|1. FC Koeln Logo 2000–2014.png
69|de|Arminia Bielefeld Logo 1998–2008.svg
6A|de|Bayer Leverkusen Logo.svg
6B|en|Logo FC Bayern München (2002–2017).svg
6C|en|Borussia Dortmund logo.svg
6D|en|Borussia Mönchengladbach logo.svg
6E|en|Msv duisburg(new).svg
6F|de|Logo Eintracht Frankfurt 1998.svg
70|de|Hamburger SV logo.svg
71|de|Hannover 96 2005 - 2007.gif
72|it|Hertha BSC logo 1995-2012.svg
73|en|Logo 1 FC Kaiserslautern.svg
74|de|Logo Mainz 05.svg
75|de|Fcn logo 1991.svg
76|en|FC Schalke 04 Logo.svg
77|en|VfB Stuttgart Logo.svg
78|de|Logo-VfL-Wolfsburg.svg
79|en|SV-Werder-Bremen-Logo.svg
7D|it|Cagliaricalciostemma.svg
B4|en|SL Benfica logo.svg
B5|en|BesiktasJK-Logo.svg
B9|pt|Club Brugge KV Logo.png
BC|ru|Fenerbahce Spor Kulubu.svg
BE|de|Lokomotive moskau.svg
BF|en|Olympiacos FC crest.svg
C0|fr|Panathinaikos.svg
C3|en|Logo Anderlecht 1989–2010.svg
C4|ru|Шахтёр 1997-2007.png
C5|en|AC Sparta Praha logo (1993–2021).svg
C6|fr|Logo Sporting CP (2001 - 2026).svg
C7|es|Escudo do SPFC 2000-2005.png
World Cup|en|2006 FIFA World Cup.svg
UEFA EURO|it|Campionato europeo di calcio 2004 logo.svg
Africa Cup of Nations|en|2006 Africa Cup of Nations logo.svg
Copa America|en|2004 Copa América logo.svg
Asian Cup|en|2004 AFC Asian Cup full logo.svg
Champions League|en|UEFA Champions League.svg
Europa League|de|UEFA Europa League.svg
Premier League|fr|Ancien Logo FA Premier League.svg
Championship|de|The Football League Logo.svg
FA Cup|en|FA Cup 125 Logo.png
Ligue 1|fr|LFP ancien logo.png
Ligue 2|fr|Logo Ligue 2 2002.png
Coupe de France|fr|Logo Coupe de France Football 1998.png
Bundesliga|fr|Logo Bundesliga.png
2. Bundesliga|fr|Logo Bundesliga.png
DFB-Pokal|lv|DFB-Pokal-Bildmarke 2010.svg
Coppa Italia|it|TIM Cup Logo.png
Eerste Divisie|el|Jupiler League (logo).png
KNVB Beker|el|KNVB beker (logo).png
Copa del Rey|he|CopaDelRey.png
"""
WIDE = {"UEFA Champions League.svg": 1280}                  # the others are taken 500 wide: this one fills a screen

# What is not the crest's: the stars of titles won since, a (c), a TM. The loose pieces of fewer pixels than the first
# number, inside the box, go.
LOOSE = {
    "B5": (7000, 0, 0, 500, 900), "B9": (1000, 0, 0, 500, 900), "BF": (3000, 0, 0, 500, 900),
    "World Cup": (300, 420, 230, 499, 400), "UEFA EURO": (200, 0, 30, 120, 145),
    "Europa League": (150, 325, 230, 425, 330),
}
SHORT = "54"                                                # whose white ground ends before its outline does
# Where the name under the symbol could not be read, or the game writes it: the size and the rows to keep.
SYMBOL = {
    "Premier League": {32: 341, 64: 341}, "World Cup": {64: 470}, "UEFA EURO": {64: 400},
    "Champions League": {64: 876}, "Europa League": {64: 330, 128: 482},
    "Africa Cup of Nations": {64: 520}, "Asian Cup": {64: 285},
}
# The disc's own: the entries of E_TEXT.AFS and the pictures' numbers, by their side.
ON_DISC = {
    ("Serie A", "Serie B"): {128: (224, 0x4ED5), 64: (258, 0x4E4C)},
    ("Eredivisie",): {128: (233, 0x4EE1), 64: (258, 0x4E4D)},
    ("LaLiga", "LaLiga 2"): {128: (235, 0x4EE3), 64: (258, 0x4E4E)},
}


def fetch(url: str) -> bytes:
    """One every three seconds, and later still if Wikipedia says so."""
    for _ in range(6):
        time.sleep(3)
        try:
            request = urllib.request.Request(url, headers={"User-Agent": "emblem-lookup/1.0 (python-urllib)"})
            with urllib.request.urlopen(request, timeout=60) as answer:
                return answer.read()
        except urllib.error.HTTPError as error:
            if error.code not in (429, 503):
                raise
            wait = error.headers.get("Retry-After") or ""
            time.sleep(min(int(wait) if wait.isdigit() else 30, 300))
    raise urllib.error.URLError("it is too busy")


def taken(language: str, name: str) -> str:
    return os.path.join(TAKEN, language + " " + os.path.splitext(name)[0] + ".png")


def take(pictures: list) -> list:
    """Puts the pictures, (language, name), in TAKEN: PNGs, no wider than asked. Returns the missing ones."""
    os.makedirs(TAKEN, exist_ok=True)
    left = [picture for picture in dict.fromkeys(pictures) if not os.path.exists(taken(*picture))]
    missing, done = [], len(set(pictures)) - len(left)
    for language, wide in dict.fromkeys((language, WIDE.get(name, 500)) for language, name in left):
        names = [name for other, name in left if (other, WIDE.get(name, 500)) == (language, wide)]
        found = json.loads(fetch("https://%s.wikipedia.org/w/api.php?%s" % (language, urllib.parse.urlencode({
            "action": "query", "format": "json", "formatversion": 2, "titles": "|".join("File:" + name for name in names),
            "prop": "imageinfo", "iiprop": "url", "iiurlwidth": wide, "iistart": AS_OF}))))["query"]
        asked = {title["to"]: title["from"] for title in found.get("normalized", ())}
        where = {asked.get(page["title"], page["title"])[len("File:"):]: page["imageinfo"][0]
                 for page in found["pages"] if page.get("imageinfo")}
        for name in names:
            try:
                picture = fetch(where[name].get("thumburl") or where[name]["url"])
            except (KeyError, urllib.error.HTTPError) as error:
                if getattr(error, "code", 0) == 403:        # it refuses us, not this picture
                    raise
                missing.append((language, name))
                continue
            path = taken(language, name)
            with open(path + ".part", "wb") as file:
                file.write(picture)
            if name.endswith(".gif"):                       # Windows can read it
                subprocess.run(["powershell", "-NoProfile", "-Command", "Add-Type -AssemblyName System.Drawing; "
                                "[System.Drawing.Image]::FromFile($env:PICTURE + '.part').Save($env:PICTURE, "
                                "[System.Drawing.Imaging.ImageFormat]::Png)"], env=dict(os.environ, PICTURE=path), check=True)
                os.remove(path + ".part")
            else:
                os.replace(path + ".part", path)
            done += 1
            print("  %d of %d" % (done, len(set(pictures))), end="\r", flush=True)
    print()
    return missing


def without_loose(picture: tuple, fewer: int, left: int, top: int, right: int, bottom: int) -> tuple:
    width, height, rgba = picture
    rgba, seen = bytearray(rgba), bytearray(width * height)
    for start in range(width * height):
        if seen[start] or rgba[4 * start + 3] <= 24:
            continue
        seen[start], piece = 1, [start]
        for i in piece:                                     # which grows as it goes
            for j in (i - width, i + width, i - 1 if i % width else -1, i + 1 if (i + 1) % width else -1):
                if 0 <= j < width * height and not seen[j] and rgba[4 * j + 3] > 24:
                    seen[j] = 1
                    piece.append(j)
        if len(piece) < fewer and all(left <= i % width <= right and top <= i // width <= bottom for i in piece):
            for i in piece:
                rgba[4 * i + 3] = 0
    return width, height, bytes(rgba)


def grounded(picture: tuple) -> tuple:
    """White under whatever its outline encloses."""
    width, height, rgba = picture
    rgba, around = bytearray(rgba), bytearray(width * height)
    outside = [i for i in range(width * height) if (i % width in (0, width - 1) or i // width in (0, height - 1))
               and rgba[4 * i + 3] < 200]
    for i in outside:
        around[i] = 1
    for i in outside:                                       # which grows as it goes
        for j in (i - width, i + width, i - 1 if i % width else -1, i + 1 if (i + 1) % width else -1):
            if 0 <= j < width * height and not around[j] and rgba[4 * j + 3] < 200:
                around[j] = 1
                outside.append(j)
    for i in range(width * height):
        alpha = rgba[4 * i + 3]
        if alpha < 255 and not around[i]:
            rgba[4 * i:4 * i + 4] = bytes(255 - (255 - c) * alpha // 255 for c in rgba[4 * i:4 * i + 3]) + b"\xFF"
    return width, height, bytes(rgba)


def main(image: str, game: str) -> int:
    mod = os.path.join(game, "mods", NAME)
    if os.path.isdir(os.path.join(mod, "textures")):
        return 0
    pictures = {key: (language, name) for key, language, name in (line.split("|") for line in PICTURES.split("\n") if line)}
    print("\nThe mod '%s': taking its pictures from Wikipedia (six minutes, the first time)..." % NAME, flush=True)
    try:
        missing = take(list(pictures.values()))
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print("It stopped (%s). The next build goes on from there." % error)
        return 1
    with tempfile.TemporaryDirectory() as folder, iso9660.Iso9660.open(image) as disc:
        crests, logo, ready = (os.path.join(folder, name) for name in ("crests", "logos", "mod"))
        for part in (crests, logo, ready):
            os.mkdir(part)
        drawn = {}                                          # the competitions', by the names logos.py knows them by
        for key, picture in pictures.items():
            if picture in missing:
                print("  Wikipedia no longer has that of %s: the disc's stays." % key)
                continue
            if len(key) == 2 and key not in LOOSE and key != SHORT:
                shutil.copyfile(taken(*picture), os.path.join(crests, key + ".png"))
                continue
            with open(taken(*picture), "rb") as source:
                one = emblems.read_png(source.read())
            if key in LOOSE:
                one = without_loose(one, *LOOSE[key])
            if key == SHORT:
                one = grounded(one)
            if len(key) == 2:
                emblems.write_png(os.path.join(crests, key + ".png"), one)
                continue
            drawn[key] = one
            for side, rows in SYMBOL.get(key, {}).items():
                drawn["%s %d" % (key, side)] = redrawn.cut(one, 0, 0, one[0], rows)
        for names, sides in ON_DISC.items():
            for side, (entry, number) in sides.items():
                one, _ = redrawn.picture(redrawn.entry(disc, "E_TEXT.AFS", entry), number)
                drawn.update(("%s %d" % (name, side), one) for name in names)
        composed, larger = redrawn.pictures(disc, drawn)
        os.mkdir(os.path.join(logo, "large"))
        for name, one in [*drawn.items(), *composed.items(), *((os.path.join("large", k), v) for k, v in larger.items())]:
            emblems.write_png(os.path.join(logo, name + ".png"), one)
        name, model = relief.cup(redrawn.entry(disc, "0_TEXT.AFS", 724))
        with open(os.path.join(logo, name + ".model"), "wb") as file:
            file.write(model)
        with contextlib.redirect_stdout(None):              # they would say where: a folder about to go
            emblems.main(crests, os.path.join(ready, "emblems.bin"))
            logos.main(logo, os.path.join(ready, "logos.bin"))
            large.main(crests, logo, ready)
        shutil.copytree(ready, mod, dirs_exist_ok=True)     # over one from before large.py
    print("It is off: turn it on in the game, ESC, Mods.")
    return 0


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    sys.exit(main(*sys.argv[1:]))
