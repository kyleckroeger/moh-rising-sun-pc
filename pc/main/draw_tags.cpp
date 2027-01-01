// Which object each draw is, for moving objects between game updates (pc/draw_tag.h). From the Frontline port (bc840d8),
// for this game's queued draws.
//
// A tag is the scene node's place in game memory, what it draws (so that a pool address used again by another kind of
// object gets another tag), how many times the node has drawn that this frame, and the kind of draw in the top byte.
// Tags are the same every run (pc::stableAddr32). Aurora records every uniform block a frame draws with and its tag;
// when the frame is done, the render worker matches its tagged blocks with the frame before's by tag and order, and
// calls the hook here, which has the frame's blend planned (object_blend.cpp, vertex_blend.cpp).
#include "draw_tags.hpp"

#include "object_blend.hpp"
#include "skin_pose.hpp"
#include "smooth_view.hpp"
#include "vertex_blend.hpp"

#include <aurora/aurora.h>
#include <dolphin/gx/GXAurora.h>
#include <pc/draw_tag.h>
#include <pc/game_types.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>

extern "C" BOOL pcDrawTagsOn = FALSE;
extern "C" const void* pcHeldGun = nullptr;
extern "C" BOOL pcDrawingHeldGun = FALSE;

namespace pc {
namespace {

constexpr uint64_t kIdentityMask = (uint64_t{1} << 56) - 1;

uint64_t mix(uint64_t x) {  // splitmix64's finalizer
  x ^= x >> 30;
  x *= 0xBF58476D1CE4E5B9ull;
  x ^= x >> 27;
  x *= 0x94D049BB133111EBull;
  return x ^ (x >> 31);
}

// Below the kind: 24 bits for the node alone, so that blending can treat an object's draws as a whole
// (object_blend.cpp), and 32 for what it draws. Two nodes sharing the 24 bits only means both are left unblended
// together when one is.
uint64_t makeTag(uint32_t kind, uint32_t node, uint32_t mesh, uint32_t part, uint32_t nth) {
  const uint64_t object = mix(node) & 0xFFFFFFu;
  const uint64_t what = static_cast<uint32_t>(mix(mix(mix(node) ^ mesh) ^ (static_cast<uint64_t>(part) << 32 | nth)));
  const uint64_t identity = (object << 32 | what) & kIdentityMask;
  return static_cast<uint64_t>(kind) << 56 | std::max<uint64_t>(identity, 1);
}

// Open addressing for the game thread's per-frame tables: entries from older frames count as empty, so a new frame
// clears nothing.
template <typename Key, typename Value>
class FrameTable {
public:
  void nextFrame() {
    if (++m_generation == 0) {
      std::fill(m_entries.begin(), m_entries.end(), Entry{});
      m_generation = 1;
    }
    m_count = 0;
  }
  // The entry's value, added (value-initialized) if it wasn't there this frame.
  Value& get(const Key& key, bool* added = nullptr) {
    if ((m_count + 1) * 2 > m_entries.size()) {
      grow();
    }
    Entry* entry = slot(key);
    if (entry->generation != m_generation) {
      *entry = {key, Value{}, m_generation};
      ++m_count;
      if (added != nullptr) {
        *added = true;
      }
    } else if (added != nullptr) {
      *added = false;
    }
    return entry->value;
  }
  const Value* find(const Key& key) const {
    if (m_entries.empty()) {
      return nullptr;
    }
    const Entry* entry = const_cast<FrameTable*>(this)->slot(key);
    return entry->generation == m_generation ? &entry->value : nullptr;
  }

private:
  struct Entry {
    Key key{};
    Value value{};
    uint32_t generation = 0;
  };
  Entry* slot(const Key& key) {
    const size_t mask = m_entries.size() - 1;
    for (size_t i = hashKey(key) & mask;; i = (i + 1) & mask) {
      Entry& entry = m_entries[i];
      if (entry.generation != m_generation || entry.key == key) {
        return &entry;
      }
    }
  }
  void grow() {
    std::vector<Entry> old;
    old.swap(m_entries);
    m_entries.assign(std::max<size_t>(old.size() * 2, 1024), Entry{});
    for (const Entry& entry : old) {
      if (entry.generation == m_generation) {
        *slot(entry.key) = entry;
      }
    }
  }
  static size_t hashKey(const Key& key) { return static_cast<size_t>(mix(key.hash())); }
  std::vector<Entry> m_entries;
  size_t m_count = 0;
  uint32_t m_generation = 1;
};

struct DrawKey {
  uint32_t kind = 0, node = 0, mesh = 0, part = 0;
  uint64_t hash() const { return (static_cast<uint64_t>(node) << 32 | mesh) ^ mix(static_cast<uint64_t>(kind) << 32 | part); }
  bool operator==(const DrawKey&) const = default;
};

// Game thread.
const void* g_node = nullptr;
FrameTable<DrawKey, uint32_t> g_draws;  // how many times a node has drawn a part this frame
u64 g_tag = 0;

// Render worker: --blend-log.
std::FILE* g_log = nullptr;

void logFrame(const AuroraBlockFrame* frame) {
  FrameInfo info;
  if (!frameInfo(frame->user, info)) {
    return;
  }
  uint32_t blocks[PC_DRAW_KINDS]{}, matched[PC_DRAW_KINDS]{}, locked = 0;
  for (uint32_t i = 0; i < frame->count; ++i) {
    const AuroraDrawBlock& block = frame->blocks[i];
    const uint32_t kind = static_cast<uint32_t>(block.tag >> 56);
    if ((block.flags & AURORA_BLOCK_PERSPECTIVE) && kind < PC_DRAW_KINDS) {
      ++blocks[kind];
      matched[kind] += block.prev >= 0;
      locked += (block.flags & AURORA_BLOCK_VIEW_LOCKED) != 0;
    }
  }
  const BlendCounts& b = lastBlendCounts();
  const VertexBlendCounts& v = lastVertexBlendCounts();
  std::fprintf(g_log, "%u", info.frame);
  for (int k = 0; k < PC_DRAW_KINDS; ++k) {
    std::fprintf(g_log, ",%u,%u", blocks[k], matched[k]);
  }
  std::fprintf(g_log, ",%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n", locked, b.cut, b.candidates, b.blocks, b.still,
               b.objects, b.rejectMove, b.rejectTurn, b.rejectShape, b.rejectNew, b.rejectCount, v.draws, v.blended,
               v.vertices, b.follow, b.heldByNumber);
  for (const BlendReject& r : lastBlendRejects()) {
    std::fprintf(g_log, "#reject,%u,%06x,%u,%u,%.4g,%.4g,%016llx,%u\n", info.frame, r.object, r.reason, r.kind, r.move,
                 r.turn, static_cast<unsigned long long>(r.tag), r.held ? 1u : 0u);
  }
  std::fflush(g_log);
}

void blockHook(const AuroraBlockFrame* frame, const AuroraBlockFrame* prev) {
  planObjectBlend(frame, prev);
  planVertexBlend(frame, lastBlendCounts().cut);
  if (g_log != nullptr) {
    logFrame(frame);
  }
}

}  // namespace

void initDrawTags(const std::string& log) {
  if (!log.empty()) {
    g_log = std::fopen(log.c_str(), "w");
    if (g_log == nullptr) {
      std::fprintf(stderr, "can't write %s\n", log.c_str());
    } else {
      std::fprintf(g_log, "frame,untagged,_,static,static_m,skinned,skinned_m,sky,sky_m,particles,particles_m,tracer,"
                          "tracer_m,world,world_m,decal,decal_m,locked,cut,candidates,blended,still,objects,move,turn,"
                          "shape,new,count,particle_draws,particle_blended,vertices,follow,held_by_number\n");
    }
  }
  pcDrawTagsOn = TRUE;
  initSkinPoses();
  aurora_set_block_hook(blockHook);
}

void rebootDrawTags() {
  g_node = nullptr;
  g_draws.nextFrame();
  g_tag = 0;
  pcHeldGun = nullptr;
  rebootSkinPoses();
}

}  // namespace pc

extern "C" void pcDrawBeginImpl(void) {
  pc::g_node = nullptr;
  pc::g_draws.nextFrame();
}

extern "C" void pcDrawNodeImpl(const void* node) { pc::g_node = node; }

extern "C" u64 pcDrawTagImpl(u32 kind, u32 object, u32 mesh, u32 part) {
  using namespace pc;
  const u64 held = pcDrawingHeldGun ? PC_DRAW_HELD : 0;
  if (kind != PC_DRAW_STATIC && kind != PC_DRAW_SKINNED && kind != PC_DRAW_PARTICLES) {
    return static_cast<u64>(kind) << 56 | held;  // no object to move
  }
  const uint32_t node = (g_node != nullptr ? stableAddr32(g_node) : 0) ^ (held != 0 ? 1 : 0);  // apart from its vehicle
  const uint32_t what = static_cast<uint32_t>(mix(object)) ^ mesh;
  uint32_t& nth = g_draws.get(DrawKey{kind, node, what, part});
  return makeTag(kind, node, what, part, nth++) | held;
}

extern "C" void pcDrawSetTag(u64 tag) {
  if (pcDrawTagsOn) {
    pc::g_tag = tag;
    pc::skinPoseTag(tag);
    AuroraSetDrawTag(tag);
  }
}

extern "C" void pcDrawPause(void) {
  if (pcDrawTagsOn) {
    AuroraSetDrawTag(static_cast<u64>(PC_DRAW_DECAL) << 56);
  }
}

extern "C" void pcDrawResume(void) {
  if (pcDrawTagsOn) {
    AuroraSetDrawTag(pc::g_tag);
  }
}
