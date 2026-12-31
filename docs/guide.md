# How the port is made

Sonic Pocket Adventure written again for the Game Gear's Z80, from spa-decomp's C (which the port reads and never changes): 30 steps a
second as on the Pocket, in a 4 MB ROM on the standard Sega mapper. This page is the port as it is today. How it got here, stage by stage,
is in [history.md](history.md); why some things are not in it, in [cuts.md](cuts.md); what is not the same as in spa, in [missing.md](missing.md).

## The code, file by file

| In `src/` | What it has |
|---|---|
| `main.c` | the loop: a step every 2 VBLANKs, the frame interrupt, what follows an act |
| `level.c`, `acts.c`, `collision.c`, `camera.c` | the act on the screen, the list of acts, where the ground is, the view |
| `player.c`, `player_objects.c`, `anim.c` | Sonic and Tails: movement, states, animation; what the objects do to them |
| `sprites.c` | the player's and the objects' frames to the sprite table |
| `game.c`, `goal.c`, `tally.c` | rings, lives, time and the HUD; the capsule; the act's end and its count |
| `objects.c`, `object*.h` | the list of objects, what brings them in, and the ones that several zones have |
| `zone_*.c`, `boss.c`, `boss_code.h` | each zone's own objects, enemies and boss; what the bosses share |
| `special_stage.c`, `special_result.c` | the special stages and their results |
| `pictures.c`, `puzzle.c`, `screens.h` | the screens out of the acts: logo, title, options, cards, LEVEL SELECT, Continue; the PUZZLE ROOM; what they share |
| `ending.c` | the endings, the credits and the scenes between acts |
| `sound.c`, `save.c` | the music and the effects; the save and the puzzle's parts |
| `*_main.c` | the endings and the special stage in ROMs of their own, to work on them |
| `spa/` | **not in the game**: the layer that runs spa's own C whole (`build.py --spa`), kept as a reference; 6 times too slow. It does not build with spa-decomp's C of today, only with the one of 12-2026's first weeks |

Each file says at its top what it does and which of spa's files it comes from. The names in the comments (`Plr_IdleState`, `Obj0D`...) are
spa-decomp's. The functions that run every step are assembly inside the C, for speed; a comment before each says in words what it does.

| In `tools/` | What it is for |
|---|---|
| `build.py` | the ROM, whole |
| `convert*.py`, `slots.py`, `frames/` | spa's drawings, levels and sound to the Game Gear's formats |
| `pack*.py` | what was converted, into 16 KB banks |
| `grab_*.py`, `capture_sound.mjs` | spa's screens and sound, from the reference emulator |
| `make_captures.py`, `make_layout.py`, `make_skeleton.py`, `make_package.py` | the generator's files and its package |
| `ggrun.mjs` | the Game Gear emulator with no window: keys from a script, screens, RAM, cycles |
| `check_*.py`, `test_*.py`, `profile_*.py` | the checks and the measures |
| `extract_spa_*.py`, `*_spa_*.py`, `object_interface.py`, `widen_int.py`, `narrow_stores.py` | only for the reference (`src/spa`) |

## A step

- 119,472 cycles for each step: 2 VBLANKs. What a step shows goes out 2 VBLANKs after the last by the frame interrupt (main.c's
  count_vblank) and the next one is computed meanwhile, so only the average has to be under it.
- Nothing writes to the video chip while the screen is drawn (a real console loses those writes), but Chaotic Space's horizon and the
  still screens of pictures.c and puzzle.c, which write slowly enough.
- The checks of the place where the player stands are kept while he does not move (player_still).

## Memory

- RAM, 8 KB: the variables end before DC00h, where level.c's tables are; ~1,070 bytes are left for the stack. The special stages' variables lie
  over the acts' (build.py's over_acts), and are zeroed after; the endings' colours are lent to pictures.c (`screens_ram`).
- ROM: 256 banks of 16 KB. The fixed code (banks 0 and 1) has ~400 bytes left. The game ends at the 247th (build.py's LAST_BANK),
  with 5 KB free: the EverDrive GG X7 has its own system in the last 8. The code's banks go after the data's, and the objects' frames after them and in
  the room at the end of all the others (build.py packs them twice: the second time the code's sizes are known).
- VRAM: each act's tiles have fixed places (tools/slots.py); 192 tiles are the sprites'.
- The save (save.c): the cartridge's RAM. At 0 the next act, the farthest one, the emeralds and the options, with a sum; at 16 the puzzle,
  with its own. A save from before the puzzle is still good.

## The game, against spa's

**Flow.** The SEGA logo, the ChevimanPorts splash, the opening's ring, the title and its menu: START, CONTINUE (once an act has been finished:
it lets one choose among the acts reached), PUZZLE, OPTIONS. After 30 seconds, spa's two demos. A step's screen comes on with the act's
third step.

- OPTIONS is spa's GAME OPTION without AUTO POWER OFF: DIFFICULTY (EASY leaves out the objects with parameter 1), TIME OUT (10 minutes),
  PLAYER (1, 3 or 5 lives), SOUND TEST, and the port's PLAY AS. They are saved.
- LEVEL SELECT, the port's: in OPTIONS once Sonic 3's cheat is in (up, up, down, down, up, up, up, up from the splash until PRESS 1; a ring
  sounds), until the console is off. START with button 2 held shows the acts' cards then.
- The Game Over and the Continue are spa's screens and count; the special stages give the continues.
- START pauses, and the song stops (spa's goes on: asked for).

**Levels.** 14 acts, 1.1 MB: maps of 32x32 blocks over several banks. One more act is one more name in build.py's GAME_ACTS, its card in
tools/grab_pictures.py and its objects' types. What passes in front of Sonic is in the level's own plane, by the cells' priority bit; a waterfall's
cells have none, or it would cover all.

**Players.** Tails plays as Sonic does, as in spa's duel, with his frames and his tails. The sprites' line of colours has his six in place
of Sonic's, so each act has its objects' frames twice. In the special stages, where spa has no drawings of him, he is drawn from his act's.
Knuckles does not fit, and spa has about 35 drawings of him, none walking.

**Objects.** objects.c has the list and the common ones; a zone's are in banks of their own, called by act.zone, with their variables over
zone_ram (96 bytes). Their frames are declared in tools/frames/ZONE.py by spa's names. What each one simplifies is said in its file.

**Bosses.** The first and the last are in the name table (wider than the 64 pixels that 8 sprites give), the others are sprites. A boss
flashes when hit by a second frame with its black white. The first one's tiles have a bank just after its act's: level_queue_tile reaches 128
banks from the act's first.

**Special stages.** The tube's pictures are streamed into the name table that is not shown. Some signs are narrower or in two lines, by the 8
sprites of a line.

**Chaotic Space.** After Last Utopia with the six emeralds. The horizon is the backdrop's colour changed line by line by the line interrupt;
the stars and the waves are sprites that give way to the others.

**The puzzle.** The 96 parts are in the acts, each in its place until it is found. One taken is kept when the act is cleared, and goes back
if the last life is lost before. PUZZLE has BUILD (the stock, 11 pages, and the six boards: button 1 takes and puts a part, 2 changes
between the two, START leaves), VIEW (the finished pictures) and INITIALIZE; button 2 goes back to the title. The six pictures' colours have to be on the screen at once, so
each has 4 of its own in the two lines (tools/convert_puzzle.py).

**Endings and scenes.** The scenes with characters are recordings of spa's own, a picture every 2 frames, always with Sonic, as spa's.

**Sound.** Spa's 36 songs and 90 effects, 260 KB: what spa's driver writes to its chip was captured on the PC and made into the Game Gear's
registers, frame by frame (tools/convert_sound.py); sound.c plays them at 1,050 to 1,500 cycles a VBLANK. An effect takes its channels
from the song, by spa's priorities. The SEGA voice is its samples, by the three tones' volumes.

## Building and releasing

`py -u tools/build.py` makes `build/sonic-gg.gg` (`--direct`: with no screens before the acts, for the checks; `--zone NAME`: a zone only).
What it needs is in the README.

The release is the generator, never the ROM (`generator/`: README's "Playing it"). After a build that changes the ROM:

1. `py tools/make_layout.py NAME` and `py tools/make_skeleton.py NAME`: the build's numbers and the program without the game's data.
2. If a screen of spa's was added in tools/grab_pictures.py: `py -3.10 tools/make_captures.py`.
3. `python tools/make_package.py`, with numpy, Pillow and PyInstaller; `.github/workflows/generator.yml` does it for the three systems.
4. The package, in a clean folder with a dump, has to make the ROM byte by byte: it checks its sha256 (`generator/layout.json`).

## How it is checked

The original runs in a reference emulator (spa-decomp's ngpref) and the port in the headless Game Gear, with the same keys:

- Sonic's place, speeds and state, step by step; the objects' places; the sound's registers; the acts' pictures, pixel by pixel.
- Random keys in every act, with each player: steps a second, late steps, writes to the video chip out of time, resets.
- Every screen looked at. We have not tried a real console; a player has (issue 3).
- `tools/ggrun.mjs ROM --vdp FILE` (or GGRUN_VDP=DIR, for the scripts that run it): the accesses to the video chip that come too soon for a real
  console, which the emulators forgive. Only Chaotic Space's horizon, which writes colours, may have them.
