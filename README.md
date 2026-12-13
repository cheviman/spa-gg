# Sonic Pocket Adventure for the Game Gear

A work-in-progress port of Sega's 1999 Neo Geo Pocket Color game *Sonic the Hedgehog Pocket Adventure* to the
Sega Game Gear.

It is not a remake. The Game Gear ROM runs the game's own code: the C of
[spa-decomp](https://github.com/cheviman/spa-decomp), the game's decompilation, compiled for the Z80 with SDCC. It
runs on a layer of this port that stands in for the Pocket's hardware: its video chip, its memory, the cartridge
and the BIOS calls. Sonic's physics, the camera, the objects and the HUD are the original program.

**This repository contains no game data.** spa-decomp extracts everything from your own cartridge dump, and this
port reads it from there when it builds. No ROM is distributed.

## Status

As of 2026-12-13:

- [x] All 13 acts converted to the Game Gear's formats at their own pixels. The Pocket's two planes become one,
      with a tile cache that streams tiles from the cartridge as the camera moves. A few colours are merged where
      the palette runs short.
- [x] Sonic's 133 sprite frames, drawn as the game draws them.
- [x] The whole decompiled C builds and links into a 4 MB cartridge on the standard Sega mapper, which flash carts
      and emulators already support.
- [x] A test ROM runs a recorded play and matches the Pocket's RAM byte for byte, frame after frame (frames
      455-700 of act 1-1).
- [x] Act 1 of Neo South Island plays: Sonic, rings, HUD, enemies, monitors, scrolling.
- [ ] Speed: 85 game steps every 2,000 Game Gear frames, against the 1,000 of the game's 30 frames a second. The
      game runs at about 1/12 of its real speed.
- [ ] Title, menus, the other acts, the special stage, sound, endings.

### The speed

The Pocket's CPU, a TLCS-900/H, has 32-bit registers. The Game Gear's Z80 is an 8-bit CPU at 3.58 MHz. The
decompiled C still carries the original CPU's registers as 32-bit variables, and the Z80 pays for each of them.
The plan to 30 frames a second (`docs/plan.md`, stage 5, "The speed's objectives") has four milestones:

1. A bench that plays the same game on two ROMs and counts the cycles of each game step.
2. Typed C in spa-decomp: the registers become real variables and parameters. Removing the first register gave
   85 -> 97 steps.
3. 20 frames a second: the hot code of each frame ported by hand in 8 and 16 bits, each function checked against
   the decompiled original.
4. 30 frames a second: assembly where it is still needed.

## What will change from the Pocket

The Game Gear has a smaller screen (160x144 against 160x152), one background plane, 8 KB of RAM and a PSG. The
plan, measured in [docs/cuts.md](docs/cuts.md):

- Every act and the special stage stay, and so do the endings.
- Tails is playable from the title menu.
- The SEGA voice becomes a PSG jingle.
- Link play, versus, the time trial and the extras go.

## How it is checked

Everything is compared with the original: the conversion of every act pixel for pixel, the ROM's state against the
reference's RAM dumps frame by frame, and each hand-written function against the decompiled one, on thousands of
random cases (`tools/check_hand.py`). Screenshots from the headless emulator (`tools/ggrun.mjs`) show what the
player sees.

## Building

This is a development setup, not a release:

- Python 3.14 (free-threaded), Node 24, SDCC 4.5 and devkitSMS, with its `SMSlib_GG.lib` rebuilt for SDCC's current
  calling convention.
- A built spa-decomp beside this folder (`../spa-decomp`), with its decompiled C and assets extracted from your
  cartridge.
- The HTMLGEAR emulator core for the headless runner (`--htmlgear PATH`).

```
py -u tools/build.py --spa --play build/ref/dumps/865_main_ram.bin
node tools/ggrun.mjs build/spa-gg.gg --frames 2400 --png-every 300 --png-dir shots
```

## Layout

- `src/`: the port: the layer that stands in for the Pocket, the screen and level code, the hand-written functions.
- `tools/`: the converter, the packers, the build, the headless runner and the checks.
- `docs/plan.md`: the plan stage by stage, with what each stage found and how it was checked.
- `docs/cuts.md`: what the Game Gear can and cannot hold, measured.

## Related

- [spa-decomp](https://github.com/cheviman/spa-decomp): the decompilation this port runs.
- [console-decomp](https://github.com/cheviman/console-decomp): the Neo Geo Pocket reference and runtime it is
  checked against.

## License

The code of this repository is BSD 3-Clause (`LICENSE`). Sonic the Hedgehog and the game belong to Sega; the
Neo Geo Pocket Color to SNK.
