/* spa-gg's check of the hand-written functions (src/spa/spa_hand.c, tools/build.py's SPA_HAND): each runs on the PC
   against spa's own (spa-decomp's spa_decompiled.lib) from the same state, and the two states after are compared.

   hand ASSETS DUMPS FUNCTION FRAME... [--fuzz N SEED]       (a FRAME may be FIRST:LAST, every second frame)

   A state is DUMPS/FRAME_main_ram.bin (the work RAM, 4000-6FFF, into spa's variables by ram_image.c) and random
   values of the registers the typed C still keeps (left_ix, left_iy, ...). Each FRAME gives 1 + N cases: the dump's own, then N with the function's inputs changed at random (its
   `fuzz`). spa's runs, its RAM and registers and result are kept, the state is put back, the hand's runs; then all of
   the work RAM, those registers and the result (field by field) must be the same. tools/check_hand.py builds it and runs it.

   Prints a line for each case that differs (the first 8 bytes or registers that do), then a summary. Exit 1 if any
   case differs. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <excpt.h>
#include "program.h"

#define RAM_SIZE 0x3000
#define PLAYER_X (*(uint16_t *)ram_at(0x671Au))    /* the player's place in the dump (his record at 6708) */
#define PLAYER_Y (*(uint16_t *)ram_at(0x671Eu))

/* spa-decomp's ram_image.c: the typed C's variables from the RAM's bytes, and back */
void ngp_ram_image_load(void);
void ngp_ram_image_write(void);

/* the hand's, as src/spa/spa_hand.c defines them (a struct result through an out pointer, as on the Game Gear) */
uint32_t hand_RefreshPalettes(uint8_t c0, uint8_t b0, uint16_t qbc0);
uint16_t hand_GetLevelTileXY(uint16_t level_tile_xy, uint16_t pos_y, uint16_t plane_select, uint32_t header);
uint32_t hand_GetCollValue(uint16_t level_tile_xy, uint16_t pos_y, uint16_t plane_select);
void hand_GetCollDataPtr(struct GetCollDataPtr_Result *result_out, uint16_t point_x, uint16_t point_y_in);
void hand_AddSpriteObject(struct AddSpriteObject_Result *result_out, uint32_t spr_entry_2, uint16_t spr_key,
                          uint16_t spr_frame, uint16_t ix, uint16_t qix, uint16_t pos_y, uint16_t spr_attr_lo,
                          uint16_t spr_attr_hi);
void hand_CopySprites(struct CopySprites_Result *result_out, uint16_t rem_sprite_tiles, uint16_t qbc0, uint16_t palette_lo,
                      uint16_t palette_hi);

void hand_BGCollChk1(struct BGCollChk1_Result *result_out, uint16_t point_x, uint16_t point_y, uint8_t coll_reach_left,
                     uint8_t angle_b0, uint8_t angle_b1);
void hand_BGCollChk2(struct BGCollChk1_Result *result_out, uint16_t point_x, uint16_t point_y, uint8_t coll_reach_left,
                     uint8_t angle_b0, uint8_t angle_b1);
void hand_BGCollChk3(struct BGCollChk3_Result *result_out, uint16_t point_x, uint16_t point_y, uint8_t coll_reach_left,
                     uint8_t angle_b0, uint8_t angle_b1);
void hand_BGCollChk4(struct BGCollChk4_Result *result_out, uint16_t point_x, uint16_t point_y, uint16_t reach_left,
                     uint8_t angle_b0, uint8_t angle_b1, uint32_t tile_coll);

void hand_ChkFloorSens(struct ChkFloorSens_Result *result_out, uint16_t input_sensor_offset, uint16_t sensor_offset);
uint16_t hand_Plr_GroundColl(void);
bool hand_Plr_ProbeGround(uint8_t e0, uint8_t d0, uint8_t qde0);
bool hand_CheckBG1(void);
bool hand_CheckBG2(void);
void hand_SomePlrCollChk(void);
uint16_t hand_PixPos2LvlBlock(uint16_t block, uint16_t pos_x, uint16_t pos_y);
bool hand_IsInObjectRange(void);

void hand_AddSprObjFromIZ(uint16_t spr_frame);
void hand_AddObjectSprA(uint8_t digit);
void hand_AddPlrSprObjXIZ(uint16_t sprite_id);
void hand_ShowHUD_Time(void);
void hand_ShowHUD_Rings(void);
void hand_ShowHUDLifes(void);
void hand_DoSineLookup(struct DoSineLookup_Result *result_out, uint16_t scale, uint32_t passed32);

void hand_GetHitBoxCoords(struct GetHitBoxCoords_Result *result_out, uint16_t hitbox_x, uint16_t qwa0, uint8_t flip_flags,
                          uint32_t box);
void hand_CheckCollision(struct CheckCollision_Result *result_out, uint32_t pos1, uint32_t pos2, RomRef hitbox1,
                         uint32_t hitbox2, uint16_t bottom_left_lo_2_2, uint16_t qbc0, uint32_t passed32);
void hand_as_AddSprFlgPos(struct as_AddSprFlgPos_Result *result_out, uint32_t ani_script, uint32_t script,
                          uint16_t ani_timer, uint16_t qwa0, uint8_t cmd_spr_key);
void hand_as_AddSpriteFlg(struct as_AddSprFlgPos_Result *result_out, uint32_t command_word, uint32_t script,
                          uint16_t cmd_flags, uint16_t qwa0, uint8_t cmd_spr_key);

void hand_DoAnimScript(struct DoAnimScript_Result *result_out, uint8_t cmd_byte, uint16_t qwa0, uint16_t angle_lo,
                       uint16_t qbc0);
void hand_DoSpriteAnimat(struct asJA_CondJump_Result *result_out, uint8_t pos_y, uint16_t pos_x_lo, uint16_t qwa0,
                         uint16_t pos_x_hi, uint16_t qbc0);

/* spa's own, as src/spa/spa_hand.c calls them (the GG's build keeps them under these names) */
uint32_t spa_RefreshPalettes(uint8_t c0, uint8_t b0, uint16_t qbc0) { return RefreshPalettes(c0, b0, qbc0); }
void spa_AddPlrSprObjXIZ(uint16_t sprite_id) { AddPlrSprObjXIZ(sprite_id); }
void spa_ShowHUD_Time(void) { ShowHUD_Time(); }
void spa_ShowHUD_Rings(void) { ShowHUD_Rings(); }

static uint32_t seed = 1;
static uint32_t outs[8];                /* a function's result, field by field, compared too */
static uint32_t args[8];                /* the arguments of a case (random, the fuzz's) */
static int fuzz_round;                  /* 0: the dump's own state (its arguments still random) */

static uint32_t next_random(void)
{
	seed = seed * 1103515245u + 12345u;
	return seed >> 8;
}

/* ---- the functions ---- */

static void run_spa_RefreshPalettes(void) { outs[0] = RefreshPalettes((uint8_t)args[0], (uint8_t)args[1], (uint16_t)args[2]); }
static void run_hand_RefreshPalettes(void)
{
	outs[0] = hand_RefreshPalettes((uint8_t)args[0], (uint8_t)args[1], (uint16_t)args[2]);
}

/* the palettes' refresh asked, some slots' users and fades changed, now and then a global fade */
static void fuzz_RefreshPalettes(void)
{
	NeedPalRefresh = next_random() % 4 ? 1 : 0;
	for (int slot = 0; slot < 0x32; slot++)
	{
		struct PalSlot *p = PALSLOT(PalObj_Sprite_ADDRESS + slot * 8);
		uint32_t r = next_random();
		if (r % 8 == 0)
			p->Users = (uint8_t)(r >> 8) % 3;
		if (r % 16 == 1)
		{
			p->FadeSpeed = (uint8_t)(r >> 12);
			p->FadeCnt = (uint8_t)(r >> 20);
			p->DestID = (uint16_t)((r >> 4) % 64);
		}
	}
	if (next_random() % 16 == 0)
		GblFade_ColR = (uint8_t)next_random();
}

/* a point of the act (the level's size), on plane 1 or 2 */
static void random_point(void)
{
	uint16_t size_x = (uint16_t)(LEVELHDR(curLevelHdrOfs)->SizeX * 32u), size_y = LevelSizeY;
	static uint16_t x, y;                       /* half of them near the last one, as the game's probes are */

	if (next_random() % 2 || !size_x || !size_y)
		x = (uint16_t)(next_random() % (size_x ? size_x : 1)), y = (uint16_t)(next_random() % (size_y ? size_y : 1));
	else
	{
		x = (uint16_t)((x + next_random() % 81u - 40u) % size_x);
		y = (uint16_t)((y + next_random() % 81u - 40u) % size_y);
	}
	args[0] = x;
	args[1] = y;
	if (next_random() % 8 == 0)                 /* now and then past the level's edges (a probe above its top) */
		args[1] = (uint16_t)(size_y + next_random() % 64u - 32u);
	args[2] = next_random() % 2 ? 0x100u : 0u;
	args[3] = next_random();
}

static void run_spa_GetLevelTileXY(void)
{
	outs[0] = GetLevelTileXY((uint16_t)args[0], (uint16_t)args[1], (uint16_t)args[2] | (uint8_t)args[3], curLevelHdrOfs);
}
static void run_hand_GetLevelTileXY(void)
{
	outs[0] = hand_GetLevelTileXY((uint16_t)args[0], (uint16_t)args[1], (uint16_t)args[2] | (uint8_t)args[3],
	                              curLevelHdrOfs);
}
static void run_spa_GetCollValue(void)
{
	outs[0] = GetCollValue((uint16_t)args[0], (uint16_t)args[1], (uint16_t)args[2] | (uint8_t)args[3]);
}
static void run_hand_GetCollValue(void)
{
	outs[0] = hand_GetCollValue((uint16_t)args[0], (uint16_t)args[1], (uint16_t)args[2] | (uint8_t)args[3]);
}

static void colldata_outs(const struct GetCollDataPtr_Result *r)
{
	outs[0] = r->ret, outs[1] = r->point_y_in, outs[2] = r->horiz_map_lo, outs[3] = r->horiz_map_hi;
	outs[4] = r->wall_map_lo, outs[5] = r->wall_map_hi, outs[6] = r->xix, outs[7] = r->tile_coll_in;
}
static void run_spa_GetCollDataPtr(void)
{
	Coll_CurPlane = (uint8_t)(args[2] >> 8);
	struct GetCollDataPtr_Result r = GetCollDataPtr((uint16_t)args[0], (uint16_t)args[1]);
	colldata_outs(&r);
}
static void run_hand_GetCollDataPtr(void)
{
	struct GetCollDataPtr_Result r;
	memset(&r, 0xA5, sizeof(r));
	Coll_CurPlane = (uint8_t)(args[2] >> 8);
	hand_GetCollDataPtr(&r, (uint16_t)args[0], (uint16_t)args[1]);
	colldata_outs(&r);
}

/* a probe: a point (random_point's, half of them by the player), a reach (the game's 4, 8, 10h, the player's, any), the
   angle and tile it comes with; some solid boxes about it, some of them the dump's */
static void fuzz_probe(void)
{
	static const uint8_t reaches[] = { 4, 8, 0x10, 0x10, 0x18, 1 };
	uint32_t r = next_random();

	random_point();
	if (r % 2)
	{
		args[0] = (uint16_t)(PLAYER_X + next_random() % 65u - 32u);
		args[1] = (uint16_t)(PLAYER_Y + next_random() % 65u - 32u);
	}
	args[3] = r % 16 == 2 ? (uint8_t)next_random() : reaches[(r >> 4) % 6u];
	args[4] = next_random();
	args[5] = next_random();
	if (!fuzz_round || r % 4 == 0)
		return;
	PushHbCount = (uint8_t)(next_random() % 5u);
	for (int n = 0; n < PushHbCount; n++)
	{
		struct PushBox *box = &PushHitboxes_rec[n];
		box->Left = (int16_t)(args[0] + next_random() % 65u - 48u);
		box->Right = (int16_t)(box->Left + next_random() % 49u);
		box->Bottom = (int16_t)(args[1] + next_random() % 65u - 48u);
		box->Top = (int16_t)(box->Bottom + next_random() % 49u);
		box->Sides = (uint8_t)next_random();
	}
}
static void run_spa_BGCollChk1(void)
{
	struct BGCollChk1_Result r = BGCollChk1((uint16_t)args[0], (uint16_t)args[1], (uint8_t)args[3], (uint8_t)args[4], (uint8_t)(args[2] >> 8));
	outs[0] = r.ret, outs[1] = r.angle_b0, outs[2] = r.tile_coll;
}
static void run_hand_BGCollChk1(void)
{
	struct BGCollChk1_Result r;
	hand_BGCollChk1(&r, (uint16_t)args[0], (uint16_t)args[1], (uint8_t)args[3], (uint8_t)args[4], (uint8_t)(args[2] >> 8));
	outs[0] = r.ret, outs[1] = r.angle_b0, outs[2] = r.tile_coll;
}
static void run_spa_BGCollChk2(void)
{
	struct BGCollChk1_Result r = BGCollChk2((uint16_t)args[0], (uint16_t)args[1], (uint8_t)args[3], (uint8_t)args[4], (uint8_t)(args[2] >> 8));
	outs[0] = r.ret, outs[1] = r.angle_b0, outs[2] = r.tile_coll;
}
static void run_hand_BGCollChk2(void)
{
	struct BGCollChk1_Result r;
	hand_BGCollChk2(&r, (uint16_t)args[0], (uint16_t)args[1], (uint8_t)args[3], (uint8_t)args[4], (uint8_t)(args[2] >> 8));
	outs[0] = r.ret, outs[1] = r.angle_b0, outs[2] = r.tile_coll;
}
static void run_spa_BGCollChk3(void)
{
	struct BGCollChk3_Result r = BGCollChk3((uint16_t)args[0], (uint16_t)args[1], (uint8_t)args[3], (uint8_t)args[4], (uint8_t)(args[2] >> 8));
	outs[0] = r.ret, outs[1] = r.angle_b0, outs[2] = r.tile_coll;
}
static void run_hand_BGCollChk3(void)
{
	struct BGCollChk3_Result r;
	hand_BGCollChk3(&r, (uint16_t)args[0], (uint16_t)args[1], (uint8_t)args[3], (uint8_t)args[4], (uint8_t)(args[2] >> 8));
	outs[0] = r.ret, outs[1] = r.angle_b0, outs[2] = r.tile_coll;
}
static void run_spa_BGCollChk4(void)
{
	struct BGCollChk4_Result r = BGCollChk4((uint16_t)args[0], (uint16_t)args[1], (uint16_t)args[3], (uint8_t)args[4], (uint8_t)(args[2] >> 8), args[5]);
	outs[0] = r.ret, outs[1] = r.angle_b0, outs[2] = r.tile_coll, outs[3] = r.angle_b1;
}
static void run_hand_BGCollChk4(void)
{
	struct BGCollChk4_Result r;
	hand_BGCollChk4(&r, (uint16_t)args[0], (uint16_t)args[1], (uint16_t)args[3], (uint8_t)args[4], (uint8_t)(args[2] >> 8), args[5]);
	outs[0] = r.ret, outs[1] = r.angle_b0, outs[2] = r.tile_coll, outs[3] = r.angle_b1;
}

/* the player about his place in the dump (on the ground, in it, over it), at any angle and speed, facing either way, on
   either plane, standing or rolled; solid boxes about him (fuzz_probe's) */
static void fuzz_player(void)
{
	struct Object *player = PLAYER_OBJECT;
	uint32_t r = next_random();

	args[0] = PLAYER_X, args[1] = PLAYER_Y;
	fuzz_probe();
	self = PLAYER_OBJECT;
	args[3] = next_random(), args[4] = next_random(), args[5] = next_random();
	if (!fuzz_round)
		return;
	player->PosX = (int16_t)(player->PosX + next_random() % 65u - 32u);
	player->PosY = (int16_t)(player->PosY + next_random() % 33u - 16u);
	if (r % 8 == 0)                             /* anywhere in the act */
	{
		random_point();
		player->PosX = (int16_t)args[0], player->PosY = (int16_t)args[1];
	}
	if (r % 3)
		player->Angle = (uint8_t)next_random();
	player->Plr.GndSpeed = (int16_t)(next_random() % 0x1E01u - 0xF00u);
	player->SpeedX = (int16_t)(next_random() % 0x1E01u - 0xF00u);
	player->SpeedY = (int16_t)(next_random() % 0x1E01u - 0xF00u);
	player->SprFlags ^= (uint8_t)(next_random() & 0x80u);
	player->CollPlane = (uint8_t)(next_random() % 2u);
	if (r & 0x100u)
		player->RadiusY = r & 0x200u ? 0x0D : 0x0A;
	CollRadiusX = player->RadiusX, CollRadiusY = player->RadiusY;
	for (int n = 0; n < PushHbCount; n++)       /* the boxes by him, wherever he is now */
	{
		struct PushBox *box = &PushHitboxes_rec[n];
		box->Left = (int16_t)(player->PosX + next_random() % 65u - 48u);
		box->Right = (int16_t)(box->Left + next_random() % 49u);
		box->Bottom = (int16_t)(player->PosY + next_random() % 65u - 48u);
		box->Top = (int16_t)(box->Bottom + next_random() % 49u);
	}
}

static void run_spa_ChkFloorSens(void)
{
	struct ChkFloorSens_Result r = ChkFloorSens((uint16_t)args[3], (uint16_t)args[4]);
	outs[0] = r.ret, outs[1] = r.xde0;
}
static void run_hand_ChkFloorSens(void)
{
	struct ChkFloorSens_Result r;
	hand_ChkFloorSens(&r, (uint16_t)args[3], (uint16_t)args[4]);
	outs[0] = r.ret, outs[1] = r.xde0;
}
static void fuzz_floor_sens(void)
{
	fuzz_player();
	args[3] = args[3] % 4 ? 9u : (uint8_t)args[3] % 0x20u + 1u;
}
static void run_spa_Plr_GroundColl(void) { outs[0] = Plr_GroundColl(); }
static void run_hand_Plr_GroundColl(void) { outs[0] = hand_Plr_GroundColl(); }
static void run_spa_Plr_ProbeGround(void) { outs[0] = Plr_ProbeGround((uint8_t)args[3], (uint8_t)args[4], (uint8_t)args[5]); }
static void run_hand_Plr_ProbeGround(void)
{
	outs[0] = hand_Plr_ProbeGround((uint8_t)args[3], (uint8_t)args[4], (uint8_t)args[5]);
}
static void run_spa_CheckBG1(void) { outs[0] = CheckBG1(); }
static void run_hand_CheckBG1(void) { outs[0] = hand_CheckBG1(); }
static void run_spa_CheckBG2(void) { outs[0] = CheckBG2(); }
static void run_hand_CheckBG2(void) { outs[0] = hand_CheckBG2(); }

/* plane 1's map (9000-97FF): rings (tiles 1 to 4), nothing and other tiles, the same for both sides (args[6]'s) */
static void ring_map(void)
{
	uint32_t kept = seed;
	seed = args[6];
	for (uint32_t cell = 0x9000u; cell < 0x9800u; cell += 2u)
		video_map_put(cell, next_random() % 4u ? next_random() % 7u : next_random() & 0xFFFFu);
	seed = kept;
}
static uint32_t ring_map_sum(void)
{
	uint32_t sum = 0;
	for (uint32_t cell = 0x9000u; cell < 0x9800u; cell += 2u)
		sum = sum * 31u + video_map_get(cell);
	return sum;
}
static void fuzz_rings(void)
{
	fuzz_player();
	args[6] = next_random();
}
static void run_spa_SomePlrCollChk(void) { ring_map(); SomePlrCollChk(); outs[0] = ring_map_sum(); }
static void run_hand_SomePlrCollChk(void) { ring_map(); hand_SomePlrCollChk(); outs[0] = ring_map_sum(); }

static void fuzz_place(void)
{
	args[0] = next_random(), args[1] = next_random(), args[2] = next_random();
	self = PLAYER_OBJECT;
	if (!fuzz_round)
		return;
	self->PosX = (int16_t)(fuzz_round % 8 ? Plane2_PosX + next_random() % 0x401u - 0x200u : next_random());
	self->PosY = (int16_t)(fuzz_round % 8 ? Plane2_PosY + next_random() % 0x401u - 0x200u : next_random());
}
static void run_spa_PixPos2LvlBlock(void)
{
	outs[0] = PixPos2LvlBlock((uint16_t)args[0], (uint16_t)args[1], (uint16_t)args[2]);
}
static void run_hand_PixPos2LvlBlock(void)
{
	outs[0] = hand_PixPos2LvlBlock((uint16_t)args[0], (uint16_t)args[1], (uint16_t)args[2]);
}
static void run_spa_IsInObjectRange(void) { outs[0] = IsInObjectRange(); }
static void run_hand_IsInObjectRange(void) { outs[0] = hand_IsInObjectRange(); }

/* an object (the player's record) as the HUD's, its sprites shown or not, about the screen; the lists' room any */
static void fuzz_sprite(void)
{
	struct Object *object = PLAYER_OBJECT;

	self = object;
	args[0] = next_random(), args[1] = next_random(), args[2] = next_random();
	object->ShowHUD.NumSprites = args[2] & 1u ? ROM_REF(HexNumSprites) : ROM_REF(HUDNumbers);
	if (!fuzz_round)
		return;
	object->PosX = (int16_t)(next_random() % 0x180u - 0x60u);
	object->PosY = (int16_t)(next_random() % 0x180u - 0x60u);
	object->SprKey = (uint16_t)next_random();
	object->SprPal = (uint8_t)next_random();
	object->SprFlags = (uint8_t)(args[2] & 6u ? 0x18u | (next_random() & 0xC0u) : next_random());
	object->PalSlot[0] = (uint8_t)next_random(), object->PalSlot[1] = (uint8_t)next_random();
	object->AtkBox = args[2] & 8u ? ROM_REF(Spr_000A_02D2) : ROM_REF(Spr_002B_03D0);
	object->ShowHUD.FlashPal = (uint8_t)next_random();
	GlobalTimerLo = (uint8_t)next_random();
	LevelTime = (uint16_t)(next_random() % 18100u);
	RingCounter = (uint16_t)(args[2] & 0x10u ? next_random() % 1010u : next_random() % 4u * 33u);
	LifeCounter = (uint8_t)next_random();
	if (args[2] & 0x20u)
		LifeCounter = LifeCounter % 12u;
	GameMode = (uint8_t)(next_random() % 4u);
	curPlayerChr = (uint8_t)(next_random() % 2u * 4u);
	if (args[2] & 0xC0u)
		return;
	RemSpriteObjs = (uint8_t)(next_random() % 4u);
}
static void fuzz_player_sprite(void)
{
	fuzz_sprite();
	args[0] = args[0] % 0x85u | (args[1] & 0xC000u);
}
static void fuzz_sine(void)
{
	args[0] = next_random() % 4u ? 0x100u : next_random(), args[1] = next_random();
}
static void run_spa_AddSprObjFromIZ(void) { AddSprObjFromIZ((uint16_t)args[0]); }
static void run_hand_AddSprObjFromIZ(void) { hand_AddSprObjFromIZ((uint16_t)args[0]); }
static void run_spa_AddObjectSprA(void) { AddObjectSprA((uint8_t)args[0] % 0x11u); }
static void run_hand_AddObjectSprA(void) { hand_AddObjectSprA((uint8_t)args[0] % 0x11u); }
static void run_spa_AddPlrSprObjXIZ(void) { AddPlrSprObjXIZ((uint16_t)args[0]); }
static void run_hand_AddPlrSprObjXIZ(void) { hand_AddPlrSprObjXIZ((uint16_t)args[0]); }
static void run_spa_ShowHUD_Time(void) { ShowHUD_Time(); }
static void run_hand_ShowHUD_Time(void) { hand_ShowHUD_Time(); }
static void run_spa_ShowHUD_Rings(void) { ShowHUD_Rings(); }
static void run_hand_ShowHUD_Rings(void) { hand_ShowHUD_Rings(); }
static void run_spa_ShowHUDLifes(void) { ShowHUDLifes(); }
static void run_hand_ShowHUDLifes(void) { hand_ShowHUDLifes(); }
static void run_spa_DoSineLookup(void)
{
	struct DoSineLookup_Result r = DoSineLookup((uint16_t)args[0], args[1]);
	outs[0] = r.ret, outs[1] = r.xwa0;
}
static void run_hand_DoSineLookup(void)
{
	struct DoSineLookup_Result r;
	hand_DoSineLookup(&r, (uint16_t)args[0], args[1]);
	outs[0] = r.ret, outs[1] = r.xwa0;
}

/* a list of 1 to 4 boxes: a box of spa's (8080h after it), and the ROM's bytes before it taken as boxes too */
static uint32_t box_list(void)
{
	static const uint32_t boxes[] = { ROM_REF(Plr_StandBox), ROM_REF(Plr_RollBox), ROM_REF(Plr_SpdashBox),
	                                  ROM_REF(Plr_CrouchBox), ROM_REF(Boss1_BodyBox), ROM_REF(Boss2_AtkBox),
	                                  ROM_REF(Obj61_Box1), ROM_REF(Obj61_Box2), ROM_REF(b7_BodyBox) };
	uint32_t r = next_random();
	return boxes[r % (sizeof(boxes) / sizeof(boxes[0]))] - (r >> 8) % 4u * 4u;
}
static void fuzz_boxes(void)
{
	uint32_t near_x = next_random() % 0x2000u, near_y = next_random() % 0x800u;
	args[0] = (near_x + next_random() % 65u) << 16 | (near_y + next_random() % 65u);
	args[1] = (near_x + next_random() % 65u) << 16 | (near_y + next_random() % 65u);
	if (next_random() % 8u == 0u)
		args[0] = next_random(), args[1] = next_random();
	args[2] = next_random() % 32u ? box_list() : 0u, args[3] = next_random() % 32u ? box_list() : 0u;
	args[4] = next_random(), args[5] = next_random(), args[6] = next_random();
}
static void run_spa_GetHitBoxCoords(void)
{
	struct GetHitBoxCoords_Result r = GetHitBoxCoords((uint16_t)args[0], (uint16_t)args[1], (uint8_t)args[4], args[2]);
	outs[0] = r.ret, outs[1] = r.bottom_left_lo, outs[2] = r.bottom_left_hi;
}
static void run_hand_GetHitBoxCoords(void)
{
	struct GetHitBoxCoords_Result r;
	hand_GetHitBoxCoords(&r, (uint16_t)args[0], (uint16_t)args[1], (uint8_t)args[4], args[2]);
	outs[0] = r.ret, outs[1] = r.bottom_left_lo, outs[2] = r.bottom_left_hi;
}
static void run_spa_CheckCollision(void)
{
	struct CheckCollision_Result r = CheckCollision(args[0], args[1], args[2], args[3], (uint16_t)args[4],
	                                                (uint16_t)args[5], args[6]);
	outs[0] = r.ret, outs[1] = r.bc0, outs[2] = r.qbc0, outs[3] = r.xde0;
}
static void run_hand_CheckCollision(void)
{
	struct CheckCollision_Result r;
	hand_CheckCollision(&r, args[0], args[1], args[2], args[3], (uint16_t)args[4], (uint16_t)args[5], args[6]);
	outs[0] = r.ret, outs[1] = r.bc0, outs[2] = r.qbc0, outs[3] = r.xde0;
}
/* fuzz_sprite's object, and a command read anywhere in the ROM's animations */
static void fuzz_show(void)
{
	fuzz_sprite();
	args[3] = 0x398000u + next_random() % 0x40000u;
	args[4] = next_random(), args[5] = next_random();
	AniWaiting = (uint8_t)(next_random() % 8u == 0u);
}
/* whether the 6 bytes are the ROM's: spa's data on the PC are its tables apart, and what is past the end of one is not
   the ROM's next (no command of a script is there) */
static bool show_whole(void)
{
	uint8_t bytes[6];
	for (int n = 0; n < 6; n++)
		bytes[n] = (uint8_t)ref_read8(args[3] + n);
	return !memcmp(bytes, ANISHOW(args[3]), 6);
}
static void run_spa_as_AddSprFlgPos(void)
{
	if (!show_whole())
		return;
	struct as_AddSprFlgPos_Result r = as_AddSprFlgPos(args[0], args[3], (uint16_t)args[1], (uint16_t)args[4], (uint8_t)args[5]);
	outs[0] = r.ret, outs[1] = r.wa0, outs[2] = r.qwa0, outs[3] = r.xde0;
}
static void run_hand_as_AddSprFlgPos(void)
{
	struct as_AddSprFlgPos_Result r;
	if (!show_whole())
		return;
	hand_as_AddSprFlgPos(&r, args[0], args[3], (uint16_t)args[1], (uint16_t)args[4], (uint8_t)args[5]);
	outs[0] = r.ret, outs[1] = r.wa0, outs[2] = r.qwa0, outs[3] = r.xde0;
}
static void run_spa_as_AddSpriteFlg(void)
{
	if (!show_whole())
		return;
	struct as_AddSprFlgPos_Result r = as_AddSpriteFlg(args[0], args[3], (uint16_t)args[1], (uint16_t)args[4], (uint8_t)args[5]);
	outs[0] = r.ret, outs[1] = r.wa0, outs[2] = r.qwa0, outs[3] = r.xde0;
}
static void run_hand_as_AddSpriteFlg(void)
{
	struct as_AddSprFlgPos_Result r;
	if (!show_whole())
		return;
	hand_as_AddSpriteFlg(&r, args[0], args[3], (uint16_t)args[1], (uint16_t)args[4], (uint8_t)args[5]);
	outs[0] = r.ret, outs[1] = r.wa0, outs[2] = r.qwa0, outs[3] = r.xde0;
}

/* the animations: self one of the dump's objects with a script (else the player's), now and then at a place and with
   flags of fuzz_sprite's; its time and speed any; its script the object's, or one of the ROM's starting at a command
   found there (scripts[], those the dumps' objects have been at) with the fields the commands test changed */
#define SCRIPTS 4096
static uint32_t scripts[SCRIPTS];
static int script_count;
/* whether an animation's command is there (spa's data on the PC are its tables apart: elsewhere there is nothing) */
static bool script_there(uint32_t script)
{
	bool there = false;

	if (script < 0x200000u || script >= 0x3F0000u)
		return false;
	__try
	{
		there = DATA8(script) >= 1u && DATA8(script) <= 0xEu;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
	}
	return there;
}
/* whether what an object has as its script is one: from it, commands that come to one that waits (a record with
   something else there may name a loop with no wait, which spa's own never leaves) */
static bool script_runs(uint32_t script)
{
	static const uint8_t sizes[16] = { 0, 4, 0, 2, 6, 3, 4, 6, 0, 0, 0, 3, 4, 4, 4, 0 };
	bool waits = false;

	for (int n = 0; n < 200; n++)
	{
		if (!script_there(script))
			return waits;
		uint8_t command = DATA8(script), arg = DATA8(script + 1u);
		if (command == 1u || command == 3u)
		{
			if (arg >= 0x80u)
				return false;
			waits = true;
			if (arg == 0u)
				return true;
		}
		if (command == 2u)
		{
			if (waits)
				return true;
			script = DATA32(script + 1u) & 0xFFFFFFu;
		}
		else if (sizes[command] == 0u)
			return true;
		else
			script += sizes[command];
	}
	return false;
}
static void script_seen(uint32_t script)
{
	for (int n = 0; n < script_count; n++)
		if (scripts[n] == script)
			return;
	if (script_count < SCRIPTS)
		scripts[script_count++] = script;
}
static void fuzz_anim(void)
{
	struct Object *found[30];
	int count = 0, n;

	args[0] = next_random(), args[1] = next_random(), args[2] = next_random(), args[3] = next_random();
	args[4] = next_random();
	for (n = 0; n < 30; n++)
	{
		struct Object *object = OBJECT(0x4066u + 0x4Cu * n);
		if (object->State && script_there(object->AniScript) && script_runs(object->AniScript))
			found[count++] = object;
	}
	self = count ? found[next_random() % count] : PLAYER_OBJECT;
	if (count)
		script_seen(self->AniScript);
	if (!fuzz_round)
		return;
	if (args[4] & 1u)
	{
		self->PosX = (int16_t)(PlrPlane2PosX + next_random() % 0x180u - 0x60u);
		self->PosY = (int16_t)(PlrPlane2PosY + 0x97u - next_random() % 0x180u + 0x60u);
		self->SprFlags = (uint8_t)(args[4] & 6u ? 0x18u | (next_random() & 0xC0u) : next_random());
		self->SprKey = (uint16_t)next_random();
	}
	self->AniTimer = (uint16_t)(args[4] & 0x18u ? next_random() % 0x1000u : next_random());
	self->AniSpeed = (uint16_t)(args[4] & 0x20u ? next_random() % 0x800u : self->AniSpeed);
	if (script_count && args[4] & 0xC0u)
		self->AniScript = scripts[next_random() % script_count];
	if (args[4] & 0x100u)
		RemSpriteObjs = (uint8_t)(next_random() % 3u);
}
static void run_spa_DoAnimScript(void)
{
	struct DoAnimScript_Result r = DoAnimScript((uint8_t)args[0], (uint16_t)args[1], (uint16_t)args[2], (uint16_t)args[3]);
	outs[0] = r.ret, outs[1] = r.wa0, outs[2] = r.qwa0, outs[3] = r.bc0, outs[4] = r.qbc0, outs[5] = r.hl0, outs[6] = r.qhl0;
}
static void run_hand_DoAnimScript(void)
{
	struct DoAnimScript_Result r;
	hand_DoAnimScript(&r, (uint8_t)args[0], (uint16_t)args[1], (uint16_t)args[2], (uint16_t)args[3]);
	outs[0] = r.ret, outs[1] = r.wa0, outs[2] = r.qwa0, outs[3] = r.bc0, outs[4] = r.qbc0, outs[5] = r.hl0, outs[6] = r.qhl0;
}
static void run_spa_DoSpriteAnimat(void)
{
	struct asJA_CondJump_Result r = DoSpriteAnimat((uint8_t)args[0], (uint16_t)args[1], (uint16_t)args[2],
	                                               (uint16_t)args[3], (uint16_t)args[4]);
	outs[0] = r.ret, outs[1] = r.wa0, outs[2] = r.qwa0, outs[3] = r.bc0, outs[4] = r.qbc0, outs[5] = r.jump_table_lo;
	outs[6] = r.jump_table_hi;
}
static void run_hand_DoSpriteAnimat(void)
{
	struct asJA_CondJump_Result r;
	hand_DoSpriteAnimat(&r, (uint8_t)args[0], (uint16_t)args[1], (uint16_t)args[2], (uint16_t)args[3],
	                    (uint16_t)args[4]);
	outs[0] = r.ret, outs[1] = r.wa0, outs[2] = r.qwa0, outs[3] = r.bc0, outs[4] = r.qbc0, outs[5] = r.jump_table_lo;
	outs[6] = r.jump_table_hi;
}

static void run_spa_CopySprites(void)
{
	struct CopySprites_Result r = CopySprites((uint16_t)args[0], (uint16_t)args[1], (uint16_t)args[2], (uint16_t)args[3]);
	outs[0] = r.ret, outs[1] = r.xhl0_in;
}
static void run_hand_CopySprites(void)
{
	struct CopySprites_Result r;
	hand_CopySprites(&r, (uint16_t)args[0], (uint16_t)args[1], (uint16_t)args[2], (uint16_t)args[3]);
	outs[0] = r.ret, outs[1] = r.xhl0_in;
}

/* the sprite objects moved (some near the screen's edges), mirrored, given another object's layout; the camera's
   shake */
static void fuzz_CopySprites(void)
{
	uint16_t layouts[30];
	int n;

	args[0] = next_random(), args[1] = next_random(), args[2] = next_random(), args[3] = next_random();
	if (!fuzz_round)
		return;
	for (n = 0; n < 30; n++)
		layouts[n] = SPRENTRY(SPRENTRY_ADDRESS(n))->Layout;
	for (n = 0; n < 30; n++)
	{
		struct SprEntry *entry = SPRENTRY(SPRENTRY_ADDRESS(n));
		uint32_t r = next_random();
		if (r % 4 == 0)
			entry->PosX = (int16_t)(entry->PosX + (int16_t)(next_random() % 241u) - 120);
		if (r % 4 == 1)
			entry->PosY = (int16_t)(entry->PosY + (int16_t)(next_random() % 241u) - 120);
		if (r % 8 == 2)
			entry->SprFlags ^= (uint8_t)(next_random() & 0xC0u);
		if (r % 16 == 3 && layouts[next_random() % 30])
			entry->Layout = layouts[next_random() % 30];
		if (r % 32 == 4)
			entry->PosX = (int16_t)(next_random() % 16u) - 8 + (next_random() % 2 ? 0 : 0xA0);
	}
	if (next_random() % 4 == 0)
		CamShakeOfsY = (uint8_t)(next_random() % 9u - 4u);
}

/* AddSpriteObject: a key (half of them one the list has), a frame, the attributes and a place (near the screen
   and off it); now and then no objects left */
static void fuzz_AddSpriteObject(void)
{
	uint32_t r = next_random();

	args[0] = next_random() << 8 ^ next_random();               /* spr_entry_2 */
	args[1] = next_random();                                     /* spr_key */
	if (r % 2)
	{
		uint16_t entry = SprObjRAM, steps = (uint16_t)(next_random() % 8u);
		while (steps-- && entry != 0xFFFFu && SPRENTRY(entry)->Next != 0xFFFFu)
			entry = SPRENTRY(entry)->Next;
		if (entry != 0xFFFFu)
			args[1] = SPRENTRY(entry)->SortKey;
	}
	args[2] = next_random();                                     /* spr_frame */
	args[3] = (uint16_t)(next_random() % 0x200u - 0x80u);        /* ix */
	args[4] = next_random();                                     /* qix */
	args[5] = (uint16_t)(next_random() % 0x200u - 0x80u);        /* pos_y */
	args[6] = next_random();                                     /* spr_attr_lo */
	args[7] = next_random();                                     /* spr_attr_hi */
	if (r % 8 == 0)
		RemSpriteObjs = 0;
	else if (r % 8 == 1)
		RemSpriteObjs = (uint8_t)(1 + r % 3);
}
static void run_spa_AddSpriteObject(void)
{
	struct AddSpriteObject_Result r = AddSpriteObject(args[0], (uint16_t)args[1], (uint16_t)args[2], (uint16_t)args[3],
	                                                  (uint16_t)args[4], (uint16_t)args[5], (uint16_t)args[6],
	                                                  (uint16_t)args[7]);
	outs[0] = r.ret, outs[1] = r.spr_attr_lo, outs[2] = r.spr_attr_hi;
}
static void run_hand_AddSpriteObject(void)
{
	struct AddSpriteObject_Result r;
	hand_AddSpriteObject(&r, args[0], (uint16_t)args[1], (uint16_t)args[2], (uint16_t)args[3], (uint16_t)args[4],
	                     (uint16_t)args[5], (uint16_t)args[6], (uint16_t)args[7]);
	outs[0] = r.ret, outs[1] = r.spr_attr_lo, outs[2] = r.spr_attr_hi;
}

/* RefreshPalettes' arguments, then its state's fuzz */
static void fuzz_palettes(void)
{
	args[0] = next_random(), args[1] = next_random(), args[2] = next_random();
	if (fuzz_round)
		fuzz_RefreshPalettes();
}

typedef struct
{
	const char *name;
	void (*spa)(void);
	void (*hand)(void);
	void (*fuzz)(void);
} hand_function;

static const hand_function functions[] = {
	{ "RefreshPalettes", run_spa_RefreshPalettes, run_hand_RefreshPalettes, fuzz_palettes },
	{ "GetLevelTileXY", run_spa_GetLevelTileXY, run_hand_GetLevelTileXY, random_point },
	{ "GetCollValue", run_spa_GetCollValue, run_hand_GetCollValue, random_point },
	{ "GetCollDataPtr", run_spa_GetCollDataPtr, run_hand_GetCollDataPtr, random_point },
	{ "BGCollChk1", run_spa_BGCollChk1, run_hand_BGCollChk1, fuzz_probe },
	{ "BGCollChk2", run_spa_BGCollChk2, run_hand_BGCollChk2, fuzz_probe },
	{ "BGCollChk3", run_spa_BGCollChk3, run_hand_BGCollChk3, fuzz_probe },
	{ "BGCollChk4", run_spa_BGCollChk4, run_hand_BGCollChk4, fuzz_probe },
	{ "ChkFloorSens", run_spa_ChkFloorSens, run_hand_ChkFloorSens, fuzz_floor_sens },
	{ "Plr_GroundColl", run_spa_Plr_GroundColl, run_hand_Plr_GroundColl, fuzz_player },
	{ "Plr_ProbeGround", run_spa_Plr_ProbeGround, run_hand_Plr_ProbeGround, fuzz_player },
	{ "CheckBG1", run_spa_CheckBG1, run_hand_CheckBG1, fuzz_player },
	{ "CheckBG2", run_spa_CheckBG2, run_hand_CheckBG2, fuzz_player },
	{ "SomePlrCollChk", run_spa_SomePlrCollChk, run_hand_SomePlrCollChk, fuzz_rings },
	{ "PixPos2LvlBlock", run_spa_PixPos2LvlBlock, run_hand_PixPos2LvlBlock, fuzz_place },
	{ "IsInObjectRange", run_spa_IsInObjectRange, run_hand_IsInObjectRange, fuzz_place },
	{ "AddSprObjFromIZ", run_spa_AddSprObjFromIZ, run_hand_AddSprObjFromIZ, fuzz_sprite },
	{ "AddObjectSprA", run_spa_AddObjectSprA, run_hand_AddObjectSprA, fuzz_sprite },
	{ "AddPlrSprObjXIZ", run_spa_AddPlrSprObjXIZ, run_hand_AddPlrSprObjXIZ, fuzz_player_sprite },
	{ "ShowHUD_Time", run_spa_ShowHUD_Time, run_hand_ShowHUD_Time, fuzz_sprite },
	{ "ShowHUD_Rings", run_spa_ShowHUD_Rings, run_hand_ShowHUD_Rings, fuzz_sprite },
	{ "ShowHUDLifes", run_spa_ShowHUDLifes, run_hand_ShowHUDLifes, fuzz_sprite },
	{ "DoSineLookup", run_spa_DoSineLookup, run_hand_DoSineLookup, fuzz_sine },
	{ "GetHitBoxCoords", run_spa_GetHitBoxCoords, run_hand_GetHitBoxCoords, fuzz_boxes },
	{ "CheckCollision", run_spa_CheckCollision, run_hand_CheckCollision, fuzz_boxes },
	{ "as_AddSprFlgPos", run_spa_as_AddSprFlgPos, run_hand_as_AddSprFlgPos, fuzz_show },
	{ "as_AddSpriteFlg", run_spa_as_AddSpriteFlg, run_hand_as_AddSpriteFlg, fuzz_show },
	{ "DoAnimScript", run_spa_DoAnimScript, run_hand_DoAnimScript, fuzz_anim },
	{ "DoSpriteAnimat", run_spa_DoSpriteAnimat, run_hand_DoSpriteAnimat, fuzz_anim },
	{ "CopySprites", run_spa_CopySprites, run_hand_CopySprites, fuzz_CopySprites },
	{ "AddSpriteObject", run_spa_AddSpriteObject, run_hand_AddSpriteObject, fuzz_AddSpriteObject },
};

/* ---- the check ---- */

static int read_dump(const char *dumps, int frame, uint8_t *ram)
{
	char path[1024];
	snprintf(path, sizeof(path), "%s/%d_main_ram.bin", dumps, frame);
	FILE *file = fopen(path, "rb");
	if (!file)
		return 0;
	size_t got = fread(ram, 1, RAM_SIZE, file);
	fclose(file);
	return got == RAM_SIZE;
}

typedef struct
{
	uint8_t ram[RAM_SIZE];
	uint32_t regs[5];
	uint32_t outs[8];
} state;

/* the registers the typed C still keeps (program.h's), what a function may leave in them */
static const char *reg_names[5] = { "sr_rest", "f_alt_rest", "memory_sp", "left_ix", "left_iy" };

static void take(state *s)
{
	ngp_ram_image_write();                  /* the typed C's variables to the RAM's bytes */
	memcpy(s->ram, ram_at(0x4000), RAM_SIZE);
	s->regs[0] = sr_rest; s->regs[1] = f_alt_rest; s->regs[2] = memory_sp; s->regs[3] = left_ix; s->regs[4] = left_iy;
	memcpy(s->outs, outs, sizeof(outs));
}

/* a side run, its state taken; 0 if it stopped (an access violation: the PC's data holds no byte at an address a
   point past the level's edge reads, where the Game Gear reads what is there) */
static int guarded(void (*run)(void), state *after)
{
	memset(outs, 0, sizeof(outs));
	__try
	{
		run();
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return 0;
	}
	take(after);
	return 1;
}

static void put(const state *s)
{
	memcpy(ram_at(0x4000), s->ram, RAM_SIZE);
	ngp_ram_image_load();                   /* and the bytes to the variables */
	sr_rest = s->regs[0]; f_alt_rest = s->regs[1]; memory_sp = s->regs[2]; left_ix = s->regs[3]; left_iy = s->regs[4];
}

/* the differences of spa's state and the hand's, the first 8 printed; 1 if any */
static int differ(int frame, int number, const state *spa, const state *hand)
{
	int shown = 0, any = 0;

	for (int i = 0; i < 8; i++)
		if (spa->outs[i] != hand->outs[i])
		{
			if (shown++ < 8)
				printf("frame %d case %d: result %d hand=%08X spa=%08X\n", frame, number, i, hand->outs[i], spa->outs[i]);
			any = 1;
		}
	for (int i = 0; i < 5; i++)
		if (spa->regs[i] != hand->regs[i])
		{
			if (shown++ < 8)
				printf("frame %d case %d: %s hand=%08X spa=%08X\n", frame, number, reg_names[i], hand->regs[i],
				       spa->regs[i]);
			any = 1;
		}
	for (int i = 0; i < RAM_SIZE; i++)
		if (spa->ram[i] != hand->ram[i])
		{
			if (shown++ < 8)
				printf("frame %d case %d: %04X hand=%02X spa=%02X\n", frame, number, 0x4000 + i, hand->ram[i], spa->ram[i]);
			any = 1;
		}
	return any;
}

int main(int argc, char **argv)
{
	static int frames[16384];
	static state before, after_spa, after_hand;
	static uint8_t ram[RAM_SIZE];
	int fuzz = 0, frame_count = 0, cases = 0, differing = 0, skipped = 0;
	const hand_function *function = NULL;

	if (argc < 5)
	{
		fprintf(stderr, "usage: hand ASSETS DUMPS FUNCTION FRAME... [--fuzz N SEED]\n");
		return 2;
	}
	for (size_t i = 0; i < sizeof(functions) / sizeof(functions[0]); i++)
		if (!strcmp(functions[i].name, argv[3]))
			function = &functions[i];
	if (!function)
	{
		fprintf(stderr, "hand: no hand function %s\n", argv[3]);
		return 2;
	}
	for (int i = 4; i < argc; i++)
	{
		if (!strcmp(argv[i], "--fuzz") && i + 2 < argc)
		{
			fuzz = atoi(argv[i + 1]);
			seed = (uint32_t)strtoul(argv[i + 2], NULL, 0);
			i += 2;
		}
		else if (strchr(argv[i], ':'))
		{
			int first = atoi(argv[i]), last = atoi(strchr(argv[i], ':') + 1);
			for (int frame = first; frame <= last && frame_count < 16384; frame += 2)
				frames[frame_count++] = frame;
		}
		else if (frame_count < 16384)
			frames[frame_count++] = atoi(argv[i]);
	}
	setvbuf(stdout, NULL, _IONBF, 0);
	const char *problem = ngp_game_load_data(argv[1]);
	if (problem)
	{
		fprintf(stderr, "hand: %s\n", problem);
		return 2;
	}
	memset(&ngp_board.hooks, 0, sizeof(ngp_board.hooks));
	ngp_game_board_data();
	ngp_board.bios = NULL;
	ngp_insert(NULL, 0x200000u, 0x1F8000u);
	ngp_power_on();
	static ngp_tmp95c061 quiet_chip;
	ngp_game.chip = &quiet_chip;

	for (int f = 0; f < frame_count; f++)
	{
		if (!read_dump(argv[2], frames[f], ram))
		{
			fprintf(stderr, "hand: no dump for frame %d\n", frames[f]);
			return 2;
		}
		const int trace = getenv("HAND_TRACE") != 0;   /* each case's side on stderr before it runs (a crash's) */
		for (int number = 0; number <= fuzz; number++)
		{
			memcpy(ram_at(0x4000), ram, RAM_SIZE);
			ngp_ram_image_load();
			sr_rest = next_random(); f_alt_rest = next_random(); memory_sp = next_random();
			left_ix = next_random() << 8 ^ next_random(); left_iy = next_random() << 8 ^ next_random();
			memset(outs, 0, sizeof(outs));
			fuzz_round = number;
			function->fuzz();
			take(&before);
			if (trace)
				fprintf(stderr, "frame %d case %d: spa\n", frames[f], number), fflush(stderr);
			if (!guarded(function->spa, &after_spa))
			{
				skipped++;                      /* spa's own stopped (a read past what the PC's data holds) */
				continue;
			}
			put(&before);
			if (trace)
				fprintf(stderr, "frame %d case %d: hand\n", frames[f], number), fflush(stderr);
			cases++;
			if (!guarded(function->hand, &after_hand))
			{
				printf("frame %d case %d: the hand's stopped, spa's did not\n", frames[f], number);
				differing++;
				continue;
			}
			differing += differ(frames[f], number, &after_spa, &after_hand);
		}
	}
	printf("%s: %d cases, %d differ", function->name, cases, differing);
	if (skipped)
		printf(" (%d left out: spa's own stopped)", skipped);
	printf("\n");
	return differing != 0;
}
