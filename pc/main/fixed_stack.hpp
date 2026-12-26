// A stack for the game's main thread at an address that no run changes, for tests that compare game memory
// (fingerprint.hpp).
#pragma once

#include <cstdint>

namespace pc {

// The upper half of every address on that stack. The game leaves such addresses in memory it doesn't clear, and text
// written over the lower half leaves the upper one. Windows picks a stack's address at random, and low enough for a
// pair of small numbers to pass for one.
constexpr uint32_t kFixedStackHigh = 0x5A5A;

void useFixedStack();

// Calls run on that stack after useFixedStack(), and on the caller's without it.
void callOnFixedStack(void (*run)());

// Before a switch from that stack to another fiber that doesn't come back: gives the thread its own stack's bounds.
void leaveFixedStack();

}  // namespace pc
