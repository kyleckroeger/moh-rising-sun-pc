// The mouse in the game's menus (pc/menu_mouse.h).
#pragma once

#include <SDL3/SDL_video.h>

#include <string>

namespace pc {

// Follows the pointer over the window; null: only a scripted one.
void initMenuMouse(SDL_Window* window);
// The in-place restart (inplace_restart.hpp).
void rebootMenuMouse();

// A scripted pointer (--press FRAME:point=X/Y), in the game's 640x448.
void pointMenuMouse(float x, float y);

// The game's menu key the left button presses in this input update (once an update, outside play), or 0.
int menuMouseKey(bool down);

// Whether a menu (its package, without ".fng") has had the pad yet, for scripts.
bool menuSeen(const std::string& name);

// Whether a menu (as above) is up and has the pad, with none on top of it.
bool menuOnTop(const std::string& name);

// The screen for typing a name is up: a picture of a keyboard, its keys buttons named after what they type.
bool menuKeyboard();

// Types a key of it, by its button's name: "A", "7", ".", "@", "__" (space), "BACKSPACE" or "SEND" (done).
void typeMenuKey(const std::string& name);

}  // namespace pc
