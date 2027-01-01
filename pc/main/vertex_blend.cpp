// Moving particles between game updates. From the Frontline port (bc840d8), without its faces.
//
// A particle system draws all its particles anew each update from its emitter's clock: a particle's place is a formula
// of its age and random numbers drawn in the same order every time (CParticleSystem's draw). So the game's draw also
// works out each particle's corners at the time of the update before, with the same numbers, and hands them over after
// each generation's draw (AuroraSetVertexFrom). Redraws move every vertex from there to where the update put it, on the
// GPU. A generation emitted since then has no place before and appears where it is. Particles live in their emitter's
// space; its matrix is blended as an object's.
//
// A tracer (PC_DRAW_TRACER) is a quad along what its bullet flew this update, so the update before it was that much
// further back: CProjectileBullet's draw hands that over. In the bullet's first update it appears where it is.
#include "vertex_blend.hpp"

#include "smooth_view.hpp"

#include <dolphin/gx/GXAurora.h>
#include <pc/draw_tag.h>

#include <vector>

extern "C" BOOL pcVertexFromOn = FALSE;
extern "C" BOOL pcDirectPositions = FALSE;

namespace pc {
namespace {

// Game thread.
std::vector<float> g_fromQuads;
float g_particleStep = 0.0f;

// Render worker.
bool g_on = false;
unsigned g_planFrame = 0;
std::vector<AuroraVertexLerp> g_lerps;
std::vector<float> g_data;
uint64_t g_id = 0;
VertexBlendCounts g_counts;

}  // namespace

void initVertexBlend() {
  g_on = true;
  aurora_record_vertex_draws(1u << PC_DRAW_PARTICLES | 1u << PC_DRAW_TRACER);
  pcVertexFromOn = TRUE;
}

void rebootVertexBlend() {
  g_fromQuads.clear();
  g_particleStep = 0.0f;
}

const VertexBlendCounts& lastVertexBlendCounts() { return g_counts; }

bool vertexBlendPending(unsigned frame) { return g_on && frame == g_planFrame && !g_lerps.empty(); }

void planVertexBlend(const AuroraBlockFrame* frame, unsigned cut) {
  if (!g_on) {
    return;
  }
  g_lerps.clear();
  g_data.clear();
  ++g_id;
  g_counts = {};
  g_planFrame = 0;
  FrameInfo info;
  if (!frameInfo(frame->user, info)) {
    return;
  }
  g_planFrame = info.frame;
  for (uint32_t i = 0; i < frame->vertexDrawCount; ++i) {
    const AuroraVertexDraw& draw = frame->vertexDraws[i];
    ++g_counts.draws;
    // Aurora moves floats by whole words of the vertex buffer.
    const bool whole = (draw.offset + draw.posOffset) % 4 == 0 && draw.stride % 4 == 0;
    if (cut != 0 || draw.from < 0 || draw.posType != 4 /* GX_F32 */ || draw.posCount != 3 || !whole) {
      continue;
    }
    const float* from = frame->vertexFrom + 3 * static_cast<size_t>(draw.from);
    g_lerps.push_back({draw.offset + draw.posOffset, static_cast<uint32_t>(g_data.size()), draw.vtxCount, draw.stride,
                       3, AURORA_LERP_F32});
    g_data.insert(g_data.end(), from, from + 3 * static_cast<size_t>(draw.vtxCount));
    ++g_counts.blended;
    g_counts.vertices += draw.vtxCount;
  }
}

void writeVertexBlend(unsigned frame, double alpha) {
  if (vertexBlendPending(frame)) {
    aurora_replay_vertex_lerp(g_lerps.data(), static_cast<uint32_t>(g_lerps.size()), g_id, g_data.data(),
                              static_cast<uint32_t>(g_data.size()), static_cast<float>(alpha));
  }
}

}  // namespace pc

// Game thread (pc/draw_tag.h).
extern "C" void pcParticleUpdate(float dt) { pc::g_particleStep = dt; }

extern "C" float pcParticleStep(void) { return pc::g_particleStep > 0.0f ? pc::g_particleStep : 0.0f; }

extern "C" void pcVertexFromQuad(const float* corners) {
  pc::g_fromQuads.insert(pc::g_fromQuads.end(), corners, corners + 12);
}

extern "C" void pcVertexFromFlush(u32 count, u32 key) {
  if (count != 0 && pc::g_fromQuads.size() == static_cast<size_t>(count) * 3) {
    AuroraSetVertexFrom(pc::g_fromQuads.data(), count, key);
  }
  pc::g_fromQuads.clear();
}
