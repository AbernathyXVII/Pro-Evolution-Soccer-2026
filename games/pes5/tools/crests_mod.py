#!/usr/bin/env python3
"""The mod "Official crests and logos": the clubs' and the competitions' own, where the disc has made-up ones, and all of
them, with the flags, as fine as the screen.

    python games/pes5/tools/crests_mod.py "<disc image>" <game's folder>

They belong to the clubs and to the competitions, so the repository has only the list of where each one is. The
player's PC takes the pictures from Wikipedia, one every three seconds: fifteen minutes, once, at the end of build.py.
redrawn.py and relief.py put them, and the names, in what the disc has drawn with made-up ones. emblems.py and logos.py
then make the mod, and large.py adds each as large as its picture is: also those that the disc has, in its own colours.
A mod that has them already is left alone. A club or a competition whose picture can't be had keeps the disc's.
"""

import contextlib
import json
import math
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
DFB-Pokal|lv|DFB-Pokal-Bildmarke 2010.svg
Coppa Italia|it|TIM Cup Logo.png
Eerste Divisie|el|Jupiler League (logo).png
KNVB Beker|el|KNVB beker (logo).png
Copa del Rey|he|CopaDelRey.png
Serie A|en|Logo of Lega Nazionale Professionisti (1996-2010).svg
Eredivisie|de|Eredivisie-Logo.svg
LaLiga|it|LFP La Liga.png
"""
SAME = {"Serie B": "Serie A", "2. Bundesliga": "Bundesliga", "LaLiga 2": "LaLiga"}

# The crests that are on the disc and the flags of 2005, by "F" and their number there: the mod leaves the disc's small
# ones, and large.py puts these in their place, in their colours.
SHARPER = """
F00|en|Flag of Austria.svg
F01|en|Flag of Belgium.svg
F02|en|Flag of Bulgaria.svg
F03|en|Flag of Croatia.svg
F04|en|Flag of the Czech Republic.svg
F05|en|Flag of Denmark.svg
F06|en|Flag of England.svg
F07|en|Flag of Finland.svg
F08|en|Flag of France (1974–2020).svg
F09|en|Flag of Germany.svg
F0A|en|Flag of Greece.svg
F0B|en|Flag of Hungary.svg
F0C|en|Flag of Ireland.svg
F0D|en|Flag of Italy.svg
F0E|en|Flag of Latvia.svg
F0F|en|Flag of the Netherlands.svg
F10|en|Ulster Banner.svg
F11|en|Flag of Norway.svg
F12|en|Flag of Poland.svg
F13|en|Flag of Portugal.svg
F14|en|Flag of Romania.svg
F15|en|Flag of Russia.svg
F16|en|Flag of Scotland.svg
F17|en|Flag of Serbia and Montenegro (1992–2006).svg
F18|en|Flag of Slovakia.svg
F19|en|Flag of Slovenia.svg
F1A|en|Flag of Spain.svg
F1B|en|Flag of Sweden.svg
F1C|en|Flag of Switzerland.svg
F1D|en|Flag of Turkey.svg
F1E|en|Flag of Ukraine.svg
F1F|en|Flag of Wales.svg
F20|en|Flag of Cameroon.svg
F21|en|Flag of Côte d'Ivoire.svg
F22|en|Flag of Morocco.svg
F23|en|Flag of Nigeria.svg
F24|en|Flag of Senegal.svg
F25|en|Flag of South Africa.svg
F26|en|Flag of Tunisia.svg
F27|en|Flag of Costa Rica (state).svg
F28|en|Flag of Mexico.svg
F29|en|Flag of the United States.svg
F2A|en|Flag of Argentina.svg
F2B|en|Flag of Brazil.svg
F2C|en|Flag of Chile.svg
F2D|en|Flag of Colombia.svg
F2E|en|Flag of Ecuador.svg
F2F|en|Flag of Paraguay (1990–2013).svg
F30|en|War flag of Peru.svg
F31|en|Flag of Uruguay.svg
F32|en|State flag of Venezuela (1954–2006).svg
F33|en|Flag of the People's Republic of China.svg
F34|en|Flag of Iran.svg
F35|en|Flag of Japan.svg
F36|en|Flag of Saudi Arabia.svg
F37|en|Flag of South Korea.svg
F38|en|Flag of Australia.svg
F39|en|Flag of Albania.svg
F3A|en|Flag of Armenia.svg
F3B|en|Flag of Belarus (1995–2012).svg
F3C|en|Flag of Bosnia and Herzegovina.svg
F3D|en|Flag of Cyprus (1960–2006).svg
F3E|en|Flag of Georgia.svg
F3F|en|Flag of Estonia.svg
F40|en|Flag of the Faroe Islands.svg
F41|en|Flag of Iceland.svg
F42|en|Flag of Israel.svg
F43|en|Flag of Lithuania.svg
F44|en|Flag of Luxembourg.svg
F45|en|Flag of North Macedonia.svg
F46|en|Flag of Moldova.svg
F47|en|Flag of Algeria.svg
F48|en|Flag of Angola.svg
F49|en|Flag of Burkina Faso.svg
F4A|en|Flag of Cape Verde.svg
F4B|en|Flag of the Republic of the Congo.svg
F4C|en|Flag of the Democratic Republic of the Congo (1997–2003).svg
F4D|en|Flag of Egypt.svg
F4E|en|Flag of Equatorial Guinea.svg
F4F|en|Flag of Gabon.svg
F50|en|Flag of The Gambia.svg
F51|en|Flag of Ghana.svg
F52|en|Flag of Guinea.svg
F53|en|Flag of Guinea-Bissau.svg
F54|en|Flag of Liberia.svg
F55|en|Flag of Libya (1977–2011).svg
F56|en|Flag of Mali.svg
F57|en|Flag of Mauritius.svg
F58|en|Flag of Mozambique.svg
F59|en|Flag of Namibia.svg
F5A|en|Flag of Sierra Leone.svg
F5B|en|Flag of Togo.svg
F5C|en|Flag of Zambia.svg
F5D|en|Flag of Zimbabwe.svg
F5E|en|Flag of Canada.svg
F5F|en|Flag of Grenada.svg
F60|en|Unofficial flag of Guadeloupe (local).svg
F61|en|Flag of Guatemala.svg
F62|en|Flag of Honduras (1949–2022).svg
F63|en|Flag of Jamaica.svg
F64|en|Snake Flag of Martinique.svg
F65|en|Flag of the Netherlands Antilles (1986–2010).svg
F66|en|Flag of Panama.svg
F67|en|Flag of Trinidad and Tobago.svg
F68|en|Bandera de Bolivia (Estado).svg
F69|en|Flag of Guyana.svg
F6A|en|Flag of Uzbekistan.svg
F6B|en|Flag of New Zealand.svg
40|fr|Logo Arsenal FC 2002.svg
46|en|Chelsea FC.svg
7A|de|AC Milan Logo.svg
7B|fr|Logo Rome.svg
7C|de|Ascoli.svg
7E|fr|Logo Chievo Vérone 1998.svg
7F|fr|Empoli FC (ancien logo).svg
80|de|ACF Fiorentina.svg
81|en|Inter old logo (1999-2007).png
82|de|Juventus Turin.svg
83|de|Lazio Rom.svg
84|it|US Lecce Stemma.svg
85|it|AC Livorno-Logo.svg
86|de|FC Messina.svg
87|it|US Città di Palermo Stemma (2000-2019).svg
88|en|FC Parma.svg
89|it|Regginastemma2.png
8A|it|Sampdoriastemma.svg
8B|fr|Logo Sienne.svg
8C|it|Trevisostemma.png
8D|fr|Logo Udinese.svg
8E|en|ADO Den Haag logo.svg
8F|en|Ajax Amsterdam.svg
90|fr|Logo AZ Alkmaar.svg
91|fr|FC Groningen (logo).svg
92|de|FC Twente.svg
93|en|Logo FC Utrecht.svg
94|it|Feyenoord Rotterdam (1997-2008).svg
95|de|Heracles Almelo.svg
96|en|NAC Breda Crest Logo.png
97|it|NEC-Nijmegen logo 2001.svg
98|en|PSV Eindhoven.svg
99|fr|RBC Roosendaal (logo).svg
9A|fr|RKC Waalwijk (ancien logo).svg
9B|it|Roda JC Kerkrade.svg
9C|de|SC Heerenveen.svg
9D|en|Sparta Rotterdam logo.svg
9E|de|Vitesse Arnheim.svg
9F|de|Willem II Tilburg.svg
A0|fr|Deportivo Alaves logo.svg
A1|de|Atletico Osasuna.svg
A2|it|Athletic Club Bilbao logo.svg
A3|de|Atletico Madrid logo.svg
A4|en|Cádiz CF logo.svg
A5|en|RC Celta de Vigo logo.svg
A6|fr|Logo FC Barcelone.svg
A7|de|Getafe CF.svg
A8|en|Málaga CF.svg
A9|fr|Real betis logo.svg
AA|fr|Logo Real Madrid.svg
AB|de|Racing Santander.svg
AC|de|Real Sociedad San Sebastián.svg
AD|de|Real zaragoza.svg
AE|de|Deportivo La Coruna.svg
AF|en|RCD Espanyol crest.svg
B0|en|Rcd mallorca.svg
B1|it|Logo Sevilla FC 1995.svg
B2|de|FC Valencia.svg
B3|en|Villarreal CF logo-en.svg
B6|en|Celtic FC crest.svg
B7|fr|Logo Djurgårdens IF.svg
B8|it|Dinamo Kiev.png
BA|fr|Logo FC Copenhagen (1992-2024).svg
BB|de|FC Porto 1922-2005.svg
BD|de|Galatasaray Logo (2002-2007).png
C1|fr|Logo Rangers FC - 1991.svg
C2|en|Rosenborg logo RGB.svg
"""
WIDE = {"UEFA Champions League.svg": 1280}                  # the others are taken 500 wide: this one fills a screen

# What is not the crest's: the stars of titles won since, a (c), a TM. The loose pieces of fewer pixels than the first
# number, inside the box, go.
LOOSE = {
    "B5": (7000, 0, 0, 500, 900), "B9": (1000, 0, 0, 500, 900), "BF": (3000, 0, 0, 500, 900),
    "World Cup": (300, 420, 230, 499, 400), "UEFA EURO": (200, 0, 30, 120, 145),
    "Europa League": (150, 325, 230, 425, 330), "98": (3000, 0, 0, 500, 60),
}
# The flags whose arms would be flattened if it were the whole that became 3:2: the first of the columns that make it so.
CUT = {
    "F03": 62, "F06": 25, "F10": 62, "F19": 35, "F1C": -125, "F27": 50, "F2F": 47, "F34": 35, "F39": -18, "F3B": 0, "F3C": 62,
    "F3D": 19, "F40": -5, "F41": -5, "F42": -23, "F45": 62, "F54": 0, "F5B": 0, "F5D": 0, "F62": 62, "F67": 25, "F6A": 16,
}
CLEAR = {"95": 0, "LaLiga": 400}                            # whose white is seen through on the disc, from that row on
RING = {"7C": (170.5, 236)}                                 # so far from its middle, white with gold letters: grey and white
# Set out as on the disc: the side, and from what box of the file each part is, where it goes and how large.
PARTS = {
    "7A": (1107, [((0, 0, 500, 821), 0, 286, 500, 821)]), "92": (528, [((0, 0, 500, 501), 14, 14, 500, 501)]),
    # flags twice as wide as high: the bands as far as on the disc, the arms not flattened
    "F46": (600, [((191, 0, 312, 250), 203, 0, 194, 400), ((0, 0, 500, 250), 0, 0, 600, 400)]),
    "F53": (600, [((30, 0, 137, 250), 14, 0, 171, 400), ((0, 0, 500, 250), 0, 0, 600, 400)]),
    "F5E": (600, [((150, 16, 350, 236), 164, 51, 272, 299), ((0, 0, 125, 250), 0, 0, 150, 400),
                  ((375, 0, 500, 250), 450, 0, 150, 400), ((127, 0, 145, 250), 150, 0, 300, 400)]),
    "Eredivisie": (587, [((0, 0, 500, 266), 41, 42, 500, 266)]),
    "LaLiga": (750, [((0, 1, 369, 371), 0, 0, 369, 370), ((71, 400, 291, 521), 429, 103, 321, 175)]),
}


def star(x: int, y: int) -> float:
    x, y = x - 250, 144 - y
    angle = abs((math.atan2(x, y) * 5 / math.pi + 1) % 2 - 1) * math.pi / 5             # from the nearest point's
    return 140 * math.cos(math.radians(72)) - math.hypot(x, y) * math.cos(math.radians(72) - angle)


# What the disc's has there and the file has not: the colour, and how far inside its edge a pixel is.
UNDER = {
    "7A": ((255, 222, 0), star),
    "89": ((255, 255, 255), lambda x, y: max(117 - math.hypot(x - 251, y - 118),
                                             min(y - 180, x - 326 + .953 * y, 486 - 1.045 * y - x))),
    "92": ((255, 255, 255), lambda x, y: (293 if x < 305 and y < 307 else 234) - math.hypot(x - 293, y - 293)),
    "Eredivisie": ((255, 255, 255), lambda x, y: 347 - y),
}
SHORT = "54"                                                # whose white ground ends before its outline does
# Where the name under the symbol could not be read, or the game writes it: the size and the rows to keep.
SYMBOL = {
    "Premier League": {32: 341, 64: 341}, "World Cup": {64: 470}, "UEFA EURO": {64: 400},
    "Champions League": {64: 876}, "Europa League": {64: 330, 128: 482},
    "Africa Cup of Nations": {64: 520}, "Asian Cup": {64: 285},
}
# Those of the leagues that are on the disc: the entry of E_TEXT.AFS and the picture's number.
ON_DISC = {"Serie A": (224, 0x4ED5), "Eredivisie": (233, 0x4EE1), "LaLiga": (235, 0x4EE3)}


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
    kinds = [(language, WIDE.get(name, 500)) for language, name in left]
    for language, wide, at in [(*kind, at) for kind in dict.fromkeys(kinds) for at in range(0, kinds.count(kind), 50)]:
        names = [name for kind, (_, name) in zip(kinds, left) if kind == (language, wide)][at:at + 50]  # it takes no more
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


def pieces(picture: tuple):
    """The pixels of each loose piece of it."""
    width, height, rgba = picture
    seen = bytearray(width * height)
    for start in range(width * height):
        if seen[start] or rgba[4 * start + 3] <= 24:
            continue
        seen[start], piece = 1, [start]
        for i in piece:                                     # which grows as it goes
            for j in (i - width, i + width, i - 1 if i % width else -1, i + 1 if (i + 1) % width else -1):
                if 0 <= j < width * height and not seen[j] and rgba[4 * j + 3] > 24:
                    seen[j] = 1
                    piece.append(j)
        yield piece


def without_loose(picture: tuple, fewer: int, left: int, top: int, right: int, bottom: int) -> tuple:
    width, height, out = *picture[:2], bytearray(picture[2])
    for piece in pieces(picture):
        if len(piece) < fewer and all(left <= i % width <= right and top <= i // width <= bottom for i in piece):
            for i in piece:
                out[4 * i + 3] = 0
    return width, height, bytes(out)


def without_white(picture: tuple, first: int) -> tuple:
    """What it would be on white is all there is of it, from that row on."""
    width, height, out = *picture[:2], bytearray(picture[2])
    for at in range(4 * width * first, len(out), 4):
        *colour, alpha = out[at:at + 4]
        dark = 255 - min(colour)
        out[at:at + 4] = bytes((*(255 - (255 - c) * 255 // (dark or 255) for c in colour), alpha * dark // 255))
    return width, height, bytes(out)


def with_ring(picture: tuple, first: float, last: float) -> tuple:
    width, height, out = *picture[:2], bytearray(picture[2])
    for i in range(width * height):
        if first < math.hypot(i % width - width / 2, i // width - height / 2) < last:
            gold = 255 - out[4 * i + 2]
            out[4 * i:4 * i + 3] = bytes(grey + (255 - grey) * gold // 255 for grey in (139, 133, 135))
    return width, height, bytes(out)


def under(picture: tuple, colour: tuple, inside) -> tuple:
    """That colour under it, where inside(x, y) is not below 0."""
    width, height, out = *picture[:2], bytearray(picture[2])
    for i in range(width * height):
        alpha = out[4 * i + 3] / 255
        if alpha < 1 and (part := min(1, max(0, inside(i % width, i // width) + .5)) * (1 - alpha)):
            out[4 * i:4 * i + 4] = bytes(round((c * alpha + k * part) / (alpha + part)) for c, k in
                                         zip(out[4 * i:4 * i + 3], colour)) + bytes([round(255 * (alpha + part))])
    return width, height, bytes(out)


def grounded(picture: tuple) -> tuple:
    """White under whatever its outline encloses."""
    width, height, rgba = picture
    around = bytearray(width * height)
    outside = [i for i in range(width * height) if (i % width in (0, width - 1) or i // width in (0, height - 1))
               and rgba[4 * i + 3] < 200]
    for i in outside:
        around[i] = 1
    for i in outside:                                       # which grows as it goes
        for j in (i - width, i + width, i - 1 if i % width else -1, i + 1 if (i + 1) % width else -1):
            if 0 <= j < width * height and not around[j] and rgba[4 * j + 3] < 200:
                around[j] = 1
                outside.append(j)
    return under(picture, (255, 255, 255), lambda x, y: 1 - 2 * around[y * width + x])


def three_by_two(picture: tuple, first: int) -> tuple:
    """It from that column on, as wide as a flag of the disc's; what it has not is as its edge is."""
    width, height, rgba = picture
    columns = [min(max(first + x, 0), width - 1) for x in range(height * 3 // 2)]
    return len(columns), height, b"".join(rgba[4 * (y * width + x):4 * (y * width + x) + 4]
                                          for y in range(height) for x in columns)


def ball(picture: tuple, small: tuple) -> tuple:
    """The Eredivisie's, grey in the file: each of its pieces has a colour of its own on the disc."""
    width, height, out = *picture[:2], bytearray(picture[2])
    for piece in pieces(picture):
        if max(out[4 * piece[0]:][:3]) - min(out[4 * piece[0]:][:3]) < 16:
            x, y = (sum(part) / len(piece) for part in zip(*((i % width, i // width) for i in piece)))
            at = 4 * (128 * int(19 + y * 90 / 347) + int(x * 128 / 587))
            for i in piece:
                out[4 * i:4 * i + 3] = small[2][at:at + 3]
    return width, height, bytes(out)


def as_on_disc(key: str, picture: tuple, small: tuple = ()) -> tuple:
    """The file's picture, set right; `small` is the league's that the disc has."""
    if key in LOOSE:
        picture = without_loose(picture, *LOOSE[key])
    if key == SHORT:
        picture = grounded(picture)
    if key in CUT:
        picture = three_by_two(picture, CUT[key])
    if key in CLEAR:
        picture = without_white(picture, CLEAR[key])
    if key in RING:
        picture = with_ring(picture, *RING[key])
    if key in PARTS:
        side, parts = PARTS[key]
        picture = redrawn.together(side, [(redrawn.cut(picture, *box), *where) for box, *where in parts])
    if key == "Eredivisie":
        picture = ball(picture, small)
    if key in UNDER:
        picture = under(picture, *UNDER[key])
    return large.toned(picture, small) if small else picture


def main(image: str, game: str) -> int:
    mod = os.path.join(game, "mods", NAME)
    if os.path.isdir(os.path.join(mod, "textures")):
        return 0
    official, sharper = ({line.split("|")[0]: tuple(line.split("|")[1:]) for line in lines.split("\n") if line}
                         for lines in (PICTURES, SHARPER))
    pictures = {**official, **sharper}
    print("\nThe mod '%s': taking its pictures from Wikipedia (15 minutes, the first time)..." % NAME, flush=True)
    try:
        missing = take(list(pictures.values()))
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print("It stopped (%s). The next build goes on from there." % error)
        return 1
    with tempfile.TemporaryDirectory() as folder, iso9660.Iso9660.open(image) as disc:
        crests, logo, own, ready = (os.path.join(folder, name) for name in ("crests", "logos", "own", "mod"))
        for part in (crests, logo, own, ready):
            os.mkdir(part)
        drawn = {}                                          # the competitions', by the names logos.py knows them by
        for key, picture in pictures.items():
            if picture in missing:
                print("  Wikipedia no longer has that of %s: the disc's stays." % key)
                continue
            path = os.path.join(own if key in sharper else crests, key + ".png")
            if len(key) < 4 and key not in {SHORT, *LOOSE, *CUT, *CLEAR, *RING, *PARTS, *UNDER}:
                shutil.copyfile(taken(*picture), path)
                continue
            with open(taken(*picture), "rb") as source:
                one = emblems.read_png(source.read())
            small = ()
            if key in ON_DISC:
                entry, number = ON_DISC[key]
                small, _ = redrawn.picture(redrawn.entry(disc, "E_TEXT.AFS", entry), number)
            one = as_on_disc(key, one, small)
            if len(key) < 4:
                emblems.write_png(path, one)
                continue
            drawn[key] = one
            for side, rows in SYMBOL.get(key, {}).items():
                drawn["%s %d" % (key, side)] = redrawn.cut(one, 0, 0, one[0], rows)
        drawn.update((name, drawn[like]) for name, like in SAME.items() if like in drawn)
        composed, whole = redrawn.pictures(disc, drawn)
        for name, one in [*drawn.items(), *composed.items()]:
            emblems.write_png(os.path.join(logo, name + ".png"), one)
        whole.update((large.texture(*which, True), how) for which, how in redrawn.others(disc).items())
        name, model = relief.cup(redrawn.entry(disc, "0_TEXT.AFS", 724))
        with open(os.path.join(logo, name + ".model"), "wb") as file:
            file.write(model)
        disc64, disc32 = (redrawn.emblems(redrawn.entry(disc, "0_TEXT.AFS", n), side) for n, side in ((466, 64), (464, 32)))
        finer = {}
        for key in sharper:
            path = os.path.join(own, key + ".png")
            if os.path.exists(path):
                finer[tuple(large.texture(logos.woven(pixels, side, side), palette, side)
                            for (pixels, palette, _), side in ((disc64[key], 64), (disc32[key], 32)))] = path, disc64[key][2]
        with contextlib.redirect_stdout(None):              # they would say where: a folder about to go
            emblems.main(crests, os.path.join(ready, "emblems.bin"))
            logos.main(logo, os.path.join(ready, "logos.bin"))
            large.main(crests, logo, ready, finer, whole)
        shutil.copytree(ready, mod, dirs_exist_ok=True)     # over one from before large.py
    print("It is off: turn it on in the game, ESC, Mods.")
    return 0


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    sys.exit(main(*sys.argv[1:]))
