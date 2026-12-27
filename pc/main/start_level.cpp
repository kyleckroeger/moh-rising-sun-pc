#include "start_level.hpp"

#include <pc/level.h>

#include <cstdio>

namespace {
unsigned int g_mission = 0;
unsigned int g_level = 0;
int g_winAfter = 0;
int g_updates = 0;
int g_warpEvery = 0;
int g_saveAfter = 0;
int g_warpUpdates = 0;
unsigned g_random = 1;
std::FILE* g_healthLog = nullptr;
unsigned g_healthUpdates = 0;
}  // namespace

bool pc::setStartLevel(const std::string& name) {
  char rest = 0;
  return std::sscanf(name.c_str(), "%u_%u%c", &g_mission, &g_level, &rest) == 2 && g_mission != 0 && g_level != 0;
}

void pc::setWinAfter(int updates) { g_winAfter = updates; }

void pc::setWarp(int updates) {
  g_warpEvery = updates;
  g_random = 2463534242u ^ static_cast<unsigned>(updates);
}

void pc::setSaveAfter(int updates) { g_saveAfter = updates; }

bool pc::setHealthLog(const std::string& path) {
  g_healthLog = std::fopen(path.c_str(), "w");
  return g_healthLog != nullptr;
}

extern "C" BOOL pcHealthLog(void) { return g_healthLog != nullptr; }

extern "C" void pcHealthLogPlayer(float health, int clip, int reserve) {
  std::fprintf(g_healthLog, "\n%u %g %d %d", ++g_healthUpdates, health, clip, reserve);
}

extern "C" void pcHealthLogSoldier(int index, float health) { std::fprintf(g_healthLog, " %d:%g", index, health); }

void pc::rebootStartLevel() { g_updates = g_warpUpdates = 0; }

extern "C" int pcSavePointNow(void) {
  constexpr int kWait = 150;
  if (g_saveAfter <= -kWait || g_saveAfter == 0) {
    return 0;
  }
  --g_saveAfter;
  if (g_saveAfter == 0) {
    g_saveAfter = -1;
    return 1;
  }
  return g_saveAfter == -kWait ? 2 : 0;
}

extern "C" unsigned int pcWarpNow(void) {
  if (g_warpEvery == 0 || ++g_warpUpdates % g_warpEvery != 0) {
    return 0;
  }
  g_random ^= g_random << 13;  // xorshift: the same places every run
  g_random ^= g_random >> 17;
  g_random ^= g_random << 5;
  return g_random;
}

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
