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

Alt+Enter switches between a window and fullscreen.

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
  emblems.bin       optional: the clubs' own crests, made from your pictures with
                    games/pes5/tools/emblems.py in the source
  logos.bin         optional: the competitions' own logos, made from your pictures
                    with games/pes5/tools/logos.py in the source
  *.log             what the last run did (useful in a bug report)

Building again after an update replaces pes5.exe and this file, nothing else.
