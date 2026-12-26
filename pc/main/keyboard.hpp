// The controller in port 1: an idle one when none is connected, or the one --press scripts.
#pragma once

#include <string>

namespace pc {
void updateKeyboardPad(int frame);

// What to press at given frames, as FRAME:BUTTON,... (the --press option): a controller's button, key=NAME for a key or
// mouse button of bindings.ini, or mousex=N and mousey=N. False if the list is malformed. Replaces the real input.
bool setScriptedPresses(const std::string& list);
bool scriptedInput();
}
