// The replaced one-shot sound banks (pc/old_banks.h). Only the game's thread comes here.
#include "old_banks.hpp"

#include <pc/old_banks.h>
#include <pc/parity.h>

#include <array>
#include <cstddef>
#include <vector>

extern "C" int SNDbankremove(int bank);
extern "C" void SNDSYS_entercritical(void);
extern "C" void SNDSYS_leavecritical(void);
int SNDARAM_alloc(int size);
void SNDARAM_free(unsigned int address);

namespace {

// Of the sounds that are placed near a swap, one bank covers three in four and five all but a few that are six or more
// swaps behind. The library has room for eight banks: the level's own, the current one and these.
constexpr size_t kKept = 5;
constexpr int kRoom = 0x180000;  // more than any one-shot bank's samples, which are 0.94 MB at most

struct Bank {
  int id;
  int handle;
  void* memory;  // its header's
};

std::vector<Bank> g_kept;  // the latest first
void* g_memory = nullptr;  // the current bank's header's
int g_age = -1;            // where a sound is being looked for
alignas(32) std::array<std::array<unsigned char, PC_OLD_BANKS_HEADER>, kKept> g_spare;

bool isUsed(const void* memory) {
  for (const Bank& b : g_kept) {
    if (b.memory == memory) {
      return true;
    }
  }
  return false;
}

// The sound memory is shared with the level's own bank and the streams.
bool hasRoom() {
  SNDSYS_entercritical();
  const int at = SNDARAM_alloc(kRoom);
  if (at != 0) {
    SNDARAM_free(static_cast<unsigned int>(at));
  }
  SNDSYS_leavecritical();
  return at != 0;
}

void dropOldest() {
  SNDbankremove(g_kept.back().handle);
  g_kept.pop_back();
}

}  // namespace

extern "C" int pcOldBanksSwap(int id, int handle, int next, BOOL* kept) {
  *kept = pcParityVsyncs() == 0;
  if (!*kept) {
    return -1;
  }
  int found = -1;
  void* memory = nullptr;
  for (size_t i = 0; i < g_kept.size(); ++i) {
    if (g_kept[i].id == next) {
      found = g_kept[i].handle;
      memory = g_kept[i].memory;
      g_kept.erase(g_kept.begin() + static_cast<std::ptrdiff_t>(i));
      break;
    }
  }
  g_kept.insert(g_kept.begin(), {id, handle, g_memory});
  g_memory = memory;
  while (g_kept.size() > kKept || (found < 0 && !g_kept.empty() && !hasRoom())) {
    dropOldest();
  }
  return found;
}

extern "C" void* pcOldBanksMemory(void* own) {
  g_memory = own;
  for (size_t i = 0; isUsed(g_memory); ++i) {
    g_memory = g_spare[i].data();  // one more than can be in use, with `own`
  }
  return g_memory;
}

extern "C" void pcOldBanksDrop(void) {
  while (!g_kept.empty()) {
    dropOldest();
  }
}

extern "C" BOOL pcOldBanksLook(int age) {
  g_age = age >= 0 && static_cast<size_t>(age) < g_kept.size() ? age : -1;
  return g_age >= 0;
}

extern "C" BOOL pcOldBanksLooking(void) { return g_age >= 0; }

extern "C" int pcOldBanksId(void) { return g_age >= 0 ? g_kept[static_cast<size_t>(g_age)].id : -1; }

extern "C" int pcOldBanksHandle(unsigned int mask, int* skipped) {
  const int id = pcOldBanksId();
  if (id < 1 || id > 30 || (mask & (1u << (id - 1))) == 0) {
    return -12;
  }
  *skipped += __builtin_popcount(mask & ((1u << (id - 1)) - 1));
  return g_kept[static_cast<size_t>(g_age)].handle;
}

void pc::rebootOldBanks() {
  g_kept.clear();
  g_memory = nullptr;
  g_age = -1;
}
