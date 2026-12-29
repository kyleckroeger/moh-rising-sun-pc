#include "disc.hpp"

#include "disc_check.hpp"
#include "settings.hpp"

#include <aurora/dvd.h>
#include <dolphin/dvd.h>
#include <pc/disc.h>
#include <pc/dvd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

#include <windows.h>

namespace {
std::string g_paths[2];
bool g_showMessages = true;
int g_number = -1;  // the disc open; the ID in game memory goes back to disc 1's in a restart

enum class Opened { Yes, NotAnImage, WrongDisc };

// Opens an image that must be the game's disc 1 (number 0) or 2 (number 1). The one that was open is closed in any case.
Opened open(const std::string& path, int number) {
  g_number = -1;
  if (path.empty() || !aurora_dvd_open(path.c_str())) {
    return Opened::NotAnImage;
  }
  DVDInit();
  const DVDDiskID* id = DVDGetCurrentDiskID();
  if (std::memcmp(id->gameName, "GR8E", 4) != 0 || std::memcmp(id->company, "69", 2) != 0 || id->diskNumber != number) {
    std::fprintf(stderr, "%s is %.4s%.2s, disc %d; expected GR8E69, disc %d\n", path.c_str(), id->gameName, id->company,
                 id->diskNumber + 1, number + 1);
    return Opened::WrongDisc;
  }
  g_number = number;
  return Opened::Yes;
}

// "... (Disc 1).iso" has its second disc beside it as "... (Disc 2).iso"; so do "disc1", "Disk 1" and the like.
std::string besideFirst(const std::string& first) {
  const size_t name = first.find_last_of("/\\") + 1;
  for (size_t i = name; i + 4 < first.size(); ++i) {
    if (_strnicmp(&first[i], "disc", 4) != 0 && _strnicmp(&first[i], "disk", 4) != 0) {
      continue;
    }
    const size_t digit = first.find_first_not_of(" _-", i + 4);
    if (digit == std::string::npos || first[digit] != '1') {
      continue;
    }
    std::string second = first;
    second[digit] = '2';
    std::error_code ec;
    if (std::filesystem::is_regular_file(second, ec)) {
      return second;
    }
  }
  return {};
}

// Opens the other disc's image; if it can't, the one that was open again.
bool change(int number, int current) {
  if (g_paths[number].empty()) {
    return false;
  }
  if (open(g_paths[number], number) == Opened::Yes) {
    std::fprintf(stderr, "changed to disc %d\n", number + 1);
    return true;
  }
  if (open(g_paths[current], current) != Opened::Yes) {
    std::fprintf(stderr, "can't open disc %d again: %s\n", current + 1, g_paths[current].c_str());
    std::fflush(nullptr);
    std::_Exit(2);
  }
  return false;
}
}  // namespace

void pc::openFirstDisc(const Options& options) {
  g_paths[0] = options.disc;
  g_paths[1] = options.disc2.empty() ? besideFirst(options.disc) : options.disc2;
  std::error_code ec;
  if (const std::string chosen = pc::settings().get("disc2");
      g_paths[1].empty() && !chosen.empty() && std::filesystem::is_regular_file(chosen, ec)) {
    g_paths[1] = chosen;  // the one the player picked before
  }
  g_showMessages = !options.headless && !options.lockstep;
  const Opened opened = open(g_paths[0], 0);
  if (opened != Opened::Yes) {
    std::fprintf(stderr, opened == Opened::NotAnImage ? "not a disc image Aurora can read: %s\n"
                                                      : "%s: the game needs disc 1 of Medal of Honor: Rising Sun (USA)\n",
                 g_paths[0].c_str());
    std::fflush(nullptr);
    std::_Exit(2);
  }
}

void pc::rebootDisc() {
  if (g_number != 0 && open(g_paths[0], 0) != Opened::Yes) {
    std::fprintf(stderr, "can't open disc 1 again: %s\n", g_paths[0].c_str());
    std::fflush(nullptr);
    std::_Exit(2);
  }
}

std::string pc::currentDisc() { return g_paths[g_number == 1 ? 1 : 0]; }

bool pc::secondDiscKnown() { return !g_paths[1].empty(); }

void pc::chooseSecondDisc() {
  if (const std::string picked = g_showMessages ? pickSecondDisc() : std::string(); !picked.empty()) {
    g_paths[1] = picked;
  }
}

extern "C" BOOL pcChangeDisc(int number) {
  const int current = DVDGetCurrentDiskID()->diskNumber;
  if (number == current) {
    return TRUE;
  }
  // The reads under way end first: changing the image cancels them, and the game takes a cancelled one for a good one.
  // Aurora's own DVDGetDriveStatus never says busy. A stream that always has a read under way isn't waited for longer.
  const ULONGLONG start = GetTickCount64();
  while (pcDVDGetDriveStatus() == DVD_STATE_BUSY && GetTickCount64() - start < 2000) {
    Sleep(1);
  }
  if (change(number, current)) {
    return TRUE;
  }
  std::string message = "This part of the game is on disc " + std::to_string(number + 1) + ", which ";
  message += g_paths[number].empty() ? "wasn't found.\n\nPut your image of it in the folder of the disc 1 image, with the same "
                                       "name but \"Disc 2\" in place of \"Disc 1\", or choose it."
                                     : "couldn't be read:\n" + g_paths[number];
  std::fprintf(stderr, "%s\n", message.c_str());
  if (!g_showMessages || number != 1) {
    return FALSE;
  }
  message += "\n\nChoose the image now? With No, the game goes back to its main menu.";
  if (MessageBoxA(nullptr, message.c_str(), "Medal of Honor Rising Sun", MB_YESNO | MB_ICONINFORMATION) != IDYES) {
    return FALSE;
  }
  const std::string picked = pc::pickSecondDisc();
  if (picked.empty()) {
    return FALSE;
  }
  g_paths[1] = picked;
  return change(number, current) ? TRUE : FALSE;
}
