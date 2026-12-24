# Pro Evolution Soccer 5: findings

What the binary revealed, as it is learned - the compiler (the ELF's
`.comment` section), middleware (RCS `$Id:` strings), the SDK version, the VU
regions, and then each subsystem the port had to understand (its menus, its
camera, its streaming, ...), with the addresses and how they were found.

## The executable, translated whole

Until 2026-12-24 the port translated only what a run had reached. A run
stopped at the first function without a translation. The next generate()
lifted that function from the executable, with the direct calls of recently
reached code (one hop, at most 36). So each discovery cycle got a few
functions further, and every cycle booted the game and played the intro
movie again. In cycles 435 to 514, 128 of the 131 functions found were
already in the analysis' database: `lift.py --emit` had never run on the whole
of it.

Now it has: `lift.py --game games/pes5 --emit --jobs 2` (one hour) lifted 9,788
of the 9,797 functions and checked 8,750 against the original (78% of the
code). 1,033 are emitted marked NOT VERIFIED (most are untestable: the
original leaves the program or loops for ever in the test memory). Nine are
refused: VU0 flag registers, vlqi/vsqi, tlbwi, a branch in a delay slot.
lift.py leaves out the 23 that `src/lifted/manual_*.cpp` translate by hand.
2,432 functions were translated by both. 135 differ in text, from where one
function ends and the next begins, or from VU0 macro runs. The order of first
calls kept every function of the run before. 10 of 2,722 neighbours
changed places.

The build takes 225 s and pes5.exe grows from 6.7 to 18 MB. The same test then
runs to frame 4800 without a stop, through 2,805 functions. From frame 3550 the
title screen shows "PRESS ANY BUTTON". Before, runs stopped about ten frames
after the movie. Runs now stop only in code from RAM (overlays) and at the
nine refused functions.

## Translations kept by hand

Several overlays load different code at the same addresses (the front end's
0x008B2778-0x008B4A60, for one), and `port.py` lifts run-time code from the last
RAM dump only. Regenerating therefore replaces a translation that was right for
another screen, and it deletes anything edited in `build/port/generated/`. The
46 functions lifted or corrected by hand up to 2026-12-18 are in
`src/lifted/manual_*.cpp`, which generate() leaves alone, and `config/names.csv`
says where each came from. Like the rest of `src/`, those files hold the game's
code and stay out of Git. A hand fix goes there, never into `generated/`.

Until 2026-12-24 the host ran a translation made from RAM on whatever code was
at its address. Codex's eleven at 0x008B2778-0x008B4A60 came from two RAM
captures (2026-11-11 and 2026-11-12). Earlier screens and the intro movie hold
other code there, and ran them anyway: 0x008B3BB0's was a bare return where an
earlier screen has a 408-byte function. Now dispatch.cpp keeps the bytes each
translation from RAM was made from (`ps2host::CodeCheck`), and the host
compares them at every call. Other code there stops the run: "whose code is
not the code its translation was made from". An address where screens hold
different code is a hand file with one translation per code, each with its
bytes. Code that is none of them stops the run with "unrecognized overlay code
at 0x...", and the discovery cycles add a translation of the code in the stop's
RAM. 0x005D97D0 is one outside the front end: two modules load different code
there.

The menu after the title screen loads its code at 0x008E9800-0x008EC000. An
earlier screen, which Codex captured on 2026-11-10, has other code there.
generate() lifts such code from the sections that build/port/runtime-code
keeps, one per function, starting at its address. It used to take the first
section that held the address, in file-name order. So the menu's
0x008EAFE0-0x008EB0E8 (264 bytes) re-translated the earlier screen's
0x008EB060 with the menu's code (cycle 524). Now a function's own section comes
first (port.covering_sections). Where both screens have a function at the
same address, each keeps a variant in a hand file. The discovery cycles undo
what passo_ram.py added to the cache if it would change another translation,
then make the new function a hand file (cycles 516 and 524).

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

After the Konami, JFA and adidas screens the game looks up `PES5PAL.PSS`
(73,957,380 bytes, 90 seconds). It reads the movie with the CD streaming calls
(sceCdSt*, cdvdfsv's N-command 9). Until 2026-12-24 the host answered them with
zeros, and the game waited forever in the loop at 0x00136AE0. Now `CdStream` in
cdvd.cpp serves them: the drive fills the ring ahead of the reads, and a read
gets a ring's worth at most.

The player has two threads. The main thread (1, priority 21, its loop at
0x001352B0) reads 64 KB at a time with a blocking sceCdStRead, demuxes, and
feeds the sound to sdrdrv. Every turn, F_00135DC0 asks where the SPU2 plays
(sceSdRemote BlockTransStatus, an RPC). The decoder (thread 16, priority 41,
entry 0x00137E40) runs only while the main thread waits. It keeps two pictures
(base+0x53CE8C), and the vertical-blank handler 0x001341C0 shows each over two
fields. If the stream stalls for 0x8000 ticks of timer 0, the player ends the
movie.

Three things in the host kept the decoder from running, and the screen black:

- GS CSR's FIELD bit flipped at every read. The player waits for the other
  field (0x001340F0) right after the vertical-blank handler read it, and it saw
  the same field forever. FIELD now follows the count of vertical blanks
  (devices.cpp).
- With --fast-disc a stream read was answered at once. It now takes the drive's
  time at any disc speed (cdvd.cpp).
- An RPC that a module serves was answered at once, so the main thread never
  gave way while it waited for sdrdrv. The decoder ran only during the CD's
  reads, about one picture every four vertical blanks, until the stall check
  ended the movie. A module's answer now comes after a 50 µs round trip
  (iop.cpp). In virtual time, the thread that runs meanwhile has its slice end
  at that moment (threads.cpp).

With these fixes the movie plays: 1,461 vertical blanks from its start, none
without a picture (cycle 434). Played to frame 4800 it takes 124 s of a run's
150, so the discovery cycles press START at frame 3500. Any button skips the
movie after 11 pictures.

At its end the player turns VBLANK_START off and removes its handler. It turns
VBLANK_START back on only if two things hold: the interrupt was already on when
the player started (what _EnableIntc returned then), and another handler is
left (what RemoveIntcHandler returns). The host returned 1 and 0, so the game's
own handler stopped. That handler, 0x0014A2B0, counts at gp-0x5dc0, and the
frame loop (0x0013DCD0) waited for that counter forever on a black screen. Now
the host answers as the kernel does: _EnableIntc and _DisableIntc say whether
the state changed, and RemoveIntcHandler says how many handlers are left. The
DMAC calls do the same.

The round trip also lets the system threads' idle counter run during boot. That
is thread 5 (0x0015EC90, priority 8): while the main thread waits, it counts at
0x0034EB90 until 0x0015F8A8 stops it.

The player's code is an overlay at 0x008B1870-0x008BC1D0, where other screens
load other code. Run with those screens'
translations, the decoder returned to address 1 (0x008B3908's epilogue pops
another frame). See "Translations kept by hand" for the byte check that now
stops such a call.
