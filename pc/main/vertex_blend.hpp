// Moving particles between game updates (vertex_blend.cpp): the CPU writes their positions into their vertices.
#pragma once

#include <aurora/aurora.h>

#include <cstdint>

namespace pc {

struct VertexBlendCounts {
  uint32_t draws = 0;     // particle draws
  uint32_t blended = 0;   // of which moved between updates
  uint32_t vertices = 0;  // vertices moved
};

void initVertexBlend();
// The in-place restart (inplace_restart.hpp).
void rebootVertexBlend();

// Render worker, from the block hook after planObjectBlend: how to move the frame's particles from the places the game
// gave them (AuroraSetVertexFrom). cut: the object plan's BlendCut; nothing is moved then.
void planVertexBlend(const AuroraBlockFrame* frame, unsigned cut);
const VertexBlendCounts& lastVertexBlendCounts();
bool vertexBlendPending(unsigned frame);
// Render worker, as a redraw of game frame `frame` at alpha is asked for (aurora_replay_vertex_lerp).
void writeVertexBlend(unsigned frame, double alpha);

}  // namespace pc
