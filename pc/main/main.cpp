// The host side of the game: options, Aurora, the disc, game memory, and
// presenting frames. Then it hands over to the game's own main(), renamed
// pcGameMain by the build, on this thread.

#include "audio_output.hpp"
#include "bindings.hpp"
#include "frame_dump.hpp"
#include "game_constructors.hpp"
#include "game_memory.hpp"
#include "keyboard.hpp"
#include "mouse.hpp"
#include "disc.hpp"
#include "options.hpp"
#include "original_data.hpp"
#include "restart.hpp"
#include "settings.hpp"
#include "draw_tags.hpp"
#include "object_blend.hpp"
#include "smooth_view.hpp"
#include "vertex_blend.hpp"
#include "wide_pass.hpp"
#include "widescreen.hpp"
#include "start_level.hpp"

#include <aurora/aurora.h>
#include <aurora/dvd.h>
#include <aurora/event.h>
#include <dolphin/dvd.h>
#include <dolphin/os.h>
#include <pc/gx.h>
#include <pc/os.h>
#include <pc/vi.h>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_video.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>

int pcGameMain();  // Moh3.cpp's main()

namespace {

constexpr u32 kAudioMemory = 16u * 1024 * 1024;  // ARAM, as on the GameCube

pc::Options g_options;
int g_frames = 0;
bool g_black = true;

void log(AuroraLogLevel level, const char* module, const char* message, unsigned int length) {
  static constexpr const char* kNames[] = {"debug", "info", "warning", "error", "fatal"};
  std::fprintf(stderr, "[%s] %s: %.*s\n", kNames[level], module, static_cast<int>(length), message);
  if (level == LOG_FATAL) {
    std::fflush(nullptr);
    std::abort();
  }
}

// A setting of settings.ini, or its default if it's missing or out of range.
double numberSetting(const char* key, double fallback, double least, double most) {
  const std::string text = pc::settings().get(key);
  char* end = nullptr;
  const double value = std::strtod(text.c_str(), &end);
  if (text.empty()) {
    return fallback;
  }
  if (*end != '\0' || !(value >= least && value <= most)) {
    std::fprintf(stderr, "settings.ini: %s must be a number from %g to %g, not %s\n", key, least, most, text.c_str());
    return fallback;
  }
  return value;
}

void initInput(const AuroraInfo& info) {
  const std::string userDir = info.userPath != nullptr ? info.userPath : "";
  if (!userDir.empty()) {
    pc::settings().load(std::filesystem::path{userDir} / "settings.ini");
  }
  pc::initMouse(g_options.headless ? nullptr : info.window, numberSetting("mouse_sensitivity", 1.5, 0.01, 100.0),
                pc::settings().get("invert_mouse") == "on", pc::scriptedInput());
  pc::setAimSensitivity(numberSetting("aim_sensitivity", 0.75, 0.01, 10.0), numberSetting("scope_sensitivity", 0.75, 0.01, 10.0));
  pc::loadBindings(userDir);
  if (!g_options.headless && !pc::scriptedInput()) {
    pc::initBindings();
  }
}

// The picture's shape, after initInput has read settings.ini. A headless run keeps the game's shape unless told, so
// tests look the same whatever the settings.
void initPicture() {
  std::string aspect = g_options.aspect;
  if (aspect.empty()) {
    aspect = g_options.headless ? "original" : pc::settings().get("aspect");
  }
  pc::setAspect(aspect != "original");
  pc::initWidePass(g_options.widePass);
  pc::initWideStats(g_options.wideStats, g_options.dumpMemory);
  pc::setHudEdges(pc::settings().get("hud") != "center");
}

// How many frames a second to present: the setting's number, max (0), or the display's rate.
int presentRate(int fps, SDL_Window* window) {
  if (fps == -1) {
    const std::string text = pc::settings().get("fps");
    fps = text == "max" ? 0 : std::atoi(text.c_str());
    if (fps <= 0 && text != "max") {
      fps = -2;
    }
  }
  if (fps >= 0) {
    return fps;
  }
  const SDL_DisplayMode* mode =
      window != nullptr ? SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window)) : nullptr;
  return mode != nullptr && mode->refresh_rate > 0.0f ? static_cast<int>(std::lround(mode->refresh_rate)) : 60;
}

// Frames between the game's updates (smooth_view.hpp). Not in runs that must be the same every time.
void initSmoothMotion(const AuroraInfo& info) {
  pc::initViewLog(g_options.viewLog);
  const bool on = g_options.smoothMotion >= 0 ? g_options.smoothMotion != 0
                                              : pc::settings().get("smooth_motion") != "off";
  const bool test = !g_options.blendTest.empty();
  if (!on || (!test && (g_options.headless || g_options.lockstep))) {
    return;
  }
  pc::SmoothOptions options;
  options.fps = presentRate(g_options.fps, info.window);
  if (!test && options.fps > 0 && options.fps <= 30) {
    return;  // the game's own frames only
  }
  options.latency = g_options.latency;
  options.testAlphas = g_options.blendTest;
  options.testDir = g_options.dumpDir;
  options.testEvery = g_options.dumpEvery;
  options.testFrom = g_options.blendTestFrom;
  pc::initDrawTags(g_options.blendLog);
  pc::initObjectBlend(false);
  pc::initVertexBlend();
  pc::setWideMargin(1.25f);
  pc::initSmoothView(options);
}

// While the game waits for its next update: fresh input, for its next read and for frames drawn between updates.
void hostIdle() {
  SDL_PumpEvents();
  pc::updateMouseCapture();
}

// Other game threads may be parked anywhere, so nothing is unwound.
[[noreturn]] void quit(int code) {
  std::fflush(nullptr);
  std::_Exit(code);
}

void pumpEvents() {
  for (const AuroraEvent* e = aurora_update(); e != nullptr && e->type != AURORA_NONE; ++e) {
    if (e->type == AURORA_EXIT) {
      quit(0);
    }
  }
  pc::updateKeyboardPad(g_frames);
  pc::updateMouseCapture();
}

void beginFrame() {
  // False while there is nothing to draw to, e.g. a minimised window. The game
  // waits; its interrupts still run, so sound goes on.
  while (!aurora_begin_frame()) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    pumpEvents();
    pcOSSafePoint();
  }
}

// The game handed VI a finished frame (VISetNextFrameBuffer), or only turned
// the picture black or back on.
void onFrame(void*, BOOL black) {
  const bool wasBlack = g_black;
  g_black = black != FALSE;
  if (g_black != wasBlack) {
    return;
  }
  ++g_frames;
  pc::endMouseFrame();
  pc::endWidePassFrame(g_frames);
  pc::attachFrameView();
  aurora_end_frame();
  pumpEvents();
  if (g_options.exitAfter != 0 && g_frames >= g_options.exitAfter && !pc::frameDumpPending()) {
    std::fprintf(stderr, "stopping after %d frames\n", g_frames);
    quit(0);
  }
  beginFrame();
}

void onDisplayCopy() { pc::dumpFrame(g_frames); }

}  // namespace

int main(int argc, char** argv) {
  g_options = pc::parseOptions(argc, argv);

  if (!pc::setScriptedPresses(g_options.presses)) {
    std::fprintf(stderr, "--press: not a FRAME:BUTTON,... list: %s\n", g_options.presses.c_str());
    return 2;
  }

  if (!g_options.level.empty() && !pc::setStartLevel(g_options.level)) {
    std::fprintf(stderr, "--level: not a MISSION_LEVEL: %s\n", g_options.level.c_str());
    return 2;
  }

  pc::setWinAfter(g_options.winAfter);

  AuroraConfig config{};
  config.appName = "Medal of Honor Rising Sun";
  config.userPath = g_options.userPath.empty() ? nullptr : g_options.userPath.c_str();
  config.vsync = g_options.vsync;
  config.startFullscreen = g_options.fullscreen;
  config.windowPosX = -1;
  config.windowPosY = -1;
  config.windowWidth = g_options.width != 0 ? g_options.width : 1280;
  config.windowHeight = g_options.height != 0 ? g_options.height : 960;
  config.allowCpuAdapter = true;  // Windows' software renderer, where there is no GPU
  config.emulateXfb = true;       // the copy to the display clears the EFB
  config.logCallback = log;
  config.logLevel = g_options.verbose ? LOG_DEBUG : LOG_WARNING;
  config.mem1Size = pc::kGameMemory;
  config.mem2Size = kAudioMemory;
  if (g_options.headless) {
    config.surface.type = AURORA_SURFACE_HEADLESS;
    config.surface.width = g_options.width != 0 ? g_options.width : 640;
    config.surface.height = g_options.height != 0 ? g_options.height : 448;
  }
  const AuroraInfo info = aurora_initialize(argc, argv, &config);

  pc::setRestartArguments(argc, argv, info.userPath);
  pc::loadRestartState(g_options);
  initInput(info);
  initPicture();
  if (g_options.blendTest.empty()) {
    pc::initFrameDump(g_options.dumpDir, g_options.dumpEvery);
  }
  initSmoothMotion(info);
  if (g_options.lockstep) {
    pcOSSetLockstep();
  }
  pc::initAudio(!g_options.headless && !g_options.lockstep, g_options.dumpAudio);
  pc::initOS();
  pc::openFirstDisc(g_options);

  pcVISetFrameHook(onFrame);
  pcOSSetHostIdle(hostIdle);
  pcGXSetCopyHook(onDisplayCopy);
  pumpEvents();
  beginFrame();
  if (!pc::loadOriginalData()) {
    quit(2);
  }
  pc::runGameConstructors();
  quit(pcGameMain());
}
