// Button prompts that follow the input device (pc/prompts.h). From the Frontline port (bc840d8), for this game's menus.
#pragma once

#include <string>

namespace pc {

// Follows which device was used last, with a window. A test run's inputs are the keyboard's.
void initPrompts(bool watchDevices);

// settings.ini's button_prompts: "auto" (the device used last), "keyboard" or "gamecube".
void setPromptStyle(const std::string& style);
// The in-place restart (inplace_restart.hpp).
void rebootPrompts();

// Whether the prompts show the keyboard and mouse now.
bool keyboardPrompts();

// Prints the lines of a file that name buttons, each with what the keyboard's prompts show instead. For tests.
void printPromptTexts(const std::string& file);

}  // namespace pc
