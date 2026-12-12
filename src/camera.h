/* spa-gg: spa's camera (camera.c's plane 2 and the player's screen place, player_status.c's CamFollowPlrX) */
#ifndef CAMERA_H
#define CAMERA_H

#include "banked.h"
#include <stdint.h>

#ifndef __SDCC
#pragma pack(push, 1)
#endif
/* struct PlaneCam, plane 2's (Plane2_PosX, 506C): positions bottom-up, speeds 8.8 */
typedef struct
{
	int16_t pos_x, pos_y;           /* +00 the screen's left edge, +02 its bottom line */
	uint8_t frac_x, frac_y;         /* +04 */
	int16_t speed_x, speed_y;       /* +06 the move the player's step asked (CamFollowPlrX: the move << 8) */
	int16_t last_x, last_y;         /* +0A */
	int16_t min_x, max_x;           /* +0E CamLimitMinX, +10 CamLimitMaxX */
	int16_t max_y, min_y;           /* +12 CamLimitMaxY, +14 CamLimitMinY */
} PlaneCam;
#ifndef __SDCC
#pragma pack(pop)
#endif

extern PlaneCam cam;
extern uint8_t cam_limit_enable;                    /* CamLimitEnable: bits 2 and 3, plane 2's X and Y limits */
extern int16_t plr_scr_x, plr_scr_y;                /* PlrScrPosX, PlrScrPosY: where the player stands on the screen */
extern int16_t plr_screen_x1, plr_screen_y1;        /* PlrScreenPosX1, PlrScreenPosY1: the place sought (X 0: by the facing) */
extern int16_t plr_plane2_x, plr_plane2_y;          /* PlrPlane2PosX, PlrPlane2PosY */
extern uint8_t cam_two_way_x, cam_two_way_y;        /* CamTwoWayX, CamTwoWayY: 0, the camera goes one way only */
extern uint8_t cur_level;                           /* CurLevel: 8 Sky Chase, 0C Last Utopia */
extern uint8_t death_mode;                          /* DeathMode: the camera stays while the player dies */

void cam_follow(int16_t *screen_x, int16_t *screen_y) __banked;
void cam_move_scr_y(int16_t delta) __banked;
void cam_refresh(void) __banked;

/* the camera as spa's RAM has it: plane 2's camera from 506Ch (CAM_PLANE2_BYTES, CamLimitEnable the last) and the
   player's camera values from 67A4h (CAM_PLAYER_BYTES, to CurLevel at 67D2h); the PC's check and the chain test */
#define CAM_PLANE2_BYTES 0x1D
#define CAM_PLAYER_BYTES 0x30
void cam_load(const uint8_t *plane2, const uint8_t *player_cam) __banked;

#endif
