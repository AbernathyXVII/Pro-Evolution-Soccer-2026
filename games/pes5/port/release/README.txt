Pro Evolution Soccer 5 for Windows
==================================

You built this game from your own disc, and it is for you alone: pes5.exe holds
the disc's program, translated. Do not share it. Anyone can build their own from
their own disc: https://github.com/AbernathyXVII/Pro-Evolution-Soccer-2026

It is unofficial and fan-made, not affiliated with, endorsed by or sponsored by
the game's publisher or developer. Its trademarks belong to their owners.

This is an ALPHA: expect bugs.


What you need
-------------

* Windows 10 or 11, 64-bit
* A processor with AVX2
* A graphics card with a Vulkan 1.3 driver
* The disc image the game was built from (SLES-53544: the European disc in
  English, French, German and Spanish). The pictures, sounds and everything else
  are read from it as you play.


Getting started
---------------

Run pes5.exe. The first time, the launcher asks for your disc image and your
language. It checks the image: Play works only with the right disc. From then on
the game starts straight away ("Launcher" in the settings, Esc, shows it again at
every start).

Italian is on another disc, SLES-53545. If you have an image of that one too,
choose ITALIAN: the launcher asks for it once, and copies its texts and commentary
beside the game.

To change the language later, press Esc, choose PES 5 and then Language: these
settings have it at once, the game from its next start. Its own menus no longer ask
for one.

Alt+Enter switches between a window and fullscreen. For fullscreen as a borderless
window, press Esc and choose it under Fullscreen. To leave the game, press Esc and
choose Quit game: it asks first.

Details, in the same settings, can be set to Improved: sharp letters, sharper grass
far away, smooth edges and whole nets, with the game's own textures and colours. It
asks more of the graphics card. HD text, below it, turns the sharp letters alone on
or off.

You can move this folder where you like, but not to Program Files: the game keeps
its saves and settings in it.


Controls
--------

A game controller works as a DualShock 2 (with rumble). Keyboard: arrow keys
the D-pad, X Cross, C Circle, Z Square, V Triangle, Enter Start, Backspace
Select, Q / E L1 / R1, 1 / 3 L2 / R2.


Files beside the executable
---------------------------

  pc_settings.ini   your settings, and where your disc image is
  save\             every save: options, competitions, replays, formations...
                    ("slot2" in it is the memory card in slot 2)
  I_*.AFS           optional: the Italian texts and commentary, from their disc
  mods\             the mods, one folder each (see below)
  *.log             what the last run did (useful in a bug report)

Building again after an update replaces pes5.exe and this file, nothing else.


Mods
----

Press Esc and choose Mods: there is a row for each folder in "mods". Turning one on
or off starts the game again, so it asks first. Save before.

"Official crests and logos" is there from the start, off: the clubs' and the
competitions' own, where the disc has made-up ones, and all of them, with the
flags, the trophies and the award banners, finer than the disc's. The build took
them from Wikipedia.
They belong to the clubs and to the competitions: do not share them.

A mod of your own can have these, the first two made from your pictures with the
tools in the source, games/pes5/tools:

  emblems.bin       the clubs' crests (emblems.py)
  logos.bin         the competitions' logos (logos.py)
  textures\         larger pictures (PNG) for any of the game's textures, each with
                    the name that PCSX2 gives to that one
