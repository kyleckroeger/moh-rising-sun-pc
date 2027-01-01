#include "start_level.hpp"

#include "bindings.hpp"

#include <pc/level.h>

#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <utility>
#include <vector>

namespace {
unsigned int g_mission = 0;
unsigned int g_level = 0;
PCMatch g_match{-1, -1, -1, -1, -1, -1, -1, {-1, -1, -1, -1, -1, -1, -1}};
int g_winAfter = 0;
int g_updates = 0;
int g_warpEvery = 0;
int g_saveAfter = 0, g_saveAfterGiven = 0;
int g_warpUpdates = 0;
unsigned g_random = 1;
struct Place {
  int update;
  f32 position[3];
  f32 heading;  // degrees
};
std::vector<Place> g_places;
int g_gotoUpdates = 0;
std::FILE* g_healthLog = nullptr;
std::FILE* g_playerLog = nullptr;
unsigned g_healthUpdates = 0;
}  // namespace

bool pc::setStartLevel(const std::string& name) {
  char rest = 0;
  return std::sscanf(name.c_str(), "%u_%u%c", &g_mission, &g_level, &rest) == 2 && g_mission != 0 && g_level != 0;
}

bool pc::setMatch(const std::string& list) {
  const std::pair<const char*, int*> numbers[] = {
      {"teams", &g_match.teams},     {"ff", &g_match.friendlyFire},     {"weapons", &g_match.weaponSet},
      {"time", &g_match.timeLimit},  {"kills", &g_match.scoreLimit},    {"bots", &g_match.bots},
      {"character", &g_match.character}};
  std::stringstream items{list};
  for (std::string item; std::getline(items, item, ',');) {
    const auto equals = item.find('=');
    const std::string name = item.substr(0, equals), text = equals == std::string::npos ? "1" : item.substr(equals + 1);
    if (name == "skins") {
      std::stringstream skins{text};
      int i = 0;
      for (std::string skin; i < 7 && std::getline(skins, skin, '/'); ++i) {
        g_match.skins[i] = std::atoi(skin.c_str());
      }
      continue;
    }
    bool known = false;
    for (const auto& [key, number] : numbers) {
      if (name == key) {
        *number = std::atoi(text.c_str());
        known = true;
      }
    }
    if (!known) {
      return false;
    }
  }
  return g_match.bots <= 7;
}

extern "C" const PCMatch* pcMatch(void) { return &g_match; }

void pc::setWinAfter(int updates) { g_winAfter = updates; }

void pc::setWarp(int updates) {
  g_warpEvery = updates;
  g_random = 2463534242u ^ static_cast<unsigned>(updates);
}

bool pc::setGoto(const std::string& list) {
  std::stringstream items{list};
  for (std::string item; std::getline(items, item, ',');) {
    Place p{};
    char rest = 0;
    if (std::sscanf(item.c_str(), "%d:%f:%f:%f:%f%c", &p.update, &p.position[0], &p.position[1], &p.position[2],
                    &p.heading, &rest) != 5) {
      return false;
    }
    g_places.push_back(p);
  }
  return true;
}

extern "C" BOOL pcGotoNow(f32 position[3], f32* heading) {
  ++g_gotoUpdates;
  for (const Place& p : g_places) {
    if (p.update == g_gotoUpdates) {
      for (int i = 0; i < 3; ++i) {
        position[i] = p.position[i];
      }
      *heading = p.heading;
      return TRUE;
    }
  }
  return FALSE;
}

void pc::setSaveAfter(int updates) { g_saveAfter = g_saveAfterGiven = updates; }

bool pc::setHealthLog(const std::string& path) {
  g_healthLog = std::fopen(path.c_str(), "w");
  return g_healthLog != nullptr;
}

bool pc::setPlayerLog(const std::string& path) {
  g_playerLog = std::fopen(path.c_str(), "w");
  return g_playerLog != nullptr;
}

extern "C" BOOL pcPlayerLog(void) { return g_playerLog != nullptr; }

extern "C" void pcPlayerLogWrite(const f32* place, f32 yaw, f32 pitch, int crouched, int clip, int weapon) {
  std::fprintf(g_playerLog, "%d %.4f %.4f %.4f %.6f %.6f %d %d %d\n", pc::bindingsFrame(), place[0], place[1], place[2], yaw,
               pitch, crouched, clip, weapon);
}

extern "C" BOOL pcHealthLog(void) { return g_healthLog != nullptr; }

extern "C" void pcHealthLogPlayer(float health, int clip, int reserve) {
  std::fprintf(g_healthLog, "\n%u %g %d %d", ++g_healthUpdates, health, clip, reserve);
}

extern "C" void pcHealthLogSoldier(int index, float health) { std::fprintf(g_healthLog, " %d:%g", index, health); }

void pc::rebootStartLevel() {
  g_updates = g_warpUpdates = g_gotoUpdates = 0;
  g_saveAfter = g_saveAfterGiven;
}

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
