# Plan: Sonic Pocket Adventure on the Game Gear

What the port is, from docs/cuts.md: spa's game, rewritten for the Z80 from spa-decomp's C (which the port reads and
never changes), at 30 fps as on the Pocket, in a 4 MB ROM on the standard Sega mapper (EverDrive GG X7, Genesis Plus
GX, Gearsystem, MAME, HTMLGEAR), with link, versus, puzzle and time trial cut (menu: Start with Sonic or Tails,
Continue, Options), the special stage and endings kept, and the SEGA voice as a PSG jingle.

How every stage is checked: **the reference against the port, step by step.** spa-decomp's reference (ngpref, at
`--timing console`) plays a scenario of tests/controls and logs what the stage is about (`--watch`: Sonic's position,
speed and state, the camera, the rings, the objects); the port runs the same inputs in HTMLGEAR headless and logs the
same values per game step. Both step every 2 frames, so step n is step n. A stage is done when its values are the
same for the scenarios it covers, and its Z80 cycles per step are logged (the budget: 119,472 T-states a step, less
the sound and the VDP's copies).

## 0. Tools and the empty ROM

- **The headless runner** (`tools/ggrun.mjs`, Node 24): takes HTMLGEAR's classes out of its index.html as its own unit
  tests do (PROJECT.md), runs a ROM N frames with an input script in spa-decomp's tests/controls format, and writes
  the screen as PNG every K frames, a watch of RAM addresses per frame, and the Z80 cycles per frame outside the
  port's VBLANK wait (as tools/cpu_load.py counts the Pocket's). HTMLGEAR in the browser stays for playing and its
  debugger (breakpoints, memory, save states).
- **The toolchain**: none is installed. The choice (below) is SDCC with devkitSMS (C, the Game Gear homebrew's
  usual one) or WLA-DX (assembly); both write Sega-mapper ROMs. To check before choosing: that the tool banks a 4 MB
  ROM (256 banks of 16 KB).
- **The empty ROM**: the TMR SEGA header (Game Gear, 4 MB), the mapper's banks set, the VBLANK interrupt, and the
  frame loop of spa's (a step every 2 VBLANKs: WaitSomeFrames).
- Check: the runner shows Sonic 2 GG reaching play (what HTMLGEAR was proven with), and the empty ROM shows a colour
  and steps at 30 in the runner, in HTMLGEAR in the browser and in Genesis Plus GX.

## 1. The converter (Python, threads, `tools/convert.py`)

From spa-decomp's assets to the Game Gear's: the tile and palette pairs as 4-bit tiles (tools/measure.py's pairs),
plane 1's cells merged into plane 2's, the palettes (12-bit, as the Game Gear's) packed in 16-colour lines, blocks,
maps, collision and object layouts as they are, Sonic's and Tails' sprites as 8x8 or 8x16 tiles, all banked in 16 KB.

- Check: a Python renderer draws every act from the converted data and from the Pocket's, and the two PNGs are the
  same pixel for pixel (13 acts); the threaded run is byte for byte the single-threaded one.
- Done 10-12-2026: the 13 acts are the same pixel for pixel (with the colours made one), and 13 threads give the
  same files as 1 (91 s against 688 s). An act takes 99-627 tiles (6 acts more than VRAM's 448: the cache of stage
  2), 143-2,745 blocks once plane 1 is merged in, 6-30 colours; 4 acts have more than the 30 a level can have and
  make 3-8 colours one (Neo South Island 1 and 2, Aquatic Relix 1 and 2), and 3 take all of line 1. The map's cell
  keeps the act's tile in 12 bits (the Game Gear's entry has 9). Sonic's and Tails' sprites are converted in stage 4.

## 2. The level on screen

The camera over an act, moved with the pad (a debug mode): the name table filled a column and a row at a time, the
VRAM tile cache (448 tiles; an act needs 146-856, a screen 64-141), the palettes.

- Check: the runner's screens are the renderer's window at the same camera, along a path through each act; the
  cache's most used tiles and its misses per step are logged; cycles per step.
- 11-12-2026, in C (src/level.c, 3ab5b6b): Neo South Island 1's camera across the act and back
  (tests/camera_nsi1.txt) gave 52 of 52 screens the same as tools/check_screens.py's drawing, but a step that brings
  a column cost ~56,600 cycles of the 119,472 (tools/profile_rom.py): ~2,500 cycles a cell in SDCC's code.
- 11-12-2026, the cells in assembly: what is done for each cell (the cache's take and give back, the name table's
  queue, its flush, the tiles' upload with outi) is Z80 assembly in level.c; the C walks the map a block at a time
  with the map rows' banks and places counted in level_start (no division in a step). tools/check_acts.py (the local
  worker's draft, 5 bugs fixed by hand) builds each act with the camera at (0, 0) and drives it over the whole act in
  a serpentine: all 13 acts give every screen the same (3,221 screens), the cache's count is the window's distinct
  tiles on every frame where the step has ended (85,000 frames), at most 130 tiles of 448 (Aquatic Relix 2), none
  refused. A step that moves the camera costs ~26,000 cycles (median), 44,456 at most; the threaded run is identical
  to a run on one thread.
- The flush must stay in VBLANK (70 lines; it starts at line ~195 after the interrupt): the runner's --vdp log counts
  the program's writes to the VDP while the screen is drawn (lost on hardware when they come too close), and it is 0
  in every act. Two things were found by it: the loop gave the step one frame instead of two (now the flush waits for
  the second VBLANK since the last one, counted by the frame interrupt, and a step that overruns waits for the next:
  the game slows down instead of writing VRAM in the middle of a screen), and SMS_loadTiles took ~1,700 cycles a
  tile (12 tiles made a 69-line flush; with outi the longest is 59 lines, ~1,000 cycles a tile with its bank).
- Left for stage 3: the camera here moves 8 pixels a step; Sonic can move more, so a step may bring two columns and
  ~25 tiles, which would not fit in VBLANK. Then the uploads per flush get a limit, the cells of the tiles left wait
  for the next flush, and the window gets a column of margin so that they are not seen.

## 3. Sonic: movement and collision (the first measure of the Z80)

spa-decomp's player code (movement, speeds, jumps, rolls, slopes, the level's collision: GetLevelTileXY,
GetCollDataPtr, BGCollChk*) written for the Z80, with tables where the Pocket computes (GetLvlSizeY's calls, the
angles).

- Check: zone1's inputs give the same X, Y, speeds and state as the reference for every step of act 1 until the
  first object Sonic touches. The Z80's cycles per step against the TLCS-900/H's (docs/cpu_load.txt) give the real
  ratio; if a step goes over the budget, what goes to assembly or to tables is decided here, measured.

## 4. Sprites and animation

Sonic's (and Tails') frames as Game Gear sprites (one 16-colour line for all), the animation scripts, the 8 a line
(the special stage's clear messages to the plane).

- Check: the sprites' positions and frames per step are the reference's; the screens show them.
- Decided here (Sebas, 10-12-2026): how many of line 1's 15 colours the sprites need, and so how many of the
  level's colours tools/convert.py makes one (its --line1): stage 1 lets the level take all of line 1 (Neo South
  Island 1 takes its 15).

## 5. Objects

The object table (250 slots), its loading by camera range (LoadObjects, IsInObjectRange), rings, monitors, springs,
enemies, lampposts, the signpost.

- Check: the scenarios objects_1-1 ... objects_6-2 and posts_*: the objects' table per step is the reference's.

## 6. The game's flow

The HUD, an act's start and end (the tally), lives, the title and its menu (Start, then Sonic or Tails; Continue;
Options), the save in the cartridge's RAM (SRAMWorkData, without the cut modes' data).

- Check: zone1 from the title to act 2, the same steps as the reference; the save survives a reset.

## 7. All the acts

Zones 2 to 6, the bosses, Last Utopia, Chaotic Space.

- Check: zone2 ... zone6, boss_*, last_utopia, chaotic_space as the reference; cycles per step for each act.

## 8. The special stage

The 78 tube pictures streamed into a double name table over 2 frames, the rings, the clear messages.

- Check: special_stage, special_stage_1, special_stage_7 as the reference.

## 9. Sound

A PSG driver that plays the T6W28's music and effects (spa-decomp's sound data), the SEGA jingle.

- Check: the channels' registers per frame against the reference's T6W28 writes for the same scenario; by ear.

## 10. Endings and the cartridge

The bad and good endings, the credits, the all clear screen; the ROM on the EverDrive GG X7 and in Emulicious (the
one emulator not read).

- Check: true_ending as the reference; it plays on the flash cart.

## The choice before stage 0 (made: C and assembly, 10-12-2026)

C with SDCC and devkitSMS is faster to write from spa-decomp's C, but its Z80 code is slow, and the step's budget
leaves 2 to 2.5 times the Pocket's cycles. Assembly fits the budget but is slower to write. Recommended: C for the
flow (menus, act start and end, the special stage's control) and assembly for what runs every step (the tile
cache, collision, sprites, objects), decided for each piece by stage 3's measure.

Sebas chose it ("Dale"): SDCC with devkitSMS for the flow, assembly for each step's work, piece by piece as
stage 3 measures.
