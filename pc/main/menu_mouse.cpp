// The mouse in the game's menus (pc/menu_mouse.h).
//
// Each object's place is the box round everything it, or anything in it, drew in the last frame. A pointer coming onto
// a button chooses it; moving inside it, leaving it for empty space or not moving changes nothing, so the keys and the
// mouse don't fight. A click is one of the menus' own presses, by what it is on: A on a button; a hint's own button on a
// hint ("(X) CONFIRM"); the direction on an arrow; right on an option's value, which is a button made of two arrows; on
// a slider, left or right until its knob is at the pointer; on a pause screen's tab, left or right until it is open. The
// right button goes back and the wheel goes up and down (bindings.cpp).
//
// Debug: PC_MENU_MOUSE_LOG=1 prints the buttons, their boxes and what the pointer chooses, as they change; 2 also
// everything drawn, at each click.

#include "menu_mouse.hpp"

#include "mouse.hpp"
#include "pause_settings.hpp"

#include "settings_overlay.hpp"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_mouse.h>
#include <pc/menu_mouse.h>

#include <algorithm>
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
constexpr float kSliderStep = 12.0f;   // more than a slider moves in a press
constexpr int kTabWait = 30;          // updates before a press that opened no page is tried again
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
std::unordered_set<std::string> g_seen;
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

// The button of the hint or arrow at a point, or 0.
int hintKey(const Boxes& drawn, float x, float y) {
  for (const auto& [object, box] : drawn) {
    const int key = box.name.empty() ? 0 : pictureKey(box.name);
    if (key == 0) {
      continue;
    }
    if (box.has(x, y)) {
      return key;
    }
    for (const auto& [other, text] : drawn) {
      if (!text.name.empty() && text.has(x, y) && labels(box, text)) {
        return key;
      }
    }
  }
  return 0;
}

// The map's markers.
constexpr std::string_view kProxy = "Proxy Button ";

// What a click at a point presses.
int clickKey(float x, float y) {
  if (g_sinceButtons > kGone) {
    return kKeyAccept;  // a movie, or no menu at all
  }
  for (const auto& [engine, drawn] : g_drawnBy) {  // the memory card's messages show the hints of the menu below
    if (const int key = g_draws - drawn.at < kGone ? hintKey(drawn.boxes, x, y) : 0) {
      return key;
    }
  }
  if (pointPauseSettings(x, y, false)) {
    return kKeySettings;
  }
  int buttons = 0;
  bool accepts = false;
  for (auto package = g_packages.rbegin(); package != g_packages.rend(); ++package) {
    if (const Button* button = buttonAt(*package, x, y)) {
      const Box& box = g_drawn[button->object];
      if (!isRow(*button, box)) {
        return kKeyAccept;
      }
      return x >= box.x0 - kMargin ? (x < box.x0 + 16.0f ? kKeyLeft : kKeyRight) : 0;  // its value; not its name
    }
    for (const Button& button : package->buttons) {
      ++buttons;
      // A new player's map has one marker, which a click elsewhere doesn't mean.
      accepts = button.accepts && g_drawn.find(button.object) != g_drawn.end() && button.name.rfind(kProxy, 0) != 0;
    }
  }
  // Nothing to point at (the title), or one thing: "Press the A Button to continue."
  return buttons == 0 || (buttons == 1 && accepts) ? kKeyAccept : 0;
}

// The middle of the knob of the slider at a point (its bar is a picture "... scale", its knob "... knob"), or with no x,
// of the one on that line.
std::optional<float> sliderAt(std::optional<float> x, float y) {
  for (const auto& [object, box] : g_drawn) {
    if (!endsWith(box.name, " scale") || y < box.y0 - 8.0f || y > box.y1 + 8.0f ||
        (x && (*x < box.x0 - 6.0f || *x > box.x1 + 6.0f))) {
      continue;
    }
    const std::string knob = box.name.substr(0, box.name.size() - 5) + "knob";
    for (const auto& [other, picture] : g_drawn) {
      if (picture.name == knob) {
        return 0.5f * (picture.x0 + picture.x1);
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

// The pause screen's tabs, left to right: the texts of their names, on every page, and the page each opens.
constexpr const char* kTabTexts[] = {"Objectives text", "Notes text", "Preferences text", "Load text"};
constexpr const char* kTabPages[] = {"ObjectivesOverlay.fng", "Notes.fng", "Preferences.fng", "LoadRestart.fng"};

int openTab() {
  for (const Package& package : g_packages) {
    for (int i = 0; i < 4; ++i) {
      if (package.name == kTabPages[i]) {
        return i;
      }
    }
  }
  return -1;
}

int tabAt(float x, float y) {
  if (openTab() < 0) {
    return -1;
  }
  for (const auto& [object, box] : g_drawn) {
    for (int i = 0; i < 4; ++i) {
      if (box.name == kTabTexts[i] && box.has(x, y)) {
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
  static float slideFrom = 0.0f;     // the side of the pointer the knob was on
  static bool slidePressed = false;  // a press a step: down one update, up the next
  static int tab = -1, tabFrom = -1, tabWait = 0;
  float x, y;
  {
    std::lock_guard lock{g_lock};
    x = g_x;
    y = g_y;
  }
  if (down && !wasDown) {
    tab = tabAt(x, y);
    tabFrom = -1;
    sliding = tab < 0 && sliderAt(x, y).has_value();
    slideFrom = 0.0f;
    slidePressed = false;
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
    // One press a page: the next once the page has changed, or again if nothing came of it.
    const int open = openTab();
    if (open < 0 || open == tab || ++tabWait > kTabWait * 8) {
      tab = open == tab || g_sinceButtons > kGone || tabWait > kTabWait * 8 ? -1 : tab;
      tabWait = tab < 0 ? 0 : tabWait;
      return 0;
    }
    if (open != tabFrom || tabWait % kTabWait == 0) {
      tabFrom = open;
      return open < tab ? kKeyRight : kKeyLeft;
    }
    return 0;
  }
  if (!down) {
    sliding = false;
    return 0;
  }
  if (sliding) {
    const std::optional<float> knob = sliderAt(std::nullopt, y);
    slidePressed = !slidePressed && knob.has_value();
    if (!slidePressed) {
      return 0;
    }
    const float off = x - *knob;
    if (std::abs(off) < 2.0f || off * slideFrom < 0.0f) {  // there, or a step past it: until the pointer moves on
      slideFrom = std::abs(off) < kSliderStep ? slideFrom : 0.0f;
      return 0;
    }
    slideFrom = off;
    return off > 0.0f ? kKeyRight : kKeyLeft;
  }
  return held;
}

}  // namespace pc

using namespace pc;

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
  g_engine = engine;
  g_clickedNow = std::exchange(g_clicked, false);
  g_drawn = g_drawnBy[engine].boxes;
  if (!g_typed.empty() && keyboard() == nullptr) {
    g_typed.clear();
  }
  g_packages.clear();
}

extern "C" void pcMenuButtonsBegin(const void* package, const char* name) {
  g_sinceButtons = 0;
  noteMenuFrame();
  g_packages.push_back({package, name != nullptr ? name : "", {}});
  g_seen.insert(g_packages.back().name);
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

extern "C" const void* pcMenuPointed(void) {
  const Package& package = g_packages.back();
  placeProxies(package);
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
  float x, y;
  unsigned moves;
  {
    std::lock_guard lock{g_lock};
    x = g_x;
    y = g_y;
    moves = g_moves;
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
