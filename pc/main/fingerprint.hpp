// A fingerprint of game state every 50 frames, for checking that runs and builds match (--fingerprint, tools/golden.py).
#pragma once

#include <string>

namespace pc {

// Starts writing to path; append continues a run that restarted itself. dump, FRAME+FRAME...,PREFIX, also writes
// those frames' game state, normalized as the fingerprint sees it, to find what differs: game memory to
// PREFIX<frame>.bin and the game's globals to PREFIX<frame>.gdata.bin and .gbss.bin.
void initFingerprint(const std::string& path, bool append, const std::string& dump);

// Writes the frame's line: the frame number, a hash of all game state, of game memory, of the game's globals, and a
// short hash of each 4 MB of game memory, which shows where two runs differ.
void writeFingerprint(int frame);

}  // namespace pc
