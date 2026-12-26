// Game memory (MEM1), made before Aurora starts.
//
// Aurora's own MEM1 wouldn't do: it is only 16-byte aligned. The game aligns addresses to 32 bytes and more, both as
// pointers and as 32-bit offsets from MEM1's start (pc/game_types.h), and the two agree only if the start is aligned
// itself. A constructor makes it, so that it's there for any code that asks for the arena before main().
//
// It goes at the same address every run, where the system lets it, so that two runs can be compared byte by byte.

#include "game_memory.hpp"

#include <aurora/aurora.h>
#include <dolphin/os.h>

#include <cstdint>
#include <cstdlib>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

extern "C" unsigned int pcGameMemorySize;

// Aurora's, from lib/internal.hpp and lib/dolphin/os/internal.hpp.
namespace aurora {
extern AuroraConfig g_config;
}
extern void* MEM1Start;
extern void* MEM1End;
void AuroraInitArena();

namespace {

constexpr uintptr_t kAlignment = 64 * 1024;
static_assert(pc::kGameMemoryAddress % kAlignment == 0);

bool g_watched = false;

__attribute__((constructor(102))) void createGameMemory() {
  // Zeroed, like calloc's.
  void* block = VirtualAlloc(reinterpret_cast<void*>(pc::kGameMemoryAddress), pc::kGameMemory,
                             MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
  g_watched = block != nullptr;
  if (block == nullptr) {
    block = std::calloc(1, pc::kGameMemory + kAlignment);
  }
  if (block == nullptr) {
    std::abort();
  }
  const uintptr_t start = (reinterpret_cast<uintptr_t>(block) + kAlignment - 1) & ~(kAlignment - 1);
  OSBaseAddress = start;
  MEM1Start = reinterpret_cast<void*>(start);
  MEM1End = reinterpret_cast<void*>(start + pc::kGameMemory);
  pcGameMemorySize = pc::kGameMemory;
  AuroraInitArena();
}

}  // namespace

namespace pc {

bool gameMemoryWriteWatched() { return g_watched; }

bool takeWrittenPages(std::vector<u32>& pages) {
  static std::vector<void*> addresses(kGameMemoryPages);
  pages.clear();
  if (!g_watched) {
    return false;
  }
  ULONG_PTR count = addresses.size();
  DWORD pageSize = 0;
  auto* memory = reinterpret_cast<unsigned char*>(OSBaseAddress);
  if (GetWriteWatch(WRITE_WATCH_FLAG_RESET, memory, kGameMemory, addresses.data(), &count, &pageSize) != 0) {
    return false;
  }
  for (ULONG_PTR i = 0; i < count; ++i) {
    pages.push_back(static_cast<u32>((static_cast<unsigned char*>(addresses[i]) - memory) / kGameMemoryPage));
  }
  return true;
}

void initOS() {
  // A size of 0 makes OSInit keep the MEM1 above; it resets the arena.
  void* lo = OSGetArenaLo();
  void* hi = OSGetArenaHi();
  aurora::g_config.mem1Size = 0;
  OSInit();
  aurora::g_config.mem1Size = kGameMemory;
  OSSetArenaLo(lo);
  OSSetArenaHi(hi);
  static_cast<OSBootInfo*>(MEM1Start)->memorySize = kGameMemory;
}

}  // namespace pc
