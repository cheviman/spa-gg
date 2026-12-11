# spa-gg

A study of porting Sonic Pocket Adventure from the Neo Geo Pocket Color to the Game Gear. It reads the extracted assets from the sibling repo ../spa-decomp, a faithful C decompilation of the cartridge. No ROM or assets live in this repo, and nothing here changes the decomp. What each resource costs and what
has to change: [docs/cuts.md](docs/cuts.md).

## Measure

```
py -u tools/measure.py [--decomp ../spa-decomp]
```

Prints the per-act tile counts, colour counts, sprite-per-line peaks, RAM usage and cartridge sizes extracted from the decomp.

## Findings

- Plane 1 (what passes in front of Sonic) covers 1–9% of an act's cells; merging it into the level's plane yields 0–514 mixed tiles per act.
- An act needs 146–856 4-bit tiles (level, plane 1 and mixed) against the Game Gear's 448 available; a tile cache solves it.
- One screen after merging needs 64–141 tiles; an 8-pixel camera step brings 11–19 new ones (~600 bytes).
- Acts show 6–32 colours; Secret Plant 1, Last Utopia and Sky Chase fit the background's 16, the others need 17–32.
- Sonic's frames take 7 sprites median, 13 at most, with 3 on a line median and 8 at most; the special stage peaks at 17 on a line.
- Game variables span 11,084 bytes; SRAMWorkData alone is 2,918 bytes, and the objects table is 2,345 bytes.
- Cartridge data is 1.81 MB of the 2 MB; at 4 bits tiles double, pushing the total to about 2.5 MB.
- The game runs at 30 (a step every 2 VBLANKs) and takes ~20-25% of the Pocket's CPU in an act (p90 under 32%): the Z80 aims at 30 fps, not 60. The T6W28 is the Game Gear's PSG with per-side volume; music plays on the same channels, the one DAC sample, the SEGA, becomes a PSG jingle.

## Next

Profile the heaviest acts in cycles, and write a first piece in Z80 (Sonic's movement and collision) to measure the real ratio against the TLCS-900/H.