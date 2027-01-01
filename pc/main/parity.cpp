#include "parity.hpp"

#include <dolphin/pad.h>
#include <pc/parity.h>
#include <pc/script_ptr.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <utility>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace {

// As tools/original.py's defaults.
int g_every = 5;
bool g_draws = false;
bool g_tour = false;
bool g_free = false;
bool g_crouch = false;
bool g_mortal = false;
bool g_onward = false;
bool g_fight = false;
bool g_rays = false;
bool g_shots = false;
bool g_lean = false;
bool g_pressed = false;
bool g_started = false;
bool g_restarts = false;
int g_difficulty = 0;
int g_length = 1500;
std::vector<std::array<float, 6>> g_places;
std::vector<std::array<float, 6>> g_bot;
constexpr unsigned kVsyncs = 2;
constexpr unsigned kSeed = 0x1234;

std::FILE* g_trace = nullptr;

}  // namespace

void pc::initParity(const std::string& path, int every, int length, bool draws,
                    std::vector<std::array<float, 6>> places, bool tour, bool free, bool crouch, int difficulty,
                    bool restarts, bool pressed, bool mortal, bool onward, bool fight, bool rays, bool shots, bool lean) {
  g_shots = shots;
  g_lean = lean;
  g_rays = rays;
  g_onward = onward;
  g_fight = fight;
  g_restarts = restarts || mortal;
  g_mortal = mortal;
  g_pressed = pressed;
  g_crouch = crouch;
  g_difficulty = difficulty;
  g_every = every;
  g_length = length;
  g_places = std::move(places);
  g_draws = draws;
  g_tour = tour;
  g_free = free;
  g_trace = std::fopen(path.c_str(), "w");
  if (g_trace == nullptr) {
    std::fprintf(stderr, "can't write %s\n", path.c_str());
    std::exit(1);
  }
}

extern "C" BOOL pcParityPad(PADStatus* pads) {
  if (g_trace == nullptr) {
    return FALSE;
  }
  if (g_pressed && !g_started) {  // the presses work the menus, to load a save, say
    PADStatus ignored[4] = {};
    ParityPad(ignored);
    return FALSE;
  }
  ParityPad(pads);
  return TRUE;
}

extern "C" unsigned int pcParityVsyncs(void) { return g_trace != nullptr && !g_free ? kVsyncs : 0; }

extern "C" unsigned int pcParitySeed(unsigned int seed) { return g_trace != nullptr && !g_free ? kSeed : seed; }

extern "C" BOOL pcParityDraws(void) { return g_draws; }

extern "C" void pcParityCall(int crc, int object, int state) {
  std::fprintf(g_trace, "PT 0 C %08x %d %d\n", static_cast<unsigned>(crc), object, state);
}

extern "C" void pcParityValue(int value) { std::fprintf(g_trace, "PT 0 V %08x\n", static_cast<unsigned>(value)); }

extern "C" void pcParitySound(unsigned int crc, int zone) { std::fprintf(g_trace, "PT 0 N %08x zone=%d\n", crc, zone); }

extern "C" void pcParityDraw(void) {
  if (!g_draws) {
    return;
  }
  void* at[16] = {};
  CaptureStackBackTrace(2, 16, at, nullptr);
  const auto image = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
  std::fputs("PT 0 R", g_trace);
  for (void* p : at) {
    std::fprintf(g_trace, " %llx", p != nullptr ? reinterpret_cast<uintptr_t>(p) - image + 0x140000000ull : 0ull);
  }
  std::fputc('\n', g_trace);
}

extern "C" void pcPoolEmpty(const char* pool) {
  static std::vector<const char*> told;
  if (std::find(told.begin(), told.end(), pool) == told.end()) {
    told.push_back(pool);
    std::fprintf(stderr, "the game is out of %s\n", pool);
  }
}

extern "C" void ParityPrint(const char* line) {
  std::fputs(line, g_trace);
  g_started = g_started || std::strcmp(line, "PT 0 B\n") == 0;
  if (g_restarts) {
    std::fflush(g_trace);  // the run ends with --exit-after, not with the trace
  }
  if (std::strcmp(line, "PT END\n") == 0) {
    std::fclose(g_trace);
    std::fflush(nullptr);
    std::_Exit(0);
  }
}

extern "C" int ParityEvery(void) { return g_every; }

extern "C" int ParityTour(void) {
  return g_tour ? 1 | (g_crouch ? 2 : 0) | (g_restarts ? 4 : 0) | (g_mortal ? 12 : 0) | (g_onward ? 16 : 0) |
                  (g_fight ? 32 : 0) | (g_rays ? 64 : 0) | (g_shots ? 128 : 0) | (g_lean ? 256 : 0) : 0;
}

extern "C" int pcParityDifficulty(void) { return g_difficulty; }

extern "C" int ParityLength(void) { return g_length; }

void pc::setParityBot(const std::string& path) {
  std::ifstream in{path};
  if (!in) {
    std::fprintf(stderr, "can't read %s\n", path.c_str());
    std::exit(1);
  }
  for (std::string line; std::getline(in, line);) {
    std::array<float, 6> c{};
    std::istringstream numbers{line};
    for (float& n : c) {
      numbers >> n;
    }
    if (c[0] != 0) {
      g_bot.push_back(c);
    }
  }
}

extern "C" int ParityBot(int step, float* command) {
  if (step >= static_cast<int>(g_bot.size())) {
    return 0;
  }
  std::copy(g_bot[step].begin(), g_bot[step].end(), command);
  return 1;
}

extern "C" const void* ParityPointer(int slot) { return pc::scriptPointer<const void>(slot); }

extern "C" void pcParityScript(unsigned int crc, const int* args, int count) {
  if (g_trace != nullptr && !g_bot.empty()) {
    ParityScript(crc, args, count);
  }
}

extern "C" int ParityGoto(int update, float* place) {
  for (const auto& p : g_places) {
    if (static_cast<int>(p[0]) == update) {
      std::copy(p.begin() + 1, p.end(), place);
    }
  }
  return !g_places.empty();
}
