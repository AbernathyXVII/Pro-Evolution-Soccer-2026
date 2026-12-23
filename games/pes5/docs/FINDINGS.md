# Pro Evolution Soccer 5: findings

What the binary revealed, as it is learned - the compiler (the ELF's
`.comment` section), middleware (RCS `$Id:` strings), the SDK version, the VU
regions, and then each subsystem the port had to understand (its menus, its
camera, its streaming, ...), with the addresses and how they were found.

## Translations kept by hand

Several overlays load different code at the same addresses (the front end's
0x008B2778-0x008B4A60, for one), and `port.py` lifts run-time code from the last
RAM dump only. Regenerating therefore replaces a translation that was right for
another screen, and it deletes anything edited in `build/port/generated/`. The
46 functions lifted or corrected by hand up to 2026-12-18 are in
`src/lifted/manual_*.cpp`, which generate() leaves alone, and `config/names.csv`
says where each came from. Like the rest of `src/`, those files hold the game's
code and stay out of Git. A hand fix goes there, never into `generated/`.

## Memory card

Before its first save PES 5 asks mcserv's getentspace (procedure 0x12) how
many entries "/" has free. Until 2026-12-23 the host refused it (-5), and the
game showed "Space Req'd" with Retry and Cancel. Answered, the game creates
`BESLES-53544PES5OPT/` with `icon.sys` and a 1,250,304-byte option file, then
shows the Konami and JFA logos.

The option file it writes is all zeros. The buffer it sends (EE 0x00612040)
is never filled, before or after the save. `icon.sys` names an icon file,
`icon_view`, that is never written. Whether a first save should look like that
is not known yet. Started again with that card, the game finds the folder and
takes a path not yet translated (0x00217BC0).

## Intro movie

After the Konami, JFA and adidas screens the game looks up `PES5PAL.PSS`. It
reads the movie with the CD streaming calls (sceCdSt*, cdvdfsv's N-command 9).
The host does not implement them and answers with zeros, so the game waits
forever in the loop at 0x00136AE0. The host already has the IPU that would
decode the movie.
