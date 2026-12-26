// A run to compare with the original in Dolphin (pc/parity.h, --parity).
#pragma once

#include <string>

namespace pc {

// Writes the trace to path, a record every `every` updates, and ends the run after its last update.
// draws also prints the callers of every random number, as addresses in the .exe as linked.
void initParity(const std::string& path, int every, bool draws);

}  // namespace pc
