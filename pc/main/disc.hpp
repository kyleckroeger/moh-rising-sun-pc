// The game's two discs: finding the images, and changing from one to the other.
#pragma once

#include "options.hpp"

namespace pc {

// Opens disc 1, or leaves with a message.
void openFirstDisc(const Options& options);
// The in-place restart (inplace_restart.hpp): the program finds disc 1, as in a new process.
void rebootDisc();

// The image of the disc that is in.
std::string currentDisc();

// Whether there is an image for disc 2; and asking the player for it (a file dialog).
bool secondDiscKnown();
void chooseSecondDisc();

}  // namespace pc
