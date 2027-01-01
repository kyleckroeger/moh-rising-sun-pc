#ifndef PC_VIEW_H
#define PC_VIEW_H

/* PC-only: showing the game between its updates (pc/main/smooth_view.cpp).
 *
 * The game updates 29.97 times a second. To present more often, pc/main
 * redraws the last frame with the camera, and what moves, partway between
 * updates. The game itself is left alone: everything here only reports to the
 * host. */

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The player's update turned the view by the mouse: what it added to yaw and
 * pitch, what the mouse's motion is multiplied by, and how much further the
 * update would let it turn: yaw from, yaw to, pitch from, pitch to. */
void pcReportLook(f32 mouseYaw, f32 mousePitch, f32 yawScale, f32 pitchScale, const f32 limits[4]);

/* Called by the scene's draw: the world-to-eye matrix GX gets, and the one from
 * the player as this update left him. On foot that is what the next frame will
 * be drawn from: the game places its camera from the player before it moves him
 * (UpdateCameras, then the scene's update). The same, if the frame isn't drawn
 * from the player's camera. */
void pcReportView(const f32 view[3][4], const f32 next[3][4], const void* camera);

/* With pcReportView, on foot: half the width of the frame's view, in radians, and what the next frame's will be, as the
 * game zooms while you aim; and the weapon in hand's own, for each radian of the player's (it is drawn with the next
 * one already). */
void pcReportZoom(f32 half, f32 next, f32 weapon);

/* Called as the game places its cameras: this frame has an update. A paused
 * game draws without one. steps: 1, or more after a slow frame. */
void pcReportUpdate(f32 steps);

/* The view jumps in this update, so it isn't blended across it. */
void pcReportViewCut(void);

/* Called by the player's update once per update: the mouse motion that has
 * arrived since the last call, in radians (yaw grows turning left, pitch grows
 * looking down), for the update to scale and add to its yaw and pitch. Zero
 * for every port but the first. PC-only: the GameCube had no mouse. */
void pcTakeMouseLook(s32 port, f32* yaw, f32* pitch);

/* The mouse motion that redraws show already and no update has taken yet, in radians as pcTakeMouseLook gives it: what a
 * shot fired in this update must add to the camera to go where the player sees the crosshair. Zero with no redraws.
 * Takes nothing. */
void pcShownMouseLook(s32 port, f32* yaw, f32* pitch);

/* A player's shot, for --view-log: where it starts and its direction before the weapon's spread. */
void pcReportShot(s32 port, const f32 start[3], const f32 direction[3]);

/* Whether frames are drawn between updates (smooth_motion). Then a player's shots are tested against soldiers where
 * those frames showed them, an update ago (animated_volume.cpp), and leave from the eye as they show it. */
BOOL pcShotsAsShown(void);

/* With pcShotsAsShown, sets the eye and the direction of a shot fired in this update to those on screen at this moment:
 * without the player's own last step and recoil, which the frames between updates have yet to show. */
void pcShownAim(s32 port, f32 eye[3], f32 direction[3]);

/* Called by the player's update while aiming, for the mouse only: what the
 * mouse's turn is multiplied by, in place of gameScale, the game's own
 * slow-down for the stick. The port's aim and scope sensitivity settings, as
 * multiples of the turn when not aiming; with the original scaling, gameScale. */
#define PC_AIM_SIGHTS 0 /* aiming, not through a sniper scope */
#define PC_AIM_SCOPE 1  /* looking through a sniper scope or binoculars */
f32 pcAimMouseScale(s32 kind, f32 gameScale);

#ifdef __cplusplus
}
#endif

#endif
