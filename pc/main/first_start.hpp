// The first start's question: CHOOSE HOW TO PLAY, MODERN or CLASSIC (user_settings.hpp's Experience: the picture
// preset, the HUD, crouch, lean and the crosshair). Asked once, before the game starts (main.cpp's runFirstStart
// presents frames with only this on a black screen), in the settings overlay's look. Up and Down with Enter, or a
// click, choose; Esc leaves it for the next start. F1 changes it all later.
#pragma once

namespace pc {

// Whether to ask: settings.ini has no experience yet, and this isn't a test run, unless PC_FIRST_START=1 asks for it
// there.
bool firstStartWanted(bool testRun);

// Open until a choice is made or it is skipped.
void openFirstStart();
bool firstStartOpen();
void skipFirstStart();

// Part of the overlay's ImGui frame while it's open (settings_overlay.cpp). scale: 1 at 1080 lines. A choice sets
// its settings (chooseExperience) and closes it.
void drawFirstStart(float scale);

}  // namespace pc
