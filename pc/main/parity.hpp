// A run to compare with the original in Dolphin (pc/parity.h, --parity).
#pragma once

#include <array>
#include <string>
#include <vector>

namespace pc {

// Writes the trace to path, a record every `every` updates, and ends the run after its last update.
// draws also prints the callers of every random number, as addresses in the .exe as linked. With places (an update, x, y,
// z, yaw, pitch each) the player is put there instead of playing the script.
void initParity(const std::string& path, int every, int length, bool draws, std::vector<std::array<float, 6>> places);

}  // namespace pc
