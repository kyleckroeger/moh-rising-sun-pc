// Which object each draw is (pc/draw_tag.h), so that frames between updates can move them.
#pragma once

#include <string>

namespace pc {

// Turns the game's hooks and Aurora's block table on. log: write what was blended in each frame there (empty: none).
void initDrawTags(const std::string& log);
// The in-place restart (inplace_restart.hpp).
void rebootDrawTags();

}  // namespace pc
