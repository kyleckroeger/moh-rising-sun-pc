#ifndef PC_DISC_H
#define PC_DISC_H

/* PC-only: changing discs (pc/main/disc.cpp). Aurora's DVDChangeDiskAsync says it is done and changes nothing. */

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Opens the image of disc 1 (number 0) or disc 2 (number 1) in place of the current one. If there is none, tells the
 * player, keeps the current disc and returns FALSE. */
BOOL pcChangeDisc(int number);

#ifdef __cplusplus
}
#endif

#endif
