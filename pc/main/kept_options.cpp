// The game's own options that settings.ini keeps too (pcKeepGameOptions, pc/game_options.h).
#include "settings.hpp"
#include "user_settings.hpp"

#include <pc/game_options.h>

#include <cstdlib>
#include <string>

namespace {

struct Kept {
  const char* key;
  const char* names[3];  // of the values 0, 1 and 2; none: a number from 0 to 100
};
constexpr Kept kKept[PC_GAME_KEPT] = {{"effects_volume", {}},
                                      {"music_volume", {}},
                                      {"sound_mode", {"mono", "stereo", "surround"}},
                                      {"subtitles", {"off", "on", nullptr}}};

}  // namespace

extern "C" int pcStoredGameOption(int option) {
  const Kept& kept = kKept[option];
  const std::string value = pc::settings().get(kept.key);
  if (kept.names[0] == nullptr) {
    char* end = nullptr;
    const long number = std::strtol(value.c_str(), &end, 10);
    return !value.empty() && *end == '\0' && number >= 0 && number <= 100 ? static_cast<int>(number) : -1;
  }
  for (int i = 0; i < 3; ++i) {
    if (kept.names[i] != nullptr && value == kept.names[i]) {
      return i;
    }
  }
  return -1;
}

extern "C" void pcStoreGameOption(int option, int value) {
  if (pcStoredGameOption(option) == value) {
    return;
  }
  const Kept& kept = kKept[option];
  pc::settings().set(kept.key, kept.names[0] != nullptr ? kept.names[value] : std::to_string(value));
  pc::settings().save();
}

extern "C" int pcSubtitleLanguage(int language) {
  // ELanguages, the game's g_LanguageDir
  static constexpr struct {
    const char* name;
    int language;
  } kLanguages[] = {{"spanish", 2}, {"italian", 3}, {"german", 4}, {"french", 5}, {"dutch", 6}, {"swedish", 7},
                    {"danish", 8}};
  const std::string chosen = pc::userSettings().get("subtitle_language");
  for (const auto& entry : kLanguages) {
    if (chosen == entry.name) {
      return entry.language;
    }
  }
  return language;
}
