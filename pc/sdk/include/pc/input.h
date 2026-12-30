#ifndef PC_INPUT_H
#define PC_INPUT_H

/* PC-only: the keyboard and mouse as game actions.
 *
 * The game reads its controls as keys of its input manager (CInputManager::GetValue: 10 jump, 13 fire, 14 reload,
 * 114 menu up...), which a key map fills from the controller's buttons and sticks. The player picks the map in the
 * options, so a PC key standing for a GameCube button would mean a different action in each. Instead the PC's keys
 * and mouse buttons drive the game's keys directly (pc/main/bindings.cpp): CInputManager::Update takes them in place
 * of the controller's raw value, with the same edge, dead zone and response. */

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PC_INPUT_KEYS 181 /* the input manager's keys */

/* Actions the GameCube had no key for, done with the game's own weapon switch (PCWeaponActions in player.cpp): */
#define PC_ACTION_PREVIOUS 1u           /* the previous weapon */
#define PC_ACTION_WEAPON(n) (1u << (n)) /* n 1-4: a weapon of the nth kind: main, pistol, special, grenade */

typedef struct PCInputKeys {
  u8 down[PC_INPUT_KEYS];   /* 1 while held */
  u8 analog[PC_INPUT_KEYS]; /* signed keys: the device's byte (128 is centred), or 0 if not held */
  u32 actions;              /* PC_ACTION_* held */
} PCInputKeys;

/* Settings that change how the keyboard plays (pc/main/bindings.cpp). Off, the game is as it was.
 * pcCrouchHold: crouched while the crouch key is held, rather than one press down and one up.
 * pcNoLean: moving while aiming walks, instead of leaning, rising and ducking on the spot.
 * pcCrosshair: 1 shows the crosshair always, 0 only while aiming, -1 as the game's own option says. */
BOOL pcCrouchHold(void);
BOOL pcNoLean(void);
int pcCrosshair(void);

/* Which bindings apply. */
#define PC_INPUT_MENU 0  /* the front end */
#define PC_INPUT_PLAY 1  /* the player updated since the last input update, alive, with no pause */
#define PC_INPUT_PAUSE 2 /* in a level otherwise: the pause screen, death, a level's end */

/* Called by CInputManager::Update for the first controller: what the keyboard and mouse hold. False if nothing. */
BOOL pcInputKeys(int context, PCInputKeys* out);

#ifdef __cplusplus
}
#endif

#endif
