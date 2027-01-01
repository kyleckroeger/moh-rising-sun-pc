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

/* --match: what the multiplayer match of --level 2_N is to be, where given (else -1); skins are of the bots' places. */
typedef struct {
  int teams, friendlyFire, weaponSet, timeLimit, scoreLimit, bots, character;
  int skins[7];
} PCMatch;
const PCMatch* pcMatch(void);

/* Called after each update of a level that isn't the shell: whether --win-after says to win it now. */
BOOL pcWinLevelNow(unsigned int mission, unsigned int level);

/* Called after each update of a level that isn't the shell: 1 when --save-after says to go to a save point
 * now, 2 a while later: save all the same if it wasn't used (its area may not be loaded). Else 0. */
int pcSavePointNow(void);

/* Called after each update: --warp's random number (not 0) when the player should be moved somewhere now, or 0. */
unsigned int pcWarpNow(void);

/* Called after each update of a level: whether --goto says to put the player somewhere now, and where. */
BOOL pcGotoNow(f32 position[3], f32* heading);

/* --all-weapons, once an update of a level: whether the player is to have every weapon the level has. Only once a weapon
 * has been out for a while: the level's script brings the first one out. Then the one in hand. */
BOOL pcAllWeapons(BOOL weaponOut);
void pcWeaponInHand(int crc);

/* --player-log, once an update of a level: the player's place, where he looks, whether he crouches, the rounds in his weapon, its crc. */
BOOL pcPlayerLog(void);
void pcPlayerLogWrite(const f32* place, f32 yaw, f32 pitch, int crouched, int clip, int weapon);

/* --health-log, once an update of a level: whether it was asked for; then the player, then each soldier there is, by
 * its place in the AI's list. */
BOOL pcHealthLog(void);
void pcHealthLogPlayer(float health, int clip, int reserve);
void pcHealthLogSoldier(int index, float health);

#ifdef __cplusplus
}
#endif

#endif
