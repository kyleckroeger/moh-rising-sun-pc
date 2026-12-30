// Functions of the game that no source file of the decomp gives the port's build: built like the game's own files.

#include "CAIStatus.h"
#include "CAIStatusInline.h"
#include "DebugMsg.h"
#include "GameSettings.h"
#include "ISceneNode.h"
#include "MathFun.h"
#include "SoundControls.h"

#include <pc/game_options.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>

// Empty in the released game. MOH_DEBUG=1 in the environment prints the messages.
void DebugMsg(const char* format, ...) {
  static const bool enabled = std::getenv("MOH_DEBUG") != nullptr;
  if (!enabled) {
    return;
  }
  va_list args;
  va_start(args, format);
  std::vfprintf(stderr, format, args);
  va_end(args);
}

// Defined inline or as a template in headers that some of their callers don't include. The original's compiler left a
// copy in the files that had them; clang does so only where they are used.
template int MathFunClamp<int>(int, int, int);
template float MathFunClamp<float>(float, float, float);
__attribute__((used)) static void (CMatrix::*const getSlot)(unsigned int) = &CMatrix::GetSlot;
__attribute__((used)) static void (CAIStatus::*const setVarValue)(aistatus_var, int) = &CAIStatus::SetVarValue;

// The game's rand and srand (pc/game_prelude.h renames them): Newlib's (src/newlib/stdlib/rand.c in the decomp).
static unsigned int randNext = 1;
extern "C" void pcParityDraw(void);  // pc/parity.h
void srand(unsigned int seed) { randNext = seed; }
extern "C" unsigned int ParityRandom(void) { return randNext; }  // pc/parity.h
int rand() {
  pcParityDraw();
  randNext = randNext * 1103515245 + 12345;
  return static_cast<int>(randNext & 0x7fffffff);
}

// The game's own options for the settings overlay (pc/game_options.h), changed as HandlerAudioConfig and
// HandlerHUDPreferences change them.
static SPlayerProfile* playerProfile() {
  SCoreGameSettings* settings = g_GameSettings.profile;
  if (settings == nullptr || settings->profileIndex[0] < 0 || settings->profileIndex[0] >= 4) {
    return nullptr;
  }
  return &settings->profiles[settings->profileIndex[0]];
}

extern "C" int pcGameOption(int option) {
  const SPlayerProfile* profile = playerProfile();
  if (profile == nullptr) {
    return -1;
  }
  switch (option) {
  case PC_GAME_EFFECTS_VOLUME: return static_cast<int>(profile->volumeA * 100.0f + 0.5f);
  case PC_GAME_MUSIC_VOLUME: return static_cast<int>(profile->volumeB * 100.0f + 0.5f);
  case PC_GAME_SOUND_MODE: return g_GameSettings.GetSoundModeValue(0);
  case PC_GAME_SUBTITLES: return profile->languageSelected != 0;
  case PC_GAME_CROSSHAIRS: return profile->controllerPrefs.crosshairs != 0;
  }
  return -1;
}

extern "C" BOOL pcSetGameOption(int option, int value) {
  SPlayerProfile* profile = playerProfile();
  const int most = option <= PC_GAME_MUSIC_VOLUME ? 100 : option == PC_GAME_SOUND_MODE ? 2 : 1;
  if (profile == nullptr || option < 0 || option > PC_GAME_CROSSHAIRS || value < 0 || value > most) {
    return FALSE;
  }
  switch (option) {
  case PC_GAME_EFFECTS_VOLUME:
  case PC_GAME_MUSIC_VOLUME:
    (option == PC_GAME_MUSIC_VOLUME ? profile->volumeB : profile->volumeA) = value / 100.0f;
    SoundSetVolumes(profile->volumeA, profile->volumeB);
    break;
  case PC_GAME_SOUND_MODE:
    g_GameSettings.SetSoundModeValue(0, static_cast<ESoundMode>(value));
    g_GameSettings.InitAudioFromOptions(0, true);
    break;
  case PC_GAME_SUBTITLES: profile->languageSelected = value; break;
  case PC_GAME_CROSSHAIRS: profile->controllerPrefs.crosshairs = value; break;
  }
  ++pcGameOptionChanges;
  if (option < PC_GAME_KEPT) {
    pcStoreGameOption(option, value);
  }
  return TRUE;
}

extern "C" int pcGameOptionChanges = 0;

extern "C" void pcReadGameOptions(int before[PC_GAME_KEPT]) {
  for (int i = 0; i < PC_GAME_KEPT; ++i) {
    before[i] = pcGameOption(i);
  }
}

extern "C" void pcKeepGameOptions(const int before[PC_GAME_KEPT]) {
  for (int i = 0; i < PC_GAME_KEPT; ++i) {
    const int value = pcGameOption(i);
    if (value != before[i]) {
      pcStoreGameOption(i, value);
    }
  }
}

// Only the profile: whoever reset or loaded it applies it as the game does.
extern "C" void pcRestoreGameOptions(void) {
  SPlayerProfile* profile = playerProfile();
  for (int i = 0; profile != nullptr && i < PC_GAME_KEPT; ++i) {
    const int value = pcStoredGameOption(i);
    if (value < 0 || value == pcGameOption(i)) {
      continue;
    }
    switch (i) {
    case PC_GAME_EFFECTS_VOLUME: profile->volumeA = value / 100.0f; break;
    case PC_GAME_MUSIC_VOLUME: profile->volumeB = value / 100.0f; break;
    case PC_GAME_SOUND_MODE: g_GameSettings.SetSoundModeValue(0, static_cast<ESoundMode>(value)); break;
    case PC_GAME_SUBTITLES: profile->languageSelected = value; break;
    }
  }
}
