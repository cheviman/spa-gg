/* spa-gg: the PC's spa_program.h for src/spa_hand.c (tools/check_hand.py): spa-decomp's program.h, with its
   declarations of the hand functions under spa's names (check_hand.py renames the hand's hand_Name only for
   spa_hand.c, whose definitions take the Game Gear's out pointers where spa's give back a struct), the Game Gear's
   banked calls nothing, and spa's own functions under the names the Game Gear's build keeps them by (tools/host/hand.c
   has them call spa's) */
#pragma push_macro("RefreshPalettes")
#pragma push_macro("GetLevelTileXY")
#pragma push_macro("GetCollValue")
#pragma push_macro("GetCollDataPtr")
#pragma push_macro("CopySprites")
#pragma push_macro("AddSpriteObject")
#pragma push_macro("BGCollChk1")
#pragma push_macro("BGCollChk2")
#pragma push_macro("BGCollChk3")
#pragma push_macro("BGCollChk4")
#undef RefreshPalettes
#undef GetLevelTileXY
#undef GetCollValue
#undef GetCollDataPtr
#undef CopySprites
#undef AddSpriteObject
#undef BGCollChk1
#undef BGCollChk2
#undef BGCollChk3
#undef BGCollChk4
#include "program.h"
#pragma pop_macro("RefreshPalettes")
#pragma pop_macro("GetLevelTileXY")
#pragma pop_macro("GetCollValue")
#pragma pop_macro("GetCollDataPtr")
#pragma pop_macro("CopySprites")
#pragma pop_macro("AddSpriteObject")
#pragma pop_macro("BGCollChk1")
#pragma pop_macro("BGCollChk2")
#pragma pop_macro("BGCollChk3")
#pragma pop_macro("BGCollChk4")
#define __banked

uint32_t spa_RefreshPalettes(uint8_t c0, uint8_t b0, uint16_t qbc0);
