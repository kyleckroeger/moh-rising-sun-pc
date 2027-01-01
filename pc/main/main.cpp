// The host side of the game: options, Aurora, the disc, game memory, and
// presenting frames. Then it hands over to the game's own main(), renamed
// pcGameMain by the build, on this thread.

#include "audio_output.hpp"
#include "bindings.hpp"
#include "cheats.hpp"
#include "console.hpp"
#include "crash.hpp"
#include "log_file.hpp"
#include "frame_dump.hpp"
#include "game_constructors.hpp"
#include "game_keys.hpp"
#include "game_memory.hpp"
#include "journal.hpp"
#include "old_banks.hpp"
#include "keyboard.hpp"
#include "menu_mouse.hpp"
#include "mouse.hpp"
#include "pad_devices.hpp"
#include "pad_play.hpp"
#include "disc.hpp"
#include "disc_check.hpp"
#include "first_start.hpp"
#include "focus_pause.hpp"
#include "motion_blur.hpp"
#include "options.hpp"
#include "parity.hpp"
#include "pause_settings.hpp"
#include "original_data.hpp"
#include "present_filter.hpp"
#include "prompts.hpp"
#include "fingerprint.hpp"
#include "inplace_restart.hpp"
#include "restart.hpp"
#include "settings.hpp"
#include "settings_overlay.hpp"
#include "user_settings.hpp"
#include "vc_runtime.hpp"
#include "window_state.hpp"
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
#include <aurora/gfx.h>
#include <dolphin/dvd.h>
#include <dolphin/os.h>
#include <dolphin/vi.h>
#include <pc/card.h>
#include <pc/dvd.h>
#include <pc/gx.h>
#include <pc/os.h>
#include <pc/restart.h>
#include <pc/vi.h>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_video.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>

#include <windows.h>

int pcGameMain();  // Moh3.cpp's main()

namespace {

// The game code uses FMA3 (fused multiply-add, as the GameCube's CPU has: tools/game_flags.py), which CPUs older than
// about 2013 lack. Checked before any of it runs, the game's static constructors included, so such a CPU gets a
// message rather than a crash.
__attribute__((constructor(101))) void checkCpu() {
  __builtin_cpu_init();
  if (__builtin_cpu_supports("fma")) {
    return;
  }
  static const char kMessage[] =
      "This processor has no FMA3 instructions, which the game needs (Intel Haswell, AMD Piledriver or later).";
  std::fprintf(stderr, "%s\n", kMessage);
  MessageBoxA(nullptr, kMessage, "Medal of Honor Rising Sun", MB_OK | MB_ICONERROR);  // not SDL's: not loaded yet
  std::_Exit(1);
}

constexpr u32 kAudioMemory = 16u * 1024 * 1024;  // ARAM, as on the GameCube

pc::Options g_options;
SDL_Window* g_window = nullptr;
int g_frames = 0;
bool g_black = true;
bool g_followDisplay = false;  // the frame limit is the display's rate, whichever display the window is on

// Aurora's messages. Its information (the graphics card and backend, say) goes only to the log file, unless --verbose.
void log(AuroraLogLevel level, const char* module, const char* message, unsigned int length) {
  static constexpr const char* kNames[] = {"debug", "info", "warning", "error", "fatal"};
  if (level < LOG_WARNING && !g_options.verbose) {
    pc::logOnly("[%s] %s: %.*s", kNames[level], module, static_cast<int>(length), message);
    return;
  }
  // Aurora says this for each of a memory card's 127 files that isn't there.
  if (std::strcmp(module, "aurora::card") == 0 && std::strstr(message, "Failed to get status of file") != nullptr) {
    return;
  }
  std::fprintf(stderr, "[%s] %s: %.*s\n", kNames[level], module, static_cast<int>(length), message);
  if (level == LOG_FATAL) {
    std::fflush(nullptr);
    std::abort();
  }
}

constexpr char kAppName[] = "Medal of Honor Rising Sun";

// How many frames a second to present: a number, max (0), or the display's rate.
int presentRate(const std::string& fps) {
  if (fps == "max") {
    return 0;
  }
  if (const int n = std::atoi(fps.c_str()); n > 0) {
    return n;
  }
  const SDL_DisplayMode* mode =
      g_window != nullptr ? SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(g_window)) : nullptr;
  return mode != nullptr && mode->refresh_rate > 0.0f ? static_cast<int>(std::lround(mode->refresh_rate)) : 60;
}

// The window moved to another display, or its rate changed.
void followDisplay() {
  if (!g_followDisplay || g_window == nullptr || !pc::presentPaced()) {
    return;
  }
  static int last = 0;
  if (const int rate = presentRate("display"); rate != last) {
    last = rate;
    pc::setPresentRate(rate);
  }
}

// Lines the game is drawn with: the setting's, or as many as the window shows.
void setResolution(const std::string& value) {
  const float height = value == "original" ? 448.0f : std::strtof(value.c_str(), nullptr);  // window: 0
  VISetFrameBufferScale(height / 448.0f);
}

void setAimSensitivity() {
  const pc::SettingsModel& model = pc::userSettings();
  pc::setAimSensitivity(model.number("aim_sensitivity"), model.number("scope_sensitivity"));
}

void applyPadSettings() {
  const pc::SettingsModel& model = pc::userSettings();
  pc::PadSettings pad;
  pad.modern = model.get("pad_layout") == "modern";
  pad.sensitivity = model.number("pad_sensitivity");
  pad.aimSensitivity = model.number("pad_aim_sensitivity");
  pad.scopeSensitivity = model.number("pad_scope_sensitivity");
  pad.deadZone = model.number("pad_deadzone") / 100.0;
  pad.invert = model.on("pad_invert");
  pad.southpaw = model.get("pad_sticks") == "southpaw";
  pad.vibration = static_cast<int>(model.number("pad_vibration"));
  pc::setPadSettings(pad);
}

// A setting changed in the settings overlay, applied to the running game: false if it can't be until a restart.
bool applySetting(const std::string& key, const std::string& value) {
  const bool on = value == "on";
  if (key == "resolution") {
    setResolution(value);
  } else if (key == "fullscreen") {
    if (g_window == nullptr) {
      return false;
    }
    pc::setWindowFullscreen(on);
  } else if (key == "vsync") {
    if (!pc::presentPaced()) {
      aurora_enable_vsync(on);
    }
    aurora_allow_tearing(!on);
  } else if (key == "fps") {
    if (!pc::presentPaced()) {
      return presentRate(value) == 30;
    }
    g_followDisplay = value == "display";
    pc::setPresentRate(presentRate(value));
  } else if (key == "master_volume") {
    pc::setMasterVolume(std::atoi(value.c_str()));
  } else if (key == "mouse_sensitivity") {
    pc::setMouseSensitivity(std::strtod(value.c_str(), nullptr));
  } else if (key == "aim_sensitivity" || key == "scope_sensitivity") {
    setAimSensitivity();
  } else if (key == "invert_mouse") {
    pc::setInvertMouse(on);
  } else if (key == "keyboard_layout") {
    pc::setNoLean(value == "nolean");
  } else if (key == "button_prompts") {
    pc::setPromptHints(on);
  } else if (key.rfind("pad_", 0) == 0) {
    applyPadSettings();
  } else if (key == "controller_buttons") {
    pc::PadButtons buttons = pc::PadButtons::Automatic;
    pc::parsePadButtons(value, &buttons);
    pc::setPadButtons(buttons);
  } else if (key == "crouch_mode") {
    pc::setCrouchHold(value == "hold");
  } else if (key == "crosshair") {
    pc::setCrosshair(value == "always" ? 1 : value == "aiming" ? 0 : -1);
  } else if (key == "aspect") {
    pc::setAspect(value == "fill");
  } else if (key == "hud") {
    pc::setHudEdges(value != "center");
  } else if (key == "pause_on_focus_loss") {
    pc::setFocusPause(on);
  } else if (key == "fps_counter") {
    pc::setFpsCounter(on);
  } else if (key == "motion_blur") {
    pc::setMotionBlur(value, g_options.headless);
  } else if (pc::isPresentSetting(key)) {
    pc::applyPresentFilter(pc::userSettings());
  } else if (key == "subtitle_language") {
    // read where it is used: kept_options.cpp
  } else {
    return false;
  }
  return true;
}

// Every setting that can change while the game runs, as it starts. A headless run keeps the game's shape and size
// unless told, so tests look the same whatever the settings.
void applySettings() {
  const pc::SettingsModel& model = pc::userSettings();
  std::string aspect = g_options.aspect;
  if (aspect.empty()) {
    aspect = g_options.headless ? "original" : model.get("aspect");
  }
  applySetting("aspect", aspect);
  for (const char* key : {"hud", "master_volume", "mouse_sensitivity", "aim_sensitivity", "invert_mouse",
                          "keyboard_layout", "button_prompts", "controller_buttons", "pad_layout", "crouch_mode", "crosshair", "pause_on_focus_loss"}) {
    applySetting(key, model.get(key));
  }
  if (!g_options.headless) {
    for (const char* key : {"resolution", "motion_blur", "look", "fps_counter"}) {
      applySetting(key, model.get(key));
    }
  }
}

// Frames between the game's updates (smooth_view.hpp). Not in runs that must be the same every time.
void initSmoothMotion() {
  pc::initViewLog(g_options.viewLog);
  const bool on = g_options.smoothMotion >= 0 ? g_options.smoothMotion != 0
                                              : pc::userSettings().on("smooth_motion");
  const bool test = !g_options.blendTest.empty();
  if (!on || (!test && (g_options.headless || g_options.lockstep))) {
    return;
  }
  pc::SmoothOptions options;
  g_followDisplay = g_options.fps == -2 || (g_options.fps < 0 && pc::userSettings().get("fps") == "display");
  options.fps = g_options.fps == -2   ? presentRate("display")
                : g_options.fps >= 0 ? g_options.fps
                                     : presentRate(pc::userSettings().get("fps"));
  options.latency = g_options.latency;
  options.lockstep = g_options.lockstep;
  options.testAlphas = g_options.blendTest;
  options.testDir = g_options.dumpDir;
  options.testEvery = g_options.dumpEvery;
  options.testFrom = g_options.blendTestFrom;
  pc::initDrawTags(g_options.blendLog);
  pc::initObjectBlend(false);
  pc::initVertexBlend();
  // For the lights and shadows, whose lists are short: everything else is drawn all round (pcWideAllRound).
  pc::setWideMargin(4.0f);
  pc::initSmoothView(options);
  pc::setMouseShownAtOnce(true);
}

// While the game waits for its next update: fresh input, for its next read and for frames drawn between updates.
void hostIdle() {
  SDL_PumpEvents();
  pc::updateMouseCapture();
}

// Other game threads may be parked anywhere, so nothing is unwound.
// A message box, in a player's run only.
void tellPlayer(const char* message) {
  pc::flushLog(500);
  if (g_window != nullptr && !pc::scriptedInput()) {
    MessageBoxA(nullptr, message, kAppName, MB_OK | MB_ICONERROR);
  }
}

// A read from the disc image failed: it is cut short or damaged (the first run's check would have said so, unless the
// player chose to play anyway). The game has no way on from it, so the port says so and stops, rather than the game
// going on with data that isn't there. On Aurora's disc thread.
void discReadFailed(u32 offset, s32 length, s32 result) {
  char message[1024];
  std::snprintf(message, sizeof message,
                "The game can't read the disc image %s (a read of %d bytes at 0x%x in a file gave %d). It may be cut "
                "short or damaged: dump the disc again (Dolphin's Verify checks an image).",
                pc::currentDisc().c_str(), static_cast<int>(length), static_cast<unsigned>(offset), static_cast<int>(result));
  std::fprintf(stderr, "%s\n", message);
  tellPlayer(message);
  std::fflush(nullptr);
  std::_Exit(2);
}

[[noreturn]] void quit(int code) {
  pc::saveWindowSettings();
  std::fflush(nullptr);
  std::_Exit(code);
}

void pumpEvents() {
  static bool closing = false;
  for (const AuroraEvent* e = aurora_update(); e != nullptr && e->type != AURORA_NONE; ++e) {
    if (e->type == AURORA_EXIT) {
      closing = true;
    }
  }
  // The window was closed: at once, unless the game is part-way through a save, as with the settings' Quit.
  if (closing && !pcCARDBusy()) {
    quit(0);
  }
  pc::updatePadDevices(g_frames);
  pc::updateKeyboardPad(g_frames);
  pc::updateMouseCapture();
  pc::updateWindow();
  followDisplay();
  // Alt+Enter changes full screen too: the settings show it.
  if (g_window != nullptr) {
    pc::userSettings().observe("fullscreen", pc::windowFullscreen() ? "on" : "off");
  }
  if (g_options.windowTest != 0 && !pc::windowTestStep(g_frames, g_options.windowTest)) {
    quit(0);
  }
  if (pc::overlayQuit()) {
    std::fprintf(stderr, "quit: asked for in the settings\n");
    quit(0);
  }
}

void beginFrame() {
  // False while there is nothing to draw to, e.g. a minimised window. The game
  // waits; its interrupts still run, so sound goes on.
  while (!aurora_begin_frame()) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    pumpEvents();
    pcOSSafePoint();
  }
  pcGXSetFrameOpen(TRUE);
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
  if (g_frames == g_options.crashTest) {
    std::fprintf(stderr, "frame %d: crashing on purpose (--crash-test)\n", g_frames);
    if (g_options.crashTestAbort) {
      std::abort();
    }
    *static_cast<volatile int*>(nullptr) = 1;
  }
  if (g_options.restartEvery != 0 && g_frames % g_options.restartEvery == 0) {
    const size_t turn = static_cast<size_t>(g_frames / g_options.restartEvery - 1);
    pc::requestLevel(g_options.restartLevels[turn % g_options.restartLevels.size()]);
  }
  if (!g_black) {
    pcGXDrawDone();  // aurora_end_frame waits for the same, but with the game's sound stopped
    // So does beginFrame for the frame before, which may still be waiting for a shader to compile.
    if (!aurora_wait_for_next_frame(0)) {
      pcOSWaitHost([](void*) { aurora_wait_for_next_frame(1000); }, nullptr);
    }
  }
  pc::overlayFrame(g_frames);
  pc::endMouseFrame();
  pc::writeFingerprint(g_frames);
  pc::endWidePassFrame(g_frames);
  pc::attachFrameView();
  pcGXSetFrameOpen(FALSE);
  aurora_end_frame();
  if (!g_black) {
    pc::restartFramePresented(pc::windowNativeHandle());
  }
  pumpEvents();
  if (g_options.exitAfter != 0 && g_frames >= g_options.exitAfter && !pc::frameDumpPending()) {
    const auto pipelines = aurora_get_pipeline_stats();
    pc::logOnly("pipelines: %llu compiled, %llu draws needed one that wasn't ready",
                static_cast<unsigned long long>(pipelines.compiled), static_cast<unsigned long long>(pipelines.misses));
    std::fprintf(stderr, "stopping after %d frames\n", g_frames);
    quit(0);
  }
  beginFrame();
}

extern "C" BOOL pcAllWeapons(BOOL weaponOut) {
  static int updates = 0;
  updates = weaponOut ? updates + 1 : 0;
  return g_options.allWeapons && updates >= 60;
}
extern "C" void pcWeaponInHand(int crc) {
  static int last = 0;
  if (crc != last) {
    std::fprintf(stderr, "in hand from frame %d: %08x\n", g_frames, static_cast<unsigned>(last = crc));
  }
}

void onDisplayCopy() {
  // Past the end, only a picture still on its way: with --dump-every 1 there would always be another.
  if (g_options.exitAfter == 0 || g_frames < g_options.exitAfter || pc::frameDumpPending()) {
    pc::dumpFrame(g_frames);
  }
}

// The in-place restart (inplace_restart.hpp). First, before anything is put back, the render worker stops redrawing the
// program's last frame, whose textures Aurora is about to drop. Then the port's state that follows the game. The frame
// Aurora began for the game stays begun: the program's first frame goes on in it.
void rebootHost() {
  g_black = true;  // as VI's (pcVIReboot)
  pcDVDSetReadFailedHook(discReadFailed);
  pc::rebootDisc();
  pc::rebootAudio();
  pc::rebootWidePass();
  pc::rebootDrawTags();
  pc::rebootVertexBlend();
  pc::rebootMenuMouse();
  pc::rebootPauseSettings();
  pc::rebootPrompts();
  pc::rebootCheats();
  pc::rebootStartLevel();
  pc::rebootJournal();
  pc::rebootOldBanks();
  pc::rebootWidescreen();
}

// The controller's reset (Start, X and B held): the game starts from its beginning.
void resetGame() {
  std::memset(pcRestartBlock(), 0, PC_RESTART_BLOCK_SIZE);
  pcRestartGame();
}

int gameProgram() {
  pc::runGameConstructors();
  return pcGameMain();
}

// The first start's question (first_start.hpp), before the game: frames with only it.
void runFirstStart() {
  pc::openFirstStart();
  auto next = std::chrono::steady_clock::now();
  while (pc::firstStartOpen()) {
    ++g_frames;
    pc::overlayFrame(g_frames);
    pc::attachFrameView();
    pc::dumpFrame(g_frames);
    pcGXSetFrameOpen(FALSE);
    aurora_end_frame();
    next = std::max(next + std::chrono::microseconds(8333), std::chrono::steady_clock::now());
    std::this_thread::sleep_until(next);
    pumpEvents();
    if (g_options.exitAfter != 0 && g_frames >= g_options.exitAfter) {
      quit(0);
    }
    beginFrame();
  }
  if (pc::userSettings().anyRestartNeeded()) {
    std::fprintf(stderr, "first start: starting again for the settings that need it\n");
    pcRestartGame();
  }
}

}  // namespace

int main(int argc, char** argv) {
  pc::setUpConsole();  // before anything prints
  g_options = pc::parseOptions(argc, argv);

  if (!pc::setScriptedPresses(g_options.presses)) {
    std::fprintf(stderr, "--press: not a FRAME:BUTTON,... list: %s\n", g_options.presses.c_str());
    return 2;
  }

  if (!g_options.level.empty() && !pc::setStartLevel(g_options.level)) {
    std::fprintf(stderr, "--level: not a MISSION_LEVEL: %s\n", g_options.level.c_str());
    return 2;
  }

  if (!g_options.match.empty() && !pc::setMatch(g_options.match)) {
    std::fprintf(stderr, "--match: not teams,ff,weapons=N,time=N,kills=N,bots=0 to 7,character=N,skins=N/N/...: %s\n",
                 g_options.match.c_str());
    return 2;
  }

  if (!g_options.healthLog.empty() && !pc::setHealthLog(g_options.healthLog)) {
    std::fprintf(stderr, "--health-log: can't write %s\n", g_options.healthLog.c_str());
    return 2;
  }
  if (!g_options.playerLog.empty() && !pc::setPlayerLog(g_options.playerLog)) {
    std::fprintf(stderr, "--player-log: can't write %s\n", g_options.playerLog.c_str());
    return 2;
  }
  if (!pc::setGoto(g_options.places)) {
    std::fprintf(stderr, "--goto: not an UPDATE:X:Y:Z:HEADING,... list: %s\n", g_options.places.c_str());
    return 2;
  }
  pc::setWinAfter(g_options.winAfter);
  pc::setWarp(g_options.warp);
  pc::setSaveAfter(g_options.saveAfter);

  // The user folder: saves, settings, bindings and logs. --user's, or %APPDATA%\\Medal of Honor Rising Sun.
  std::string userPath = g_options.userPath;
  if (userPath.empty()) {
    if (char* path = SDL_GetPrefPath(nullptr, kAppName)) {  // made if it isn't there
      userPath = path;
      SDL_free(path);
    }
  } else {
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path{userPath}, ec);
  }
  {
    // Aurora makes the memory card's folder itself, but not on a network path (a redirected %APPDATA%).
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path{userPath} / "USA" / "Card A", ec);
  }
  // A player's run, as opposed to a test's: it may take over the screen and ask questions.
  const bool interactive =
      !g_options.headless && !g_options.lockstep && !pc::scriptedInput() && g_options.windowTest == 0;
  pc::startLog(std::filesystem::path{userPath}, !g_options.restartState.empty());
  pc::logOnly("Visual C++ runtime %s", pc::vcRuntimeSummary());
  pc::setCrashReport(pc::logDir(), interactive);
  pc::settings().load(std::filesystem::path{userPath} / "settings.ini");
  pc::SettingsModel& model = pc::userSettings();
  model.load(&pc::settings());
  if (g_options.vsync < 0) {
    g_options.vsync = model.on("vsync");
  }

  if (g_options.verifyDisc) {
    quit(pc::verifyDisc(g_options.disc));
  }
  // Test runs, and a level's restart, check only the disc's ID and revision.
  const pc::DiscChoice disc = pc::findDisc(g_options.disc, interactive, interactive && g_options.restartState.empty());
  if (disc.path.empty()) {
    quit(disc.exitCode);
  }
  g_options.disc = disc.path;

  AuroraConfig config{};
  config.appName = kAppName;
  config.userPath = userPath.empty() ? nullptr : userPath.c_str();
  // The pipeline caches (pipeline_cache.db, dawn_cache.db) go with the saves, so test runs never touch the player's.
  config.cachePath = config.userPath;
  config.waitForPipelines = true;  // never a missing object the first time it's drawn
  config.vsync = g_options.vsync != 0;
  if (!g_options.headless) {
    const std::string backend = model.get("backend");
    config.desiredBackend = backend == "d3d12" ? BACKEND_D3D12 : backend == "vulkan" ? BACKEND_VULKAN : BACKEND_AUTO;
    config.msaa = static_cast<uint32_t>(model.number("msaa"));
    config.forceTextureAnisotropy = static_cast<uint16_t>(model.number("aniso"));
    config.imGuiInitCallback = [](const AuroraWindowSize*) { pc::addOverlayFonts(); };
    pc::loadWindowSettings(config, g_options.fullscreen, interactive);  // where it was last time
    if (!interactive) {
      SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");  // a test's window leaves the focus where it is
    }
  }
  if (g_options.width != 0) {
    config.windowWidth = g_options.width;
    config.windowHeight = g_options.height;
  }
  config.allowCpuAdapter = true;  // Windows' software renderer, where there is no GPU
  config.emulateXfb = true;       // the copy to the display clears the EFB
  config.logCallback = log;
  config.logLevel = g_options.verbose ? LOG_DEBUG : LOG_INFO;
  config.mem1Size = pc::kGameMemory;
  config.mem2Size = kAudioMemory;
  if (g_options.headless) {
    config.surface.type = AURORA_SURFACE_HEADLESS;
    config.surface.width = g_options.width != 0 ? g_options.width : 640;
    config.surface.height = g_options.height != 0 ? g_options.height : 448;
  }
  const AuroraInfo info = aurora_initialize(argc, argv, &config);
  // Compile every pipeline the game is known to draw with (the player's pipeline cache, seeded from
  // initial_pipeline_cache.db) before it starts, so none is compiled mid-game. After the first run Dawn's own
  // cache makes this quick; the first time takes some seconds, and goes on behind the first screens after three.
  {
    const auto start = std::chrono::steady_clock::now();
    const bool all = aurora_wait_for_pipelines(3000);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    pc::logOnly("compiled %llu pipelines in %.0f ms%s",
                static_cast<unsigned long long>(aurora_get_pipeline_stats().compiled), ms,
                all ? "" : ", and went on with some still compiling");
  }

  pc::setRestartArguments(argc, argv, info.userPath);
  pc::setRestartHandover(g_options.restartHandover);
  pc::restoreCheatFlags(g_options.cheats);
  pc::loadRestartState(g_options);
  g_window = g_options.headless ? nullptr : info.window;
  pc::initWindow(g_window);
  if (g_window != nullptr) {
    pc::setCrashWindow(SDL_GetPointerProperty(SDL_GetWindowProperties(g_window), SDL_PROP_WINDOW_WIN32_HWND_POINTER,
                                              nullptr));
  }
  pc::initMouse(g_window, model.number("mouse_sensitivity"), model.on("invert_mouse"), pc::scriptedInput());
  pc::initMenuMouse(pc::scriptedInput() ? nullptr : g_window);
  pc::loadBindings(userPath);
  if (!g_options.promptTexts.empty()) {
    pc::printPromptTexts(g_options.promptTexts);
    quit(0);
  }
  if (!g_options.headless && !pc::scriptedInput()) {
    pc::initBindings();
  }
  if (interactive) {
    pc::initFocusPause(g_window);
  }
  pc::initWidePass(g_options.widePass);
  pc::initWideStats(g_options.wideStats, g_options.dumpMemory, !g_options.restartState.empty());
  if (!g_options.parity.empty()) {
    if (!g_options.parityBot.empty()) {
      pc::setParityBot(g_options.parityBot);
    }
    pc::initParity(g_options.parity, g_options.parityEvery, g_options.parityLength, g_options.parityDraws,
                   g_options.parityGoto, g_options.parityTour, g_options.parityFree, g_options.parityCrouch, g_options.parityDifficulty,
                   g_options.restartEvery > 0, !g_options.presses.empty(), g_options.parityMortal,
                   g_options.parityOnward, g_options.parityFight, g_options.parityRays, g_options.parityShots,
                   g_options.parityLean);
  }
  pc::initFingerprint(g_options.fingerprint, !g_options.restartState.empty(), g_options.dumpState);
  model.setApplier(applySetting);
  applySettings();
  aurora_allow_tearing(g_options.vsync == 0);
  pc::OverlayOptions overlay;
  overlay.dumpDir = g_options.uiDump;
  overlay.dumpEvery = g_options.dumpEvery;
  if (g_options.headless && g_options.width >= 640) {
    overlay.dumpWidth = g_options.width;
    overlay.dumpHeight = g_options.height;
  }
  pc::initOverlay(g_window, overlay);
  if (g_options.blendTest.empty()) {
    pc::initFrameDump(g_options.dumpDir, g_options.dumpEvery);
  }
  initSmoothMotion();
  pc::setStickLockstep(g_options.lockstep);
  pc::loadPadMappings(userPath);
  // A test run's inputs are the keyboard's, unless its script plugs in a virtual controller.
  pc::initPadDevices((g_window != nullptr && !pc::scriptedInput()) || pc::padScripted(), pc::toggleOverlay);
  if (g_options.lockstep) {
    pcOSSetLockstep();
  }
  pc::AudioSettings audio;
  audio.masterVolume = static_cast<int>(model.number("master_volume"));
  audio.bufferMs = g_options.audioBufferMs;
  audio.stats = g_options.audioStats;
  audio.probe = g_options.audioProbe;
  audio.goneFrom = g_options.audioGoneFrom;
  audio.goneTo = g_options.audioGoneTo;
  {
    const bool given = !g_options.audioOutput.empty();
    const std::string output = given ? g_options.audioOutput : pc::settings().get("audio_output");
    if (!output.empty() && !pc::parseAudioOutput(output, &audio.output)) {
      std::fprintf(stderr, "%s: audio_output is not shared, exclusive or sdl: %s\n",
                   given ? "--audio-output" : "settings.ini", output.c_str());
    }
  }
  pc::initAudio((!g_options.headless || g_options.playSound) && !g_options.lockstep, g_options.dumpAudio, audio);
  pc::initOS();
  pcDVDSetReadFailedHook(discReadFailed);
  pc::openFirstDisc(g_options);

  pcVISetFrameHook(onFrame);
  pcOSSetHostIdle(hostIdle);
  pcGXSetCopyHook(onDisplayCopy);
  pumpEvents();
  beginFrame();
  if (!pc::loadOriginalData()) {
    tellPlayer("The game can't read its own program from the disc image. The image may be cut short or damaged: dump the "
               "disc again (Dolphin's Verify checks an image).");
    quit(2);
  }
  pc::setPromptStyle(g_options.prompts);
  pc::loadGameKeys();  // the keys the prompts draw, cut from the disc's own (game_keys.hpp)
  if (g_options.restartState.empty() && pc::firstStartWanted(!interactive)) {
    runFirstStart();
  }
  pcOSSetResetHook(resetGame);
  pc::setRestartInPlace(g_options.restartInPlace);
  pc::setRebootHost(pc::rebootSmoothView, rebootHost);
  quit(pc::runGame(gameProgram));
}
