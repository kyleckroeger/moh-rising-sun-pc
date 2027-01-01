#ifndef PC_ALLIES_H
#define PC_ALLIES_H

/* The allies_stay setting (pc/main/allies.cpp): whether an ally whose way out would start as the player walks in on a
 * room of enemies stays to fight them first (proxtrig.cpp). Off, he leaves as in the original. */

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

BOOL pcAlliesStay(void);

#ifdef __cplusplus
}
#endif

#endif
