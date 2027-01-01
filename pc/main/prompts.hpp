// Button prompts that follow the input device (pc/prompts.h). From the Frontline port (bc840d8), for this game's menus.
#pragma once

#include <string>

namespace pc {

// --prompts, for tests: "auto" (the device used last: pad_devices.hpp), "keyboard" or "gamecube".
void setPromptStyle(const std::string& style);
// settings.ini's button_prompts: whether the hints that name a button show during play (pcPromptHidden).
void setPromptHints(bool on);
// The in-place restart (inplace_restart.hpp).
void rebootPrompts();

// Whether the prompts show the keyboard and mouse now, not a controller.
bool keyboardPrompts();

// Prints the lines of a file that name buttons, each with what the keyboard's prompts show instead. For tests.
void printPromptTexts(const std::string& file);

}  // namespace pc
