/* spa-gg: the special stage, spa's special_stage.c and special_stage_objects.c by hand for the Game Gear.

   The tube is a film (tools/convert_special.py): each view is a name table and its tiles, and while one is shown the next one's
   come in, in the lines the Game Gear does not show, to the other name table and to places of VRAM that the shown one does not
   use. In each VBLANK the display is off until line 20, so everything goes at the VDP's full speed.
   Where the objects are on the screen comes from tables too, a row for each of the angles the stages use. What this file
   keeps in RAM is nearly all in two structs, Stage and Big: they go over the acts' variables (SS_RAM, SS_RAM_2). */
#define TARGET_GG
#include <string.h>
#include "SMSlib.h"
#include "special_stage.h"
#include "special_data.h"
#include "sound.h"

#define ROM_BANK (*(volatile unsigned char *)0xFFFF)
#define BYTES(at) ((const uint8_t *)(at))
#define WORDS(at) ((const uint16_t *)(at))
#define SHORTS(at) ((const int16_t *)(at))

__sfr __at 0x7E ss_line;                        /* the V counter */
__sfr __at 0xBF ss_control;
__sfr __at 0xBE ss_data;
__sfr __at 0x00 ss_start;                       /* bit 7: 0 while START is down */

#define PAD_LEFT PORT_A_KEY_LEFT
#define PAD_RIGHT PORT_A_KEY_RIGHT
#define PAD_JUMP (PORT_A_KEY_1 | PORT_A_KEY_2)
#define PAD_START 0x80

enum { STRAIGHT, RIGHT, LEFT, UP, DOWN };       /* the ways the tube goes */
enum { RING, BOMB, EMERALD, FLOWER };

#define AGES 30                                 /* an object's steps, from the end of the tube to the screen */
#define OBJECTS 24                              /* (a ring of them: they come and go in order) */
#define SPARKS 8
#define LETTERS 12
#define LOST 6
#define RUNS 150

typedef struct { uint16_t vram; uint8_t bank; uint16_t from; uint8_t count; } Run;      /* tiles for VRAM; count 0: the view's rows */

typedef struct
{
	uint8_t kind, age;                      /* age 0: none, or taken */
	uint16_t level, side, left;             /* its places in the tables: the straight tube's and the bends' up and down, right, left */
	uint16_t shade;                         /* its shadow's, from its own; 0 without */
	uint8_t mirrored, shade_frame;
	uint8_t toggle;                         /* its shadow is seen in one step of every two */
} Object;

typedef struct { uint8_t frame, wait, x, y; } Spark;
typedef struct { uint8_t stream, tile, rest_y, state, wait; uint16_t x, y, dx, dy; } Letter;     /* 8.8; state 0: gone */
typedef struct { uint8_t life, blink; int16_t x, y, dx, dy; } Lost;     /* 12.4 */

typedef struct
{
	/* the frame interrupt's */
	volatile uint8_t ticks, ready;          /* the VBLANKs since the last step was shown; a step waits to be */
	uint8_t flip, colours;                  /* with it: the other name table is shown; the lines of colours go */
	uint8_t table;                          /* register 2: the shown one */
	uint8_t frame_runs;                     /* the runs that go with the step (his frame) */
	Run frame[8];
	Run *volatile tail;                     /* the queue: what is left */
	Run *head;
	Run queue[RUNS];
	uint8_t rows;                           /* the view's name table: rows left */
	uint8_t sat_count;                      /* sprites */
	uint8_t sat_y[65], sat_xt[128];
	uint8_t new_colours, white;             /* the lines are to be made again; how far to white, of 15 */
	uint8_t shown[64];                      /* the two lines of colours, as they are sent */
	/* the tube */
	const uint8_t *tube_at;
	uint8_t tube_wait, tube_timer, way_next, way_now, way_then, line_then, line_now;
	uint8_t view_ready;
	/* the stage */
	uint8_t stage, no_emerald, state, timer, enough, checkpoint, next_goal, goal, flower;
	const uint8_t *script_at, *script_back;
	int16_t script_wait;
	uint8_t toggle, phase, phase_timer, counter_on, digits_shown;
	uint8_t ticks_all;                      /* the steps */
	uint8_t digits[3], digit_count;
	/* flags1: 1 the pad does not move him, 2 he is in the air, 4 he blinks, 8 he goes to the bottom, 10h he does not turn;
	   flags2, for his next step: 2 a bomb, 4 he takes the emerald, 8 he has failed */
	uint8_t flags1, flags2, dice;
	uint8_t pad, pressed;
	Object objects[OBJECTS];
	uint8_t first, last;                    /* the oldest one, and where the next goes */
	Spark sparks[SPARKS];
	uint8_t spark_next;
	uint8_t blast, blast_x, blast_y;        /* 1 and up while the bomb's goes on */
	uint8_t emerald, emerald_x;             /* its steps */
	Letter letters[LETTERS];
	uint8_t letter_count, loading;          /* loading: their tiles are in the queue */
	uint8_t sign, sign_timer;               /* COOL! or NOT ENOUGH RINGS: its stream */
	uint8_t clear_on, clear_timer, clear_x; /* CLEAR! */
	uint8_t got, got_colours;               /* GOT A CHAOS EMERALD!: its cells made so far; its colours are in the line */
	Lost lost[LOST];
	uint8_t shades[48], shade_count;        /* (x, y, frame) of the shadows, drawn after everything */
	/* Sonic */
	uint8_t move, move_timer, blink, jumping, pose, pose_timer, stance, hurt_step, hurt_timer, sonic_frame, under_frame, tails;
	uint8_t shared_frame;
	int16_t turn_speed;
	uint16_t angle;
	int16_t x, y, dx, dy;                   /* 12.4 */
	int16_t fx, fy;                         /* in a jump, 8.8's parts */
} Stage;

typedef struct
{
	uint16_t held[SS_SLOT_COUNT];           /* the tile in each place of VRAM */
	uint16_t list[192];                     /* a view's */
	uint16_t map[360];                      /* a mirrored view's name table */
} Big;

/* in the acts' variables, which the stage never needs (two stretches of them): the game's build says where */
#ifdef SS_RAM
static Stage __at(SS_RAM) s;
static Big __at(SS_RAM_2) big;
#else
static Stage s;
static Big big;
#endif
uint8_t special_rings;
#ifdef SS_RAM
_Static_assert(sizeof s <= SS_RAM_SIZE && sizeof big <= SS_RAM_2_SIZE, "tools/build.py's over_acts: they do not fit");
#endif

/* (special_stage.h) the stage's structs are over the acts' variables: they are left at 0 */
void special_end(void) __banked
{
	memset(&s, 0, sizeof s);
	memset(&big, 0, sizeof big);
}
#define rings special_rings

/* ---- the frame interrupt */

/* 32 or 40 bytes from hl to c */
static void out_bytes(void) __naked
{
	__asm
	_out_40::
		.rept 8                     ; 40: a row of the name table
		outi
		.endm
	_out_32::
		.rept 32                    ; 32: a tile
		outi
		.endm
		ret
	__endasm;
}

/* a run of tiles, hl = its record, then the next one */
static void send_run(void) __naked
{
	__asm
		ld	e, (hl)             ; de: the address, a write already
		inc	hl
		ld	d, (hl)
		inc	hl
		ld	a, (hl)             ; its bank
		inc	hl
		ld	(0xFFFF), a
		ld	c, (hl)             ; bc: where the tiles are
		inc	hl
		ld	b, (hl)
		inc	hl
		ld	a, (hl)             ; count
		push	hl
		ld	l, c                ; hl: the tiles
		ld	h, b
		ld	c, #0xBF            ; c: the control port, then the data one
		out	(c), e
		out	(c), d
		dec	c
	1$:
		call	_out_32             ; a: the tiles left
		dec	a
		jr	nz, 1$
		pop	hl                  ; past its count
		inc	hl
		ret
	__endasm;
}

const uint8_t *const ss_sat_count = &s.sat_count, *const ss_sat_y = s.sat_y, *const ss_sat_xt = s.sat_xt, *const ss_shown = s.shown,
	*const ss_rows = &s.rows;

/* the VBLANK's sending. From line 193 to line 20 of the next screen the display is off */
static void send(void) __naked
{
	__asm
		in	a, (0x7E)           ; the line there is
		cp	a, #0xC0
		ret	c                   ; (too late: the screen is on)
		ld	a, (0xFFFF)
		push	af
		ld	a, #0xA0            ; register 1: the display off
		out	(0xBF), a
		ld	a, #0x81
		out	(0xBF), a
		ld	a, (#_s + 1)        ; ready
		or	a, a
		jp	z, 5$
		ld	a, (#_s + 0)        ; ticks: a step stays two VBLANKs
		cp	a, #2
		jp	c, 5$
		xor	a, a
		ld	(#_s + 0), a
		ld	hl, (_ss_sat_count)
		ld	a, (hl)             ; e: how many sprites
		ld	e, a
		or	a, a
		jr	z, 1$
		; the sprites: their lines, then their x and tiles
		xor	a, a                ; at 3F00h
		out	(0xBF), a
		ld	a, #0x7F
		out	(0xBF), a
		ld	hl, (_ss_sat_y)
		ld	b, e
		inc	b                   ; (and D0h)
		ld	c, #0xBE
		otir
		ld	a, #0x80            ; at 3F80h, 2 bytes each
		out	(0xBF), a
		ld	a, #0x7F
		out	(0xBF), a
		ld	hl, (_ss_sat_xt)
		ld	b, e
		sla	b
		otir
		jr	2$
	1$:
		out	(0xBF), a           ; none: only the mark of the end (a is 0)
		ld	a, #0x7F
		out	(0xBF), a
		ld	a, #0xD0
		out	(0xBE), a
	2$:
		ld	a, (#_s + 2)        ; flip
		or	a, a
		jr	z, 3$
		ld	a, (#_s + 4)        ; table, for register 2
		xor	a, #2               ; FFh or FDh: 3800h or 3000h
		ld	(#_s + 4), a
		out	(0xBF), a
		ld	a, #0x82
		out	(0xBF), a
		xor	a, a
		ld	(#_s + 2), a
	3$:
		ld	a, (#_s + 3)        ; colours
		or	a, a
		jr	z, 4$
		xor	a, a
		ld	(#_s + 3), a
		out	(0xBF), a
		ld	a, #0xC0            ; 64 bytes to the colours
		out	(0xBF), a
		ld	hl, (_ss_shown)
		ld	bc, #0x40BE
		otir
	4$:
		ld	hl, #_s + 5         ; frame_runs, then the runs
		ld	a, (hl)
		ld	(hl), #0
		inc	hl
	41$:
		or	a, a
		jr	z, 42$
		push	af                  ; a: the runs left, hl: the next
		call	_send_run
		pop	af
		dec	a
		jr	41$
	42$:
		xor	a, a
		ld	(#_s + 1), a        ; ready: the next one can be written
	5$:
		; the queue
		ld	hl, (#_s + 54)      ; tail
	51$:
		ld	de, (#_s + 56)      ; head
		ld	a, l                ; hl: the next run; at the head there are no more
		cp	a, e
		jr	nz, 52$
		ld	a, h
		cp	a, d
		jp	z, 9$
	52$:
		in	a, (0x7E)           ; from line 16 on no other run begins
		cp	a, #0xC0
		jr	nc, 53$
		cp	a, #16
		jp	nc, 9$
	53$:
		push	hl
		ld	e, (hl)             ; its record, as in send_run; it stays on the stack
		inc	hl
		ld	d, (hl)
		inc	hl
		ld	a, (hl)
		inc	hl
		ld	(0xFFFF), a
		ld	c, (hl)
		inc	hl
		ld	b, (hl)
		inc	hl
		ld	a, (hl)             ; the count
		or	a, a
		jr	z, 7$
		ld	l, c                ; hl: the tiles
		ld	h, b
		ld	c, #0xBF
		out	(c), e
		out	(c), d
		dec	c
		ld	e, a                ; the count, and d what has gone
		ld	d, #0
	54$:
		call	_out_32
		inc	d
		dec	e
		jr	z, 56$
		in	a, (0x7E)           ; from line 18 on no other tile
		cp	a, #0xC0
		jr	nc, 54$
		cp	a, #18
		jr	c, 54$
		; no time for more: what is left
		ld	c, l
		ld	b, h
		pop	hl                  ; bc: from where; hl: the record
		push	hl
		ld	a, d                ; vram + 32 * d
		rrca
		rrca
		rrca
		ld	d, a
		and	a, #0xE0
		add	a, (hl)
		ld	(hl), a
		inc	hl
		jr	nc, 55$
		inc	(hl)
	55$:
		ld	a, d                ; (the high byte of 32 * d)
		and	a, #0x1F
		add	a, (hl)
		ld	(hl), a
		inc	hl
		inc	hl
		ld	(hl), c             ; from; then the count
		inc	hl
		ld	(hl), b
		inc	hl
		ld	(hl), e
		pop	hl
		jp	9$
	56$:
		pop	hl
	57$:
		ld	bc, #6              ; the next record
		add	hl, bc
		jp	51$
	7$:
		; the rows of the view: s.rows of them are left
		ld	l, c
		ld	h, b
	71$:
		ld	c, #0xBF            ; a row: de: its address, hl: its cells
		out	(c), e
		out	(c), d
		dec	c
		call	_out_40
		ld	a, #64              ; the next row of the table
		add	a, e
		ld	e, a
		jr	nc, 72$
		inc	d
	72$:
		push	hl
		ld	hl, (_ss_rows)      ; the last one ends the run
		dec	(hl)
		pop	hl
		jr	z, 56$
		in	a, (0x7E)           ; from line 17 on no other row
		cp	a, #0xC0
		jr	nc, 71$
		cp	a, #17
		jr	c, 71$
		ld	c, l                ; the record goes on from the next row
		ld	b, h
		pop	hl
		push	hl
		ld	(hl), e             ; its address, and where its cells are
		inc	hl
		ld	(hl), d
		inc	hl
		inc	hl
		ld	(hl), c
		inc	hl
		ld	(hl), b
		pop	hl
	9$:
		ld	(#_s + 54), hl      ; tail: what the next VBLANK begins with
		ld	a, #0xE0            ; register 1: the display on
		out	(0xBF), a
		ld	a, #0x81
		out	(0xBF), a
		pop	af                  ; the bank there was
		ld	(0xFFFF), a
		ret
	__endasm;
}

/* the stage's own frame interrupt, instead of main.c's */
static void stage_vblank(void)
{
	s.ticks++;
	send();
	sound_frame();
}

/* ---- what goes to VRAM */

static Run *room(uint8_t runs)                  /* place for so many at the queue's end */
{
	if (s.tail == s.head)
	{
		__asm__("di");
		if (s.tail == s.head)
			s.tail = s.head = s.queue;
		__asm__("ei");
	}
	if (s.head + runs > s.queue + RUNS)
	{
		while (s.tail != s.head)
			__asm__("halt");
		return room(runs);
	}
	return s.head;
}

/* a run's record: count tiles from the number on, which have to be all in one bank (512 in each), to the place tile of VRAM */
static void set_run(Run *run, uint16_t number, uint16_t tile, uint8_t count)
{
	run->vram = tile * 32 | 0x4000;
	run->bank = SS_TILES_BANK + (uint8_t)(number >> 9);
	run->from = 0x8000 | (number & 511) << 5;
	run->count = count;
}

/* tiles by their number to the queue */
static void load(uint16_t number, uint16_t tile, uint8_t count)
{
	set_run(room(1), number, tile, count);
	s.head++;
}

/* a stream's tiles to a place of VRAM, in the queue or with the step; the data bank is mapped */
static void load_stream(uint8_t stream, uint16_t tile)
{
	const uint8_t *at = BYTES(WORDS(SS_STREAMS)[stream]);
	load(*WORDS(at), tile, at[2]);
}

/* the same, in the VBLANK in which the step is shown: for what its sprites need at once */
static void step_stream(uint8_t stream, uint16_t tile)
{
	const uint8_t *at = BYTES(WORDS(SS_STREAMS)[stream]);
	set_run(&s.frame[s.frame_runs++], *WORDS(at), tile, at[2]);
}

/* ---- the tube */

uint16_t *const ss_list = big.list, *const ss_held = big.held, *const ss_map = big.map;

/* the list's tiles that are not in their places, to the queue, in runs. The bank of the places is mapped */
static uint8_t list_count;
static uint16_t next_vram, next_number;
static Run *list_run;                           /* where the next run goes; the last one is right before it */

static void queue_list(void) __naked
{
	__asm
		ld	hl, (_ss_list)      ; hl: the numbers of the tiles of the view
	1$:
		ld	e, (hl)             ; de: the next one
		inc	hl
		ld	d, (hl)
		inc	hl
		push	hl
		ld	l, e                ; its word in the table of places
		ld	h, d
		add	hl, hl
		ld	bc, #SS_SLOTS
		add	hl, bc
		ld	c, (hl)
		inc	hl
		ld	b, (hl)             ; its place * 2
		ld	hl, (_ss_held)      ; hl: what that place has now
		add	hl, bc
		ld	a, (hl)
		cp	a, e
		jr	nz, 2$
		inc	hl                  ; (the high bytes)
		ld	a, (hl)
		cp	a, d
		jr	z, 9$
		dec	hl
	2$:
		ld	(hl), e             ; another one: from here on it has this
		inc	hl
		ld	(hl), d
		ld	l, c
		ld	h, b
		add	hl, hl
		add	hl, hl
		add	hl, hl
		add	hl, hl
		set	6, h                ; its address
		ld	bc, (_next_vram)    ; after the last run, in VRAM and in ROM?
		ld	a, l
		cp	a, c
		jr	nz, 3$
		ld	a, h
		cp	a, b
		jr	nz, 3$
		ld	a, (_next_number)   ; (and the number)
		cp	a, e
		jr	nz, 3$
		ld	a, (_next_number + 1)
		cp	a, d
		jr	nz, 3$
		ld	a, d                ; (not over the end of a bank)
		and	a, #1
		or	a, e
		jr	z, 3$
		; one more of the same run
		ld	bc, #32
		add	hl, bc
		ld	(_next_vram), hl
		inc	de
		ld	(_next_number), de
		ld	hl, (_list_run)     ; its count is its last byte
		dec	hl
		inc	(hl)
		jr	9$
	3$:
		push	de                  ; another run, of one tile; de: its address
		ex	de, hl
		ld	hl, (_list_run)
		ld	(hl), e             ; vram
		inc	hl
		ld	(hl), d
		inc	hl
		push	hl
		ld	hl, #32             ; where the next one is to be to go with it
		add	hl, de
		ld	(_next_vram), hl
		pop	hl
		pop	de
		ld	a, d                ; bank: 512 tiles in each
		rrca
		and	a, #0x7F
		add	a, #SS_TILES_BANK
		ld	(hl), a
		inc	hl
		ld	a, e                ; from: 8000h + 32 * (number & 511)
		rrca
		rrca
		rrca
		ld	c, a
		and	a, #0xE0
		ld	(hl), a
		inc	hl
		ld	a, d                ; (its high byte)
		and	a, #1
		rrca
		rrca
		rrca
		or	a, #0x80
		ld	b, a
		ld	a, c
		and	a, #0x1F
		or	a, b
		ld	(hl), a
		inc	hl
		ld	(hl), #1            ; count
		inc	hl
		ld	(_list_run), hl
		inc	de
		ld	(_next_number), de
	9$:
		pop	hl                  ; the next of the list
		ld	a, (_list_count)
		dec	a
		ld	(_list_count), a
		jp	nz, 1$
		ret
	__endasm;
}


static const uint16_t *mirror_from;
/* a view's name table to the map with the cells of each row from right to left, turned; its bank is mapped */
static void mirror(void) __naked
{
	__asm
		ld	de, (_ss_map)       ; de: to
		ld	hl, (_mirror_from)
		ld	bc, #38
		add	hl, bc              ; hl: the last cell of a row
		ld	b, #18              ; b: the rows left, then the cells of one
	1$:
		push	bc
		ld	b, #20
	2$:
		ld	a, (hl)             ; a cell: its low byte
		ld	(de), a
		inc	hl
		inc	de
		ld	a, (hl)             ; its high one, with the bit that turns it from left to right
		xor	a, #2
		ld	(de), a
		inc	de
		dec	hl                  ; the cell before it
		dec	hl
		dec	hl
		djnz	2$
		ld	bc, #80             ; to the end of the next row
		add	hl, bc
		pop	bc
		djnz	1$
		ret
	__endasm;
}

/* the tube's script to its next view, which goes to the queue */
static void next_view(void)
{
	const uint8_t *at = s.tube_at, *view;
	uint8_t op, bank;
	uint16_t table;
	Run *run;

	ROM_BANK = SS_DATA_BANK;
	s.way_then = 0xFF;
	while ((op = *at++) & 0x80)
	{
		if (op == 0xFF || (op & 0xF0) == 0x80 && (op & 15) == s.way_next)
			at = BYTES(*WORDS(at));
		else if ((op & 0xF0) == 0x90)
			s.way_then = op & 15;
		else
			at += 2;
	}
	s.tube_at = at;
	s.line_then = BYTES(SS_LINE_OF)[(op & 0x3F) * 3 + BYTES(SS_KINDS)[s.stage]];
	view = BYTES(SS_VIEWS) + (op & 0x3F) * 3;
	bank = view[0];
	view = BYTES(*WORDS(view + 1));
	run = room(130);
	ROM_BANK = bank;
	list_count = *view++;
	memcpy(big.list, view, list_count * 2);
	view += list_count * 2;
	if (op & 0x40)
	{
		mirror_from = WORDS(view);
		mirror();
		view = (const uint8_t *)big.map;
	}
	ROM_BANK = SS_SIDE_BANK;
	list_run = run;
	next_vram = 0;
	queue_list();
	run = list_run;
	table = s.table == 0xFF ? 0x3000 : 0x3800;  /* the one that is not shown */
	run->vram = table + (3 * 32 + 6) * 2 | 0x4000;
	run->bank = bank;
	run->from = (uint16_t)view;
	run->count = 0;
	s.rows = 18;
	s.head = run + 1;
}

/* a step of the tube: the next view is shown when the one there has had its steps and it is all in VRAM */
static void tube_step(void)
{
	if (s.view_ready == 2)                      /* (it went with the last step) */
	{
		s.view_ready = 1;
		next_view();
	}
	if (s.tube_timer)
		s.tube_timer--;
	if (s.tube_timer || s.tube_wait == 0xFF || s.rows)
		return;
	s.tube_timer = s.tube_wait;
	if (s.way_then != 0xFF)
		s.way_now = s.way_then;
	s.view_ready = 2;
	s.flip = 1;
	if (s.line_now != s.line_then)
	{
		s.line_now = s.line_then;
		s.new_colours = 1;
	}
}

/* the lines of colours, white fifteenths of the way to white */
static void put_colours(void)
{
	uint8_t scale[16], i, c;
	uint8_t *to = s.shown;
	const uint8_t *from = BYTES(SS_LINES) + s.line_now * 32;

	s.new_colours = 0;
	ROM_BANK = SS_DATA_BANK;
	memcpy(to, from, 32);
	memcpy(to + 32, BYTES(SS_SPRITE_LINES) + s.stage * 32, 32);
	if (s.tails)                                /* (the green is only in Sonic's poses) */
	{
		to[62] = (uint8_t)SS_TAILS_ORANGE;
		to[63] = SS_TAILS_ORANGE >> 8;
	}
	if (s.got_colours)                          /* (got_cell) */
	{
		to[20] = 0xFF;
		to[21] = 0x0F;
		to[22] = to[23] = 0;
	}
	if (s.white)
	{
		for (i = 0; i < 16; i++)
			scale[i] = i + (uint8_t)((uint16_t)((uint8_t)((15 - i) * s.white) * 17 + 17) >> 8);
		for (i = 64; i; i--, to++)
		{
			c = *to;
			*to = scale[c & 15] | (i & 1 ? 0 : scale[c >> 4] << 4);
		}
	}
	s.colours = 1;
}

/* ---- the sprites */

static uint8_t *sat_y_to, *sat_xt_to;
static uint8_t sprites_left, piece_tile;        /* the first tile's number in the sprites' 256 */
#define SPRITE(tile) ((uint8_t)(tile))          /* (they are 256 to 511) */

/* a frame's pieces, from its count, at a place of the screen (x in xy's high byte) */
static void pieces(const uint8_t *frame, uint16_t xy) __naked
{
	(void)frame; (void)xy;
	__asm
		; hl: the frame, de: the place
		ld	b, (hl)
		inc	hl
		ld	a, (_sprites_left)  ; b: its pieces; no room for all of them: none
		sub	a, b
		ret	c
		ld	(_sprites_left), a
		ld	a, (_piece_tile)    ; c: the tile the ones of the frame are counted from
		ld	c, a
		push	de
		exx
		pop	bc                  ; the other registers: b: x and c: y in the table of sprites
		ld	a, b
		add	a, #48
		ld	b, a
		ld	a, c
		add	a, #15              ; 24 lines over the screen, less the 8 it does not show and 1
		ld	c, a
		ld	hl, (_sat_xt_to)    ; hl: the next x and tile, de: the next y
		ld	de, (_sat_y_to)
		exx
	1$:
		ld	a, (hl)             ; a piece: its x
		inc	hl
		exx
		add	a, b
		ld	(hl), a
		inc	hl
		exx
		ld	a, (hl)             ; its y
		inc	hl
		exx
		add	a, c
		ld	(de), a
		inc	de
		exx
		ld	a, (hl)             ; its tile
		inc	hl
		add	a, c
		exx
		ld	(hl), a
		inc	hl
		exx
		djnz	1$
		exx                         ; the next frame goes on from here
		ld	(_sat_xt_to), hl
		ld	(_sat_y_to), de
		exx
		ret
	__endasm;
}

#define XY(x, y) ((uint16_t)(uint8_t)(x) << 8 | (uint8_t)(y))

static void put_frame(uint8_t frame, uint16_t xy)       /* one of those that stay in VRAM */
{
	piece_tile = 0;
	pieces(BYTES(WORDS(SS_FRAMES)[frame]), xy);
}

/* a stream's frame, whose tiles are from tile on */
static void put_stream(uint8_t stream, uint8_t tile, uint16_t xy)
{
	piece_tile = tile;
	pieces(BYTES(WORDS(SS_STREAMS)[stream]) + 3, xy);
}

/* ---- the objects */

/* the script's: an object starts at the end of the tube, at one of the angles there are tables for (number) */
static void add_object(uint8_t kind, uint8_t number)
{
	Object *o;
	const uint8_t *at;
	const uint8_t next = s.last == OBJECTS - 1 ? 0 : s.last + 1;

	s.toggle ^= 1;                              /* (spa's: one of every two has its shadow in this step, the other in the next) */
	if (next == s.first || kind == FLOWER && s.no_emerald)
		return;
	o = &s.objects[s.last];
	s.last = next;
	at = BYTES(SS_ANGLES) + number * 10;
	o->kind = kind;
	o->age = 0;
	o->level = WORDS(at)[0];
	o->side = WORDS(at)[1];
	o->left = WORDS(at)[2];
	o->shade = WORDS(at)[3];
	o->mirrored = at[8];
	o->shade_frame = SSF_SHADOW + at[9];
	o->toggle = s.toggle;
}

/* a byte by chance; the stage's start gives the first by the V counter */
static uint8_t random(void)
{
	s.dice = s.dice * 5 + 0x3B;
	return s.dice ^ (uint8_t)(s.dice >> 4);
}

/* the sparks of a ring or a flower that he takes: 7 frames of 2 steps, over the oldest ones if there are SPARKS */
static void spark(uint8_t x, uint8_t y)
{
	Spark *spark = &s.sparks[s.spark_next];
	s.spark_next = (s.spark_next + 1) & (SPARKS - 1);
	spark->frame = 1;
	spark->wait = 2;
	spark->x = x;
	spark->y = y;
}

/* what an object does to Sonic: he is at its depth, and this near on the screen */
static void touch(Object *o, uint8_t x, uint8_t y)
{
	uint8_t d = (uint8_t)(s.x >> 4) - x;
	if ((uint8_t)(d + 16) > 32)
		return;
	d = (uint8_t)(s.y >> 4) - y;
	if ((uint8_t)(d + 16) > 32)
		return;
	if (o->kind == BOMB)
	{
		if (s.flags1 & 6)                       /* (he has just been hit, or he is in a jump) */
			return;
		s.flags2 |= 2;
		s.blast = 1;
		s.blast_x = x;
		s.blast_y = y;
	}
	else if (o->kind == FLOWER)
	{
		s.flower = 1;
		spark(x, y);
		OBJECT_SOUND(0xC5);
	}
	else
	{
		spark(x + (random() & 15) - 8, y + (random() & 15) - 8);
		OBJECT_SOUND(0x9A);
		rings++;
	}
	o->kind = 0xFF;
}

static void put_sonic(void);

/* the objects a step nearer, and their sprites, the nearest first; Sonic among them */
static void objects(void)
{
	uint8_t i = s.first, x, y, size, step, bank, base = 0, his = 0;
	Object *o;
	const uint8_t *at;
	uint8_t *shade = s.shades;

	bank = SS_LEVEL_BANK;
	if (s.way_now == RIGHT || s.way_now == LEFT)
		bank = SS_SIDE_BANK;
	else if (s.way_now)
		base = s.way_now == UP ? AGES * 3 : AGES * 6;
	for (; i != s.last; i = i == OBJECTS - 1 ? 0 : i + 1)
	{
		o = &s.objects[i];
		step = o->age++;
		if (step == AGES)
		{
			s.first = i == OBJECTS - 1 ? 0 : i + 1;
			continue;
		}
		if (!his && step < 26)                  /* (his depth: E1h) */
		{
			his = 1;
			put_sonic();
		}
		if (o->kind == 0xFF)
			continue;
		at = BYTES((s.way_now == LEFT ? o->left : s.way_now == RIGHT ? o->side : o->level) + base);
		at += step;
		at += step;
		at += step;
		ROM_BANK = bank;
		x = at[0];
		y = at[1];
		size = at[2];
		if (size == 255)
			continue;
		if (s.way_now == LEFT || o->mirrored && s.way_now != RIGHT)
			x = 160 - x;
		if (o->shade && o->toggle == (s.ticks_all & 1) && shade < s.shades + 45)
		{
			ROM_BANK = SS_LEVEL_BANK;
			at = BYTES(o->shade);
			at += step;
			at += step;
			*shade++ = o->mirrored ? x - at[0] : x + at[0];
			*shade++ = y + at[1];
			*shade++ = o->shade_frame + size;
		}
		ROM_BANK = SS_DATA_BANK;
		if (step == 25 || step == 26)
		{
			touch(o, x, y);
			if (o->kind == 0xFF)
				continue;
		}
		if (o->kind == RING)
			put_frame(SSF_RING + s.phase * 5 + size, XY(x, y));
		else if (o->kind == BOMB)
			put_frame(SSF_BOMB + size, XY(x, y));
		else
		{
			size = SSS_FLOWER + size + (s.phase == 3 ? 5 : s.phase * 5);
			if (!s.letter_count && !s.sign)
			{
				step_stream(size, SS_SHARED_TILE + 9);
				put_stream(size, SPRITE(SS_SHARED_TILE + 9), XY(x, y));
			}
		}
	}
	ROM_BANK = SS_DATA_BANK;
	if (!his)
		put_sonic();
	s.shade_count = shade - s.shades;
}

/* the sparks, the bomb's blast, the rings he drops, the emerald */
static void effects(void)
{
	Spark *spark = s.sparks;
	Lost *lost = s.lost;
	uint8_t i;

	for (i = SPARKS; i; i--, spark++)
		if (spark->frame)
		{
			put_frame(SSF_SPARK - 1 + spark->frame, XY(spark->x, spark->y));
			if (!--spark->wait)
			{
				spark->wait = 2;
				if (++spark->frame == 8)
					spark->frame = 0;
			}
		}
	if (s.blast)
	{
		if (!s.letter_count && !s.sign)
		{
			i = SSS_BLAST + ((s.blast - 1) >> 1);
			if (s.blast & 1)
				step_stream(i, SS_SHARED_TILE);
			put_stream(i, SPRITE(SS_SHARED_TILE), XY(s.blast_x, s.blast_y));
		}
		if (++s.blast == 9)
			s.blast = 0;
	}
	for (i = LOST; i; i--, lost++)
		if (lost->life)
		{
			lost->dy += 6;
			lost->x += lost->dx;
			lost->y += lost->dy;
			if (!--lost->life || (uint16_t)(lost->x + 256) >= 0xC0 * 16 || (uint16_t)(lost->y + 512) >= 0xD8 * 16)
				lost->life = 0;
			else if (lost->life & 1 ^ lost->blink)
				put_frame(SSF_RING + 4 + s.phase * 5, XY(lost->x >> 4, lost->y >> 4));
		}
	if (s.emerald)
	{
		const uint8_t *at = BYTES(SS_EMERALD_WAY) + (s.emerald - 1) * 2;
		i = at[1];
		if (s.shared_frame != SSS_EMERALD + i)
		{
			s.shared_frame = SSS_EMERALD + i;
			step_stream(SSS_EMERALD + i, SS_SHARED_TILE);
		}
		put_stream(SSS_EMERALD + i, SPRITE(SS_SHARED_TILE), XY(80, at[0]));
		if (s.emerald < SS_EMERALD_STEPS)
			s.emerald++;
	}
}

/* a bomb: up to 6 of his rings go out from where he is, for 78h steps at most; the count is lowered in sonic() */
static void drop_rings(void)
{
	uint8_t count = rings > 6 ? 6 : rings, angle;
	static const uint8_t angles[6] = { 0x78, 0x88, 0x98, 0x68, 0x58, 0xA8 };
	Lost *lost = s.lost;

	if (!count)
		return;
	for (; count; count--, lost++)
	{
		angle = angles[count - 1] + (uint8_t)(s.angle >> 8);
		lost->life = 0x78;
		lost->blink = count >> 1 & 1;
		lost->x = s.x;
		lost->y = s.y;
		lost->dx = SHORTS(SS_SINE)[angle + 64] >> 3;            /* 200h of spa's 256ths */
		lost->dy = -((SHORTS(SS_SINE)[angle] * 6) >> 4);
	}
	OBJECT_SOUND(0x88);
}

/* ---- Sonic */

enum { IDLE, RUNNING, IN_AIR, SLIPPING, TO_BOTTOM, HIT, GOT_EMERALD, POSE };

static void slip_set(void)                      /* off the wall: he falls from its top, or slides down */
{
	const uint8_t angle = s.angle >> 8;
	if (angle < 0x18 || angle > 0x68)
	{
		s.move = SLIPPING;
		return;
	}
	s.dx = s.dy = 0;
	s.fx = s.fy = 0;
	s.jumping = 0;
	s.flags1 |= 2;
	s.turn_speed = 0;
	s.move = IN_AIR;
}

static void fall(void)                          /* a step in the air */
{
	int16_t x, y;
	uint16_t far;
	uint8_t across, up;

	if (!(s.flags1 & 1))
	{
		if (s.pad & PAD_RIGHT)
			s.dx += 0x40;
		if (s.pad & PAD_LEFT)
			s.dx -= 0x40;
	}
	/* his feet turn to the bottom */
	if ((uint8_t)(s.angle >> 8) == 0xC0)
		s.angle = 0xC000;
	else
	{
		x = s.angle + 0x4000;
		if (x < 0)
			x = x > -0xA00 ? 0 : x + 0xA00;
		else
			x = x <= 0xA00 ? 0 : x - 0xA00;
		s.angle = x - 0x4000;
	}
	s.dy += 0xB0;
	x = s.dx + s.fx;                            /* 8.8 on 12.4 */
	s.fx = x & 15;
	s.x += x >> 4;
	y = s.dy + s.fy;
	s.fy = y & 15;
	s.y += y >> 4;
	x = (s.x >> 4) - 80;
	y = (s.y >> 4) - 44;
	if (y < 0)
		return;
	across = x < 0 ? -x : x;
	up = y;
	far = (uint16_t)across * across + (uint16_t)up * up;
	if (across < 100 && y < 100 && far < 0x2059)
		return;
	/* on the tube again, at that angle */
	s.flags1 &= ~2;
	if (s.jumping)
		s.jumping = 0;
	if (up <= across)
		far = BYTES(SS_ATAN)[((uint16_t)up << 6) / across];
	else
		far = 0x40 - BYTES(SS_ATAN)[((uint16_t)across << 6) / up];
	if (x < 0)
		far = 0x80 - far;
	s.angle = (uint16_t)(uint8_t)-(uint8_t)far << 8 | s.angle & 255;
	s.move_timer = 0x14;
	s.move = IDLE;
}

/* where he is on the screen, by his angle and the way the tube goes: a table of 256 x and 256 y for each but the left, the right's mirrored */
static void sonic_place(void)
{
	const uint8_t angle = s.angle >> 8;
	const uint8_t *at = BYTES(SS_SONIC_PLACES) + angle;
	if (s.way_now == LEFT)
		at = BYTES(SS_SONIC_PLACES) + 512 + (uint8_t)(0x80 - angle);
	else if (s.way_now == RIGHT)
		at += 512;
	else if (s.way_now)
		at += s.way_now == UP ? 1024 : 1536;
	s.x = (s.way_now == LEFT ? 160 - at[0] : at[0]) << 4;
	s.y = at[256] << 4;
}

/* A step of his: how he moves (s.move) by the pad and the angle, what the stage or a bomb asks for (flags2), a jump; then his angle and
   his place. In the air fall() has them instead */
static void sonic(void)
{
	uint8_t angle;
	int16_t slow;

	if (s.pose_timer)
		s.pose_timer--;
	else
	{
		s.pose_timer = 2;
		s.pose = s.pose == 4 ? 0 : s.pose + 1;
	}
	if (s.flags1 & 4 && !--s.blink)
		s.flags1 &= ~4;
	switch (s.move)
	{
	case IN_AIR:
		fall();
		if (s.move == IN_AIR)
			return;
		break;
	case RUNNING:
		if (!(s.flags1 & 1))
		{
			if (s.pad & PAD_RIGHT)
				s.turn_speed += 0xC0;
			else if (s.pad & PAD_LEFT)
				s.turn_speed -= 0xC0;
			if (s.turn_speed > 0x600)
				s.turn_speed = 0x600;
			if (s.turn_speed < -0x600)
				s.turn_speed = -0x600;
		}
		if (s.flags1 & 1 || !(s.pad & (PAD_LEFT | PAD_RIGHT)))
		{
			s.move = IDLE;
			s.move_timer = 0x14;
		}
		angle = s.angle >> 8;
		if (angle >= 0x18 && angle <= 0x68 && s.turn_speed < 0x100 && s.turn_speed > -0x100)
		{
			slip_set();
			if (s.move == IN_AIR)
				return;
		}
		break;
	case SLIPPING:
		if (!(s.flags1 & 0x18))
			s.turn_speed = -((SHORTS(SS_SINE)[(uint8_t)(s.angle >> 8) + 64] * 3) >> 1);     /* the cosine by 180h */
		break;
	case HIT:
		if (!--s.move_timer)
		{
			s.flags1 &= ~0x11;
			s.move = IDLE;
			s.move_timer = 0x14;
		}
		else
			goto place;
	case IDLE:
		if (s.flags1 & 8)
			s.move = TO_BOTTOM;
		else
		{
			slow = -s.turn_speed >> 2;
			s.turn_speed = slow ? s.turn_speed + slow : 0;
			if (s.move_timer)
				s.move_timer--;
			else
			{
				angle = s.angle >> 8;
				if (angle < 0xA8 || angle > 0xD8)
				{
					slip_set();
					if (s.move == IN_AIR)
						return;
				}
			}
		}
		break;
	case GOT_EMERALD:
		s.turn_speed = -0x100;
		if (!--s.move_timer)
		{
			s.turn_speed = 0;
			s.move = POSE;
			s.stance = 0;
		}
		goto turn;
	case POSE:
		goto place;
	}
	if (s.move == SLIPPING && s.flags1 & 8)
		s.move = TO_BOTTOM;
	if (s.move == TO_BOTTOM)
	{
		angle = (s.angle >> 8) + 0x40;
		if ((uint8_t)(angle + 2) > 4)
			s.turn_speed = (uint8_t)((s.angle >> 8) - 0x40) & 0x80 ? -0x200 : 0x200;
		else
		{
			s.angle = 0xC000 | s.angle & 255;
			s.turn_speed = 0;
		}
	}
	if (s.flags2 & 2)                           /* a bomb */
	{
		s.flags2 &= ~2;
		s.flags1 |= 0x15;
		s.blink = 60;
		s.turn_speed = 0;
		drop_rings();
		rings = rings > 10 ? rings - 10 : 0;
		s.hurt_step = 7;
		s.hurt_timer = 4;
		s.move_timer = 30;
		s.move = HIT;
	}
	else if (s.flags1 & 1)
	{
		if (s.flags2 & 4)
		{
			s.flags2 &= ~4;
			s.move = GOT_EMERALD;
			s.move_timer = 10;
		}
		else if (s.flags2 & 8)
		{
			s.flags2 &= ~8;
			s.move = POSE;
			s.stance = 1;
		}
	}
	else if (s.pressed & PAD_JUMP)
	{
		angle = s.angle >> 8;
		s.flags1 |= 2;
		s.dx = -SHORTS(SS_SINE)[angle + 64] * 6;
		s.dy = SHORTS(SS_SINE)[angle] * 12;
		s.fx = s.fy = 0;
		s.jumping = 1;
		s.turn_speed = 0;
		s.move = IN_AIR;
		PLAYER_SOUND(0x85);
		fall();
		return;
	}
	else if (s.pad & (PAD_LEFT | PAD_RIGHT) && s.move != TO_BOTTOM)
		s.move = RUNNING;
turn:
	if (!(s.flags1 & 0x10))
		s.angle += s.turn_speed;
place:
	sonic_place();
}

/* his sprites: the frame by what he does and by the eighth of the tube he is in, its tiles only when it is another one; while he blinks he is
   seen in one step of every two */
static void put_sonic(void)
{
	static const uint8_t spin[7] = { 7, 0, 1, 2, 3, 4, 5 }, fails[4] = { 43, 44, 45, 44 };
	uint8_t frame, face = (uint8_t)((uint8_t)(s.angle >> 8) + 0x10) >> 5;
	uint16_t xy = XY(s.x >> 4, s.y >> 4);

	if (s.move == POSE)
		frame = (s.stance ? fails[s.ticks_all >> 3 & 3] : 42);
	else if (s.jumping)
		frame = 40 + (s.ticks_all & 1);
	else if (s.hurt_step)
	{
		frame = spin[s.hurt_step - 1];
		if (!--s.hurt_timer)
		{
			s.hurt_timer = 4;
			s.hurt_step--;
		}
	}
	else
		frame = s.pose * 8 + face;
	frame += s.tails ? SSS_TAILS : SSS_SONIC;
	if (frame != s.sonic_frame)
	{
		s.sonic_frame = frame;
		step_stream(frame, SS_SONIC_TILE);
	}
	if (!(s.flags1 & 4) || s.ticks_all & 1)
		put_stream(frame, SPRITE(SS_SONIC_TILE), xy);
}

/* his shadow: on the tube under him, in a jump on its bottom */
static void put_under(void)
{
	uint8_t frame = SSS_UNDER + ((uint8_t)((uint8_t)(s.angle >> 8) + 0x10) >> 5);
	uint16_t xy = XY(s.x >> 4, s.y >> 4);
	const uint8_t *at;

	if (s.move == IN_AIR)
	{
		if ((uint16_t)s.x >= 160 * 16)
			return;
		ROM_BANK = SS_SIDE_BANK;
		at = BYTES(SS_JUMP_SHADES) + (s.x >> 4) * 3;
		xy = XY(at[0], at[1]);
		frame = SSS_UNDER + at[2];
		ROM_BANK = SS_DATA_BANK;
	}
	else if ((uint8_t)((uint8_t)(s.angle >> 8) - 6) < 0x74)
		return;
	if (frame != s.under_frame)
	{
		s.under_frame = frame;
		step_stream(frame, SS_UNDER_TILE);
	}
	put_stream(frame, SPRITE(SS_UNDER_TILE), xy);
}

/* ---- the messages */

/* a step of the message's letters: they come down (some do), wait, and fly out each its own way */
static void step_letters(void)
{
	Letter *letter = s.letters;
	uint8_t i, alive = 0;

	for (i = s.letter_count; i; i--, letter++)
	{
		if (!letter->state)
			continue;
		alive = 1;
		if (letter->state == 1)                 /* it slides down to its place */
		{
			if (letter->wait)               /* (behind the row under it) */
			{
				letter->wait--;
				continue;
			}
			letter->y += 0x300;
			if (letter->y >> 8 >= letter->rest_y)
			{
				letter->y = letter->rest_y << 8;
				letter->wait = 0x2D;
				letter->state = 2;
			}
		}
		else if (letter->state == 2)
		{
			if (!--letter->wait)
				letter->state = 3;
		}
		else
		{
			letter->x += letter->dx;
			letter->y += letter->dy;
			if (letter->x >> 8 > 160 || letter->y >> 8 > 160)
			{
				letter->state = 0;
				continue;
			}
		}
		put_stream(letter->stream, letter->tile, XY(letter->x >> 8, letter->y >> 8));
	}
	if (!alive)
		s.letter_count = 0;
}

static uint16_t letter_tiles;                   /* the place for the next one's */

/* a letter more, with its place and how it flies out; its tiles go to the queue, unless there is one alike */
static void add_letter(uint8_t stream, uint8_t x, uint8_t y, uint8_t slides, const int16_t *speed)
{
	Letter *letter = &s.letters[s.letter_count], *other = s.letters;
	uint8_t i;

	for (i = s.letter_count; i; i--, other++)
		if (other->stream == stream)
			break;
	if (i)
		letter->tile = other->tile;
	else
	{
		letter->tile = SPRITE(letter_tiles);
		load_stream(stream, letter_tiles);
		letter_tiles += BYTES(WORDS(SS_STREAMS)[stream])[2];
	}
	letter->stream = stream;
	letter->x = x << 8;
	letter->rest_y = y;
	letter->y = slides ? 0 : y << 8;
	letter->state = slides ? 1 : 2;
	letter->wait = slides ? (uint8_t)(72 - y) / 3 : 0x1E;
	letter->dx = speed[0];
	letter->dy = speed[1];
	s.letter_count++;
}

/* a message's letters (how many, then 8 bytes for each one), their tiles from tiles on */
static void message(const uint8_t *at, uint16_t tiles)
{
	uint8_t count = *at++;
	letter_tiles = tiles;
	s.loading = 1;
	for (; count; count--, at += 8)
		add_letter(at[0], at[1], at[2], at[3], SHORTS(at + 4));
}

static void goal_message(void)                  /* GET 30 / RINGS! */
{
	uint8_t number = s.goal, x = number >= 100 ? 100 : 92, i = 0;
	message(BYTES(SS_GOAL_MESSAGE), SS_SHARED_TILE);
	do
	{
		add_letter(SSS_NUMBER + number % 10, x, 56, 0, SHORTS(SS_GOAL_DIGITS) + i);
		number /= 10;
		x -= 8;
		i += 2;
	} while (number);
}

/* ---- what is written over a tube that stands still */

#define SHOWN_TABLE (s.table == 0xFF ? 0x3800 : 0x3000)
#define ROW(n) ((3 + (n)) * 64 + 12)            /* a row's first cell on the screen */

/* count bytes (0: 256) of VRAM, by the control port: with the interrupts off, as they write to it */
static void read_vram(uint16_t at, uint8_t *to, uint8_t count)
{
	__asm__("di");
	ss_control = (uint8_t)at;
	ss_control = at >> 8;
	do
		*to++ = ss_data;
	while (--count);
	__asm__("ei");
}

/* rows of cells to the shown table, by the queue */
static void load_rows(const uint16_t *cells, uint8_t row, uint8_t rows)
{
	Run *run = room(1);
	run->vram = SHOWN_TABLE + ROW(row) | 0x4000;
	run->bank = SS_DATA_BANK;                   /* (they are in RAM) */
	run->from = (uint16_t)cells;
	run->count = 0;
	s.rows = rows;
	s.head++;
}

/* a tile that is in RAM or in the data's bank, to the queue */
static void load_from(const uint8_t *from, uint16_t tile)
{
	Run *run = room(1);
	run->vram = tile * 32 | 0x4000;
	run->bank = SS_DATA_BANK;
	run->from = (uint16_t)from;
	run->count = 1;
	s.head++;
}

/* 8 pixels of a plane from right to left */
static uint8_t mirrored(uint8_t bits)
{
	uint8_t i, out = 0;
	for (i = 8; i; i--)
	{
		out = out << 1 | bits & 1;
		bits >>= 1;
	}
	return out;
}

#define GOT_ROW 6                               /* its two rows */
#define got_under big.list                      /* their cells without it */
#define got_cells big.map                       /* and with it; then the tiles on their way to VRAM, 8 by turns */
#define got_tiles ((uint8_t *)(big.map + 40))

/* GOT A CHAOS EMERALD!: a cell more of it, over the tile that is there, in a place of its own. Its white is the entry 10, its black 11 */
static void got_cell(void)
{
	const uint8_t *text = BYTES(SS_GOT_CELLS) + s.got * 17;
	const uint8_t cell = *text++;
	const uint16_t word = got_under[cell];
	uint8_t under[32], *to = got_tiles + (s.got & 7) * 32, row, plane, b;
	const uint8_t *from;

	read_vram((word & 0x1FF) * 32, under, 32);
	for (row = 0; row < 8; row++, text++)
	{
		from = under + (word & 0x400 ? 7 - row : row) * 4;
		for (plane = 0; plane < 4; plane++)
		{
			b = *from++;
			if (word & 0x200)
				b = mirrored(b);
			b &= ~text[0];
			if (plane & 1)
				b |= text[0];
			if (!plane)
				b |= text[0] & ~text[8];
			*to++ = b;
		}
	}
	got_cells[cell] = SS_BIG_TILE + s.got;
	load_from(to - 32, SS_BIG_TILE + s.got);
	s.got++;
}

/* until the last step is shown and the queue is empty */
static void wait_sent(void)
{
	while (s.ready || s.tail != s.head)
		__asm__("halt");
}

static void read_pad(void);

/* START: the grey band with PAUSE, over the tube, until START again. Its 7 tiles go where the shown view has none; what was there (the
   next view's) comes back after */
static void pause(void)
{
	uint8_t *const used = (uint8_t *)big.list, *const kept = (uint8_t *)(big.map + 120);
	uint16_t *const under = big.map, *const band = big.map + 60, *const line = big.map + 240;
	uint16_t places[7];
	uint8_t row, i, n;

	wait_sent();
	memset(used, 0, SS_SLOT_COUNT);
	for (row = 0; row < 18; row++)
	{
		read_vram(SHOWN_TABLE + ROW(row), (uint8_t *)line, 40);
		if (row >= 8 && row < 11)
			memcpy(under + (row - 8) * 20, line, 40);
		for (i = 0; i < 20; i++)
			if ((line[i] & 0x1FF) < SS_SLOT_COUNT)
				used[line[i] & 0x1FF] = 1;
	}
	{
		uint16_t place = 0;
		for (n = 0; n < 7; place++)
			if (!used[place])
				places[n++] = place;
	}
	for (i = 0; i < 7; i++)
	{
		read_vram(places[i] * 32, kept + i * 32, 32);
		load_from(BYTES(SS_PAUSE_TILES) + i * 32, places[i]);
	}
	for (i = 0; i < 60; i++)
		band[i] = places[6] | 0x800;
	for (i = 0; i < 6; i++)
		band[27 + i] = places[i] | 0x800;
	load_rows(band, 8, 3);
	s.shown[32] = 0xAA;                         /* the sprites' entry 0, which only the band shows */
	s.shown[33] = 0x0A;
	s.colours = 1;
	s.ready = 1;
	sound_hold(1);
	do
	{
		SMS_waitForVBlank();
		read_pad();
	} while (!(s.pressed & PAD_START));
	sound_hold(0);
	wait_sent();
	load_rows(under, 8, 3);
	for (i = 0; i < 7; i++)
		load_from(kept + i * 32, places[i]);
	wait_sent();
	s.new_colours = 1;
}

/* COOL! or NOT ENOUGH RINGS, once its tiles are in VRAM: seen for 35 steps, and 30 more until it is over */
static void show_sign(uint8_t stream)
{
	s.sign = stream;
	s.sign_timer = 65;
	s.loading = 1;
	load_stream(stream, SS_SHARED_TILE);
	OBJECT_SOUND(stream == SSS_COOL ? 0x84 : 0xC4);
}

/* the rings he has, under the counter's own frame: the digits from the last one on, and the tiles of only those that are not as they were */
static void put_counter(void)
{
	uint8_t left = rings, x, i, n = 0;

	if (rings != s.digits_shown)
	{
		s.digits_shown = rings;
		/* (with s.digit_count itself as the count, at the fixed place SS_RAM gives it, SDCC tests left with an or of (hl) that is
		   the count: the loop never ended) */
		do
		{
			i = left % 10;
			left /= 10;
			if (i != s.digits[n])
			{
				s.digits[n] = i;
				step_stream(SSS_DIGIT + i, SS_DIGIT_TILE + n * 2);
			}
			n++;
		} while (left);
		s.digit_count = n;
	}
	x = 80 + s.digit_count * 4;
	for (i = 0; i < s.digit_count; i++, x -= 8)
		put_stream(SSS_DIGIT + s.digits[i], SPRITE(SS_DIGIT_TILE + i * 2), XY(x, 30));
	put_frame(SSF_COUNTER, XY(80, 22));
}

/* ---- the stage */

enum { WAIT_IN, FADE_IN, START_MESSAGE, START_WAIT, SHOW_GOAL, WAIT_GOAL, MAIN, NEXT_GOAL, RING_WAIT, FAIL_SLOW, FAIL_STOP, FAIL_WAIT,
	FAIL_WAIT_2, ENDING, CLEAR_WAIT, CLEAR_MESSAGE, EMERALD_WAIT, GOT_WAIT, GOT_MESSAGE, FADE_OUT, DONE };

/* a step of the stage's script; not 0 at its end */
static uint8_t script(void)
{
	const uint8_t *at;
	uint8_t op;

	if (s.script_wait > 1)
	{
		s.script_wait--;
		return 0;
	}
	at = s.script_at;
	for (;;)
	{
		op = *at++;
		switch (op)
		{
		case 13:                                /* the first goal */
			s.goal = *at++;
			s.script_wait = 1;
			break;
		case 0:
			s.script_wait = *at++;
			break;
		case 1:
			s.way_next = *at++;
			continue;
		case 2:
		case 4:
		case 6:
			add_object(op == 2 ? RING : op == 4 ? BOMB : FLOWER, *at++);
			continue;
		case 3:
		case 5:
		case 7:
			add_object(op == 3 ? RING : op == 5 ? BOMB : FLOWER, *at++);
			s.script_wait = *at++;
			break;
		case 8:
			at = BYTES(*WORDS(at));
			continue;
		case 11:
			s.script_back = at + 2;
			at = BYTES(*WORDS(at));
			continue;
		case 12:
			at = s.script_back;
			continue;
		case 9:
			s.checkpoint = 1;
			s.next_goal = *at++;
			s.script_wait = 0;
			break;
		default:
			return 1;
		}
		s.script_at = at;
		return 0;
	}
}

/* the stage's next state, and its timer */
static void go(uint8_t state, uint8_t timer)
{
	s.state = state;
	s.timer = timer;
}

/* the sprites' tiles that stay for all of the stage; the first message's were in some of their places */
static void load_static(void)
{
	static const struct { uint16_t tile; uint8_t count; } runs[] = { SS_STATIC_RUNS };
	uint8_t i;
	uint16_t number = SS_STATIC_FIRST;
	for (i = 0; i < sizeof runs / sizeof runs[0]; i++)
	{
		load(number, runs[i].tile, runs[i].count);
		number += runs[i].count;
	}
}

/* A step of the stage, by its state: from white, the first message, the goals and the script until it ends, then why it is over (too few rings,
   or the emerald and its message) and to white */
static void stage_step(void)
{
	uint8_t i;

	switch (s.state)
	{
	case WAIT_IN:
		if (!--s.timer)
		{
			sound_song = 0x2C;
			go(FADE_IN, 3);
		}
		return;
	case FADE_IN:
		if (--s.timer)
			return;
		s.timer = 3;
		s.new_colours = 1;
		if (--s.white)
			return;
		message(BYTES(SS_START_MESSAGE), SS_BIG_TILE);
		s.state = START_MESSAGE;
		return;
	case START_MESSAGE:
		if (!s.letter_count)
		{
			load_static();
			go(START_WAIT, 15);
		}
		return;
	case START_WAIT:
		if (--s.timer)
			return;
		s.counter_on = 1;
		s.digits_shown = 0xFF;
		script();
		s.state = SHOW_GOAL;
		return;
	case SHOW_GOAL:
		goal_message();
		s.state = WAIT_GOAL;
		return;
	case WAIT_GOAL:
		if (s.letter_count)
			return;
		s.state = MAIN;
	case MAIN:
		if (script())
		{
			s.way_next = STRAIGHT;
			s.enough = rings >= s.goal;
			go(RING_WAIT, 10);
			return;
		}
		if (!s.checkpoint)
			return;
		s.checkpoint = 0;
		s.enough = rings >= s.goal;
		if (!s.enough)
			goto failed;
		show_sign(SSS_COOL);
		s.state = NEXT_GOAL;
		return;
	case NEXT_GOAL:
		if (s.sign)
			return;
		if (s.next_goal != 0xFF)
		{
			s.goal = s.next_goal;
			goal_message();
			s.state = WAIT_GOAL;
			return;
		}
		goto cleared;
	case RING_WAIT:
		if (--s.timer)
			return;
		if (s.enough)
			goto cleared;
	failed:
		s.flags1 |= 1;
		show_sign(SSS_FEW);
		go(FAIL_SLOW, 1);
		return;
	cleared:
		s.flags1 |= 1;
		s.way_next = STRAIGHT;
		go(CLEAR_WAIT, 30);
		return;
	case FAIL_SLOW:
	case FAIL_STOP:
		if (!--s.timer)
		{
			s.timer = 10;
			s.tube_wait++;
		}
		if (s.state == FAIL_SLOW && s.tube_wait >= 8)
		{
			s.flags1 |= 8;
			go(FAIL_STOP, 10);
		}
		if (s.state == FAIL_STOP && s.tube_wait >= 15)
		{
			s.tube_wait = 0xFF;
			go(FAIL_WAIT, 10);
		}
		return;
	case FAIL_WAIT:
		if (!--s.timer)
		{
			s.flags1 |= 0x10;
			go(FAIL_WAIT_2, 10);
		}
		return;
	case FAIL_WAIT_2:
		if (!--s.timer)
		{
			s.flags2 |= 8;
			go(ENDING, 30);
		}
		return;
	case ENDING:
		if (!--s.timer)
			goto out;
		return;
	case CLEAR_WAIT:
		if (--s.timer)
			return;
		s.flags1 |= 8;
		s.loading = 1;
		load_stream(SSS_CLEAR, SS_BIG_TILE);
		s.clear_on = 1;
		s.clear_x = 208;
		s.clear_timer = 30;
		s.state = CLEAR_MESSAGE;
		return;
	case CLEAR_MESSAGE:
		if (s.clear_on)
			return;
		s.emerald = 1;
		s.shared_frame = 0;
		sound_song = SOUND_FADE;
		go(EMERALD_WAIT, 60);
		return;
	case EMERALD_WAIT:
		if (--s.timer)
			return;
		s.counter_on = 0;
		s.tube_wait = 0xFF;
		s.flags2 |= 4;
		sound_song = 0x2D;
		s.got = 0;
		go(GOT_WAIT, 20);
		return;
	case GOT_WAIT:
		if (s.got == SS_GOT_COUNT)
		{
			if (--s.timer)
				return;
			load_rows(got_cells, GOT_ROW, 2);
			go(GOT_MESSAGE, 60);
			return;
		}
		if (s.timer == 1 || s.tail != s.head)   /* (the last view's tiles) */
			return;
		if (!s.got)
		{
			read_vram(SHOWN_TABLE + ROW(GOT_ROW), (uint8_t *)got_under, 40);
			read_vram(SHOWN_TABLE + ROW(GOT_ROW + 1), (uint8_t *)(got_under + 20), 40);
			memcpy(got_cells, got_under, 80);
			s.got_colours = s.new_colours = 1;
		}
		for (i = 3; i && s.got < SS_GOT_COUNT; i--)
			got_cell();
		s.timer--;
		return;
	case GOT_MESSAGE:
		if (--s.timer)
			return;
		load_rows(got_under, GOT_ROW, 2);
	out:
		sound_song = SOUND_FADE;
		go(FADE_OUT, 3);
		return;
	case FADE_OUT:
		if (--s.timer)
			return;
		s.timer = 3;
		s.new_colours = 1;
		if (++s.white == 15)
			go(DONE, 3);
		return;
	case DONE:
		s.timer--;
		return;
	}
}

/* All that the step shows, for the VBLANK: the sprites, the first ones in front (the messages, the counter, the effects, the objects with
   him among them, the shadows last), the tube and the colours */
static void draw(void)
{
	uint8_t i;

	while (s.ready)                             /* the last step's sprites have to go first */
		__asm__("halt");
	ROM_BANK = SS_DATA_BANK;
	sat_y_to = s.sat_y;
	sat_xt_to = s.sat_xt;
	sprites_left = 63;                          /* (not 64: the end mark would fall on a tile, 3F40h) */
	if (s.loading && s.tail == s.head)
		s.loading = 0;
	if (s.letter_count && !s.loading)
		step_letters();
	if (s.sign && !s.loading)
	{
		if (s.sign_timer > 30)
			put_stream(s.sign, SPRITE(SS_SHARED_TILE), XY(80, 48 + (s.sign_timer & 4 ? s.sign_timer & 3 : 3 - (s.sign_timer & 3))));
		if (!--s.sign_timer)
			s.sign = 0;
	}
	if (s.clear_on && !s.loading)
	{
		if (s.clear_x != 80 || !--s.clear_timer)
			s.clear_x -= 8;
		if ((uint8_t)(s.clear_x + 48) > 24)
			put_stream(SSS_CLEAR, SPRITE(SS_BIG_TILE), XY(s.clear_x, 64));
		else
			s.clear_on = 0;
	}
	if (s.counter_on)
		put_counter();
	effects();
	objects();
	put_under();
	{
		const uint8_t *shade = s.shades;
		for (i = s.shade_count; i; i -= 3, shade += 3)
			put_frame(shade[2], XY(shade[0], shade[1]));
	}
	s.sat_count = 63 - sprites_left;
	*sat_y_to = 0xD0;
	tube_step();
	if (s.new_colours)
		put_colours();
	s.ready = 1;
}

/* the pad and START; pressed: the ones that were not down the last time */
static void read_pad(void)
{
	uint8_t keys = (uint8_t)SMS_getKeysStatus() & 0x3F;
	if (!(ss_start & 0x80))
		keys |= PAD_START;
	s.pressed = keys & ~s.pad;
	s.pad = keys;
}

extern void (*SMS_theFrameInterruptHandler)(void);

/* (special_stage.h) The frame interrupt is the stage's until it ends. A step is a turn of the loop, and is shown for 2 VBLANKs or more */
uint8_t special_stage(uint8_t stage) __banked
{
	void (*const back)(void) = SMS_theFrameInterruptHandler;
	const uint8_t bank = ROM_BANK;

	SMS_waitForVBlank();
	SMS_displayOff();
	SMS_setBGScrollX(0);
	SMS_setBGScrollY(0);
	SMS_useFirstHalfTilesforSprites(0);
	memset(&s, 0, sizeof s);
	memset(big.held, 0xFF, sizeof big.held);
	memset(s.digits, 0xFF, sizeof s.digits);
	s.no_emerald = stage & SPECIAL_NO_EMERALD ? 1 : 0;
	s.stage = stage & 7;
	s.tails = stage & SPECIAL_TAILS;
	rings = 0;
	s.table = 0xFF;
	s.tail = s.head = s.queue;
	s.white = 15;
	s.tube_wait = s.tube_timer = 4;
	s.phase_timer = 3;
	s.angle = 0xC000;
	s.sonic_frame = s.under_frame = 0xFF;
	s.dice = ss_line;
	ROM_BANK = SS_DATA_BANK;
	s.script_at = BYTES(WORDS(SS_STAGES)[s.stage]);
	s.tube_at = BYTES(SS_TUBE_FIRST);
	s.script_wait = 0;
	go(WAIT_IN, 15);
	put_colours();
	GG_loadBGPalette(s.shown);
	GG_loadSpritePalette(s.shown + 32);
	s.sat_y[0] = 0xD0;
	sonic_place();
	next_view();
	SMS_setFrameInterruptHandler(stage_vblank);
	while (s.state != DONE || s.timer)
	{
		read_pad();
		if (s.pressed & PAD_START && s.state >= SHOW_GOAL && s.state <= RING_WAIT)
		{
			OBJECT_SOUND(0x88);
			pause();
		}
		s.ticks_all++;
		if (!--s.phase_timer)
		{
			s.phase_timer = 3;
			s.phase = (s.phase + 1) & 3;
		}
		ROM_BANK = SS_DATA_BANK;
		stage_step();
		sonic();
		draw();
	}
	SMS_setFrameInterruptHandler(back);
	SMS_waitForVBlank();
	SMS_displayOff();
	ss_control = 0xFF;                          /* the name table at 3800h, as SMSlib's */
	ss_control = 0x82;
	ROM_BANK = bank;
	return (s.enough ? SPECIAL_CLEARED : 0) | (s.flower ? SPECIAL_CONTINUE : 0);
}
