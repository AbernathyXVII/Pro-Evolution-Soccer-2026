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

## From the disc alone

Until 2026-12-29 the game could be built on one PC only. Besides the disc it took files that hold
the game's code and so are not published: 26 files of functions lifted or corrected by hand up to
2026-12-18 (`src/lifted/manual_*.cpp`), the code that runs had found, as bytes of their RAM, and
the VU programs recorded from runs. Every byte of them is in the disc's executable or in one of its
overlays. So the repository has only the addresses, and `tools/build.py` makes the rest from the
player's disc:

- `config/found.csv` has the 274 function starts that runs, or a search, found and the analysis
  misses ("Function starts the analysis misses" below): 125 in the executable, 147 in 16 overlays,
  and two routines that the program copies to 0x80075000 and 0x80076000, with where from. port.py
  translates them NOT VERIFIED, like what a run finds.
- `tools/microcode.py` knows where the executable keeps the two images of microcode, and the 47
  addresses where their programs start. It follows what a run from each can reach, as the host's
  recorder does. The list it writes is the recorded one, byte for byte.
- `port/overrides.cpp` has 0x0010FCD0, the only function of the hand files that was written and
  not lifted: it installs an interrupt handler, and returns with an ERET.

The rest was not needed. 60 functions of the hand files are what lift.py makes today of the same
bytes. Ten were variants for the executable's own code at an overlay's address, which the host runs
with the translation of the original (FindCopy). Of the 472 translations made from RAM, 470 were an
overlay's code at its own address, where the host takes the overlay's translation first.

`lift.py --emit --unchecked` translates without checking: the executable and the 24 overlays take
seconds, not 4.6 hours. They were checked here, and build.py takes only the disc that has this
executable (its SHA-256 is in game.json).

Built like that from the repository's files and the disc image, with nothing else, it took 24 minutes
(two compile jobs). That game goes through the eight roads to their end, with the same functions as
the one built here before. Of the 3,442 pictures 3,436 are the same, byte for byte. The other six, menus of
the Master League, have seven points of difference, the edge of one letter in a moving line. It comes
from Besiktas, written another way since the same day: with the name as it was they are the same too.

## Overlays from OVER.AFS

The screens load their code from OVER.AFS, an uncompressed AFS archive of 35
entries. Each entry begins with a 0x80-byte header that is loaded with it:

| Offset | Field |
|---|---|
| +0x00 | "MWo3" |
| +0x04 | a number |
| +0x08 | the load address |
| +0x0C | the end of the code, relative to the load address |
| +0x10 | the size of the data |
| +0x14 | the size of the BSS |
| +0x18 | the end of the image (absolute) |
| +0x20 | the name |

The code runs from +0x80 to the end of the code. 24 entries hold code, 8.5 MB
in all against the executable's 2.7 MB; game.ovl alone is 3.57 MB. The other
11 hold only data. The overlays load at eight addresses, nine of them at
0x008B1000. PES 5 calls FlushCache(2) after each load (ten times up to the
menu), and that clears the host's call cache.

`tools/overlays.py` unpacks the overlays into `extracted/overlays/` and writes
an `overlays/<name>/game.json` for each, which game.json lists. Each is
analysed and lifted like the executable: `analyze.py --game
games/pes5/overlays/<name>`, then `lift.py --game games/pes5/overlays/<name>
--emit --jobs 2`. For the 24 overlays that took 3.6 hours and gave 19,735
functions, 15,941 of them verified (74% of their code). generate() gives each
overlay a namespace and a table. The host runs the function of the overlay
whose first 16 bytes are in memory at the address. Three function starts
begin alike in two overlays: 0x00886DA0 (formation, training_common),
0x008B1080 (training_free, training_situation) and 0x00A9D4D0 (leaguecup,
masterleague). There the host compares the whole function.

51 of the overlays' functions disagree with the original in the check: 47 in
one register, 4 in memory. They are emitted NOT VERIFIED, like the untestable
ones. The ones looked at begin where no function of that overlay does.
masterleague's 0x00AAA608-0x00AAA680 are the cases of a jump table, two
instructions each that branch into another function's code. game.ovl's
0x00B64640 pops a stack frame it never opened: the executable calls that
address for another overlay. Runs reach eleven of the 51: nine of the jump table's
cases, and game.ovl's 0x00C2F738 and 0x00C2F740, cases of another. Read against the
original they are right: only the check's memory, which is not the game's, made them
disagree. One function of https.ovl, 0x0091B4A0 (863
places a register jump can land), keeps MSVC at /O2 on its file for about an
hour. The game's build gives that file /Od, and two seconds are enough: only
NETWORK runs it.

build/port/runtime-code had kept 473 sections from runs. 425 of them are an
overlay's code, byte for byte, at their address. The others are BOOT.AFS and
11 captures of zeros. The boot reads BOOT.AFS whole to 0x008B0FB0: bootset.ovl
lands at its own address, and the code and data from 0x008B5500 run where they
are. That code is in no overlay. Neither are some functions of the executable
that runs found at an overlay's address (at 0x005D9590, SLES_535.44's bytes from
+0x4B2A0).

The executable's calls into an overlay's range are function starts in the
analysis of every overlay there. defaultdataset.ovl got one at 0x008EB0F0, in
the middle of 0x008EB060's loop, because the executable calls select.ovl's
function at that address. The analysis gave 0x008EB0F0 the loop body before it
as an out-of-line piece. lift.py ended that piece with a tail call to the
place where it runs on: the function's own start. So each iteration nested a
call, and the first run with the overlays crashed at the menu. Now lift.py
emits a goto there (2026-12-24). In the executable this changed only
0x002C89F8.

With 19 overlays, the run to frame 3800 calls the same 2,928 functions in the
same order as before. It also calls 11 more, each where the analysis begins a
function that a translation from RAM held whole. 394 of the functions it
calls run an overlay's translation. Before, 248 ran translations from RAM, 74
ran hand variants and 49 ran copies; now 5, 0 and 2 do. With all 24
overlays the run is the same, call for call.

The host looks in the overlays first, and compares a RAM translation's bytes
before it runs one.

## Memory card

Before its first save PES 5 asks mcserv's getentspace (procedure 0x12) how
many entries "/" has free. Until 2026-12-23 the host refused it (-5), and the
game showed "Space Req'd" with Retry and Cancel. Answered, the game creates
`BESLES-53544PES5OPT/` with `icon.sys` and a 1,250,304-byte option file, then
shows the Konami and JFA logos.

The option file it wrote then was all zeros, and `icon_view`, the icon file that
`icon.sys` names, was never written. With all the code translated the first save
is whole: an option file with data all through it, `icon.sys` and `icon_view`
(60,306 bytes). After a match with one setting changed, the game saves the file
again and 2 of its bytes differ: the setting, and a sum of the file's words at
0x1410.

At the next start the game reads the whole file, shows "Option file loaded" and
skips the user name. The match then has the match time (5 minutes) and the camera
(Wide) set before. The radar's colour, changed in the same pause menu, is back to
its default: the game does not put it in the file.

On the PC the card is a folder of plain files: `save/` beside the executable,
unless `save_directory` in pc_settings.ini names another place. Every save is in it:
the option file (with the edits and the settings), Master League, League, Cup, training,
replays and formations, each in a folder of its own, `BESLES-53544PES5` and its place in
the game's list (000 is No.1, 010 No.2). Slot 2's are there too, in `slot2/` (see "Two
players, two cards").

The formations' save is in the set-up menu before a match, under "Stock": a formation in use goes
to one of ten places there, and the first icon under "Data management" saves the ten, the second
loads them. Seen on both cards, loaded after a new start.

A card holds 8 MB, and the game refuses a save past them ("Insufficient space for save"): after 19
replays, though its list has 35 places. A folder does not fill up, so the space left goes down as a
card's but never under 2,000 KB, more than any save takes (the largest, the option file: 1,281). Seen
with 34 saves beside the option file, 12,700 KB: the last place took its save, where the game refused it
until 2026-12-29.

## Intro movie

After the Konami, JFA and adidas screens the game looks up `PES5PAL.PSS` (73,957,380 bytes, 90 seconds), or
`PES5NTSC.PSS` in the 60 Hz mode. It reads the movie with the CD streaming calls (sceCdSt*, cdvdfsv's N-command 9).
Until 2026-12-24 the host answered them with zeros, and the game waited forever in the loop at 0x00136AE0. Now
`CdStream` in cdvd.cpp serves them: the drive fills the ring ahead of the reads, and a read gets a ring's worth at
most.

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

Until 2026-12-27, 299 of its 2,250 pictures had blocks of 16x16 that belonged to
another one. After each macroblock (0x008B2338) and each symbol of a motion
vector (0x008B2804) the game's libmpeg, in title.ovl, reads IPU_TOP, the next 32
bits of the stream. When fewer have arrived the register says BUSY, and libmpeg
goes on with the first 32 - (BP & 31) of them. The host answered BUSY and zeros.
So, where the data given to the IPU ended just after a macroblock, 23 zeros
ended the slice there, and the rest of its row kept what the buffer had before;
the last bits of a motion vector could be read as 0 in the same way. The
pictures made from a wrong one carried it on, up to the next I picture. Now
IPU_TOP has the bits that are there (ipu.cpp).

It did not depend on time: the same pictures were wrong in virtual time and in a
window. To compare them with FFmpeg's decode of the same file, take them where
0x00138400 says that one is ready. The ring at base+0x53CE8C has the pictures,
their GIF packets, the next to write, how many are ready and how many there are.
A picture is 0x13C680 bytes, RGBA in macroblocks, one column after another, and
its number is at 0x004C1308.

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
another frame). Since then dispatch.cpp keeps the bytes that each translation
from RAM was made from (`ps2host::CodeCheck`), and the host compares them at
every call: other code there stops the run.

The main menu left alone for two and a half minutes goes back to the title's code
and plays the movie again. Until 2026-12-25 that stopped the run: "thread 16 left
its entry with return address 0x84888488". The player ends its two threads (15 and
the decoder, 16) with TerminateThread and DeleteThread, at 0x00134DE0. The host
ignored both calls: it answers 0 to a kernel service it does not know. So the two
threads ran on whenever the others waited, until the second movie was loaded over
their stacks. Now threads.cpp does what the two calls say, and the four roads below
call the same functions in the same order as before.

Looking for other services answered so found iPollSema: the kernel's number is
-0x46, and the host had -0x45. The vertical-blank handler 0x0012A600 uses it to
release the threads that wait in 0x0012A110. No run has called 0x0012A110, which
would have waited for ever. Of the services 1,073 runs used, five are still answered
0, all from the start-up: 0x02, 0x5B, 0x6B, 0x6F and 0x83.

The title screen left alone shows by turns the movie and scenes of an England-Italy
match, the teams' entrance or play, with the game's logo over them.

The game clears the screen once, before the movie. With `--frames-draw` that frame
is mostly not drawn, and the bars above and below the movie show old video memory.

## Sound

Until 2026-12-26 the game had no music and no commentary, and the intro movie was
silent. The host answered two calls of the IOP's modules wrongly:

- A module reads the numbers of its load options with `look_ctype_table` (sysclib's
  export 8), which gives the class of a character. The host gave the address of the
  table, as `get_ctype_table` (export 9) does. The game loads CRI's sound driver
  (CRI_ADX_Driver 9.44) with "thpri=39", "sdinit=0" and "spucore=1" (0x0038F330). It
  read none of them, so it mixed on the SPU2's core 0, and stopped for good when the
  intro movie stopped that core. All six modules of the disc that import export 8
  mask its value: sio2man, multitap_manager, padman, sdr_driver, CRI_ADX_Driver and
  AVE_TCP_31.
- The movie's player starts its sound with `sceSdBlockTrans(0, 0x13, 0x26AD0, 0x6000,
  0x26AD0)`. Mode 3, SD_TRANS_WRITE_FROM, begins at the address in the last argument.
  The host played mode 0 only.

Recorded with `--audio-wav` and compared with the disc, the movie's sound (PCM at 48 kHz
in PES5PAL.PSS) and a line of commentary (one of the 10,922 ADX files of E_SOUND.AFS)
have a correlation of 1.00000, and the menu's music one of 0.999 with track 16 of
0_SOUND.AFS (372 ADX files).

The game waits for the voices, too. In Edit, "Commentary name" has a sound test, and its
window closes when the driver says that the voice is over (0x0024DCC0 reads the stream at
0x0054EF00 + 4n). The driver said "playing" for ever, and the window took no more buttons.
And with the commentary a match takes its random numbers in another order, so its players do
other things. Four of the roads below lost their way and were timed again on 2026-12-26:
their tables have the new frames, and cycles 553-562 ran with the old ones. Then each road
ran twice: the same functions in the same order, the same memory at the end but for the times
of the save files, and the same pictures but one, the first that a run with `--frames-draw`
kept.

Until 2026-12-29 every stop of the game left the sound behind the picture for tens of seconds. Skipping a screen of
the intro was enough: the EE stands still for about 130 ms, the device plays silence, and the SPU2 then makes up at
once the time it missed. The ring between the two gave that back by playing half a percent faster. What is more than
30 ms over the target is now dropped, with a fade of 2 ms (engine, audio_ring.h; `SoundCatchesUpAfterAHitch`). After
such a stop the log says "69 ms of sound skipped after a hitch", and the sound is back at its 51 to 64 ms.

The settings panel has the volume of all that is heard, 0 to 100%, kept as `volume` in pc_settings.ini. The game's own
OPTIONS > Sound Settings has three more, for the commentary, the effects and the music.

## To the kick-off

The discovery cycles' run goes on from the main menu: × on MATCH (frame 4500)
and on Exhibition (4700), left at 4900 (the controller to the home side), then ×
at 5000 and every 200 frames to 8000 (Austria against Austria, kits, settings,
"Match start" near 6400).

After "Match start", 0x00141AB0 reads VU0's clip flag (cfc2 of vi18 after
VCLIPw). lift.py refused it as a flag register it does not model. vu0.py and
vu0.cpp now compute the flag as PCSX2 does: each VCLIPw shifts it six bits left
and sets the judgements of x, y and z against |w|, kept to 24 bits (5ac77df).

Cycles 547-552 then found 7 functions, and the run reached frame 10000 without a
stop. The players walked out, but from about frame 7540 the picture stood still
while the game kept drawing. The game reads its displayed picture back from the
GS a row at a time and makes the cross-fade to the kick-off from it
(sceGsExecStoreImage, 0x00101638: 512 rows of 512 PSMCT16S pixels from fbp
0x80). For each row it:

1. masks PATH3 in the row's VIF1 packet;
2. takes the row with a VIF1 transfer to memory (CHCR 0x100: DIR clear);
3. unmasks PATH3 by storing MSKPATH3 0 to VIF1's FIFO (the quadword at
   0x00344540).

The host walked the transfer to memory as VIFcodes. Those 64 quadwords of stale
memory, mostly UNPACKs, took the MSKPATH3 0 as their data. PATH3 stayed masked,
so the frame's copy to the display buffer was held from then on: a PATH3 packet
of 16 sprites. `--gs-trace-frame` shows this as "N PATH3 words held", growing by
524 a frame. Now the GS reads the rectangle out at TRXDIR 1, and the transfer to
memory copies it to MADR (97e1f5c). The cross-fade shows, and the kick-off
follows near frame 8000.

On the cycles' road the match then runs to 04:53 of the first half at frame
10000, without a stop. The run calls the same 7,184 functions in the same order
as cycle 552: the freeze hid only the picture.

## A whole match

Since 2026-12-25 the road plays the whole match and comes back to the main menu
(39,000 frames, then about 24 minutes a run, now about 5). × still goes every 200 frames, to 18800
and then from 19800 to 27600; the rest of it:

| Frame | Input | What it does |
|---|---|---|
| 6200-6320 | down 8 times, left | "Match Time" from 10 minutes to 5: the clock runs 18 times real time |
| 6400, 6600, 6800 | × | cursor back to the top, formation screen, "Match start" |
| 19400 | START | ends the first half's highlights, which loop, and opens "Half Time" |
| 19800 | × | "Begin the second half" |
| 35000, 35060 | START | ends the second half's highlights and opens "To Extra Time" (0-0); a fade does not hear it, so twice |
| 35200-35400 | down 4 times, × | "To Mode Select menu" |
| 35700, 35900 | up, × | "Yes" |

Cycle 553 stopped in the second half and translated 0x0027F370 and 0x001BFF14.
Cycles 554 and 555 ran to the end of the road: 8,868 functions and no stop. With the
sound the match is another one, 0-0 as well: 8,630 functions. With the stadiums' real
names it is another again, still 0-0: 8,750. The first 8 minutes of extra time (× on
"To Extra Time") use no function that this road does not. A picture now and then is
all black. With one every 20 frames from 29500 on, each of those falls between two
scenes: they are the game's own fades.

MATCH's other entries, Memorial Match and the two quick starts, are in "Options". Of
Network only the first pages were seen.

## The pause menu

START opens the pause menu in play. START again, or triangle, goes back to the
match. A second road opens it at frame 12700, with the ball out, and goes through
every entry, to frame 20560: 8,383 functions and no stop. It is a throw-in since the
stadiums have their real names, a goal kick of ours before; until the sound it was a
throw-in at 9500 (cycle 556).

| Frame | Entry | What the road does |
|---|---|---|
| 12740 | Formation Settings | opens its nine pages, Change Player to Controls |
| 14700 | Change Player | one substitution; its scene plays when the match goes on |
| 15340-17160 | Player Settings, Camera Type, Screen Settings, Sound Settings, Button Configuration, Command list | opens each; changes the camera (Wide) and the radar's colour |
| 18760 | Replay | greyed out with a dead ball: START opens the menu again in play; square saves the replay on the card |
| 19760 | Quit match | "To Mode Select menu": saves the options, then the main menu |

The row after Formation Settings is empty at a goal kick. A throw-in has "Select thrower"
there, which cycle 556 opened, and a corner "Select Kicker". Opened at
29500 on one of ours (8,681 functions by frame 30500), it put Vastic in
Ivanschitz's place, and Vastic took the corner.

Save Data's screen left the picture black. As they leave, the screens of
memorycard.ovl close the multitap's two ports (0x005D5530 calls mtapPortClose,
0x001546D8, mtapman's procedure 2). Two of its twelve calls (at 0x005D3168 and
0x005F3EAC) are repeated every frame until both ports answer 1, and the host did
not answer. Since 0f38df8 it does, as for mtapPortOpen.

"Quit match" shows a plain grey picture for one frame between black ones. The
game draws it: it takes its black cover off one frame before the grey background
behind it. Whether a console shows it too is not checked.

## Penalties

A third road plays MATCH > Penalties (12,900 frames, 6,323 functions, no stop).
× goes through teams, strips and settings to the list of kickers (6900). There ×
picks a kicker to move, and triangle (7100) goes to "Begin PK". Then every 200
frames left or right is held around square, and × skips the scenes. After nine
kicks it is 3-1. On "Result", down and × (12200) go to the main menu.

A whole match gets there too. After a goalless extra time, × on "To Penalties"
(43700) opens the same list, and the rest goes as above: 2-1 after ten kicks.
START (49400) ends the highlights and opens "Result". One run each opened "To Mode
Select menu", "Play again with different teams", "Match details" and "Individual
game records" (52,000 frames, no stop). "Play again with the same teams" is not
tried.

## Master League

A fourth road (40,400 frames, about 5 minutes) starts a career on an empty card,
saves it, plays its first match, saves again, goes back to the main menu and loads
it: 10,322 functions, and no stop. Before the sound, cycles 557 and 558 ran it.

| Frame | Input | What it does |
|---|---|---|
| 4500-4750 | down, ×, up, × | MASTER LEAGUE, New Game |
| 4850, 4910 | left, × | Player Settings: the pad's icon becomes a coach |
| 5070-5350 | directions, × | General Settings: 5 minutes, one star, Auto Save on |
| 5410-7050 | × | the default players, Arsenal, the film, retirements and newcomers; the other leagues' first weeks |
| 7370, 7410 | up, × | "OK" in the Topics window |
| 7490-7780 | right 7 times, ×, × | Save, in the first place |
| 8100-35050 | the pilot | the match of week 6, won |
| 37500-37700 | triangle 3 times, left, × | the Topics window again |
| 37850-38380 | right 7 times, ×, ×, up, × | Save, over the first one |
| 38600-38850 | right, ×, down, × | To Mode Select menu |
| 39200-39690 | × 4 times | MASTER LEAGUE, Load Data: the menu again, at week 7 |

The pilot is a fixed pattern of buttons that goes on from any Master League screen.
Every 1,800 frames it presses triangle three times, which goes back to the menu and
does nothing there, and left, from "Locker Room" to "To next match". Then it presses
× with left and right in pairs, and START twice now and then: it skips a scene, ends
the highlights, or opens and closes the pause menu. There is no square: in a replay
it opens Save Data, where × and triangle reach "Delete".

With the pad on the coach the computer plays our team, so the pilot can play a season:
one run a week. Each run loads the career (the cursor is then always on "Locker Room"
and no Topics window is open), goes to the next match, waits for Auto Save, and its
card starts the next run. In one long run the pilot gets lost: a Topics window with a
ticked warning does not close with triangle, and after a week without a match the
cursor stays on "To next week". For these runs it presses left only once, or it would
never reach "OK" in Pre-season match.

The default players' first season went this way from week 6 to its end, and on to week
11 of 2006, with no stop. After the last match (week 28) come the final table, the
awards, the cup's results, the points, the teams that go up and down, and Pre-season
match, where friendly matches can be put in weeks 37 to 44. The transfers of those
weeks follow. Then the game pays the year's salaries, saves in "Final week of season",
plays the first weeks of the other leagues and cups, and opens 2006 with the players'
growth. In 2006 the two teams that came down were in our division.

The real players (Match Mode's) went further. From week 22 each match was played in
four or five versions, and the one that left the most funds went on. A version is the
pilot with another rhythm: the same buttons a few frames later give almost the same
match. Arsenal won Division 2 on its last day without a defeat, and then its cup. Of
the five versions of the final one ended 2-0, two in extra time and two on penalties.
After the last match of a competition come the prize ceremony, which is ending.ovl's
code, and the points for the first place and for the best players. After the summer
Arsenal played the first five matches of 2006 in Division 1 and won three.

A test build then played whole seasons, to 2008. Its pad hook reads the screen, the
clock and the score in memory and presses what goes on. It leaves 300 frames to each
half and writes the score it was given before the end, so a match takes about 20
seconds. From the same saves:

| Results | What came |
|---|---|
| always won | the Division 1 cup (week 31) and title (week 34) of 2006, and in 2007 both again and the WEFA Championships |
| always lost | relegation: 2007 begins in Division 2, in week 6 |
| fourth in 2006 | the Championships' first group stage, weeks 1-6 of 2007 |
| third in the second group stage | the Masters Cup, from week 24 |
| a quarter-final drawn on aggregate | out on away goals; through in extra time; through on penalties |

One thing stopped, and it was ours: the last shot of the Division 1 ceremony, the team
behind the banner, stayed for good when nobody skipped it. The game builds a frame's
display lists in a ring of 768 KB (0x003FFF00 to 0x004BFF00). 0x00139350 makes room in
it and 0x00139710 ends each list with a MARK. That frame's 68 lists fill the ring, and
the game then waits for VIF1_MARK (0x10003C30) to pass the oldest. Our VIF1 never wrote
the register. The code waits on no other one that we leave out.

What the game does, seen on the way:

- Auto Save writes the career over its own place after each match. A new career has
  no place until it is saved once by hand. Until then the game says so after a match
  and asks whether to go on without auto-save.
- "To Mode Select menu" in a match's pause menu saves nothing. The career on the card
  stays as it was before the match, byte for byte.
- In Player Settings the coach is one press outwards: left on the home side, right on
  the away side.
- The calendar is a table in league_common.ovl: at 0x00976F90, ten rows of 45 weeks,
  each byte the fixture's number. Row 0 is Division 1 (weeks 1-15, 20-30, 32, 34-36),
  1 its cup, 2 Division 2 (6, 7, 9, 10, 12, 13, 15, 20, 21, 23, 24, 26-28), 3 its cup
  (11, 14, 22, 25, 31), 4 the transfer rounds, 5 the summer, 6 and 7 the WEFA
  Championships' two group stages (1-6; 10, 11, 13, 14, 21, 22), 8 its knockout (24, 25,
  29, 30, 33), 9 the Masters Cup (24-27, 29, 30, 33).
- The first two of Division 1 enter the Championships in the second group stage, the
  next four in the first. Two of each group go on. The third of a first-stage group and
  the last two of a second-stage one go to the Masters Cup, 16 teams with one more from
  each league.
- European ties are over two legs up to the final: away goals, extra time, penalties.
- Winning gives 8,000 PES for the Championships, 5,000 for the Masters Cup or Division
  1, and 3,000 for the Division 1 cup.
- The career's address is at 0x003ADA48. The week, from 0, is its byte 0x18AD7. A team's
  record is at 0x43A10, 0x55C bytes each, with the funds at +0x34. Byte 0x42139 is ours.
- In a match: the half at 0x0055D015 (2 and 3 extra time, 4 penalties), the goals at
  0x00CA0954 (home) and 0x00CA1098, the tie at 0x0056D860 (2: over two legs; +7 is 1 in
  the second; the first leg's goals at +8).
- Players change team in weeks 16-19 and 37-44, one round a week: up to five offers
  (transfer, loan, trade, a contract for a player without a team), answered when the
  week ends. Outside those weeks "Apply for transfer negotiations" is greyed out.
- Another club's offer for one of our players shows in Negotiation results. My Team
  answers it, with the cursor on "Refuse". Accepted, the next round said "Success" and
  the funds went up; with no answer it said "Breakdown". In the summer My Team also
  renews the contracts that end.
- In the summer "Regulate condition" becomes Team training: automatic, chosen for
  each player, or rest.
- Players retire from 36 on. When week 14 begins each has a chance of (age - 35) x
  20 %, less for ours who play often, and a club loses two at most (0x00AA6D50, from
  league_common.ovl's 0x00952D00, which advances the week and counts from 0). The low
  six bits of byte 0x1A in the player's record become 3, and the Topics window announces
  ours. They become 4 when the year turns: then he is 17 again (0x00A9D4D0). Of the 19
  who had a 3 in week 28 of 2005, all had a 4 in 2006.
- Data > Topics > This week's topics opens the week's notices again, after a load too.
- MATCH > Exhibition plays with the career's team (Load Master League Data).
- Funds below zero are GAME OVER at once, and nothing is saved: the menu that is left
  has Data, Load and To Mode Select menu. My Team does not let a team release players
  below 16.
- A half ends in two steps. 0x0055D054 counts its 7,500 frames down (0x00270C00), then
  0x0055D058 the stoppage time: 347 frames for two minutes at 18 times real time. Then
  game.ovl's 0x00C15A70 waits for a good moment. With the ball kept by one side out of
  the last third that takes 1,500 frames, and never more than 6,000. The whistle came
  10 frames after the stoppage time in one match and about 1,400 after it in another.

masterleague.ovl numbers its screens from 0 to 53. Four tables of functions close them
(0x00B21630), step them (0x00B21710), draw them (0x00B217F0) and open them
(0x00B218D0), and the menu's entries reach them through 0x00A9BCD0, those of the
Topics window through 0x00A9BBD0. Several share their functions. Runs have called those
of all 54; the last were 0x2C's, the retirement announcement.

Runs have called 1,535 of the module's 1,604 functions. Of the other 69, 40 are pieces
of other functions (a case of a switch, or an address where another module has one).
Each screen keeps its buttons in a table of 12-byte rows (button, repeat, function).
The rows whose function no run had called told which button to press next, and where.

Random buttons (fixed seeds) went through the menu's screens in both seasons and in
the summer, and through New Game with the default players, with Match Mode's and with
a team of our own (name, strips, supporters' colours, players).

## League and Cup

Seen on 2026-12-25: a League of six teams to its prize-giving and into season 2,
with its own cup; the Konami Cup with four teams, with two legs, and with groups
(eight teams), won once; saving, loading and deleting. No run stopped on code not
translated. The mode number, 0x0055CE4C, is 1 in League and 2 in Cup.

A fifth road (92,000 frames, about 9 minutes) starts a League and a Cup on an empty
card, plays the first match of each and loads the League again: 10,598 functions, and no
stop. Before the sound, cycles 559 and 560 ran it, with the same memory at the end but for
the times of the save files.

| Frame | Input | What it does |
|---|---|---|
| 4500-4870 | down twice, ×, up, × | LEAGUE, New Game |
| 4990-5610 | directions, × | General Settings: International League, half a season, six teams, 5 minutes, one star, Auto Save on |
| 5870-6330 | ×, ×, square, × | Team Select: Arsenal, the others at random, "OK" |
| 6920-7220 | right 3 times, ×, × | Save, in the first place |
| 7450-10310 | left 4 times, × | the first match; in its pause menu the team goes to the computer |
| 10360-39100 | the pilot, without directions | the match and Auto Save |
| 39160-39650 | triangle 3 times, right 4 times, ×, down, × | To Mode Select menu |
| 39950-41920 | the same, one down | CUP: the Konami Cup, knock-out, four teams, ours Austria |
| 42550-43200 | right twice, ×, ×, right, × | Save: the League's place is refused, the second one taken |
| 43450-46350 | left 3 times, × | the Cup's first match, given to the computer |
| 46400-89600 | the pilot | 1-1, extra time (69800), penalties (81800): 4-3 after ten kicks |
| 89700-90200 | triangle 3 times, right 3 times, ×, down, × | To Mode Select menu |
| 90500-91230 | up, × 4 times | LEAGUE, Load Data: the menu again, at fixture 2 |

What the game does, seen on the way:

- LEAGUE and CUP are two and three below MATCH. MODE SELECT starts on Load Data; New
  Game is above it.
- The settings list wraps both ways and skips the grey rows. × on any row goes to the
  first, "Proceed to Team Select"; only there does it go on.
- Team Select: × takes a team, × again places it, square fills the free places at
  random. One team can fill every place.
- The menu starts on Set formation in League, on Data in Cup. With Auto Save on and no
  place chosen yet, "To next match" asks to save first.
- A Cup cannot be saved over a League: "Cannot overwrite save onto a different type of
  data". The message closes by itself.
- Six teams in half a season play five fixtures. The league's ISS Cup comes in between:
  quarter final after the second, semi-final after the fourth, final after the league.
  The League gives 1500 PES, its cup 1000. "Go to the next season" resets the table.
- With Home & Away the final is still one match. A drawn knock-out match goes to extra
  time and then to penalties. Eight teams in groups play three matchdays, then
  semi-final and final.
- A first match also ran in Serie A (20 teams), in the International Cup (32, in groups)
  and in the African Cup, which was still at 0-0 in extra time when the run ended; and in
  a League and a Cup with every setting changed (no strip selection, no fatigue, no
  injuries, no Auto Save, club teams in the Cup).
- Two people can play a League or a Cup too: each has a team, and a number over the player in use.
- A team's row in the League table, from 0x007C333A, is 12 bytes: goals for and against
  (u16), won, lost, drawn, points (u8).

302 of leaguecup.ovl's 370 functions were never called. The screens looked at belong to
a mode 14, with qualifiers ("Semi-qualifier Rankings", "Asian qualifier play off"):
league_common opens them only when the mode number is 14. The main menu sets 0, 1, 2, 4,
5, 6 or 7 (select.ovl, 0x008EAD88-0x008EADE4), and no store of a constant 14 was found.
Two stores take the number from elsewhere (0x0024108C, 0x00263268), not followed.

In one extra time a computer-played forward stood still with the ball, an opponent in
front of him, for more than twelve minutes of the match clock. Whether the console does
the same is not known. The FPU's rules below are not the cause.

## Training

Seen on 2026-12-25: every entry of TRAINING, and all that its menus offer: Free Training
with its pause menu, the 25 situations, the eight challenges on their five levels, every
lesson of Beginner training and of Controls. One thing stopped, the dribbling challenge
from its third level on: see "Function starts the analysis misses".

A sixth road (25,800 frames, about two minutes) starts from an empty card and goes through
all five: 7,621 functions, and no stop. Before the sound, cycles 561 and 562 ran it, with
the same pictures and the same memory at the end but for the times of the save files.

| Frame | Input | What it does |
|---|---|---|
| 4500-4610 | down 4 times, × | TRAINING |
| 4850-6050 | × 5 times | Free Training: controller, Austria, General Settings, on the pitch at 6640 |
| 6800-6910 | right, × | a pass |
| 7010-7510 | START, down 4 times, ×, down twice, ×, × | in the pause menu "Training menu", "Free kick": the ball placed |
| 7670-8210 | START, down twice, ×, down twice, ×, START, square | "Select Kicker", another player, then the kick |
| 8410-8690 | START, up, ×, up, × | "To Mode Select menu", "Yes" |
| 8990-11570 | ×, down, ×, ... | Situation training: "Try different shots", "Long shot", scored |
| 11900-17170 | ×, down twice, ×, ... | Challenge Training, New Game: "Free kick - shoot" cleared with 1069 points, then Save Data |
| 17500-20530 | ×, down 3 times, ×, ... | Beginner training: "Score a goal!", the first lesson, scored |
| 20860-23090 | ×, down 4 times, ×, ... | Controls: "Dribbling", its first two pages |
| 23420-25340 | ×, down twice, ×, down, × | Challenge Training, Load Data: the second level is open |

What the game does, seen on the way:

- MODE SELECT always starts on Free Training. "Back to Mode Select Menu?" starts on No, and
  its Yes goes to the main menu, on TRAINING.
- Shoot, Free kick and the corners first ask where the ball goes. START does not open the
  pause menu there.
- The Master League's own team can train too: "Load Master League Data" is the last row of the
  team lists, and the card's cursor starts on the first Master League save.
- A challenge is cleared with 1000 points. That opens its next level, gives 10 PES and saves
  the option file without asking. Seven of the eight first levels were cleared; ball possession
  was not (750 points at best, with the ball kept for all of its 30 seconds). Above the first
  level only defence's second was cleared; the others were played to a "FAILED". Clearing the
  last level still missing, on a card changed for it, shows nothing more.
- "First things first" is pages of text, turned with right, with two questions at its end;
  both answers were given to both. The other lessons repeat their example until START. The
  last subject is a match that ends at the first goal.
- Controls has 27 lessons and 75 pages. A page waits for the buttons it shows, and after the
  last one the lesson starts over.

The challenge data is BESLES-53544PES5000, 36,864 bytes, in two blocks at 0x0 and 0x1400.
Each has a 12-byte header: the length of its data, the sum of its 32-bit words, and its type.
The second block's data goes to 0x01DC3C30: 40 bytes, one a level (challenge * 5 + level),
1 when cleared, and at file 0x1448 the rankings, 8 * 5 * 10 records of 48 bytes.

791 of training_common.ovl's 1,003 functions were called, 411 of training_challenge's 504,
246 of training_situation's 356 and 24 of training_free's 35, or more: a run's log names an
address once, with the module that is there at the first call. Only 21 of the others are
called by a function that ran. Eight of those wait for 0x002626D0 to return 1 and two for a
challenge of type 9, which none of the 40 levels is: they belong to a dribbling course of one's
own and its editor. Four share their address with a function of another overlay, so the logs
cannot tell. The last seven were not looked into.

The course of one's own is an extra of the PES-Shop (see "Options"). With it 29 more functions
of training_common ran, and 35 of training_challenge, six of the 21 among them.

Random buttons in Beginner training once left for NETWORK, and coming back from it the screen
stayed black. That is fixed: see "Options".

## Edit

Seen on 2026-12-26: every entry of Edit Mode and what its menus offer, but for PES 4's file.
One thing stopped, the window of "Commentary name": see "Sound".

A seventh road (59,000 frames, about four minutes) starts from an empty card and goes through
all of them. Cycles 563 and 564 ran it to its end: the same 5,449 functions in the same order,
the same pictures, and no stop.

| Frame | Entry | What the road does |
|---|---|---|
| 4500-4610 | | down 5 times, ×: EDIT |
| 4930-15300 | Edit player | Austria's Vastic: name, commentary name with its sound test, name on the strip, basic settings, positions, appearance (head, physique, boots, accessories), abilities, stars |
| 15420-18850 | Edit player, Other | a new player: copied from another, named, stocked, opened again, deleted |
| 18980-22110 | Register player | two players swapped in Austria, one put into a club |
| 22270-25360 | Edit team | Austria: a colour of the strip |
| 25520-36330 | Edit team | West Midlands Village: a substitution, the name, the shirt's design, letters on its chest, name and number on its back, the shorts' number |
| 36490-44390 | Edit team | its emblem from layers, another from pixels, the first one deleted; the flag; the stadium |
| 44630-47960 | Save data management | Auto Save off and on, save, load; PES 4's file and one on the second card are not there |
| 48140-49980 | Edit player number | two numbers |
| 50170-54230 | Edit stadium name, Edit league or cup name | two of each |
| 54460-58060 | Edit boots | the parts and one colour of the first type |
| 58140 | End editing | saves by itself, then the main menu |

What the game does, seen on the way:

- "End editing" saves the option file without asking if something changed ("Item up for
  revision"). Loading the option file throws away what was not saved.
- A menu's branch keeps its changes only from OK. Triangle goes to OK first, then asks "Delete
  modified data. Are you sure?".
- National teams have only Set formation and Strip, licensed clubs only Set formation and Stadium.
  A club without a licence has the name and the emblem too.
- "Other" holds the players made here. One without a name cannot be stocked. In Edit team it is
  not there.
- The commentary names' window shows [ \ ] ^ _ ` a b c after Z, in grey. The game writes 'A' + n
  in all of its 75 cells (0x00B7C230).
- The emblem editor reads the picture back from the GS when a layered emblem is stocked. With
  `--frames-draw` that frame may not have been drawn, and the emblem gets wrong colours; with
  every frame drawn they are right.
- "Edited data manager" copies from the option file on the card in slot 2: players, team names,
  one team, strips, emblems, logos, stadiums, leagues and cups (see "Two players, two cards").
- Circle in Register player searches: "All candidates", or "Advanced search" by name, position,
  height, age, foot, ability and special ability. "No players meet the search conditions" closes
  by itself.
- "PES Series Data Load" wants PES 4's option file. Without one mc_conv.ovl, which converts it,
  stops after its first two functions.

1,403 of edit.ovl's 1,565 functions were called. 70 of the other 162 compare two players for
the lists' Sort, one function for each order (0x00B89880 picks it).

Random buttons (fixed seeds) went through every editor, 12 runs at a time.

## Options

Seen on 2026-12-26: every entry of OPTIONS, the PES-Shop with each of its 18 extras bought and
tried, and what MATCH had left: Memorial Match and the two quick starts. Two things stopped, both
because the host refused a request to the IOP: PSP Data Link, and the way out of it and of NETWORK.

An eighth road (37,800 frames, a little over two minutes) starts from an empty card and goes
through all of them. Cycles 565 and 566 ran it to its end: the same 7,368 functions in the same
order, the same pictures, and no stop.

| Frame | Entry | What the road does |
|---|---|---|
| 4500 | MATCH, P1 quick start | Austria - Austria for a minute and a half, a replay saved, "To Mode Select menu" |
| 9625 | MATCH, Memorial Match | the message that slot 2 has no option file |
| 9625 | MATCH, P2 quick start | the home side only, then back: player 2 has no controller |
| 12280 | PES Data control | Auto Save off, save, load, PES 4's file that is not there, Auto Save on |
| 15285 | PES Data control | the replay renamed, copied to No. 2, the first one deleted |
| 18885 | PSP Data Link | Cancel, in again, back |
| 20145 | Button Configuration | defence and attack, two buttons swapped, Default, Load, one entry changed and saved |
| 22370 | Sound Settings | every row, saved |
| 23685 | Museum | the cups, the replay, the Memorial Matches (none), the credits |
| 29300 | PES-Shop | its two switches, a purchase without the points for it, OK |
| 30480 | Screen | moved, Default, moved and saved |
| 31425 | Language | the texts, then the commentary, to French and back |
| 35085 | NETWORK | its text, "Do you agree?" No, and the main menu at 36500 |

What stopped:

- PSP Data Link loads the SDK's USBPSPCM.IRX and starts it with SIF command 0x80000017 (0x002EB008,
  1 in the header's last word). The module gives the word back, and 0x002EAFC8 stores it at
  0x005B3CA4. The game waits for it 60 times half a second, then starts again, for ever. The host
  now answers as the module does (iop.cpp). No PSP is ever plugged in: the page asks for one until
  Cancel.
- On the way out 0x0011FDA0 stops and unloads each module it had loaded, with loadfile's procedures
  7 and 8, and asks again until the answer is not negative. The host refused them, and the picture
  stayed still, or black after NETWORK. Now loadfile.cpp answers.

What the game does, seen on the way:

- Memorial Match wants a card in each slot, with an option file each, and writes the result on both.
  Museum then shows it from the side of the card's owner. One was played to its result (see "Two
  players, two cards").
- Screen moves the picture on the television: 4 of DISPLAY's DX units a step, 2 of its DY. The host
  shows the whole frame wherever it is, so in the window nothing moves. The setting is saved.
- Camera Type has 13 entries (0x0026A3F0; the type is at 0x003811CA). The fifth, Bird's-eye, and the
  last, Player, are skipped until they are bought. Player also wants one person playing. The pause
  menu's "Tailing camera" needs no purchase, and is grey when only the computer plays.
- With "Display when PES are earned" and "PES Auto Save" off, a challenge cleared gives its points
  without the slip and without saving.
- The commentary in French, German and Spanish was recognised in the recorded sound (phrases 5740
  and 6353).
- Cup Gallery has 19 trophies. All of them were looked at, on a card changed for it.

The shop's extras, with their price in PES:

| Extra | Price | Where it shows |
|---|---|---|
| Players | 150 each | Edit, under "Other", "Master League Secret Players 1" |
| Teams | 1000 each | the classic teams, in MATCH |
| BGM, View stadiums | 100 each | two more entries in Museum |
| Ball Effect | 500 | General Settings: the ball leaves a trail in replays |
| Original dribble challenge | 500 | one more entry in TRAINING: a course editor, a target time, a ranking |
| Exhibition stadium | 500 | Free Training: its stadium can be chosen |
| Training ground, New stadium | 500, 2000 | one more stadium each: the list goes from 34 entries to 35 |
| Camera angle Bird's-eye, Player | 1500 each | Camera Type |
| ★★★★★★ | 1500 | the sixth level of difficulty |
| Double speed match | 2000 | pause menu, "Game speed" |
| Ball type | 3000 | General Settings: 9 balls |
| Hair style, Goal celebration | 3000 each | Edit player |
| ML league composition | 2000 | Master League, New Game: "Edit league" |
| ML starting points | 10000 | Master League, New Game: 5000 to 50000 points |

0x00246CB0(n) tells whether extra n of the shop's list is bought, and 0x00246A20 marks it. The table at
0x003A13D0 gives its bit in the first word of the structure that 0x004F17C0 points to. There the players
bought follow from +4, the cups won are at +0x18 and the points at +0x2C (at most 99,999).

The option file has the points in clear at 0x30, and the sum of the words in clear at 0x04. The block
that starts at 0x1410 (the sum of its encoded words, then its length, 0xD00) holds them again: the
extras at 0x1418, the cups at 0x1430, the points at 0x1444. A word is encoded as
(plain ^ 0x6C371625) plus a letter of a fixed text, one after the other. Test cards with 20,000
points and with every cup were made this way.

175 of select.ovl's 187 functions were called. Of the other twelve only 0x008F8FA0 has a direct
call, from 0x008F9824, and only 0x008F9340 is named by the module's code, at 0x008F9F04: both wait
for 0x002CD500 (the word at gp - 0x57A8) not to be 0. Not followed.

Random buttons (fixed seeds) went through OPTIONS in five runs without a stop.

## Two players, two cards

Since 2026-12-26 both work from a double click.

With two controllers plugged in, or more, the second is player 2's and every other device, the
keyboard too, is player 1's. `SeatSecondController` (dbc.cpp) looks once a frame, so the second can be
plugged in at any time, with Player Settings open too. If one of the two is unplugged, the other is
player 1's until it is back; then each has their seat again. The window built here sees XInput
controllers only (window.cpp).

When one goes in a match, the game itself pauses it (0x0026C820 looks at every frame) and opens
Player Settings. × there takes the one that is gone out of the match, and the computer plays in
its place; triangle leaves everything as it was, so the match pauses again until the controller is back.
The game listens to one player only until then, the one whose controller is gone. On the console
that is right. Here it would be always player 2, the seat left empty, and nobody could answer:
`ControllerGone` (overrides.cpp, 0x0026C620) makes that pause player 1's.
In the formation before a match the game waits for both, so there a second controller has to come back.

The card in slot 2 is `save/slot2/`, made empty at the first start: a friend's `save/` goes there
under that name. Until 2026-12-29 it was `save2/`, beside `save/`: one still there is moved.

Seen with two scripted controllers (`--press pad2:BUTTON@FRAME`), each choosing a team, a strip and
a formation:

- an Exhibition, one against the other and both on one side; the number of who paused is in the pause
  menu's title;
- Penalties to the result; a Cup match through half time, extra time and the shoot-out, and the next one;
- a Memorial Match to its result, written on both cards; the P2 quick start.

In the list of the kickers each of the two has to press triangle ("Exit"). × picks a kicker up, and the
next triangle only puts him down.

Seen with two cards: "Load all settings" in Player Settings reads both; a career goes to slot 2 with
"Change", and comes back from it; "Load Master League Data" takes a team from either; Edit copies from slot 2.

With the empty card there, some texts change: "No Option File found" where it was "Memory card
(PS2) not found". The roads of Edit and OPTIONS now show that one.

## The disc and the launcher

The disc is SLES-53544, for Europe: SYSTEM.CNF has VER 1.02 and VMODE PAL, and boots `SLES_535.44` (2,832,208 bytes, its
SHA-256 in game.json). Text and sound come in four sets, `E_`, `F_`, `G_` and `S_`: English, French, German and Spanish.
Italian is on another disc: see the next section.

Since 2026-12-29 a double click shows the launcher (engine, launcher.h) until it has the image of that disc. It refuses a
file that is no PS2 disc, another game's disc and a changed `SLES_535.44`, since the translated code fits that one alone.
The language chosen there is `pes5.language`. Scripted runs in all four went from the start to the Player Settings screen
of a match with their own words.

## Italian, from another disc

Italy has a release of its own, SLES-53545. It has this disc's files, but BOOT.AFS and the program (SLES_535.45) differ,
and Italian is its only language: `I_TEXT.AFS` and `I_SOUND.AFS`. Both programs know five languages, with the same tables.
So since 2026-12-29 the game speaks Italian with those two files laid over this disc (`Disc::AddFileFrom`).

- The languages' numbers: 0 English, 1 French, 2 German, 3 Italian, 4 Spanish. The one in use is at 0x004EAA58 for the
  commentary and at 0x004EAA5C for the texts; 0x001CD6C0 sets it and 0x001CD6A0 gives it. 0x00180A30 opens a language's
  archive, from the table at 0x003ACC70: at the start (0x001B1E6C), after the menu of the languages (bootset.ovl,
  0x008B2140) and after an option file is loaded (memorycard.ovl, 0x005FB2E8).
- The tables of the archives' entries have a column for each language: 0x0039FF50, 0x0039FCC0 (27 groups of texts) and
  0x0039E2E0 (276 pictures). I_TEXT.AFS has 303 entries, as many as E_TEXT.AFS, and 254 are the same bytes. Two pairs are
  the other way round (295 and 296, 299 and 300), as the tables say. The 8,363 texts have the same numbers. The commentary
  has 10,922 entries in each of the five languages, none of them empty.
- The competitions' real names change gender in Italian, and their articles with them ("nel Campionato WEFA" is "nella
  Champions League"): competitions.h has 26 pairs for it, first in its table. One text says Asian Cup where the
  English one says Africa Cup (66:26): that is the disc's own mistake, left as it is.
- The disc's root directory gives its size as the 1,342 bytes in use, not in whole sectors as the standard wants. A file
  added there went past it, and was not found, until disc.cpp raised it.

The first time ITALIAN is chosen the launcher asks for an image of that disc, checks its program and copies the two files
(323 MB) beside the settings. In the game's panel Italian can be chosen only when they are there.

Seen in Italian: the eight roads to their end, the seven leagues and the seven cups, the museum, 16:9, a save made in
English and one made in Italian, each opened in both. A match in Italian reads its commentary from I_SOUND.AFS alone.
Nobody has listened to it yet.

## The game does not ask for the language

It asked in two places, each with the four languages of its disc and never Italian. Since 2026-12-30 it does in neither
(overrides.cpp): the launcher and the panel (Esc, PES 5, Language) have all five, and a change holds from the next start.

- At every start, before it loads the option file (bootset.ovl, 0x008B1870). The question's step is at 0x008B5500, the
  row chosen at 0x008B5520 and the rows' languages at 0x008B4EE0: 0, 1, 2 and 4. Step 0 opens its window, and an answer
  leads to step 4. `LanguageQuestion` writes the language set in the first row and begins at step 4, so what an answer
  does is still the game's. The start is about five seconds shorter.
- In OPTIONS, in the last row. 0x00212A90 makes a menu's rows ($a1 their texts, $a3 how many), and there it makes eight.
  The cursor counts ten, from a table in select.ovl with a byte for each entry of the main menu (0x0090AA00), and skips
  rows 3 and 8, counted from 0. `MenuRows` takes one from both numbers: with the rows alone, the cursor still went to the
  one no longer there.
- An option file has the commentary's language it was saved with, and loading it sets that (from 0x005FA180).
  `SetLanguage` leaves it out, since nothing in the game could change it back.

A run with PS2HOST_NTSC_FIELDS, as the roads are, still has the question and the row.

The panel is in the language chosen there too, from the moment it is chosen: its own texts are in pc_menu_words.h, in the
engine, and this port's in panel_words.h. The launcher's window is in English.

## In the window, at the right speed

SetGsCrt (syscall 2) says which television the program draws for: mode 3 is PAL, 2 NTSC. Until
2026-12-26 the host gave every game NTSC's 59.94 fields a second. This disc starts in PAL and counts
on 50, so in the window it ran 20% too fast. The vertical blanks, the lines that timers and alarms
count and the IOP's vblank waits now follow the mode (`SetPalVideo`, threads.cpp).

The game asks for 50 or 60 Hz before it reads the card, so it asked at every start: "Current Video Mode : PAL(50Hz)".
"Set Video Mode to NTSC(60Hz)" calls SetGsCrt again and the game steps by 60ths: with 5-minute matches 400 frames move
the clock by 120 seconds instead of 144, 18 times real time in both modes. Since 2026-12-29 the game starts at 60 and
is not asked (frame_rate.h): 0x001CD700 sets the mode, and the prompt of bootset.ovl (0x008B3310) goes straight to the
step that "Start Game" leads to.

The scripted roads keep the old rate, and the prompt (`PS2HOST_NTSC_FIELDS=1`, kernel.cpp): their keys are placed by
frame number. At 50 a load takes fewer frames and the matches go another way. All eight ran once at 50 to their last
frame without a stop.

At 60 the same was seen again on 2026-12-29, with the roads' keys moved: a whole match, the pause menu with a replay
saved, penalties, a career's first match, a league's, the five kinds of training, Edit and OPTIONS, in 4:3 and in part
in 16:9. Nothing stopped. The picture has 448 lines there, not 512, and the opening film 288 of them, not 352; it
lasts as long as at 50, in time with its sound.

A double click now reads the disc as fast as the PC can (`SetFastLoadingDefault`), as every scripted run
has. `fast_loading=off` in pc_settings.ini gives the drive's time back. In virtual time, pressing × all the
way, "Match start" to the kick-off takes 21.6 seconds instead of 24.8.

## The graphics card draws

Since 2026-12-26 a double click opens the Vulkan window and the GPU draws the GS (`--window --gpu
--audio`, engine/docs/GPU.md). Without a Vulkan driver the log says so, and the window is GDI's and the
drawing the software renderer's, as before. In real time the opening film stays black there: seen on 2026-12-30, not
looked into.

The software renderer could not keep up with the close-ups before the kick-off, up to 140 ms a frame, and
the sound ran dry 5 to 19 times there. Now the window shows 50 pictures a second from the first logo into
the match, at 4x the resolution too. They come 21 ms apart at most (35 once, the first time a driver sees
the game) and the sound never runs dry. The match loads sooner too, 7.2 seconds of black instead of 10.4
(see "Black screens go by faster" for the rest).

The eight roads drawn by the GPU, 3,433 pictures, were compared with the software renderer's. Two things
differ in more than 0.1% of the pixels. One is loads and fades, where the old references draw only the last
four frames; they agree when every frame is drawn. The other is the thin frame of the emblem editor: a line
halfway between two pixels goes to the right one in software and to the left one on the GPU, and which the
PS2 takes is not known. Six things were wrong, all in the engine:

- The text of "Connect to network" was torn. A texture's memory was counted as so many bytes in a row, but
  it is laid out in pages and ends where the last one does (`Memory::EndBlock`).
- The background of the close-ups was sharp. The game marks the pixels out of focus by copying the
  picture's alpha onto itself with FBA on, which sets its top bit, then draws a blurred copy where that bit
  is set. The GPU ignored FBA.
- Dark splinters showed over shirts and shorts, and a wedge in a replay. The GS's Z is a whole number, tested
  and stored, and the GPU kept the fraction between two vertices'. This game's Z buffer has 16 bits, and in a
  close-up a whole player stands within 16 of it: what is drawn later must cover what was drawn before at the
  same Z. gs.frag now cuts the fraction. Some close-ups still have shorts showing through the hem of the shirt,
  the same in both renderers: the two have the same Z there and the shorts are drawn after.
- The window left out the bottom of the picture: it showed 448 lines at most, NTSC's, and this game draws 512.
- A column of coloured pixels stood at the left of the opening film. The film is in strips that start on a whole
  pixel, and a pixel n reaches from n - 0.5 to n + 0.5. Drawn at a higher resolution the first strip went from the
  middle of its pixel, and the other half kept what was there. A sprite with its sides on whole pixels has the whole
  of them now (`WholePixels`).
- The first start on a PC stood still for 47 seconds. The driver was compiling the whole shader, twice: it
  held 32 copies of the texture filter, one for each call. With the calls in loops it takes half a second.
  The port also names the seven blends the game uses (`SetGpuPipelineHints`), so their shaders are ready
  2.6 seconds after the start and no match waits for one.

SDL reads the controllers now, PlayStation's too. The two-seat cases (two players, one of them unplugged
and plugged in again, or gone for good) went again on it, with fake XInput pads. An Xbox One Elite 2 works,
plugged in before or after the start; no PlayStation pad has been tried, nor two real ones.

Fullscreen takes twice the game's rate where the screen has it, or the same: 120 or 60 Hz. With `vrr` on it stays at
the desktop's own. So it does as a borderless window, the panel's other choice (`borderless`): and there Vulkan is told
that the driver may not give the game the screen alone (VK_EXT_full_screen_exclusive), as it does by itself with a
window as large as the screen. While the game ran at 50 it took 100 Hz on a real 2560x1440 screen. That screen has a variable
refresh, so it follows the pictures while the game's clock tries to follow it (refresh_lock.h). The clock was meant to
give up after ten seconds, but the count started again whenever the screen's timing was lost, every second or two, and
the speed wavered by up to half a percent. The count now goes on across those losses. A simulated screen gave the same
log as the real one, and the test comes from it.

To look into one frame: `PS2HOST_CAPTURE_FRAME=N` in a `--gpu` run, then `--gs-replay` on its replay.bin,
with `PS2HOST_REPLAY_GPU=1` for the GPU, stopped at a primitive with `PS2HOST_REPLAY_STOP_PRIM`. Each takes
under a second.

## Lines on the boards, squares in the panels, finer details

Two faults showed in a match on a large screen (2026-12-30). The game draws both things the same way on the PS2; at its
own resolution they are less than a pixel wide, or hidden by the console.

- Lines of another colour ran along the advertising boards. Several boards share one texture, one above the other, and
  each board's polygon ends where its own picture does. The filter mixes the four texels around a point, so along that
  edge up to half of the colour came from the next board. A surface that is one tile of a texture now keeps to its own
  texels (`KeepToTiles`, engine/docs/GPU.md). A shirt or a head goes on from one tile into the next, and there nothing
  changes. Checked in 33 scenes: of 18,604 sides kept to their tile, 239 had the surface going on in another batch of
  triangles, which the rule does not see. There the picture moves by half a texel at most.
- Purple and green squares showed in the pause window and in the menus. The game draws with eight bits a channel and
  copies the picture to a display buffer that has five, with the GS's dithering on. The GPU cut the copy to five bits
  and did not dither, so a slow gradient came out in steps. The copy keeps its eight bits now. In close-ups with a
  blurred background, which the game makes by blending, some points are now one level in 32 brighter, or two: the
  blend loses nothing. The rest of the 3,442 recorded pictures did not change at five bits.

That copy is made in strips 32 pixels wide. Each used to be a draw of its own, and at a higher resolution a seam showed
between two of them, which made a thin line look broken every 32 pixels. They are one draw now, without seams.

"Details" in the settings panel (Esc or F9) is off (`original`) until the player chooses `improved`. It shows more of
what the game already holds and adds nothing of its own:

- The textures the game mipmaps, the pitch's above all, are filtered along the way they are seen (anisotropic, 16
  samples). The grass keeps its grain up to the far side instead of turning into one flat green, in the same colours.
- The picture is drawn twice as large again in each direction and averaged down. Edges are smooth, and thin things such
  as a goal's net or the pitch's lines are whole.
- The letters have sharp edges, in the menus and over a match (below). "HD text", the next row, turns this on or off by
  itself; until the player sets it, it goes as "Details" does.

Between the two the pitch's mean colour moves by 2 or 3 levels in 255, and the panels do not change. There is no better
model of a player to switch on: the game draws its most detailed one at every distance.

A match on a GeForce RTX 4070 Ti at 2560x1440 stays at 120 pictures a second either way: the card is busy 10 to 25% of
the time instead of 3 to 7%. The row can be changed in the middle of a match, at the cost of one picture.

### Sharp letters

The game's lettering was made for the PS2's 448 lines, with strokes one or two texels wide, so on a large screen it was
mostly blur. The engine now draws the same letters as shapes, at the screen's own pixels (`SetGpuLetters`,
engine/docs/GPU.md). No letter comes from anywhere but the player's disc. What is lettering is declared in
`port/words.h`, which holds numbers only:

- The two fonts, each known by the eight alphas of its colour table, whatever the colour. They write the names, the
  menus and the messages.
- 59 pictures of the menus and of the match with words drawn into them: headings, the buttons' names, the positions, the
  numbers. The archives use a number for more than one picture, so a picture is known by the checksum of its texels: 179
  of them, one a language where the words change. The words lie in 297 boxes. What is beside them in the picture, a
  frame, an arrow or a crest, is drawn as before.
- 30 signs, such as L1, START or a question mark. The game puts the signs a line needs together on a page as it goes,
  and they are found there by their texels.

The coloured shapes of the buttons, stars, cards, faces and trophies stay as they are, and so do the names and the
numbers on the shirts of the 3D players. A dark letter on white keeps a faint halo of the original's blur.

Seen in English, French, German, Spanish and Italian: the menus, the start's notices, the training's lessons, the
formation's pages, the choice of the kickers and a match. With "Details" at `original` twelve recorded screens are the
same byte for byte as before, and so are they at the PS2's own resolution with `improved`. In the menus, at 120 pictures
a second on the same card and screen, the letters take it from 13-27% busy to 14-42%, and no picture comes late for
them.

At first the notices before the opening film turned from the old letters to the new ones while they were on the screen
(2026-12-31). The game sends a small colour table for each colour of its text, and there it goes where the graphics card
had drawn. The engine took the whole of such a block for the card's and did not know the font by it. It now keeps what
the game has sent there (engine/docs/GPU.md, step 7), and the letters are sharp from the first picture of a fade.

## 30, 60 or 120 pictures a second

At 60 Hz the game steps and draws at every blank, so it has 60 pictures a second of its own. "Frame rate" in the
settings panel (Esc or F9) also gives 30, every other picture, and 120, one more between two steps. The game goes at
the same speed in all three. A screen under 110 Hz shows 60 where 120 is set.

The picture in between is made from the display lists (engine, halfway.h; the port's side is frame_rate.h). A step's
lists, up to 90 and half a million words, are kept until its draw is over. What moves is in them as matrices, one
UNPACK of four vectors for each bone, beside the address of the model's vertices. A piece of a list, from one BASE to
the next, is matched with the last step's of the same codes and model. The players share their models, so it is looked
for in the list that drew the same thing nearest in the world. Its matrices go half way between the two, and so do the
few vertices that the game puts on the screen itself, such as the radar's. The lists then go out twice: set half way,
and as they were. That takes the EE's thread about a millisecond a step.

A picture is shown by the packet that the flip sends (0x0013DCD0). It copies the finished picture to the one buffer
ever displayed and clears for the next, so the port sends it once more between the two. A step's own picture then
shows at the blank after its flip, one sooner than at 60, and the one before it half a blank earlier. Where there is
none to make, because the camera cut or nothing moved, the last picture is shown again and the pace stays.

Two things were wrong on the way:

- About one step in 300 was taken for a cut of the camera and had no picture in between: two pieces with the same
  codes can hold numbers of another kind (UNPACKs to 0x1FD and 0x3FD). Such a piece has no match now, and the rest
  goes on.
- A face in a close-up had scratches. The pieces go to the two halves of VU1's buffer in turn, so one piece more in
  the list, a head drawn in more detail, put all those after it in the other half. Their codes no longer matched, and
  they stood still beside the ones that moved. The half is left out of the match, and a piece with no match goes along
  with the nearest of its list (`StepsBlendHalfWay`).

In the window, on the RTX 4070 Ti, each rate is exact: a picture every 33.37, 16.68 or 8.34 ms, within 0.05 ms, also
right after changing it in the middle of a match. The window was on a desktop nobody sees. With vertical sync on,
Windows holds such a window to 60 a second at times: the game then keeps its speed and shows 60. A real 120 Hz screen
has not been tried.

The eight roads ran whole at 120, in virtual time. The game's own pictures are the references', all 3,314 that can be
compared. What was played in the 60 Hz mode, above, was played at 120 too. A check counted the pixels of an in-between
picture that look like nothing near them in the two around it: 5 on average, over 19,567 pictures. The 56 pictures
with more than 250 were looked at. They show only things that move fast, or a box of a menu half way through its
change.

## Black screens go by faster

The game keeps how much of the picture is shown at 0x004C07D4: 0 none, all black, 4 part way, 2 all of it, 1 and
3 while one picture fades into another (0x0013B140 sets it). While it is 0 the game only waits. A load moves on
once a frame, as the enter overlay's list of 16 does (0x008BC9D0), and with the disc read at once nothing else
takes time. A fade of the music is counted in frames too. That was the longest wait before a match: with the
entrance skipped, the game asks for a fade of 380 frames (0x002C6380), then, as the scenes end, for one of 10
(0x002C6320). The channel is fading by then, so 0x0026EF30 ignores the second, and 0x002C68B0 waits in the dark
for the first.

So while the picture is black eight frames take the time of one (`HurryBlackPicture`, overrides.cpp, on the
engine's `SetFastForward`). Seconds of black in the window, at 50 Hz:

| | before | now |
|---|---|---|
| opening film to title | 3.1 | 0.3 |
| title to main menu | 1.0 | 0.2 |
| "Match start" to the entrance | 2.2 | 0.3 |
| entrance skipped, to the kick-off | 6.3 | 0.9 |
| entrance watched, to the kick-off | 1.1 | 0.2 |
| into Penalties | 9.3 | 2.1 |
| into Training | 7.6 | 1.2 |

Nothing that can be seen goes faster: of the 136 pictures the eight roads take in that state 135 are black, and
the other is the frame it begins in. The fades around the black last as long as before, the same sounds and
phrases start and stop in the same order, and the sound never ran dry. In virtual time, which the scripted roads
use, the pictures are the same as before.

Two things in the engine could not take pictures that fast. One waiting for its time was thrown away when the
picture's size changed, as it does at the title (640 wide, 512 around it). If the window's next image had been taken
for it already, that image was never presented and nothing was shown after it: the window stopped at every title
screen. The waiting ones are shown first now (`EnsurePaced`; `ps2gpu_smoke` tries it). And with vertical sync each
picture waits for the screen, so 400 a second held the game back, and the black after a skipped entrance took 12.7
seconds. While the blanks come faster than the screen's, the window gets no more pictures than in play
(`PresentWaiting`). The pace returns to normal only once the pictures still queued are through (`SetFastForward`):
before, some forty of them could be shown one a refresh, half a second of stillness.

The opening film is shown over a picture in that same state, so it was hurried too. Its sound kept its pace, but its
pictures came unevenly, 55 a second and up to 41 ms apart. Since 2026-12-29 nothing is hurried while 0x001356B0 plays
a film (`PlayFilm`, overrides.cpp). The black after a film that is skipped is as short as before.

## The competitions' names

The disc's are made up: England League, WEFA Championships, League A Division 2. Since 2026-12-27 the game shows
the real ones, Premier League, Champions League, Serie B (competitions.h). Only what a text says changes. Nothing
of the game's own memory does, nor of a save.

- Every text is asked for as group << 16 | number. GetText is 0x001F03D0, 0x001EFBB0 finds the group's file in
  E_, F_, G_, I_ or S_TEXT.AFS (the same numbers in every language) and 0x001EFB10 the text's entry there: u16
  number, u16 the number of its short form, u16 bytes with the terminator, u16 letters, u32 the string, in UTF-8.
  A menu's fixed labels (0x001D6BA0) and the short form of a text too wide for its place (0x001B5080) ask 0x001EFB10
  without GetText, so that is the one overridden. The new entries are below the executable, from 0x00090000, where
  the game has nothing.
- The 28 names that Edit can change have a table at 0x0037C600. 0x00222EB0 and 0x00223230 give the player's own,
  or the text if there is none: a name written in Edit is never looked up, so it stays.
- The Master League's leagues A to D hold whatever clubs the career gave them. A club's number says its country:
  from 0x40 England, 0x54 France, 0x68 Germany, 0x7A Italy, 0x8E the Netherlands, 0xA0 Spain, 0xB4 the others. The
  career (*0x003ADA48) has 72 at +0x43A10, 0x55C apart: sixteen a league, then the eight of our second division.
  Our league is at +0x18ADA, our division at +0x18ADB. While a new one is prepared they are in *0x003B0D14, u16 from
  +0x5FC. The league with most clubs of a country takes its name, and no two take the same. A new career's are LaLiga,
  Bundesliga (nine German clubs and seven Dutch), Ligue 1 (five French, eleven of other countries) and Premier League.
- sprintf (0x001C7508) joins a league's name and its division, with "%s %s" or with the league's text as the format.
  The real name is one, so those two calls are looked at as well. A match's title and, before it, a season's
  (0x0092D7F0, in league_common.ovl) have the league alone: in the second division they take that one's name.
- None of the six countries has a cup for its second division alone: the game's is Coppa Italia (Serie B).

League A and Division 1 are still in the list of saved careers, which does not know their clubs, in Edit, among the
museum's trophies and in the explanations, which are about any career. A name can also be in a picture: those are in
the next section but one.

Seen with them: a career from its first screens, in both divisions, with their cups, the two European ones and the
season after; League and Cup with their tables, trees, match titles and saves; Edit's list, and its editor on the
longest name; the museum; League's list in French, German and Spanish. The news that end with one of the four names
(1E:48 to 4D, 50, 51) never came up, in whole seasons.

Against the references made before, the roads' pictures differ where a name is, and in Edit's juggling player, who
starts a little sooner. Texts of other lengths lay out the game's heap another way, and there a file read before is
still in memory.

## The clubs' names and crests

69 clubs are on the disc without a licence, with a name, three letters and an emblem that Konami made up. Since
2026-12-27 they have their own (clubs.h), the emblem with a mod, and 22 stadiums have their names. A name or an emblem
made in Edit stays, and nothing of a save changes.

- The table of the teams is at 0x003A6D80, 16 bytes each: the name, the letters, the nationality, the emblem (the team
  less 0x40) and flags, of which the lowest says licensed. Name and letters are pointers, so ours go in before main
  (0x0011FA10). What Edit gave is elsewhere, 0x8C bytes a club from *0x004F17F8 with a flag at +0x6E, and the game looks
  there first. It copies names into 0x31 bytes and letters into four, and squeezes a name too wide for its place.
- The font has the letters up to U+00FF, and leaves a gap for any other: so it is Besiktas, without its cedillas.
- The letters tell the clubs apart in the formation screens, at half and full time, in the tables and in the saves, so
  no two are the same: the usual ones of Liverpool, Portsmouth and Sparta Praha are those of Livorno, Porto and Sparta
  Rotterdam, which have the licence and keep them.
- The stadiums' names are copied into 35 places of 61 bytes at *0x004F17CC, followed by which of them the player gave;
  the option file has both. 0x00223420 says where a name is, for the screens and for Edit's "default name", which writes
  there. The table at 0x0037CA60 (20 bytes: the name, whether it is hidden, the picture, the capacity, the year, the
  part of the world) tells which stadium one is: 1910 and 67,000 is Old Trafford. Seven names are left as they were,
  because the stadium is made up or could not be told.
- 0_TEXT.AFS has the emblems at 464, 32x32, and at 466, 64x64, 8 bits a pixel. 0x001D9170 unpacks one into the
  scratchpad and gives its picture the pixels (0x00150900) and the palette (0x001507F0). The disc's share one palette,
  but every picture gets a copy, so each crest has its own. Whatever shows an emblem starts from there: the menus, the
  flags, the pitch, the score.
- From +0x0C those entries have a head of 12 bytes for each group: how many pictures, where their palette is and where
  their table is. The table has 8 bytes for each: its number, u16, its packed size, u16, and where it is. The first
  group is the flags, by the national team's number (0x00 to 0x38), then those of the players' other nationalities (to
  0x6B) and three signs; the second the crests, by the team's number less 0x40. The pixels are packed with zlib, in rows.

The crests belong to the clubs, so they are not in the repository. The game reads them from a mod's emblems.bin (see
"Mods"), and a club that is not in it keeps the disc's emblem. tools/emblems.py makes the file from a folder of PNGs, with
the measures of the licensed ones: 62 of 64 rows (30 of 32), 7/8 as wide as they are, since 512x448 fills a 4:3 screen.

Seen with them: every club in Select team, the strips, the formation, the match from its title to half time, League's
calendar, table and cup tree, a career's pages, Edit (Register player, Edit team, the emblem editor, which offers the
crests as layers), training's rankings, and all the stadiums.

Against the references made before, penalties and the road of League and Cup are the same picture by picture, and
training, Edit and the Master League differ where a club is. The match, the pause menu and OPTIONS play another match.
Their stadium has a shorter name now (0x14, Råsunda), so the formation screen is ready a frame sooner, and from there the
game draws other random numbers. With the disc's own name given in the same way the pictures are the old ones.

## The competitions' logos

The disc has 30. Three are real (Lega Calcio's, the Eredivisie's, the Spanish league's), three are of competitions
that do not exist (the International League, its cup, the Konami Cup), and Konami made up the other 24. Since
2026-12-28 a mod can have the real ones (logos.h). Where a made-up name is drawn in a picture it is the real one too: the
award banners, the WEFA behind the Champions League's menu, on its trophy and on its cup in the museum, the MASTER
SHIELD on the Europa League's.

- 0x001450F0 puts a picture just loaded among those the game finds by number, and all of them go through it. A picture
  begins with 0x29857294 and its size, and has its number at +0x0C, then, u16, where its pixels are (+0x10), where its
  palette is (+0x12), its width (+0x14) and its height (+0x16), and the format of its pixels at +0x19: 0x13 for 8
  bits, 0x14 for 4. The pixels wait there to be uploaded, so ours are written over them.
- E_, F_, G_, I_ and S_TEXT.AFS have the same numbers: 206 to 235 are the competitions' openings, 128x128; 132 to 138 the
  leagues' menus; 140, 142, 145 and 146 walls that have a logo in them, 512x512; 258 the museum, 64x64. They have 8
  bits a pixel, in the order of an upload as 32-bit ones, half as wide and as high.
- 0_TEXT.AFS has the award ceremonies at 94 to 112 and the trophies that wait beside the pitch at 222 to 231. These
  are in rows. The trophy is always 0x8CA0 and the banner 0x8CAA, 256x16 at 4 bits, so the disc's one is told by a
  checksum.
- The leagues A to D, Division 1, Division 2 and their two cups have the logos of the country that competitions.h
  finds.
- The museum's cups are models, 19 in 0_TEXT.AFS 724, with ten pictures at 725 (0x73F0 to 0x73F9, in rows). The
  Champions League's has WEFA CHAMPIONSHIP in relief. In its place there is a model with the right letters, no longer
  than the disc's, written over it when 0x00140CC0 is asked how much room it needs beside it. A model has the number
  of its parts at +0x20, the first one's offset at +0x24 and its size at +0x2C. A part is a head of 0xB0 bytes and a
  VIF packet that fills VU1's buffer, up to address 480: for each object the vertices (position and normal, s16, and
  the texture's u and v), then the strips' indices, where 0x8000 is for one that draws no triangle. The normals look
  inwards, and which way a triangle turns goes with its last index's place, even or odd.

The logos belong to the competitions, so they are not in the repository. The game reads them from a mod's logos.bin,
and one that is not in it stays the disc's. tools/logos.py makes the file from a folder of PNGs. The
emblems of Division 1 and 2 in the museum and those of the online divisions are always the disc's, because no career
there says which country it is.

Seen with them: the openings and the menus of the seven leagues and of the six cups, Select team, the museum, a career
in both divisions with its walls, its cups and its ceremonies, the Champions League's final and the Europa League's,
the finals of the EURO, the Africa Cup of Nations, the Copa América and the Asian Cup, played and won, and a few in
16:9.

Against the references made before, the roads' 3,442 pictures are the same without logos.bin. With it 102 are not, and
only where a logo is.

## Mods

A mod is a folder in `mods`, beside the save folder, and the settings panel's page Mods has a row for each (mods.h). It
is off until the player turns it on: `mod.<its name>` in pc_settings.ini. What it has is read once, so the panel asks,
and on a yes the program starts again. Three things can be in it: emblems.bin, logos.bin and `textures`, a folder of PNGs
that the graphics card draws instead of the game's textures, each by the name PCSX2 gives to that one. If two mods that
are on have the same crest, logo or texture, the one of the first, by name, is taken.

"Official crests and logos" is the one mod the repository has, and it has its list, not its pictures
(tools/crests_mod.py): where each crest and logo of 2005 is on Wikipedia. build.py runs it last. It takes the files as
they were on 2026-12-28, whatever has replaced them since, one every three seconds. Stars for titles won later go, and
so do the marks (c) and TM, and a name too small to be read. A mod's folder that has its `textures` already is left
alone: without them the next build makes it again.

### Finer than the disc's

A crest is 64 x 64 on the disc, and 32 x 32 where it is smallest. On a 1440 line screen the large one of Select team covers
about 250 rows, so it was four times too coarse. Since 2026-12-30 the mod has each crest and logo again, 512 x 512
(large.py), and 256 x 256 for those of 32.

- The game goes on loading the small one. When the graphics card is about to draw it, the bridge finds the large one by
  the small one's name: the hashes of its blocks in the GS's memory and of its palette, as PCSX2 makes them. large.py
  computes that name from the mod's own emblems.bin and logos.bin, so a crest made again in another way has its own.
- A file is read the first time its texture is drawn, by a thread beside the game's: the small one is seen until then,
  for less than 50 ms on the PC it was tried on. The game sends the pictures of a list again at every frame, always the
  same, and their palettes lie one after the other. Until 2026-12-31 a file that came after its picture had been drawn
  was not taken, and nor was one whose palette lay beside blocks the card had drawn: in the lists of teams only the
  chosen crest was fine (gpu_bridge.cpp, `CachedTexture` and `LoadClut`).
- The card draws from the level nearest to the size on the screen, half a level finer (gs.frag, `ReplacedSample`).
  Without that half, at the PS2's own resolution the large ones were softer than the small.
- What redrawn.py makes (below) is made again larger too: the Champions League's opening, the four walls, the Champions
  League's trophy and the Europa League's at four times the disc's size, the names on the award banners at eight. The
  logos come from their pictures again and the letters from their outlines.
- The walls' grain and the trophies' metal have no larger original. The grain is enlarged as it is. In the metal each
  colour is moved towards the darkest or the lightest of those around it, but only where these are far apart (`finer`): an
  edge stays sharp, a reflection stays soft. The grounds of the banners, with WINNERS and CHAMPIONS, the other sixteen
  trophies and four of the museum's pictures are the disc's, enlarged in this way alone (`others`).
- A crest is as fine as its picture on Wikipedia. Five are small there: Hannover 96's (150 pixels), the FA Cup's, the Copa
  del Rey's, the KNVB Beker's and the Eerste Divisie's.
- Since 2026-12-31 also what the disc has right is finer: the crests of its 67 licensed clubs, the logos of Serie A, the
  Eredivisie and LaLiga, and the 108 flags, the 57 national teams' and those of the players' other nationalities. EDIT,
  Edit player, Nationality has them all, for a new player.
- For those the small one stays the disc's: emblems.bin has only the clubs of clubs.h. The large one goes in the same box
  of the texture, in the disc's colours (large.py, `toned`), which are duller than the files': Germany's red is (185, 33,
  32) there. Each flat colour of the file takes the median of what the disc has in its places. If the places where the
  disc's is flat too are fewer than one in eight, it takes all of them, unless the disc's there are of many colours,
  because then the drawing is another.
- The files are the ones most like the disc's among those of Wikipedia. A few differ in what can hardly be read at 64 x
  64: Empoli's has 1920 for 1921, Parma's F.C. for A.C., Valencia's C.F. for C. de F., PSV's EST 1913, and Sparta's has a
  white ground. What was simple to set right is in the recipe: Milan's star, Reggina's ball, Ascoli's ring, and 22
  flags are cut to 3:2, not squeezed, so that their arms keep their shape. For that Moldova's, Guinea-Bissau's and
  Canada's are put together again, with their bands as wide as the disc's.
- The flags are those of 2005, as on the disc: Libya's is plain green. Two are not in its colours, because they are wrong
  there: Guatemala's is light blue, not dark, and the stars of the Netherlands Antilles are white, not yellow.

What the disc draws with a made-up logo or name inside is drawn again on the player's own disc's:

- The Champions League's opening (redrawn.py): the ball of its logo, large (0x4EDD) and small (0x4EDC), in the dark blue
  that the disc's has and lit as it is, and the plate under it, 0x4EDB.
- Four walls, two of them once for each country (redrawn.py). Under the made-up logo the wall's light goes on from around
  it and its grain is taken from beside it, then the real logo is cut in.
- The award banners, the Champions League's trophy and the Europa League's, which has another picture in the museum
  (redrawn.py), with the outlines of Windows's letters (lettering.py). In the award ceremony the name on the Europa
  League's goes round above its ball. Until 2026-12-31 it was still MASTER SHIELD there. The fonts most like the disc's
  come with Office. Without them it is Times New Roman, Georgia or Palatino Linotype, which every Windows has.
- The relief on the Champions League's cup (relief.py): Times New Roman again, as triangle strips on a face as round as
  the cup.

The first ones, of 2026-12-28, were made one at a time with other scripts, and the recipe's are nearly the same: of 198
entries 149 are the same bytes, the walls are within 5 tones of 255, and the rest differ at the edges of the letters and
of some logos. Seen side by side in the game: the Champions League's opening and its wall, the Europa League's ceremony
and the museum.

## A wider picture

A 16:9 screen showed the 4:3 picture stretched. Since 2026-12-27 it shows more of the pitch at the sides, and what
is flat keeps its shape (widescreen.h). The setting is Aspect ratio, in the F9 menu; any shape from 5:4 to 21:9 works.
With 4:3 nothing changes.

- 0x00129AC0 makes the view's matrices from the camera's. The scale of the world's axes is at 0x003BE790 and the
  projection that tells what is off the screen at 0x003BE9E0: a wider picture changes both, the two things that
  El_Patas's patch for PCSX2 changes too.
- What is flat is drawn by 0x001EBBF0 in layers, lists of elements from 0x004EC0F4, 36 bytes each: 0 has the menus, 1 the
  loading screens, 3 the match. An element has its distance at +0, its object at +4, the function that draws it at +8,
  the next one at +0x10, its layer at +0x14 and the most it can take of the packet at +0x18. The functions are
  0x001D8240 for a menu's layout, 0x001DE300 for a text, 0x001EC550 for a group of sprites, 0x001F1D70 for a list and
  0x001E5070 for a change of the GS's state. They write GIF packets of register writes, and 0x001F4EF0 sends those of
  many elements at a time.
- In the match's layer the time, the score, the names and the radar are at 4175 to 4251. They go to the sides of a wider
  picture, and everything else is brought in towards the middle: the buttons under a replay (4248), so that they stay
  below its bar, and the bar with who takes a penalty (12175). A panel or a text that is on a side goes there with all
  it has, for the arrows of a substitution are nearly in the middle. The groups of sprites hold things from anywhere, so
  each goes by itself: the players of the radar, and the power of a shot, that on the right starts at 324.5 and grows.
- The z of the vertices is not enough to tell them. 0x001EBA00 works it out from the distance and from the camera's near
  and far (0x003BE7BC, 0x003BE7C0; 0x001E4B60), only when an element changes, and the replay's camera has others: a clock
  that stops right after a replay has its seconds at another z.
- The marks over the players that somebody commands are in the group of the radar's dots, but stand where the view has
  the player. They are 16 sprites, eight triangles and eight digits, with their pointers at 0x00CAA924.
- A picture as large as the screen goes on filling it, cut at the top and at the bottom, if it is behind something. If
  nothing is over it (at distance 0) it is the title, and it has words from line 56 to 434 of its 448: it fills the
  screen too, but no more is cut than what is beyond them, and it is stretched for the rest, by an eighth at 16:9. Until
  2026-12-30 it was shown whole, with black at its sides.
- A player shown in a panel, as in Edit, is drawn in three dimensions and cut at the panel's sides by an element of its
  own, drawn by 0x00152E90, with the scissor at +0x58.
- The opening film is about 1.94:1, a wide picture with black above and below: 288 lines of the screen's 448, or at 50
  Hz 352 of 512. 0x00134430 makes the packet that shows it, once for each picture buffer when the film starts, so a
  shape chosen during the film waits for the next one.

Seen with it in 16:9: the eight roads (the menus, a match to extra time, penalties, the replay, the pause menu, League
and Cup, a career, training, Edit, OPTIONS), two players, the tactics called while playing, the title, the opening film
and the credits. Training also in 21:9 and in 5:4, and with the shape changed while it was played. In a window, at 16:9,
the game keeps its 59.9 frames a second.

A list of all that the match's layer ever draws, taken along six roads, showed what the pictures had missed: the arrows
of a substitution and the start of a shot's power, on the right, stood apart from their panels.

With 4:3 the eight roads give the references' pictures, all 3,442 of them. With another shape the game draws other random
numbers, so the same buttons play another match.

## Where the FPU is not IEEE

The engine took x / 0 for 0. The EE's FPU gives the largest magnitude, 0x7F7FFFFF,
with the operands' signs, and 0 / 0 does the same. It has no NaN and no infinity: an
exponent of 0xFF reads as that magnitude too. A square root of a negative number is
that of its magnitude, and mov.s, neg.s and abs.s change bits without looking at the
number. Until 2026-12-25 the runtime, the interpreter that checks each translation
(emu.py) and symexec.py had the same mistakes, so the checks agreed with them. The
vector units already did it right.

The game does divide by zero: 11 to 16 times in a match, always in game.ovl's
0x00A6BA60. Two additions of a value never written, in 0x0018DCE0 (the stadium's
particles), read an exponent of 0xFF. The two rules draw the same: 412 pictures of
two whole matches, every one equal.

## VU1's programs, compiled ahead

The 3D of PES 5 comes from 47 VU programs, two of them VU0's (3,311 instruction pairs). 43 of them were
recorded with `--vu-interpret --vu-record` in a match, penalties, the pause menu, the
Master League and its training (engine/docs/PORTING.md), and are compiled with the
game since 2026-12-25. The last four draw the trophies of Museum's Cup Gallery, and were
recorded on 2026-12-26 on a card with every cup won: compiled, they draw the same pictures as
interpreted. No other run found another. On one test VU1 takes 17 times less, and
the whole run 49 s instead of 157. The cycles also draw only the four frames up to
each picture they keep (`--frames-draw 4`): the calls are the same, in the same order,
and so are the pictures, except while the game loads. Cycle 555 took 1,480 s for
39,000 frames, cycle 557 313 s for 38,000.

## Function starts the analysis misses

gaps.py looks for functions between the known ones. Three kinds escape it:

- one that begins before the instruction that opens its stack frame: 0x0020F250
  begins with a branch, and `addiu $sp` is in the delay slot;
- one that comes after another function's detached pieces: 0x0027F370;
- one whose start was put on the zeros before it: 0x00303070 was 0x0030306C.

"Select thrower" stopped at the first. No run is needed to find them: on
2026-12-25 every direct call and every code address in the executable and the 24
overlays was compared with the known starts. The executable had five without
one: 0x0020F250, 0x0029F780, 0x0029F790, 0x002FA920 (netlib.ovl calls it) and
0x00303070 (a pointer names it). They are now in `config/found.csv`, and
generate() translates them NOT VERIFIED. The
overlays had six: 0x00608EC0 (memorycard), which a run had found already,
0x0086A6C0 and 0x00872500 (select1), 0x00878320 (training_common), 0x007D1120 and
0x00800010 (netlib). The first screen of LEAGUE's New Game stopped at 0x00872500,
and calls 0x0086A6C0 too. With the five, LEAGUE opens.

TRAINING showed a fourth kind (2026-12-25). An overlay's analysis also holds the executable,
which calls the functions of every overlay that loads at the same address. So the calls meant
for the others (title.ovl's, for one, from 0x00137C48 to 0x00138200) put 40 false starts in
training_challenge.ovl. Such a start does no harm by itself: the function it cuts goes on
with a tail call. But the true function after one was taken for a label inside it. A direct
jump finds a label, a call through a pointer does not. 0x008B6BC0 was behind the false
0x008B6BB8, and 0x008B6C60 behind 0x008B6C58, each the delay slot of the return before it.
The table at 0x008D9F40 points to both: they move the obstacles of the dribbling challenge
from the third level on, and the game stopped there.

Then every code pointer, direct call and lui/addiu pair of the executable and of the overlays
that can be in memory together was compared with the known starts, jump tables aside. Three
more were missing, each called only from another overlay: 0x008B1080 in training_challenge
(from training_common's 0x0086B0E8 and 0x00885E6C), 0x008B1080 and 0x008B2810 in mc_conv
(from memorycard's 0x005DA5C8 and 0x005DA5D8). The five are in found.csv. https.ovl is the exception: 13,853 of
its instructions are in no function, with data among them. Only NETWORK uses it.

Copying an emblem in Edit showed a fifth kind (2026-12-26): a jump into the middle of another
function. 0x00B30440 of edit.ovl is two instructions: it sets an argument and branches to
0x00B30460, 16 bytes into the function after it. The game stopped there. The same happens where one of the false
starts above cuts a loop in two, since the second half jumps back into the first. This time every
constant target in the translated code was compared with the known starts. 99 had none, in 12
overlays, and they are now in found.csv. lobby.ovl and https.ovl, which only NETWORK uses, still have 29 and 118.

Runs with random buttons (fixed seeds) from the pause menu, in a shoot-out, in the Master
League, in TRAINING, in Edit and in OPTIONS found no other. All the runs together have called 19,153
different functions, or more: a run's log names an address once, with the module that
is there at the first call.

The cycles no longer use `--gs-inline`. With the GS on its own thread a run takes
a third less time and makes the same calls in the same order (8,868 of 8,868 in
a whole match). The pictures differ by one step of colour in up to 1.3% of their
bytes, and in a few pixels at the edges.
