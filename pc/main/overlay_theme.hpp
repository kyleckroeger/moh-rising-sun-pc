// The settings overlay's look (F1), in one place to tune: this game's own typewriter, which the prompts' keys are cut
// from (game_keys.hpp): brass for rims and rules, and the keys' gold, with their brown lettering, for what is chosen, on
// black. A muted red for what needs a restart.
#pragma once

#include <imgui.h>

namespace pc::theme {

constexpr ImVec4 rgba(int r, int g, int b, float a = 1.0f) { return {r / 255.f, g / 255.f, b / 255.f, a}; }

// Panels: black, a little lighter and warmer for what the mouse is over or holds.
constexpr ImVec4 kBack = rgba(9, 9, 8, 0.96f);  // the window
constexpr ImVec4 kPopup = rgba(15, 14, 12, 0.98f);  // lists that open, tooltips
constexpr ImVec4 kPanel = rgba(28, 26, 22);  // fields, buttons
constexpr ImVec4 kPanelHover = rgba(48, 43, 34);
constexpr ImVec4 kPanelActive = rgba(68, 60, 45);
constexpr ImVec4 kHeader = rgba(84, 64, 36);  // the chosen line in a list: dark brass
constexpr ImVec4 kHeaderHover = rgba(116, 90, 50);

// Lettering: a warm white, dimmer for what matters less.
constexpr ImVec4 kInk = rgba(236, 228, 206);
constexpr ImVec4 kInkBright = rgba(255, 226, 150);  // the title, and what is being typed into (a key listened for)
constexpr ImVec4 kInkDim = rgba(164, 156, 136);
constexpr ImVec4 kInkFaint = rgba(112, 110, 102);  // disabled
constexpr ImVec4 kInkOnCream = rgba(84, 48, 30);  // on a gold face: the keys' brown

// Brass: rims round fields and the window; dark lines between rows.
constexpr ImVec4 kRim = rgba(178, 146, 86);
constexpr ImVec4 kRimDim = rgba(104, 90, 62);
constexpr ImVec4 kLine = rgba(50, 46, 38);

// The keys (drawKey), as the prompts have them.
constexpr ImVec4 kKeyFace = rgba(240, 214, 142);
constexpr ImVec4 kKeyDark = rgba(66, 53, 43);  // as SEND
constexpr ImVec4 kKeyRim = rgba(188, 188, 184);
constexpr ImVec4 kKeyOutline = rgba(6, 7, 8);  // round a key's rim

// The gold that marks what is chosen: the open tab, a ticked box, a slider's grab.
constexpr ImVec4 kCream = rgba(240, 206, 120);
constexpr ImVec4 kCreamBright = rgba(255, 234, 168);

// Only for "Restart to apply" and the like.
constexpr ImVec4 kWarn = rgba(214, 100, 76);

// What is behind the open window: the game, darkened.
constexpr ImU32 kDimBehind = IM_COL32(0, 0, 0, 160);

// Fonts (Windows' own): a typewriter face for the title, tabs and headings; a plain sans for the rest. The first
// found is used.
constexpr const char* kBodyFonts[] = {"bahnschrift.ttf", "segoeui.ttf", "arial.ttf"};
constexpr const char* kTypeFonts[] = {"courbd.ttf", "cour.ttf"};
constexpr float kTypeScale = 1.08f;  // Courier is small for its size: a little larger to match the sans
constexpr float kTitleScale = 1.6f;  // the title, against the body's size

// The typewriter face at the overlay's current size and the title's.
ImFont* typeFont();
ImFont* titleFont();

// A heading as the overlay's pages have them: typed, with a rule below.
void heading(const char* text);

}  // namespace pc::theme
