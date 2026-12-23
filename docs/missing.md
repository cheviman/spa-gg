# What is missing against spa

From an audit of the original's code against the port's, function by function (22-12-2026); a line is ticked when it was seen working in the ROM.

## Found by playing
- [x] Title menu: OPTIONS moved a pixel with the cursor
- [x] The level's colours that go round (waterfalls, water, lights: InitLvlPalAni), all zones
- [x] Tails in the special stages (spa has no drawings of him there: his act's ones)
- [x] Act 2's yellow column: he is in front of it only while he runs up it
- [x] The rings turn (only those whose tile was its slot's first one did, since the 13 acts came in)
- [x] The boss's arena: the camera comes back the pixels it went past its limit
- [x] The pause stops the music (spa's goes on: asked for)

- [x] The levels' colours made one: grey bricks light blue, dark ones lost (now a cell takes the line nearest to it)
- [x] Cosmic Casino's points machines: he turns behind the bars, not in front (Tails too, his tails over the first)
- [x] Last Utopia's ship: the sky and the clouds behind its edge, not a box of one colour; both move in the same VBLANK
- [x] Neo South Island 2's boss: a lighter rectangle round the machine
- [x] Aquatic Relix: the blocks under the water light blue, not grey

## Common to the acts
- [x] Shield: its bubble (PowerUp_Ani) and its sound (8Ch)
- [x] Invincibility: the three sets of 3 stars
- [x] Title card after a death too
- [x] An act's start: its song during the card, the fade in from white
- [x] PAUSE in a band across the screen
- [x] The time flashes from 9:00
- [x] Four lamp posts restart him facing left (argument 2)
- [x] The end's text slides in and out
- [x] The spin dash's colours; no rev sound at full charge
- [ ] A corkscrew left too slowly: the pose of its point
- [ ] Music faded out where spa fades it (PlaySound(0))
- [ ] Two effects in one step both sound

## Zones
- [x] Gigantic Angel 2: he runs off by himself at the end; the tubes' light; the bridge's 13 pieces
- [x] Aerobase: Silver Sonic's escape (8 explosions), his eyes' fade
- [x] Last Utopia: Chaotic Space needs the emerald of the fight too; Eggman gets away then; the collapse before the bad ending; the
      song stops at the last hit; Eggman's sound (D9h); white fade; HUD gone after the tally; the tally waits for Eggman to leave
- [x] Chaotic Space: the closing scene (the plane, the seven emeralds, to white); its clear song (25h); running out of rings; no
      life for 100 rings; HUD gone
- [x] Knuckles: the points and the clear as he lands

## Outside the acts
- [x] CONTINUE's act choice: its own screen, music and sounds, B back to the title
- [x] Special stage results: the count's end sound (A6h)
- [x] OPTIONS: SOUND TEST (always there: spa opens it with the puzzles)
- [x] The PUZZLE ROOM and its 96 parts
- [x] Credits skipped only once seen; EXIT's sound; the title menu's cursor stops at the ends

## Zones 1 to 4 (every object type and subtype they place is handled)
- [x] Neo South Island 2: the song stops at the boss's last hit; its flying hammer spins each step
- [ ] Neo South Island: the Buzzer stops still, aiming, 10 steps before and after its turn; the Chopper does not flap as it falls
- [ ] Cosmic Casino: the points' and slots' three lamps together; the boss's nose blinks; the bumpers' waits

A line still open above is written and compiles, and was not looked at (or listened to) by itself.

## Stays different
- One plane: the backgrounds do not move apart from the level (no parallax)
- 8 sprites on a line: Sky Chase's plane is 8 wide, so with its propeller or a balloon beside it its halves take turns
- Waterfalls made of a mesh are opaque behind him; under the water the reds are magenta
- A few colours of each act are made one (31 for the act and its objects)
- Chaotic Space: ~25 frames still before the closing scene; its tally's steps are of 3 VBLANKs
- Last Utopia's ship: as it moves, some 8x8 tile of its edge can be a step late
