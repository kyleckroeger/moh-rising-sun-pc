#include "parity.hpp"

#include <pc/parity.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace {

// As tools/original.py's defaults.
int g_every = 5;
bool g_draws = false;
int g_length = 1500;
std::vector<std::array<float, 6>> g_places;
constexpr unsigned kVsyncs = 2;
constexpr unsigned kSeed = 0x1234;

std::FILE* g_trace = nullptr;

}  // namespace

void pc::initParity(const std::string& path, int every, int length, bool draws,
                    std::vector<std::array<float, 6>> places) {
  g_every = every;
  g_length = length;
  g_places = std::move(places);
  g_draws = draws;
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
  ParityPad(pads);
  return TRUE;
}

extern "C" unsigned int pcParityVsyncs(void) { return g_trace != nullptr ? kVsyncs : 0; }

extern "C" unsigned int pcParitySeed(unsigned int seed) { return g_trace != nullptr ? kSeed : seed; }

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

extern "C" void ParityPrint(const char* line) {
  std::fputs(line, g_trace);
  if (std::strcmp(line, "PT END\n") == 0) {
    std::fclose(g_trace);
    std::fflush(nullptr);
    std::_Exit(0);
  }
}

extern "C" int ParityEvery(void) { return g_every; }

extern "C" int ParityLength(void) { return g_length; }

extern "C" int ParityGoto(int update, float* place) {
  for (const auto& p : g_places) {
    if (static_cast<int>(p[0]) == update) {
      std::copy(p.begin() + 1, p.end(), place);
    }
  }
  return !g_places.empty();
}
