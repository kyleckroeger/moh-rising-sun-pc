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

/* The game keeps these options in the player's profile, so making or loading a profile would undo the last choice of
 * the volumes, the sound format and the subtitles. settings.ini keeps those too.
 * pcReadGameOptions: the first PC_GAME_KEPT options now. pcKeepGameOptions: after the player may have changed them in
 * the game's Audio screen, writes those that differ from `before`. pcRestoreGameOptions: after the first player's
 * profile was reset or loaded, sets the ones the player ever chose; the others stay as the profile has them. */
#define PC_GAME_KEPT 4
void pcReadGameOptions(int before[PC_GAME_KEPT]);
void pcKeepGameOptions(const int before[PC_GAME_KEPT]);
void pcRestoreGameOptions(void);

/* settings.ini's value of one of those (pc/main/kept_options.cpp), or -1. */
int pcStoredGameOption(int option);
void pcStoreGameOption(int option, int value);

/* The language (ELanguages) of what is spoken in levels and movies, as text: the subtitle_language setting's, or
 * `language`, the game's own, with English. */
int pcSubtitleLanguage(int language);

/* How often pcSetGameOption changed one: the game's Audio screen, which holds its own copies while it is open, takes
 * the new values when this moves. */
extern int pcGameOptionChanges;

#ifdef __cplusplus
}
#endif

#endif
