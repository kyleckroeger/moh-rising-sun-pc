// The pause screen's "PC Settings" line (pc/pause_settings.h).
#pragma once

namespace pc {

// From pcInputKeys, on the pause screen: takes the presses that are the item's out of the game's keys.
void pauseSettingsKeys(unsigned char* down);

// Whether the page with the item is up: a controller's buttons come through pcInputKeys there, as keys do.
bool pauseSettingsPage();

// The pointer: whether it is on the item, which then is selected; if it is on a button of the game's, the item isn't.
bool pointPauseSettings(float x, float y, bool onButton);

// The in-place restart (inplace_restart.hpp).
void rebootPauseSettings();

}  // namespace pc
