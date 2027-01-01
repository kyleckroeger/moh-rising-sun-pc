// --level and --win-after: start a level without the shell, and win it, for tests (pc/level.h).
#pragma once

#include <string>

namespace pc {

// "MISSION_LEVEL", as in the disc's folders (1_1). False if it isn't one.
// --match: a list of teams, ff, weapons=N, time=MINUTES, kills=N, bots=N, character=N, skins=N/N/...
bool setMatch(const std::string& list);
bool setStartLevel(const std::string& name);

// --win-after: win each level after this many updates; 0 for never.
void setWinAfter(int updates);

// --warp: move the player somewhere random every this many updates; 0 for never.
void setWarp(int updates);

// --goto: put the player at places at given updates of a level: UPDATE:X:Y:Z:HEADING,... False if it isn't such a list.
bool setGoto(const std::string& list);

// --save-after: put the player beside the level's first save point after this many updates.
void setSaveAfter(int updates);

// --health-log: write the player's and the soldiers' health to this file, a line an update. False if it can't be made.
bool setHealthLog(const std::string& path);
// --player-log: the same for where the player is and looks.
bool setPlayerLog(const std::string& path);

// The in-place restart (inplace_restart.hpp).
void rebootStartLevel();

}  // namespace pc
