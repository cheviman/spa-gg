/* spa-gg: the player's animation, spa's animation_scripts.c (DoAnimScript and its commands) run on the player's
   record, and Plr_AngledSpr, the frame of the walk, run and roll.

   A script is a list of commands, each a byte and its arguments, at spa's addresses: the player's scripts and frame
   tables are spa's bytes (player_anim, tools/convert_player.py), read at the address spa reads them at, so that the
   record's AniScript holds the same address as spa's (tools/compare_steps.py, tools/host/dual.c). Each step,
   DoAnimScript adds AniSpeed to AniTimer and runs the commands from AniScript: a sprite command shows a frame, a
   wait stays on the frame until AniTimer's high byte reaches its count, then takes the count off and goes on. Only
   the commands before the step's first wait show their frame (AniWaiting), so the frame shown is the one whose
   command AniScript points at, before its wait. DoAnimScript returns 1 when the script ends (command 0).

   spa's commands leave their result in xwa0, and one place reads it back: an endless wait (a count of 0) writes
   xwa0's low word into AniTimer. The port keeps that word in xwa0. After a frame that went into the sprite list,
   spa's is the list's link to the sprite after it, which the port takes as the list's end (FFFFh): it is that when
   no sprite of a lower key is in the list (the dual check's case); otherwise AniTimer's high byte differs from
   spa's after an endless wait, and nothing reads it until the next script clears it (SetAnimScript).

   On the Game Gear player_anim is in a bank of its own (PLAYER_DATA_BANK), which do_anim_script and angled_sprite
   map in slot 2 while they read it and give back as they found it. */
#include <string.h>
#include "anim.h"
#include "player.h"
#include "player_sprites.h"

#ifdef __SDCC
#define TARGET_GG
#include "SMSlib.h"
#define MAP_DATA() SMS_saveROMBank(); SMS_mapROMBank(PLAYER_DATA_BANK)
#define UNMAP_DATA() SMS_restoreROMBank()
#else
#define MAP_DATA()              /* the PC's build has no banks */
#define UNMAP_DATA()
#endif

#define PLR_ANGLED_ANI 0x399386UL   /* Plr_AngledAni: the roll's, the walk's and the run's tables, facing right then left */

/* the commands (AniScriptJmpTbl's entries) */
#define AS_END 0x00             /* the script ends */
#define AS_SPRITE_WAIT 0x01     /* an object's sprite, then a wait: cmd, count, sprite */
#define AS_JUMP 0x02            /* cmd, address (4 bytes) */
#define AS_WAIT 0x03            /* cmd, count (0 waits for ever) */
#define AS_POS_SPRITE 0x04      /* an object's sprite at an offset: cmd, flags, sprite, x, y */
#define AS_WRITE_BYTE 0x05      /* a byte into the record: cmd, offset, value */
#define AS_WRITE_WORD 0x06      /* cmd, offset, value (2 bytes) */
#define AS_WRITE_LONG 0x07      /* cmd, offset, value (4 bytes) */
#define AS_COND_JUMP 0x0A       /* cmd, offset, condition, value, address (4 bytes) */
#define AS_PLR_SPRITE 0x0C      /* the player's frame: cmd, flags, fid */
#define AS_SPRITE_FLAG 0x0E     /* an object's sprite with flips: cmd, flags, sprite */

AnimDraw anim_draws[ANIM_DRAWS];
uint8_t anim_draw_count;
uint8_t cur_player_chr;

static uint8_t ani_waiting;     /* AniWaiting (5028): the waits met in this step's run */
static uint16_t xwa0;           /* spa's xwa0, its low word: what the last command left (an endless wait keeps it) */

/* ---- spa's bytes ---- */

/* The byte at a spa address. The ported states' scripts and their jumps stay in player_anim; an address outside
   it (a script of a state not ported) reads as 0, the end of a script. */
static uint8_t spa_byte(uint32_t address)
{
	uint32_t offset = address - PLAYER_ANIM_START;

	return offset < PLAYER_ANIM_SIZE ? player_anim[(uint16_t)offset] : AS_END;
}

/* The 16 bits at a spa address, the low byte first */
static uint16_t spa_word(uint32_t address)
{
	return spa_byte(address) | (uint16_t)spa_byte(address + 1) << 8;
}

/* The 32 bits at a spa address: how its scripts and tables hold an address */
static uint32_t spa_long(uint32_t address)
{
	return spa_word(address) | (uint32_t)spa_word(address + 2) << 16;
}

/* ---- the sprites ---- */

/* AddSpriteObject's test and AddPlayerSprObj: a frame goes in the sprite list when its point is no more than 40h
   pixels off the screen, its attribute's priority bits (18h) are not both clear and it is not blinking (bit 1).
   spa adds the frame twice, its layer 1 (fid | 8000h, PalSlot[1]) and its layer 0 (PalSlot[0]); the port's frame
   is both (tools/convert_player.py), kept once. 1 when it went into the list. */
static uint8_t add_player_frame(uint8_t fid, uint8_t attribute, int16_t x, int16_t y)
{
	AnimDraw *draw;

	if ((uint16_t)(x + 0x40) > 0x120 || (uint16_t)(y + 0x40) > 0x118)
		return 0;
	if (!(attribute & 0x18) || (attribute & 2) || anim_draw_count == ANIM_DRAWS)
		return 0;
	draw = &anim_draws[anim_draw_count++];
	draw->fid = fid;
	draw->flip = attribute & 0xC0;
	draw->x = x;
	draw->y = y;
	return 1;
}

/* as_AddSpritePlr: the frame, mirrored by the command's flips against the record's (SprFlags), at the record's
   place (DoPlrMainAction has put the player's place on the screen there) */
static void add_sprite_plr(uint32_t command)
{
	uint8_t attribute;

	if (ani_waiting)
		return;
	attribute = player.spr_flags ^ (spa_byte(command + 1) & 0xC0);
	if (add_player_frame((uint8_t)spa_word(command + 2), attribute, player.x, player.y))
		xwa0 = 0xFFFF;                  /* the list's link after the frame (see the top) */
	else
		xwa0 = (uint16_t)player.pal_slot[0] << 8 | attribute;
}

/* ---- the scripts ---- */

/* SetAniScriptObj, SetAnimScript: the script from its start, at the speed of one count a step */
void set_ani_script(uint32_t script) __banked
{
	player.ani_script = script;
	player.ani_speed = 0x100;
	player.ani_timer = 0;
}

/* as9_CondJump's test: the record's byte against the command's value, by its condition (asCond_GT to asCond_NE,
   signed then unsigned) */
static uint8_t condition_holds(uint8_t condition, uint8_t field, uint8_t value)
{
	switch (condition)
	{
	case 0: return (int8_t)field > (int8_t)value;
	case 1: return (int8_t)field >= (int8_t)value;
	case 2: return (int8_t)field < (int8_t)value;
	case 3: return (int8_t)field <= (int8_t)value;
	case 4: return field > value;
	case 5: return field >= value;
	case 6: return field < value;
	case 7: return field <= value;
	case 8: return field == value;
	default: return field != value;
	}
}

/* DoAnimScript's commands, from AniScript (player_anim mapped) */
static uint8_t run_script(void)
{
	uint32_t script = player.ani_script;
	uint8_t *record = (uint8_t *)&player;
	uint8_t command, count;

	ani_waiting = 0;
	xwa0 = player.ani_speed;
	player.ani_timer += xwa0;
	for (;;)
	{
		command = spa_byte(script);
		xwa0 = (xwa0 & 0xFF00) | (uint8_t)(command * 3);      /* the command's place in AniScriptJmpTbl */
		switch (command)
		{
		case AS_END:
			return 1;

		case AS_SPRITE_WAIT:            /* asJ1_SpriteWait: an object's sprite (none in the player's own scripts) */
			count = spa_byte(script + 1);
			if (count)
			{
				xwa0 = player.ani_timer;
				if ((uint8_t)(xwa0 >> 8) == count)
				{
					xwa0 -= (uint16_t)count << 8;
					player.ani_timer = xwa0;
					script += 4;
					player.ani_script = script;
					return spa_byte(script) == AS_END;
				}
				if ((int8_t)(xwa0 >> 8) > (int8_t)count)
				{
					xwa0 -= (uint16_t)count << 8;
					player.ani_timer = xwa0;
					script += 4;
					player.ani_script = script;
					continue;
				}
			}
			player.ani_timer = xwa0;
			player.ani_script = script;
			return 0;

		case AS_JUMP:                   /* asJ2_Jump: AniScript keeps the jump's own address */
			player.ani_script = script;
			script = spa_long(script + 1) & 0xFFFFFF;
			continue;

		case AS_WAIT:                   /* asJ3_Wait */
			ani_waiting++;
			count = spa_byte(script + 1);
			if (!count)
			{
				player.ani_timer = xwa0;
				return 0;
			}
			xwa0 = player.ani_timer;
			if ((int8_t)(xwa0 >> 8) > (int8_t)count)
			{
				xwa0 -= (uint16_t)count << 8;
				player.ani_timer = xwa0;
				script += 2;
				player.ani_script = script;
				continue;
			}
			if ((uint8_t)(xwa0 >> 8) != count)
			{
				player.ani_timer = xwa0;
				return 0;
			}
			xwa0 -= (uint16_t)count << 8;
			player.ani_timer = xwa0;
			script += 2;
			player.ani_script = script;
			return spa_byte(script) == AS_END;

		case AS_POS_SPRITE:             /* asJ4_SprFlgPos: an object's sprite (stage 5), AniScript left as it is */
			script += 6;
			continue;

		case AS_WRITE_BYTE:             /* asJ5_Copy1 */
			xwa0 = spa_byte(script + 2);
			record[spa_byte(script + 1)] = (uint8_t)xwa0;
			script += 3;
			player.ani_script = script;
			continue;

		case AS_WRITE_WORD:             /* asJ6_Copy2 */
			xwa0 = spa_word(script + 2);
			memcpy(record + spa_byte(script + 1), &xwa0, 2);
			script += 4;
			player.ani_script = script;
			continue;

		case AS_WRITE_LONG:             /* asJ7_Copy4 */
		{
			uint32_t value = spa_long(script + 2);
			memcpy(record + spa_byte(script + 1), &value, 4);
			xwa0 = (uint16_t)value;
			script += 6;
			player.ani_script = script;
			continue;
		}

		case AS_COND_JUMP:              /* as9_CondJump: taken, AniScript is the destination; not, 7 bytes on */
			xwa0 = record[spa_byte(script + 1)];
			if (condition_holds(spa_byte(script + 2), (uint8_t)xwa0, spa_byte(script + 3)))
			{
				script = spa_long(script + 4) & 0xFFFFFF;
				player.ani_script = script;
			}
			else
				script += 7;
			continue;

		case AS_PLR_SPRITE:             /* asJC_SpritePlr: AniScript left at this command */
			add_sprite_plr(script);
			script += 4;
			continue;

		case AS_SPRITE_FLAG:            /* asJE_SpriteFlg: an object's sprite (stage 5) */
			script += 4;
			continue;

		default:                        /* 08, 09, 0B, 0D: none in the ported states' scripts */
			return 0;
		}
	}
}

/* ---- the walk, run and roll ---- */

/* Plr_AngledSpr: steps the frame (AniFrame, 0 to 7) by the ground speed, faster rolled up and faster again from
   300h and 800h, and returns the frame's word for the speed, the facing and the angle (16 angles): its fid, and its
   flips in the high byte */
static uint16_t angled_frame(void)
{
	uint16_t speed = (uint16_t)player.gnd_speed;
	uint8_t step = (uint8_t)(((player.flags & 4) != 0) + 1);
	uint8_t timer = player.ani_tmr;
	uint32_t table = PLR_ANGLED_ANI;

	if ((int16_t)speed < 0)
		speed = (uint16_t)-speed;
	if (speed >= 0x300)
	{
		step <<= 1;
		if (speed >= 0x800)
			step <<= 1;
	}
	player.ani_tmr = timer - step;
	if ((int8_t)timer <= (int8_t)step)
	{
		player.ani_tmr = 4;
		player.ani_frame = player.ani_frame + 1 >= 8 ? 0 : player.ani_frame + 1;
	}
	if (!(player.flags & 4))
	{
		table += 8;
		if (speed >= 0x800)
			table += 8;
	}
	if (player.spr_flags & 0x80)
		table += 4;
	return spa_word(spa_long(table) + ((uint8_t)(player.angle + 8) >> 4) * 0x10 + player.ani_frame * 2);
}

/* DoAnimScript (one step of the player's script; 1 when it has ended) with player_anim mapped */
uint8_t do_anim_script(void) __banked
{
	uint8_t ended;

	MAP_DATA();
	ended = run_script();
	UNMAP_DATA();
	return ended;
}

/* Plr_AngledSpr with player_anim mapped: the word of the frame to show now, which show_player_sprite takes */
uint16_t angled_sprite(void) __banked
{
	uint16_t sprite;

	MAP_DATA();
	sprite = angled_frame();
	UNMAP_DATA();
	return sprite;
}

/* DoPlrMainActSpr's sprite: the record's flips become the frame's (the word's high byte), and the frame is shown
   at the record's place in both palettes, SprPal left as PalSlot[0]; spr_flags is the record's flags before */
void show_player_sprite(uint16_t sprite, uint8_t spr_flags) __banked
{
	player.spr_flags = (spr_flags & 0x3F) | (uint8_t)(sprite >> 8);
	add_player_frame((uint8_t)(sprite & 0x3FFF), player.spr_flags, player.x, player.y);
	player.spr_pal = player.pal_slot[0];
}
