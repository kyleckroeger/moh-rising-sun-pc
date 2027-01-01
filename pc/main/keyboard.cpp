#include "keyboard.hpp"

#include "menu_mouse.hpp"

#include "bindings.hpp"
#include "mouse.hpp"
#include "settings_overlay.hpp"
#include "pad_devices.hpp"
#include "pad_play.hpp"

#include <dolphin/pad.h>

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace pc {
namespace {

// The game scales sticks by 1.76 into a signed byte, so more than 72 wraps.
constexpr s8 kStick = 72;

struct Press {
  int frame;
  int frames;
  u16 button;
  s8 moveX, moveY, lookX, lookY;
};

struct Name {
  const char* name;
  u16 button;
  s8 moveX = 0, moveY = 0, lookX = 0, lookY = 0;
};

constexpr Name kNames[] = {
    {"start", PAD_BUTTON_START}, {"a", PAD_BUTTON_A},       {"b", PAD_BUTTON_B},       {"x", PAD_BUTTON_X},
    {"y", PAD_BUTTON_Y},         {"z", PAD_TRIGGER_Z},      {"l", PAD_TRIGGER_L},      {"r", PAD_TRIGGER_R},
    {"up", PAD_BUTTON_UP},       {"down", PAD_BUTTON_DOWN}, {"left", PAD_BUTTON_LEFT}, {"right", PAD_BUTTON_RIGHT},
    {"forward", 0, 0, kStick},   {"back", 0, 0, -kStick},   {"strafeleft", 0, -kStick},    {"straferight", 0, kStick},
    {"lookup", 0, 0, 0, 0, kStick},                         {"lookdown", 0, 0, 0, 0, -kStick},
    {"lookleft", 0, 0, 0, -kStick},                         {"lookright", 0, 0, 0, kStick},
};

constexpr int kPressFrames = 6;

std::vector<Press> g_presses;
bool g_scripted = false;

// Scripted mouse motion, in counts, all of it at its frame.
struct MouseMove {
  int frame;
  double x, y;
};
std::vector<MouseMove> g_mouseMoves;
int g_mouseDone = -1;  // moves up to this frame have been made

// "mousex=N" or "mousey=N", N a signed number of counts, for each frame of a range.
bool parseMouseMove(const std::string& what, int frame, int frames) {
  const bool x = what.rfind("mousex=", 0) == 0;
  if (!x && what.rfind("mousey=", 0) != 0) {
    return false;
  }
  char* end = nullptr;
  const double counts = std::strtod(what.c_str() + 7, &end);
  if (end == what.c_str() + 7 || *end != '\0') {
    return false;
  }
  for (int i = 0; i < frames; ++i) {
    g_mouseMoves.push_back({frame + i, x ? counts : 0.0, x ? 0.0 : counts});
  }
  return true;
}

struct AfterMenu {
  std::string menu, item;
};
std::vector<AfterMenu> g_afterMenu;

// The presses that wait for a menu get their frames once it is there.
void startAfterMenu(int frame) {
  for (size_t i = 0; i < g_afterMenu.size();) {
    if (!menuSeen(g_afterMenu[i].menu)) {
      ++i;
      continue;
    }
    const std::string item = g_afterMenu[i].item;
    g_afterMenu.erase(g_afterMenu.begin() + static_cast<std::ptrdiff_t>(i));
    char* rest = nullptr;
    long at = std::strtol(item.c_str(), &rest, 10) + frame;
    std::string placed = std::to_string(at);
    if (*rest == '-') {
      placed += "-" + std::to_string(std::strtol(rest + 1, &rest, 10) + frame);
    }
    if (!setScriptedPresses(placed + rest)) {
      std::fprintf(stderr, "--press: %s: not understood\n", item.c_str());
    }
  }
}

struct Point {
  int frame;
  float x, y;
};
std::vector<Point> g_points;
std::vector<int> g_sweeps;

}  // namespace

bool setScriptedPresses(const std::string& list) {
  size_t at = 0;
  while (at < list.size()) {
    size_t end = list.find(',', at);
    if (end == std::string::npos) {
      end = list.size();
    }
    const std::string item = list.substr(at, end - at);
    at = end + 1;
    if (item.rfind('@', 0) == 0) {  // @MENU+N:... : N frames after the menu first has the pad
      const size_t plus = item.find('+');
      if (plus == std::string::npos) {
        return false;
      }
      g_scripted = true;
      g_afterMenu.push_back({item.substr(1, plus - 1), item.substr(plus + 1)});
      continue;
    }
    char* rest = nullptr;
    const long frame = std::strtol(item.c_str(), &rest, 10);
    if (rest == item.c_str() || frame < 0) {
      return false;
    }
    int frames = kPressFrames;
    const bool range = *rest == '-';
    if (range) {  // FROM-TO: held from FROM through TO
      frames = static_cast<int>(std::strtol(rest + 1, &rest, 10) - frame + 1);
    }
    if (*rest != ':' || frames <= 0) {
      return false;
    }
    g_scripted = true;
    const std::string what = rest + 1;
    if (parseMouseMove(what, static_cast<int>(frame), range ? frames : 1)) {
      noteScriptedKeyboard(static_cast<int>(frame));
      continue;
    }
    if (what.rfind("ui=", 0) == 0) {  // the settings overlay's, not the game's
      if (!addOverlayScript(static_cast<int>(frame), what.substr(3))) {
        return false;
      }
      continue;
    }
    if (what.rfind("point=", 0) == 0) {  // the menus' pointer, in the game's 640x448
      float x = 0.0f, y = 0.0f;
      if (std::sscanf(what.c_str() + 6, "%f/%f", &x, &y) != 2) {
        return false;
      }
      g_points.push_back({static_cast<int>(frame), x, y});
      continue;
    }
    if (what == "sweep") {  // the pointer goes over every button of the menu
      g_sweeps.push_back(static_cast<int>(frame));
      continue;
    }
    if (what.rfind("pad=", 0) == 0) {
      if (!addPadScript(static_cast<int>(frame), frames, what)) {
        return false;
      }
      continue;
    }
    if (what.rfind("key=", 0) == 0) {
      noteScriptedKeyboard(static_cast<int>(frame));
      if (!addScriptedKey(static_cast<int>(frame), frames, what.substr(4))) {
        return false;
      }
      continue;
    }
    const Name* found = nullptr;
    for (const Name& name : kNames) {
      if (name.name == std::string(rest + 1)) {
        found = &name;
      }
    }
    if (found == nullptr) {
      return false;
    }
    g_presses.push_back({static_cast<int>(frame), frames, found->button, found->moveX, found->moveY, found->lookX,
                         found->lookY});
  }
  return true;
}

bool scriptedInput() { return g_scripted; }

void updateKeyboardPad(int frame) {
  setBindingsFrame(frame);
  startAfterMenu(frame);
  for (const MouseMove& move : g_mouseMoves) {
    if (move.frame > g_mouseDone && move.frame <= frame) {
      addScriptedMouseMotion(move.x, move.y);
    }
  }
  for (const Point& point : g_points) {
    if (point.frame > g_mouseDone && point.frame <= frame) {
      pointMenuMouse(point.x, point.y);
    }
  }
  for (const int sweep : g_sweeps) {
    if (sweep > g_mouseDone && sweep <= frame) {
      sweepMenu();
    }
  }
  g_mouseDone = std::max(g_mouseDone, frame);
  if (g_scripted) {
    PADStatus pad{};
    for (const Press& press : g_presses) {
      if (frame >= press.frame && frame < press.frame + press.frames) {
        pad.button |= press.button;
        pad.stickX = static_cast<s8>(std::clamp(pad.stickX + press.moveX, -128, 127));  // presses can overlap
        pad.stickY = static_cast<s8>(std::clamp(pad.stickY + press.moveY, -128, 127));
        pad.substickX = static_cast<s8>(std::clamp(pad.substickX + press.lookX, -128, 127));
        pad.substickY = static_cast<s8>(std::clamp(pad.substickY + press.lookY, -128, 127));
      }
    }
    pad.triggerLeft = (pad.button & PAD_TRIGGER_L) ? 255 : 0;
    pad.triggerRight = (pad.button & PAD_TRIGGER_R) ? 255 : 0;
    pad.err = PAD_ERR_NONE;
    // A test's virtual controller (pad_devices.hpp) reaches the game while the script's own pad is idle.
    if (virtualPadAttached() && pad.button == 0 && pad.stickX == 0 && pad.stickY == 0 && pad.substickX == 0 &&
        pad.substickY == 0) {
      setPadReachesGame(true);
      PADClearVirtualStatus(0);
      return;
    }
    setPadReachesGame(false);
    PADSetVirtualStatus(0, &pad);
    return;
  }
  setPadReachesGame(PADCount() != 0);
  if (PADCount() != 0) {
    PADClearVirtualStatus(0);
    return;
  }
  // No controller: an idle one stands in, so the game finds one in port 1. The keyboard and mouse drive the game's
  // actions through their bindings (bindings.cpp).
  PADStatus pad{};
  pad.err = PAD_ERR_NONE;
  PADSetVirtualStatus(0, &pad);
}

}  // namespace pc
