#include "start_level.hpp"

#include <pc/level.h>

#include <cstdio>

namespace {
unsigned int g_mission = 0;
unsigned int g_level = 0;
int g_winAfter = 0;
int g_updates = 0;
}  // namespace

bool pc::setStartLevel(const std::string& name) {
  char rest = 0;
  return std::sscanf(name.c_str(), "%u_%u%c", &g_mission, &g_level, &rest) == 2 && g_mission != 0 && g_level != 0;
}

void pc::setWinAfter(int updates) { g_winAfter = updates; }

extern "C" BOOL pcStartLevel(unsigned int* mission, unsigned int* level) {
  if (g_mission == 0) {
    return FALSE;
  }
  *mission = g_mission;
  *level = g_level;
  return TRUE;
}

extern "C" BOOL pcWinLevelNow(unsigned int mission, unsigned int level) {
  if (g_winAfter == 0 || ++g_updates != g_winAfter) {
    return FALSE;
  }
  std::fprintf(stderr, "--win-after: winning level %u_%u\n", mission, level);
  return TRUE;
}
