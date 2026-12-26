#include "keyboard.hpp"

#include "bindings.hpp"
#include "mouse.hpp"
#include "settings_overlay.hpp"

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

// "mousex=N" or "mousey=N", N a signed number of counts.
bool parseMouseMove(const std::string& what, int frame) {
  const bool x = what.rfind("mousex=", 0) == 0;
  if (!x && what.rfind("mousey=", 0) != 0) {
    return false;
  }
  char* end = nullptr;
  const double counts = std::strtod(what.c_str() + 7, &end);
  if (end == what.c_str() + 7 || *end != '\0') {
    return false;
  }
  g_mouseMoves.push_back({frame, x ? counts : 0.0, x ? 0.0 : counts});
  return true;
}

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
    char* rest = nullptr;
    const long frame = std::strtol(item.c_str(), &rest, 10);
    if (rest == item.c_str() || frame < 0) {
      return false;
    }
    int frames = kPressFrames;
    if (*rest == '-') {  // FROM-TO: held from FROM through TO
      frames = static_cast<int>(std::strtol(rest + 1, &rest, 10) - frame + 1);
    }
    if (*rest != ':' || frames <= 0) {
      return false;
    }
    g_scripted = true;
    const std::string what = rest + 1;
    if (parseMouseMove(what, static_cast<int>(frame))) {
      continue;
    }
    if (what.rfind("ui=", 0) == 0) {  // the settings overlay's, not the game's
      if (!addOverlayScript(static_cast<int>(frame), what.substr(3))) {
        return false;
      }
      continue;
    }
    if (what.rfind("key=", 0) == 0) {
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
  for (const MouseMove& move : g_mouseMoves) {
    if (move.frame > g_mouseDone && move.frame <= frame) {
      addScriptedMouseMotion(move.x, move.y);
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
    PADSetVirtualStatus(0, &pad);
    return;
  }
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
