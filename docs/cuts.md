# What a Game Gear port of Sonic Pocket Adventure has to cut

*The study made before the port (10-12-2026). Of what it proposed to cut, the puzzle went in in the end (22-12-2026).*

Measured on 10-12-2026 with `tools/measure.py` from what spa-decomp extracted from the cartridge (the acts' two
planes, blocks, tiles and palettes, the sprites' frames, symbols.txt's RAM, assets.txt's cartridge). Run it again
for the numbers; this page says what they mean. The hardware of the Pocket is console-decomp's
`ngp/docs/hardware.md`.

| | Game Gear | Neo Geo Pocket Color | Sonic Pocket Adventure uses |
|---|---|---|---|
| Screen | 160x144 | 160x152 | the whole screen |
| Planes | 1 | 2 | plane 2 the level, plane 1 what passes in front of Sonic (1-9% of the cells) |
| Tiles in VRAM | 448 of 4 bits | 512 of 2 bits, planes and sprites | 448 a zone (224-320 the short ones), 64 left to the sprites |
| Colours | 2 lines of 16, sprites only the second | 16 palettes of 3 per plane and for the sprites | 6-32 shown by an act's planes |
| Sprites | 64, 8x8 or 8x16, 8 a line | 64 of 8x8 | Sonic 7 a frame (median), 13 at most, up to 8 on a line |
| RAM | 8 KB | 12 KB, and 4 KB the Z80's | 11,084 bytes from 4000 to 6B4B |
| CPU | Z80, 3.58 MHz | TLCS-900/H, 6.144 MHz, and a Z80 for the sound | the game runs at 30; ~20-25% of the Pocket's CPU: 30 on the Z80 with work, not 60 |
| Sound | PSG: 3 tones and noise, each to the left, right or both | T6W28 (the same PSG, a volume each side) and two DACs | PSG music, one DAC sample: the SEGA |
| Cartridge | 4 MB (the Sega mapper's 8 bits, flash carts and emulators) | up to 4 MB | 2 MB |

## Verdict per resource

**Screen: nothing.** 8 lines less of the same width: the game is seen as it is, at its own pixels.

**Planes: plane 1 goes into plane 2.** Plane 2 is the level and plane 1, drawn over Sonic (ScrollPlane2 clears
PF's bit 7), covers 1-9% of the cells. On one plane, the cells where plane 1 is see-through over the level
become mixed tiles: 0-514 an act. What passes in front of Sonic stops passing in front (the Game Gear's priority
bit can still put a whole tile over the sprites). ScrollPlane2 and the timer's split screens (Timer0Callback) scroll
the planes by bands: what moves by itself in a band, the Game Gear does only by lines and horizontally.

**Tiles: no cut, a cache.** A tile with its palette is one 4-bit tile on the Game Gear: an act needs 146-856 of
them (level, plane 1 and mixed) against 448. The level alone, 146-344, stays in VRAM if the sprites keep the 64
tiles they have on the Pocket; with plane 1 mixed in, one screen needs 64-141 tiles and an 8-pixel step brings
11-19 new ones (~600 bytes, half of what VBLANK can send). A cache of tiles, filled from the cartridge, holds every
act with room to spare.

**Colours: little.** An act's planes show 6-32 colours. Secret Plant 1, Last Utopia and Sky Chase fit in the
background's 16; Gigantic Angel, Cosmic Casino and Aerobase need 17-22; Neo South Island, Secret Plant 2 and
Aquatic Relix 23-32: either borrowed from the sprites' line or brought down. The sprites' 16 palettes of 3 go into
one line of 15 (not measured: which sprites share a screen).

**Sprites: they fit; a few frames flicker.** Every frame is 8x8 tiles on both. Sonic's frames take 7 sprites
(median, 13 at most) and 3 on a line (8 at most: the whole line of the Game Gear). The objects of the zones take
4-6, with 7-9 on a line at most; a frame over 8 on a line is rare (Gigantic Angel's 14, the special stage's 17,
the options' 19, the title's 14). Where Sonic and an object share lines, the Game Gear drops or flickers the ninth.

**Special stage: it stays.** Sonic 2's half-pipe, drawn as on the Mega Drive: 78 pictures of the tube, each a
screen's map (764 bytes) and its own tiles (70 a picture, median; 23-166), sent to the plane as the tube turns.
At 4 bits a picture is ~3 KB (6 KB the biggest) against ~1 KB a VBLANK, ~1.7 KB with the lines the Game Gear
does not show: a picture in 2 Game Gear frames (4 the biggest), drawn into a second name table and tile area
while the first is shown (the VDP's register 2 flips them). Sonic, the rings and the bombs fit as sprites; the
three frames over 8 on a line are the messages (SSClrMsg1, SSClrMsg2: 11 and 17), which go into the plane as
text. In the cartridge it is 144 KB on the Pocket and ~230 KB at 4 bits, the tubes' pictures to pack.

**Link and versus: out; Sonic or Tails at the start.** The duel by cable goes (duel.c, link.c; its art is 943
tiles of the duel's and 9 of the link's: 15 KB on the Pocket, 30 KB at 4 bits). Tails is the duel's second
player, but the whole game already plays him: curPlayerChr (0 Sonic, else Tails) picks each player sprite's
pair in the sprite lists (sprites.c), ShowTailsTails draws his tails, and the player's code, the HUD, the title
cards and Cosmic Casino ask GetPlayerChr. Only the duel (link.c) and the debug menu call SetPlayerChr; the boot
sets 0. A menu that sets it is all it takes. The puzzle goes with the menu (below).

**The menu: one, reordered.** On the Pocket the title menu has Start, Continue (with a save) and Go to Room;
Go to Room (rooms.c, GoRoom_Sel1-5 at 3CCB90, a room each) has the Time Trial (room 2), the Duel by cable (19),
the Puzzle (29), the Options (27) and Exit. On the Game Gear: Start (then Sonic or Tails), Continue and
Options, on the title menu itself. Out: the Go to Room screen (rooms' art, 825 tiles, 26 KB at 4 bits), the duel
(rooms 3, 19, 23-25, 35, 36, 44) and the puzzle (rooms 4, 29, 30, 32, 37; 3,990 tiles, 128 KB at 4 bits), with
the puzzle's parts the acts give out, and the time trial (rooms 2, 5-7, 12-18, 31, 33, 34, 40, 42, 43; its act
select, best times and name entry: 1,463 tiles, 47 KB at 4 bits). 231 KB in all, and the save loses the best
times and the puzzle's state (how much of SRAMWorkData's 2,918 bytes that is, to measure).

**RAM: the save's copy goes.** The game's variables span 11,084 bytes. The widest tables: SRAMWorkData (5,09A,
2,918 bytes, the save worked on in RAM), the objects from RootObj_Flags (4,025, 2,345 bytes), 5E06 (1,076), the
font's table (454), the sprites' list (360). The Game Gear's cartridge RAM is paged into 8000-BFFF and the save can
be worked on there: without the copy the game is ~8.2 KB, and the Game Gear has 8 KB for the game, the stack, the
sound driver's variables and the tile cache. A few hundred bytes more to find.

**CPU: 30 fps, as the Pocket.** The game steps once every 2 VBLANKs (Gbl_FrameLoop sets FrameWaitCnt to 2; GlobalTimer
counts every 2 frames): spa runs at 30, the screen at 60. tools/cpu_load.py counts, in spa-decomp's reference at the
console's pace (--timing console; frames runs it as the C does, with no cycles), the turns of the two waits of
WaitSomeFrames (11 and 12 cycles each, MAME's table) in every frame of 9 scenarios; the rest of a frame's 515 x 199 =
102,485 cycles is the game's (its code, interrupts, micro DMA). docs/cpu_load.txt has the table (the same with 8
threads and with 1). The share of a step's 2 frames while an act is played:

| Act | median | p90 | heaviest |
| :--- | ---: | ---: | ---: |
| Neo South Island 1 / 2 | 26.9% / 21.1% | 29.2% / 25.1% | 68.9% / 65.0% |
| CurLevel 02 / 03 | 18.9% / 20.8% | 20.6% / 31.9% | 49.6% / 49.5% |
| CurLevel 04 / 05 | 22.9% / 23.1% | 25.1% / 25.8% | 62.5% / 53.6% |
| CurLevel 06 / 07 | 23.4% / 19.8% | 24.7% / 24.9% | 70.0% / 50.3% |
| CurLevel 08 / 09 | 23.5% / 19.1% | 26.2% / 23.0% | 49.6% / 49.8% |
| CurLevel 0A / 0B | 22.8% / 22.8% | 25.8% / 27.0% | 51.4% / 52.6% |
| Last Utopia (0C) | 24.6% | 27.3% | 49.6% |
| Chaotic Space (0D) | 17.0% | 20.9% | 38.7% |
| Special stage (whole scenario) | 10.5% | 18.6% | - |

(The zone scenarios play acts 1 and 2 of zones 1-6 in order; act 2 holds its boss. No played step takes more than 2
frames; only the loads do, out of play: 342% at frame 458, the first load.) So a played step costs ~40,000-65,000
TLCS-900/H cycles. The Game Gear gives 30 fps 2 x 59,736 = 119,472 Z80 T-states, from which the PSG driver and the
VDP's copies come too: the Z80 has to do the step in ~2 to 2.5 times the cycles the TLCS-900/H takes, where the same
C, 8-bit against 32-bit, typically needs 2 to 4 times. **30 fps is the target, with the code shaped for the Z80;
60 (59,736 T-states for what takes the Pocket ~50,000 cycles) is out.**

Where the time goes (tools/profile_frames.py on the reference's instruction log, instructions, not cycles:
docs/profile_zone1_1300.txt, docs/profile_zone1_1950.txt): of the work of a usual step of Neo South Island 1, the
sprites take ~35% (CopySprites, AddSpriteObject, CopySprToVDP, the animation scripts), the level's collision ~23%
(GetLevelTileXY, GetCollDataPtr, GetLvlSizeY, BGCollChk3/4, the hit boxes), the palettes ~11% (LoadPaletteLine,
RefreshPalettes, ApplyPalettes), the objects' loading ~4%. The heaviest played steps (~50-70%) are the act's start
and a life lost: there 20% of all instructions are WriteZ80CmdWait, the main CPU waiting for the sound Z80 to take a
sound group, which the Game Gear, with one CPU, has not. What the Z80 can save: the sprites and palettes are made
again for the Game Gear's formats anyway (one sprite colour line, 16-colour lines), the collision's lookups and
GetLvlSizeY's calls become tables in the 4 MB cartridge, 16-bit positions where the Pocket keeps 32, and the
objects far from the camera are left asleep.

**Sound: almost as it is.** The T6W28 is the Game Gear's PSG with a volume for each side: the music (72 pieces,
already in assets/music as MIDI) plays on the same channels, the side volumes becoming on/off. The DAC has one sample only, the SEGA (sound/SegaSound.bin, 13,024 bytes, 1.63 s at
8 kHz, assets/voices/sega.wav), and one place plays it: SegaScr_PlaySnd, as the Sega screen fades in. It
becomes a PSG jingle from a .mid like the music's: no DAC, and 13 KB less.

**Cartridge: 4 MB, the Sega mapper's eight bits.** The data is 1.81 MB of the 2 MB: blocks 629 KB, art 471 KB, sprites 226 KB, the
planes' maps 346 KB, the zones' tiles 59 KB, sound 42 KB, objects 25 KB, collision 8 KB. At 4 bits the tiles
double (the zones' as tile and palette: 7,464 tiles, 239 KB; the sprites' 10,916: 349 KB), the blocks and maps stay
the size they are. About 2.5 MB. The port has to run on the flash carts sold today and the emulators in use, so it keeps the
standard Sega mapper and invents none, but uses its registers' eight bits: 256 banks of 16 KB, 4 MB. Sega's own
mapper chips keep 3, 5 or 6 of them (128 KB, 512 KB, 1 MB: SMS Power's Development/Mappers; the biggest
Master System cartridge, Tec Toy's Street Fighter II' of 1997, is 800 KB), but the EverDrive GG X7 takes 4 MB
and 32 KB of save (the sellers' and the press's figures; the older EverDrive GG, 1 MB), and the emulators read
the whole byte: Genesis Plus GX `data % slot.pages` (core/cart_hw/sms_cart.c, mapper_16k_w), Gearsystem
`value & (GetROMBankCount() - 1)` with a power-of-two count (SegaMemoryRule.cpp), MAME `data % m_rom_page_count`
(bus/sega8/rom.cpp), HTMLGEAR `bank % this.romBanks`. Emulicious is not open: to try with the first ROM. So the
ROM is 4 MB (chosen on 10-12-2026; a power of two, as Gearsystem masks) and the save at most 32 KB. With the
extras out for the menu's sake (puzzle, duel, link, rooms, time trial; the endings stay: they are the game's
own end, the bad one's three pictures and fall, the good one's three, the credits and the all clear screen, 54 KB
on the Pocket and ~95 KB at 4 bits) the game is ~2.3 MB: it fits as it is, the blocks and maps unpacked and read
straight from the cartridge as the camera moves, with no Z80 time spent opening them.

## What it comes to

Kept: the whole game's play: every act at its own size and pixels, the collision, the objects, Sonic's sprites,
the music. Cut or redone: what passes in front of Sonic (into the plane), the split-screen bands, some colours, the
SEGA voice (a PSG jingle), the extras (link, versus, puzzle, time trial; the endings stay). Rewritten: all the code, for the Z80. A much nearer
port than Spinball's: the screen, the sprites and the sound already match.

## First step

Measured (CPU, above): spa runs at 30 and takes ~20-25% of the Pocket's CPU in an act; the Z80 aims at 30 fps. Next:
the same profile in cycles (MAME's table over the instruction log) for the heaviest acts (CurLevel 03, 06), and a
first piece in Z80 (Sonic's movement and collision against the level) to know the real ratio against the TLCS-900/H.
