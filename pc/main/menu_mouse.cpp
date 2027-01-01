// The mouse in the game's menus (pc/menu_mouse.h).
//
// Each object's place is the box round everything it, or anything in it, drew in the last frame. A pointer coming onto
// a button chooses it; moving inside it, leaving it for empty space or not moving changes nothing, so the keys and the
// mouse don't fight. A click is one of the menus' own presses, by what it is on: A on a button; a hint's own button on a
// hint ("(X) CONFIRM"); the direction on an arrow; right on an option's value, which is a button made of two arrows. On a
// slider and on a pause screen's tab it is one press of left or right too, but the game then goes straight to the place
// under the pointer (pcMenuSliderValue, pcMenuSwitchPage), not through all those between. An option with many values
// (kListRows) opens a list of them, of which a click, or the keys, takes one. The right button goes back and the wheel
// goes up and down (bindings.cpp).
//
// Debug: PC_MENU_MOUSE_LOG=1 prints the buttons, their boxes and what the pointer chooses, as they change; 2 also
// everything drawn, at each click. --press FRAME:sweep (sweepMenu) goes over every button of a menu and prints what each
// move chose.

#include "menu_mouse.hpp"

#include "mouse.hpp"
#include "pause_settings.hpp"

#include "settings_overlay.hpp"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_mouse.h>
#include <pc/menu_mouse.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace pc {
namespace {

constexpr float kGameWidth = 640.0f;
constexpr float kGameHeight = 448.0f;
constexpr float kMargin = 3.0f;       // round a button, that still counts as on it
constexpr float kLeastAlpha = 0.05f;  // fainter than this isn't seen
// The game's keys in menus (FengInterface.cpp's padFlags).
constexpr int kKeySettings = -1;  // not the game's: opens the settings
constexpr int kKeyStart = 112;
constexpr int kKeyUp = 114;
constexpr int kKeyDown = 115;
constexpr int kKeyLeft = 116;
constexpr int kKeyRight = 117;
constexpr int kKeyBack = 118;
constexpr int kKeyAccept = 119;
constexpr int kKeyX = 120;
constexpr int kKeyY = 121;
constexpr int kMoveSound = 10, kAcceptSound = 11;  // PackageHandler::HandleSoundEvent's Button_Highlight and _Accept
constexpr float kSliderEnd = 2.0f;   // from the bar's end to the middle of a knob that is all the way there
constexpr int kSliderTries = 3;      // presses that don't bring the knob to the pointer, before it is left where it is
constexpr int kTabWait = 30;         // updates before a press that opened no page is tried again
constexpr int kTabTries = 3;
constexpr int kListMost = 100;        // values an option may have
constexpr int kListRowsMost = 12;     // in a column of the list
constexpr int kSweepWait = 5;         // updates for each button
constexpr int kGone = 4;              // draws after which menus that haven't updated are gone
constexpr int kContexts = 64;         // ShellManager::contexts

struct Box {
  float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
  std::string text;
  std::string name;  // the object's, if it was drawn itself
  void add(const Box& b) {
    x0 = std::min(x0, b.x0);
    y0 = std::min(y0, b.y0);
    x1 = std::max(x1, b.x1);
    y1 = std::max(y1, b.y1);
    if (!b.text.empty()) {
      text += (text.empty() ? "" : " | ") + b.text;
    }
  }
  bool has(float x, float y) const {
    return x >= x0 - kMargin && x <= x1 + kMargin && y >= y0 - kMargin && y <= y1 + kMargin;
  }
  float area() const { return (x1 - x0) * (y1 - y0); }
};

struct Button {
  const void* object;
  std::string name;
  bool current, accepts;
};

struct Package {
  const void* package;
  std::string name;
  std::vector<Button> buttons;
};

const bool g_log = std::getenv("PC_MENU_MOUSE_LOG") != nullptr;
SDL_Window* g_window = nullptr;

// Any thread, under the lock.
std::mutex g_lock;
float g_x = -1.0f, g_y = -1.0f;
unsigned g_moves = 0;

// The game thread's.
struct {
  const void* group;
  u32 parent;
} g_groups[kContexts];
using Boxes = std::unordered_map<const void*, Box>;
struct Drawn {
  Boxes boxes;
  int at = 0;  // g_draws then
};
std::unordered_map<const void*, Drawn> g_drawnBy;  // each engine's last frame
int g_draws = 0;
Boxes g_drawing, g_drawn;                         // the frame being drawn, and the last of the engine with the pad
const void *g_drawingEngine = nullptr, *g_engine = nullptr;
std::vector<Package> g_packages;  // those with the pad in this update, the last on top
const void* g_on = nullptr;     // the button the pointer is on
std::deque<std::string> g_typed;  // keys typed, not yet pressed
bool g_typeAccept = false;      // the button of one is the current one now: to press
int g_typeWait = 0;
bool g_clicked = false;         // chooses the button the pointer is on, moved or not, in the next update
bool g_clickedNow = false;
std::optional<float> g_slideTo;  // where the press of this update takes a slider
std::string g_switchTo;          // the page the next switch of pages opens instead
std::string g_firstPage;         // the pause screen's first page, as it was last open: it has a few names
std::unordered_set<std::string> g_seen;

// The options that open a list of their values: those with more than two, other than sliders. The ones with two go to the
// other value.
constexpr const char* kListRows[] = {
    "MapSelectionButton", "WeaponSelectionButton", "TimeSelectionButton", "KillSelectionButton",
    "CharacterSelectionButton", "Sound Format button",
    "Fire button", "Aim button", "Reload button", "Action button", "Change Weapon button", "Melee button", "Jump button",
    "Crouch button", "Throw Grenade button", "Analog stick button"};

// An object of the package as one value left it.
struct Shown {
  const void* object;
  std::string name, text;
  float y;
  bool hidden, isText;
  bool operator==(const Shown& other) const {
    return object == other.object && text == other.text && hidden == other.hidden;
  }
};
// The values are learnt by pressing right, unheard and before anything is drawn, until the first comes back, and then on
// to where it was. A choice is made the same way.
struct {
  const void* wanted = nullptr;  // the option clicked, until it is the current one
  float y = 0.0f;                // its line
  std::vector<std::vector<Shown>> states;
  int left = 0;          // presses to make
  bool heard = false;    // the last of them is the player's choice
  bool learning = false, quiet = false;
  bool leftward = false;  // it is the value before
} g_values;
struct {
  bool open = false;
  const void *package = nullptr, *button = nullptr;
  std::vector<std::string> values;
  int current = 0, lit = 0;
  Box row, panel;
  int rows = 1;
  float width = 0.0f, height = 0.0f;  // a cell's
  unsigned moves = 0;
  int sound = -1;
  bool taken[256]{};
  std::vector<const void*> buttons;  // for the controller's layouts, which are buttons no one sees: each value's
  bool wanted = false;               // that list, and the button chosen from it
  const void* chosen = nullptr;
} g_list;

// --press FRAME:sweep.
struct {
  bool on = false;
  std::vector<const void*> order;
  size_t at = 0;
  int wait = 0, sounds = 0, soundAt = -1;
  std::string heard;  // each sound's number
  float x = 0.0f, y = 0.0f;
  const void *package = nullptr, *current = nullptr;
  std::string name, through;
} g_sweep;
// Each engine's packages with the pad at its last update, and g_moves when each came up or last looked at the pointer.
std::unordered_map<const void*, std::unordered_map<const void*, unsigned>> g_pointed;
int g_sinceButtons = 1000;      // frames drawn since a package reported its buttons
// The line of hints (pcMenuPackage): its package is being drawn, and has drawn it; B's hint, in this frame and the last.
bool g_hintsPackage = false, g_hintsDrawn = false, g_backDrawn = false, g_backShown = false;

// Window coordinates to the game's: menus are the largest centred rectangle of 4:3, whatever the picture's shape.
void toGame(SDL_Window* window, float wx, float wy, float* gx, float* gy) {
  int w = 0, h = 0;
  SDL_GetWindowSize(window, &w, &h);
  if (w <= 0 || h <= 0) {
    *gx = *gy = -1.0f;
    return;
  }
  constexpr float kAspect = 4.0f / 3.0f;
  float pw = static_cast<float>(w), ph = static_cast<float>(h);
  if (pw / ph > kAspect) {
    pw = ph * kAspect;
  } else {
    ph = pw / kAspect;
  }
  *gx = (wx - (0.5f * (static_cast<float>(w) - pw))) * kGameWidth / pw;
  *gy = (wy - (0.5f * (static_cast<float>(h) - ph))) * kGameHeight / ph;
}

bool SDLCALL watchEvents(void*, SDL_Event* event) {
  if (event->type == SDL_EVENT_MOUSE_MOTION && event->motion.which != SDL_TOUCH_MOUSEID &&
      !SDL_GetWindowRelativeMouseMode(g_window)) {
    float x, y;
    toGame(g_window, event->motion.x, event->motion.y, &x, &y);
    std::lock_guard lock{g_lock};
    g_x = x;
    g_y = y;
    ++g_moves;
  }
  return true;
}

// Whether a button is an option's two arrows, its name and value drawn apart from it.
bool isRow(const Button& button, const Box& box) {
  return !button.accepts && box.text.empty() && box.x1 - box.x0 > 60.0f && box.y1 - box.y0 < 24.0f;
}

// An option's line: its arrows and every text on it.
Box row(Box box) {
  const float middle = 0.5f * (box.y0 + box.y1);
  Box line = box;
  for (const auto& [object, other] : g_drawn) {
    if (!other.name.empty() && !other.text.empty() && other.y0 <= middle && middle <= other.y1) {
      line.add({other.x0, box.y0, other.x1, box.y1, "", ""});
    }
  }
  return line;
}

// The button of a package at a point: the smallest box that has it, or of equal ones the nearest.
const Button* buttonAt(const Package& package, float x, float y) {
  const Button* best = nullptr;
  float bestScore = 0.0f;
  for (const Button& button : package.buttons) {
    const auto found = g_drawn.find(button.object);
    if (found == g_drawn.end()) {
      continue;
    }
    const Box box = isRow(button, found->second) ? row(found->second) : found->second;
    const float dx = x - (0.5f * (box.x0 + box.x1)), dy = y - (0.5f * (box.y0 + box.y1));
    const float score = box.area() + (dx * dx) + (dy * dy);
    if (box.has(x, y) && (best == nullptr || score < bestScore)) {
      best = &button;
      bestScore = score;
    }
  }
  return best;
}

void logPackage(const Package& package) {
  static std::unordered_map<const void*, std::string> last;
  std::string now = package.name;
  char line[256];
  for (const Button& button : package.buttons) {
    const auto box = g_drawn.find(button.object);
    const char* mark = button.current ? "*" : " ";
    const char* kind = button.accepts ? "A" : "-";
    if (box == g_drawn.end()) {
      std::snprintf(line, sizeof line, "\n  %s %-28s %-6s not drawn", mark, button.name.c_str(), kind);
    } else {
      std::snprintf(line, sizeof line, "\n  %s %-28s %-6s %4.0f,%4.0f - %4.0f,%4.0f  %.90s", mark, button.name.c_str(), kind,
                    box->second.x0, box->second.y0, box->second.x1, box->second.y1, box->second.text.c_str());
    }
    now += line;
  }
  if (now != last[package.package]) {
    last[package.package] = now;
    std::fprintf(stderr, "menu: %s\n", now.c_str());
  }
}

// Whether a drawn text is on the line of a hint's picture, just right of it: "(A) CONFIRM".
bool labels(const Box& picture, const Box& text) {
  const float middle = 0.5f * (picture.y0 + picture.y1);
  return !text.text.empty() && text.y0 - kMargin <= middle && middle <= text.y1 + kMargin &&
         text.x0 >= picture.x1 - 8.0f && text.x0 <= picture.x1 + 14.0f;
}

bool endsWith(const std::string& text, std::string_view end) {
  return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
}

// The game's key a drawn picture stands for: the hints' buttons (named after another console's) and arrows. 0: none.
int pictureKey(const std::string& name) {
  static const struct {
    const char* name;
    int key;
  } kPictures[] = {{"X_button", kKeyAccept}, {"Tri_button", kKeyBack},  {"Cir_button", kKeyX},   {"Squ_button", kKeyY},
                   {"Start_button", kKeyStart}, {"F1", kKeySettings}, {"Press START Text", kKeyStart}, {"UpArrow", kKeyUp},    {"DownArrow", kKeyDown}, {"arrow_left", kKeyLeft},
                   {"arrow_right", kKeyRight}};
  for (const auto& picture : kPictures) {
    if (name.rfind(picture.name, 0) == 0) {
      return picture.key;
    }
  }
  return 0;
}

// The button of the hint or arrow at a point, or 0. The controller's layouts show the same pictures, above the hints, as what
// each button does.
int hintKey(const Boxes& drawn, float x, float y) {
  const bool layouts = std::any_of(g_packages.begin(), g_packages.end(), [](const Package& package) {
    return package.name.rfind("ControllerBackground", 0) == 0 || package.name.rfind("CustomController", 0) == 0;
  });
  for (const auto& [object, box] : drawn) {
    const int key = box.name.empty() ? 0 : pictureKey(box.name);
    const bool arrow = key == kKeyUp || key == kKeyDown || key == kKeyLeft || key == kKeyRight;
    if (key == 0 || (layouts && !arrow && box.y0 < 390.0f)) {
      continue;
    }
    if (box.has(x, y)) {
      return key;
    }
    if (arrow) {
      continue;  // the text beside an arrow is an option's value
    }
    for (const auto& [other, text] : drawn) {
      if (!text.name.empty() && text.has(x, y) && labels(box, text)) {
        return key;
      }
    }
  }
  return 0;
}

// Multiplayer's players and bots. Two arrows stand for each player's picture, and for the flag below it; the arrows of one
// are as high as a line of text.
constexpr std::string_view kBots = "MPBotArrows.fng";
bool isDone(const Button& button) { return SDL_strcasecmp(button.name.c_str(), "ReadyButton") == 0; }

void placeBots(const Package& package) {
  if (package.name != kBots) {
    return;
  }
  for (const Button& button : package.buttons) {
    const auto found = g_drawn.find(button.object);
    if (found != g_drawn.end() && !isDone(button)) {
      const bool team = button.name.rfind("Team", 0) == 0;
      const float middle = 0.5f * (found->second.y0 + found->second.y1);
      found->second.y0 = middle - (team ? 16.0f : 40.0f);
      found->second.y1 = middle + (team ? 20.0f : 32.0f);
    } else if (found == g_drawn.end() && isDone(button)) {  // its text is drawn by the package below
      for (const auto& [object, box] : g_drawn) {
        if (box.name == "ReadyText") {
          const Box done = box;
          g_drawn[button.object] = done;
          break;
        }
      }
    }
  }
}

// The save screens' one button is drawn as the two lines of the memory card's name and space.
void placeDevice(const Package& package) {
  for (const Button& button : package.buttons) {
    if (button.name == "DeviceSelectButton" && g_drawn.find(button.object) == g_drawn.end()) {
      Box lines;
      for (const auto& [object, box] : g_drawn) {
        if (box.name == "DeviceName" || box.name == "FreeSpace") {
          lines.add(box);
        }
      }
      if (lines.x1 > lines.x0) {
        g_drawn[button.object] = lines;
      }
    }
  }
}

constexpr std::string_view kLayouts = "ControllerBackground.fng";

// The map's markers.
constexpr std::string_view kProxy = "Proxy Button ";

bool hasList(const Button& button) {
  return std::any_of(std::begin(kListRows), std::end(kListRows),
                     [&](const char* name) { return SDL_strcasecmp(name, button.name.c_str()) == 0; });
}

void closeList() {
  g_list.open = g_list.wanted = false;
  g_list.chosen = nullptr;
  g_list.buttons.clear();
  g_values = {};
}

// The value of the list at a point, or -1.
int valueAt(float x, float y) {
  const Box& panel = g_list.panel;
  if (!g_list.open || g_list.width <= 0.0f || x < panel.x0 || x >= panel.x1 || y < panel.y0 || y >= panel.y1) {
    return -1;
  }
  const int value = (static_cast<int>((x - panel.x0) / g_list.width) * g_list.rows) +
                    std::min(static_cast<int>((y - panel.y0) / g_list.height), g_list.rows - 1);
  return value < static_cast<int>(g_list.values.size()) ? value : -1;
}

// Ends the list with a value: as many presses of right as it takes, all in one update, of which the last is heard.
void takeValue(int value) {
  const int count = static_cast<int>(g_list.values.size());
  const int steps = (value - g_list.current + count) % count;
  if (g_log) {
    std::fprintf(stderr, "menu: the list goes from %s to %s\n", g_list.values[static_cast<size_t>(g_list.current)].c_str(),
                 g_list.values[static_cast<size_t>(value)].c_str());
  }
  const void* button = g_list.buttons.empty() ? nullptr : g_list.buttons[static_cast<size_t>(value)];
  closeList();
  if (button != nullptr) {
    g_list.chosen = button;
    return;
  }
  g_values.wanted = steps > 0 ? g_list.button : nullptr;
  g_values.left = steps;
  g_values.heard = true;
}

// A controller's button by the picture of another's (HandlerCustomController's tables).
const char* padButton(const std::string& picture) {
  static const struct {
    const char *picture, *button;
  } kButtons[] = {{"X_button", "A"},  {"Tri_button", "B"}, {"Cir_button", "X"}, {"Squ_button", "Y"},
                  {"L1_button", "L"}, {"R1_button", "R"},  {"R2_button", "Z"},  {"DPad_left", "D-pad left"},
                  {"DPad_right", "D-pad right"}};
  for (const auto& button : kButtons) {
    if (SDL_strcasecmp(button.picture, picture.c_str()) == 0) {
      return button.button;
    }
  }
  return nullptr;
}

struct Value {
  std::string name;
  int order;  // by the number its object's name ends in ("MAP3"), or else its own
};

// The values: of what isn't the same in every state, the visible text nearest the option's line, or else a
// picture of a button.
std::vector<Value> valuesLearnt() {
  const auto& states = g_values.states;
  const float line = 0.5f * (g_list.row.y0 + g_list.row.y1);
  std::vector<Value> values;
  for (const std::vector<Shown>& state : states) {
    const Shown* best = nullptr;
    for (size_t i = 0; i < state.size(); ++i) {
      const Shown& shown = state[i];
      const bool named = shown.isText ? !shown.text.empty() : padButton(shown.name) != nullptr;
      if (shown.hidden || !named || (best != nullptr && std::abs(shown.y - line) >= std::abs(best->y - line)) ||
          std::all_of(states.begin(), states.end(), [&](const auto& other) { return other[i] == shown; })) {
        continue;
      }
      best = &shown;
    }
    Value value{best == nullptr ? std::string() : best->isText ? best->text : padButton(best->name), 0};
    if (best != nullptr) {
      const size_t digits = best->name.find_last_not_of("0123456789") + 1;
      value.order = std::atoi(digits < best->name.size() ? best->name.c_str() + digits : value.name.c_str());
    }
    values.push_back(value);
  }
  return values;
}

// What a click at a point presses.
int clickKey(float x, float y) {
  if (g_sinceButtons > kGone) {
    return kKeyAccept;  // a movie, or no menu at all
  }
  const auto bots = std::find_if(g_packages.begin(), g_packages.end(), [](const Package& p) { return p.name == kBots; });
  const Button* player = bots != g_packages.end() ? buttonAt(*bots, x, y) : nullptr;
  if (player != nullptr && !isDone(*player)) {
    // A player or bot: the picture opens the list, the arrows go to the next one, as does a click on the flag.
    const Box& box = g_drawn[player->object];
    g_values = {};
    g_values.wanted = player->object;
    g_values.leftward = x < box.x0 + 16.0f;
    g_values.heard = g_values.leftward || x > box.x1 - 16.0f || player->name.rfind("Team", 0) == 0;
    g_values.left = g_values.heard ? 1 : 0;
    g_list.row = box;
    return 0;
  }
  for (const auto& [engine, drawn] : g_drawnBy) {  // the memory card's messages show the hints of the menu below
    if (const int key = g_draws - drawn.at < kGone ? hintKey(drawn.boxes, x, y) : 0) {
      return key;
    }
  }
  if (pointPauseSettings(x, y, false)) {
    return kKeySettings;
  }
  if (!g_packages.empty() && g_packages.back().name == kLayouts) {
    const std::vector<Button>& layouts = g_packages.back().buttons;
    const bool custom = std::any_of(layouts.begin(), layouts.end(), [](const Button& button) {
      return button.current && button.name.rfind("Custom", 0) == 0;
    });
    for (const auto& [object, box] : g_drawn) {
      if (box.name.rfind("Config", 0) == 0 && box.has(x, y)) {  // the layout's name, between its arrows
        g_list.wanted = true;
        g_list.row = box;
        g_list.row.x0 -= 14.0f;
        return 0;
      }
      if (custom && box.name.find("_TEXT") != std::string::npos && box.has(x, y)) {
        return kKeyAccept;  // one of the player's own: to change it
      }
    }
  }
  int buttons = 0;
  bool accepts = false;
  for (auto package = g_packages.rbegin(); package != g_packages.rend(); ++package) {
    if (const Button* button = buttonAt(*package, x, y)) {
      const Box& box = g_drawn[button->object];
      if (!isRow(*button, box)) {
        return kKeyAccept;
      }
      if (x < box.x0 - kMargin) {
        return 0;  // its name
      }
      if (x >= box.x0 + 16.0f && x <= box.x1 - 16.0f && hasList(*button)) {
        g_values.wanted = button->object;
        g_list.row = box;
        return 0;
      }
      return x < box.x0 + 16.0f ? kKeyLeft : kKeyRight;
    }
    for (const Button& button : package->buttons) {
      ++buttons;
      // A new player's map has one marker, which a click elsewhere doesn't mean.
      accepts = button.accepts && button.name.rfind(kProxy, 0) != 0 &&
                (g_drawn.find(button.object) != g_drawn.end() || button.name == "HiddenAcceptButton");  // a mission's score
    }
  }
  // "Press (X) when all players are ready": the button it names.
  for (const auto& [object, text] : g_drawn) {
    for (auto picture = g_drawn.begin(); buttons == 0 && text.name == "PressText" && picture != g_drawn.end(); ++picture) {
      const Box& box = picture->second;
      const int key = pictureKey(box.name);
      if (key != 0 && box.x0 >= text.x0 && box.x1 <= text.x1 && box.y0 >= text.y0 && box.y0 <= text.y1 + 16.0f) {
        return key;
      }
    }
  }
  // Nothing to point at (the title), or one thing: "Press the A Button to continue."
  return buttons == 0 || (buttons == 1 && accepts) ? kKeyAccept : 0;
}

// A slider: its bar is a picture "... scale" or "..._scale", its knob, on the same line, "... knob" (the audio screen's
// two bars have the same name).
struct Slider {
  float value;    // 0 to 1, where its knob is
  float pointed;  // and where the pointer is
};

// The game's sliders have eleven places.
float sliderPlace(const Box& bar, float x) {
  const float from = bar.x0 + kSliderEnd, to = bar.x1 - kSliderEnd;
  return std::round(std::clamp((x - from) / (to - from), 0.0f, 1.0f) * 10.0f) / 10.0f;
}

// The slider at a point, or with `line`, the one on that line wherever x is.
std::optional<Slider> sliderAt(float x, float y, bool line) {
  for (const auto& [object, box] : g_drawn) {
    if (!endsWith(box.name, "scale") || box.x1 - box.x0 < 20.0f || y < box.y0 - 8.0f || y > box.y1 + 8.0f ||
        (!line && (x < box.x0 - 6.0f || x > box.x1 + 6.0f))) {
      continue;
    }
    const float middle = 0.5f * (box.y0 + box.y1);
    for (const auto& [other, picture] : g_drawn) {
      if (endsWith(picture.name, "knob") && picture.y0 <= middle && middle <= picture.y1) {
        return Slider{sliderPlace(box, 0.5f * (picture.x0 + picture.x1)), sliderPlace(box, x)};
      }
    }
  }
  return std::nullopt;
}

// Whether a button is a keyboard's key: the one at a mission's end has other names for four of them.
bool isKey(const std::string& button, std::string_view key) {
  return button == key || (key == "SEND" && button == "done") || (key == "BACKSPACE" && button == "del") ||
         (key == "__" && button == "space") || (key == "." && button == "dot");
}

// The package with a keyboard to type a name on, or null.
const Package* keyboard() {
  for (const Package& package : g_packages) {
    int keys = 0;
    for (const Button& button : package.buttons) {
      keys += isKey(button.name, "SEND") || isKey(button.name, "BACKSPACE") || button.name == "Q" ? 1 : 0;
    }
    if (keys == 3) {
      return &package;
    }
  }
  return nullptr;
}

// The pause screen's tabs, left to right: the texts of their names, on every page, and the page each opens; then those of
// multiplayer, whose first page has two names.
constexpr int kTabs = 4;
struct Tabs {
  const char* texts[kTabs];
  const char* pages[kTabs];
};
constexpr Tabs kPauseTabs[] = {
    {{"Objectives text", "Notes text", "Preferences text", "Load text"},
     {"ObjectivesOverlay.fng", "Notes.fng", "Preferences.fng", "LoadRestart.fng"}},
    {{"Leaderboard text", "Preferences text", "Exit text", nullptr},
     {"MPLeaderBoard", "MPPreferences.fng", "MPLoadRestart.fng", nullptr}},
    {{"Leaderboard text", "Exit text", nullptr, nullptr},  // a match's end
     {"MPOutroLeaderBoard.fng", "MPOutroExit.fng", nullptr, nullptr}},
};

bool isPage(const std::string& name, const char* page) {  // "MPLeaderBoardTeam.fng" is the first page too
  const std::string_view wanted = page;
  return name.size() >= wanted.size() &&
         std::equal(wanted.begin(), wanted.end(), name.begin(),
                    [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); });
}

// The open page: which set of tabs, and which of them. -1: none is.
struct Page {
  const Tabs* tabs = nullptr;
  int open = -1;
};
Page openPage() {
  for (const Package& package : g_packages) {
    for (const Tabs& tabs : kPauseTabs) {
      for (int i = 0; i < kTabs && tabs.pages[i] != nullptr; ++i) {
        if (isPage(package.name, tabs.pages[i])) {
          return {&tabs, i};
        }
      }
    }
  }
  return {};
}

int tabAt(float x, float y) {
  const Page page = openPage();
  if (page.open < 0) {
    return -1;
  }
  for (const auto& [object, box] : g_drawn) {
    for (int i = 0; i < kTabs && page.tabs->texts[i] != nullptr; ++i) {
      if (box.name == page.tabs->texts[i] && box.has(x, y)) {
        return i;
      }
    }
  }
  return -1;
}

}  // namespace

void rebootMenuMouse() {
  for (auto& group : g_groups) {
    group = {};
  }
  g_drawnBy.clear();
  g_drawing.clear();
  g_drawn.clear();
  g_drawingEngine = g_engine = nullptr;
  g_packages.clear();
  g_on = nullptr;
  g_pointed.clear();
  g_typed.clear();
  g_typeAccept = false;
  g_typeWait = 0;
  g_clicked = g_clickedNow = false;
  g_slideTo.reset();
  g_switchTo.clear();
  g_firstPage.clear();
  closeList();
  g_list = {};
  g_sweep = {};
  g_sinceButtons = 1000;
  g_hintsPackage = g_hintsDrawn = g_backDrawn = g_backShown = false;
}

void initMenuMouse(SDL_Window* window) {
  g_window = window;
  if (window != nullptr) {
    SDL_AddEventWatch(watchEvents, nullptr);
  }
}

void pointMenuMouse(float x, float y) {
  std::lock_guard lock{g_lock};
  g_x = x;
  g_y = y;
  ++g_moves;
}

void sweepMenu() {
  if (g_packages.empty()) {
    std::fprintf(stderr, "menu: sweep: no menu\n");
    return;
  }
  const Package& package = g_packages.back();
  g_sweep = {};
  g_sweep.package = package.package;
  g_sweep.name = package.name;
  std::vector<const void*> buttons;
  for (const Button& button : package.buttons) {
    if (g_drawn.find(button.object) != g_drawn.end()) {
      buttons.push_back(button.object);
    } else {
      std::fprintf(stderr, "menu: sweep %s: %s: not drawn\n", package.name.c_str(), button.name.c_str());
    }
  }
  // Each in turn, then the far ones after one another.
  g_sweep.order = buttons;
  for (size_t i = 0, n = buttons.size(); n > 2 && i < n; ++i) {
    g_sweep.order.push_back(buttons[i % 2 == 0 ? n - 1 - (i / 2) : i / 2]);
  }
  g_sweep.on = true;
}

bool menuSeen(const std::string& name) { return g_seen.count(name + ".fng") != 0; }

bool menuOnTop(const std::string& name) {
  return g_sinceButtons <= kGone && !g_packages.empty() && g_packages.back().name == name + ".fng";
}

bool menuCurrent(const std::string& name) {
  return g_sinceButtons <= kGone && !g_packages.empty() &&
         std::any_of(g_packages.back().buttons.begin(), g_packages.back().buttons.end(),
                     [&](const Button& button) { return button.current && button.name == name; });
}

std::string menuTextOnLine(const std::string& named, float y) {
  const Box* best = nullptr;
  float nearest = 12.0f;
  for (const auto& [object, box] : g_drawn) {
    const float off = std::abs(0.5f * (box.y0 + box.y1) - y);
    if (!box.text.empty() && box.name.find(named) != std::string::npos && off < nearest) {
      best = &box;
      nearest = off;
    }
  }
  return best != nullptr ? best->text : std::string();
}

bool menuKeyboard() { return g_sinceButtons <= kGone && !g_packages.empty() && keyboard() != nullptr; }

void typeMenuKey(const std::string& name) {
  if (g_typed.size() < 16) {
    g_typed.push_back(name);
  }
}

int menuMouseKey(bool down) {
  if (g_typeAccept) {  // the typed key's button is the current one: press it, and let go in the next update
    g_typeAccept = false;
    g_typeWait = 1;
    return kKeyAccept;
  }
  static bool wasDown = false;
  static int held = 0;               // what the click presses until it is let go
  static bool sliding = false;
  static bool slidePressed = false;  // a press: down one update, up the next
  static float slideTo = -1.0f;      // where the last presses went, and how many of them
  static int slideTries = 0;
  static int tab = -1, tabWait = 0;
  g_slideTo.reset();
  float x, y;
  {
    std::lock_guard lock{g_lock};
    x = g_x;
    y = g_y;
  }
  if (down && !wasDown && g_list.open) {
    wasDown = true;
    held = 0;
    sliding = false;
    const int value = valueAt(x, y);
    if (value >= 0) {
      takeValue(value);
    } else {
      closeList();
    }
    return 0;
  }
  if (down && !wasDown) {
    tab = tabAt(x, y);
    tabWait = 0;
    sliding = tab < 0 && sliderAt(x, y, false).has_value();
    slidePressed = false;
    slideTo = -1.0f;
    held = tab >= 0 || sliding ? 0 : clickKey(x, y);
    g_clicked = true;  // it chooses what it is on first: this update's presses come after
    if (held == kKeySettings) {
      held = 0;
      openOverlay();
    }
    if (g_log) {
      std::fprintf(stderr, "menu: click at %.0f,%.0f: %s %d\n", x, y, tab >= 0 ? "tab" : sliding ? "slider" : "key",
                   tab >= 0 ? tab : held);
      if (std::getenv("PC_MENU_MOUSE_LOG")[0] == '2') {
        for (const auto& [object, box] : g_drawn) {
          if (!box.name.empty()) {
            std::fprintf(stderr, "drawn: %-28s %4.0f,%4.0f - %4.0f,%4.0f  %.60s\n", box.name.c_str(), box.x0, box.y0,
                         box.x1, box.y1, box.text.c_str());
          }
        }
      }
    }
  }
  wasDown = down;
  if (tab >= 0) {
    // One press, which opens the tab's page itself (pcMenuSwitchPage); again if nothing came of it.
    const Page page = openPage();
    if (page.open == tab || g_sinceButtons > kGone || tabWait > kTabWait * kTabTries) {
      tab = -1;
      g_switchTo.clear();
      return 0;
    }
    if (page.open < 0 || tabWait++ % kTabWait != 0) {
      return 0;
    }
    g_switchTo = tab == 0 ? g_firstPage : page.tabs->pages[tab];
    return page.open < tab ? kKeyRight : kKeyLeft;
  }
  if (!down) {
    sliding = false;
    return 0;
  }
  if (sliding) {
    const std::optional<Slider> slider = sliderAt(x, y, true);
    if (slidePressed || !slider || slider->value == slider->pointed) {
      slidePressed = false;
      return 0;
    }
    slideTries = slider->pointed == slideTo ? slideTries + 1 : 0;
    slideTo = slider->pointed;
    if (slideTries >= kSliderTries) {
      return 0;
    }
    slidePressed = true;
    g_slideTo = slider->pointed;
    if (g_log) {
      std::fprintf(stderr, "menu: the slider goes from %.1f to %.1f\n", slider->value, slider->pointed);
    }
    return slider->pointed > slider->value ? kKeyRight : kKeyLeft;
  }
  return held;
}

bool menuListOpen() { return g_list.open; }

void menuListKeys(unsigned char* down) {
  static bool before[256]{};
  for (const int key : {kKeyUp, kKeyDown, kKeyLeft, kKeyRight, kKeyAccept, kKeyBack}) {
    const bool now = down[key] != 0, pressed = now && !before[key];
    before[key] = now;
    if (!now) {
      g_list.taken[key] = false;
      continue;
    }
    if (g_list.open && pressed) {
      const int count = static_cast<int>(g_list.values.size());
      const int step = key == kKeyUp ? -1 : key == kKeyDown ? 1 : key == kKeyLeft ? -g_list.rows : key == kKeyRight ? g_list.rows : 0;
      g_list.taken[key] = true;
      if (key == kKeyAccept) {
        takeValue(g_list.lit);
      } else if (key == kKeyBack) {
        closeList();
      } else if (g_list.lit + step >= 0 && g_list.lit + step < count) {
        g_list.lit += step;
        g_list.sound = kMoveSound;
      }
    }
    if (g_list.taken[key] || g_list.open) {
      down[key] = 0;
    }
  }
}

}  // namespace pc

using namespace pc;

extern "C" BOOL pcMenuSound(s32 type) {
  if (g_sweep.on && !g_values.quiet) {
    // ConfirmLoad's buttons, say, play theirs twice over at once, with the pad too: one sound to hear.
    g_sweep.sounds += g_sweep.soundAt != g_sweep.wait ? 1 : 0;
    g_sweep.soundAt = g_sweep.wait;
    g_sweep.heard += " " + std::to_string(type);
  }
  return !g_values.quiet;
}

extern "C" int pcMenuValueStep(const void* button) {
  if (g_values.wanted == nullptr || g_values.wanted != button) {
    g_values.quiet = false;
    return FALSE;
  }
  if (g_values.heard) {  // a choice
    g_values.quiet = g_values.left > 1;
    if (g_values.left-- > 0) {
      return g_values.leftward ? -1 : 1;
    }
    g_values = {};
    return FALSE;
  }
  if (!g_values.learning) {
    g_values.learning = g_values.quiet = true;
    g_values.states.clear();
    g_values.states.emplace_back();
    return TRUE;
  }
  if (g_values.left > 0) {  // back to where it was
    if (--g_values.left > 0) {
      return TRUE;
    }
  } else {
    if (g_values.states.size() < 2 || !(g_values.states.back() == g_values.states.front())) {
      if (g_values.states.size() > kListMost) {
        std::fprintf(stderr, "menu: an option's values don't come round\n");
        g_values = {};
        return FALSE;
      }
      g_values.states.emplace_back();
      return TRUE;
    }
    // The first came back, so it is one press past where it was, the last of those before.
    g_values.states.pop_back();
    g_values.left = static_cast<int>(g_values.states.size());
    if (--g_values.left > 0) {
      return TRUE;
    }
  }
  // They go round: the list starts from the first of them, not from the one after the option's.
  std::vector<Value> values = valuesLearnt();
  const int count = static_cast<int>(values.size());
  const auto first = std::min_element(values.begin(), values.end(), [](const Value& a, const Value& b) {
    return a.order != b.order ? a.order < b.order : a.name < b.name;
  });
  g_list.current = g_list.lit = (count - 1 - static_cast<int>(first - values.begin()) + count) % count;
  std::rotate(values.begin(), first, values.end());
  g_list.values.clear();
  for (const Value& value : values) {
    g_list.values.push_back(value.name);
  }
  g_list.package = g_packages.back().package;
  g_list.button = button;
  g_list.width = g_list.height = 0.0f;
  g_list.open = true;
  g_list.moves = ~0u;
  g_list.sound = kAcceptSound;
  if (g_log) {
    std::string line;
    for (const std::string& value : g_list.values) {
      line += " [" + value + "]";
    }
    std::fprintf(stderr, "menu: the list of %zu:%s\n", g_list.values.size(), line.c_str());
  }
  g_values = {};
  return FALSE;
}

extern "C" void pcMenuValueObject(const void* object, const char* name, const char* text, BOOL hidden, f32 y) {
  if (g_values.learning && g_values.left == 0 && !g_values.states.empty()) {
    g_values.states.back().push_back({object, name != nullptr ? name : "", text != nullptr ? text : "", y,
                                      hidden != FALSE, text != nullptr});
  }
}

extern "C" BOOL pcMenuLayoutsWanted(const char* package) {
  if (!g_list.wanted || package == nullptr || package != kLayouts) {
    return FALSE;
  }
  g_list.wanted = false;
  g_list.values.clear();
  g_list.buttons.clear();
  g_list.package = g_packages.back().package;
  g_list.open = true;
  g_list.moves = ~0u;
  g_list.sound = kAcceptSound;
  return TRUE;
}

extern "C" void pcMenuLayout(const void* button, const char* name, BOOL current) {
  if (current) {
    g_list.button = button;
    g_list.current = g_list.lit = static_cast<int>(g_list.values.size());
  }
  g_list.values.emplace_back(name);
  g_list.buttons.push_back(button);
}

extern "C" int pcMenuListCount(const void* package) {
  return g_list.open && g_list.package == package ? static_cast<int>(g_list.values.size()) : 0;
}

extern "C" const char* pcMenuListText(int value) { return g_list.values[static_cast<size_t>(value)].c_str(); }

extern "C" void pcMenuListLayout(f32 width, f32 height, f32 panel[4]) {
  const int count = static_cast<int>(g_list.values.size());
  const int columns = (count + kListRowsMost - 1) / kListRowsMost;
  g_list.rows = (count + columns - 1) / columns;
  g_list.width = width + 20.0f;
  g_list.height = height + 4.0f;
  // Over its option's value, kept inside the menus' picture.
  const float w = g_list.width * static_cast<float>(columns), h = g_list.height * static_cast<float>(g_list.rows);
  const float x = std::clamp(g_list.row.x0 + 14.0f, 24.0f, kGameWidth - 24.0f - w);
  const float y = std::clamp((0.5f * (g_list.row.y0 + g_list.row.y1)) - (0.5f * h), 24.0f, kGameHeight - 24.0f - h);
  g_list.panel = {x, y, x + w, y + h, "", ""};
  panel[0] = x;
  panel[1] = y;
  panel[2] = x + w;
  panel[3] = y + h;
}

extern "C" int pcMenuListPlace(int value, f32* x, f32* y) {
  *x = g_list.panel.x0 + (g_list.width * static_cast<float>(value / g_list.rows)) + 10.0f;
  *y = g_list.panel.y0 + (g_list.height * static_cast<float>(value % g_list.rows)) + 2.0f;
  return value == g_list.lit ? 2 : value == g_list.current ? 1 : 0;
}

extern "C" int pcMenuListSound(void) { return std::exchange(g_list.sound, -1); }

extern "C" void pcMenuDrawBegin(const void* engine) {
  g_drawingEngine = engine;
  g_drawing.clear();
  ++g_sinceButtons;
}

extern "C" void pcMenuDrawEnd(void) {
  Drawn& drawn = g_drawnBy[g_drawingEngine];
  drawn.boxes.swap(g_drawing);
  drawn.at = ++g_draws;
}

extern "C" void pcMenuGroup(u32 index, const void* group, u32 parent) {
  if (index < kContexts) {
    g_groups[index] = {group, parent};
  }
}

extern "C" void pcMenuDrawn(const void* object, const char* name, u32 context, f32 x0, f32 y0, f32 x1, f32 y1,
                            f32 alpha, const char* text) {
  if (alpha < kLeastAlpha || (text != nullptr && *text == '\0')) {
    return;
  }
  Box box{std::min(x0, x1), std::min(y0, y1), std::max(x0, x1), std::max(y0, y1), text != nullptr ? text : ""};
  g_drawing[object].add(box);
  g_drawing[object].name = name != nullptr ? name : "";
  if (g_hintsPackage && name != nullptr) {
    g_hintsDrawn |= std::strcmp(name, "DPad text") == 0;
    g_backDrawn |= std::strcmp(name, "Tri button text") == 0;
  }
  for (int depth = 0; context != 0 && context < kContexts && depth < kContexts; ++depth) {
    g_drawing[g_groups[context].group].add(box);
    context = g_groups[context].parent;
  }
}

extern "C" void pcMenuPackage(const char* name) {
  g_hintsPackage = name != nullptr && (std::strcmp(name, "Shell.fng") == 0 || std::strcmp(name, "Pause.fng") == 0);
  g_hintsDrawn = false;
  if (g_hintsPackage) {
    g_backShown = std::exchange(g_backDrawn, false);
  }
}

extern "C" BOOL pcMenuSettingsHint(void) { return g_hintsPackage && g_hintsDrawn; }

extern "C" f32 pcMenuHintShift(const char* name) {
  // The game's line is CHANGE, CONFIRM and BACK, 36 to 149, 246 to 353 and 454 to 526; SETTINGS ends it at 595. With all
  // four, the two in the middle move so that the gaps are the same.
  if (!g_hintsPackage || !g_backShown || name == nullptr) {
    return 0.0f;
  }
  const std::string_view hint = name;
  return hint.rfind("X_button", 0) == 0 || hint.rfind("X button", 0) == 0       ? -44.0f
         : hint.rfind("Tri_button", 0) == 0 || hint.rfind("Tri button", 0) == 0 ? -92.0f
                                                                                 : 0.0f;
}

extern "C" void pcMenuUpdate(const void* engine) {
  // A package that didn't have the pad in its engine's last update comes back as a new one.
  std::erase_if(g_pointed[g_engine], [](const auto& pointed) {
    return std::none_of(g_packages.begin(), g_packages.end(),
                        [&](const Package& package) { return package.package == pointed.first; });
  });
  if (engine != g_engine) {
    g_on = nullptr;
  }
  if (g_list.open && engine == g_engine &&
      std::none_of(g_packages.begin(), g_packages.end(), [](const Package& p) { return p.package == g_list.package; })) {
    closeList();
  }
  g_engine = engine;
  g_clickedNow = std::exchange(g_clicked, false);
  g_drawn = g_drawnBy[engine].boxes;
  if (!g_typed.empty() && keyboard() == nullptr) {
    g_typed.clear();
  }
  g_packages.clear();
}

extern "C" BOOL pcMenuSliderValue(f32* value) {
  if (!g_slideTo) {
    return FALSE;
  }
  *value = *g_slideTo;
  return TRUE;
}

extern "C" const char* pcMenuSwitchPage(const char* name) {
  static std::string page;
  if (g_switchTo.empty() || name == nullptr) {
    return name;
  }
  const std::string path = name;  // "\\MOH3\\Game\\data\\PauseScreen\\Notes.fng"
  const size_t folder = path.find_last_of("\\/") + 1;
  for (const Tabs& tabs : kPauseTabs) {
    for (const char* tab : tabs.pages) {
      if (tab != nullptr && isPage(path.substr(folder), tab)) {
        page = path.substr(0, folder) + std::exchange(g_switchTo, std::string());
        return page.c_str();
      }
    }
  }
  return name;
}

extern "C" void pcMenuButtonsBegin(const void* package, const char* name) {
  g_sinceButtons = 0;
  noteMenuFrame();
  g_packages.push_back({package, name != nullptr ? name : "", {}});
  g_seen.insert(g_packages.back().name);
  for (const Tabs& tabs : kPauseTabs) {
    if (isPage(g_packages.back().name, tabs.pages[0])) {
      g_firstPage = g_packages.back().name;
    }
  }
}

extern "C" void pcMenuButton(const void* object, const char* name, BOOL current, BOOL accepts) {
  g_packages.back().buttons.push_back(
      {object, name != nullptr ? name : "", current != FALSE, accepts != FALSE});
}

extern "C" void pcMenuButtonBox(const void* object, f32 x0, f32 y0, f32 x1, f32 y1) {
  g_drawn[object].add({x0, y0, x1, y1, "", ""});
}

// The mission map's buttons aren't drawn: "Proxy Button 11", by its level's number, stands for the marker on the map by
// its place in the story: "map location02" while it is the current one, "IconAllied 02" once won. A mission open but not
// won, the newest, has neither while another is the current one: it was the current one when the map opened.
static void placeProxies(const Package& package) {
  constexpr int kStory[] = {1, 11, 2, 3, 4, 5, 7, 8, 9};  // s_nextLevel of handlerMapOverlay.cpp
  static std::unordered_map<std::string, Box> markers;
  bool looked = false;
  for (const Button& button : package.buttons) {
    if (button.name.rfind(kProxy, 0) != 0 || g_drawn.find(button.object) != g_drawn.end()) {
      continue;
    }
    if (!looked) {
      looked = true;
      for (const auto& [object, box] : g_drawn) {
        if (box.name.rfind("map location", 0) == 0 || box.name.rfind("IconAllied ", 0) == 0) {
          markers[box.name.substr(box.name.size() - 2)] = Box{box.x0, box.y0, box.x1, box.y1, "", ""};
        }
      }
    }
    const int level = std::atoi(button.name.c_str() + kProxy.size());
    const auto place = std::find(std::begin(kStory), std::end(kStory), level);
    if (place == std::end(kStory)) {
      continue;
    }
    const auto marker = markers.find("0" + std::to_string(place - std::begin(kStory) + 1));
    if (marker != markers.end()) {
      g_drawn[button.object] = marker->second;
    }
  }
}

// The next step of a sweep: a move onto the next button, after a look at what the last one chose and played.
static void sweep(const Package& package) {
  if (!g_sweep.on || package.package != g_sweep.package) {
    return;
  }
  const auto current = std::find_if(package.buttons.begin(), package.buttons.end(), [](const Button& b) { return b.current; });
  const void* now = current != package.buttons.end() ? current->object : nullptr;
  if (now != g_sweep.current && g_sweep.wait > 0) {
    g_sweep.through += (g_sweep.through.empty() ? "" : ", ") + (current != package.buttons.end() ? current->name : "none");
  }
  const bool moved = g_sweep.wait > 0 && !g_sweep.through.empty();
  g_sweep.current = now;
  if (g_sweep.wait > 0 && --g_sweep.wait > 0) {
    return;
  }
  if (g_sweep.at > 0) {
    const void* wanted = g_sweep.order[g_sweep.at - 1];
    const auto button = std::find_if(package.buttons.begin(), package.buttons.end(), [&](const Button& b) { return b.object == wanted; });
    const std::string name = button != package.buttons.end() ? button->name : "?";
    // Where it was said to be before it was the current one is where it is drawn now.
    const auto box = g_drawn.find(wanted);
    const bool there = box != g_drawn.end() && box->second.has(g_sweep.x, g_sweep.y);
    const bool good = there && now == wanted && g_sweep.through.find(", ") == std::string::npos && g_sweep.sounds <= 1;
    std::fprintf(stderr, "menu: sweep %s: %s: %s", g_sweep.name.c_str(), name.c_str(), good ? "ok" : "FAILED");
    if (!good) {
      std::fprintf(stderr, ": %schose %s, %d sounds:%s", there ? "" : "it is elsewhere, ",
                   moved || !g_sweep.through.empty() ? g_sweep.through.c_str() : "nothing",
                   g_sweep.sounds, g_sweep.heard.c_str());
    }
    std::fprintf(stderr, "\n");
  }
  if (g_sweep.at == g_sweep.order.size()) {
    std::fprintf(stderr, "menu: sweep %s: done, %zu moves\n", g_sweep.name.c_str(), g_sweep.order.size());
    g_sweep.on = false;
    return;
  }
  const Box box = g_drawn[g_sweep.order[g_sweep.at++]];
  g_sweep.x = 0.5f * (box.x0 + box.x1);
  g_sweep.y = 0.5f * (box.y0 + box.y1);
  pointMenuMouse(g_sweep.x, g_sweep.y);
  g_sweep.wait = kSweepWait;
  g_sweep.sounds = 0;
  g_sweep.soundAt = -1;
  g_sweep.heard.clear();
  g_sweep.through.clear();
}

extern "C" const void* pcMenuPointed(void) {
  const Package& package = g_packages.back();
  placeProxies(package);
  placeBots(package);
  placeDevice(package);
  if (g_log) {
    logPackage(package);
  }
  if (&package == keyboard() && !g_typed.empty() && !g_typeAccept && --g_typeWait < 0) {
    const std::string name = g_typed.front();
    g_typed.pop_front();
    for (const Button& button : package.buttons) {
      if (isKey(button.name, name)) {
        g_typeAccept = true;
        g_typeWait = 0;
        return button.current ? nullptr : button.object;
      }
    }
  }
  sweep(package);
  if (g_list.chosen != nullptr && package.package == g_list.package) {
    return std::exchange(g_list.chosen, nullptr);
  }
  float x, y;
  unsigned moves;
  {
    std::lock_guard lock{g_lock};
    x = g_x;
    y = g_y;
    moves = g_moves;
  }
  if (g_list.open && package.package != g_list.package) {
    return nullptr;
  }
  if (g_list.open) {
    const bool there = std::any_of(package.buttons.begin(), package.buttons.end(), [](const Button& button) {
      return button.object == g_list.button && button.current;
    });
    if (there) {
      const int value = valueAt(x, y);
      if (moves != g_list.moves && value >= 0 && value != g_list.lit) {
        g_list.lit = value;
        g_list.sound = kMoveSound;
      }
      g_list.moves = moves;
      g_pointed[g_engine][package.package] = moves;
      g_on = g_list.button;
      return nullptr;
    }
    closeList();  // a controller went elsewhere
  }
  // A pointer resting where a screen opens, or comes back, chooses nothing until it moves or clicks.
  unsigned& last = g_pointed[g_engine].try_emplace(package.package, moves).first->second;
  if (moves == last && !g_clickedNow) {
    return nullptr;
  }
  last = moves;
  const Button* button = buttonAt(package, x, y);
  pointPauseSettings(x, y, button != nullptr);
  if (button == nullptr) {
    if (package.buttons.size() > 0) {
      g_on = nullptr;
    }
    return nullptr;
  }
  const bool entered = g_clickedNow || button->object != g_on;
  g_on = button->object;
  if (!entered || button->current) {
    return nullptr;
  }
  if (g_log) {
    std::fprintf(stderr, "menu: the pointer chooses %s\n", button->name.c_str());
  }
  return button->object;
}
