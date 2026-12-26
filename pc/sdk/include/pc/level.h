#ifndef PC_LEVEL_H
#define PC_LEVEL_H

/* PC-only: --level and --win-after, for tests (pc/main/start_level.cpp). */

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Whether --level asked for a level, and which: data/M/M_S on the disc is mission M, level S. False in a process
 * the game restarted itself (a level ended). */
BOOL pcStartLevel(unsigned int* mission, unsigned int* level);

/* Called after each update of a level that isn't the shell: whether --win-after says to win it now. */
BOOL pcWinLevelNow(unsigned int mission, unsigned int level);

/* Called after each update of a level that isn't the shell: 1 when --save-after says to go to a save point
 * now, 2 a while later: save all the same if it wasn't used (its area may not be loaded). Else 0. */
int pcSavePointNow(void);

/* Called after each update: --warp's random number (not 0) when the player should be moved somewhere now, or 0. */
unsigned int pcWarpNow(void);

#ifdef __cplusplus
}
#endif

#endif
