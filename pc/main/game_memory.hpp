#pragma once

#include <dolphin/types.h>

#include <cstdint>
#include <vector>

namespace pc {

// The GameCube has 24 MB. The game's objects hold 64-bit pointers here, so its heap needs more.
constexpr u32 kGameMemory = 64u * 1024 * 1024;

// Where game memory goes, the same every run (game_memory.cpp).
constexpr uintptr_t kGameMemoryAddress = 0x6D6F00000000;

// Whether Windows tracks writes to game memory (GetWriteWatch), for the wide pass's roll back (wide_pass.cpp).
bool gameMemoryWriteWatched();

constexpr u32 kGameMemoryPage = 4096;
constexpr u32 kGameMemoryPages = kGameMemory / kGameMemoryPage;

// The pages of game memory written (by any thread) since the last call, by index, in order. False if
// Windows couldn't say: then count every page as written.
bool takeWrittenPages(std::vector<u32>& pages);

// OSInit for a process that has its game memory already. After aurora_initialize.
void initOS();

}  // namespace pc
