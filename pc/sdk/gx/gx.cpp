// The write-gather pipe and the display-copy hook (pc/gx.h).

#include <dolphin/gx/GXFifo.h>
#include <dolphin/gx/GXPixel.h>
#include <dolphin/gx/GXTransform.h>
#include <dolphin/mtx.h>
#include <pc/gx.h>
#include <pc/os.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <thread>
#include <utility>

namespace {
std::atomic<PCGXCopyHook> g_copyHook;
u8* g_redirect = nullptr;  // only game code touches it, one thread at a time

std::atomic<bool> g_frameOpen = false;
std::atomic<u32> g_drawsDone = 0;  // counted on Aurora's thread

void noteDrawDone() {
  ++g_drawsDone;
  g_drawsDone.notify_all();
}

void waitDrawsDone(void* before) { g_drawsDone.wait(static_cast<u32>(reinterpret_cast<uintptr_t>(before))); }
}  // namespace

extern "C" {

PCGXCopyHook pcGXSetCopyHook(PCGXCopyHook hook) { return g_copyHook.exchange(hook); }

void pcGXCopyDisp(void* dest, GXBool clear) {
  if (PCGXCopyHook hook = g_copyHook.load()) {
    hook();
  }
  GXCopyDisp(dest, clear);
}

void pcGXSetFrameOpen(BOOL open) { g_frameOpen = open != FALSE; }

void pcGXDrawDone(void) {
  if (g_frameOpen && !pcOSIsLockstep()) {
    GXSetDrawDoneCallback(noteDrawDone);
    const u32 before = g_drawsDone;
    GXSetDrawDone();
    // Nearly always done at once: sleeping only pays for the long waits.
    const auto soon = std::chrono::steady_clock::now() + std::chrono::microseconds(500);
    while (g_drawsDone == before && std::chrono::steady_clock::now() < soon) {
      std::this_thread::yield();
    }
    if (g_drawsDone == before) {
      pcOSWaitHost(waitDrawsDone, reinterpret_cast<void*>(static_cast<uintptr_t>(before)));
    }
  }
  GXDrawDone();  // Aurora's own end of it; with nothing left to draw it doesn't wait
}

// The GameCube's position and texture matrices share one memory, so a position matrix can be GX_IDENTITY, the last
// texture matrix, which the SDK sets up at the start. Aurora's shaders have no place for it among the matrices, and
// would use whichever texture matrix is last. The game loads its own position matrices only into GX_PNMTX0.
void pcGXSetCurrentMtx(u32 id) {
  if (id == GX_IDENTITY) {
    static const Mtx identity = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
    GXLoadPosMtxImm(identity, GX_PNMTX9);
    id = GX_PNMTX9;
  }
  GXSetCurrentMtx(id);
}

// Aurora has only the C version of this one.
#undef PSMTXIdentity
void PSMTXIdentity(Mtx m) { C_MTXIdentity(m); }

GXBreakPtCallback GXSetBreakPtCallback(GXBreakPtCallback cb) {
  static GXBreakPtCallback callback;
  return std::exchange(callback, cb);
}

// Aurora has no draw sync interrupt: the game's frame end calls the callback itself (src/eagl/rendercontext.cpp).
GXDrawSyncCallback GXSetDrawSyncCallback(GXDrawSyncCallback cb) {
  static GXDrawSyncCallback callback;
  return std::exchange(callback, cb);
}

// Only the restart calls it, after which nothing of what was sent is drawn or read.
void GXAbortFrame(void) {}

// Fog uses a pixel's depth; the table has how much longer the line of sight is than the depth, at every 32 pixels from
// the centre, as 4.8 fixed point.
void GXInitFogAdjTable(GXFogAdjTable* table, u16 width, const f32 projmtx[4][4]) {
  const bool perspective = projmtx[3][3] == 0.0f;
  const f32 farZ = perspective ? projmtx[2][3] / (projmtx[2][2] + 1.0f) : (1.0f + projmtx[2][3]) / projmtx[2][2];
  const f32 sideX = perspective ? farZ / projmtx[0][0] : 1.0f / projmtx[0][0];
  for (u32 i = 0; i < 10; ++i) {
    const f32 x = static_cast<f32>((i + 1) * 32) * 2.0f / static_cast<f32>(width) * sideX;
    table->r[i] = static_cast<u16>(static_cast<u32>(256.0f * std::sqrt(1.0f + x * x / (farZ * farZ))) & 0xfff);
  }
}

void GXRedirectWriteGatherPipe(void* ptr) { g_redirect = static_cast<u8*>(ptr); }

void GXRestoreWriteGatherPipe(void) { g_redirect = nullptr; }

void pcGXPipeWrite(u32 value, u32 size) {
  if (g_redirect != nullptr) {
    for (u32 i = 0; i < size; ++i) {
      *g_redirect++ = static_cast<u8>(value >> (8 * (size - 1 - i)));
    }
    return;
  }
  switch (size) {
  case 1:
    GXCmd1u8(static_cast<u8>(value));
    break;
  case 2:
    GXCmd1u16(static_cast<u16>(value));
    break;
  default:
    GXCmd1u32(value);
    break;
  }
}

}  // extern "C"
