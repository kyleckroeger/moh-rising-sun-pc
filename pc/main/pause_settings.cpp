#include "pause_settings.hpp"

#include "menu_mouse.hpp"
#include "settings_overlay.hpp"

#include <pc/pause_settings.h>

#include <algorithm>
#include <cstring>
#include <utility>

namespace pc {
namespace {

constexpr char kPage[] = "Preferences";
constexpr char kAbove[] = "HUD button";  // the page's last button, a text
constexpr char kOther[] = "Audio button";
constexpr int kUp = 114, kDown = 115, kLeft = 116, kRight = 117, kAccept = 119;  // the game's keys (bindings.cpp)
constexpr int kMoveSound = 10, kAcceptSound = 11;  // PackageHandler::HandleSoundEvent's Button_Highlight and _Accept

const void* g_above = nullptr;  // drawn in this frame
s32 g_aboveColor[4]{};
s32 g_otherColor[4]{};  // a button's that isn't selected
bool g_shown = false;   // drawn in the last frame
bool g_selected = false;
int g_sound = -1;
bool g_taken[256]{};  // presses taken: held back until they are let go
float g_box[4]{};

bool open() { return g_shown && menuOnTop(kPage); }

void select(bool on) {
  if (g_selected != on) {
    g_selected = on;
    g_sound = kMoveSound;
  }
}

}  // namespace

bool pauseSettingsPage() { return open(); }

void pauseSettingsKeys(unsigned char* down) {
  static bool before[256]{};
  const bool here = open();
  if (!here) {
    g_selected = false;
  }
  for (const int key : {kUp, kDown, kLeft, kRight, kAccept}) {
    const bool now = down[key] != 0;
    const bool pressed = now && !before[key];
    before[key] = now;
    if (!now) {
      g_taken[key] = false;
      continue;
    }
    if (pressed && here) {
      if (key == kDown && !g_selected && menuCurrent(kAbove)) {
        select(true);
        g_taken[key] = true;
      } else if (g_selected && (key == kUp || key == kDown)) {
        // Above it is the button the game has selected, unless the pointer came here from another: then that one goes on.
        if (key == kUp) {
          select(false);
        }
        g_taken[key] = key == kDown || menuCurrent(kAbove);
      } else if (g_selected && key == kAccept) {
        g_taken[key] = true;
        g_sound = kAcceptSound;
        openOverlay();
      } else {
        g_selected = false;  // to another page
      }
    }
    if (g_taken[key]) {
      down[key] = 0;
    }
  }
}

bool pointPauseSettings(float x, float y, bool onButton) {
  if (!open()) {
    return false;
  }
  const bool on = !onButton && x >= g_box[0] && x <= g_box[2] && y >= g_box[1] && y <= g_box[3];
  if (on) {
    select(true);
  } else if (onButton && g_selected) {
    select(false);
  }
  return on;
}

void rebootPauseSettings() {
  g_above = nullptr;
  g_shown = g_selected = false;
  g_sound = -1;
}

}  // namespace pc

using namespace pc;

extern "C" void pcPauseTextColor(const void* object, const char* name, s32 color[4]) {
  if (name == nullptr || !menuOnTop(kPage)) {
    return;
  }
  if (std::strcmp(name, kOther) == 0 && !menuCurrent(kOther)) {
    std::copy_n(color, 4, g_otherColor);
  } else if (std::strcmp(name, "Controller Layout button") == 0 && !menuCurrent(name)) {
    std::copy_n(color, 4, g_otherColor);
  } else if (std::strcmp(name, kAbove) == 0) {
    g_above = object;
    std::copy_n(color, 4, g_aboveColor);
  }
  if (g_selected && menuCurrent(name)) {
    const s32 alpha = color[3];
    std::copy_n(g_otherColor, 4, color);
    color[3] = alpha;
  }
}

extern "C" BOOL pcPauseSettingsItem(const char* package, const void** above, s32 color[4]) {
  if (package == nullptr || std::strcmp(package, "Preferences.fng") != 0) {
    return FALSE;
  }
  *above = std::exchange(g_above, nullptr);
  g_shown = *above != nullptr && g_aboveColor[3] > 0;
  if (!g_shown) {
    return FALSE;
  }
  constexpr s32 kLit[3] = {255, 214, 0};  // about the brightest of the selected button's pulse
  std::copy_n(g_selected ? kLit : g_otherColor, 3, color);
  color[3] = g_aboveColor[3];
  return TRUE;
}

extern "C" void pcPauseSettingsDrawn(f32 x0, f32 y0, f32 x1, f32 y1) {
  g_box[0] = x0;
  g_box[1] = y0;
  g_box[2] = x1;
  g_box[3] = y1;
}

extern "C" int pcPauseSettingsSound(void) { return std::exchange(g_sound, -1); }
