// Pausing the game when its window loses focus (Alt+Tab, another window clicked) or the settings overlay opens.
//
// While the player is in play, the pause key is pressed for them (pcInputKeys, bindings.cpp), so the game's own pause
// screen opens where START would open it. Elsewhere nothing happens; a pause still owed when play starts again is
// taken then. Getting focus back cancels it, and the pause screen stays up until the player closes it.
#pragma once

#include <SDL3/SDL_video.h>

namespace pc {

// Watches window for focus loss. Not for scripted, --lockstep or --headless runs.
void initFocusPause(SDL_Window* window);

// The settings overlay: the game is owed a pause, and takes one owed and not yet taken back.
void owePause();
void cancelPause();
bool pauseOwed();

// Whether losing focus pauses, from now on (settings: pause_on_focus_loss).
void setFocusPause(bool on);

}  // namespace pc
