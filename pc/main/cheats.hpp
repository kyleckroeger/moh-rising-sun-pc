// The settings overlay's Cheats page: the game's own cheats as toggles, with no passwords to type; Give ammo and Full
// health; and a level select that starts any level of the campaign as the mission map does.
//
// The page only records what the player picks; the game applies it between updates on the game thread (pc/cheats.h).
// The switches aren't saved in settings.ini or the profile: they are all off when the game is started, and stay as they
// are across the restarts at each level's end (restart.cpp carries them over).
#pragma once

namespace pc {

// The switches on (a bit for each of pc/cheats.h's numbers).
unsigned cheatFlags();
// The switches carried over from the process before (restart.cpp), at start-up.
void restoreCheatFlags(unsigned flags);
// The in-place restart (inplace_restart.hpp).
void rebootCheats();
// For tests: the level select starts this level.
void requestLevel(int number);

// The page, inside its tab (ImGui, game thread).
void drawCheatsPage();

}  // namespace pc
