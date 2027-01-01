// Key bindings: keys and mouse buttons to the game's actions (pc/input.h). From the Frontline port (bc840d8).
//
// Two sets: the player's, while the player is in play (alive and updated since the last input update, with no
// pause, death or intro screen up), and the menus', otherwise (the front end, the pause screen, death). On the pause screen the player's pause keys also work,
// as START, which resumes, in place of anything the menus bind them to. A key held when the context changes does
// nothing until it is released, so the Escape that pauses doesn't also resume.
//
// The real keyboard and mouse are followed through an SDL event watch, so a tap shorter than a game frame still
// counts for one input update. With --press, scripted keys replace them and are held by frame number, so lockstep
// runs stay reproducible.

#include "bindings.hpp"
#include "pad_devices.hpp"
#include "pad_play.hpp"

#include "menu_mouse.hpp"
#include "pause_settings.hpp"
#include "settings_overlay.hpp"

#include "focus_pause.hpp"
#include "settings.hpp"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_scancode.h>
#include <pc/input.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <sstream>
#include <string_view>
#include <vector>

namespace pc {
namespace {

// Inputs: SDL's scancodes, then the mouse buttons, then the wheel's two directions.
constexpr int kMouse = kInputMouse1;  // + mouseIndex(SDL's button): Mouse1 left, Mouse2 right, Mouse3 middle, 4, 5
constexpr int kWheelUp = kInputWheelUp;
constexpr int kWheelDown = kInputWheelDown;
constexpr int kInputs = kInputPadEnd;  // the controller's after the wheel
static_assert(kInputMouse1 == SDL_SCANCODE_COUNT && kOverlayKey == SDL_SCANCODE_F1);

// A wheel notch holds its input for this many input updates, then lets go for one, so a key that acts once per
// press acts once per notch, and zooming moves a step.
constexpr int kWheelHold = 4;

enum class Kind {
  Key,   // one of the game's keys (CInputManager::GetValue)
  Axis,  // half of one of the keyboard's stick axes: 0 strafe, 1 move, 2 turn, 3 look, 4 zoom
  Pc,    // a PC_ACTION_*: no game key of its own
};

struct Action {
  bool play;  // the player's set, or the menus'
  const char* name;
  const char* label;  // for the settings overlay
  Kind kind;
  int target;  // the game's key, the axis, or the PC_ACTION_* bit
  int sign;    // Axis: which way
  const char* defaults;
  const char* help;
};

// The game's keys, from player.cpp (CPlayerObject::BeginUpdate), PauseMenu.cpp and FengInterface.cpp (padFlags).
constexpr Action kActions[] = {
    {true, "forward", "Move forward", Kind::Axis, 1, 1, "W", "move forward"},
    {true, "back", "Move back", Kind::Axis, 1, -1, "S", "move back"},
    {true, "strafe_left", "Step left", Kind::Axis, 0, -1, "A", "step left"},
    {true, "strafe_right", "Step right", Kind::Axis, 0, 1, "D", "step right"},
    {true, "turn_left", "Turn left", Kind::Axis, 2, -1, "Left", "turn left, as the C stick does; the mouse turns too"},
    {true, "turn_right", "Turn right", Kind::Axis, 2, 1, "Right", "turn right"},
    {true, "look_up", "Look up", Kind::Axis, 3, 1, "Up", "look up"},
    {true, "look_down", "Look down", Kind::Axis, 3, -1, "Down", "look down"},
    {true, "fire", "Fire", Kind::Key, 13, 0, "Mouse1", "fire"},
    {true, "aim", "Aim / scope", Kind::Key, 15, 0, "Mouse2", "aim or look through the scope, while held"},
    {true, "jump", "Jump", Kind::Key, 10, 0, "Space", "jump"},
    {true, "crouch", "Crouch", Kind::Key, 11, 0, "Ctrl, C", "crouch, or stand up again"},
    {true, "use", "Use", Kind::Key, 12, 0, "E", "open, pick up, use"},
    {true, "reload", "Reload", Kind::Key, 14, 0, "R", "reload"},
    {true, "melee", "Melee", Kind::Key, 19, 0, "Q", "hit with the weapon"},
    {true, "grenade", "Throw grenade", Kind::Key, 22, 0, "F", "throw a grenade; hold to throw it farther (Z on the GameCube)"},
    {true, "next_weapon", "Next weapon", Kind::Key, 18, 0, "Wheel Down", "next weapon"},
    {true, "previous_weapon", "Previous weapon", Kind::Pc, PC_ACTION_PREVIOUS, 0, "Wheel Up", "previous weapon"},
    {true, "weapon_1", "Main weapon", Kind::Pc, PC_ACTION_WEAPON(1), 0, "1", "a rifle or submachine gun; again: the next one carried"},
    {true, "weapon_2", "Pistol", Kind::Pc, PC_ACTION_WEAPON(2), 0, "2", "a pistol"},
    {true, "weapon_3", "Special weapon", Kind::Pc, PC_ACTION_WEAPON(3), 0, "3", "a sniper rifle, shotgun or bazooka"},
    {true, "weapon_4", "Grenades", Kind::Pc, PC_ACTION_WEAPON(4), 0, "4", "grenades, where the level carries them as a weapon"},
    {true, "zoom_in", "Zoom in", Kind::Axis, 4, 1, "Wheel Up", "zoom the sniper scope in, while looking through it"},
    {true, "zoom_out", "Zoom out", Kind::Axis, 4, -1, "Wheel Down", "zoom it out"},
    {true, "center_view", "Level the view", Kind::Key, 20, 0, "V", "level the view"},
    {true, "hint", "Call HQ for a hint", Kind::Key, 113, 0, "Tab", "call HQ for a hint"},
    {true, "pause", "Pause", Kind::Key, 112, 0, "Escape", "pause (START)"},
    {false, "up", "Up", Kind::Key, 114, 0, "Up, W", "up (the control pad)"},
    {false, "down", "Down", Kind::Key, 115, 0, "Down, S", "down"},
    {false, "left", "Left", Kind::Key, 116, 0, "Left, A", "left"},
    {false, "right", "Right", Kind::Key, 117, 0, "Right, D", "right"},
    {false, "accept", "Accept (A)", Kind::Key, 119, 0, "Enter, Space", "accept (A)"},
    {false, "back", "Back (B)", Kind::Key, 118, 0, "Escape, Backspace", "go back (B)"},
    {false, "start", "Start", Kind::Key, 112, 0, "P", "START, as the screens name it"},
    {false, "x", "X", Kind::Key, 120, 0, "X", "X, as the screens name it"},
    {false, "y", "Y", Kind::Key, 121, 0, "Y", "Y"},
    {false, "l", "L", Kind::Key, 122, 0, "Q", "L"},
    {false, "r", "R", Kind::Key, 123, 0, "E", "R"},
};
constexpr int kActionCount = static_cast<int>(sizeof(kActions) / sizeof(kActions[0]));

// The controller's buttons for each action in the Modern layout, named by place (inputFromName's "Pad ..."). Up and
// Down zoom while a sniper scope is up, when the weapons can't be changed, as the game's own Up and Down do.
struct PadDefault {
  bool play;
  const char* name;
  const char* defaults;
};
constexpr PadDefault kPadDefaults[] = {
    {true, "fire", "Pad RT"},          {true, "aim", "Pad LT"},
    {true, "jump", "Pad South"},       {true, "crouch", "Pad East"},
    {true, "reload", "Pad West"},      {true, "use", "Pad North"},
    {true, "melee", "Pad RS"},         {true, "center_view", "Pad LS"},
    {true, "next_weapon", "Pad RB"},   {true, "grenade", "Pad LB"},
    {true, "weapon_1", "Pad Up"},      {true, "weapon_2", "Pad Down"},
    {true, "weapon_3", "Pad Right"},   {true, "previous_weapon", "Pad Left"},
    {true, "zoom_in", "Pad Up"},       {true, "zoom_out", "Pad Down"},
    {true, "hint", "Pad Back"},        {true, "pause", "Pad Start"},
    {false, "up", "Pad Up, Pad Stick Up"},          {false, "down", "Pad Down, Pad Stick Down"},
    {false, "left", "Pad Left, Pad Stick Left"},    {false, "right", "Pad Right, Pad Stick Right"},
    {false, "accept", "Pad South"},    {false, "back", "Pad East"},
    {false, "start", "Pad Start"},     {false, "x", "Pad West"},
    {false, "y", "Pad North"},
    {false, "l", "Pad LT"},            {false, "r", "Pad RT"},
};
constexpr const char* padDefaultsOf(const Action& action) {
  for (const PadDefault& entry : kPadDefaults) {
    if (entry.play == action.play && std::string_view{entry.name} == action.name) {
      return entry.defaults;
    }
  }
  return "";
}

// The names of a controller's inputs in bindings.ini, from kInputPad0 on: SDL's buttons by place, the triggers, the
// left stick's ways.
constexpr const char* kPadNames[] = {
    "Pad South", "Pad East", "Pad West", "Pad North", "Pad Back", "Pad Guide", "Pad Start", "Pad LS", "Pad RS",
    "Pad LB", "Pad RB", "Pad Up", "Pad Down", "Pad Left", "Pad Right", "Pad Misc1", "Pad Paddle1", "Pad Paddle2",
    "Pad Paddle3", "Pad Paddle4", "Pad Touchpad", "Pad Misc2", "Pad Misc3", "Pad Misc4", "Pad Misc5", "Pad Misc6",
    "Pad LT", "Pad RT", "Pad Stick Up", "Pad Stick Down", "Pad Stick Left", "Pad Stick Right"};
static_assert(static_cast<int>(std::size(kPadNames)) == kInputPadEnd - kInputPad0);
static_assert(kInputPadLeftTrigger - kInputPad0 == SDL_GAMEPAD_BUTTON_COUNT);

constexpr int findAction(const char* name, bool play) {
  for (int i = 0; i < kActionCount; ++i) {
    if (kActions[i].play == play && std::string_view{kActions[i].name} == name) {
      return i;
    }
  }
  return -1;
}
constexpr int kPause = findAction("pause", true);
static_assert(kPause >= 0);

// The game key each of the keyboard's axes drives, and whether its byte falls as the axis goes the positive way
// (forward, up and zoom in are the low end: CGcDevice::Update).
constexpr int kAxes = 5;
constexpr int kAxisKeys[kAxes] = {7, 6, 8, 9, 133};
constexpr bool kAxisFalls[kAxes] = {false, true, false, true, true};

std::vector<int> g_bound[kActionCount];
std::vector<int> g_padBound[kActionCount];  // the controller's buttons, in the Modern layout
std::filesystem::path g_file;   // bindings.ini, once loaded
std::atomic<unsigned> g_version{1};  // changes with every edit, for prompts that show keys

// The settings overlay: while it's open no key reaches the game, and keys held when it closes wait to be let go.
std::atomic_bool g_blocked{false};
// Listening for the key to bind: the next key, mouse button or wheel notch, kept here. Escape cancels.
std::atomic_bool g_listening{false};
std::atomic_bool g_listeningPad{false};  // for a controller's button, not a key
std::atomic_int g_heard{kNoInput};
bool g_resuppress = false;  // under g_lock: at the next input update, keys held then wait to be let go

std::mutex g_lock;
bool g_down[kInputs]{};     // real inputs held
bool g_latched[kInputs]{};  // and pressed since the last input update
int g_wheelNotches[2]{};    // notches not yet played: up, down
int g_wheelPhase[2]{};
float g_wheelRest = 0.0f;
bool g_real = false;

struct ScriptedKey {
  int frame;
  int frames;
  int input;
};
std::vector<ScriptedKey> g_scripted;
int g_frame = 0;

// The game thread's view, from the last input update.
int g_context = PC_INPUT_MENU;
bool g_suppressed[kInputs]{};

std::string lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
  return text;
}

// Left and right Ctrl, Shift and Alt are one key each, as are Enter and the keypad's Enter: the left one (Enter)
// stands for both, in bindings and in what is heard, and either physical key holds it.
constexpr int kKeyPairs[][2] = {{SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL},
                                {SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT},
                                {SDL_SCANCODE_LALT, SDL_SCANCODE_RALT},
                                {SDL_SCANCODE_RETURN, SDL_SCANCODE_KP_ENTER}};

int oneKey(int input) {
  for (const auto& pair : kKeyPairs) {
    if (input == pair[1]) {
      return pair[0];
    }
  }
  return input;
}

std::string trim(const std::string& text) {
  const size_t begin = text.find_first_not_of(" \t\r\n");
  if (begin == std::string::npos) {
    return {};
  }
  return text.substr(begin, text.find_last_not_of(" \t\r\n") - begin + 1);
}

// "A, Ctrl": the inputs, or false at a name that is none. Repeats ("Left Ctrl, Right Ctrl": both Ctrl) count once.
bool parseInputs(const std::string& list, std::vector<int>* inputs, std::string* bad) {
  inputs->clear();
  std::stringstream stream{list};
  std::string name;
  while (std::getline(stream, name, ',')) {
    name = trim(name);
    if (name.empty()) {
      continue;
    }
    const int input = inputFromName(name);
    if (input < 0 || input == kOverlayKey) {
      *bad = input == kOverlayKey ? name + " (it opens the settings)" : name;
      return false;
    }
    if (std::find(inputs->begin(), inputs->end(), input) == inputs->end()) {
      inputs->push_back(input);
    }
  }
  return true;
}

std::string joinInputs(const std::vector<int>& inputs) {
  std::string text;
  for (int input : inputs) {
    text += (text.empty() ? "" : ", ") + inputName(input);
  }
  return text;
}

// Writes the bindings as they stand, with the comments that explain the file; beside the file, then moved over it.
bool writeFile(const std::filesystem::path& path) {
  std::filesystem::path temp = path;
  temp += ".new";
  std::error_code made;  // a new player's folder may not exist yet
  std::filesystem::create_directories(path.parent_path(), made);
  {
    std::ofstream file{temp, std::ios::binary | std::ios::trunc};
    if (!file) {
      std::fprintf(stderr, "bindings: can't write %s\n", temp.string().c_str());
      return false;
    }
    file << "# Medal of Honor: Rising Sun: keys and mouse buttons.\n"
            "#\n"
            "#   action = key, key, ...\n"
            "#\n"
            "# Keys are named as SDL names them: A, 1, Space, Escape, Tab, Up, F2, Keypad 1\n"
            "# (https://wiki.libsdl.org/SDL3/SDL_Scancode). Ctrl, Shift and Alt are either one of the pair, and\n"
            "# Enter is either Enter key. Mouse buttons: Mouse1 (left), Mouse2 (right), Mouse3 (middle), Mouse4,\n"
            "# Mouse5, Wheel Up, Wheel Down. Up to two keys an action. Leave the right side empty for no key. An\n"
            "# action left out keeps its default. Delete this file to get the defaults back. F1 opens the\n"
            "# settings, where the keys can be changed too; it can't be bound.\n"
            "#\n"
            "# [play] holds while you play; [menu] in the menus and on the pause screen, where the keys stand for\n"
            "# the controller's buttons the screens name.\n"
            "#\n"
            "# [pad_play] is a controller's buttons in the Modern controller layout, by place whatever the controller\n"
            "# calls them: Pad South, East, West, North (A, B, X, Y on an Xbox controller), LB, RB, LT,\n"
            "# RT, LS, RS (the sticks pressed), Up, Down, Left, Right (the D-pad), Start, Back, Paddle1 to Paddle4,\n"
            "# Touchpad, Misc1 to Misc6. The sticks move and look; the menus use the buttons they show.\n";
    bool play = false;
    for (int i = 0; i < kActionCount; ++i) {
      const Action& action = kActions[i];
      if (i == 0 || action.play != play) {
        play = action.play;
        file << "\n[" << (play ? "play" : "menu") << "]\n";
      }
      if (action.help[0] != '\0') {
        file << "# " << action.help << "\n";
      }
      file << action.name << " = " << joinInputs(g_bound[i]) << "\n";
    }
    file << "\n[pad_play]\n";
    for (int i = 0; i < kActionCount; ++i) {
      if (padBindable(i)) {
        file << kActions[i].name << " = " << joinInputs(g_padBound[i]) << "\n";
      }
    }
    if (!file) {
      std::fprintf(stderr, "bindings: can't write %s\n", temp.string().c_str());
      return false;
    }
  }
  std::error_code ec;
  std::filesystem::rename(temp, path, ec);
  if (ec) {
    std::fprintf(stderr, "bindings: can't write %s: %s\n", path.string().c_str(), ec.message().c_str());
    return false;
  }
  return true;
}

void setPadDefaults() {
  for (int i = 0; i < kActionCount; ++i) {
    std::string bad;
    if (!parseInputs(padDefaultsOf(kActions[i]), &g_padBound[i], &bad)) {
      std::fprintf(stderr, "bindings: default for %s names no button: %s\n", kActions[i].name, bad.c_str());
    }
  }
}

void setDefaults() {
  for (int i = 0; i < kActionCount; ++i) {
    std::string bad;
    if (!parseInputs(kActions[i].defaults, &g_bound[i], &bad)) {
      std::fprintf(stderr, "bindings: default for %s names no key: %s\n", kActions[i].name, bad.c_str());
    }
  }
}

void hold(int input, bool down) {
  std::lock_guard lock{g_lock};
  g_down[input] = down;
  if (down) {
    g_latched[input] = true;
  }
}

// Rebinding: a press is the input heard (bindings.hpp), not a press for the game.
bool heard(int input) {
  if (!g_listening.load() || (g_listeningPad.load() && input != SDL_SCANCODE_ESCAPE)) {
    return false;
  }
  g_heard = input == SDL_SCANCODE_ESCAPE ? kCancelled : oneKey(input);
  return true;
}

}  // namespace

int mouseInput(int sdlButton) {
  // Games number the buttons left, right, middle; SDL numbers them left, middle, right.
  switch (sdlButton) {
  case SDL_BUTTON_LEFT:
    return kMouse;
  case SDL_BUTTON_RIGHT:
    return kMouse + 1;
  case SDL_BUTTON_MIDDLE:
    return kMouse + 2;
  case SDL_BUTTON_X1:
    return kMouse + 3;
  case SDL_BUTTON_X2:
    return kMouse + 4;
  default:
    return kNoInput;
  }
}

namespace {

bool SDLCALL watchEvents(void*, SDL_Event* event) {
  const bool blocked = g_blocked.load();
  switch (event->type) {
  case SDL_EVENT_KEY_DOWN:
  case SDL_EVENT_KEY_UP:
    if (event->type == SDL_EVENT_KEY_DOWN && (event->key.mod & SDL_KMOD_ALT) != 0 &&
        (event->key.scancode == SDL_SCANCODE_RETURN || event->key.scancode == SDL_SCANCODE_KP_ENTER)) {
      break;  // Alt+Enter switches full screen (window_state.cpp); it isn't also Enter
    }
    if (!event->key.repeat && event->key.scancode > SDL_SCANCODE_UNKNOWN && event->key.scancode < SDL_SCANCODE_COUNT) {
      const bool down = event->type == SDL_EVENT_KEY_DOWN;
      if (down && event->key.scancode != kOverlayKey && heard(event->key.scancode)) {
        break;
      }
      if (!down || !blocked) {
        hold(event->key.scancode, down);
      }
    }
    break;
  case SDL_EVENT_MOUSE_BUTTON_DOWN:
  case SDL_EVENT_MOUSE_BUTTON_UP:
    if (event->button.which != SDL_TOUCH_MOUSEID && mouseInput(event->button.button) != kNoInput) {
      const int input = mouseInput(event->button.button);
      const bool down = event->type == SDL_EVENT_MOUSE_BUTTON_DOWN;
      if (down && heard(input)) {
        break;
      }
      if (!down || !blocked) {
        hold(input, down);
      }
    }
    break;
  case SDL_EVENT_MOUSE_WHEEL: {
    if (g_listening.load() && !g_listeningPad.load() && event->wheel.y != 0.0f) {
      const bool up = (event->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event->wheel.y : event->wheel.y) > 0.0f;
      heard(up ? kWheelUp : kWheelDown);
      break;
    }
    if (blocked) {
      break;
    }
    std::lock_guard lock{g_lock};
    float y = event->wheel.y;
    if (event->wheel.direction == SDL_MOUSEWHEEL_FLIPPED) {
      y = -y;
    }
    g_wheelRest += y;
    while (std::fabs(g_wheelRest) >= 1.0f) {
      const int direction = g_wheelRest > 0.0f ? 0 : 1;
      g_wheelNotches[direction] = std::min(g_wheelNotches[direction] + 1, 3);
      g_wheelRest += direction == 0 ? -1.0f : 1.0f;
    }
    break;
  }
  case SDL_EVENT_WINDOW_FOCUS_LOST: {
    std::lock_guard lock{g_lock};
    std::fill(std::begin(g_down), std::end(g_down), false);
    break;
  }
  default:
    break;
  }
  return true;
}

// The inputs held for this input update. take: it is one, so latched presses and wheel notches are used up.
void sample(bool now[kInputs], bool take) {
  std::lock_guard lock{g_lock};
  if (g_blocked.load()) {
    std::fill(now, now + kInputs, false);  // the settings overlay is open
    return;
  }
  if (!g_real) {
    std::fill(now, now + kInputs, false);
    for (const ScriptedKey& key : g_scripted) {
      if (g_frame >= key.frame && g_frame < key.frame + key.frames) {
        now[key.input] = true;
      }
    }
    for (int i = kInputPad0; i < kInputPadEnd; ++i) {  // a test's virtual controller (pad_devices.hpp)
      now[i] = now[i] || g_down[i] || g_latched[i];
      if (take) {
        g_latched[i] = false;
      }
    }
    return;
  }
  for (int i = 0; i < kInputs; ++i) {
    now[i] = g_down[i] || g_latched[i];
  }
  for (const auto& pair : kKeyPairs) {  // either key of a pair holds the one bindings name
    now[pair[0]] = now[pair[0]] || now[pair[1]];
    now[pair[1]] = false;
  }
  for (int direction = 0; direction < 2; ++direction) {
    int phase = g_wheelPhase[direction];
    if (phase == 0 && g_wheelNotches[direction] > 0) {
      phase = kWheelHold + 1;
      if (take) {
        --g_wheelNotches[direction];
      }
    }
    now[kWheelUp + direction] = phase > 1;
    if (take && phase > 0) {
      g_wheelPhase[direction] = phase - 1;
    }
  }
  if (take) {
    std::fill(std::begin(g_latched), std::end(g_latched), false);
  }
}

bool held(int action, const bool now[kInputs], bool pad) {
  const auto any = [&](const std::vector<int>& inputs) {
    return std::any_of(inputs.begin(), inputs.end(), [&](int input) { return now[input] && !g_suppressed[input]; });
  };
  return any(g_bound[action]) || (pad && any(g_padBound[action]));
}

// On the screen for typing a name, the keyboard types: its keys aren't the menus' then. Enter is done, unless the arrows
// moved the highlight last: then it presses the highlighted key, as A does.
void typeName(bool now[kInputs]) {
  static bool last[SDL_SCANCODE_COUNT]{};
  static bool arrows = false, shown = false;
  const bool show = menuKeyboard();
  const bool shift = now[SDL_SCANCODE_LSHIFT] || now[SDL_SCANCODE_RSHIFT];
  for (int i = 0; i < SDL_SCANCODE_COUNT; ++i) {
    const bool pressed = now[i] && !last[i] && shown && !g_suppressed[i];
    last[i] = now[i];
    if (!show || !now[i]) {
      continue;
    }
    const auto scancode = static_cast<SDL_Scancode>(i);
    const SDL_Keycode key = SDL_GetKeyFromScancode(scancode, shift ? SDL_KMOD_SHIFT : SDL_KMOD_NONE, false);
    std::string name;
    if (key >= 'a' && key <= 'z') {
      name = static_cast<char>(key - 'a' + 'A');
    } else if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9') || key == '.' || key == '@') {
      name = static_cast<char>(key);
    } else if (key == SDLK_SPACE) {
      name = "__";
    } else if (key == SDLK_BACKSPACE) {
      name = "BACKSPACE";
    } else if ((key == SDLK_RETURN || key == SDLK_KP_ENTER) && !arrows) {
      name = "SEND";
    } else {
      arrows |= key == SDLK_UP || key == SDLK_DOWN || key == SDLK_LEFT || key == SDLK_RIGHT;
      continue;
    }
    now[i] = false;
    if (pressed) {
      arrows = false;
      typeMenuKey(name);
    }
  }
  if (!show) {
    arrows = false;
  }
  shown = show;
}

// A mouse button or the wheel held, that the player hasn't bound in the menus.
bool freeMouse(int input, const bool now[kInputs]) {
  if (!now[input] || g_suppressed[input]) {
    return false;
  }
  for (int i = 0; i < kActionCount; ++i) {
    if (!kActions[i].play && std::find(g_bound[i].begin(), g_bound[i].end(), input) != g_bound[i].end()) {
      return false;
    }
  }
  return true;
}

// The mouse in the menus: a click presses what it is on (menuMouseKey: `clicked`), the right button and the fourth go
// back, the wheel goes up and down.
bool menuMouse(const Action& action, int clicked, const bool now[kInputs]) {
  const std::string_view name = action.name;
  return (clicked != 0 && clicked == action.target) ||
         (name == "back" && (freeMouse(kMouse + 1, now) || freeMouse(kMouse + 3, now))) ||
         (name == "up" && freeMouse(kWheelUp, now)) || (name == "down" && freeMouse(kWheelDown, now));
}

}  // namespace

void loadBindings(const std::string& userDir) {
  setDefaults();
  setPadDefaults();
  if (userDir.empty()) {
    return;
  }
  const std::filesystem::path path = std::filesystem::path{userDir} / "bindings.ini";
  g_file = path;
  std::vector<std::string> lines;
  bool missing = false;
  if (!readTextLines(path, &lines, &missing)) {
    if (missing) {
      writeFile(path);
    } else {
      // Not written over: the player's keys stay in the file for when it can be read again.
      std::fprintf(stderr, "bindings: can't read %s: the keys are the defaults, and changes to them aren't saved\n",
                   path.string().c_str());
      g_file.clear();
    }
    return;
  }
  int number = 0;
  int section = -1;  // 1 play, 0 menu
  bool pad = false;  // the section is a controller's: pad_play
  int reported = 0;
  constexpr int kReportedMost = 20;  // a file of nothing but bad lines doesn't flood the log
  for (std::string line : lines) {
    ++number;
    line = trim(line);
    if (line.empty() || line[0] == '#' || line[0] == ';') {
      continue;
    }
    const auto report = [&](const std::string& why) {
      if (++reported <= kReportedMost) {
        std::fprintf(stderr, "%s:%d: %s, ignored: %.200s\n", path.string().c_str(), number, why.c_str(),
                     line.c_str());
      } else if (reported == kReportedMost + 1) {
        std::fprintf(stderr, "%s: more lines ignored\n", path.string().c_str());
      }
    };
    if (line.front() == '[' && line.back() == ']') {
      const std::string name = lower(trim(line.substr(1, line.size() - 2)));
      pad = name == "pad_play";
      section = pad || name == "play" ? 1 : name == "menu" ? 0 : -1;
      if (section < 0) {
        report("no such section (play, menu or pad_play)");
      }
      continue;
    }
    const size_t equals = line.find('=');
    if (equals == std::string::npos) {
      report("not action = keys");
      continue;
    }
    if (section < 0) {
      report("not in [play], [menu] or [pad_play]");
      continue;
    }
    const std::string name = lower(trim(line.substr(0, equals)));
    int found = -1;
    for (int i = 0; i < kActionCount; ++i) {
      if (kActions[i].play == (section == 1) && name == kActions[i].name) {
        found = i;
      }
    }
    if (found < 0) {
      report("no such action");
      continue;
    }
    std::vector<int> inputs;
    std::string bad;
    if (!parseInputs(line.substr(equals + 1), &inputs, &bad)) {
      report("no key named " + bad);
      continue;
    }
    const bool wrong = std::any_of(inputs.begin(), inputs.end(), [&](int input) { return isPadInput(input) != pad; });
    if (wrong || (pad && kActions[found].kind == Kind::Axis)) {
      report(!pad   ? "a controller's button goes in [pad_play]"
             : wrong ? "a key goes in [play] or [menu]"
                     : "the sticks do this");
      continue;
    }
    if (static_cast<int>(inputs.size()) > kBindingSlots) {
      // An older file could hold three: the first two are kept.
      std::vector<int> dropped(inputs.begin() + kBindingSlots, inputs.end());
      inputs.resize(kBindingSlots);
      report("more than " + std::to_string(kBindingSlots) + " keys; kept " + joinInputs(inputs) + ", left out " +
             joinInputs(dropped));
    }
    (pad ? g_padBound : g_bound)[found] = inputs;
  }
}

int inputFromName(const std::string& name) {
  const std::string text = lower(name);
  for (int i = 0; i < static_cast<int>(std::size(kPadNames)); ++i) {
    if (text == lower(kPadNames[i])) {
      return kInputPad0 + i;
    }
  }
  for (int button = 1; button <= 5; ++button) {
    if (text == "mouse" + std::to_string(button)) {
      return kMouse + button - 1;
    }
  }
  if (text == "wheel up" || text == "wheelup") {
    return kWheelUp;
  }
  if (text == "wheel down" || text == "wheeldown") {
    return kWheelDown;
  }
  if (text == "ctrl" || text == "control") {
    return SDL_SCANCODE_LCTRL;
  }
  if (text == "shift") {
    return SDL_SCANCODE_LSHIFT;
  }
  if (text == "alt") {
    return SDL_SCANCODE_LALT;
  }
  if (text == "enter") {
    return SDL_SCANCODE_RETURN;
  }
  const SDL_Scancode code = SDL_GetScancodeFromName(name.c_str());
  return code == SDL_SCANCODE_UNKNOWN ? -1 : oneKey(static_cast<int>(code));
}

std::string inputName(int input) {
  if (isPadInput(input)) {
    return kPadNames[input - kInputPad0];
  }
  if (input >= kMouse && input < kWheelUp) {
    return "Mouse" + std::to_string(input - kMouse + 1);
  }
  if (input == kWheelUp) {
    return "Wheel Up";
  }
  if (input == kWheelDown) {
    return "Wheel Down";
  }
  switch (oneKey(input)) {
  case SDL_SCANCODE_LCTRL:
    return "Ctrl";
  case SDL_SCANCODE_LSHIFT:
    return "Shift";
  case SDL_SCANCODE_LALT:
    return "Alt";
  case SDL_SCANCODE_RETURN:
    return "Enter";
  default:
    return SDL_GetScancodeName(static_cast<SDL_Scancode>(input));
  }
}

std::string inputLabel(int input) {
  if (isPadInput(input)) {
    return padInputLabel(input);  // as the controller in use calls it
  }
  if (input >= kMouse && input < kWheelUp) {
    static const char* const kButtons[] = {"Left Mouse Button", "Right Mouse Button", "Middle Mouse Button",
                                           "Mouse Button 4", "Mouse Button 5"};
    return kButtons[input - kMouse];
  }
  if (input == kWheelUp) {
    return "Wheel Up";
  }
  if (input == kWheelDown) {
    return "Wheel Down";
  }
  switch (input) {
  case SDL_SCANCODE_RETURN:
  case SDL_SCANCODE_KP_ENTER:
    return "Enter";
  case SDL_SCANCODE_ESCAPE:
    return "Esc";
  case SDL_SCANCODE_LCTRL:
  case SDL_SCANCODE_RCTRL:
    return "Ctrl";
  case SDL_SCANCODE_LSHIFT:
  case SDL_SCANCODE_RSHIFT:
    return "Shift";
  case SDL_SCANCODE_LALT:
  case SDL_SCANCODE_RALT:
    return "Alt";
  case SDL_SCANCODE_UP:
    return "Up Arrow";
  case SDL_SCANCODE_DOWN:
    return "Down Arrow";
  case SDL_SCANCODE_LEFT:
    return "Left Arrow";
  case SDL_SCANCODE_RIGHT:
    return "Right Arrow";
  default:
    return input >= 0 ? inputName(input) : std::string();
  }
}

int bindingCount() { return kActionCount; }

BindingAction bindingAction(int action) {
  const Action& a = kActions[action];
  return {a.play, a.name, a.label, a.help};
}

int findBinding(const char* name, bool play) {
  for (int i = 0; i < kActionCount; ++i) {
    if (kActions[i].play == play && std::string_view{kActions[i].name} == name) {
      return i;
    }
  }
  return -1;
}

std::vector<int> boundInputs(int action) {
  std::lock_guard lock{g_lock};
  return g_bound[action];
}

std::vector<int> defaultInputs(int action) {
  std::vector<int> inputs;
  std::string bad;
  parseInputs(kActions[action].defaults, &inputs, &bad);
  return inputs;
}

// The menus get the controller itself, as the GameCube's game did (pad_play.cpp): nothing to bind there.
bool padBindable(int action) { return kActions[action].play && kActions[action].kind != Kind::Axis; }

std::vector<int> boundPadInputs(int action) {
  std::lock_guard lock{g_lock};
  return g_padBound[action];
}

std::vector<int> defaultPadInputs(int action) {
  std::vector<int> inputs;
  std::string bad;
  parseInputs(padDefaultsOf(kActions[action]), &inputs, &bad);
  return inputs;
}

void setBoundInputs(int action, const std::vector<int>& inputs) {
  std::vector<int> kept;
  for (int input : inputs) {
    input = oneKey(input);
    if (input >= 0 && input < kInputPad0 && input != kOverlayKey &&
        std::find(kept.begin(), kept.end(), input) == kept.end() && static_cast<int>(kept.size()) < kBindingSlots) {
      kept.push_back(input);
    }
  }
  {
    std::lock_guard lock{g_lock};
    g_bound[action] = kept;
  }
  ++g_version;
  saveBindings();
}

void resetBindings() {
  {
    std::lock_guard lock{g_lock};
    setDefaults();
  }
  ++g_version;
  saveBindings();
}

void setBoundPadInputs(int action, const std::vector<int>& inputs) {
  if (!padBindable(action)) {
    return;
  }
  std::vector<int> kept;
  for (int input : inputs) {
    if (isPadInput(input) && std::find(kept.begin(), kept.end(), input) == kept.end() &&
        static_cast<int>(kept.size()) < kBindingSlots) {
      kept.push_back(input);
    }
  }
  {
    std::lock_guard lock{g_lock};
    g_padBound[action] = kept;
  }
  ++g_version;
  saveBindings();
}

void resetPadBindings() {
  {
    std::lock_guard lock{g_lock};
    setPadDefaults();
  }
  ++g_version;
  saveBindings();
}

bool holdPadInput(int input, bool down) {
  if (down && g_listening.load() && g_listeningPad.load()) {
    if (input < kInputPadStickUp) {  // not the stick, which drifts and moves the player
      g_heard = input;
    }
    return true;
  }
  const bool blocked = g_blocked.load();
  if (!down || !blocked) {
    hold(input, down);
  }
  return down && blocked;
}

void releasePadInputs() {
  std::lock_guard lock{g_lock};
  std::fill(g_down + kInputPad0, g_down + kInputPadEnd, false);
  std::fill(g_latched + kInputPad0, g_latched + kInputPadEnd, false);
}

bool saveBindings() {
  if (g_file.empty()) {
    return false;
  }
  std::lock_guard lock{g_lock};
  return writeFile(g_file);
}

unsigned bindingsVersion() { return g_version.load(); }

int bindingsContext() {
  std::lock_guard lock{g_lock};
  return g_context;
}

void setBindingsBlocked(bool blocked) {
  if (g_blocked.exchange(blocked) && !blocked) {
    std::lock_guard lock{g_lock};
    g_resuppress = true;  // keys held as it closes wait to be let go
  }
}

void listenForInput(bool on, bool pad) {
  g_heard = kNoInput;
  g_listeningPad = on && pad;
  g_listening = on;
}

bool listeningForInput() { return g_listening.load(); }

int takeHeardInput() {
  const int heard = g_heard.exchange(kNoInput);
  if (heard != kNoInput) {
    g_listening = false;
  }
  return heard;
}

void hearInput(int input) {
  if (g_listening) {
    g_heard = input == SDL_SCANCODE_ESCAPE ? kCancelled : oneKey(input);
  }
}

void initBindings() {
  g_real = true;
  SDL_AddEventWatch(watchEvents, nullptr);
}

bool addScriptedKey(int frame, int frames, const std::string& name) {
  const int input = inputFromName(name);
  if (input < 0) {
    return false;
  }
  g_scripted.push_back({frame, frames, input});
  return true;
}

void setBindingsFrame(int frame) {
  std::lock_guard lock{g_lock};
  g_frame = frame;
}

int bindingsFrame() {
  std::lock_guard lock{g_lock};
  return g_frame;
}

}  // namespace pc

namespace pc {
namespace {
std::atomic_bool g_crouchHold{false}, g_noLean{false};
std::atomic_int g_crosshair{-1};
}
void setCrouchHold(bool on) { g_crouchHold = on; }
void setNoLean(bool on) { g_noLean = on; }
void setCrosshair(int shown) { g_crosshair = shown; }
}  // namespace pc

extern "C" BOOL pcCrouchHold(void) { return pc::g_crouchHold; }
extern "C" BOOL pcNoLean(void) { return pc::g_noLean; }
extern "C" int pcCrosshair(void) { return pc::g_crosshair; }

extern "C" BOOL pcInputKeys(int context, PCInputKeys* out) {
  using namespace pc;
  bool now[kInputs];
  sample(now, true);
  std::memset(out, 0, sizeof(*out));
  const bool pad = pc::padModern();  // in play the controller's buttons drive the game's keys too
  // And where the port adds to the menus, which the game doesn't know of: "PC Settings", an open list of values.
  const bool padPage = padMenuThroughKeys(context);
  int axes[kAxes]{};
  bool any = false;
  {
    std::lock_guard lock{g_lock};
    if (context != g_context || g_resuppress) {
      g_context = context;
      g_resuppress = false;
      for (int i = 0; i < kInputs; ++i) {
        g_suppressed[i] = now[i];
      }
      g_wheelNotches[0] = g_wheelNotches[1] = 0;
    }
    static bool padPageBefore = false;
    if (padPage != padPageBefore) {
      padPageBefore = padPage;
      for (int i = kInputPad0; i < kInputPadEnd; ++i) {  // the press that opened the page isn't one on it
        g_suppressed[i] = now[i];
      }
    }
    for (int i = 0; i < kInputs; ++i) {
      if (!now[i]) {
        g_suppressed[i] = false;
      }
    }
    // On the pause screen, the pause keys are START and nothing else.
    bool pauseKeys[kInputs]{};
    if (context == PC_INPUT_PAUSE) {
      for (int input : g_bound[kPause]) {
        pauseKeys[input] = true;
      }
    }
    if (context != PC_INPUT_PLAY) {
      typeName(now);
    }
    const int clicked = context != PC_INPUT_PLAY ? menuMouseKey(freeMouse(kMouse, now)) : 0;
    for (int i = 0; i < kActionCount; ++i) {
      const Action& action = kActions[i];
      bool active = false;
      if (context == PC_INPUT_PLAY) {
        active = action.play && held(i, now, pad);
      } else if (i == kPause) {
        active = context == PC_INPUT_PAUSE && held(i, now, false);
      } else if (!action.play) {
        for (int input : g_bound[i]) {
          active |= now[input] && !g_suppressed[input] && !pauseKeys[input];
        }
        active |= menuMouse(action, clicked, now);
        // Back does nothing on the first menu, there being nothing before it: it asks about quitting.
        if (std::string_view{action.name} == "back") {
          static bool before = false;
          const bool back = active || held(i, now, true);  // (a controller's too, in either layout)
          if (back && !before && menuOnTop("Single_Multiplayer_selection")) {
            askQuitGame();
          }
          before = back;
        }
        active |= padPage && held(i, now, true);
      }
      if (!active) {
        continue;
      }
      any = true;
      switch (action.kind) {
      case Kind::Key:
        out->down[action.target] = 1;
        break;
      case Kind::Axis:
        axes[action.target] += action.sign;
        break;
      case Kind::Pc:
        out->actions |= static_cast<u32>(action.target);
        break;
      }
    }
  }
  // A pause owed (focus_pause.hpp): the pause key pressed for the player, again every other update until it's taken.
  static bool pausePressed = false;
  if (context == PC_INPUT_PLAY && pauseOwed()) {
    pausePressed = !pausePressed;
    if (pausePressed) {
      out->down[kActions[kPause].target] = 1;
      any = true;
    }
  } else {
    if (context == PC_INPUT_PAUSE && pausePressed) {
      cancelPause();
    }
    pausePressed = false;
  }
  for (int axis = 0; axis < kAxes; ++axis) {
    if (axes[axis] != 0) {
      out->analog[kAxisKeys[axis]] = (axes[axis] > 0) == kAxisFalls[axis] ? 1 : 255;
    }
  }
  // The controller's moving stick, as the game reads the GameCube's (CGcDevice::Update). With keys held as well,
  // whichever goes further on each axis counts.
  if (PADStatus stick{}; context == PC_INPUT_PLAY && pad && !g_blocked.load() && padMoveStick(&stick)) {
    constexpr int kFull = 44;
    const int ways[2] = {stick.stickX, -stick.stickY};  // strafe, move
    for (int axis = 0; axis < 2; ++axis) {
      const int byte = std::max(127 + std::clamp(ways[axis], -kFull, kFull) * 127 / kFull, 1);
      u8& now = out->analog[kAxisKeys[axis]];
      if (now == 0 || std::abs(byte - 128) > std::abs(now - 128)) {
        now = static_cast<u8>(byte);
      }
    }
    any = true;
  }
  if (context != PC_INPUT_PLAY) {
    menuListKeys(out->down);
  }
  if (context == PC_INPUT_PAUSE) {
    pauseSettingsKeys(out->down);
  }
  return any ? TRUE : FALSE;
}
