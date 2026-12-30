// The keys the prompts draw: this game's own typewriter key, gold with brown letters, cut at start-up from the player's
// disc (the name-entry screen's keyboard, Keyboard_OFF.gsh in DATA/SHELL/shell.viv), so the port ships no art. If it
// can't be read, the port's own keycaps show instead, and the log says why. The way it is done is the Frontline port's.
#pragma once

#include "keycaps.hpp"

#include <cstddef>
#include <cstdint>

namespace pc {

// After the disc is open, before the prompts are made. True if the game's keys are in use.
bool loadGameKeys();

// The parts, apart from the disc. A picture of the front end's (.gsh): 8 bits a pixel, in 8x4 tiles, with a palette.
bool decodeShellPicture(const uint8_t* file, size_t size, keycaps::Image* out);
// The key, from the keyboard's picture: its "." key, which is nearly blank.
bool cutGameKey(const keycaps::Image& keyboard, keycaps::GameKeyArt* art);

}  // namespace pc
