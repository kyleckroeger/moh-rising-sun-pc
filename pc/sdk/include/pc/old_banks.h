#ifndef PC_OLD_BANKS_H
#define PC_OLD_BANKS_H

/* PC-only: the one-shot sound banks that the script has replaced (pc/main/old_banks.cpp). The console has memory for one
 * such bank, so the original drops it as soon as the next is asked for, and a sound of the old one that is still due isn't
 * heard: in 1_5 the car's crash, if the player has been to the stairs before it. Here the last few stay playable, for
 * sounds that no bank the original would have has. The game's own table never shows them. Not in a parity run.
 *
 * An id is the script's number of the bank, a handle the sound library's. */

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Bank `id` gives way to bank `next`: keeps it, and returns the handle of `next` if that one is still here (it then is
 * the current bank again), else -1: `next` has to be loaded. FALSE in *kept if the game is to drop the bank itself. */
int pcOldBanksSwap(int id, int handle, int next, BOOL* kept);
/* Where the header of the bank that loads next goes: `own`, the game's memory for it, or a spare place of the same size
 * (at most PC_OLD_BANKS_HEADER) while a kept bank is in that. */
void* pcOldBanksMemory(void* own);
#define PC_OLD_BANKS_HEADER 471040
/* Frees them all: the level is over, or begins again. */
void pcOldBanksDrop(void);

/* While a sound is looked for in the kept bank of this age (0: the latest), BankMan::GetBankHandle asks
 * pcOldBanksHandle, which is the handle if the sound's mask has that bank, or -12. *skipped grows by the banks of the mask
 * before it, as the original's count does. pcOldBanksLook is FALSE if there is none of that age; -1 ends the search. */
BOOL pcOldBanksLook(int age);
BOOL pcOldBanksLooking(void);
int pcOldBanksHandle(unsigned int mask, int* skipped);
/* The id of the bank that is looked in. */
int pcOldBanksId(void);

#ifdef __cplusplus
}
#endif

#endif
