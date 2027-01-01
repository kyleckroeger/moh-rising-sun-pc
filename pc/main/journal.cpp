// The journal (pc/journal.h). Only the game's thread writes it.
#include "journal.hpp"

#include <pc/journal.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <unordered_map>

namespace {

constexpr int kSecond = 30;       // updates
constexpr int kAgain = 60 * kSecond;  // before the same sound is told refused again
constexpr int kOldBank = 1000;    // set apart from the numbers of refusals
constexpr int kEndLeft = 250;     // ms: a stream that stops with no more left has ended by itself
constexpr float kSilent = 0.02f;  // volume

struct Stream {
  u32 alias;
  int slot;
  int started;  // updates
  int left = -1;
  int still = 0;   // updates for which left has stayed the same
  int silent = 0;  // updates at no volume
  float loudest;
  bool fadingOut = false;
};

int g_updates = 0;
bool g_paused = false;
std::unordered_map<u32, Stream> g_streams;
std::unordered_map<unsigned long long, int> g_refused;  // alias and number: the update of its last line

float seconds(int updates) { return static_cast<float>(updates) / kSecond; }

// Whether a line about this sound and number is due: at most one a minute.
bool isDue(u32 alias, int number) {
  const auto [it, isNew] =
      g_refused.try_emplace((static_cast<unsigned long long>(alias) << 32) | static_cast<u32>(number), g_updates);
  if (!isNew && g_updates - it->second < kAgain) {
    return false;
  }
  it->second = g_updates;
  return true;
}

void over(u32 event, const Stream& s, const char* how) {
  pcJournal("stream %u (%08x) in slot %d %s after %.1f s, %.1f s left, loudest %.2f", event, s.alias, s.slot, how,
            seconds(g_updates - s.started), s.left < 0 ? 0.0f : s.left / 1000.0f, s.loudest);
}

}  // namespace

extern "C" void pcJournal(const char* format, ...) {
  char text[256];
  va_list args;
  va_start(args, format);
  std::vsnprintf(text, sizeof text, format, args);
  va_end(args);
  const int tenths = g_updates * 10 / kSecond;
  std::fprintf(stderr, "journal %d:%02d.%d %s\n", tenths / 600, tenths / 10 % 60, tenths % 10, text);
}

extern "C" void pcJournalLevel(void) {
  g_updates = 0;
  g_refused.clear();
}

extern "C" void pcJournalUpdate(void) { ++g_updates; }

extern "C" void pcJournalStreamStart(u32 event, u32 alias, int slot, f32 volume) {
  g_streams[event] = {.alias = alias, .slot = slot, .started = g_updates, .loudest = volume};
  pcJournal("stream %u (%08x) starts in slot %d, volume %.2f", event, alias, slot, volume);
}

extern "C" void pcJournalStreamNow(u32 event, int left, f32 volume, BOOL fadingOut) {
  const auto it = g_streams.find(event);
  if (it == g_streams.end()) {
    return;
  }
  Stream& s = it->second;
  s.fadingOut = s.fadingOut || fadingOut;
  s.loudest = std::max(s.loudest, volume);
  if (g_paused) {
    return;
  }
  // A stream whose sound doesn't get on, or plays at no volume, is as good as lost, but nothing else would say so.
  if (left != s.left) {
    if (s.still >= kSecond) {
      pcJournal("stream %u (%08x) goes on after %.1f s", event, s.alias, seconds(s.still));
    }
    s.still = 0;
    s.left = left;
  } else if (++s.still == kSecond) {
    pcJournal("stream %u (%08x) STANDS STILL in slot %d, %.1f s left", event, s.alias, s.slot, left / 1000.0f);
  }
  if (volume >= kSilent) {
    if (s.silent >= kSecond) {
      pcJournal("stream %u (%08x) is heard again after %.1f s", event, s.alias, seconds(s.silent));
    }
    s.silent = 0;
  } else if (!s.fadingOut && ++s.silent == kSecond) {
    pcJournal("stream %u (%08x) plays at NO VOLUME in slot %d", event, s.alias, s.slot);
  }
}

extern "C" void pcJournalStreamEnd(u32 event) {
  const auto it = g_streams.find(event);
  if (it == g_streams.end()) {
    return;
  }
  const Stream& s = it->second;
  over(event, s, s.fadingOut ? "faded out" : s.left <= kEndLeft ? "ends" : "is CUT OFF");
  g_streams.erase(it);
}

extern "C" void pcJournalStreamsDropped(void) {
  for (const auto& [event, stream] : g_streams) {
    over(event, stream, "is stopped by the restart");
  }
  g_streams.clear();
  g_paused = false;
}

extern "C" void pcJournalStreamsPaused(BOOL paused) { g_paused = paused != FALSE; }

extern "C" void pcJournalRefused(u32 alias, const char* why, int number) {
  if (isDue(alias, number)) {
    pcJournal("sound %08x REFUSED: %s (%d)", alias, why, number);
  }
}

extern "C" void pcJournalOldBank(u32 alias, int bank, int current) {
  if (isDue(alias, kOldBank + bank)) {
    pcJournal("sound %08x plays from bank %d, which bank %d has replaced", alias, bank, current);
  }
}

void pc::rebootJournal() {
  g_updates = 0;
  g_paused = false;
  g_streams.clear();
  g_refused.clear();
}
