#include "first_start.hpp"

#include "bindings.hpp"
#include "overlay_theme.hpp"
#include "settings.hpp"
#include "user_settings.hpp"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace pc {
namespace {

struct Choice {
  const char* name;
  const char* about;
  Experience experience;
};
constexpr Choice kChoices[] = {
    {"MODERN", "Widescreen, hold to crouch, walk while aiming, crosshair always shown", Experience::Modern},
    {"CLASSIC", "As on the GameCube: 4:3, press to crouch, lean while aiming", Experience::Classic},
};

bool g_open = false;
bool g_focus = false;  // the first choice takes the keyboard's focus as it opens

void centred(const char* text, const ImVec4& color) {
  ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize(text).x) * 0.5f);
  ImGui::TextColored(color, "%s", text);
}

void close() {
  g_open = false;
  setBindingsBlocked(false);  // Enter, still held, isn't the game's first press
}

}  // namespace

bool firstStartWanted(bool testRun) {
  if (experienceChosen(settings())) {
    return false;
  }
  const char* forced = std::getenv("PC_FIRST_START");
  return !testRun || (forced != nullptr && forced[0] == '1');
}

void openFirstStart() {
  g_open = g_focus = true;
  setBindingsBlocked(true);
}

bool firstStartOpen() { return g_open; }

void skipFirstStart() {
  if (g_open) {
    std::fprintf(stderr, "first start: skipped: asked again at the next start\n");
    close();
  }
}

void drawFirstStart(float scale) {
  using namespace theme;
  const ImVec2 screen = ImGui::GetIO().DisplaySize;
  ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, screen, IM_COL32(0, 0, 0, 255));
  const float width = std::min(screen.x * 0.94f, 860 * scale);
  ImGui::SetNextWindowSize({width, 0}, ImGuiCond_Always);
  ImGui::SetNextWindowPos({screen.x * 0.5f, screen.y * 0.5f}, ImGuiCond_Always, {0.5f, 0.5f});
  const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground;
  if (ImGui::Begin("##firststart", nullptr, flags)) {
    ImGui::PushFont(titleFont());
    centred("CHOOSE HOW TO PLAY", kInkBright);
    ImGui::PopFont();
    ImGui::Dummy({0, 18 * scale});
    for (const Choice& choice : kChoices) {
      const float height = 104 * scale;
      if (g_focus) {
        ImGui::SetKeyboardFocusHere();
        g_focus = false;
      }
      const bool chosen = ImGui::InvisibleButton(choice.name, {ImGui::GetContentRegionAvail().x, height},
                                                 ImGuiButtonFlags_EnableNav);
      const bool lit = ImGui::IsItemHovered() || ImGui::IsItemActive() || ImGui::IsItemFocused();
      const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
      ImDrawList* draw = ImGui::GetWindowDrawList();
      draw->AddRectFilled(min, max, ImGui::GetColorU32(lit ? kPanelHover : kPanel), 4 * scale);
      draw->AddRect(min, max, ImGui::GetColorU32(lit ? kCreamBright : kRimDim), 4 * scale, 0, (lit ? 2 : 1) * scale);
      const auto line = [&](const char* text, float y, const ImVec4& color) {
        const float w = ImGui::CalcTextSize(text).x;
        draw->AddText({(min.x + max.x - w) * 0.5f, min.y + y * scale}, ImGui::GetColorU32(color), text);
      };
      ImGui::PushFont(titleFont());
      line(choice.name, 14, lit ? kInkBright : kInkDim);
      ImGui::PopFont();
      line(choice.about, 64, lit ? kInk : kInkDim);
      if (chosen) {
        std::fprintf(stderr, "first start: %s chosen\n", choice.name);
        chooseExperience(userSettings(), settings(), choice.experience);
        close();
      }
      ImGui::Dummy({0, 6 * scale});
    }
    ImGui::Dummy({0, 10 * scale});
    centred("You can change all of this at any time: press F1.", kInkDim);
    centred("Esc: ask me next time", kInkFaint);
  }
  ImGui::End();
}

}  // namespace pc
