// --level: start a level without the shell, for tests (pc/level.h).
#pragma once

#include <string>

namespace pc {

// "MISSION_LEVEL", as in the disc's folders (1_1). False if it isn't one.
bool setStartLevel(const std::string& name);

}  // namespace pc
