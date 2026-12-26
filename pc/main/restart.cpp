#include "restart.hpp"

#include "cheats.hpp"
#include "console.hpp"
#include "inplace_restart.hpp"

#include "window_state.hpp"

#include <pc/restart.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include <windows.h>

namespace {
alignas(32) unsigned char g_block[PC_RESTART_BLOCK_SIZE];
std::vector<std::string> g_arguments;
std::string g_statePath;

// One argument as the C runtime's command-line parser reads it back.
std::string quoted(const std::string& argument) {
  std::string out = "\"";
  size_t backslashes = 0;
  for (char c : argument) {
    if (c == '"') {
      out.append(backslashes + 1, '\\');  // double the run before a quote, and escape the quote
    }
    backslashes = c == '\\' ? backslashes + 1 : 0;
    out += c;
  }
  out.append(backslashes, '\\');
  return out + '"';
}

// After the block in the state file: the cheats on (cheats.hpp).
struct Trailer {
  char magic[8];
  unsigned cheats;
};
constexpr char kTrailerMagic[8] = {'M', 'O', 'H', 'R', 'S', 'P', 'C', '1'};

// A player's next process (restart.hpp): the event it sets once it shows frames, and how many it has presented.
HANDLE g_handover = nullptr;
int g_handoverFrames = 0;
constexpr int kHandoverFrames = 3;  // presented ones: the first may still be on its way to the screen
constexpr DWORD kHandoverWaitMs = 30000;  // a first run's pipelines can take long; never longer than this

// The process before's side: its window, with the last picture, stays above everything (topmost) while the next
// process starts, opens its window under it and draws its first frames, then this one ends and shows that window.
// Without this the screen showed the desktop for the seconds between the two (it looked like the game minimised)
// and then the next window before its first frame. The next process may take the focus (it would be refused once
// this one has gone). Messages are answered meanwhile, so Windows never marks the window as not responding.
void handOver(const PROCESS_INFORMATION& process, HANDLE ready) {
  AllowSetForegroundWindow(process.dwProcessId);
  if (HWND window = static_cast<HWND>(pc::windowNativeHandle())) {
    SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
  }
  const HANDLE handles[2] = {ready, process.hProcess};  // shown its frames, or gone
  const ULONGLONG deadline = GetTickCount64() + kHandoverWaitMs;
  for (;;) {
    const ULONGLONG now = GetTickCount64();
    if (now >= deadline) {
      break;
    }
    const DWORD result =
        MsgWaitForMultipleObjects(2, handles, FALSE, static_cast<DWORD>(deadline - now), QS_ALLINPUT);
    if (result != WAIT_OBJECT_0 + 2) {
      break;
    }
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
  }
}

}  // namespace

namespace pc {

void loadRestartState(const Options& options) {
  if (options.restartState.empty()) {
    return;
  }
  std::FILE* f = std::fopen(options.restartState.c_str(), "rb");
  if (f == nullptr) {
    std::fprintf(stderr, "can't read %s: starting fresh\n", options.restartState.c_str());
    return;
  }
  if (std::fread(g_block, 1, sizeof g_block, f) != sizeof g_block) {
    std::memset(g_block, 0, sizeof g_block);
  }
  Trailer trailer{};
  if (std::fread(&trailer, 1, sizeof trailer, f) == sizeof trailer &&
      std::memcmp(trailer.magic, kTrailerMagic, sizeof kTrailerMagic) == 0) {
    pc::restoreCheatFlags(trailer.cheats);
  }
  std::fclose(f);
  std::error_code ec;
  std::filesystem::remove(options.restartState, ec);
}

void setRestartArguments(int argc, char** argv, const char* userPath) {
  for (int i = 0; i < argc; ++i) {
    if (std::strcmp(argv[i], "--restart-state") == 0) {
      ++i;
      continue;
    }
    if (std::strcmp(argv[i], "--restart-handover") == 0) {
      ++i;
      continue;
    }
    g_arguments.emplace_back(argv[i]);
  }
  g_statePath = (std::filesystem::path(userPath) / "restart.bin").string();
}

void setRestartHandover(unsigned long long event) {
  g_handover = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(event));
}

void restartFramePresented(void* window) {
  if (g_handover == nullptr || ++g_handoverFrames < kHandoverFrames) {
    return;
  }
  if (window != nullptr) {
    SetForegroundWindow(static_cast<HWND>(window));  // the process before allowed it
  }
  SetEvent(g_handover);
  CloseHandle(g_handover);
  g_handover = nullptr;
}

}  // namespace pc

extern "C" {

void* pcRestartBlock(void) { return g_block; }

void pcRestartGame(void) {
  const bool inPlace = pc::canRestartInPlace();
  std::fprintf(stderr, "the game's program starts again (%s)\n", inPlace ? "in place" : "a new process");
  if (inPlace) {
    pc::restartProgramInPlace();  // the block stays where it is, and the cheats too
  }
  pc::saveWindowSettings();
  std::FILE* f = std::fopen(g_statePath.c_str(), "wb");
  Trailer trailer{};
  std::memcpy(trailer.magic, kTrailerMagic, sizeof kTrailerMagic);
  trailer.cheats = pc::cheatFlags();
  const bool saved = f != nullptr && std::fwrite(g_block, 1, sizeof g_block, f) == sizeof g_block &&
                     std::fwrite(&trailer, 1, sizeof trailer, f) == sizeof trailer;
  if (f == nullptr || std::fclose(f) != 0 || !saved) {
    std::fprintf(stderr, "can't write %s: %s\n", g_statePath.c_str(), std::strerror(errno));
    std::fflush(nullptr);
    std::_Exit(1);
  }
  std::vector<std::string> args = g_arguments;
  args.insert(args.begin() + 1, {"--restart-state", g_statePath});
  // With a window: the next process says when it shows frames (handOver).
  HANDLE ready = nullptr;
  if (pc::windowNativeHandle() != nullptr) {
    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    ready = CreateEventW(&inherit, TRUE, FALSE, nullptr);
    if (ready != nullptr) {
      const auto value = static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(ready));
      args.insert(args.begin() + 1, {"--restart-handover", std::to_string(value)});
    }
  }
  std::fflush(nullptr);
  // _execv would split arguments at spaces, and paths have them.
  std::string line;
  for (const std::string& a : args) {
    line += line.empty() ? "" : " ";
    line += quoted(a);
  }
  char self[32768];
  // The next process writes where this one's output went before the log took stderr over: a Windows program
  // inherits no standard handles unless it is given them. Inheritable copies, which CreateProcess passes on.
  HANDLE stdHandles[3] = {};
  constexpr DWORD kWhich[3] = {STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE};
  for (int i = 0; i < 3; ++i) {
    if (HANDLE original = pc::originalStdHandle(kWhich[i])) {
      DuplicateHandle(GetCurrentProcess(), original, GetCurrentProcess(), &stdHandles[i], 0, TRUE,
                      DUPLICATE_SAME_ACCESS);
    }
  }
  STARTUPINFOA startup{};
  startup.cb = sizeof startup;
  startup.dwFlags = STARTF_USESTDHANDLES;
  startup.hStdInput = stdHandles[0];
  startup.hStdOutput = stdHandles[1];
  startup.hStdError = stdHandles[2];
  PROCESS_INFORMATION process{};
  if (GetModuleFileNameA(nullptr, self, sizeof self) != 0 &&
      CreateProcessA(self, line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &process)) {
    std::fprintf(stderr, "restarted as process %lu\n", process.dwProcessId);
    if (ready != nullptr) {
      const ULONGLONG start = GetTickCount64();
      handOver(process, ready);
      std::fprintf(stderr, "the next process shows its picture after %llu ms: closing\n", GetTickCount64() - start);
    }
    std::fflush(nullptr);
    std::_Exit(0);
  }
  std::fprintf(stderr, "CreateProcess failed: error %lu\n", GetLastError());
  std::fflush(nullptr);
  std::_Exit(1);
}

}  // extern "C"
