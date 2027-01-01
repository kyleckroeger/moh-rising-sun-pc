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

// The open list of an option's values takes the keys: up, down, left, right, accept and back. `down` is by the game's.
void menuListKeys(unsigned char* down);
// Whether one is open: a controller's buttons come through pcInputKeys then, as keys do.
bool menuListOpen();

// Moves the pointer over every button of the menu on top, one after another, and prints for each whether that chose it
// and nothing else, with one sound at most.
void sweepMenu();

// Whether a menu (its package, without ".fng") has had the pad yet, for scripts.
bool menuSeen(const std::string& name);

// Whether a menu (as above) is up and has the pad, with none on top of it.
bool menuOnTop(const std::string& name);

// The screen for typing a name is up: a picture of a keyboard, its keys buttons named after what they type.
bool menuKeyboard();
// The text drawn on the line at y whose object's name has this in it, or empty.
std::string menuTextOnLine(const std::string& named, float y);
// Whether the package on top has the button of this name selected.
bool menuCurrent(const std::string& name);

// Types a key of it, by its button's name: "A", "7", ".", "@", "__" (space), "BACKSPACE" or "SEND" (done).
void typeMenuKey(const std::string& name);

}  // namespace pc
