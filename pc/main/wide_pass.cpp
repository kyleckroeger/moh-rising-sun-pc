// The wide pass: complete edges on a wider screen without changing the game (pc/widescreen.h). From the Frontline port
// (bc840d8).
//
// With aspect = fill, Aurora widens every projection (Hor+), but the game culls for its own 4:3 view, so objects
// beside it are missing at the sides. The game's culling can't simply be widened: drawing poses skeletons, which game
// logic reads, and may take random numbers. So each frame, before the game's own scene draw (mainloop.cpp's
// Gameloop_Draw):
//
// 1. Game memory's state is taken: every page written since the last pass is copied into a shadow (Windows' write
//    watch says which), and the game's globals are copied whole. The OS stops delivering interrupts and switching
//    threads (pcOSSandboxBegin), and GX state is saved (AuroraGXSandboxBegin).
// 2. The scene is drawn culled for the whole screen: that is the picture shown.
// 3. Aurora finishes processing it, and every page the pass wrote is copied back from the shadow, the globals too,
//    the texture objects kept outside game memory (pc/gx_data.h) and GX state are put back, and interrupts the pass
//    posted are dropped. Game memory is again exactly as before it.
// 4. The game then draws its own scene as on the GameCube, with Aurora leaving its draws out (AuroraSetDiscardDraws).
//    Its writes to game memory are the GameCube's. The 2D that follows is shown over the pass.
//
// Reads from the disc that are under way write game memory from another thread at any moment: their bytes are left
// as they are, for every read the game hasn't yet seen end (pcDVDReadsUnderWay), noted before the pages are taken.
#include "wide_pass.hpp"

#include "game_memory.hpp"

#include <dolphin/gx/GXAurora.h>
#include <dolphin/os.h>
#include <pc/game_types.h>
#include <pc/gx_data.h>
#include <pc/os.h>
#include <pc/widescreen.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

extern "C" void pcDVDReadsUnderWay(void (*range)(void* context, void* addr, s32 length), void* context);  // sdk/dvd

namespace {

bool g_enabled = false;   // not --wide-pass off; the pass runs only while aspect = fill widens the view
bool g_failed = false;    // game memory isn't write-watched: the pass can't run
unsigned char* g_shadow = nullptr;  // game memory as of the last pass's start, for the pages written since
bool g_shadowFull = false;
std::vector<unsigned char> g_gdata;
std::vector<unsigned char> g_gbss;
std::vector<u32> g_pages;
std::vector<std::pair<uintptr_t, uintptr_t>> g_underWay;  // disc reads' [start, end)
int g_violations = 0;

// The frame's statistics (--wide-stats).
pc::WidePassStats g_stats;
std::FILE* g_statsFile = nullptr;
float g_margin = 1.0f;
std::string g_dumpPath;
int g_dumpMemory = 0;
LARGE_INTEGER g_frequency;

double microseconds(const LARGE_INTEGER& from) {
  LARGE_INTEGER now;
  QueryPerformanceCounter(&now);
  return static_cast<double>(now.QuadPart - from.QuadPart) * 1e6 / static_cast<double>(g_frequency.QuadPart);
}

LARGE_INTEGER g_begin;
LARGE_INTEGER g_drawStart;

unsigned char* memory() { return reinterpret_cast<unsigned char*>(OSBaseAddress); }

// All of game memory in a number, to compare runs with and without the pass. Pointers to the host's heap and to thread
// stacks differ from run to run. Their upper half is under 0x400, so a word before such a number is left out, and the
// number counts as 1: the same rule in every run, at the price of not seeing changes there (--dump-memory shows them).
u64 hashMemory() {
  const auto* words = reinterpret_cast<const u32*>(memory());
  constexpr size_t kWords = pc::kGameMemory / sizeof(u32);
  const auto upper = [](u32 word) { return word >= 1 && word < 0x400; };
  u64 h = 0xcbf29ce484222325;
  for (size_t i = 0; i < kWords; ++i) {
    const bool pointer = upper(words[i]) || (i + 1 < kWords && upper(words[i + 1]));
    h = (h ^ (pointer ? 1 : words[i])) * 0x100000001b3;
    h ^= h >> 29;
  }
  return h;
}

void noteUnderWay(void*, void* addr, s32 length) {
  const auto start = reinterpret_cast<uintptr_t>(addr);
  g_underWay.emplace_back(start, start + static_cast<uintptr_t>(length));
}

// Copies the page from `from` to `to`, leaving out the bytes of reads under way (they're the disc's).
void copyPage(u32 page, const unsigned char* from, unsigned char* to) {
  const uintptr_t start = reinterpret_cast<uintptr_t>(memory()) + uintptr_t{page} * pc::kGameMemoryPage;
  const uintptr_t end = start + pc::kGameMemoryPage;
  const size_t offset = size_t{page} * pc::kGameMemoryPage;
  uintptr_t at = start;
  for (const auto& [readStart, readEnd] : g_underWay) {
    if (readEnd <= start || readStart >= end) {
      continue;
    }
    // One read at most overlaps a page in practice; more are handled in address order only if sorted.
    if (readStart > at) {
      std::memcpy(to + offset + (at - start), from + offset + (at - start), readStart - at);
    }
    at = std::max(at, readEnd);
  }
  if (at < end) {
    std::memcpy(to + offset + (at - start), from + offset + (at - start), end - at);
  }
}

// Puts back `size` bytes at `to` from `from`, leaving out the bytes of reads under way: for the game's globals, which
// reads may be into too.
void copyGlobals(unsigned char* to, const unsigned char* from, size_t size) {
  const auto start = reinterpret_cast<uintptr_t>(to);
  const uintptr_t end = start + size;
  uintptr_t at = start;
  for (const auto& [readStart, readEnd] : g_underWay) {
    if (readEnd <= start || readStart >= end) {
      continue;
    }
    if (readStart > at) {
      std::memcpy(to + (at - start), from + (at - start), readStart - at);
    }
    at = std::max(at, readEnd);
  }
  if (at < end) {
    std::memcpy(to + (at - start), from + (at - start), end - at);
  }
}

}  // namespace

namespace pc {

void setWideMargin(float margin) { g_margin = margin; }

void initWidePass(bool enabled) {
  QueryPerformanceFrequency(&g_frequency);
  g_enabled = enabled;
  if (enabled && !gameMemoryWriteWatched()) {
    std::fprintf(stderr, "wide pass: game memory isn't write-watched, so the sides stay as the game culls them\n");
    g_failed = true;
  }
}

void setWidePass(bool enabled) { g_enabled = enabled; }

// The restart comes between frames, never inside a pass (Moh3.cpp). Game memory was put back wholesale, so the shadow
// is no longer what it was at any pass's start.
void rebootWidePass() {
  g_shadowFull = false;
  g_gdata.clear();
  g_gbss.clear();
  g_pages.clear();
  g_underWay.clear();
}

const WidePassStats& widePassStats() { return g_stats; }

void initWideStats(const std::string& path, int dumpMemory, bool append) {
  g_dumpPath = path + ".mem";
  g_dumpMemory = dumpMemory;
  if (path.empty()) {
    return;
  }
  g_statsFile = std::fopen(path.c_str(), append ? "a" : "w");
  if (g_statsFile == nullptr) {
    std::fprintf(stderr, "--wide-stats: can't write %s\n", path.c_str());
    return;
  }
  std::fprintf(g_statsFile,
               "frame,passes,pages_taken,pages_restored,"
               "violations,take_us,draw_us,drain_us,restore_us,total_us,memory\n");
}

void endWidePassFrame(int frame) {
  if (g_statsFile != nullptr && g_dumpMemory != 0 && frame == g_dumpMemory) {
    if (std::FILE* f = std::fopen(g_dumpPath.c_str(), "wb")) {
      std::fwrite(memory(), 1, kGameMemory, f);
      std::fclose(f);
    }
  }
  if (g_statsFile != nullptr) {
    std::fprintf(g_statsFile, "%d,%d,%d,%d,%d,%.0f,%.0f,%.0f,%.0f,%.0f,%016llx\n", frame, g_stats.passes, g_stats.pagesTaken, g_stats.pagesRestored, g_stats.violations,
                 g_stats.takeUs, g_stats.drawUs, g_stats.drainUs, g_stats.restoreUs, g_stats.totalUs,
                 static_cast<unsigned long long>(hashMemory()));
    std::fflush(g_statsFile);
  }
  g_stats = {};
}

}  // namespace pc

using namespace pc;

extern "C" {

s32 pcWideSceneDraw = 0;
BOOL pcWideTestSides = FALSE;

void pcWideCullScales(f32* x, f32* y) {
  // The window's shape against the game's 640x448: wider sees more to the sides, narrower more above and below.
  const float ratio = AuroraGetWideScale();
  *x = std::max(ratio, 1.f) * g_margin;
  *y = std::max(1.f / ratio, 1.f) * g_margin;
}

BOOL pcWidePassBegin(void) {
  if (!g_enabled || g_failed) {
    return FALSE;
  }
  f32 sx = 1.f;
  f32 sy = 1.f;
  pcWideCullScales(&sx, &sy);
  if (sx <= 1.0001f && sy <= 1.0001f) {
    return FALSE;  // the window has the game's shape: nothing more to see
  }
  if (!pcOSSandboxReady()) {
    return FALSE;  // another thread is inside a lock the drawing may need: this frame goes without
  }
  QueryPerformanceCounter(&g_begin);
  // 1. Game memory as it is now: the shadow takes the pages written since the last pass.
  unsigned char* mem = memory();
  if (g_shadow == nullptr) {
    g_shadow = static_cast<unsigned char*>(
        VirtualAlloc(nullptr, kGameMemory, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (g_shadow == nullptr) {
      g_failed = true;
      return FALSE;
    }
  }
  // The disc reads first: one that ends while the pages are taken has written some of its bytes after its page was
  // taken, and those must not be put back to what was there before (CCompartment::Init once found a streamed
  // compartment's chunk table half old that way). Until the pass ends, no new read can start.
  g_underWay.clear();
  pcDVDReadsUnderWay(noteUnderWay, nullptr);
  std::sort(g_underWay.begin(), g_underWay.end());
  if (!takeWrittenPages(g_pages) || !g_shadowFull) {
    std::memcpy(g_shadow, mem, kGameMemory);
    g_shadowFull = true;
    g_stats.pagesTaken += kGameMemoryPages;
  } else {
    for (const u32 page : g_pages) {
      std::memcpy(g_shadow + size_t{page} * kGameMemoryPage, mem + size_t{page} * kGameMemoryPage, kGameMemoryPage);
    }
    g_stats.pagesTaken += static_cast<int>(g_pages.size());
  }
  const GameGlobals& globals = gameGlobals();
  g_gdata.assign(globals.data, globals.data + globals.dataSize);
  g_gbss.assign(globals.bss, globals.bss + globals.bssSize);
  g_stats.takeUs += microseconds(g_begin);
  // The OS and GX.
  pcOSSandboxBegin();
  AuroraGXSandboxBegin();
  gxTexturesKeep();
  pcWideSceneDraw = 1;
  pcWideTestSides = FALSE;
  QueryPerformanceCounter(&g_drawStart);
  return TRUE;
}

void pcWidePassEnd(void) {
  g_stats.drawUs += microseconds(g_drawStart);
  pcWideSceneDraw = 2;
  // 3. Aurora finishes the pass (it reads game memory as it goes), then everything is put back.
  LARGE_INTEGER drain;
  QueryPerformanceCounter(&drain);
  AuroraGXSandboxEnd();
  gxTexturesPutBack();
  AuroraSetDiscardDraws(true);  // until the game's own scene is drawn (pcWideSceneDone)
  g_stats.drainUs += microseconds(drain);
  LARGE_INTEGER restore;
  QueryPerformanceCounter(&restore);
  unsigned char* mem = memory();
  if (!takeWrittenPages(g_pages)) {
    // Windows couldn't say what was written: put all of it back.
    g_pages.resize(kGameMemoryPages);
    for (u32 i = 0; i < kGameMemoryPages; ++i) {
      g_pages[i] = i;
    }
  }
  for (const u32 page : g_pages) {
    copyPage(page, g_shadow, mem);
  }
  // The disc's bytes in those pages are now in memory only: the shadow takes them too.
  if (!g_underWay.empty()) {
    for (const u32 page : g_pages) {
      const uintptr_t start = reinterpret_cast<uintptr_t>(mem) + uintptr_t{page} * kGameMemoryPage;
      for (const auto& [readStart, readEnd] : g_underWay) {
        const uintptr_t from = std::max(start, readStart);
        const uintptr_t to = std::min(start + kGameMemoryPage, readEnd);
        if (from < to) {
          std::memcpy(g_shadow + (from - reinterpret_cast<uintptr_t>(mem)), reinterpret_cast<void*>(from), to - from);
        }
      }
    }
  }
  g_stats.pagesRestored += static_cast<int>(g_pages.size());
  const GameGlobals& globals = gameGlobals();
  copyGlobals(static_cast<unsigned char*>(globals.data), g_gdata.data(), globals.dataSize);
  copyGlobals(static_cast<unsigned char*>(globals.bss), g_gbss.data(), globals.bssSize);
  const int violations = pcOSSandboxEnd();
  g_violations += violations;
  g_stats.violations += violations;
  g_stats.restoreUs += microseconds(restore);
  g_stats.totalUs += microseconds(g_begin);
  ++g_stats.passes;
}

void pcWideSceneDone(void) {
  if (pcWideSceneDraw == 2) {
    AuroraSetDiscardDraws(false);
  }
  pcWideSceneDraw = 0;
}

}  // extern "C"
