// The picture's shape (aspect = original | fill), and where 2D goes when it fills the window (pc/widescreen.h).
#include "widescreen.hpp"

#include <dolphin/gx.h>
#include <dolphin/gx/GXAurora.h>
#include <pc/widescreen.h>

namespace {

s32 g_sent = PC_WIDE_CENTER;  // the anchor Aurora was last sent
bool g_hudEdges = true;
bool g_fill = false;  // aspect = fill

}  // namespace

namespace pc {

void setAspect(bool fill) {
  g_fill = fill;
  AuroraSetViewportPolicy(fill ? AURORA_VIEWPORT_STRETCH : AURORA_VIEWPORT_FIT);
  AuroraSetWidescreen(fill);
}

void setHudEdges(bool edges) { g_hudEdges = edges; }

void rebootWidescreen() { pcWideAnchor(PC_WIDE_CENTER); }

}  // namespace pc

extern "C" {

// Sent whether the picture fills the window or not: Aurora ignores it when widescreen is off.
s32 pcWideAnchor(s32 anchor) {
  const s32 before = g_sent;
  if (anchor != g_sent) {
    g_sent = anchor;
    AuroraSetWideAnchor(static_cast<AuroraWideAnchor>(anchor));
  }
  return before;
}

s32 pcWideHud(s32 edge) { return g_hudEdges ? edge : PC_WIDE_CENTER; }

BOOL pcWideFills(void) { return g_fill; }

void pcWideClearColor(u8 rgb[3], const u8 fog[3]) {
  const bool magenta = rgb[0] >= 0xE0 && rgb[1] <= 0x20 && rgb[2] >= 0xE0;
  if (g_fill && magenta) {
    rgb[0] = fog[0];
    rgb[1] = fog[1];
    rgb[2] = fog[2];
  }
}

}  // extern "C"
