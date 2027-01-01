#include "options.hpp"

#include "console.hpp"
#include "git_version.h"
#include "version.h"

#include <sstream>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iterator>

#include <windows.h>

/* Leaves without running the game's static destructors, which expect a game that started. */
[[noreturn]] static void quit(int status) {
  std::fflush(nullptr);
  std::_Exit(status);
}

namespace pc {
namespace {

constexpr char kUsage[] =
    R"(usage: moh_rising_sun [options] [DISC_IMAGE]

DISC_IMAGE is your own copy of Medal of Honor: Rising Sun (USA, disc 1, GR8E69): .iso, .rvz and the
other formats Dolphin writes. The environment variable MOH_RISING_SUN_DISC can name it too.
Without either, the game asks once and remembers the image in settings.ini.

  --disc2 FILE       your image of disc 2. Without it, or MOH_RISING_SUN_DISC2, the game looks beside disc 1 for a
                     file of the same name with "Disc 2" in place of "Disc 1"
  --user DIR         keep saves and settings in DIR
  --size WxH         the window's size, or with --headless the picture's
  --aspect SHAPE     fill: the picture takes the window's shape, and shows more to the sides on a wide one; original:
                     the game's 4:3 shape with black bars. Also aspect = SHAPE in settings.ini; fill by default
  --wide-pass off    for tests: draw a wider picture's sides only as far as the game's own 4:3 culling goes
  --wide-stats FILE  for tests: write what the wide pass cost, frame by frame, to FILE as .csv,
                     with a checksum of game memory; --dump-memory N writes frame N's memory to FILE.mem
  --fullscreen       start in full screen
  --no-vsync         don't wait for the display
  --prompts P        for tests: the buttons the menus and hints show: auto (those of what was used last), keyboard or
                     gamecube
  --prompt-texts FILE  for tests: print the file's lines that name buttons as the keyboard's prompts show them
  --ui-dump DIR      for tests: draw the settings (F1) in software over the dumped frames, into DIR;
                     --press FRAME:ui=ACTION works them (open, close, tab:NAME, click:X/Y, set:KEY=VALUE, skip...)
  --window-test N    for tests: from frame N, switch to full screen and back, minimise and restore
  --fps N            show at most N frames a second (display: the display's rate, the default; max: no limit). The
                     game updates 30 times a second whatever this is; frames between updates move smoothly
  --smooth-motion on|off  off: show only the game's own 30 frames. Both are in settings.ini too (fps, smooth_motion)
  --latency          print what was shown every 5 seconds
  --view-log FILE    for tests: write each game frame's camera, and how well it was foreseen, to FILE as .csv
  --blend-log FILE   for tests: write what moved between updates in each frame to FILE as .csv
  --blend-test A,B   for tests: redraw every game frame at these points between updates (0 to 1) and compare them
                     with the game's frames, in blend_test.csv in --dump-frames' folder; --blend-test-from N
  --headless         draw without a window, and play no sound
  --dump-frames DIR  write frames to DIR as .ppm files
  --dump-every N     write every Nth frame (default 60)
  --dump-audio FILE  write the sound to FILE as a .wav (the game's mix, before master_volume)
  --audio-output O   shared (the default): Windows' shared mode, the sound mixed just in time for the device;
                     exclusive: the sound device for the game alone, at its shortest period (other programs
                     go quiet while the game runs); sdl: SDL's output with a 20 ms queue.
                     Or audio_output = O in settings.ini
  --audio-buffer MS  shared and exclusive: start mixing MS milliseconds before the device needs the sound
                     (default 4); sdl: keep at least MS queued (default 20). Less is a shorter wait from a
                     shot to its sound. Each underrun (a gap, heard as a crackle) or near miss adds 1 to 3 ms
                     (sdl: 5), up to 30 (sdl: 100), and each 10 s without one takes some off again
  --audio-stats      print the sound's timing every 10 s: what is queued, the device's buffer, underruns
  --audio-probe      for tests, with --audio-stats: replace the sound with quiet clicks and measure when each
                     leaves Windows' mixer (a loopback capture); nothing else may play meanwhile
  --audio-gap-probe  for tests, with --audio-stats: replace the sound with a quiet steady tone and count the
                     gaps in it as it leaves Windows' mixer: the underruns as heard
  --audio-gone A-B   for tests: act as if there were no sound device from second A to second B (0-10: none at the
                     start)
  --play-sound       for tests: play sound on the sound device even with --headless
  --exit-after N     stop after N frames
  --level M_L        for tests: start mission M, level L (1_1 to 1_5 and 1_11 on the first disc) without the
                     shell; mission 5 is the co-op campaign, which the original plays with another program: here
                     its levels load with one player, and some crash
  --match LIST       for tests, with --level 2_N: the match: teams,ff,weapons=N,time=MINUTES,kills=N,bots=N,character=N,
                     skins=N/N/... (the bots' characters); what isn't named is as the menu has it
  --warp N           for tests: every N updates, move the player to a random place in the level
  --goto LIST        for tests: put the player at places at given updates of a level: UPDATE:X:Y:Z:HEADING,...
                     (the game's coordinates, Z up; the heading in degrees)
  --all-weapons      for tests: the player has every weapon the level has, full, and the log names the one in hand
  --cheats HEX       for tests: start with these cheats on, a bit for each of pc/cheats.h's numbers
  --save-after N     for tests: after N updates in a level, put the player beside its first save point
  --health-log FILE  for tests: write a line for each update of a level: its number, the player's health, rounds in the
                     weapon and in reserve, then each soldier's health as NUMBER:HEALTH
  --player-log FILE  for tests: write a line for each update of a level: the frame, the player's place, yaw and pitch in
                     radians, whether crouched, rounds in the weapon, and its number (tools/pad_check.py)
  --win-after N      for tests: win each level after N updates, as its script would
  --restart-every N:LEVEL,...  for tests: every N frames, start the next of these levels (1 to 5 and 11, over and
                     over) as the settings' level select does
  --parity FILE      for tests, with --lockstep and --level: play the parity script and write its trace to FILE,
                     to compare with the original's (tools/original.py)
  --parity-draws     for tests: also print the callers of every random number the game takes
  --parity-every N   for tests: write a record every N updates (5)
  --parity-length N  for tests: play N updates (1500)
  --parity-goto UPDATE:X,Y,Z[,YAW,PITCH]  for tests: instead of playing the script, put the player there at that
                     update of the trace (0,0: only turn it), unhurt, and record each soldier too; again for more
                     places (original.py's --goto)
  --parity-tour      for tests: instead, visit every trigger and enemy (tools/enemy_watch.py)
  --parity-fight     for tests: a tour on which the player attacks each enemy
  --parity-rays      for tests: a tour that fires rays at soldiers and the world from each place
  --parity-shots     for tests: the same, and it fires bullets of every weapon, and records every bullet
  --parity-lean      for tests: a tour on which the player leans out while aiming
  --parity-mortal    for tests: a tour on which the player dies once, after update 3000, and starts again
  --parity-onward    for tests: a tour without the first 60 m
  --parity-crouch    for tests: a tour crouched
  --parity-difficulty N  for tests: play at this difficulty (1 easy, 2 normal, 3 hard)
  --parity-free      for tests: in real time, without the comparison's fixed update length and seed
  --fingerprint FILE for tests: every 50 frames, write a hash of game state to FILE (tools/golden.py)
  --dump-state F+F...,PREFIX  for tests: write game memory and the game's globals at frames F, as the
                     fingerprint sees them, to PREFIX<F>.bin, .gdata.bin and .gbss.bin
  --restart-mode M   how a level's end starts the game's program again: inplace (the default) in this process, or
                     process in a new one
  --press LIST       press controller buttons at given frames, for tests: FRAME:BUTTON,..., or hold
                     them from one frame through another: FROM-TO:BUTTON
                     (start a b x y z l r up down left right; forward back strafeleft straferight on the main
                     stick, lookup lookdown lookleft lookright on the C stick; key=NAME for a key or mouse
                     button as bindings.ini names it; pad=attach:xbox (ps4 ps5 switch gamecube), pad=detach,
                     pad=BUTTON (south east west north lb rb lt rt ls rs up down left right start back) and
                     pad=leftx+ and the like for a virtual controller; mousex=N, mousey=N to move the mouse N counts (at each
                     frame of FROM-TO); point=X/Y to
                     point at a place in a menu; sweep to point at each of its buttons in turn)
  --lockstep         for tests: game time moves only when the game waits, so the same presses give the same
                     game every time, as fast as the PC can go
  --verify-disc      check the disc image's game files against a known good dump, and quit
  --crash-test N[,abort]  for tests: crash at frame N (an access violation, or abort()), to check the crash report
  --version          print the version
  --verbose          log everything Aurora reports
)";

[[noreturn]] void fail(const char* format, const char* what) {
  std::fprintf(stderr, format, what);
  std::fputs("\n\n", stderr);
  std::fputs(kUsage, stderr);
  if (!hasOutput()) {  // started from a shortcut, say: nowhere to print, so say it in a message
    char message[1024];
    std::snprintf(message, sizeof message, format, what);
    std::strncat(message, "\n\nmoh_rising_sun --help in a terminal lists the options.",
                 sizeof message - std::strlen(message) - 1);
    MessageBoxA(nullptr, message, "Medal of Honor Rising Sun", MB_OK | MB_ICONERROR);
  }
  quit(2);
}

}  // namespace

Options parseOptions(int argc, char** argv) {
  Options o;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    const auto value = [&]() -> const char* {
      if (i + 1 >= argc) {
        fail("%s needs a value", arg.c_str());
      }
      return argv[++i];
    };
    const auto number = [&] {
      const char* text = value();
      char* end = nullptr;
      const long n = std::strtol(text, &end, 10);
      if (*text == '\0' || *end != '\0' || n < 1 || n > 1'000'000'000) {
        fail("not a positive number: %s", text);
      }
      return static_cast<int>(n);
    };
    if (arg == "--disc2") {
      o.disc2 = value();
    } else if (arg == "--user") {
      o.userPath = value();
    } else if (arg == "--dump-frames") {
      o.dumpDir = value();
    } else if (arg == "--dump-every") {
      o.dumpEvery = number();
    } else if (arg == "--dump-audio") {
      o.dumpAudio = value();
    } else if (arg == "--audio-buffer") {
      const char* text = argv[i + 1];
      const int n = number();
      if (n < 1 || n > 500) {
        fail("--audio-buffer: not 1 to 500 ms: %s", text);
      }
      o.audioBufferMs = n;
    } else if (arg == "--audio-stats") {
      o.audioStats = true;
    } else if (arg == "--play-sound") {
      o.playSound = true;
    } else if (arg == "--audio-probe") {
      o.audioProbe = 1;
    } else if (arg == "--audio-gap-probe") {
      o.audioProbe = 2;
    } else if (arg == "--audio-gone") {
      const std::string text = value();
      char rest = 0;
      if (std::sscanf(text.c_str(), "%d-%d%c", &o.audioGoneFrom, &o.audioGoneTo, &rest) != 2 || o.audioGoneFrom < 0 ||
          o.audioGoneTo <= o.audioGoneFrom) {
        fail("--audio-gone is A-B, in seconds, not %s", text.c_str());
      }
    } else if (arg == "--audio-output") {
      o.audioOutput = value();
    } else if (arg == "--exit-after") {
      o.exitAfter = number();
    } else if (arg == "--match") {
      o.match = value();
    } else if (arg == "--level") {
      o.level = value();
    } else if (arg == "--save-after") {
      o.saveAfter = number();
    } else if (arg == "--health-log") {
      o.healthLog = value();
    } else if (arg == "--player-log") {
      o.playerLog = value();
    } else if (arg == "--win-after") {
      o.winAfter = number();
    } else if (arg == "--parity") {
      o.parity = value();
    } else if (arg == "--parity-draws") {
      o.parityDraws = true;
    } else if (arg == "--parity-every") {
      o.parityEvery = std::max(1, std::atoi(value()));
    } else if (arg == "--parity-length") {
      o.parityLength = std::max(1, std::atoi(value()));
    } else if (arg == "--parity-bot") {
      o.parityBot = value();
    } else if (arg == "--parity-tour") {
      o.parityTour = true;
    } else if (arg == "--parity-onward") {
      o.parityOnward = true;
    } else if (arg == "--parity-fight") {
      o.parityTour = o.parityFight = true;
    } else if (arg == "--parity-rays") {
      o.parityTour = o.parityRays = true;
    } else if (arg == "--parity-shots") {
      o.parityTour = o.parityRays = o.parityShots = true;
    } else if (arg == "--parity-lean") {
      o.parityLean = true;
    } else if (arg == "--parity-mortal") {
      o.parityMortal = true;
    } else if (arg == "--parity-crouch") {
      o.parityCrouch = true;
    } else if (arg == "--parity-difficulty") {
      o.parityDifficulty = number();
    } else if (arg == "--parity-free") {
      o.parityFree = true;
    } else if (arg == "--parity-goto") {
      std::array<float, 6> p{};
      if (std::sscanf(value(), "%f:%f,%f,%f,%f,%f", &p[0], &p[1], &p[2], &p[3], &p[4], &p[5]) < 4) {
        std::fprintf(stderr, "--parity-goto wants UPDATE:X,Y,Z[,YAW,PITCH]\n");
        std::exit(2);
      }
      o.parityGoto.push_back(p);
    } else if (arg == "--fingerprint") {
      o.fingerprint = value();
    } else if (arg == "--dump-state") {
      o.dumpState = value();
    } else if (arg == "--restart-mode") {
      const std::string mode = value();
      if (mode != "inplace" && mode != "process") {
        fail("--restart-mode is inplace or process, not %s", mode.c_str());
      }
      o.restartInPlace = mode == "inplace";
    } else if (arg == "--restart-every") {
      const char* text = value();
      char* end = nullptr;
      o.restartEvery = static_cast<int>(std::strtol(text, &end, 10));
      while (*end == ':' || *end == ',') {
        o.restartLevels.push_back(static_cast<int>(std::strtol(end + 1, &end, 10)));
      }
      if (o.restartEvery <= 0 || *end != '\0' || o.restartLevels.empty()) {
        fail("--restart-every is N:LEVEL[,LEVEL...], not %s", text);
      }
    } else if (arg == "--press") {
      o.presses = value();
    } else if (arg == "--restart-state") {  // internal: restart.cpp passes it
      o.restartState = value();
    } else if (arg == "--aspect") {
      o.aspect = value();
      if (o.aspect != "fill" && o.aspect != "original") {
        fail("--aspect: fill or original, not %s", o.aspect.c_str());
      }
    } else if (arg == "--wide-pass") {
      const std::string text = value();
      if (text != "on" && text != "off") {
        fail("--wide-pass: on or off, not %s", text.c_str());
      }
      o.widePass = text == "on";
    } else if (arg == "--dump-memory") {
      o.dumpMemory = number();
    } else if (arg == "--wide-stats") {
      o.wideStats = value();
    } else if (arg == "--size") {
      const char* text = value();
      char end = 0;
      if (std::sscanf(text, "%dx%d%c", &o.width, &o.height, &end) != 2 || o.width < 320 || o.height < 240 ||
          o.width > 16384 || o.height > 16384) {
        fail("--size: not WxH: %s", text);
      }
    } else if (arg == "--lockstep") {
      o.lockstep = true;
    } else if (arg == "--headless") {
      o.headless = true;
    } else if (arg == "--fullscreen") {
      o.fullscreen = true;
    } else if (arg == "--prompts") {
      o.prompts = value();
      if (o.prompts != "auto" && o.prompts != "keyboard" && o.prompts != "gamecube") {
        fail("--prompts: auto, keyboard or gamecube, not %s", o.prompts.c_str());
      }
    } else if (arg == "--prompt-texts") {
      o.promptTexts = value();
    } else if (arg == "--ui-dump") {
      o.uiDump = value();
    } else if (arg == "--window-test") {
      o.windowTest = number();
    } else if (arg == "--fps") {
      const std::string text = value();
      o.fps = text == "display" ? -2 : text == "max" ? 0 : std::atoi(text.c_str());
      if (o.fps == 0 && text != "max") {
        fail("--fps: a number, display or max, not %s", text.c_str());
      }
    } else if (arg == "--smooth-motion") {
      const std::string text = value();
      if (text != "on" && text != "off") {
        fail("--smooth-motion: on or off, not %s", text.c_str());
      }
      o.smoothMotion = text == "on";
    } else if (arg == "--latency") {
      o.latency = true;
    } else if (arg == "--view-log") {
      o.viewLog = value();
    } else if (arg == "--blend-log") {
      o.blendLog = value();
    } else if (arg == "--blend-test-from") {
      o.blendTestFrom = number();
    } else if (arg == "--blend-test") {
      std::stringstream list{value()};
      for (std::string item; std::getline(list, item, ',');) {
        o.blendTest.push_back(std::strtof(item.c_str(), nullptr));
      }
    } else if (arg == "--no-vsync") {
      o.vsync = 0;
    } else if (arg == "--verbose") {
      o.verbose = true;
    } else if (arg == "--restart-handover") {  // internal: restart.cpp passes it to the next process
      o.restartHandover = std::strtoull(value(), nullptr, 10);
    } else if (arg == "--all-weapons") {
      o.allWeapons = true;
    } else if (arg == "--warp") {
      o.warp = number();
    } else if (arg == "--goto") {
      o.places = value();
    } else if (arg == "--cheats") {
      o.cheats = static_cast<unsigned>(std::strtoul(value(), nullptr, 16));
    } else if (arg == "--verify-disc") {
      o.verifyDisc = true;
    } else if (arg == "--crash-test") {
      const std::string text = value();
      char* end = nullptr;
      o.crashTest = static_cast<int>(std::strtol(text.c_str(), &end, 10));
      o.crashTestAbort = std::strcmp(end, ",abort") == 0;
      if (o.crashTest < 1 || (*end != '\0' && !o.crashTestAbort)) {
        fail("--crash-test: not N or N,abort: %s", text.c_str());
      }
    } else if (arg == "--version") {
      std::printf("%s %s (%s)\n", PC_PRODUCT_NAME, PC_VERSION_STRING, PC_GIT_HASH);
      quit(0);
    } else if (arg == "--help" || arg == "-h") {
      std::fputs(kUsage, stdout);
      quit(0);
    } else if (arg.size() > 1 && arg[0] == '-') {
      fail("unknown option: %s", arg.c_str());
    } else if (o.disc.empty()) {
      o.disc = arg;
    } else {
      fail("more than one disc image: %s", arg.c_str());
    }
  }
  if (o.disc.empty()) {
    if (const char* env = std::getenv("MOH_RISING_SUN_DISC")) {
      o.disc = env;
    }
  }
  if (o.disc2.empty()) {
    if (const char* env = std::getenv("MOH_RISING_SUN_DISC2")) {
      o.disc2 = env;
    }
  }
  return o;
}

}  // namespace pc
