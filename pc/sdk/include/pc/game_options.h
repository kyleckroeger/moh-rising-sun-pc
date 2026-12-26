#ifndef PC_GAME_OPTIONS_H
#define PC_GAME_OPTIONS_H

/* PC-only: the game's own options, as its Options screens set them, for the settings overlay
 * (pc/main/settings_overlay.cpp). Both read and write the same values, so each shows the other's changes. In
 * pc/main/game_functions.cpp; only the game thread calls these. */

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
  PC_GAME_EFFECTS_VOLUME, /* 0 to 100 */
  PC_GAME_MUSIC_VOLUME,   /* 0 to 100 */
  PC_GAME_SOUND_MODE,     /* 0 mono, 1 stereo, 2 surround */
  PC_GAME_SUBTITLES,      /* 0 or 1 */
  PC_GAME_CROSSHAIRS      /* 0 or 1 */
};

/* The first player's option now, or -1 before the game has its settings. */
int pcGameOption(int option);

/* Changes it as the game's screens do. FALSE if the value is out of range or there are no settings yet. */
BOOL pcSetGameOption(int option, int value);

#ifdef __cplusplus
}
#endif

#endif
