# Pro Evolution Soccer 2026

An unofficial, fan-made PC port of *Pro Evolution Soccer 5* for PlayStation 2. The game's program is translated from the
PS2's machine code to C++ and compiled for Windows, so it runs without an emulator.

**There are no game files here**: no disc image, no game code, translated or not, no pictures, sounds or music. You need
your own copy of the game, a disc image (ISO) made from your PS2 disc: the European one in English, French, German and
Spanish (SLES-53544). What the tools take from it stays on your PC.

## What works

- A launcher asks for your disc image the first time, and for the language. It takes only the right disc, and without it
  the game does not start.
- Every mode but the network one: single matches, Master League, League, Cup, Training, Edit and the options.
- 30, 60 or 120 pictures a second at the same game speed, drawn by the graphics card with Vulkan.
- Wide screens up to 21:9, which show more of the pitch instead of a stretched picture.
- The real names of the competitions, clubs and stadiums. Their crests and logos are not here: the tools in
  [games/pes5/tools](games/pes5/tools) make them from your own pictures.
- Saves are plain files in a folder beside the program.

## What is missing

**The game can't be built from this repository alone yet.** The tools translate the program from your disc, but 26 files
of corrections made by hand contain game code, so they are not published.

## What is here

- [engine/](engine) is [ps2-port-engine](https://github.com/danielgomesvieira2000/ps2-port-engine) by Daniel Gomes
  Vieira, with changes: the translator, and what stands in for the console on the PC.
- [games/pes5/](games/pes5) is what belongs to this port alone. [FINDINGS.md](games/pes5/docs/FINDINGS.md) tells how the
  game works inside and what has been tried.

## Licence and trademarks

This port's own code and notes are under the [MIT licence](LICENSE), and `engine/` is under its own
[MIT licence](engine/LICENSE). Neither covers the game itself, which belongs to its owners.

This project is not affiliated with, endorsed by or sponsored by Konami. *Pro Evolution Soccer* and the names of the
competitions, clubs and stadiums belong to their owners.
