/* spa-gg: the music and the effects on the PSG. tools/convert_sound.py made them, from what spa's own sound driver writes to
   the Pocket's chip: streams of the PSG's bytes, a frame after another (the tool's top has their commands), at some 700
   cycles a frame.

   As in spa's driver, a song has the 4 channels, and an effect takes from it the ones it uses while it plays: what the
   song writes to them is kept (kept_latch, kept_data) and goes to the PSG when the effect ends. Two effects can play at once
   when they do not share a channel; when they do, the new one stays unless its priority is lower (a higher number). */
#define TARGET_GG
#include "SMSlib.h"
#include "sound.h"
#include "sound_data.h"

typedef struct
{
	uint8_t on, wait, bank;         /* wait: frames until it goes on */
	uint16_t at;
	uint8_t left;                   /* of the bytes that are repeated, then on from back */
	uint16_t back;
	uint8_t channels;               /* a bit each, an effect's; 0: the song */
	uint8_t priority;
} Stream;

__sfr __at 0x7F psg;
__sfr __at 0x06 psg_sides;
#define ROM_BANK (*(volatile unsigned char *)0xFFFF)

volatile uint8_t sound_player, sound_object, sound_second, sound_song, sound_fast;
static Stream song, effects[2];
/* by the PSG's registers (a channel's tone, its volume; 8 of them): the song's last byte to each, the tones' second byte, and
   not 0 while an effect has the channel */
static uint8_t kept_latch[24];
#define kept_data (kept_latch + 8)
#define taken (kept_latch + 16)
static uint8_t last_register;           /* the song's, for a second byte */
static uint8_t song_sides, effect_sides;
static uint8_t tempo;
static uint8_t held;                    /* sound_hold's */
static uint8_t fading;                  /* what the song's volumes are lower by, while it fades out */
#define FADE_FRAMES 5                   /* a step of it */

/* a frame of a stream (convert_sound.py's top has its bytes): the PSG gets the ones up to the frame's end, but a song's for the channels
   that an effect has are only kept */
static void run(Stream *stream) __naked
{
	(void)stream;
	__asm
		push	ix                      ; IX: the stream (Stream: on 0, wait 1, bank 2, at 3, left 5, back 6, channels 8)
		push	hl
		pop	ix
		ld	a, 1 (ix)               ; it waits: a frame less, and nothing else
		or	a
		jr	z, 1$
		dec	1 (ix)
		pop	ix
		ret
	1$:
		ld	a, 2 (ix)               ; its bank at 0x8000
		ld	(0xFFFF), a
		ld	l, 3 (ix)
		ld	h, 4 (ix)
		ld	b, 5 (ix)
		ld	a, 8 (ix)               ; an effect (it has channels) or a song
		or	a
		jr	nz, 5$
	2$:                                     ; a song: hl = where it reads, b = the bytes left of a repeat
		ld	a, (hl)
		inc	hl
		cp	#0x40                   ; under 40h, a command; else a byte for the PSG, in C
		jp	c, 10$
		ex	de, hl
		ld	c, a
		rlca
		jr	nc, 3$
		rlca                            ; a register, kept_latch of it
		rlca
		rlca
		and	#7
		ld	(_last_register), a
		ld	hl, #_kept_latch
		add	a, l
		ld	l, a
		adc	a, h
		sub	a, l
		ld	h, a
		ld	(hl), c
		ld	a, (_effect_sides)      ; no effect plays: no channel is taken
		or	a
		jr	z, 4$
		push	de
		ld	de, #16                 ; taken of it
		jr	8$
	3$:                                     ; the second byte, kept_data of the last register
		ld	a, (_last_register)
		ld	hl, #_kept_latch + 8
		add	a, l
		ld	l, a
		adc	a, h
		sub	a, l
		ld	h, a
		ld	(hl), c
		ld	a, (_effect_sides)      ; the same
		or	a
		jr	z, 4$
		push	de
		ld	de, #8
	8$:
		add	hl, de
		ld	a, (hl)                 ; an effect has the channel: it is only kept
		pop	de
		or	a
		jr	nz, 9$
	4$:
		ld	a, (_fading)            ; the byte to the PSG, a volume lower while it fades
		or	a
		jr	nz, 20$
	21$:
		ld	a, c
		out	(0x7F), a
	9$:
		ex	de, hl                  ; a byte less of the repeat, if there is one: at its end, on from back
		ld	a, b
		or	a
		jp	z, 2$
		dec	b
		jp	nz, 2$
		ld	l, 6 (ix)
		ld	h, 7 (ix)
		jp	2$
	20$:
		ld	l, a                    ; a volume (1rr1vvvv) goes lower
		ld	a, c
		and	#0x90
		cp	#0x90
		jr	nz, 21$
		ld	a, c
		and	#0x0F
		add	a, l
		cp	#0x10
		jr	c, 22$
		ld	a, #0x0F                ; (15 is silence)
	22$:
		ld	l, a
		ld	a, c                    ; the volume put in the byte
		and	#0xF0
		or	l
		ld	c, a
		jr	21$

	5$:                                     ; an effect: its channels are its own
		ld	a, (hl)
		inc	hl
		cp	#0x40
		jr	c, 10$
		out	(0x7F), a
		ld	a, b                    ; the repeat, as in a song
		or	a
		jr	z, 5$
		djnz	5$
		ld	l, 6 (ix)
		ld	h, 7 (ix)
		jr	5$

	7$:                                     ; on after a command
		ld	a, 8 (ix)
		or	a
		jr	nz, 5$
		jp	2$

	10$:
		sub	#0x30                   ; a command: 30h or more is the end of a frame
		jr	c, 12$
		ld	1 (ix), a               ; the end of a frame
		ld	a, b                    ; (that byte is of the repeat too)
		or	a
		jr	z, 11$
		djnz	11$
		ld	l, 6 (ix)
		ld	h, 7 (ix)
	11$:
		ld	3 (ix), l               ; where it goes on in the next one
		ld	4 (ix), h
		ld	5 (ix), b
		pop	ix
		ret

	12$:
		add	a, #0x30 - 8            ; A: the command, less 8
		jr	nz, 13$
		ld	b, (hl)                 ; 8 COUNT ADDRESS: again
		inc	hl
		ld	e, (hl)
		inc	hl
		ld	d, (hl)
		inc	hl
		ld	6 (ix), l               ; back: what follows the command
		ld	7 (ix), h
		ex	de, hl
		jp	7$
	13$:
		add	a, #8 - 1
		jr	nc, 16$                 ; 0: the end
		jr	nz, 14$
		ld	e, (hl)                 ; 1 ADDRESS BANK: on from there
		inc	hl
		ld	d, (hl)
		inc	hl
		ld	a, (hl)
		ex	de, hl
		jr	15$
	14$:
		dec	a
		jr	nz, 17$
		ld	a, 2 (ix)               ; 2: the next bank
		inc	a
		ld	hl, #0x8000
	15$:
		ld	2 (ix), a
		ld	(0xFFFF), a
		jp	7$
	16$:
		ld	0 (ix), #0              ; it has ended
		pop	ix
		ret
	17$:
		ld	c, (hl)                 ; 3 BITS: the sides (a song's; the effects are on both)
		inc	hl
		ld	a, 8 (ix)
		or	a
		jp	nz, 7$
		ld	a, c
		ld	(_song_sides), a
		push	hl
		ld	hl, #_effect_sides      ; to the chip, with the effects
		or	a, (hl)
		pop	hl
		out	(0x06), a
		jp	7$
	__endasm;
}

/* the channels given to an effect (silent until its first note), or back to the song as it is now */
static void give(uint8_t channels, uint8_t to_effect)
{
	uint8_t r, bit = 1;
	for (r = 0; r < 8; r += 2, bit <<= 1)
	{
		if (!(channels & bit))
			continue;
		taken[r] = taken[r + 1] = to_effect;
		if (to_effect || !song.on || held)
			psg = 0x9F | r << 4;
		else
		{
			if (kept_latch[r])
			{
				psg = kept_latch[r];
				if (r < 6)
					psg = kept_data[r];
			}
			psg = kept_latch[r + 1];
		}
	}
	channels |= channels << 4;
	if (to_effect)
		effect_sides |= channels;
	else
		effect_sides &= ~channels;
	psg_sides = song_sides | effect_sides;
}

/* The stream takes the sound's place in the table (SOUND_BANK mapped), to start in this same frame */
static void begin(Stream *stream, uint8_t entry)
{
	const Sound *sound = (const Sound *)0x8000 + entry;
	stream->bank = sound->bank;
	stream->at = sound->at;
	stream->wait = stream->left = 0;
	stream->on = 1;
}

static void silence(void)               /* the song's channels */
{
	uint8_t r;
	for (r = 0; r < 8; r += 2)
	{
		kept_latch[r] = 0;
		kept_latch[r + 1] = 0x9F | r << 4;
		if (!taken[r])
			psg = 0x9F | r << 4;
	}
	fading = 0;
	song.on = 0;
	song_sides = 0xFF;
	psg_sides = 0xFF;
}

/* An effect (80h on) starts, and the ones that share a channel with it end; unless one of them has a better priority (a lower number):
   then it is not heard. Of the two streams one is then free: any three of spa's effects have two that share a channel */
static void start_effect(uint8_t number)
{
	const uint8_t entry = number - 0x80 + SOUND_EFFECTS;
	const Sound *sound;
	Stream *stream;
	uint8_t i, channels, priority;

	ROM_BANK = SOUND_BANK;
	sound = (const Sound *)0x8000 + entry;
	channels = sound->channels;
	priority = sound->priority;
	for (i = 0; i < 2; i++)
		if (effects[i].on && effects[i].channels & channels && priority > effects[i].priority)
			return;
	for (i = 0; i < 2; i++)
		if (effects[i].on && effects[i].channels & channels)
		{
			effects[i].on = 0;
			give(effects[i].channels, 0);
		}
	stream = effects;
	if (stream->on)
		stream++;
	begin(stream, entry);
	stream->channels = channels;
	stream->priority = priority;
	give(channels, 1);
}

static void start(void)                 /* what was asked for since the last VBLANK */
{
	if (sound_song == SOUND_FADE)
	{
		if (song.on && !fading)
			fading = 1;
		sound_song = 0;
	}
	if (sound_song)
	{
		silence();
		ROM_BANK = SOUND_BANK;
		if (sound_song != SOUND_NO_SONG)
			begin(&song, sound_song - 0x20);
		sound_song = 0;
	}
	if (sound_player)
	{
		start_effect(sound_player);
		sound_player = 0;
	}
	if (sound_second)
	{
		start_effect(sound_second);
		sound_second = 0;
	}
	if (sound_object)
	{
		start_effect(sound_object);
		sound_object = 0;
	}
}

/* The effect has ended: its channels go back to the song */
static void ended(Stream *effect)
{
	give(effect->channels, 0);
}

/* A VBLANK's sound: what was asked for starts, and the song and the effects go on a frame. The frame interrupt calls it (main.c's
   and those of the other screens), or sound_poll. The mapped bank is kept */
void sound_frame(void)
{
	static uint8_t bank, before;

	bank = ROM_BANK;
	if (sound_song | sound_player | sound_object | sound_second)
		start();
	if (fading && !held)
	{
		static uint8_t wait;
		uint8_t r, volume;
		if (++wait >= FADE_FRAMES)
		{
			wait = 0;
			if (++fading == 16)
				silence();
			for (r = 1; r < 8 && fading; r += 2)
				if (!taken[r])
				{
					volume = (kept_latch[r] & 0x0F) + fading;
					psg = 0x80 | (r << 4) | (volume > 15 ? 15 : volume);
				}
		}
	}
	if (song.on && !held)
	{
		run(&song);
		if (sound_fast)                 /* 69h for 48h: 117 steps more in 256 */
		{
			before = tempo;
			tempo += 117;
			if (tempo < before && song.on)
				run(&song);
		}
	}
	if (effects[0].on)
	{
		run(&effects[0]);
		if (!effects[0].on)
			ended(&effects[0]);
	}
	if (effects[1].on)
	{
		run(&effects[1]);
		if (!effects[1].on)
			ended(&effects[1]);
	}
	ROM_BANK = bank;
}

__sfr __at 0xBF vdp_status;
/* For a long work with the interrupts off (level_bring_all): the VDP's status says whether a VBLANK has begun since it was last read */
void sound_poll(void)
{
	if (vdp_status & 0x80)
		sound_frame();
}

/* The pause (1) and its end (0): the song's channels are silent, then as they were. The effects that play go on to their end */
void sound_hold(uint8_t on)
{
	uint8_t r, bit = 1, channels = 0;
	for (r = 0; r < 8; r += 2, bit <<= 1)
		if (!taken[r])
			channels |= bit;
	__asm__("di");
	held = on;
	give(channels, 0);
	__asm__("ei");
}

/* Silence at once: the song, the effects and what was asked for */
void sound_stop(void)
{
	uint8_t i;
	__asm__("di");
	sound_song = sound_player = sound_object = sound_second = sound_fast = 0;
	for (i = 0; i < 2; i++)
		effects[i].on = 0;
	effect_sides = held = 0;
	for (i = 0; i < 8; i++)
		taken[i] = 0;
	silence();
	__asm__("ei");
}

/* The voice: 8000 samples a second (449 cycles each) by the three tones' volumes, their waves held up by a period of 0. The bank
   has a table of the 3 bytes for each of a sample's values, 4 apart, then the samples */
static void voice(void) __naked
{
	__asm
		ld	hl, #0x8400
		ld	bc, #SEGA_COUNT
	1$:
		ld	a, (hl)                 ; 7
		inc	hl                      ; 6
		push	hl                      ; 11
		ld	l, a                    ; 4
		ld	h, #0                   ; 7
		add	hl, hl                  ; 11
		add	hl, hl                  ; 11
		set	7, h                    ; 8
		ld	a, (hl)                 ; 7
		out	(0x7F), a               ; 11
		inc	hl                      ; 6
		ld	a, (hl)                 ; 7
		out	(0x7F), a               ; 11
		inc	hl                      ; 6
		ld	a, (hl)                 ; 7
		out	(0x7F), a               ; 11
		pop	hl                      ; 10
		ld	a, #17                  ; 7
	2$:
		dec	a                       ; 4
		jp	nz, 2$                  ; 10
		ld	a, (0)                  ; 13
		ld	a, (0)                  ; 13
		ld	a, (0)                  ; 13: 449
		dec	bc                      ; 6
		ld	a, b                    ; 4
		or	a, c                    ; 4
		jp	nz, 1$                  ; 10
		ret
	__endasm;
}

/* The SEGA voice, with the interrupts off until it ends (1.6 seconds): the three tones with a period of 0, then voice(), then all
   the channels silent */
void sound_sega(void)
{
	const uint8_t bank = ROM_BANK;
	uint8_t r;
	sound_stop();
	__asm__("di");
	ROM_BANK = SEGA_BANK;
	for (r = 0x80; r < 0xE0; r += 0x20)
	{
		psg = r;
		psg = 0x40;
	}
	voice();
	for (r = 0x9F; r >= 0x9F; r += 0x20)
		psg = r;
	ROM_BANK = bank;
	__asm__("ei");
}
