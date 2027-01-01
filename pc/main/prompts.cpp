#include "prompts.hpp"

#include "bindings.hpp"
#include "keycaps.hpp"
#include "menu_mouse.hpp"
#include "pad_devices.hpp"
#include "pad_glyphs.hpp"
#include "pad_play.hpp"

#include <SDL3/SDL_scancode.h>
#include <dolphin/gx.h>
#include <pc/prompts.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <fstream>
#include <functional>
#include <iostream>
#include <cstring>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace pc {
namespace {

enum Kind { kA, kB, kX, kY, kL, kR, kStart, kPad, kPadUp, kPadLeft, kPadDown, kPadRight, kPadUpDown, kPadLeftRight, kF1, kKinds };

// The hints' pictures: named after another console's buttons, whose places the GameCube's took.
constexpr struct {
  const char* name;
  int kind;
} kPictures[] = {{"X_button", kA},        {"Tri_button", kB},         {"Cir_button", kX},
                 {"Squ_button", kY},      {"L1_button", kL},          {"R1_button", kR},
                 {"Start_button", kStart}, {"DPad_blank", kPad},      {"DPad pulse", kPad},      {"DPad_up", kPadUp},
                 {"DPad_left", kPadLeft}, {"DPad_down", kPadDown},    {"DPad_right", kPadRight},
                 {"DPad_updown", kPadUpDown}, {"DPad_leftright", kPadLeftRight}, {"F1", kF1}};
constexpr const char* kActions[] = {"accept", "back", "x", "y", "l", "r", "start"};  // [menu], by kind

std::atomic_bool g_hints{true};
std::atomic<int> g_style{0};               // 0 automatic, 1 keyboard, 2 GameCube

// A prompt's picture as a GX texture, kept for good once made: GX reads the data when the frame is drawn, later.
struct Texture {
  std::vector<uint8_t> data;  // GX_TF_RGBA8 tiles, all mip levels
  GXTexObj obj{};
};

// The game thread's.
std::vector<std::unique_ptr<Texture>> g_madeTextures;
std::array<Texture*, kKinds> g_textures{};
unsigned g_version = 0;
std::atomic_bool g_restyled{false};  // the style changed: the pictures are made again
std::unordered_map<std::string, std::string> g_texts;
bool g_buttonsMeant = false;     // a screen about the controller is being drawn
Texture* g_replacing = nullptr;  // for the picture being drawn
bool g_pause = false;            // the pause screen is being drawn
bool g_layoutPage = false;       // and in it the controller's layout
std::unordered_map<std::string, Texture*> g_layoutKeys;  // by action
std::array<const char*, 2> g_row{};                      // the actions of the row being drawn

// The rows of the layout, by their texts, and the actions they are.
constexpr struct {
  std::string_view text;
  std::array<const char*, 2> actions;
} kRows[] = {{"Fire", {"fire"}},           {"Action/Reload", {"use", "reload"}}, {"Change Weapon", {"next_weapon"}},
             {"Grenade Throw", {"grenade"}}, {"Aim Mode", {"aim"}},                {"Jump", {"jump"}},
             {"Crouch", {"crouch"}},       {"Melee Attack", {"melee"}},          {"Sniper Zoom", {"zoom_in", "zoom_out"}}};

// Whether the prompts are the controller's own buttons (an Xbox, PlayStation or Nintendo one in use), drawn by the port
// (pad_glyphs.hpp), and not the game's GameCube pictures.
bool padPrompts() { return !keyboardPrompts() && g_style.load() != 2 && padFamily() != PadFamily::GameCube; }

// A key's label on a keycap: short, in capitals as the menus' legends are.
std::string capLabel(int input) {
  switch (input) {
  case SDL_SCANCODE_RETURN:
  case SDL_SCANCODE_KP_ENTER:
    return "ENTER";
  case SDL_SCANCODE_ESCAPE:
    return "ESC";
  case SDL_SCANCODE_BACKSPACE:
    return "BKSP";
  case SDL_SCANCODE_SPACE:
    return "SPACE";
  case SDL_SCANCODE_TAB:
    return "TAB";
  case SDL_SCANCODE_LCTRL:
  case SDL_SCANCODE_RCTRL:
    return "CTRL";
  case SDL_SCANCODE_LSHIFT:
  case SDL_SCANCODE_RSHIFT:
    return "SHIFT";
  case SDL_SCANCODE_LALT:
  case SDL_SCANCODE_RALT:
    return "ALT";
  case SDL_SCANCODE_CAPSLOCK:
    return "CAPS";
  case SDL_SCANCODE_DELETE:
    return "DEL";
  case SDL_SCANCODE_INSERT:
    return "INS";
  case SDL_SCANCODE_PAGEUP:
    return "PGUP";
  case SDL_SCANCODE_PAGEDOWN:
    return "PGDN";
  default:
    break;
  }
  std::string name = inputName(input);
  if (name.rfind("Keypad ", 0) == 0) {
    name = "NUM" + name.substr(7);
  }
  for (char& c : name) {
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  }
  return name;
}

int arrowOf(int input) {
  switch (input) {
  case SDL_SCANCODE_UP:
    return keycaps::kUp;
  case SDL_SCANCODE_RIGHT:
    return keycaps::kRight;
  case SDL_SCANCODE_DOWN:
    return keycaps::kDown;
  case SDL_SCANCODE_LEFT:
    return keycaps::kLeft;
  default:
    return keycaps::kNoArrow;
  }
}

// The first input bound to a menu action, or kNoInput.
int firstInput(const char* action, bool play) {
  const int index = findBinding(action, play);
  if (index < 0) {
    return kNoInput;
  }
  const std::vector<int> inputs = boundInputs(index);
  return inputs.empty() ? kNoInput : inputs.front();
}

keycaps::Face faceFor(int input, bool lit) {
  keycaps::Face face;
  face.lit = lit;
  face.arrow = arrowOf(input);
  if (face.arrow == keycaps::kNoArrow) {
    face.label = input == kNoInput ? "-" : capLabel(input);
  }
  return face;
}

// A key's or the mouse's picture at a size.
keycaps::Image inputPicture(int input, int width, int height) {
  if (input >= kInputMouse1 && input < kInputWheelUp) {
    return keycaps::drawMouse(input - kInputMouse1 + 1, width, height);
  }
  if (input == kInputWheelUp || input == kInputWheelDown) {
    return keycaps::drawMouse(input == kInputWheelUp ? 6 : 7, width, height);
  }
  return keycaps::drawKey(faceFor(input, false), width, height);
}

// The controller's button in the GameCube button's place.
keycaps::Image padPicture(int kind) {
  using namespace padglyphs;
  constexpr Glyph kGlyphOf[] = {kSouth, kEast, kWest, kNorth, kLeftTrigger, kRightTrigger, padglyphs::kStart};
  if (kind < kPad) {
    return draw(padFamily(), kGlyphOf[kind], 128, 128);
  }
  if (kind == kF1) {  // the button that opens the settings
    return draw(padFamily(), kBack, 128, 128);
  }
  const int lit = kind == kPadUp     ? keycaps::kUp
                  : kind == kPadLeft  ? keycaps::kLeft
                  : kind == kPadDown  ? keycaps::kDown
                  : kind == kPadRight ? keycaps::kRight
                                      : keycaps::kNoArrow;
  return draw(padFamily(), kDPad, 128, 128, lit);
}

// The picture of a button bound in the Modern layout, or its name on a key if it has none (a paddle).
keycaps::Image padInputPicture(int input) {
  const padglyphs::PadPicture picture = padglyphs::pictureOf(input);
  if (picture.glyph >= 0) {
    return padglyphs::draw(padFamily(), static_cast<padglyphs::Glyph>(picture.glyph), 128, 128, picture.lit);
  }
  return keycaps::drawKey({.label = input == kNoInput ? "-" : padInputLabel(input)}, 128, 128);
}

int firstPadInput(const char* action) {
  const std::vector<int> inputs = boundPadInputs(findBinding(action, true));
  return inputs.empty() ? kNoInput : inputs.front();
}

// The keyboard or mouse picture for a button, or the controller's.
keycaps::Image pictureFor(int kind) {
  if (padPrompts()) {
    return padPicture(kind);
  }
  if (kind == kF1) {
    return keycaps::drawKey({.label = "F1"}, 128, 128);
  }
  if (kind < kPad) {
    const int input = firstInput(kActions[kind], false);
    if (input >= kInputMouse1 && input < kInputWheelUp) {
      return keycaps::drawMouse(input - kInputMouse1 + 1, 128, 128);
    }
    if (input == kInputWheelUp || input == kInputWheelDown) {
      return keycaps::drawMouse(input == kInputWheelUp ? 6 : 7, 128, 128);
    }
    return keycaps::drawKey(faceFor(input, false), 128, 128);
  }
  constexpr const char* kDirections[4] = {"up", "left", "down", "right"};
  keycaps::Face faces[4];
  for (int i = 0; i < 4; ++i) {
    const bool lit = kind == kPadUp + i || (kind == kPadUpDown && i % 2 == 0) || (kind == kPadLeftRight && i % 2 == 1);
    faces[i] = faceFor(firstInput(kDirections[i], false), lit);
  }
  return keycaps::drawCluster(faces, 128, 128);
}

// GX_TF_RGBA8: 4x4 tiles of 64 bytes, the 16 AR pairs then the 16 GB pairs.
void appendTiles(const keycaps::Image& image, std::vector<uint8_t>& out) {
  for (int ty = 0; ty < image.height; ty += 4) {
    for (int tx = 0; tx < image.width; tx += 4) {
      uint8_t ar[32], gb[32];
      for (int i = 0; i < 16; ++i) {
        const int x = std::min(tx + i % 4, image.width - 1);
        const int y = std::min(ty + i / 4, image.height - 1);
        const uint8_t* p = &image.rgba[(static_cast<size_t>(y) * image.width + x) * 4];
        ar[i * 2] = p[3];
        ar[i * 2 + 1] = p[0];
        gb[i * 2] = p[1];
        gb[i * 2 + 1] = p[2];
      }
      out.insert(out.end(), ar, ar + 32);
      out.insert(out.end(), gb, gb + 32);
    }
  }
}

// Half the size, averaged with alpha weighting.
keycaps::Image halve(const keycaps::Image& in) {
  keycaps::Image out;
  out.width = in.width / 2;
  out.height = in.height / 2;
  out.rgba.resize(static_cast<size_t>(out.width) * out.height * 4);
  for (int y = 0; y < out.height; ++y) {
    for (int x = 0; x < out.width; ++x) {
      float sum[4]{};
      for (int k = 0; k < 4; ++k) {
        const uint8_t* p = &in.rgba[(static_cast<size_t>(y * 2 + k / 2) * in.width + x * 2 + k % 2) * 4];
        const float a = p[3] / 255.0f;
        for (int c = 0; c < 3; ++c) {
          sum[c] += p[c] * a;
        }
        sum[3] += a;
      }
      uint8_t* o = &out.rgba[(static_cast<size_t>(y) * out.width + x) * 4];
      for (int c = 0; c < 3; ++c) {
        o[c] = static_cast<uint8_t>(sum[3] > 0 ? std::min(255.0f, sum[c] / sum[3] + 0.5f) : 0);
      }
      o[3] = static_cast<uint8_t>(std::min(255.0f, sum[3] / 4 * 255 + 0.5f));
    }
  }
  return out;
}

std::unique_ptr<Texture> textureOf(keycaps::Image image) {
  auto texture = std::make_unique<Texture>();
  // Square power-of-two pictures get mipmaps, so they stay smooth drawn small; the others are drawn near their size.
  const bool mips = image.width == image.height && image.width >= 32 && (image.width & (image.width - 1)) == 0;
  const int width = image.width;
  const int height = image.height;
  int levels = 1;
  appendTiles(image, texture->data);
  while (mips && image.width > 16) {
    image = halve(image);
    appendTiles(image, texture->data);
    ++levels;
  }
  GXInitTexObj(&texture->obj, texture->data.data(), static_cast<u16>(width), static_cast<u16>(height), GX_TF_RGBA8,
               GX_CLAMP, GX_CLAMP, mips ? GX_TRUE : GX_FALSE);
  GXInitTexObjLOD(&texture->obj, mips ? GX_LIN_MIP_LIN : GX_LINEAR, GX_LINEAR, 0.0f, static_cast<float>(levels - 1),
                  0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
  return texture;
}

// Whether the keys or buttons are the port's, not one of the game's layouts.
bool ownLayout() { return keyboardPrompts() || (padPrompts() && padModern()); }

// Whether `text` has `word` at `at`, in any case, as a whole word.
bool wordAt(const std::string& text, size_t at, std::string_view word) {
  if (at + word.size() > text.size()) {
    return false;
  }
  for (size_t i = 0; i < word.size(); ++i) {
    if (std::toupper(static_cast<unsigned char>(text[at + i])) != word[i]) {
      return false;
    }
  }
  return at + word.size() == text.size() || !std::isalnum(static_cast<unsigned char>(text[at + word.size()]));
}

// What the prompts call an action: its key, or with a controller in the Modern layout its button. In the game's own
// layouts its jobs (ACTION, FIRE) keep the names the layouts' screens give them: empty. START and the menus' A and B are
// the controller's buttons in any.
std::string label(const char* action, bool play) {
  if (padPrompts()) {
    using namespace padglyphs;
    const std::string_view name{action};
    if (!play) {
      return padglyphs::name(padFamily(), name == "accept" ? kSouth : kEast);
    }
    if (padModern()) {
      const int input = firstPadInput(action);
      return input == kNoInput ? std::string("(no button)") : padInputLabel(input);
    }
    return name == "pause"  ? padglyphs::name(padFamily(), padglyphs::kStart)
           : name == "hint" ? padglyphs::name(padFamily(), kDPad) + " Right"
                            : std::string();
  }
  const int input = firstInput(action, play);
  return input == kNoInput ? std::string("(no key)") : inputLabel(input);
}

// The controls the texts name, longest first, and the actions they are ([play], or [menu] for A and B).
constexpr struct {
  std::string_view word;
  const char* action;
  bool play;
} kWords[] = {{"+CONTROL PAD RIGHT", "hint", true}, {"INFORMATION", "hint", true}, {"CALL HQ", "hint", true},
              {"SELECT", "hint", true},             {"BACK", "hint", true},        {"ACTION", "use", true},
              {"CROUCH", "crouch", true},           {"RELOAD", "reload", true},    {"START", "pause", true},
              {"MELEE", "melee", true},             {"JUMP", "jump", true},        {"FIRE", "fire", true},
              {"A", "accept", false},               {"B", "back", false}};

// The text with the controls named as the keys bound to them: after "press" or "hit", then maybe "and hold", "the" and
// quotes, and before a "button" that goes too. "Press the `ACTION' button to mount the gun." -> "Press E to mount the gun."
std::string substitute(const std::string& text, bool mark = false) {  // mark: whatever the button is bound to
  std::string out;
  size_t from = 0;
  for (size_t at = 0; at < text.size(); ++at) {
    if (at > 0 && std::isalnum(static_cast<unsigned char>(text[at - 1]))) {
      continue;
    }
    const size_t verb = wordAt(text, at, "PRESS") ? 5 : wordAt(text, at, "HIT") ? 3 : 0;
    if (verb == 0) {
      continue;
    }
    size_t end = at + verb;
    const auto skip = [&](std::string_view word) {
      size_t next = end;
      while (next < text.size() && text[next] == ' ') {
        ++next;
      }
      if (next > end && wordAt(text, next, word)) {
        end = next + word.size();
        return true;
      }
      return false;
    };
    if (skip("AND")) {
      skip("HOLD");
    }
    const size_t kept = end;
    const bool the = skip("THE");
    while (end < text.size() && (text[end] == ' ' || text[end] == '`' || text[end] == '\'')) {
      ++end;
    }
    for (const auto& word : kWords) {
      if (!wordAt(text, end, word.word)) {
        continue;
      }
      end += word.word.size();
      if (end < text.size() && text[end] == '\'') {
        ++end;
      }
      const bool button = skip("BUTTON");
      if (word.word.size() == 1 && !button && !the) {
        break;  // "press a ..."
      }
      const std::string shown = mark ? "\x01" : label(word.action, word.play);
      if (shown.empty()) {
        break;
      }
      out += text.substr(from, kept - from) + " " + shown;
      from = end;
      at = end;
      break;
    }
  }
  return out + text.substr(from);
}

// What the prompts show depends on the bindings and the device in use.
void refresh() {
  const unsigned now = (bindingsVersion() * 4099u + padDevicesVersion()) * 4u + (padModern() ? 2u : 0u) + 1u;
  if (g_restyled.exchange(false) || g_version != now) {
    g_version = now;
    g_textures.fill(nullptr);
    g_layoutKeys.clear();
    g_texts.clear();
  }
}

}  // namespace

void setPromptHints(bool on) { g_hints = on; }

void setPromptStyle(const std::string& style) {
  g_style = style == "keyboard" ? 1 : style == "gamecube" ? 2 : 0;
  g_restyled = true;
}

// The pictures are made again: Aurora's numbers for textures start again too, so the old ones would show other pictures.
void rebootPrompts() {
  g_textures.fill(nullptr);
  g_madeTextures.clear();
  g_version = 0;
  g_texts.clear();
  g_buttonsMeant = g_pause = g_layoutPage = false;
  g_replacing = nullptr;
  g_layoutKeys.clear();
}

bool keyboardPrompts() {
  const int style = g_style.load();
  return style == 1 || (style == 0 && !padInUse());
}

void printPromptTexts(const std::string& file) {
  std::ifstream in(file);
  for (std::string line; std::getline(in, line);) {
    if (const std::string now = substitute(line); now != line) {
      std::cout << line << "\n    " << now << "\n";
    }
  }
}

}  // namespace pc

using namespace pc;

extern "C" void pcPromptPackage(const char* name) {
  const std::string_view package = name != nullptr ? name : "";
  // The pause screen's list of the layout is a package a preset, over the page. The main menu's, with its picture of the
  // controller, is where a preset is chosen: it stays.
  g_pause = !package.empty() && (g_pause || package == "Pause.fng");
  g_layoutPage = g_pause && (package.rfind("ControllerPreset", 0) == 0 || package.rfind("ControllerCustom", 0) == 0 ||
                             package.rfind("Custom", 0) == 0);
  g_buttonsMeant = package.rfind("Controller", 0) == 0 || package.rfind("Custom", 0) == 0;
}

extern "C" BOOL pcPromptPicture(const char* name) {
  g_replacing = nullptr;
  if (name == nullptr || (std::strcmp(name, "F1") != 0 && !padPrompts() && (g_buttonsMeant || !keyboardPrompts()))) {
    return FALSE;
  }
  for (const auto& picture : kPictures) {
    if (std::strcmp(name, picture.name) == 0) {
      refresh();
      Texture*& texture = g_textures[picture.kind];
      if (texture == nullptr) {
        g_madeTextures.push_back(textureOf(pictureFor(picture.kind)));
        texture = g_madeTextures.back().get();
      }
      g_replacing = texture;
      return TRUE;
    }
  }
  return FALSE;
}

extern "C" int pcPromptLayoutRow(const char* name, f32 y) {
  if (!g_layoutPage || name == nullptr || !ownLayout()) {
    return -1;
  }
  const std::string_view picture = name;
  const auto starts = [&](std::string_view with) { return picture.rfind(with, 0) == 0; };
  if (starts("Move_") || starts("Rotate_")) {
    return 0;  // the arrows on the sticks' pictures
  }
  if (starts("Sticks_Left") || starts("Sticks_Right")) {
    g_row = {starts("Sticks_Left") ? "move" : "look"};
    return 1;
  }
  if (picture.find("_button(") == std::string_view::npos && !starts("DPad_left(") && !starts("DPad_right(") &&
      !starts("DPad_up(") && !starts("DPad_down(") && !starts("DPad_updown(") && !starts("DPad_leftright(")) {
    return -1;
  }
  const std::string text = menuTextOnLine("_TEXT(", y);
  for (const auto& row : kRows) {
    if (row.text == text) {
      g_row = row.actions;
      return row.actions[1] != nullptr ? 2 : 1;
    }
  }
  return -1;
}

extern "C" void pcPromptLayoutPicture(int key) {
  refresh();
  const char* action = g_row[static_cast<size_t>(key)];
  Texture*& texture = g_layoutKeys[action];
  if (texture == nullptr) {
    keycaps::Image image;
    if (padPrompts()) {
      const bool move = std::strcmp(action, "move") == 0, look = std::strcmp(action, "look") == 0;
      image = move || look ? padglyphs::draw(padFamily(), move != padSettings().southpaw ? padglyphs::kLeftStick
                                                                                         : padglyphs::kRightStick, 128, 128)
                           : padInputPicture(firstPadInput(action));
    } else if (std::strcmp(action, "move") == 0) {
      constexpr const char* kDirections[4] = {"forward", "strafe_left", "back", "strafe_right"};
      keycaps::Face faces[4];
      for (int i = 0; i < 4; ++i) {
        faces[i] = faceFor(firstInput(kDirections[i], true), false);
      }
      image = keycaps::drawCluster(faces, 128, 128);
    } else if (std::strcmp(action, "look") == 0) {
      image = keycaps::drawMouse(0, 128, 128);
    } else {
      image = inputPicture(firstInput(action, true), 128, 128);
    }
    g_madeTextures.push_back(textureOf(std::move(image)));
    texture = g_madeTextures.back().get();
  }
  g_replacing = texture;
}

extern "C" const char* pcPromptLayoutText(const char* name, const char* text) {
  return g_layoutPage && name != nullptr && std::strcmp(name, "Config name text") == 0 && ownLayout()
             ? (keyboardPrompts() ? "Keyboard and Mouse" : "Modern (Controller)")
             : text;
}

extern "C" void pcPromptPictureDone(void) { g_replacing = nullptr; }

extern "C" void pcPromptTexture(u32 unit) {
  if (g_replacing != nullptr) {
    GXLoadTexObj(&g_replacing->obj, static_cast<GXTexMapID>(unit));
  }
}

extern "C" BOOL pcPromptHidden(const char* text) {
  // Only one that starts with the button: "Press ACTION to Open Door". "Get topside. Press START to see your objectives."
  // and "At the radio, press ACTION to save your game." say what to do too.
  // Nor one that goes on in the next message: the game splits a long one after a space (BIFunc_DisplayPrompt).
  if (g_hints.load() || text == nullptr || *text == '\0' || std::string_view{text}.back() == ' ') {
    return FALSE;
  }
  return (wordAt(text, 0, "PRESS") || wordAt(text, 0, "HIT")) &&
         substitute(text, true).find('\x01') != std::string::npos;
}

extern "C" const char* pcPromptText(const char* text) {
  if (text == nullptr || g_buttonsMeant || (!keyboardPrompts() && !padPrompts())) {
    return text;
  }
  refresh();
  auto found = g_texts.find(text);
  if (found == g_texts.end()) {
    if (g_texts.size() > 1024) {
      g_texts.clear();
    }
    found = g_texts.emplace(text, substitute(text)).first;
  }
  return found->second == text ? text : found->second.c_str();
}
