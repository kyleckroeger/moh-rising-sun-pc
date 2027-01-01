// A run to compare with the original in Dolphin (pc/parity.h, --parity).
#pragma once

#include <array>
#include <string>
#include <vector>

namespace pc {

// Writes the trace to path, a record every `every` updates, and ends the run after its last update.
// draws also prints the callers of every random number, as addresses in the .exe as linked. With places (an update, x, y,
// z, yaw, pitch each) the player is put there instead of playing the script; on a tour it visits every trigger and enemy.
// It is crouched with crouch; difficulty, if not 0, is the level's.
// restarts: a level's end isn't the trace's; each level begins a part with PT 0 B.
// pressed: --press works the menus until a level starts, instead of A.
// mortal: on a tour, the player dies once, some time after update 3000, and A starts again from the last save.
// onward: the tour leaves out what is within 60 m of the start.
// fight: on the tour, the player attacks each enemy.
// free: updates take as long as they do, and the seed is the clock's.
void initParity(const std::string& path, int every, int length, bool draws, std::vector<std::array<float, 6>> places,
                bool tour, bool free, bool crouch, int difficulty,
                bool restarts, bool pressed, bool mortal, bool onward, bool fight, bool rays, bool shots, bool lean);
// --parity-bot FILE: a command a line for ParityPad to play (pc/parity/parity_trace.cpp).
void setParityBot(const std::string& path);

}  // namespace pc
