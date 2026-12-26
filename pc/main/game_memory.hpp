#pragma once

#include <dolphin/types.h>

#include <cstdint>

namespace pc {

// The GameCube has 24 MB. The game's objects hold 64-bit pointers here, so its heap needs more.
constexpr u32 kGameMemory = 64u * 1024 * 1024;

// Where game memory goes, the same every run (game_memory.cpp).
constexpr uintptr_t kGameMemoryAddress = 0x6D6F00000000;

// OSInit for a process that has its game memory already. After aurora_initialize.
void initOS();

}  // namespace pc
