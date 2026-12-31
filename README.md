# Pro Evolution Soccer 2026

## [DOWNLOAD HERE](https://github.com/AbernathyXVII/Pro-Evolution-Soccer-2026/releases/latest/download/Pro-Evolution-Soccer-2026-Installer.zip)

An unofficial, fan-made PC port of *Pro Evolution Soccer 5* for PlayStation 2. The game's program is translated from the
PS2's machine code to C++ and compiled for Windows, so it runs without an emulator.

**There are no game files here**: no disc image, no game code, translated or not, no pictures, sounds or music. You need
your own copy of the game, a disc image (ISO) made from your PS2 disc: the European one in English, French, German and
Spanish (SLES-53544). What the tools take from it stays on your PC.

## What works

- A launcher asks for your disc image the first time, and for the language. It takes only the right disc, and without it
  the game does not start.
- Texts and commentary in English, French, German and Spanish. In Italian too, if you also have a disc image of the
  Italian release (SLES-53545): choose ITALIAN in the launcher, and it copies what it needs from there. To change the
  language later, press ESC and choose PES 5: the game's own menus no longer ask for it.
- Every mode but the network one: single matches, Master League, League, Cup, Training, Edit and the options.
- 30, 60 or 120 pictures a second at the same game speed, drawn by the graphics card with Vulkan.
- Wide screens up to 21:9, which show more of the pitch instead of a stretched picture.
- Finer details, off until you choose them (ESC, then Details): sharp letters in the menus and during a match, grass
  that keeps its grain in the distance, smooth edges, whole goal nets. The game's own textures and colours stay as they
  are. HD text, the row below Details, turns the sharp letters alone on or off.
- The real names of the competitions, clubs and stadiums.
- Mods: folders in `mods`, beside the program. ESC in the game, then Mods, turns each on or off; the game asks first,
  because it starts again. One is there from the start, off until you turn it on: *Official crests and logos*, the clubs'
  and the competitions' own. With it the clubs' crests, the logos, the flags, the trophies and the award banners are up
  to eight times finer than the disc's. Their pictures are not in this repository: the build takes them from Wikipedia.
- Every save, from Master League to replays and formations, goes in the folder `save` beside the program, as plain files.

## Build the game from your disc

The download is an installer, not the game, which would hold the disc's program: each player builds their own.

You need Windows 10 or 11 (64-bit), a processor with AVX2, a graphics card with a Vulkan 1.3 driver, 10 GB of free space
(most of it for the compiler) and your disc image. You also need three free programs. These commands, in a PowerShell
window, install them:

```powershell
winget install Python.Python.3.13
winget install Git.Git
winget install Microsoft.VisualStudio.2022.BuildTools --override "--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
```

Then:

1. Extract the installer, the download at the top of this page. The folder in it, `PES2026`, can go anywhere with a
   short path, such as `C:\`.
2. In that folder, drop your disc image on `build.bat`, or double click it and choose the image. If Windows warns about
   a file from the Internet, choose *Run*, or *More info* and then *Run anyway*.
3. Wait. It took 25 minutes on the PC it was tried on, and a slower one can take over an hour. If it stops, start it
   again: it goes on from there.
4. The game is in the new folder `PES5`. Run `pes5.exe`; the `README.txt` beside it has the controls. You can play while
   the build goes on for sixteen minutes more, the first time, with the pictures of the mod.

**Don't share `pes5.exe`: it holds the game's program, translated.**

To update the game, extract the new installer over the old folder and build again: only what changed is compiled. Your
saves and settings, in the folder `PES5`, stay as they are. A `git clone` of this repository, updated with `git pull`,
does just as well.

## What is here

- [engine/](engine) is [ps2-port-engine](https://github.com/danielgomesvieira2000/ps2-port-engine) by Daniel Gomes
  Vieira, with changes: the translator, and what stands in for the console on the PC.
- [games/pes5/](games/pes5) is what belongs to this port alone. [FINDINGS.md](games/pes5/docs/FINDINGS.md) tells how the
  game works inside and what has been tried.

## Licence and trademarks

This port's own code and notes are under the [MIT licence](LICENSE), and `engine/` is under its own
[MIT licence](engine/LICENSE). Neither covers the game itself, which belongs to its owners.

This project is not affiliated with, endorsed by or sponsored by Konami, a club or a competition. *Pro Evolution Soccer*
and the names, crests and logos of the competitions, clubs and stadiums belong to their owners.
