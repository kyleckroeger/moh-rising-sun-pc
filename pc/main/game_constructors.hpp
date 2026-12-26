#pragma once

namespace pc {

// Runs the game's static constructors, in the original's order. Once, on the game's thread, after the SDK is up.
void runGameConstructors();

}  // namespace pc
