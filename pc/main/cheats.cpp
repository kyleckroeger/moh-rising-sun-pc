#include "cheats.hpp"

#include "bindings.hpp"
#include "disc.hpp"
#include "overlay_theme.hpp"
#include "settings_overlay.hpp"

#include <imgui.h>
#include <pc/cheats.h>
#include <pc/input.h>

#include <chrono>
#include <cstdio>
#include <iterator>
#include <string>
#include <utility>

namespace {

struct CheatSwitch {
  const char* label;  // the Bonus screen's name
  const char* help;
};

// By pc/cheats.h's numbers.
constexpr CheatSwitch kCheats[] = {
    {"All Replay Items", "Puts the items that are only there when a level is replayed in it the first time too, from the "
                         "next level that loads."},
    {"Unlimited Ammo", "Your clip never empties and your spare ammunition never runs out."},
    {"Silver Bullet", "Any hit kills an enemy soldier."},
    {"Bullet Shield", "Bullets are stopped before they reach you."},
    {"Rubber Grenades", "Grenades bounce off everything without slowing down."},
    {"Men With Hats", "Soldiers wear random objects from the level in place of helmets, from the next level that loads."},
    {"Always Sniper", "Aiming any weapon zooms like a sniper rifle."},
    {"Achilles Head", "Soldiers are hurt only by hits to the head or neck."},
    {"Invisible Soldiers", "Soldiers, allies too, can't be seen: only what they wear and carry shows."},
    {"Perfectionist Mode", "Any bullet or explosion that hits you kills you."},
    {"Immortality", "Nothing can hurt you."},
    {"SlowMOH", "Each jump slows the game down for a while."},
    {"Huge arms", "Soldiers have huge arms. A password turns it on in the original; the Bonus screen doesn't list it."},
};
static_assert(std::size(kCheats) == PC_CHEAT_COUNT);

// The campaign in the story's order. The number is the level's folder on the disc.
struct Level {
  int number;
  int disc;
  const char* name;
};
constexpr Level kLevels[] = {
    {1, 1, "Day of Infamy"},
    {11, 1, "Pearl Harbor"},
    {2, 1, "Fall of the Philippines"},
    {3, 1, "Midnight Raid on Guadalcanal"},
    {4, 1, "Pistol Pete Showdown"},
    {5, 1, "Singapore Sling"},
    {7, 2, "In Search of Yamashita's Gold"},
    {8, 2, "A Bridge on the River Kwai"},
    {9, 2, "Supercarrier Sabotage"},
};

using Clock = std::chrono::steady_clock;
constexpr auto kConfirmFor = std::chrono::seconds(5);  // how long Start's first click waits for the second

// All on the game thread.
unsigned g_flags = 0;
unsigned g_turnedOff = 0;
unsigned g_requests = 0;
int g_levelWanted = 0;
size_t g_picked = 0;     // the level select's choice, of kLevels
bool g_confirm = false;  // Start was clicked once: the next click starts the level
Clock::time_point g_confirmAt;
int g_drawnFrame = -1;  // ImGui's frame the page was last drawn in
std::string g_status;   // what the page last did

std::string levelLabel(const Level& level) {
  return std::string(level.name) + (level.disc == 2 ? "  (disc 2)" : "");
}

void tooltip(const char* text) {
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
    ImGui::SetNextWindowSize({ImGui::GetFontSize() * 24, 0});
    ImGui::BeginTooltip();
    ImGui::TextWrapped("%s", text);
    ImGui::EndTooltip();
  }
}

void note(const char* text) {
  ImGui::PushStyleColor(ImGuiCol_Text, pc::theme::kInkDim);
  ImGui::TextWrapped("%s", text);
  ImGui::PopStyleColor();
}

}  // namespace

namespace pc {

unsigned cheatFlags() { return g_flags; }

void rebootCheats() {
  g_turnedOff = 0;
  g_requests = 0;
  g_levelWanted = 0;
  g_confirm = false;
  g_status.clear();
}

void requestLevel(int number) { g_levelWanted = number; }

void restoreCheatFlags(unsigned flags) {
  g_flags = flags;
  if (flags != 0) {
    std::fprintf(stderr, "cheats: on from the start (0x%x)\n", flags);
  }
}

void drawCheatsPage() {
  const bool inLevel = bindingsContext() == PC_INPUT_PLAY || bindingsContext() == PC_INPUT_PAUSE;
  // Start's first click is forgotten once the page was away (another tab, or the overlay closed) or after a while.
  const int frame = ImGui::GetFrameCount();
  if (g_drawnFrame != frame - 1 || Clock::now() - g_confirmAt > kConfirmFor) {
    g_confirm = false;
  }
  if (g_drawnFrame != frame - 1) {
    g_status.clear();
  }
  g_drawnFrame = frame;
  note("The game's own cheats, named as on its Bonus screen, where a password or a reward unlocks each. A switch here "
       "works at once, beside the Bonus screen's, and stays on from level to level; all are off when the game starts.");
  theme::heading("Cheats");
  const float column = ImGui::GetFontSize() * 17;
  for (unsigned i = 0; i < PC_CHEAT_COUNT; ++i) {
    if (i % 3 != 0) {
      ImGui::SameLine(column * static_cast<float>(i % 3));
    }
    const unsigned bit = 1u << i;
    bool on = (g_flags & bit) != 0;
    if (ImGui::Checkbox(kCheats[i].label, &on)) {
      g_flags = on ? g_flags | bit : g_flags & ~bit;
      g_turnedOff = on ? g_turnedOff & ~bit : g_turnedOff | bit;
      std::fprintf(stderr, "cheats: %s %s\n", kCheats[i].label, on ? "on" : "off");
    }
    tooltip(kCheats[i].help);
  }

  theme::heading("Now");
  ImGui::BeginDisabled(!inLevel);
  if (ImGui::Button("Give ammo")) {
    g_requests |= PC_CHEAT_GIVE_AMMO;
    g_status = "Every weapon you carry is full.";
  }
  tooltip("Fills every weapon you carry, clip and spare ammunition, and your grenades.");
  ImGui::SameLine();
  if (ImGui::Button("Full health")) {
    g_requests |= PC_CHEAT_FULL_HEALTH;
    g_status = "Your health is full.";
  }
  tooltip("Fills your health.");
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::TextDisabled("%s", inLevel ? g_status.c_str() : "In a level only");

  theme::heading("Level select");
  note("Starts any level of the campaign with your profile. Anything not saved in the level in progress is lost.");
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 22);
  if (ImGui::BeginCombo("##level", levelLabel(kLevels[g_picked]).c_str(), ImGuiComboFlags_HeightLargest)) {
    for (size_t i = 0; i < std::size(kLevels); ++i) {
      if (ImGui::Selectable(levelLabel(kLevels[i]).c_str(), i == g_picked)) {
        g_picked = i;
        g_confirm = false;
      }
      if (i == g_picked) {
        ImGui::SetItemDefaultFocus();
      }
    }
    ImGui::EndCombo();
  }
  ImGui::SameLine();
  if (kLevels[g_picked].disc == 2 && !secondDiscKnown()) {
    if (ImGui::Button("Choose disc 2's image...")) {
      chooseSecondDisc();
    }
    return;
  }
  if (ImGui::Button(g_confirm ? "Leave this game and start it" : "Start")) {
    if (g_confirm) {
      g_levelWanted = kLevels[g_picked].number;
      std::fprintf(stderr, "cheats: starting level %d, %s\n", g_levelWanted, kLevels[g_picked].name);
      closeOverlay();
    }
    g_confirm = !g_confirm;
    g_confirmAt = Clock::now();
  }
}

}  // namespace pc

extern "C" {

unsigned int pcCheatFlags(void) { return g_flags; }
unsigned int pcTakeCheatsTurnedOff(void) { return std::exchange(g_turnedOff, 0); }
unsigned int pcTakeCheatRequests(void) { return std::exchange(g_requests, 0); }
int pcTakeLevelRequest(void) { return std::exchange(g_levelWanted, 0); }

}  // extern "C"
