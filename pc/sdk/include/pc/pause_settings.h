#ifndef PC_PAUSE_SETTINGS_H
#define PC_PAUSE_SETTINGS_H

/* PC-only: a last line, "PC Settings", on the pause screen's Preferences page, which opens the settings
 * (pc/main/pause_settings.cpp). The game thread only.
 *
 * The page's buttons are in the menu's package; this one is the port's. It is drawn by ShellManager with the font of the
 * page's last button, in a thin box that marks it as an addition. Its selection lives on the PC side: the presses that
 * move onto or off it, or accept it, are taken before the game sees them, and meanwhile the game's own selection stays
 * on the button above, drawn as if it weren't selected. */

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A text about to be drawn: its colour (r, g, b, a), changed if it is the button above while this item is selected. */
void pcPauseTextColor(const void* object, const char* name, s32 color[4]);
/* After a package is drawn: whether the item goes with it now, and its colour. `above` gets the button above. */
BOOL pcPauseSettingsItem(const char* package, const void** above, s32 color[4]);
/* The item as drawn. */
void pcPauseSettingsDrawn(f32 x0, f32 y0, f32 x1, f32 y1);
/* The shell sound of a press the item took (EShellSoundType), or -1. */
int pcPauseSettingsSound(void);

#ifdef __cplusplus
}
#endif

#endif
