#ifndef PC_WIDESCREEN_H
#define PC_WIDESCREEN_H

/* PC-only: the picture's shape (aspect = fill, pc/main/widescreen.cpp).
 *
 * The game draws for 640x448. With aspect = fill, Aurora gives the picture the
 * window's shape and rescales every projection on its way to the GPU, so 3D sees
 * more to the sides at the same vertical field of view and 2D keeps the game's
 * shape in the middle (AuroraSetWidescreen). The game itself is not told: its
 * camera, projection and culling in game memory stay the GameCube's.
 *
 * Nothing here writes game memory, and the game runs the same code with either
 * shape: the calls below only tell Aurora (through the host's GX FIFO) or the
 * host's own tables where 2D goes. */

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* How 2D is placed on a wider screen: AuroraWideAnchor's values. */
#define PC_WIDE_CENTER 0  /* the game's layout, centred */
#define PC_WIDE_STRETCH 1 /* the whole screen: full-screen fills */
#define PC_WIDE_LEFT 2    /* the game's layout against the left edge */
#define PC_WIDE_RIGHT 3   /* against the right edge */

/* Places the 2D drawn next. This game draws its 2D at once, so the anchor covers what is drawn until the next call.
 * Returns the anchor before, to put back. */
s32 pcWideAnchor(s32 anchor);

/* The HUD's place on a wider screen: `edge` (PC_WIDE_LEFT or PC_WIDE_RIGHT)
 * with hud = edges, the default, else PC_WIDE_CENTER as on the GameCube. */
s32 pcWideHud(s32 edge);

/* Whether the picture fills the window. */
BOOL pcWideFills(void);

/* The colour the frame is cleared to, as r, g, b, changed in place. A level may clear to magenta, which the game's
 * own view never shows: the sky covers it. A wider or taller view can see past the sky's edge, so with aspect = fill
 * a magenta clear becomes `fog`, the level's fog colour. The game's own clear colour (game memory) is unchanged. */
void pcWideClearColor(u8 rgb[3], const u8 fog[3]);

/* The wide pass (pc/main/wide_pass.cpp): complete sides without changing the
 * game. Gameloop_Draw:
 *     if (pcWidePassBegin()) { draw the scene; pcWidePassEnd(); }
 *     draw the scene; pcWideSceneDone();
 * Between the first two, game code draws the scene culled for the whole screen,
 * which is the picture shown; then game memory, the game's globals, GX and the
 * OS are put back as they were. The game's own draw that follows runs as on the
 * GameCube, unseen. */
BOOL pcWidePassBegin(void);
void pcWidePassEnd(void);
void pcWideSceneDone(void);
/* What the scene draw is: 0 the game's own, shown (no wide pass); 1 the wide
 * pass, culled for the whole screen (pcWideCullScales: how much wider and
 * taller than the game's view) and shown; 2 the game's own after a wide pass,
 * not shown. */
extern s32 pcWideSceneDraw;
void pcWideCullScales(f32* x, f32* y);
/* In the wide pass only: true, to stop at the end of a list of fixed size that
 * the wider view could overfill (the game's own pass never does). */
static inline BOOL pcWideGuard(void) { return pcWideSceneDraw == 1; }
/* In the wide pass everything within the far plane is drawn, whichever way it lies: frames between updates show the pass
 * turned by up to two updates of the mouse, which a quick flick takes beyond any margin. Only what goes into the lists of
 * fixed size (lights, projectors, shadows) is still tested against the sides, with pcWideCullScales: TRUE around those
 * tests. */
extern BOOL pcWideTestSides;
static inline BOOL pcWideAllRound(void) { return pcWideSceneDraw == 1 && !pcWideTestSides; }
#define PC_WIDE_FAR_PLANE 1 /* in CFrustum's planes */

#ifdef __cplusplus
}
#endif

#endif
