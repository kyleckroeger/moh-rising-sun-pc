#include "restart.hpp"

#include "console.hpp"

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
    g_arguments.emplace_back(argv[i]);
  }
  g_statePath = (std::filesystem::path(userPath) / "restart.bin").string();
}

}  // namespace pc

extern "C" {

void* pcRestartBlock(void) { return g_block; }

void pcRestartGame(void) {
  pc::saveWindowSettings();
  std::FILE* f = std::fopen(g_statePath.c_str(), "wb");
  const bool saved = f != nullptr && std::fwrite(g_block, 1, sizeof g_block, f) == sizeof g_block;
  if (f == nullptr || std::fclose(f) != 0 || !saved) {
    std::fprintf(stderr, "can't write %s: %s\n", g_statePath.c_str(), std::strerror(errno));
    std::fflush(nullptr);
    std::_Exit(1);
  }
  std::vector<std::string> args = g_arguments;
  args.insert(args.begin() + 1, {"--restart-state", g_statePath});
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
    std::fflush(nullptr);
    std::_Exit(0);
  }
  std::fprintf(stderr, "CreateProcess failed: error %lu\n", GetLastError());
  std::fflush(nullptr);
  std::_Exit(1);
}

}  // extern "C"
