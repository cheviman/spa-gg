# History: how the port was made, stage by stage

The diary of the work, from 10-12-2026, as it was written: what was planned, tried, measured and left. Numbers and file names are those of
their day (spa's layer, now in `src/spa/`, was in `src/`). The port as it is today is in [guide.md](guide.md). "Plan stage N" in the
code's comments is a section of this page.

## The plan, and what the port had on 22-12-2026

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

**The game is the hand-written ROM (21-12-2026, Sebas: "arma el armazon, hace que ande a velocidad normal, y dps
agregas cosas").** `py -u tools/build.py` builds it (build/sonic-gg.gg): the level, the camera, the collision and
Sonic of stages 2-4, at 30 fps, and each thing added after must keep the step under 119,472 cycles. spa's C is the
reference each piece is ported from and checked against, as at the start of this plan; the ROM that runs spa's C whole
(`--spa`, stage 5's measures) stays as a reference, 6 times over the budget.

What it has (22-12-2026): the SEGA logo, the ChevimanPorts splash (assets/chevimanports.png, in SEGA's blues, made by
tools/make_splash.py from Sebas's logo), the opening's ring, the title and its menu (START, CONTINUE when there is a save, OPTIONS), the attract
demo, the acts' cards with their movement, the 14 acts one after the other, from Neo South Island to Last Utopia and, with the six emeralds, Chaotic Space, with their objects, enemies and bosses, the HUD (time, rings, lives), the capsules, the acts' end with the tally, the pause, the breakable walls, the rings lost when hurt,
the pits, the crushing and the other deaths, the lampposts, the big rings and the six special stages with their results, the scenes after Knuckles, after Silver Sonic
and before Chaotic Space, the bad and the good ending with the credits, the save, the Game Over and the Continue.

- A step is shown 2 VBLANKs after the last by the frame interrupt (main.c's count_vblank), and the next one is computed
  meanwhile, so only the average has to be under 119,472 cycles. Holding right in act 1: ~109,600 on average before the sound (about a
  third of the steps are over on their own), 29.1 steps a second with it (29.5 before), no VDP write in the display; in act
  2's pipe, the fastest slant, 28.4 (28.6 before).
- The acts are banks of data (src/acts.h, tools/pack_acts.py): one more act is one more name in build.py's GAME_ACTS,
  its card in tools/grab_pictures.py, and its objects' types.
- OPTIONS is spa's GAME OPTION without AUTO POWER OFF: DIFFICULTY (EASY leaves out the objects with parameter 1), TIME OUT
  (10 minutes kill him), PLAYER (1, 3 or 5 lives), and PLAY AS, the port's (21-12-2026, Sebas). They are kept
  in the save. GO TO ROOM's trial, duel and puzzle rooms are not in the port.
- Tails plays as Sonic does, as in spa (curPlayerChr 4), where only the duel's second player has him: his frames, his
  scripts and his tails (game.c's tails_draw). The sprites' line of colours has his six instead of Sonic's, so each act has its objects'
  frames twice (pack_acts.py). In the special stages, where spa has no drawings of him, he is drawn from his act's ones (convert_special.py). The card and the HUD's icon stay Sonic's, as spa's. `--tails` starts the option on him.
- The opening's ring is a stream of steps, a VBLANK's worth each (convert_pictures.py's ring); it follows the Pocket's frames 809 to 1058.
- The logo, the title and the cards are pictures of the Pocket's own screens (tools/grab_pictures.py runs the reference
  emulator, tools/convert_pictures.py makes the tiles; none of it is in the repository).
- The sound (22-12-2026): all of spa's 36 songs and 90 effects, 260 KB. Not its driver, which wants 4 KB of RAM and its code moved, but
  what it writes: tools/capture_sound.mjs runs it on the PC with each sound, tools/convert_sound.py makes the registers of each
  Game Gear frame of that (section 9 says what is not the same), src/sound.c plays them at 1,050 to 1,500 cycles a VBLANK. An effect
  takes its channels from the song, by spa's priorities. The Speed Shoes' tempo, the invincibility's song, the extra life's and
  the act's end as spa; the SEGA voice is its samples, by the three tones' volumes, with nothing else running.
- Act 2's boss (22-12-2026; src/boss.c, tools/convert_boss.py) is spa's boss 0: its fall, its passes with the hammer, the great
  blow when 4 hits or fewer are left, 8 hits (6 in EASY), the explosions, the tracks' fall, Eggman's escape, the song and its
  effects. Its body, 61 pixels wide, would take the 8 sprites of a line alone: it is in the name table, as spa has it in plane 1, 147 tiles for
  the 4 places of 2 pixels in a cell, in the slots the arena leaves free (189); the hammer, the faces, the explosions and the escape are
  sprites. The cells it covers in part show the sky and not the posts behind; at each blow the hammer bounces as spa's, and the body, which moves by
  whole cells there, only as the great one falls (8 pixels). Its tiles have a bank after the act's (tools/pack_acts.py's --room-after): level_queue_tile
  reaches 128 banks from the act's first one, and tools/build.py stops if a boss's are farther. Plane 1's totem in the
  arena goes as it comes, as spa's. For the fight line 1's entries 8 and 9 are Eggman's skin and the body's black, which is white every
  other step after a hit (spa's Boss0_PalHit). 29.7 steps a second, no VDP write in the display.
- Act 2's capsule (22-12-2026; src/goal.c): it is in the act's cells as it stands closed (tools/convert.py's capsule_pictures; the act's
  own map does not have it: spa's object draws it), and what it shows open is in the breakable walls' list, taken a row a step. The lock, the three
  doors and the animals are sprites. Its yellow is line 1's entry 9, the boss's black before. For the 18 steps between the button
  and the doors the lock stays drawn where it was, besides the one that flies off.
- The acts' end (22-12-2026; src/tally.c, tools/convert_tally.py): he keeps the pad until the sign stops or the capsule's 90 steps, then his pose,
  SONIC (TAILS) GOT THROUGH ACT n, the time's and the rings' bonus counted into the score (1 or 2: at once), the fade. The text is laid over the
  level's tiles, read back from VRAM, each cell in a slot the act leaves free (act 1 has 83, the text and 16 digits take them all); its colours go in line 0's
  entries the act's last screen does not use. It comes cell by cell, 4 a step, not sliding in, and is on the level's cells: up to 4 lines from
  the original's place. The score: 100 a badnik, 1,000 the boss, the bonuses; it is seen only there, as in spa.
- START pauses with the word PAUSE; the song stops too (spa's goes on: asked for). The HUD's lives are 4 lines higher than spa's place, which the
  Game Gear's 144 lines leave at the edge.
- A waterfall's cells (exactly half of a cell's pixels) have no priority bit: with it they covered Sonic, the badniks and the HUD.
- The player's checks of a place (balance, edges) are kept while he does not move (player_still): charging the spin dash went from
  37,228 cycles a step to 11,097, and drops no step.
- The effects' priorities are those of the acts' sound groups (25 were another group's: the hit was silent in a jump).
- The levels (22-12-2026): the 13 acts, 1.1 MB; the whole ROM takes 239 of its 256 banks. Each act's tiles have fixed places in VRAM (tools/slots.py), its map is of 32x32 blocks, over several
  banks (tools/pack_level.py says how); Gigantic Angel 2's 272 rows are in, as a row's bank and place are looked up. The collision's tables are the
  same for all the acts and are in one bank.
- The objects (22-12-2026): src/objects.c has the list, what brings them in and the common ones; each zone's are in a src/zone_*.c, a code bank of its own
  (two files, two banks), called by act.zone with the object's helpers (src/object_code.h) copied in each. A zone's variables are a struct over zone_ram
  (96 bytes). Its frames are declared in tools/frames/ZONE.py, by spa's names and palettes. What each one simplifies is said in its file's comments.
  `--zone NAME` builds a ROM with that zone only.
- The bosses (22-12-2026): the first one and the last are in the name table (wider than the 64 pixels 8 sprites give), the others sprites
  (src/boss_code.h has what they share). A boss made of sprites has a second frame with its black white, shown every
  other step after a hit (spa's BossPalFlash, boss_flash()). Silver Sonic gets up after his
  tally, runs, turns, flees and goes through the wall, and the player after him (tally.h's tally_then); so does Sonic turn Super after Last Utopia's, with the six emeralds.
- The Game Over and the Continue (22-12-2026; src/pictures.c): spa's screens and count. A game starts with no continues, as spa's; the special stages give them.
- The special stages (22-12-2026; src/special_stage.c, src/special_result.c, tools/convert_special.py): the big ring at an act's end (type 11h, with 50 rings) leads to the
  zone's. The tube's pictures are streamed into the table that is not shown; rings, bombs, the counts of rings to have, the emerald, then the results with their
  bonus and the flower's continue. Their variables lie over the acts' (tools/build.py's over_acts), zeroed after. The signs, by the 8 sprites of a line: CLEAR! and
  NOT ENOUGH are made narrower, GOT A CHAOS EMERALD! is in the name table over the tube, which stands still then; START's letters are in two rows and GET 30 RINGS!
  in two lines, over a tube that moves. START pauses with spa's grey band and PAUSE.
- Chaotic Space (22-12-2026; src/zone_chaotic_space.c, src/chaotic_sky.c): after Last Utopia with the six emeralds. Super Sonic flies in 8 directions, 50 rings that go one by
  one, the machine and its end. The horizon is the backdrop's colour changed line by line by the line interrupt (58 bytes a frame written in the display, on purpose).
  The stars and the waves are sprites at spa's places (src/chaotic_points.h), which give way to the others: 28 at most with the body there. Not as spa's: the dither of lines
  78 to 99 is each line's mean colour, and the white clouds at the bottom are not there.
- Last Utopia's boss (22-12-2026; src/zone_last_utopia.c): its spin has spa's 8 turns with its speeding up and down, its bob three heights (-4, 0, 4). Not as spa's: the shake of a
  line, the front and back arms 8 pixels shorter a side, the spin by 8 pixels. After the run in the screen's sides stop him (player.signal, Plr_LUSlowDown's): without it he went out of
  the screen after Eggman, and the tally came at a place its slots are not for. local/lureal.py beats it with a bot from LEVEL SELECT (STONES=63: with the emeralds).
- The endings, the credits and the scenes (22-12-2026; src/ending.c, tools/convert_ending.py, tools/convert_ruin.py): the bad ending after Last Utopia without the emeralds, up to GET MORE CHAOS
  EMERALD!, the good one after Chaotic Space; before that act Eggman goes into his machine (tools/convert_chaos.py). The scenes with characters are recordings of spa's own, a picture every 2 frames, always with Sonic, as spa's. The
  credits' sky moves, 10 to 12 pictures a second where there is much text (spa's about 20), and stops at CONGRATULATIONS!. START skips the ruin and Eggman's machine: the
  port's, spa has no way to.
- The save (22-12-2026; src/save.c): the cartridge's RAM has the next act, the farthest one, the emeralds and the options, with a checksum; CONTINUE lets one choose among the acts reached.
- The demo (22-12-2026): after 30 seconds of still title, spa's two recorded pads (Demo_NSI1Keys, Demo_CCZ1Keys) play Neo South Island 1 and Cosmic Casino 1 in turns.
- The crushing (22-12-2026; player.c's check_crushed): CheckBGDeath's, against floors, ceilings and walls, for all that pushes him.
- The dust of a skid (22-12-2026; src/objects.c's skid_dust), and of the one that opens Gigantic Angel 2.
- The ring counter blinks in red while there are none.
- LEVEL SELECT (22-12-2026, Sebas; src/pictures.c's levels(), tools/convert_pictures.py's levels()): in OPTIONS once Sonic 3's cheat is in (up, up, down, down, up, up, up, up from the port's splash until PRESS 1: a ring sounds; until the console is off), in the letters of spa's
  font: the 14 acts, and with left or right the six special stages. Button 1 or START goes in, with the act's card; 2 goes back. A special stage's emerald
  counts, and then comes the title. local/levels.py goes into each one by the pad.
- The acts' choice from the title: START with button 2 held, with the cheat, shows the cards; left and right change it, button 1 starts.
- An act's screen comes on with its third step (main.c's display_due): the first ones had half a picture.
- `--direct` builds it without those screens, for the key scripts of the checks.
- Checked in every act (22-12-2026): random keys from its start and from random objects' places (local/fuzzall.py), 4 runs of 1,500 frames an act with each player:
  29.5 to 30.0 steps a second, 1.4% of the steps late at most (3.6% in Chaotic Space), no VDP write in the display but its horizon, none stopped nor reset.
- The objects against spa's (22-12-2026; local/objcmp.py): acts 1 to 12 entered beside each object in both games, their places step by step. What moves on the screen
  moves as spa's, but for the phase: spa loads an object by blocks of 192 pixels and loads it again when it goes out of them; the port, by its distance.
- Checked: zone1's 297 steps are spa's; 13 frames' VRAM as the act; 16 runs with random keys of 1,500 frames in act 1, none
  out of the act; act 2's pipe, ramp, 4 platforms and slanted spring looked at, not compared with spa's steps; Tails in act 1 beside the
  reference's screens, in the pipe and the ramp, and 12 runs with random keys, none out of the act; each option's effect. The sound: 9,000 frames of act
  1's song and the 18 effects the acts use are the converted ones, register by register (tools/check_sound.py, tools/ggrun.mjs
  --psg), and the voice its samples; the song's notes are like the reference's sound (0.82, 0.33 against another place of it).
  Not heard by anyone yet, nor on a console.
- Space: the ROM's last bank is 252, of 0 to 254; the fixed code has about 1,900 bytes left. Knuckles as a player does not fit (Sonic's frames take 12 banks), and spa has about 35 drawings of him, none walking nor running (Sonic: 133).
- tools/host_test.py does not build against today's decompiled C (RefreshCameras and others changed); the checks against spa are the reference emulator's.
- The whole game in one go (22-12-2026; local/story.mjs, each act's end and the special stages' rings poked): START, 14 acts, six special stages, the scenes, the good ending, the title.
- Missing: nothing of the story's game that is known. Left out on purpose (docs/cuts.md): the duel, the puzzle and its pieces (in, later that day), the time trial with its best times, GO TO ROOM. Not
  tried: a real console.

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

- 11-12-2026, the ground's data (tools/pack_collision.py, run by tools/build.py after pack.py): spa finds the ground
  through its own level data, not the picture's, so the act's collision is packed as spa reads it: plane 1's and plane
  2's block lists (Blocks1 is assets' plane1: the level header at 2A3590 points +1Ah to it), a byte for each of a
  block's 16 cells (its collision record * 2 + the tile's bit 15, the mirrored half GetCollValue adds 0Ah for), and
  one bank of the 27 records' 54 halves (Angle1, Angle2, the FloorMap and WallMap as offsets), the 82 maps of 64 bytes
  and SineVals. All 13 acts pack (4-11 banks after the picture's); no block of their planes shows a tile whose record
  is FFFFh. The level header's sizes are in blocks (NSI1: 200x31); the objects' Y is bottom-up (GetPosY_Invert).
- The reference (tools/ref_trace.py, the local worker's, 2 slips fixed): spa-decomp's `ngpref --watch` logs the writes
  to the player's record (6708-6753, names.txt's Object fields) and the pad (4D40-4D45); the tool makes a snapshot of
  each frame. zone1.txt's act 1 (frames 840-1460, a step every 2 frames): Plr_WaitReady, Plr_Walking and
  Plr_WalkState (178 frames), Plr_Jumping, Plr_JumpState, Plr_Floating (348 frames, the jumps every 40 frames),
  Plr_Stop at the end.
- The port to write (the routines of build/decompiled/player.c and player_collision.c, lines from the local worker's
  maps in build/maps/): the walk (Plr_Walking 1126, Plr_WalkState 1136, Plr_SlopeSpeed 837, Plr_ApplySlope 857,
  Plr_GroundAccel 96 with Plr_IgnoreFwd and Plr_ChkSkid, Plr_CheckRoll 1010, Plr_CalcXYSpeed 1061, Plr_GroundColl
  2215, Plr_ChkStandObj (player_collision.c 16), Plr_CheckStop 897, Plr_CheckNoGrnd 1111 with Plr_ProbeGround 2563
  and Plr_ChkSlowWall 1959, Plr_CheckPush 1028, Plr_CheckJump 427), the jump and the air (Plr_Jumping 1811,
  Plr_SetInAir, Plr_JumpState 1860, Plr_Jump_Up 1941, Plr_Floating 1874, PlrAirDrag 2056, Plr_IsOnGround 2881,
  Plr_RotateTo0 1981, Plr_LandSpeed 2003 with CalcAngle and AtanTable), the probes (player_collision.c's BGCollChk1
  to 4, ChkFloorSens, GetCollDataPtr; level.c's GetCollValue and GetLevelTileXY; math.c's DoSineLookup), and what
  DoPlrMainAction does to the record (Plr_LockScrX, Plr_FrameChecks' timers). In C of 16 bits, the arithmetic spa's.
  The check runs in the ROM: a test build starts the player with the reference's record at a step and gives it the
  reference's pad, step by step, from a table; the runner's --watch gives its record, compared with the reference's
  for every step (X, Y, their fractions, the three speeds, the angle, the flags, the state).

- 11-12-2026, the port (src/player.c, src/collision.c): the walk, Plr_Stop and idle, the jump, the fall and the
  landing, looking up, the crouch, the spin dash and the roll; the probes BGCollChk1-4 and GetCollDataPtr; CalcAngle
  with AtanTable (packed after SineVals); Plr_LockScrX (spa's camera X kept by the caller: spa_camera_x); CheckWater
  (the water level: water_level, 0 in the ROM until the converter writes each act's level entry's Water). Not ported
  yet: the objects (Plr_ChkStandObj, the Hb lists), the animation scripts (Action, AniScript, Plr_ChkBalance), the
  palettes, the sounds, the camera's Plr_MoveScrPosY (the look's pan), death (CheckBGDeath, CheckDeathPit), the rings
  in the tiles, free movement.
- The dual check (tools/host_test.py, tools/host/dual.c): spa-decomp's MSVC build of spa's routines and the port's C
  run side by side on the PC (Visual Studio Build Tools' cl, /std:c11 /MD). For each step of a control script it loads
  ngpref's dump of the frame before (made once, in build/ref/dumps), takes the pad and GlobalTimerLo from the frame's
  own dump, runs spa's state (call_code, after SavePlrPos) and the port's, and compares the records (all but the links,
  the animation's and the palettes' bytes); spa against the dump is the harness's own check (it differs where spa
  touched an object, which the check leaves out: PushHbCount 0, StandObj 0). --fuzz N changes the pad, the ground
  speed, the facing, X, Y and the angle N times a step; --chain L goes on L steps from there, the port and spa each
  from its own record, with a pad that mostly keeps its buttons. A step into a state the port does not have is counted
  apart, and so is a fuzzed step within 48 pixels of the act's top or bottom: there spa reads its plane's list far
  past its end (another part of its ROM; the MSVC build crashed on it in Cosmic Casino 2), and the port finds nothing
  (half 0). zone1 (297 steps) and the 12 acts' objects_ recordings as played: 0 differences in the ported states (a few
  in the first runs: the water and the steps into states not ported, counted apart since). The fuzz of zone1 with
  chains of 60 (1,779,237 steps) and of the 12 acts with chains of 40 (0.2 to 1.4 million steps each, Secret
  Plant 2 in and out of the water): the only differences are Idle's look up or down, whose condition reads Action,
  which the balance's animation script sets in the same step (stage 4).
- The ROM against the same: tools/make_test.py (a stretch of a reference) and tools/make_chain_test.py (the dual
  check's chains, --trace; the local worker's, right at the first try) write the test data, build.py --test or
  --test-chains builds a ROM that runs them (main.c's TEST: each chain's record, then a step for each pad, the record
  copied to test_shot), and tools/compare_steps.py compares the runner's watch with the reference. zone1's 297 steps
  and 30 chains of 60 steps (rolls, spin dashes, crouches, looks, stops) match spa in every step.
- SDCC 4.5.0 #15242's z80.lib has a bug: ___mulsint2slong ((int32_t)a * b of two int16_t) takes the operands' signs
  from bit 7 of their low bytes; 62 * 0x90 came out negative and a roll on a slope ran off at full speed (found by the
  chain test ROM). src/sdcc_fix.c gives both of that module's symbols with the high bytes tested, and the linker takes
  them before the library's.
- The cost (tools/profile_rom.py on the test ROM, frames 20-600 of zone1's walk and jumps): ~36,000 busy cycles a
  step of 119,472, the camera's and the level's flush included. GetCollDataPtr (tile_at) is the biggest part: in SDCC's
  C it took 32,850 cycles a step with the row's division; tables for the rows, a cache of the last 8x8 cell (the
  probes scan a pixel at a time) and Z80 assembly bring it to 9,400. The probes' loops (coll_chk1-4, ~8,300) are the
  next part to measure for assembly when the objects come. The Pocket's profile counts instructions, not cycles: the
  ratio between the two CPUs is left for the whole step, with the objects.
- spa's camera (src/camera.c, c4ae39d): CamFollowPlrX and CamFollowPlrY (the player's place on the screen eases 2
  pixels a step in X and 4 in Y, the move asked kept in the limits, one way unless CamTwoWayX/Y, Sky Chase's pixel a
  step, nothing while DeathMode), Plr_MoveScrPosY (the look's pan) and RefreshPlaneCam for plane 2. The dual check
  loads the camera from spa's RAM and compares it after the player's step and after RefreshCameras (spa's against the
  dump too: the camera moves after the player, in the same step): 0 differences over the 12 acts' recordings and their
  chained fuzz. The harness gives the runtime a quiet interrupt controller (spa's EI asked a NULL one) and runs spa
  under __try.
- The Game Gear's camera: spa's X, and Y counted down from the act's top, 4 lines under the Pocket's: the Game Gear
  shows the middle 144 of the Pocket's 152 lines (H - 0x94 - Plane2_PosY, tools/make_campath.py and main.c's
  GG_CAMERA_Y). spa's look pan and screen places stay the Pocket's.
- The level by any step (src/level.c): the window is the screen's 21x19 cells and 2 more on each side (25x23, in
  the 32x28 name table), kept in the act; level_move brings as many columns and rows as the camera crossed; a move of
  more than 4 cells, or one the queues have no room for, brings the whole window with the screen off (spa's camera
  jumps: the act's start, a death, the dumps' gaps). tools/scroll_budget.py (the local worker's draft, two slips fixed)
  simulated the cache along the 12 recordings' cameras: a step brings ~6 new tiles at the 99th percentile, 33 at
  most; with a margin of 2 and 12 tiles a step, 0 to 5 steps an act show a cell late. The flushes: the VBLANK after
  the step sends the scroll registers first, then 64 name table entries and 4 tiles at most; every other VBLANK (the
  one in the middle of the step, and those of a step that overruns) sends 12 tiles from the frame interrupt, which
  keeps the step's mapped bank. What a flush leaves waits for the next, in the margin. The frame interrupt is held
  off while the whole window is brought: its read of the VDP's status between the two bytes of an address made the
  tiles go elsewhere (the screens wrong after every jump until the cells came again).
- tools/check_campath.py moves each act along its recording's camera in the ROM (build.py --campath, main.c's
  CAMPATH) and compares every step's screen with the act drawn in Python: over the 12 recordings (118,630 steps),
  4 screens show a cell late (camera moves of 3 cells or more in a step), the jumps' frames are counted apart (14 to
  72 jumps a recording), and no VDP write falls in the display (the runner's --vdp). tools/check_acts.py's
  serpentine (8 pixels a step) gives every screen the same in the 13 acts.
- The normal ROM plays: build.py starts the act from spa's player and camera in the act's first dump
  (tools/make_play.py; --play DUMP for another), the pad is spa's (the Game Gear's 1 and 2 are A and B), and each step
  runs the player, RefreshCameras and level_move; Sonic was a box of sprites of RadiusY until stage 4 brought his
  frames (VRAM's tiles 384-447 are kept for them, the cache has 384 slots). A run with a pad script (build/play) shows the
  camera following him through Neo South Island 1, every screen the act's but the box, no VDP write in the display,
  ~74,000 busy cycles a step of 119,472 (the frame interrupt's tiles included). --free-camera builds stage 2's ROM
  (tools/check_acts.py).
- RAM: the cache and the queues take ~6,200 of the 8,192 bytes (shown 1,792, slot_of up to 1,254, users, tile_in and
  free_slots 768 each at 384 slots, the queues 896); the objects of stage 5 will need some of it back (shown[] with
  9-bit slots, or the slots' tables in fewer bytes).

## 4. Sprites and animation

Sonic's (and Tails') frames as Game Gear sprites (one 16-colour line for all), the animation scripts, the 8 a line
(the special stage's clear messages to the plane).

- Check: the sprites' positions and frames per step are the reference's; the screens show them.
- Decided (Sebas, 11-12-2026: "Compartir"): line 1's entries 10-15 are Sonic's 6 colours (PalSlot 0's white FFF,
  blue F55 and black 000; PalSlot 1's skin 2CF, red 00F and green 080), and the level's tiles use them too; the
  level has entries 1-9 for its other colours. tools/convert.py (SPRITE_COLOURS) merges the colours that do not fit
  into the nearest: Neo South Island 1 3 -> 8 colours merged, 2 8 -> 10, Aquatic Relix 1 6 -> 8, 2 8 -> 13, the
  other acts none, and every act's pixels are otherwise its own (0 differ).
- tools/convert_player.py: each of the 133 fids of Player_SprList (Sonic's words, 3D35F4) is drawn as spa draws it
  (layer 1 over layer 0, a layer's earlier pieces over its later ones, the column pieces) and cut into 8x8 tiles,
  once per flip (the Game Gear's sprites do not flip): 532 frames, 5,590 tiles, 15 at most in a frame. The first bank
  (PLAYER_DATA_BANK) holds spa's bytes 398726-39939E (the player's animation scripts, the walk's, run's and roll's
  frame tables and Plr_AngledAni) and player_frames; 12 banks after it hold the frames. tools/test_convert_player.py
  decodes the C again and compares every frame with spa's drawing rules: 0 differ.
- src/anim.c: DoAnimScript's commands 00-07, 0A (the 10 conditions), 0C and 0E, at spa's addresses (AniScript holds
  spa's), and Plr_AngledSpr; the objects' sprites (01, 04, 0E) wait for stage 5, and 08, 09, 0B and 0D are in none
  of the ported states' scripts. src/player.c: SetupObjAni, DoPlrMainAction (CamFollowPlrX and Y add the camera's
  move to the screen place the script works on, camera.c's cam_follow) and DoPlrMainActSpr, the scripts each state
  sets (skid, push, look up, crouch, spin dash, idle, jump) and the balance (Plr_ChkBalance). An endless wait writes
  spa's xwa0 into AniTimer: after a frame that went into the sprite list it is the list's link, which the port takes
  as the list's end (FFFFh); with an object's sprite of a lower key in the list (stage 5) spa's differs.
- src/sprites.c: two buffers of 16 tiles (VRAM 384 and 400). A new frame's tiles (480 bytes at most) do not fit
  after the level's flush in the step's VBLANK (sent there, 2,473 writes fell in the display, to line 26), so the
  frame interrupt sends them in the VBLANK in the middle of the step, to the buffer the SAT does not show, and the
  next step turns the SAT to it: the frame shows one step after spa's (its place is the step's). The step's VBLANK
  writes the SAT; a piece off the Game Gear's screen is left out. Pocket (x, y) is Game Gear (48 + x, 20 + y).
- The checks: dual.c compares AniScript, AniTimer, AniSpeed, SprPal, Action, AniFrame and AniTmr and the frames
  drawn (spa's sprite list against anim_draws). zone1's 297 steps: 0 differ; the fuzz of the 12 acts (chains of
  40, 8.99 million steps): 0 port differences; zone1's chains of 60 (1,779,308 steps): 0 differ. The test ROMs:
  zone1 297 of 297 and 30 chains 1,800 of 1,800 steps with the animation's fields. The chain test now takes spa's
  camera at each chain's start (dual.c's trace, camera.c's cam_load) and runs its own (cam_refresh), as the PC's
  check: it used to set only the camera's X, spa's after the step, which the screen place's Y now shows. tools/
  check_acts.py (3 acts) and check_campath.py (4-2, 6-2, 1-1) as in stage 3 (6-2's 2 screens a cell late come after
  moves of 34 and 35 lines in a step).
- The ROM plays with Sonic's frames (build/play's pad script: stand, run, jump, roll, crouch, spin dash, behind the
  waterfalls' plane), his feet on the ground; no VDP write in the display; 78,756 busy cycles a step (median), 95%
  under 119,562, 62 of 1,220 steps over the 119,472 of a 30 fps step (122,407 at most), against stage 3's 74,082 and
  122,281. The fixed ROM's code is 18,979 bytes of 32 KB (the player's data went to its bank: in bank 1 the chain
  test's data overflowed it).

## 5. Objects

The object table (250 slots), its loading by camera range (LoadObjects, IsInObjectRange), rings, monitors, springs,
enemies, lampposts, the signpost.

- Check: the scenarios objects_1-1 ... objects_6-2 and posts_*: the objects' table per step is the reference's.
- RAM first (Sebas, 11-12-2026: "anda con la A", shrink the level cache rather than the cartridge's RAM): spa's 31
  object records are 0x4C bytes each, every byte used, and all 31 are in use at once in Secret Plant 1 (28 in 1-2
  and 6-1; 15 the most common), about 2.6 KB with LvlObjFlags and the palettes, and the ROM had 1.6 KB left. The
  cache's slot is now a byte (VRAM's tiles 0-254; the window shows 172 different tiles at most over the 13 acts):
  shown, slot_of and free_slots are bytes, users and tile_in stay 16 bits. RAM 6,582 -> 4,197 bytes; the 13 acts'
  screens the same, the step ~5% cheaper (byte tables: Neo South Island 1 32,485 -> 30,306 cycles median); the 12
  camera paths: 5 screens a cell late after moves of 17 to 35 lines in a step, as before. VRAM's tiles 256-447
  (192) are the sprites'.
- spa's list (system.c's loop: each record's State in list order, from the root): the root, the game's mode, the
  palette animation, the player (6708), the power-up (6754), the HUD, LoadObjects, then the act's objects as its
  children. Neo South Island 1's 20 types each run their own program (ObjectPtrList's entries): spikes 01-02, path
  swap 03, springs 04-0B, item 0C, puzzle piece 0D, lamppost 0E, signpost 0F, special stage ring 11, duel wall 13,
  platform 18, breakable wall 1C, Coconuts 1D, Chopper 20, Buzzer 21, corkscrew 22.
- The whole first, then the parts (Sebas, 11-12-2026: "hacé lo más abarcativo y después afinás", "de mucho a poco";
  no optimizing before it is complete; the Game Gear first, not the PC). The scope (tools/object_routines.py, the
  same with 1 thread and 12): the States the 12 objects_ recordings run after LoadObjects and every type's first
  state and generic program, with all they call in spa's decompiled C, are 1,038 routines, 23,640 lines
  (badniks.c 2,670, zone_gigantic_angel.c 2,055, objects_common.c 2,023, bosses.c 1,982, ...). By hand they would
  be a thousand ports; instead spa's decompiled C is built as it is by SDCC, on the port's layer under it.
- The layer (tools/object_interface.py, over the 967 routines that are in the C): spa's C reaches the console only
  through a few names: ram_at and RAM8/16/32 (133 of spa's RAM variables), data_at, data8/16/32, TABLE8/16/32 and
  ngp_read*/write* (spa's ROM, and 8 constant addresses of the bus), LINKED/IN_PAGE/AS/AT (macros), xiz, xiy,
  memory_sp, call_code, ngp_object_end, ngp_frame_wait, ngp_invalid_jump, tl_lifted_div8/div16. The port gives its
  own ngp/game.h under spa's program.h (read from spa-decomp as it is): ram_at maps spa's RAM addresses to the
  port's (the records at their own addresses, objects.h), data_at maps spa's ROM bank to slot 2 (pack_spa_rom.py).
  The objects draw into spa's RAM (the sprite list), which the port turns into the Game Gear's SAT.
- First measure: SDCC 4.5 builds spa's objects.c (1,425 lines) with all of program.h (structs with unions,
  _Static_assert; #pragma pack ignored, as the Z80 never pads) with warnings only: 18.4 KB of code, ~13 bytes a
  line, so the 23,640 lines are ~300 KB. Code past 32 KB is devkitSMS's banked code (SDCC's __banked: a call
  through a trampoline in bank 0 pages the callee's bank into slot 1 and back), each generated file in its own
  BANKn segment; the data stays in slot 2. What never pages out must fit in bank 0 (16 KB), and the port's own
  fixed code is 19 KB: some of it moves to banks too.
- As it comes (Sebas: "compilar así como viene"): all of spa's decompiled C, 57 files, builds with SDCC on the
  port's ngp/game.h with 0 errors: 923 KB of Z80 code, 110 bytes of globals. The only mechanical step:
  tools/extract_spa_objects.py --all puts the 3,117 functions __banked into 93 files of at most 16 KB of code (code
  banks 100-192, slot 1; the largest 14.7 KB), and writes table.c's table of code by address as a switch
  (ngp_game_call), as SDCC's pointers cannot reach a __banked function. What the decomp could do better goes to
  docs/spa_decomp_notes.md, fixed there in a session of its own.
- spa's RAM (Sebas, 11-12-2026: "si se puede y no afecta rendimiento, dale", "tenelo flagueado que hay que
  mejorarlo"): spa's work RAM is 12 KB (004000-006FFF), the Game Gear's 8 KB, the port's own 4.2 KB, and the objects
  alone touched 8.4 KB in 2,000 frames of 1-1. So spa's RAM is the cartridge's (the Sega mapper's 32 KB: FFFC bit 3
  puts it in slot 2): ram_at(a) is 0x8000 + (a - 0x4000), byte for byte spa's, paged in while spa's C runs. A read
  of ROM (data8/16/32, the port's own banks) pages its bank in and the RAM back after it; a struct of spa's ROM read
  through a pointer (program.h's 72 macros over data_at) is copied to a small buffer of the system's RAM, so that no
  pointer to the ROM lives while spa's RAM is written.
  **TO IMPROVE (performance):** two mapper writes (~30 cycles) on every read of ROM, and the copies; measure on the
  ROM and cut them (keep a bank mapped across a run of reads, data in the RAM's other 16 KB) once all is in.
- It links (12-12-2026): tools/build.py builds spa's whole C into the ROM, 0 symbols left; src/spa/layer.c is the
  layer (spa's memories, the bus, call_code by ngp_game_call, an object's end by longjmp) and src/spa/tlcs900.c the
  helpers (written by the worker, 0 differences from spa's runtime's on 2 million cases each). The banks of the 4 MB
  ROM: the act's data (24 banks for 1-1, 31 for 4-2, the most), spa's whole ROM after it (128 banks,
  tools/pack_spa_rom.py --all), spa's code after that (65 banks, packed by each function's bytes: build.py measures
  them in SDCC's objects into build/spa_code_sizes.txt and packs again when a bank comes out over 16 KB; by lines it
  was 93), 4 of table.c's code by address, then one of the port's modules that are not the frame interrupt's
  (player, camera, collision, anim: their functions __banked, src/banked.h); 255 is src/bank255.c. For 4-2 the last
  is about 229. The fixed code (bank 0) holds what spa's banked code calls and the frame interrupt's: 11.5 KB of 16.
  **TO IMPROVE (banks):** spa's ROM is carried whole, its TLCS-900 code (which the C replaces) with it; carrying
  only its data would free banks. A build takes 2 minutes now (spa's C compiled every time): compile only what
  changed.
- What the check needs (12-12-2026, the runtime mapped by the worker: build/spatest/runtime_map*.md): spa's C is
  run by ngpref --run-decompiled from the hand-over (MAME's core runs the BIOS up to the cartridge's entry, then
  ngp_game_entry), and its RAM frame by frame depends on the console's model, not on the C alone: under --timing
  frames the C takes no time, its waits (ngp_frame_wait, ngp_halt) move the time to the next event
  (runtime/src/console.c: a line's start, an HBLANK's end, the RTC's second, the VBLANK), and the interrupts are
  taken there, by the TMP95C061's priorities (tmp95c061.c), each handler a C function found by the BIOS's vector
  (FFFF00 + vector). spa uses three: the VBLANK (INT4, 2000A0), the sound Z80's (INT5, 200243) and Timer0 (3A59D4,
  counting the K2GE's HBLANKs: the raster). The sound CPU runs its own driver (decompiled too) and answers by Z80Comm
  and INT5; the pad, the clock and the flash are read by I/O. The recordings' dumps (objects_1-1: every 2 frames
  from frame 1) can be checked only with that model on the Game Gear's side.
- The check's design (Sebas, 12-12-2026: "Runtime tal cual"): the test ROM runs spa's C from the hand-over with
  spa's runtime compiled as it comes for the Game Gear: console.c (the time), tmp95c061.c (the timers, the
  interrupts' priorities, the DMA), k2ge.c (the line events), bios.c, frames.c, sound_cpu.c with the decompiled
  sound driver (build/decompiled_sound: SoundReset/IRQ/NMI/MainLoop, its RAM by SOUND_RAM8 over a port
  sound/support.h); these compile with SDCC with no error but for portability (docs/spa_decomp_notes.md, 10). The
  layer takes machine.c's place (the bus; its board struct holds 32 KB of flash and cannot fit, note 11) and
  game.c's (ngp_frame_wait = a step: ngp_console_step, then the interrupts taken as take_interrupts/run_handler
  do, the handler by the BIOS's vector FFFF00 + vector, table.c's BiosVectors). spa's whole space 4000-BFFF is the
  cartridge's RAM: 4000-7FFF (work and sound RAM) bank 0, the K2GE's 16 KB bank 1. A step is NGP_FRAMES_STEP = 8
  master clocks (a frame 102,485): slow, and exact.
  The reference is the same C on the PC: spa-decomp's build/bin/ngpref_decompiled.exe with run_scenarios.py's
  command (--timing frames, --runtime-board, --run-decompiled, --decompiled-sound, the copies, --z80-code), from
  setup.nv and tests/controls/objects_1-1.txt. The BIOS hands over at time 46,506,378, frame 454:
  --handover-state (the memories: work RAM, Z80 RAM, I/O, K2GE, the flash's writes: 32,840 bytes) and
  --handover-run (the time 46506378, next_second 49152000, the clock, the TMP95C061's and the T6W28's members) are
  in build/spatest/ref, with the dumps of frames 454-700 (a dump is the RAM at its frame's VBLANK, after that
  frame's script events). The hand-over (line 156) comes after frame 454's VBLANK: dump 454 is the BIOS's, and the
  C's first frame end is 455's. The registers ngp_game_entry takes are bios.c's boot's (xhl3 5040, xix FF23C3,
  xiy FF23DF, xiz 6480, xssp 6C00, the rest 0).
  Built (12-12-2026): tools/build.py --test-spa LAST writes build/spa-test.gg (3.4 MB): the hand-over's memories,
  the frames' sums and the script's events in banks 2-4 (tools/make_spa_test.py, sums in threads), spa's ROM and
  code as in the ROM, spa's runtime in 7 code banks after them (tools/extract_spa_runtime.py: the files as they
  come, every function __banked, the Z80's RAM pointed at the cartridge's RAM, the K2GE's line start paged, no
  picture drawn; the hosted stubs in src/spa/hosted). src/spa/board.h splits the layer's memories from the board: src/spa/board.c
  is the ROM's (the K2GE kept, the waits the VBlank), src/spa/test/board.c the test's (machine.c's bus and I/O,
  game.c's interrupts, ngpsound's start of the decompiled driver, the check at each frame's end). Bank 0 holds
  14 KB. tools/check_spa_test.py runs it on HTMLGEAR (tools/ggrun.mjs --stop-when, --cart-ram, --ram) and lists the
  bytes not the same as spa's. A spa frame takes about 7,000 Game Gear frames (12,800 steps of the console).
  Found on the way: spa's ROM in the Game Gear has the Z80 driver's code as zeros, as spa's assets have it (the
  reference's C copies those zeros to the Z80's RAM; tools/pack_spa_rom.py, 1,895 bytes from records.txt and
  z80_code.txt); and an object's end (longjmp) skips the banked calls' returns, so call_code puts slot 1's bank
  back by hand (src/spa/layer.c), or the object loop would go on in the bank of the routine that ended.
  And SDCC 4.5 reads a `__banked` function's hidden result pointer (a result wider than 4 bytes: uint64_t) 3 bytes
  off, as it does not count the banked call's bank byte and second return for it (it does for the parameters): the
  console's time went over 53B0-53B3 of spa's RAM. The runtime's 4 such functions (ngp_console_now, _frame,
  ngp_sound_now, _cycles) stay plain functions of their bank, and NAME_to(&result), __banked, hands their result out
  (tools/extract_spa_runtime.py, WIDE_RESULT); spa's own C has none.
  And machine.h's NGP_FRAME_CLOCKS, 515u * 199u, is 36949 in SDCC's 16-bit unsigned (warning 165): the console's
  VBLANK came at its first step. console.c's FRAME is rewritten as a 64-bit product, and the build stops on
  warning 165 (docs/spa_decomp_notes.md, note 13).
  spa's C counts on a 32-bit int everywhere (note 15: `~0xFF00u`, `(uint16_t)period * 0x3E8u`): tools/widen_int.py
  preprocesses each file with SDCC and reads it with libclang as the PC does (32-bit Windows: int 32 bits, SDCC's
  stdint short / long / long long), and casts the operands of every operation typed int or unsigned int to int32_t
  or uint32_t; build.py compiles spa's C, its table, the runtime and tlcs900.c from those copies (37,934 operations
  in spa's C, 1,836 in the runtime; the code 1,064 KB in 70 banks, about the same). The threaded run is byte for
  byte the one-thread one (6 s against 23). TO IMPROVE: an operation whose result is cut to 16 bits at once (an
  assignment to a uint16_t) needs no cast. With it frames 455-457 are spa's to the byte.
  The flash's save (frame 458 on: the game writes SaveBlock1 3F8000 and SaveBlock2 3FA000, 3 KB each): the test
  board has MAME's flash commands as spa's runtime has them (src/spa/test/flash.c, drafted by the local worker) and
  keeps the parts of the save area spa's dumps show written (make_spa_test.py: SPA_TEST_SAVE_KEPT, 6 KB in the Game
  Gear's RAM, the stack above them; check_spa_test.py warns when the stack nears them); a write elsewhere stops the
  run. The layer reads the cartridge through the board's flash, and a ROM struct larger than data_copy's copies
  (SaveBlock) is read by its fields (tools/extract_spa_objects.py, large_structs).
  The fixed code must end before 0x4000: past it the Z80 reads whatever bank slot 1 holds, and SDCC's link does
  not say so. With flash.c in it the test ROM's ended at 425C: __mullonglong's helpers at 4005-4079 ran console.c's
  bytes from bank 207 and the stack fell through the variables (to D466, the save's FF in it). flash.c has a code
  bank of its own now (its functions __banked), and build.py stops both ROMs when the fixed code passes 0x4000
  (fixed_code_fits: the test ROM's ends at 39E7, the normal one's at 33BC).
  RESULT (12-12-2026, 7a0b605): build/spa-test.gg PASSES: every frame from 455 to 700 of objects_1-1 is spa's to the
  byte (work RAM, Z80 RAM, K2GE, I/O; the stack skipped as spa's checks skip it), the save written at frame 458
  included. 990,417 Game Gear frames (905 s in ggrun), 3,181,710 steps of the console, its end at 71,715,295 master
  clocks; the stack down to DE5E, 310 bytes above the variables.
- spa's game in the playable ROM (Sebas, 12-12-2026: "Vamos con A": spa's decompiled C is the game; the hand-ported
  player, camera and animation of stages 3-4 stay as the fast replacements of spa's functions where the Z80 needs
  them; the level's and the sprites' drawing are the port's as they are). tools/build.py --spa: spa's game goes on
  from the act's full dump (make_play.py --spa: work RAM, Z80 RAM, K2GE, I/O; only 1-1's, build/ref/dumps/865_*, has
  the K2GE), where it waits in the root object's Gbl_FrameLoop: src/spa/spa_play.c makes that call again and goes on
  with the object loop (EntryPoint's). The ROM's board (src/spa/board.c) keeps the I/O, gives the pad (B0, the Game
  Gear's keys) and takes spa's VBlank interrupt (INT4, vector 2C, priority 4); spa's waits are main.c's play_frame
  (the VBlank, the flush every second one, spa's interrupt, level_move to spa's camera). The frame interrupt keeps
  the mapper as it was (spa's C may be in the middle of a read of the ROM).
  First run (12-12-2026, 1-1 holding right): it runs right, Sonic's ground speed grows by 32 a pass as in spa's
  recording, but a pass takes about 100 Game Gear frames (6.1 M cycles, 55 M in 900 frames for 9 passes): 51 times
  the 119.5 K of a step. Where (tools/ggrun.mjs GGRUN_PC_CYCLES, by function): the layer 65% (data_copy 15.3,
  ram_at 14.7, board_write8 10.8, ngp_write8 7.9, gg_rom_copy 4.4, ngp_read8 3.2, ngp_write16 2.5, ...), spa's
  VBlank's copy of the sprites and palettes to the K2GE's RAM (CopySprites 4.9, CopySprToVDP 3.8, ApplyPalettes 2.7,
  RefreshPalettes 1.7, LoadPaletteLine 1.4), 32-bit products 5%. Without the layer's cost a pass would still be
  about 2 M cycles, 18 times a step: the layer first, then spa's hot functions by the hand ports.
  The layer's RAM and ROM (12-12-2026): ram_at is an index into an array at 8000h (__at), with no call and no test
  (an address outside spa's RAM falls on it by its low 14 bits; in line with a test SDCC took 20 minutes over one
  file, and a number cast to a pointer made it fail inside); 489 fields of ROM structs are read by themselves
  (extract_spa_objects.py's struct_fields) instead of copying the struct; data16/32 page the bank once, and the
  cartridge's reads skip the board's flash while it reads as the ROM (board_flash_reading). The test ROM still
  passes 455-700 to the byte (680 s in ggrun against 905). The game: 9 -> 11 passes in 900 frames. Left: writing
  the K2GE about 45% (spa's VBlank's ApplyWindow, CopySprToVDP, RefreshScroll, ApplyPalettes, CopyReqTileMaps,
  DoMapQueue and Gbl_SegaScreen's CopySprites, RefreshPalettes, UpdateLvlMap, through ngp_write -> board_write8,
  bytes the Game Gear does not use), the ROM's reads and 32-bit products about 25%, spa's own logic about 28%: even
  with none of the first two a pass would be about 11 times a step. (GGRUN_PC_CYCLES credits a static function to
  the global before it.)
  The K2GE's copies left out (12-12-2026): in the playable ROM (--spa) the 9 functions of spa that only copy to the
  K2GE (ApplyWindow, CopySprToVDP, RefreshScrReg, ApplyPalettes, CopyReqTiles, CopyScr1Buf, CopyScr2Buf,
  DrawMapColumn, DrawMapRow; build.py's SPA_VIDEO, extract_spa_objects.py --left-out) are src/spa/spa_video.c's: the
  same RAM and registers after them (results, p_ arguments, xiz, NeedPalRefresh), no copy. The Game Gear draws from
  its own layer and nothing of spa reads the K2GE back; the test ROM keeps spa's. The ROM's reads go by bytes
  (layer.c's rom_paged: the bank from the address's high and middle bytes, a word or a long in one read, the bus's
  ngp_read16/32 too), and the VBlank's vector is read once (it was 4 searches of the BIOS's tables a VBlank). The
  game: 11 -> 20 (the copies) -> 23 passes in 900 frames, about 20 times short of 30 a second. Left: CopySprites and
  AddSpriteObject 16% (spa's sprite list, which the sprite layer will draw from), the ROM's reads about 25% (two
  mapper writes each: spa's RAM and ROM share slot 2), the 32-bit products 12%, RefreshPalettes and LoadPaletteLine
  7% (the fades in spa's RAM).
  The act's speed (13-12-2026): the act's sprites drawn from spa's SpriteRAM, its tiles from spa's ROM (screen.c),
  their colours given one CRAM entry each (9-15, the level's 1-8 shared, the nearest when none is left: Sonic was
  yellow); the ROM's data8/16/32 in assembly; spa's hottest functions written by hand in src/spa/spa_hand.c
  (build.py's SPA_HAND, a code bank of its own): RefreshPalettes, CopySprites, AddSpriteObject, the collision's
  tiles (GetLevelTileXY, GetCollValue, GetCollDataPtr) and the player's sensors (BGCollChk1-4). Each is checked
  against spa's own on the PC by tools/check_hand.py (tools/host/hand.c: the zone's 298 dumps, each with random
  inputs, all of the RAM and the registers compared; bugs planted on purpose are caught). The Game Gear shows 8
  sprites a line: when a line has more, the sprites' order turns every other frame; convert.py gives a cell the
  priority bit only when plane 1 covers half of it (a ring's cells hid Sonic's body). build.py stops when the RAM's
  variables leave the stack under 384 bytes (it went over them). 27 -> 77 spa steps in 2,000 frames, about 13
  times short of 30 a second; the profile is flat now (its top 7%): the rest is most of a frame's code by hand.
- The check: a test ROM runs the whole list from a dump of spa (objects_ recordings) and compares the RAM with the
  next dump; putting a step together from two dumps does not work (the records before LoadObjects take and give
  back pool records in the step, and the list closes into a loop).

### The speed's objectives (13-12-2026)

The goal is 30 fps, as on the Pocket (Sebas: "yo quiero llegar a 30"): a spa step every 2 VBLANKs, 119,472 cycles,
1,000 steps in the 2,000-frame measure (`--play` from dump 865, holding right). The ROM does 85: about 1.4 million
cycles a step, 12 times over.

What the numbers say:

- spa's decompiled C is still the TLCS-900's registers lifted (spa-decomp's `docs/notes-typed-c.md`): six of them
  stay globals in ~1,660 functions reached by address, because 47 entries read what the routine before left. Its
  typed C (a batch a register, then each variable split into the parts it uses; ~18 days) gives back the work done
  only to keep the CPU's state. XHL alone: 85 -> 97 (a run that drifts with the speed: +5% in its first 400 frames).
  Its ceiling: spa's generated C, with what it costs in SDCC's runtime and the layer's reads, is ~57% of the time;
  all of it gone would be ~2.3 times, ~195 steps.
- Stages 3 and 4 ported the player, the collision, the camera, the level's window and Sonic's sprites by hand in C
  and assembly, checked step by step against spa: 78,756 cycles a step (median), all but the objects and the HUD.
  30 fps is in reach only that way: each frame's work in 8 and 16 bits, ~40,000 cycles left for the objects, the
  rings and the HUD.
- The Pocket spends 20-25% of its CPU in an act and 39-70% at an act's start or a life lost: those steps run over
  on the Game Gear whatever is done.

The milestones, each measured on the bench of M0:

- M0, the bench: cycles per spa step on the same game state (inputs given per spa step, not per GG frame, so a
  faster ROM plays the same game), and an inclusive budget per part of the step against 119,472.
- M1, spa's typed C (in spa-decomp, its plan's batches): each batch built here with `SPA_DECOMPILED` and measured.
  Expected ~2 times (170-195 steps); it also gives readable C with real parameters for M2's ports. Batches 0-8 take
  the registers out; 9-15 (14-12-2026, Sebas: "tenemos que quitar la dependencia de la arquitectura") take out the
  rest of the TLCS-900: the RAM as C variables, the objects and states as pointers, the ROM's data as C data, the
  widths, the hardware behind an interface, checked by the Pocket's RAM written from the C. With them `layer.c`'s
  `ram_at` and `data_at` go (spa-decomp's `docs/notes-typed-c.md`, "Past the registers").
- M2, 20 fps (667 steps): the hottest per-frame code ported by hand to 8 and 16 bits, each function checked against
  spa's with tools/check_hand.py. First stages 3 and 4's player.c, collision.c, camera.c and anim.c, already
  checked against spa, in place of spa's own in the `--spa` ROM; then the object loop, the HUD and the sprites.
- M3, 30 fps (1,000 steps): assembly in the hottest of what is left; the steps still over 119,472 listed (spa's
  peaks) for Sebas to decide.

M2's measures (21-12-2026, round 5's C, `2adc6ad`; 2,400 frames of `--play` from dump 865). Holding right, cycles a
step over the same steps 3-91; the "turns" run (jumps, a crouch, both ways, its keys given by spa's steps with
ggrun.mjs's `GGRUN_SCRIPT_STEPS`) over steps 3-118:

| By hand, each on top of the last | right | turns |
|---|---|---|
| before | 1,441,075 | 1,117,777 |
| BGCollChk1-4 | 1,344,119 | |
| the player's sensors and ground, the maps' blocks, the division by a byte | 1,230,413 | |
| the HUD, the adding of sprites, RefreshPalettes, CheckCollision, DoSineLookup | 1,015,564 | 857,694 |
| the act's sprites on the VDP (screen.c: the pass and the tiles' rows in assembly) | 938,537 | 786,651 |
| spa's C: references read by data8/16/32, 16 bits where the values fit (tools/widen_int.py) | 916,544 | 758,622 |
| CopySprites and the sprites' list in assembly, the animations' scripts in one function (src/spa/spa_sprites.c) | 802,114 | 692,069 |
| the collision map's cells kept, RefreshPalettes' lines in assembly (src/spa/spa_hand.c) | 711,914 | 602,124 |

The last against the first: spa's RAM, the sprites shown (place and tile) and the CRAM the same after every step of
both (92 and 119). The sprites' drawing went from 195,543 to 123,929 cycles a step (from frame 400). The budget is
119,472 for the whole step: 6 times over still (the turns, 5). Seen, and there before too: a picture for one GG frame with the
sprites half changed, 13 in 291 pictures (14 in 261 before); and the waterfall past x 760 covers Sonic and the HUD
too (its cells have the GG's priority bit, which is over every sprite; the Pocket's HUD is in front).

CopySprites went from 84,270 cycles a step to 41,377, DoSpriteAnimat from 104,440 to 38,505. The assembly
(copy_sprites, list_add) is checked by those runs' RAM, not by tools/check_hand.py, which runs the C beside it: all of
it ran there but the vertical mirror of a layout and the way out to the C (more than 48 pieces, a layout across two
banks, all 64 sprites used). The animations' C: 81,000 cases on the dumps of the twelve acts, 0 differ; no case
had the commands 6 (Copy2), B, C or D.

The collision's points: about 20 a step, and 84 to 89% of them in the 32 cells of 8 by 8 pixels last looked up, kept
with their collision entry and its two maps (chk_tile). RefreshPalettes goes from 34,621 cycles a step to about 17,800
(of its own). Both assemblies are checked by those runs' RAM; the C beside them by tools/check_hand.py (14 functions,
7,748 cases each, 0 differ).

The port's tables were over the flash's save (the Pocket's 7400-7FFF): since d59f664 over the best times, and with
src/spa/spa_sprites.c over its end mark too, so the game took the save as none at every start and wrote it again. Who has
each part of that RAM now is in src/spa/flash.c's table, the save in four pieces of the two banks. Checked in the whole ROM:
turned on, played to act 1, off, and on again with that RAM (ggrun.mjs's `--cart-ram-from`): the marks and the sum
right, no write to the save at the second start.

M1 runs in spa-decomp and M0 and M2 here, side by side: M2's first piece, stages 3 and 4's code, does not wait for
the typed C.

How a function goes to the Z80 by hand (M2 and M3): the typed C is the specification, the one checked frame by
frame; spa's disassembly (the TLCS-900's code the C comes from) is the reference, not something to translate an
instruction at a time (that is the CPU emulated again, 32-bit loads with an index become several Z80 instructions
and IX). From the disassembly: each value's width (every TLCS-900 instruction says byte, word or long), what the
programmers kept in registers through a routine, their tables; and from tools/cpu_load.py each routine's cycles on
the Pocket, the Z80's budget being about 2 to 2.5 times them (docs/cuts.md). The function is written in C or Z80
assembly with its values in the Z80's registers and checked against spa's with tools/check_hand.py.

The data reshaped when the ROM is built (as tools/convert.py does with the graphics): spa's tables of objects,
scripts and pointers hold 32-bit pointers to 24-bit addresses that the Game Gear reads as a bank and an offset.
Packed by the build as a bank byte and a 16-bit offset, and laid out for the Z80 (the fields a loop reads together,
a byte where a byte is enough), the hand-ported code reads less and computes less. Each table packed is checked by
reading it back against spa's.

## 6. The game's flow

The HUD, an act's start and end (the tally), lives, the title and its menu (Start, then Sonic or Tails; Continue;
Options), the save in the cartridge's RAM (SRAMWorkData, without the cut modes' data).

- Check: zone1 from the title to act 2, the same steps as the reference; the save survives a reset.

## 7. All the acts

Zones 2 to 6, the bosses, Last Utopia, Chaotic Space (done 22-12-2026: the top of this file).

- Check: zone2 ... zone6, boss_*, last_utopia, chaotic_space as the reference; cycles per step for each act.

## 8. The special stage

The 78 tube pictures streamed into a double name table over 2 frames, the rings, the clear messages (done 22-12-2026: the top of this file).

- Check: special_stage, special_stage_1, special_stage_7 as the reference.

## 9. Sound

A PSG driver that plays the T6W28's music and effects (spa-decomp's sound data), the SEGA jingle.

- Done 22-12-2026 by playing back what the driver writes (the top of this file). What is not the Pocket's: a song's noise has
  the nearest of the PSG's 3 fixed pitches (the T6W28's has a period of its own; here that is tone 2's, which plays the bass); notes
  under 109 Hz go an octave up; a channel's two volumes are one, and a side only on or off; the driver's 4 ticks a frame
  are one. After an effect the song's note is back at once, not at its next one.
- spa's own driver first (13-12-2026): the Pocket's sound CPU is a Z80 and its T6W28 is the Game Gear's PSG with a
  volume each side, so the driver (SoundDriver.bin at 3E85AE in the cartridge, which LoadSoundDriver copies to the
  Z80's 4 KB; spa-decomp's build/decompiled_sound has it as C and listing.s as assembly, assets/pieces/z80_code.txt
  where its code is) can run on the Game Gear's Z80 almost as it is, instead of a driver written again. What
  changes: its addresses (its RAM at 0000 on the Pocket, somewhere in the Game Gear's 8 KB here), the commands from
  the game (spa's main CPU writes them to a byte the two CPUs share, WriteZ80CmdWait waiting for it to be taken: a
  call here), the T6W28's two writes, a side each, become one write and the stereo register 06h, and the time it
  takes: on the Pocket it has its CPU to itself, here it runs from the frame interrupt inside the step's 119,472
  cycles, so its cycles a frame are measured first.
  What was found (13-12-2026): its C (the test ROM's, compiled by SDCC, each memory access a call) costs ~327,000
  cycles a Pocket frame in act 1-1's frames 455-520, 5 times the Game Gear's whole frame: the driver goes as its
  own Z80 code or not at all. The original's work is estimated at 2,700-2,900 cycles a frame (269 ticks of the
  music, ~650 cycles each; the 33,064 turns of its idle loop, 95 cycles each, taken from the Pocket Z80's cycles in
  those frames; no sound effect in them): 4.5-4.8% of a Game Gear frame. To run it here, it has to be relocated:
  it lives in RAM from 0000 (the Game Gear's 0000 is the cartridge), it writes into its own code (ld ($02D3),hl),
  ~140 of its 16-bit operands are addresses (42 calls, 5 jps, ~90 loads and stores, the ld rr,nn ones told apart
  from constants), it jumps through tables, and the sound groups name Z80 addresses (0A01h, 0FD8h; the sequences'
  pointers to be seen). With its music it takes up to 4 KB, which the Game Gear's 8 KB do not have: a bank of the
  cartridge's RAM of its own, paged in by its interrupt and back out.
- Check: the channels' registers per frame against the reference's T6W28 writes for the same scenario; by ear.

## 10. Endings and the cartridge

The bad and good endings, the credits, the all clear screen; the ROM on the EverDrive GG X7 and in Emulicious (the
one emulator not read).

- Check: true_ending as the reference; it plays on the flash cart.

## 11. The generator (22-12-2026)

What the players download: a program for Windows, macOS and Linux that makes the ROM out of their own dump. `generator/` has it and
the README says what each part does. The ROM it makes is the tested one (sha256 in `generator/layout.json`, checked at the end).

- Checked on Windows, from the package in a clean folder: byte-identical in about a minute, with a dump that has saves in it too; wrong
  files are refused. The pictures (1,713 files) and the sounds (126) made without the emulator are the emulator's, byte by byte.
- The same ROM with the last bit of every sine, logarithm and power changed at random: no other system's C library should change it.
- To do: the macOS and Linux packages (`.github/workflows/generator.yml`), run with a dump on both.

## 12. The first try on a handheld (23-12-2026)

Sebas played it on an Anbernic: act 1 ended with Sonic in his pose and nothing more. The tally waits (tally.c's SETTLE) for four steps
in a row with nothing queued for VRAM, and the rings, which go on turning, queued their tiles every four: with more of them in VRAM
than a VBLANK sends it never came. The checks went straight to the signpost by a lamppost, which brings the screen again, with hardly a
ring in it. Now the rings stop turning when the tally begins, and SETTLE has a limit (90 steps, once the camera is still).

- Check: act 1 walked to its end, 128 times: 16 of the 86 that got there hung before, none now; the 14 acts ended wherever he is; both
  endings and the way to Chaotic Space. On the Anbernic it goes on to act 2.

## 13. The flash carts (23-12-2026)

Two players tried v1.0.0 on real consoles and it did not start (issues 1 and 2). One has a Flash Gear GG Pro, which says ERROR:0X30 and plays games
of up to 1 MB: the ROM is 4 MB, and it cannot be 1. On the way: the EverDrive GG X7 takes 4 MB, but its system is in the last 8 banks (its OS 1.03's
notes), and the game had frames and code in banks 248 to 252. Now it ends at the 247th: the HUD's tiles are in the ROM once and not in each act's
table (src/sprites.c's hud_load puts the act's colours), and the objects' frames fill the ends of the code's banks too.

- Check: the 18,000 entries of the frames' tables and the HUDs draw the same as before (local/same_frames.py); the levels, the endings, random keys in
  the 14 acts and the last boss with noise in banks 248 to 255. On an X7: not tried.

## 14. The first player on a console (27-12-2026)

Issue 3, with a photo and two videos: the game runs on a player's console, and two things were wrong in it.

- The pause's band came out broken in its second and third rows, and what it left under it stayed. pictures_pause read and wrote the name table's
  bytes in pairs 15 cycles apart: right in the VBLANK, where the first row goes, but the console's VDP loses what comes less than some 26 cycles after
  the byte before while it draws, and the other two rows were there. The emulators take them all. Now its bytes go 32 cycles apart, and it ends sooner.
- After Cosmic Casino's boss the camera did not go left again: who went to the right before going down the hole in the arena's middle could not come
  back to it. In spa only the first two zones' bosses leave the camera one way in X (Boss0_EndCamX, Boss1_EndCamX); here it was in the code
  that the bosses share (boss_code.h's boss_end).
- tools/ggrun.mjs's --vdp says now how many accesses came too soon for a console, the shortest gap and the PC of the first, so that the next one is
  seen without a console. It found two more: the menus' rows (pictures.c's vram_out, 21 cycles a byte) and the special stage's results
  (special_result.c's, 16) went on past the VBLANK now and then. Both are 28 now.

## 15. The same player goes on (29-12-2026)

Issue 3 again, with a video of a slot machine; neither is the console's doing, both are seen in the emulator too.

- Cosmic Casino's slot machines: the reels were drawn a row of cells lower than their window, so its top row kept what the map has there, whatever came
  up, and the window's lower edge was covered. reel_y counted from the line over the act instead of its last one. Check: in the 11 machines of the
  two acts the 27 cells written are now the ones that spa's map has for the reels (none was before), and the original's screen beside the port's.
- Neo South Island 2's ramp: the three rings at its top were counted when taken and stayed on the screen. As he runs up it the cells round him are
  written again from the map, without their priority, and the map has the rings still; now the taken ones' are what is under them.
- Check: random keys in the three acts, 29.6 to 30.0 steps a second as in v1.0.2, and nothing too soon for the console's VDP.
- He also speaks of invisible blocks in the second act, with no place yet. Not found: the act's converted picture is spa's, cell by cell, but for the
  capsule, and its platforms are seen.

## 16. After a whole game on the console (30-12-2026)

Issue 3: v1.0.3 played through on a console, with two videos and a photo. The slot machines, the ramp and the pause are right there; the invisible blocks
were his cart's save states. Three more, all of them seen in the emulator too:

- Gigantic Angel 2's first tube let Sonic fall to his death. The tube is an object and moves him along its points, but objects.c's bring() took it out of
  play when the camera was far from its mouth: he went on at the speed he had. Three of the zone's 14 tubes go that far (432, 776 and 824 pixels). Now a
  tube with him in it stays. Check: local/tubes.py goes through the 14.
- SONIC in Secret Plant 2's SONIC GOT THROUGH: the S is over tiles of line 1, whose blue is entry 9. The tally put the capsule's yellow there in
  all the zones, and goal.c has it only in the first: in the others it was whatever the boss had left, black. Now only there.
- Chaotic Space's pause had no grey band: the band's tile is one of the ten that the HUD leaves to that act's stars. The pause uses a copy of
  it in slot 255 now, which no act's tiles reach. Check: local/band.py, the pause in the 14 acts.

## 17. GAME OVER in Last Utopia, and the menus' tiles (31-12-2026)

Issue 3 again, v1.0.4 on the console. Both were seen in the emulator:

- With no lives left at Last Utopia's boss the whole picture broke, and sometimes after any death there. From GAME OVER's first step on, and in a death's
  fade, level_move was not called, and it is what takes the level's queues back to their start. The boss goes on moving and queueing its tiles: the queue
  went past its end, over the RAM after it, and the tiles went to any address, the colours too. Now level_move is called while he is dead.
- In the same place OVER was not seen: the words were drawn last, and the boss's sprites had taken nearly all of the SAT's 64. Now they are first.
- The PUZZLE ROOM came out broken once, right after the game's end, and was right when entered again. It is not the ending's: the menus'
  vram_out sent the two bytes of an address with the interrupts on, and the frame interrupt reads that port, so that the second one is taken as a
  first one and 8 tiles are lost. 2 of 96 entries. The interrupts are off between the two now, in pictures.c and special_result.c, as they
  were already in puzzle.c and ending.c. Any menu could have it. Check: local/pzsweep.py opens the room at many frames and compares the VRAM.
- There was no way out of the PUZZLE ROOM: button 2 went into BUILD. The fade to black reads the pad, and which button it was was asked after it.

## The choice before stage 0 (made: C and assembly, 10-12-2026)

C with SDCC and devkitSMS is faster to write from spa-decomp's C, but its Z80 code is slow, and the step's budget
leaves 2 to 2.5 times the Pocket's cycles. Assembly fits the budget but is slower to write. Recommended: C for the
flow (menus, act start and end, the special stage's control) and assembly for what runs every step (the tile
cache, collision, sprites, objects), decided for each piece by stage 3's measure.

Sebas chose it ("Dale"): SDCC with devkitSMS for the flow, assembly for each step's work, piece by piece as
stage 3 measures.
