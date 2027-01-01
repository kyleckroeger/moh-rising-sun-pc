// Command line of the game executable.
#pragma once

#include <array>
#include <string>
#include <vector>

namespace pc {

struct Options {
  std::string disc;          // the player's image of disc 1
  std::string disc2;         // and of disc 2; empty: look beside disc 1 (disc.cpp)
  std::string userPath;      // saves and settings; empty: under %APPDATA%
  std::string dumpDir;       // write frames here as .ppm
  std::string dumpAudio;     // write the sound here as a .wav
  int audioBufferMs = -1;    // sound kept queued on the device; -1: the default (audio_output.hpp)
  bool audioStats = false;   // print the sound's timing every 10 s
  bool playSound = false;    // for tests: play sound even with --headless
  int audioProbe = 0;        // for tests: 1 measure the delay from AX's mix to Windows' mixer's output, 2 gaps
  int audioGoneFrom = 0;     // for tests: no sound device between these seconds (audio_output.hpp)
  int audioGoneTo = 0;
  std::string audioOutput;   // shared, exclusive or sdl; empty: settings.ini's, else shared
  std::string restartState;  // the block the last run left (restart.cpp)
  std::string level;         // start here (start_level.hpp)
  std::string playerLog;     // where the player is and looks, a line an update (start_level.hpp)
  std::string healthLog;     // the player's and the soldiers' health, a line an update (start_level.hpp)
  int winAfter = 0;          // win each level after this many updates (start_level.hpp)
  std::string presses;       // scripted input (keyboard.hpp)
  std::string aspect;        // fill or original; empty: settings.ini's
  bool widePass = true;      // --wide-pass off
  int dumpMemory = 0;        // with wideStats: also write game memory at this frame
  std::string wideStats;     // write the wide pass's costs here
  int width = 0;             // the window, or the picture with --headless; 0 for the default
  int height = 0;
  int dumpEvery = 60;
  unsigned long long restartHandover = 0;  // the event the process before waits on to close its window (restart.cpp)
  bool verifyDisc = false;
  unsigned cheats = 0;  // for tests
  int warp = 0;         // for tests
  bool allWeapons = false;
  std::string places;   // --goto, for tests
  int saveAfter = 0;    // for tests
  int crashTest = 0;             // for tests: crash at this frame
  bool crashTestAbort = false;  // by abort() rather than an access violation
  int exitAfter = 0;  // frames; 0 runs until the window closes
  bool headless = false;
  bool lockstep = false;  // reproducible runs (pcOSSetLockstep); no sound output
  bool fullscreen = false;
  int vsync = -1;            // -1: settings.ini's
  std::string prompts;       // the buttons the prompts show: auto (also empty), keyboard or gamecube
  std::string promptTexts;   // print this file's texts with keys for buttons (prompts.hpp)
  std::string uiDump;        // draw the settings overlay in software into pictures here (settings_overlay.hpp)
  std::string parity;               // write the parity trace here (pc/parity.h)
  bool parityDraws = false;
  int parityEvery = 5;              // updates from one record to the next
  int parityLength = 1500;          // updates to play
  std::string match;        // --level 2_N's match: teams,ff,weapons=3,... (start_level.cpp)
  std::string parityBot;    // a file of commands for the player to carry out instead (pc/parity/parity_trace.cpp)
  std::vector<std::array<float, 6>> parityGoto;  // an update, x, y, z, yaw, pitch: put the player there instead of playing
  bool parityTour = false;
  bool parityOnward = false;
  bool parityRays = false;
  bool parityShots = false;
  bool parityLean = false;
  bool parityFight = false;
  bool parityFree = false;
  bool parityCrouch = false;
  bool parityMortal = false;
  int parityDifficulty = 0;
  std::string fingerprint;          // write hashes of game state here (fingerprint.hpp)
  std::string dumpState;            // FRAME+FRAME...,PREFIX: and those frames' state
  bool restartInPlace = true;      // a level's end restarts in this process (inplace_restart.hpp)
  int restartEvery = 0;            // for tests: start one of restartLevels, in turn, every this many frames
  std::vector<int> restartLevels;  // by their numbers in the level select (cheats.cpp)
  int windowTest = 0;        // from this frame, try full screen and back (window_state.hpp)
  int fps = -1;              // -1: settings.ini's; -2: the display's rate; 0: no limit
  int smoothMotion = -1;     // -1: settings.ini's
  bool latency = false;
  std::string viewLog;       // write each game frame's camera here (smooth_view.hpp)
  std::string blendLog;      // and what was blended (draw_tags.hpp)
  std::vector<float> blendTest;  // redraw every frame at these alphas and compare (smooth_view.hpp)
  int blendTestFrom = 0;
  bool verbose = false;
};

// Fills options from the command line, then MOH_RISING_SUN_DISC. Prints a
// message and exits if it can't.
Options parseOptions(int argc, char** argv);

}  // namespace pc
