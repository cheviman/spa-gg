# Sonic Pocket Adventure for the Game Gear

A work-in-progress port of Sega's 1999 Neo Geo Pocket Color game *Sonic the Hedgehog Pocket Adventure* to the
Sega Game Gear.

<p align="center"><img src="docs/pictures/screens.png" width="720" alt="The port's title, its zones, a special stage, the bosses and Super Sonic"></p>

It is written again for the Game Gear's Z80, in C and assembly, from the C of
[spa-decomp](https://github.com/cheviman/spa-decomp), the game's decompilation: Sonic's physics, the camera, the objects, the
enemies and the bosses follow the original program step by step, and are checked against it. The levels, the drawings and the
sound are the Pocket's, converted to the Game Gear's formats.

**This repository contains no game data.** spa-decomp extracts everything from your own cartridge dump, and this
port reads it from there when it builds. No ROM is distributed.

## Status

As of 2026-12-23, in a 4 MB cartridge on the standard Sega mapper (emulators, and flash carts that take 4 MB):

- [x] The 14 acts, from Neo South Island to Last Utopia and Chaotic Space, with their objects, enemies and bosses.
- [x] The six special stages, the emeralds, Super Sonic, the bad and the good ending, the credits and the scenes between acts.
- [x] The title, its demo and its menu, the options, the acts' cards, the tallies, the pause, Game Over, Continue, and the save.
- [x] The puzzle: its 96 parts in the acts, the six boards and their pictures.
- [x] Sonic or Tails, chosen in the options.
- [x] All the songs and effects, and the SEGA voice.
- [x] 30 steps a second, as on the Pocket (29.5 to 30.0 measured in every act).
- [ ] Tried by us on a real console (so far on emulators, an Anbernic handheld's among them). A player runs it on Game Gears of
  both kinds, 1 and 2 ASIC, with an EverDrive GG X7 ([issue 3](https://github.com/cheviman/spa-gg/issues/3)).

## Playing it: the generator

You need your own dump of *Sonic the Hedgehog Pocket Adventure (World)*. The generator, a program for Windows, macOS and Linux with
nothing else to install, makes the Game Gear ROM out of it: choose the file, press the button, and the `.gg` appears beside it. The
program holds none of the game's graphics, levels or music, and it checks that the ROM is the one that was tested, byte by byte.

**On a flash cart, it has to take 4 MB ROMs.** The carts with a limit of 1 MB (8 Mbit) cannot run it: the original EverDrive GG and those like it,
the Flash Gear GG Pro among them (a player tried it: ERROR:0X30). The EverDrive GG X7 runs it (a player told us, issue 3): by its maker's notes it
needs its OS 1.03 or later and its FPGA core v02; its own system is in the last 128 KB, which the game leaves free.

`generator/` is that program: `make_rom.py` runs this repository's converters, `captures.py` draws the screens and `sound_driver.py`
plays the sounds out of the dump (no emulator, no BIOS), and `assemble.py` puts the ROM together with no compiler.
`tools/make_package.py` packs it. After a build that changes the ROM: `py tools/make_layout.py NAME`, `py tools/make_skeleton.py NAME`.

## What changes from the Pocket

The Game Gear has a smaller screen (160x144 against 160x152), one background plane, 8 KB of RAM and a PSG. What
that means, measured in [docs/cuts.md](docs/cuts.md):

- Every act and the special stage stay, and so do the endings.
- What passes in front of Sonic is in the level's own plane, and a few colours are merged where the palette runs short.
- Tails is playable from the options.
- Link play, versus and the time trial go, and the rooms with them; the puzzle's is in the title's menu.

## How it is checked

The original runs in a reference emulator beside the port: Sonic's position, speed and state step by step, the objects' places,
the registers of the sound, the conversion of every act pixel for pixel. Random keys are played in every act looking for
slow steps, resets and writes to the video chip at the wrong time. The headless emulator (`tools/ggrun.mjs`) runs it all.

## Building

This is a development setup, not a release:

- Python 3.14 (free-threaded), Node 24, SDCC 4.5 and devkitSMS, with its `SMSlib_GG.lib` rebuilt for SDCC's current
  calling convention.
- A built spa-decomp beside this folder (`../spa-decomp`), with its decompiled C and assets extracted from your
  cartridge.
- The HTMLGEAR emulator core for the headless runner (`--htmlgear PATH`).

```
py -u tools/build.py
node tools/ggrun.mjs build/sonic-gg.gg --frames 2400 --png-every 300 --png-dir shots
```

## Layout

- `src/`: the port. `src/spa/` is not in the game: the layer that runs spa's own C whole (`build.py --spa`), kept as a reference.
- `tools/`: the converter, the packers, the build, the headless runner and the checks.
- `generator/`: the program that makes the ROM out of a player's dump.
- `docs/guide.md`: how the port is made, file by file, and how it is built, released and checked. **Start here.**
- `docs/missing.md`: what is not as in the original. `docs/cuts.md`: what the Game Gear can and cannot hold, measured.
- `docs/history.md`: the diary of the work, stage by stage.

## Related

- [spa-decomp](https://github.com/cheviman/spa-decomp): the decompilation this port is written from.
- [console-decomp](https://github.com/cheviman/console-decomp): the Neo Geo Pocket reference and runtime it is
  checked against.

## License

The code of this repository is BSD 3-Clause (`LICENSE`). Sonic the Hedgehog and the game belong to Sega; the
Neo Geo Pocket Color to SNK.
