#ifndef PC_LEVEL_H
#define PC_LEVEL_H

/* PC-only: --level, which starts a level without the shell (pc/main/start_level.cpp). */

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Whether --level asked for a level, and which: data/M/M_S on the disc is mission M, level S. False in a process
 * the game restarted itself (a level ended). */
BOOL pcStartLevel(unsigned int* mission, unsigned int* level);

#ifdef __cplusplus
}
#endif

#endif
