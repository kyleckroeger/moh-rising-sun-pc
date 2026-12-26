#ifndef PC_CHEATS_H
#define PC_CHEATS_H

/* The settings overlay's Cheats page (pc/main/cheats.cpp): switches for the game's own cheats (g_cheats), and one-off
 * requests (give ammo, full health, start a level).
 *
 * The overlay only records what the player picks. The game acts on it in PCSetCheats and PCApplyCheats (Moh3.cpp), on
 * the game thread: before a level loads, and after each update. With every switch off and nothing asked for, they
 * change nothing. */

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The cheats' numbers: a switch is on as the bit 1 << number. The first twelve are the game's own numbers
 * (CGameSettings::HasCheat), in the Bonus screen's order. */
enum {
  PC_CHEAT_ALL_REPLAY_ITEMS,
  PC_CHEAT_UNLIMITED_AMMO,
  PC_CHEAT_SILVER_BULLET,
  PC_CHEAT_BULLET_SHIELD,
  PC_CHEAT_RUBBER_GRENADES,
  PC_CHEAT_MEN_WITH_HATS,
  PC_CHEAT_ALWAYS_SNIPER,
  PC_CHEAT_ACHILLES_HEAD,
  PC_CHEAT_INVISIBLE_SOLDIERS,
  PC_CHEAT_PERFECTIONIST,
  PC_CHEAT_IMMORTALITY,
  PC_CHEAT_SLOWMOH,
  PC_CHEAT_HUGE_ARMS, /* a password's alone: not on the Bonus screen */
  PC_CHEAT_COUNT
};

/* pcTakeCheatRequests's bits. */
enum {
  PC_CHEAT_GIVE_AMMO = 1 << 0,   /* fill every carried weapon and the grenades */
  PC_CHEAT_FULL_HEALTH = 1 << 1, /* the player's health to its maximum */
};

/* The switches on now. */
unsigned int pcCheatFlags(void);

/* The switches turned off since the last call: those cheats go back to what the Bonus screen has. */
unsigned int pcTakeCheatsTurnedOff(void);

/* The requests since the last call. */
unsigned int pcTakeCheatRequests(void);

/* The level of the campaign (data/1/1_N) the level select asked for since the last call, or 0. */
int pcTakeLevelRequest(void);

#ifdef __cplusplus
}
#endif

#endif
