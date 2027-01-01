// Moving objects between game updates, with --smooth-motion.
//
// The game updates 59.94 times a second and its logic is never blended. Frames between updates redraw the last game
// frame (smooth_view.cpp); here the objects in them are moved partway from where the update before put them to where
// the last one did. The camera's position isn't, on foot: it moves towards where the next update will put it
// (smooth_view.cpp's prediction; with --hold-camera-on-foot it stays where the last update put it, with
// --extrapolate-motion ahead of it), and turning is shown at once from fresh input as before. So blended objects are
// drawn up to one update behind the camera. Riding, the camera's position is blended too (below).
//
// Aurora's block table (aurora_set_block_hook) gives every tagged uniform block of a frame (pc/draw_tag.h) with its
// match in the frame before and both frames' matrices as drawn. Each matrix is model-to-eye, MV = V * W. For an
// object in this frame (N) and the frame before (N-1):
// - its matrix in N-1, moved into N's eye space: X0 = D * MV_{N-1}, D = V_N * V_{N-1}^-1 (the camera's change);
// - its own in N: X1 = MV_N;
// - shown at alpha: Xb = blend(X0, X1, alpha) (blend_math.hpp: lerp the translation and scale, slerp the rotation).
// That is V_N * blend(W_{N-1}, W_N, alpha): the object's place in the world blended, seen from N's camera. Blending in
// N's eye space instead of the world keeps the numbers small. Normals follow as E^-T * N_N, E = Xb * X1^-1.
// The weapon in hand is drawn fixed to the view (AuroraSetViewLocked), so it is blended in eye space as it is: X0 =
// MV_{N-1}.
//
// Soldiers: a skinned draw's matrices take the model's rest pose to the eye, so their translations aren't joints, and
// half of them are sums of several bones. Blended one by one, neighbouring parts came apart or shrank between updates.
// So the skeleton is blended instead (skin_pose.hpp keeps each frame's): every bone turns about its own joint, which
// hangs on its parent, and the sums are made again from the bones (planPose, writeBones, writeSkin). What a soldier
// carries or wears is drawn with him, and hangs on the bone it follows best (planAttached).
//
// What is blended: props, vehicles and their parts (PC_DRAW_STATIC), soldiers and the weapon (PC_DRAW_SKINNED) and
// particle systems' emitters (PC_DRAW_PARTICLES). Not: the world and decals (they follow the camera, which isn't
// blended), the sky (it only turns), tracers (drawn in the world). Nor what didn't move. The vertices that particles,
// tracers and morphing faces rebuild on the CPU each update are moved by vertex_blend.cpp, in the same redraws.
//
// Whole objects: blocks are grouped by the node that drew them (the tag's object bits). A part that moved more than the
// limits allow in one update (a propeller, one quick limb) goes with the object's steadiest part instead (carry), and so
// does a part with no match in the frame before (a muzzle flash, a changed level of detail). The object isn't blended at
// all if most of its parts moved too far, or if a matrix isn't rotation and scale. Nor is anything in a frame after a
// cut, a camera switch or jump, an update that took more than one step, or the first frame after those, when objects the
// game put somewhere new can still be on their way.
//
// Riding: whatever carries the camera, such as the landing craft, moves with it in the world. Blended while the
// camera is held, it would be drawn up to one update behind the camera, and jump back by one camera step each time a
// new game frame is shown: a sawtooth against the view, where unblended it stood still in the view. So while the game
// says the player is carried (pcReportCarried), smooth_view.cpp blends the camera's position as well, and the two move
// together. Each frame's counts (BlendCounts) measure the sawtooth the held camera would give, and --latency the jump
// actually shown.
//
// Cost: moves are found by the hashes Aurora keeps of each matrix (AuroraBlockHashes), so a move seen again (a bone is
// loaded again for every part of a soldier) is found without reading its matrices. Each new move is taken apart once
// a game frame; its matrix before was this frame's matrix now in the plan before, taken apart then, and is only moved
// into the new eye space. A redraw blends each move once and hands the blended matrices, with the copies that put them
// in every slot that uses them, to Aurora (aurora_replay_copy), which scatters them on the GPU.

#include "object_blend.hpp"

#include "blend_math.hpp"
#include "skin_pose.hpp"
#include "smooth_view.hpp"
#include "vertex_blend.hpp"

#include <pc/draw_tag.h>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <vector>

namespace pc {
namespace {

using blend::invert;
using blend::Parts;
using blend::transform;

// Twice Frontline's: this game's updates are twice as long.
constexpr blend::Limits kWorldLimits{4.0, 75.0};
// A plane flies 5.7 an update. A longer move than the limit blends if the object moved nearly as far in the update
// before: it flies, rather than being put somewhere else.
constexpr double kFlightMove = 12.0;
constexpr float kFlightGain = 1.25f;
// In eye space: the weapon's bob and sway, and the hands' quickest moves as it is reloaded (0.58 an update measured).
// Another weapon, or a part that comes or goes, has no match in the frame before and isn't blended whatever this is.
constexpr blend::Limits kWeaponLimits{1.5, 120.0};
// Soldiers' bones: a quick limb turns more than other things do, and one bone past the limit stops the whole soldier.
constexpr double kSkinnedTurnDegrees = 105.0;
// Updates of up to this many steps blend (a late frame's is 1.5 or 2; slow motion's are below 1).
constexpr float kMaxBlendStep = 2.0f;

// Below these a matrix didn't move: drawn as it is.
constexpr double kStillMove = 1e-3;
constexpr double kStillTurnDegrees = 0.01;
constexpr double kStillScale = 1e-4;

// The limits with turns as the cosine of half the angle, which the quaternions' dot product gives.
struct Thresholds {
  double move;
  double turnHalfCos;
};
const Thresholds kWorldThresholds{kFlightMove, std::cos(kWorldLimits.turnDegrees * M_PI / 360.0)};
const Thresholds kWeaponThresholds{kWeaponLimits.move, std::cos(kWeaponLimits.turnDegrees * M_PI / 360.0)};
const Thresholds kSkinnedThresholds{kFlightMove, std::cos(kSkinnedTurnDegrees * M_PI / 360.0)};
const double kStillTurnHalfCos = std::cos(kStillTurnDegrees * M_PI / 360.0);

// One matrix's move between the two updates. Blocks share many: a soldier's bones are loaded again for each of its
// parts, so each distinct (before, after, normal) is worked out once a frame and once a redraw.
struct Motion {
  Parts from, to;
  blend::SlerpPlan turn;
  double basis[3][3];  // A1^T * N1, for the normal
  bool normal;
  uint8_t status;      // 0 moved, kStill, or a Reject
  float move, turnDegrees;
  int32_t used;        // its place among the moves the plan uses (g_used), or -1
  int32_t lerp;        // its matrices in g_lerps, blended number by number, or -1
  int32_t swing;       // its move in g_swings, or -1
  int32_t skin;        // its bones in g_skins, or -1
  int32_t attach;      // what it hangs on in g_attached, or -1
  bool carried;        // too quick itself, so it goes with the rest of its object (carry)
};

// This game sends the GPU matrices that are weighted sums of several bones, for vertices those bones share. Such a sum
// isn't a rotation and scale, and is a straight line's worth of its bones between updates too: it is blended number by
// number. Its normals stay the frame's own.
struct Lerp {
  float from[3][4], to[3][4];
};
std::vector<Lerp> g_lerps;

// The weapon in hand. The game stretches its view in depth, on top of every matrix of it (1, 1, 1.26), so none of them is
// a rotation and scale; and half are sums of bones. Without the stretch each is a rotation after a small one of its own
// (blend::polar). Blended number by number a quick swing shrank and cut the corner, and one part past the limits stopped
// the whole weapon, which had none to go with: a melee blow stood still for three updates.
struct Swing {
  blend::Screw move;
  double stretchFrom[3][3], stretchTo[3][3];
  double viewFrom[3], viewTo[3];
  double normal[3][3];  // R1^T * N1
};
std::vector<Swing> g_swings;
double g_weaponView[3]{};  // this frame's stretch, and the frame before's; 0: none found
double g_weaponViewBefore[3]{};
constexpr double kSwingMove = 3.0;
constexpr float kSpinMove = 1.0f;
const double kTurningHalfCos = std::cos(5.0 * M_PI / 360.0);

// A soldier. Each bone turns from one update to the next about its own joint, which stays where its parent's bone has it
// (skin_pose.hpp); the sums of bones the GPU gets are made again from those. Blended one by one the matrices cut each
// turn's corner by their distance from the model's own origin, at his feet, and the sums shrank: his parts came apart.
using blend::BoneMove;  // its parent: in g_bones
std::vector<BoneMove> g_bones;
std::vector<blend::Matrix> g_bonesNow;  // at the redraw's alpha
// An object's pose in this frame and the one before: its bones in g_bones.
struct PosePair {
  int pose = -1, before = -1;
  uint32_t first = 0, count = 0;
  float move = 0.0f;  // the first bone's joint
};
std::vector<PosePair> g_poses;  // by g_objects' index
struct SkinMove {
  uint32_t bone[3];
  float weight[3];
};
std::vector<SkinMove> g_skins;
// What a soldier holds or wears hangs on one of his bones: from and to are its places in that bone's rest pose.
struct Attached {
  uint32_t bone;
  double from[3][4], to[3][4];
};
std::vector<Attached> g_attached;
std::shared_ptr<const SkinFrame> g_skinNow, g_skinBefore;
// Farther than this in one update a soldier was put somewhere else, unless he moved like it in the update before too.
constexpr float kSoldierMove = 1.5f;

struct SlotRef {
  uint32_t motion;
  uint8_t slot;
};

struct BlockPlan {
  uint32_t posOffset;
  uint32_t firstSlot, slotCount;
};

// What a redraw uploads: the position matrix of each move the plan uses, in order, then their normal matrices (3x3 in
// 3x4, the padding column the frame's own). Consecutive slots of a block often take consecutive moves (a soldier's
// bones, the first time they are loaded), and are then copied in one piece.
constexpr uint32_t kMatrixFloats = 12;

// Render worker.
bool g_on = false;
bool g_verify = false;
unsigned g_planFrame = 0;
std::vector<BlockPlan> g_blocks;
std::vector<SlotRef> g_slots;
std::vector<Motion> g_motions;
// Motion lookup by the matrices that decide it, by their hashes (AuroraBlockHashes): before, now, and the normal now.
struct MotionKey {
  uint64_t x0, x1, n1;
  uint32_t flags;  // 1 locked, 2 normal, 4 skinned
};
std::vector<MotionKey> g_motionKeys;
// Where each motion's own matrices are in the frame, while planning.
struct MotionOwn {
  const float (*x1)[4];
  const float (*n1)[4];
};
std::vector<MotionOwn> g_motionOwn;
// Open addressing: each entry's hash and index + 1, or 0.
struct TableEntry {
  uint64_t hash;
  uint32_t index;
};
std::vector<TableEntry> g_motionTable;
size_t g_lastMotions = 0;

// A table for `size` entries, half full: small enough to stay in the cache.
void startTable(std::vector<TableEntry>& table, size_t size) {
  size_t capacity = 1024;
  while (capacity < 2 * size) {
    capacity *= 2;
  }
  table.assign(capacity, TableEntry{});
}

// Matrices taken apart, by their hashes: this plan's, and the plan before's. A matrix now is, in the next frame, a
// matrix before (as the frame before drew it), which is then taken apart already: moved into the next frame's eye
// space, it needs no decomposition of its own.
struct Decomposed {
  Parts parts;
  bool ok;
};
struct DecomposedTable {
  std::vector<Decomposed> items;
  std::vector<TableEntry> table;
  void start(size_t count) {
    items.clear();
    startTable(table, count);
  }
  const Decomposed* find(uint64_t hash) const {
    if (table.empty()) {
      return nullptr;
    }
    const size_t mask = table.size() - 1;
    for (size_t i = hash & mask;; i = (i + 1) & mask) {
      const TableEntry& entry = table[i];
      if (entry.index == 0) {
        return nullptr;
      }
      if (entry.hash == hash) {
        return &items[entry.index - 1];
      }
    }
  }
  // A new entry for the hash, which find didn't find; null if the table is full.
  Decomposed* add(uint64_t hash) {
    if (2 * (items.size() + 1) > table.size()) {
      return nullptr;
    }
    const size_t mask = table.size() - 1;
    size_t i = hash & mask;
    while (table[i].index != 0) {
      i = (i + 1) & mask;
    }
    items.emplace_back();
    table[i] = {hash, static_cast<uint32_t>(items.size())};
    return &items.back();
  }
};
DecomposedTable g_decomposed, g_decomposedBefore;

// The moves the plan uses (indices into g_motions), the copies that put them in place (aurora_replay_copy), and their
// matrices as the frame drew them and as the last redraw blended them.
std::vector<uint32_t> g_used;
std::vector<AuroraReplayCopy> g_copies;
uint64_t g_copiesId = 0;
std::vector<float> g_own, g_blended;
BlendCounts g_counts;
// The weapon's own view narrows or widens in this frame (FrameInfo): its matrices are scaled across it, even where the
// weapon stands still.
double g_weaponFrom = 0.0, g_weaponTo = 0.0;
bool g_weaponZooms = false;

// --blend-test checks.
struct Checks {
  uint64_t slots = 0;
  double maxOffSegment = 0.0;  // the translation's distance from the segment between the two updates
  double maxOffAlpha = 0.0;    // how far along it is from alpha, as a fraction of the segment
  double maxUnit = 0.0;        // the rotation's distance from orthonormal
  double maxNormal = 0.0;      // the normal matrix's distance from the inverse transpose, relative
} g_checks;

// The candidates of a frame, before whole objects are rejected.
struct Candidate {
  uint32_t block;
  uint32_t object;  // index into g_objects
  bool locked;
};
std::vector<Candidate> g_candidates;
struct ObjectState {
  uint8_t reject = 0;  // 0, or the first reason
  uint8_t kind = 0;
  uint64_t tag = 0;
  float move = 0.0f, turn = 0.0f;
  float limit = static_cast<float>(kWorldLimits.move);  // on its moves in this frame (kFlightMove)
  float most = 0.0f;                                    // the longest of them
  int32_t steady = -1;       // the move of the part that turned least, or kStillPart
  double steadyCos = -1.0;   // the cosine of half its angle
  uint32_t good = 0, quick = 0;  // its slots within the limits, and those past them
  bool moved = false;
  bool counted = false;
  bool held = false;
};
// This frame's objects, in the order of their object hash; g_blockObject gives each block's.
std::vector<ObjectState> g_objects;
std::vector<uint32_t> g_objectIds;
std::vector<uint32_t> g_blockObject;
constexpr int32_t kStillPart = -2;
// The slots past the limits, until their object's other parts are known.
struct Carry {
  uint32_t motion, object, block;
  uint8_t why;
};
std::vector<Carry> g_carries;
// The frame before's objects that moved, in the same order, with ObjectState::most.
std::vector<std::pair<uint32_t, float>> g_lastMoves;
u32 g_lastMovesFrame = 0;
// (object hash, block) of the candidate blocks in this frame and the one before, sorted: each object's blocks in order.
std::vector<std::pair<uint32_t, uint32_t>> g_now, g_before;
std::vector<uint32_t> g_left;    // the frame before's blocks of an object that none of this frame's has matched
std::vector<int32_t> g_matches;  // each block's match in the frame before, or -1

enum Reject : uint8_t { kMove = 1, kTurn, kShape, kNew, kCount, kStill = 255 };

uint64_t mix(uint64_t h) {
  h ^= h >> 33;
  h *= 0xFF51AFD7ED558CCDull;
  h ^= h >> 33;
  return h;
}

uint64_t hashKey(const MotionKey& key) {
  return mix(key.x0 ^ mix(key.x1 + 0x9E3779B97F4A7C15ull) ^ mix(key.n1 * 3 + key.flags));
}

// The motion with this key, or a new one (its index past the end).
uint32_t findMotion(const MotionKey& key, bool& found) {
  if (2 * (g_motionKeys.size() + 1) > g_motionTable.size()) {
    std::vector<TableEntry> old(2 * g_motionTable.size(), TableEntry{});
    old.swap(g_motionTable);
    const size_t mask = g_motionTable.size() - 1;
    for (const TableEntry& entry : old) {
      if (entry.index != 0) {
        size_t i = entry.hash & mask;
        while (g_motionTable[i].index != 0) {
          i = (i + 1) & mask;
        }
        g_motionTable[i] = entry;
      }
    }
  }
  const uint64_t hash = hashKey(key);
  const size_t mask = g_motionTable.size() - 1;
  for (size_t i = hash & mask;; i = (i + 1) & mask) {
    TableEntry& entry = g_motionTable[i];
    if (entry.index == 0) {
      const uint32_t index = static_cast<uint32_t>(g_motionKeys.size());
      entry = {hash, index + 1};
      found = false;
      return index;
    }
    if (entry.hash == hash) {
      const MotionKey& other = g_motionKeys[entry.index - 1];
      if (other.x0 == key.x0 && other.x1 == key.x1 && other.n1 == key.n1 && other.flags == key.flags) {
        found = true;
        return entry.index - 1;
      }
    }
  }
}

void load(const float (*m)[4], double out[3][4]) {
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 4; ++c) {
      out[r][c] = m[r][c];
    }
  }
}

bool blendable(const AuroraDrawBlock& block) {
  const uint32_t kind = static_cast<uint32_t>(block.tag >> 56);
  return (kind == PC_DRAW_STATIC || kind == PC_DRAW_SKINNED || kind == PC_DRAW_PARTICLES) &&
         (block.tag & ((uint64_t{1} << 56) - 1)) != 0 &&
         (block.flags & AURORA_BLOCK_PERSPECTIVE) && !(block.flags & AURORA_BLOCK_ROTATION_ONLY) &&
         block.uniforms >= 0 && block.posLoaded != 0;
}

uint32_t objectOf(const AuroraDrawBlock& block) { return static_cast<uint32_t>(block.tag >> 32) & 0xFFFFFFu; }

std::vector<BlendReject> g_rejects;

// The riding check's objects: each one's first blended slot, as (object, motion).
std::vector<std::pair<uint32_t, uint32_t>> g_carriedRefs;
std::vector<CarriedSample> g_carriedSamples;

// --latency timing.
BlendTimes g_times;
uint64_t g_writtenBlocks = 0;
int64_t nowNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}
struct Timer {
  double& total;
  double& max;
  uint64_t& count;
  int64_t start = nowNs();
  ~Timer() {
    const double us = static_cast<double>(nowNs() - start) / 1e3;
    total += us;
    max = std::max(max, us);
    ++count;
  }
};

void reject(ObjectState& object, Reject why, const AuroraDrawBlock& block, double move = 0.0, double turn = 0.0) {
  if (object.reject == 0) {
    object.reject = why;
    object.kind = static_cast<uint8_t>(block.tag >> 56);
    object.tag = block.tag;
    object.move = static_cast<float>(move);
    object.turn = static_cast<float>(turn);
  }
}

double norm3(const double v[3]);

// A move blended number by number (Lerp): 0, kStill, or why not.
uint8_t planLerp(Motion& m, const double from[3][4], const float (*to)[4], double maxMove, double maxTurn, bool zooms) {
  Lerp lerp;
  double most = 0.0, column[4]{};
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 4; ++c) {
      if (!std::isfinite(from[r][c]) || !std::isfinite(to[r][c])) {
        return kShape;
      }
      const double d = to[r][c] - from[r][c];
      column[c] += d * d;
      most = std::max(most, std::fabs(d));
      lerp.from[r][c] = static_cast<float>(from[r][c]);
      lerp.to[r][c] = to[r][c];
    }
    m.from.t[r] = from[r][3];
    m.to.t[r] = to[r][3];
  }
  m.move = static_cast<float>(std::sqrt(column[3]));
  if (m.move > maxMove) {
    return kMove;
  }
  // An axis of length 1 that turned by an angle moved by twice the sine of its half.
  const double chord = std::sqrt(std::max({column[0], column[1], column[2]}));
  if (chord > 2.0 * std::sin(maxTurn * M_PI / 360.0)) {
    m.turnDegrees = static_cast<float>(std::asin(std::min(chord / 2.0, 1.0)) * 360.0 / M_PI);
    return kTurn;
  }
  if (most < 1e-4 && !zooms) {
    return kStill;
  }
  m.lerp = static_cast<int32_t>(g_lerps.size());
  g_lerps.push_back(lerp);
  return 0;
}

// The stretch of the weapon's view in a frame: the lengths of the rows of a matrix that is a rotation but for it.
void findWeaponView(const AuroraBlockFrame* frame, double out[3]) {
  out[0] = out[1] = out[2] = 0.0;
  for (uint32_t i = 0; i < frame->count; ++i) {
    const AuroraDrawBlock& block = frame->blocks[i];
    if (!(block.flags & AURORA_BLOCK_VIEW_LOCKED) || !blendable(block)) {
      continue;
    }
    for (int slot = 0; slot < 10; ++slot) {
      if (!(block.posLoaded & (1u << slot))) {
        continue;
      }
      const float (*m)[4] = frame->uniforms[block.uniforms].pos[slot];
      const auto dot = [&](int a, int b) {
        return static_cast<double>(m[a][0]) * m[b][0] + static_cast<double>(m[a][1]) * m[b][1] +
               static_cast<double>(m[a][2]) * m[b][2];
      };
      const double x = std::sqrt(dot(0, 0)), y = std::sqrt(dot(1, 1)), z = std::sqrt(dot(2, 2));
      if (std::fabs(x - 1.0) < 1e-3 && std::fabs(y - 1.0) < 1e-3 && z > 0.1 && std::fabs(dot(0, 1)) < 1e-3 &&
          std::fabs(dot(0, 2)) < 1e-3 * z && std::fabs(dot(1, 2)) < 1e-3 * z) {
        out[0] = x;
        out[1] = y;
        out[2] = z;
        return;
      }
    }
  }
}

// A move of the weapon (Swing); false if it isn't one, for planLerp.
bool planSwing(Motion& m, const double from[3][4], const double to[3][4], const float (*normal)[4], bool zooms) {
  if (g_weaponView[2] == 0.0 || g_weaponViewBefore[2] == 0.0) {
    return false;
  }
  Swing swing;
  double a[3][3], b[3][3], ta[3], tb[3], most = 0.0;
  for (int r = 0; r < 3; ++r) {
    swing.viewFrom[r] = g_weaponViewBefore[r];
    swing.viewTo[r] = g_weaponView[r];
    for (int c = 0; c < 3; ++c) {
      a[r][c] = from[r][c] / swing.viewFrom[r];
      b[r][c] = to[r][c] / swing.viewTo[r];
      most = std::max(most, std::fabs(to[r][c] - from[r][c]));
    }
    ta[r] = from[r][3] / swing.viewFrom[r];
    tb[r] = to[r][3] / swing.viewTo[r];
    m.from.t[r] = from[r][3];
    m.to.t[r] = to[r][3];
    most = std::max(most, std::fabs(to[r][3] - from[r][3]));
  }
  if (!blend::polar(a, m.from.q, swing.stretchFrom) || !blend::polar(b, m.to.q, swing.stretchTo)) {
    return false;
  }
  const double d[3] = {tb[0] - ta[0], tb[1] - ta[1], tb[2] - ta[2]};
  m.move = static_cast<float>(norm3(d));
  if (!(m.move <= kSwingMove)) {
    return false;
  }
  if (most < 1e-4 && !zooms) {
    m.status = kStill;
    return true;
  }
  swing.move = blend::prepareScrew(m.from.q, ta, m.to.q, tb);
  if (normal != nullptr) {
    double r[3][3];
    blend::rotationMatrix(m.to.q, r);
    for (int i = 0; i < 3; ++i) {
      for (int j = 0; j < 3; ++j) {
        swing.normal[i][j] = r[0][i] * normal[0][j] + r[1][i] * normal[1][j] + r[2][i] * normal[2][j];
      }
    }
  }
  m.status = 0;
  m.swing = static_cast<int32_t>(g_swings.size());
  g_swings.push_back(swing);
  return true;
}

void writeSwing(const Swing& swing, double alpha, bool normal, float (*pos)[4], float (*nrm)[4]) {
  blend::Quat q;
  double t[3], r[3][3];
  blend::screwAt(swing.move, alpha, q, t);
  blend::rotationMatrix(q, r);
  for (int i = 0; i < 3; ++i) {
    const double view = swing.viewFrom[i] + (swing.viewTo[i] - swing.viewFrom[i]) * alpha;
    for (int j = 0; j < 3; ++j) {
      double v = 0.0, n = 0.0;
      for (int k = 0; k < 3; ++k) {
        v += r[i][k] * (swing.stretchFrom[k][j] + (swing.stretchTo[k][j] - swing.stretchFrom[k][j]) * alpha);
        n += r[i][k] * (normal ? swing.normal[k][j] : 0.0);
      }
      pos[i][j] = static_cast<float>(v * view);
      if (normal) {
        nrm[i][j] = static_cast<float>(n);
      }
    }
    pos[i][3] = static_cast<float>(t[i] * view);
  }
}

// An object's pose in both frames, if it has one in each: its bones' moves go to g_bones.
PosePair planPose(uint32_t object, const double change[3][4]) {
  PosePair pair;
  if (g_skinNow == nullptr || g_skinBefore == nullptr) {
    return pair;
  }
  pair.pose = g_skinNow->findPose(object);
  pair.before = g_skinBefore->findPose(object);
  if (pair.pose < 0 || pair.before < 0 || g_skinNow->poses[pair.pose].count != g_skinBefore->poses[pair.before].count) {
    return {};
  }
  const SkinBone* now = &g_skinNow->bones[g_skinNow->poses[pair.pose].first];
  const SkinBone* before = &g_skinBefore->bones[g_skinBefore->poses[pair.before].first];
  pair.first = static_cast<uint32_t>(g_bones.size());
  pair.count = g_skinNow->poses[pair.pose].count;
  for (uint32_t i = 0; i < pair.count; ++i) {
    BoneMove bone;
    double from[3][4], to[3][4], jointBefore[3], jointNow[3];
    load(now[i].m, to);
    load(before[i].m, from);
    blend::multiply(change, from, from);
    for (int r = 0; r < 3; ++r) {
      jointNow[r] = now[i].joint[r];
      jointBefore[r] = before[i].joint[r];
    }
    transform(change, jointBefore, jointBefore);
    const int32_t parent = now[i].parent < 0 ? -1 : static_cast<int32_t>(pair.first) + now[i].parent;
    blend::prepareBone(bone, from, jointBefore, to, jointNow, parent, g_bones.data());
    if (i == 0) {
      const double d[3] = {jointNow[0] - jointBefore[0], jointNow[1] - jointBefore[1], jointNow[2] - jointBefore[2]};
      pair.move = static_cast<float>(norm3(d));
    }
    g_bones.push_back(bone);
  }
  return pair;
}

void writeBones(double alpha) {
  g_bonesNow.resize(g_bones.size());
  for (size_t i = 0; i < g_bones.size(); ++i) {
    const int32_t parent = g_bones[i].parent;
    blend::boneAt(g_bones[i], parent < 0 ? nullptr : &g_bonesNow[parent], alpha, g_bonesNow[i]);
  }
}

// A soldier's matrix in this frame: the bones it is made of.
void planSkin(Motion& m, const SkinSum& sum, const PosePair& pair, const float (*to)[4]) {
  SkinMove skin;
  double most = 0.0;
  for (int k = 0; k < 3; ++k) {
    skin.bone[k] = pair.first + sum.bone[k];
    skin.weight[k] = sum.weight[k];
  }
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 4; ++c) {
      double was = 0.0;
      for (int k = 0; k < 3; ++k) {
        was += skin.weight[k] != 0.0f ? skin.weight[k] * g_bones[skin.bone[k]].from[r][c] : 0.0;
      }
      most = std::max(most, std::fabs(was - to[r][c]));
      if (c == 3) {
        m.from.t[r] = was;
        m.to.t[r] = to[r][c];
      }
    }
  }
  m.move = pair.move;
  m.status = most < 1e-4 ? kStill : 0;
  if (m.status == 0) {
    m.skin = static_cast<int32_t>(g_skins.size());
    g_skins.push_back(skin);
  }
}

// Something in a soldier's hands or on him: the bone it keeps its place against. from: null if it wasn't there before.
bool planAttached(Motion& m, const PosePair& pair, const double (*from)[4], const float (*to)[4], const float (*normal)[4]) {
  Attached best{};
  double bestOff = 1e9;
  double now[3][4];
  load(to, now);
  for (uint32_t i = pair.first; i < pair.first + pair.count; ++i) {
    double inverse[3][4];
    Attached attached;
    attached.bone = i;
    invert(g_bones[i].to, inverse);
    blend::multiply(inverse, now, attached.to);
    double off = 0.0;
    if (from != nullptr) {
      invert(g_bones[i].from, inverse);
      blend::multiply(inverse, from, attached.from);
      for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 4; ++c) {
          off += std::fabs(attached.to[r][c] - attached.from[r][c]);
        }
      }
    } else {
      std::memcpy(attached.from, attached.to, sizeof(attached.from));
      // One that something else hangs on already, such as the rifle a flash comes from, before any other.
      off = 1e3;
      for (const Attached& other : g_attached) {
        if (other.bone == i) {
          off = 0.0;
        }
      }
    }
    double joint[3];
    transform(g_bones[i].to, g_bones[i].joint, joint);
    const double d[3] = {joint[0] - now[0][3], joint[1] - now[1][3], joint[2] - now[2][3]};
    off += 1e-3 * norm3(d);  // of bones that move alike, the nearest
    if (off < bestOff) {
      bestOff = off;
      best = attached;
    }
  }
  if (from != nullptr && bestOff > 0.2) {
    return false;  // changed hands
  }
  m.move = pair.move;
  m.status = 0;
  if (from != nullptr) {
    double most = 0.0;
    for (int r = 0; r < 3; ++r) {
      m.from.t[r] = from[r][3];
      m.to.t[r] = now[r][3];
      for (int c = 0; c < 4; ++c) {
        most = std::max(most, std::fabs(now[r][c] - from[r][c]));
      }
    }
    if (most < 1e-4) {
      m.status = kStill;
      return true;
    }
  }
  if (normal != nullptr) {
    double n[3][3];
    for (int r = 0; r < 3; ++r) {
      for (int c = 0; c < 3; ++c) {
        n[r][c] = normal[r][c];
      }
    }
    blend::normalBasis(now, n, m.basis);
  }
  m.attach = static_cast<int32_t>(g_attached.size());
  g_attached.push_back(best);
  return true;
}

void writeSkin(const SkinMove& skin, float (*pos)[4], float (*nrm)[4], bool normal) {
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 4; ++c) {
      double v = 0.0;
      for (int k = 0; k < 3; ++k) {
        if (skin.weight[k] != 0.0f) {
          v += skin.weight[k] * g_bonesNow[skin.bone[k]].m[r][c];
        }
      }
      pos[r][c] = static_cast<float>(v);
      if (normal && c < 3) {
        nrm[r][c] = static_cast<float>(v);  // the game gives the GPU the same for both
      }
    }
  }
}

void writeAttached(const Attached& attached, double alpha, const Motion& m, float (*pos)[4], float (*nrm)[4]) {
  double hang[3][4], bone[3][4], out[3][4];
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 4; ++c) {
      hang[r][c] = attached.from[r][c] + (attached.to[r][c] - attached.from[r][c]) * alpha;
    }
  }
  std::memcpy(bone, g_bonesNow[attached.bone].m, sizeof(bone));
  blend::multiply(bone, hang, out);
  double a[3][3], inverse[3][3];
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 4; ++c) {
      pos[r][c] = static_cast<float>(out[r][c]);
      if (c < 3) {
        a[r][c] = out[r][c];
      }
    }
  }
  if (m.normal && blend::inverseTranspose(a, inverse)) {
    for (int r = 0; r < 3; ++r) {
      for (int c = 0; c < 3; ++c) {
        nrm[r][c] = static_cast<float>(inverse[r][0] * m.basis[0][c] + inverse[r][1] * m.basis[1][c] +
                                       inverse[r][2] * m.basis[2][c]);
      }
    }
  }
}

void finishNormal(Motion& m, const MotionOwn& own) {
  if (!m.normal) {
    return;
  }
  double x1[3][4], n1[3][3];
  load(own.x1, x1);
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 3; ++c) {
      n1[r][c] = own.n1[r][c];
    }
  }
  blend::normalBasis(x1, n1, m.basis);
}

// A part too quick to blend, such as a propeller, goes with its object's steadiest part: before, it was where that
// part's move back takes it from where it is now. It steps against the rest, which is still smooth.
void carry(Motion& m, const MotionOwn& own, const Motion* steady) {
  double back[3][4] = {{1.0, 0.0, 0.0, 0.0}, {0.0, 1.0, 0.0, 0.0}, {0.0, 0.0, 1.0, 0.0}};
  blend::Quat turn;
  if (steady != nullptr) {
    const blend::Quat& to = steady->to.q;
    turn = blend::multiply(steady->from.q, {to.w, -to.x, -to.y, -to.z});
    double rotation[3][3];
    blend::rotationMatrix(turn, rotation);
    for (int r = 0; r < 3; ++r) {
      back[r][3] = steady->from.t[r];
      for (int c = 0; c < 3; ++c) {
        back[r][c] = rotation[r][c];
        back[r][3] -= rotation[r][c] * steady->to.t[c];
      }
    }
  }
  double now[3][4];
  load(own.x1, now);
  if (!blend::decompose(now, m.to)) {
    double was[3][4];
    blend::multiply(back, now, was);
    if (m.lerp < 0) {
      m.lerp = static_cast<int32_t>(g_lerps.size());
      g_lerps.emplace_back();
    }
    Lerp& lerp = g_lerps[m.lerp];
    for (int r = 0; r < 3; ++r) {
      for (int c = 0; c < 4; ++c) {
        lerp.from[r][c] = static_cast<float>(was[r][c]);
        lerp.to[r][c] = own.x1[r][c];
      }
      m.from.t[r] = was[r][3];
      m.to.t[r] = now[r][3];
    }
  } else {
    const double was[3] = {m.from.t[0], m.from.t[1], m.from.t[2]};
    const bool known = m.status == kTurn && m.lerp < 0;
    m.lerp = -1;
    m.from = m.to;
    blend::moveParts(back, turn, m.from);
    if (known && steady != nullptr && blend::halfAngleCos(steady->from.q, steady->to.q) < kTurningHalfCos) {
      // Its steadiest part turns as well, as in a winch: then the part's own middle says where it goes.
      std::copy_n(was, 3, m.from.t);
    }
    m.turn = blend::prepareSlerp(m.from.q, m.to.q);
    if (m.normal) {
      double normal[3][3];
      for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
          normal[r][c] = own.n1[r][c];
        }
      }
      blend::normalBasis(now, normal, m.basis);
    }
  }
  m.status = 0;
  m.carried = true;
}

double norm3(const double v[3]) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

}  // namespace

void initObjectBlend(bool verify) {
  g_on = true;
  g_verify = verify;
}

bool objectBlendOn() { return g_on; }

const BlendCounts& lastBlendCounts() { return g_counts; }
const std::vector<BlendReject>& lastBlendRejects() { return g_rejects; }

void planObjectBlend(const AuroraBlockFrame* frame, const AuroraBlockFrame* prev) {
  if (!g_on) {
    return;
  }
  const Timer timer{g_times.planUs, g_times.planMaxUs, g_times.plans};
  g_blocks.clear();
  g_slots.clear();
  g_used.clear();
  g_copies.clear();
  ++g_copiesId;
  g_counts = {};
  g_rejects.clear();
  g_carriedRefs.clear();
  g_carriedSamples.clear();
  g_planFrame = 0;
  FrameInfo info, before;
  if (!frameInfo(frame->user, info)) {
    return;
  }
  g_planFrame = info.frame;
  g_weaponFrom = info.weaponFrom;
  g_weaponTo = info.weaponTo;
  g_weaponZooms = g_weaponFrom > 0.0 && g_weaponTo > 0.0 && std::fabs(g_weaponFrom - g_weaponTo) > 1e-5;
  // Frames of two boots (an in-place restart between them) never blend: the new boot's numbers start again.
  if (prev == nullptr || !frameInfo(prev->user, before) || before.frame + 1 != info.frame ||
      !info.hasView || !before.hasView) {
    g_counts.cut = kBlendNoView;
    return;
  }
  if (!info.continuous) {
    g_counts.cut = kBlendCut;
    return;
  }
  if (!before.continuous) {
    g_counts.cut = kBlendAfterCut;
    return;
  }
  if (!(info.step > 0.0f && info.step <= kMaxBlendStep)) {
    g_counts.cut = kBlendSkipped;
    return;
  }
  double viewNow[3][4], viewBefore[3][4], change[3][4];
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 4; ++c) {
      viewNow[r][c] = info.view[r][c];
      viewBefore[r][c] = before.view[r][c];
    }
  }
  blend::eyeChange(viewNow, viewBefore, change);
  // The camera's step in N's eye space: N-1's eye origin is at D's translation.
  const double cameraStepEye[3] = {-change[0][3], -change[1][3], -change[2][3]};
  g_counts.cameraStep = norm3(cameraStepEye);

  // Each block's match: Aurora's, by tag and ordinal. An object some of whose blocks have none is matched as a whole
  // instead, its blocks in order with the frame before's, if it has as many of the same kinds: some objects draw
  // another mesh from one update to the next (double-buffered vertices, it seems: the mesh address alternates), which
  // changes their tags but not what their matrices mean.
  g_candidates.clear();
  g_objects.clear();
  g_objectIds.clear();
  g_now.clear();
  g_before.clear();
  for (uint32_t i = 0; i < frame->count; ++i) {
    if (blendable(frame->blocks[i])) {
      g_now.emplace_back(objectOf(frame->blocks[i]), i);
    }
  }
  for (uint32_t i = 0; i < prev->count; ++i) {
    if (blendable(prev->blocks[i])) {
      g_before.emplace_back(objectOf(prev->blocks[i]), i);
    }
  }
  std::sort(g_now.begin(), g_now.end());
  std::sort(g_before.begin(), g_before.end());
  g_matches.assign(frame->count, -1);
  g_blockObject.assign(frame->count, 0);
  const bool flying = g_lastMovesFrame + 1 == info.frame;
  size_t b0 = 0, lastMove = 0;
  for (size_t n0 = 0; n0 < g_now.size();) {
    const uint32_t object = g_now[n0].first;
    size_t n1 = n0;
    bool direct = true;
    for (; n1 < g_now.size() && g_now[n1].first == object; ++n1) {
      const AuroraDrawBlock& block = frame->blocks[g_now[n1].second];
      const AuroraDrawBlock* old = block.prev >= 0 ? &prev->blocks[block.prev] : nullptr;
      direct = direct && old != nullptr && blendable(*old) && old->tagCount == block.tagCount;
    }
    while (b0 < g_before.size() && g_before[b0].first < object) {
      ++b0;
    }
    size_t b1 = b0;
    while (b1 < g_before.size() && g_before[b1].first == object) {
      ++b1;
    }
    const uint32_t index = static_cast<uint32_t>(g_objects.size());
    ObjectState& state = g_objects.emplace_back();
    g_objectIds.push_back(object);
    if (flying) {
      while (lastMove < g_lastMoves.size() && g_lastMoves[lastMove].first < object) {
        ++lastMove;
      }
      if (lastMove < g_lastMoves.size() && g_lastMoves[lastMove].first == object) {
        state.limit = std::max(state.limit, g_lastMoves[lastMove].second * kFlightGain);
      }
    }
    for (size_t k = n0; k < n1; ++k) {
      g_blockObject[g_now[k].second] = index;
    }
    if (direct) {
      for (size_t k = n0; k < n1; ++k) {
        g_matches[g_now[k].second] = frame->blocks[g_now[k].second].prev;
      }
    } else {
      // The blocks with a match of their own, and the rest in order with those left of the frame before, if they are as
      // many of the same kinds. What is still without one, such as a muzzle flash, is new: it goes with the object.
      g_left.clear();
      for (size_t k = b0; k < b1; ++k) {
        g_left.push_back(g_before[k].second);
      }
      size_t matched = 0, missing = 0;
      for (size_t k = n0; k < n1; ++k) {
        const AuroraDrawBlock& block = frame->blocks[g_now[k].second];
        const AuroraDrawBlock* old = block.prev >= 0 ? &prev->blocks[block.prev] : nullptr;
        if (old != nullptr && blendable(*old) && old->tagCount == block.tagCount) {
          g_matches[g_now[k].second] = block.prev;
          std::erase(g_left, static_cast<uint32_t>(block.prev));
          ++matched;
        } else {
          ++missing;
        }
      }
      bool rest = missing == g_left.size();
      size_t left = 0;
      for (size_t k = n0; k < n1 && rest; ++k) {
        if (g_matches[g_now[k].second] < 0) {
          const AuroraDrawBlock& a = frame->blocks[g_now[k].second];
          const AuroraDrawBlock& b = prev->blocks[g_left[left++]];
          rest = (a.tag >> 56) == (b.tag >> 56) && a.flags == b.flags && a.posLoaded == b.posLoaded;
        }
      }
      left = 0;
      for (size_t k = n0; k < n1 && rest; ++k) {
        if (g_matches[g_now[k].second] < 0) {
          g_matches[g_now[k].second] = static_cast<int32_t>(g_left[left++]);
          ++matched;
        }
      }
      if (matched == 0) {
        reject(state, kNew, frame->blocks[g_now[n0].second]);
      }
      g_counts.rematched += rest;
    }
    n0 = n1;
    b0 = b1;
  }

  // Every candidate block, its slots' moves worked out; objects rejected as a whole.
  g_motions.clear();
  g_lerps.clear();
  g_swings.clear();
  g_skins.clear();
  g_attached.clear();
  g_bones.clear();
  g_poses.clear();
  g_skinNow = skinFrame(info.frame);
  g_skinBefore = skinFrame(before.frame);
  for (size_t o = 0; o < g_objects.size(); ++o) {
    const PosePair& pair = g_poses.emplace_back(planPose(g_objectIds[o], change));
    if (pair.pose >= 0) {
      ObjectState& state = g_objects[o];
      state.reject = 0;  // its bones tell where its parts were, whatever it draws
      state.most = pair.move;
      if (pair.move > std::max(kSoldierMove, state.limit > kWorldLimits.move ? state.limit : 0.0f)) {
        state.reject = kMove;
        state.kind = PC_DRAW_SKINNED;
        state.move = pair.move;
      }
    }
  }
  findWeaponView(frame, g_weaponView);
  findWeaponView(prev, g_weaponViewBefore);
  g_carries.clear();
  g_motionKeys.clear();
  g_motionOwn.clear();
  startTable(g_motionTable, g_lastMotions);
  std::swap(g_decomposed, g_decomposedBefore);
  g_decomposed.start(g_lastMotions + 64);
  // The camera's change as a rotation, for moving the frame before's decompositions into this frame's eye space.
  double changeRotation[3][3];
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 3; ++c) {
      changeRotation[r][c] = change[r][c];
    }
  }
  const blend::Quat changeTurn = blend::quatFromRotation(changeRotation);
  for (uint32_t i = 0; i < frame->count; ++i) {
    const AuroraDrawBlock& block = frame->blocks[i];
    if (!blendable(block)) {
      continue;
    }
    ++g_counts.candidates;
    const uint32_t object = g_blockObject[i];
    ObjectState& state = g_objects[object];
    if (state.reject != 0) {
      continue;
    }
    // A block without a match borrows its own matrices, and goes with the rest of its object.
    const bool fresh = g_matches[i] < 0;
    const AuroraDrawBlock& old = fresh ? block : prev->blocks[g_matches[i]];
    const AuroraBlockFrame* const oldFrame = fresh ? frame : prev;
    const bool locked = (block.flags & AURORA_BLOCK_VIEW_LOCKED) != 0;
    const bool skinned = (block.tag >> 56) == PC_DRAW_SKINNED;
    state.held |= locked;
    const unsigned slots = block.posLoaded & old.posLoaded;
    const AuroraBlockHashes& ownHashes = frame->hashes[block.uniforms];
    const AuroraBlockHashes& wasHashes = oldFrame->hashes[old.uniforms];
    const PosePair& pair = g_poses[object];
    const bool posed = pair.pose >= 0 && !locked;
    const uint32_t first = static_cast<uint32_t>(g_slots.size());
    BlockPlan plan{block.posOffset, first, 0};
    for (int slot = 0; slot < 10 && state.reject == 0; ++slot) {
      if (!(slots & (1u << slot))) {
        continue;
      }
      const bool normal = (block.nrmLoaded & (1u << slot)) != 0;
      MotionKey key{wasHashes.pos[slot], ownHashes.pos[slot], normal ? ownHashes.nrm[slot] : 0,
                    static_cast<uint32_t>((locked ? 1 : 0) | (normal ? 2 : 0) | (skinned ? 4 : 0) | (fresh ? 8 : 0))};
      const SkinSum* sum = nullptr;
      if (posed && skinned) {
        uint32_t pose = 0;
        sum = g_skinNow->find(block.tag, block.ordinal, slot, frame->uniforms[block.uniforms].pos[slot], pose);
        if (sum != nullptr && static_cast<int>(pose) == pair.pose) {
          key.x0 = object * 0x100000000ull;  // the same bones in the same object: the same move
          for (int k = 0; k < 3; ++k) {
            key.x0 = mix(key.x0 ^ std::bit_cast<uint32_t>(sum->weight[k]));
          }
          key.flags |= 16;
        } else {
          sum = nullptr;
        }
      } else if (posed) {
        key.x0 = mix(key.x0 + object);
        key.flags |= 32;
      }
      bool found;
      const uint32_t index = findMotion(key, found);
      if (!found) {
        // A new move: only now are its matrices read.
        g_motionKeys.push_back(key);
        const AuroraBlockUniforms& own = frame->uniforms[block.uniforms];
        const AuroraBlockUniforms& was = oldFrame->uniforms[old.uniforms];
        g_motionOwn.push_back({own.pos[slot], normal ? own.nrm[slot] : nullptr});
        Motion& m = g_motions.emplace_back();
        m.normal = normal;
        m.used = -1;
        m.lerp = -1;
        m.swing = -1;
        m.skin = -1;
        m.attach = -1;
        m.carried = false;
        m.move = m.turnDegrees = 0.0f;
        double hung[3][4];
        if (posed && !skinned && !fresh) {
          load(was.pos[slot], hung);
          blend::multiply(change, hung, hung);
        }
        if (sum != nullptr) {
          planSkin(m, *sum, pair, own.pos[slot]);
        } else if (posed && !skinned && planAttached(m, pair, fresh ? nullptr : hung, own.pos[slot], normal ? own.nrm[slot] : nullptr)) {
        } else if (fresh) {
          m.status = kNew;
        } else {
        // The matrix now, taken apart once a frame however many moves share it.
        const Decomposed* to = g_decomposed.find(key.x1);
        Decomposed fresh;
        if (to == nullptr) {
          double x1[3][4];
          load(own.pos[slot], x1);
          fresh.ok = blend::decompose(x1, fresh.parts);
          if (Decomposed* added = g_decomposed.add(key.x1); added != nullptr) {
            *added = fresh;
          }
          to = &fresh;
        }
        // The matrix before, as the plan before took it apart if it did, moved into this frame's eye space.
        const Decomposed* before = g_decomposedBefore.find(key.x0);
        bool fromOk;
        if (before != nullptr) {
          fromOk = before->ok;
          m.from = before->parts;
          if (!locked && fromOk) {
            blend::moveParts(change, changeTurn, m.from);
          }
        } else {
          double x0[3][4];
          load(was.pos[slot], x0);
          if (!locked) {
            blend::multiply(change, x0, x0);
          }
          fromOk = blend::decompose(x0, m.from);
        }
        m.to = to->parts;
        if (!fromOk || !to->ok) {
          double x0[3][4];
          load(was.pos[slot], x0);
          if (!locked) {
            blend::multiply(change, x0, x0);
          }
          double x1[3][4];
          load(own.pos[slot], x1);
          if (!locked || !planSwing(m, x0, x1, normal ? own.nrm[slot] : nullptr, g_weaponZooms)) {
            m.status = planLerp(m, x0, own.pos[slot], locked ? kWeaponLimits.move : kFlightMove,
                              locked    ? kWeaponLimits.turnDegrees
                              : skinned ? kSkinnedTurnDegrees
                                        : kWorldLimits.turnDegrees,
                              locked && g_weaponZooms);
            // A part the game hides by scaling it to nothing, such as a spare round, doesn't count.
            const auto size = [](const double x[3][4]) { return std::max({std::fabs(x[0][0]), std::fabs(x[1][0]), std::fabs(x[2][0])}); };
            g_counts.heldByNumber += locked && m.status != kStill && std::max(size(x0), size(x1)) > 1e-6;
          }
        } else {
          // As blend::stepBetween, but turns compared by the cosine of half the angle: no acos for most moves.
          const double d[3] = {m.to.t[0] - m.from.t[0], m.to.t[1] - m.from.t[1], m.to.t[2] - m.from.t[2]};
          const double move = norm3(d);
          const double turnCos = blend::halfAngleCos(m.from.q, m.to.q);
          const Thresholds& limits = locked ? kWeaponThresholds : skinned ? kSkinnedThresholds : kWorldThresholds;
          const bool flip = (m.from.s[0] < 0.0) != (m.to.s[0] < 0.0);
          m.move = static_cast<float>(move);
          m.status = flip                           ? kShape
                     : move > limits.move           ? kMove
                     : turnCos < limits.turnHalfCos ? kTurn
                                                    : 0;
          if (m.status == kTurn) {
            m.turnDegrees = static_cast<float>(blend::angleDegrees(m.from.q, m.to.q));
          }
          const bool still = !(locked && g_weaponZooms) && move < kStillMove && turnCos > kStillTurnHalfCos &&
                             std::fabs(m.from.s[0] - m.to.s[0]) < kStillScale &&
                             std::fabs(m.from.s[1] - m.to.s[1]) < kStillScale &&
                             std::fabs(m.from.s[2] - m.to.s[2]) < kStillScale;
          if (m.status == 0 && still) {
            m.status = kStill;
          }
          if (m.status == 0) {
            m.turn = blend::prepareSlerp(m.from.q, m.to.q);
            if (normal) {
              double x1[3][4], n1[3][3];
              load(own.pos[slot], x1);
              for (int r = 0; r < 3; ++r) {
                for (int c = 0; c < 3; ++c) {
                  n1[r][c] = own.nrm[slot][r][c];
                }
              }
              blend::normalBasis(x1, n1, m.basis);
            }
          }
        }
        }
      }
      const Motion& m = g_motions[index];
      if (m.skin >= 0 || m.attach >= 0) {
        ++state.good;
        g_slots.push_back({index, static_cast<uint8_t>(slot)});
        continue;
      }
      if (m.status == kNew) {
        g_carries.push_back({index, object, i, kNew});
        g_slots.push_back({index, static_cast<uint8_t>(slot)});
        continue;
      }
      if (m.status == kStill) {
        state.steady = kStillPart;
        ++state.good;
        continue;
      }
      if (m.status == kShape) {
        reject(state, kShape, block, m.move, m.turnDegrees);
        break;
      }
      if (m.status != 0 || (!locked && m.move > state.limit)) {
        g_carries.push_back({index, object, i, m.status != 0 ? m.status : static_cast<uint8_t>(kMove)});
        ++state.quick;
      } else {
        ++state.good;
        state.most = std::max(state.most, m.move);
        if (state.steady != kStillPart && m.lerp < 0 && m.swing < 0) {
          if (const double turned = blend::halfAngleCos(m.from.q, m.to.q); turned > state.steadyCos) {
            state.steady = static_cast<int32_t>(index);
            state.steadyCos = turned;
          }
        }
      }
      g_slots.push_back({index, static_cast<uint8_t>(slot)});
    }
    if (state.reject != 0 || g_slots.size() == first) {
      g_slots.resize(first);
      g_counts.still += state.reject == 0;
      continue;
    }
    state.moved = true;
    plan.slotCount = static_cast<uint32_t>(g_slots.size() - first);
    g_blocks.push_back(plan);
    g_candidates.push_back({i, object, locked});
  }

  // The quick parts go with the rest of their object, unless most of it was as quick: then it was put somewhere else.
  for (const Carry& c : g_carries) {
    ObjectState& state = g_objects[c.object];
    Motion& m = g_motions[c.motion];
    if (state.reject != 0 || m.carried) {
      continue;
    }
    if (g_poses[c.object].pose >= 0) {  // changed hands: there at once, with the hand
      const MotionOwn& own = g_motionOwn[c.motion];
      m.lerp = -1;
      planAttached(m, g_poses[c.object], nullptr, own.x1, own.n1);
      m.carried = true;
      continue;
    }
    if (state.reject == 0 && c.why == kTurn && state.good == 0 && m.lerp < 0 && m.move <= kSpinMove) {
      // All of it turned too far to tell which way, such as a grenade in the air: it still flies smoothly.
      m.from.q = m.to.q;
      std::copy_n(m.to.s, 3, m.from.s);
      m.turn = blend::prepareSlerp(m.from.q, m.to.q);
      finishNormal(m, g_motionOwn[c.motion]);
      m.status = 0;
      m.carried = true;
      ++g_counts.follow;
      continue;
    }
    if (state.steady == -1 || state.quick > state.good) {
      reject(state, static_cast<Reject>(c.why), frame->blocks[c.block], m.move, m.turnDegrees);
      state.most = std::max(state.most, m.move);
      continue;
    }
    const Motion steady = state.steady >= 0 ? g_motions[state.steady] : Motion{};
    carry(m, g_motionOwn[c.motion], state.steady >= 0 ? &steady : nullptr);
    ++g_counts.follow;
  }

  g_lastMoves.clear();
  g_lastMovesFrame = info.frame;
  for (size_t i = 0; i < g_objects.size(); ++i) {
    if (g_objects[i].most > kWorldLimits.move / kFlightGain) {
      g_lastMoves.emplace_back(g_objectIds[i], g_objects[i].most);
    }
  }

  // Drop the blocks of rejected objects; the rest's slots become copies of the moves they use.
  constexpr uint32_t kMatrix = sizeof(float[3][4]);
  constexpr uint32_t kNormals = offsetof(AuroraBlockUniforms, nrm);
  for (size_t b = 0; b < g_blocks.size(); ++b) {
    if (g_objects[g_candidates[b].object].reject != 0) {
      continue;
    }
    const BlockPlan& block = g_blocks[b];
    for (uint32_t i = block.firstSlot; i < block.firstSlot + block.slotCount; ++i) {
      Motion& m = g_motions[g_slots[i].motion];
      if (m.used < 0) {
        m.used = static_cast<int32_t>(g_used.size());
        g_used.push_back(g_slots[i].motion);
      }
    }
  }
  const uint32_t normals = static_cast<uint32_t>(g_used.size()) * kMatrix;
  const auto copy = [](uint32_t dst, uint32_t src) {
    if (!g_copies.empty()) {
      AuroraReplayCopy& last = g_copies.back();
      if (last.dst + last.size == dst && last.src + last.size == src) {
        last.size += kMatrix;
        return;
      }
    }
    g_copies.push_back({dst, src, kMatrix});
  };
  size_t kept = 0;
  for (size_t b = 0; b < g_blocks.size(); ++b) {
    const Candidate& candidate = g_candidates[b];
    ObjectState& state = g_objects[candidate.object];
    if (state.reject != 0) {
      continue;
    }
    const BlockPlan& block = g_blocks[b];
    for (uint32_t i = block.firstSlot; i < block.firstSlot + block.slotCount; ++i) {
      const SlotRef& ref = g_slots[i];
      const Motion& m = g_motions[ref.motion];
      copy(block.posOffset + ref.slot * kMatrix, static_cast<uint32_t>(m.used) * kMatrix);
    }
    for (uint32_t i = block.firstSlot; i < block.firstSlot + block.slotCount; ++i) {
      const SlotRef& ref = g_slots[i];
      const Motion& m = g_motions[ref.motion];
      if (m.normal) {
        copy(block.posOffset + kNormals + ref.slot * kMatrix, normals + static_cast<uint32_t>(m.used) * kMatrix);
      }
    }
    g_counts.slots += block.slotCount;
    // Riding: an object's jump on screen as a new game frame is first shown, by its first blended matrix. Its step in
    // the world is to.t - from.t; the camera's is cameraStepEye. Blended with the camera held, it jumps back by the
    // camera's step; unblended, by its own step less the camera's.
    if (!candidate.locked && !state.counted) {
      state.counted = true;
      const Motion& s = g_motions[g_slots[g_blocks[b].firstSlot].motion];
      const double distance = std::max(norm3(s.to.t), 0.1);
      const double own[3] = {s.to.t[0] - s.from.t[0], s.to.t[1] - s.from.t[1], s.to.t[2] - s.from.t[2]};
      const double relative[3] = {own[0] - cameraStepEye[0], own[1] - cameraStepEye[1], own[2] - cameraStepEye[2]};
      const double hold = 1000.0 * g_counts.cameraStep / distance;
      const double none = 1000.0 * norm3(relative) / distance;
      ++g_counts.moving;
      g_counts.judderHold += hold;
      g_counts.judderNone += none;
      if (g_counts.cameraStep > 1e-3 && norm3(relative) < 0.25 * g_counts.cameraStep) {
        ++g_counts.carried;
        g_carriedRefs.emplace_back(g_objectIds[candidate.object], g_slots[g_blocks[b].firstSlot].motion);
        g_counts.carriedHold += hold;
        g_counts.carriedNone += none;
      }
    }
    ++kept;
  }
  g_counts.blocks = static_cast<uint32_t>(kept);
  g_counts.copies = static_cast<uint32_t>(g_copies.size());
  for (size_t o = 0; o < g_objects.size(); ++o) {
    const ObjectState& state = g_objects[o];
    if (state.reject != 0) {
      g_rejects.push_back({state.tag, g_objectIds[o], state.reject, state.kind, state.move, state.turn, state.held});
    }
    switch (state.reject) {
    case kMove: ++g_counts.rejectMove; break;
    case kTurn: ++g_counts.rejectTurn; break;
    case kShape: ++g_counts.rejectShape; break;
    case kNew: ++g_counts.rejectNew; break;
    case kCount: ++g_counts.rejectCount; break;
    default: g_counts.objects += state.moved; break;
    }
  }
  if (g_counts.moving != 0) {
    g_counts.judderHold /= g_counts.moving;
    g_counts.judderNone /= g_counts.moving;
  }
  if (g_counts.carried != 0) {
    g_counts.carriedHold /= g_counts.carried;
    g_counts.carriedNone /= g_counts.carried;
  }
  g_lastMotions = g_motions.size();
  // The moves as the frame drew them, for alpha 1; the normals' padding column is the frame's in every redraw.
  const size_t floats = g_used.size() * kMatrixFloats;
  g_own.resize(2 * floats);
  g_blended.resize(2 * floats);
  for (size_t u = 0; u < g_used.size(); ++u) {
    const MotionOwn& own = g_motionOwn[g_used[u]];
    std::memcpy(&g_own[u * kMatrixFloats], own.x1, sizeof(float[3][4]));
    if (own.n1 != nullptr) {
      std::memcpy(&g_own[floats + u * kMatrixFloats], own.n1, sizeof(float[3][4]));
    }
  }
}

bool objectBlendPending(unsigned frame) {
  return g_on && frame == g_planFrame && (!g_copies.empty() || vertexBlendPending(frame));
}

const std::vector<CarriedSample>& carriedSamples() { return g_carriedSamples; }

namespace {

// --blend-test: that a written matrix lies between the two updates.
void check(const Motion& plan, const float (*m)[4], const float (*n)[4], double alpha) {
  double x[3][4];
  load(m, x);
  const double seg[3] = {plan.to.t[0] - plan.from.t[0], plan.to.t[1] - plan.from.t[1], plan.to.t[2] - plan.from.t[2]};
  const double rel[3] = {x[0][3] - plan.from.t[0], x[1][3] - plan.from.t[1], x[2][3] - plan.from.t[2]};
  const double length2 = seg[0] * seg[0] + seg[1] * seg[1] + seg[2] * seg[2];
  double along = 0.0;
  if (length2 > 0.0) {
    along = std::clamp((rel[0] * seg[0] + rel[1] * seg[1] + rel[2] * seg[2]) / length2, 0.0, 1.0);
    g_checks.maxOffAlpha = std::max(g_checks.maxOffAlpha, std::fabs(along - alpha) * std::sqrt(length2));
  }
  const double off[3] = {rel[0] - along * seg[0], rel[1] - along * seg[1], rel[2] - along * seg[2]};
  g_checks.maxOffSegment = std::max(g_checks.maxOffSegment, norm3(off));
  // The rotation: columns divided by the blended scale, R^T R = I.
  const Parts parts = blend::blendParts(plan.from, plan.to, alpha);
  double r[3][3];
  for (int row = 0; row < 3; ++row) {
    for (int c = 0; c < 3; ++c) {
      r[row][c] = x[row][c] / parts.s[c];
    }
  }
  for (int a = 0; a < 3; ++a) {
    for (int b = 0; b < 3; ++b) {
      const double dot = r[0][a] * r[0][b] + r[1][a] * r[1][b] + r[2][a] * r[2][b];
      g_checks.maxUnit = std::max(g_checks.maxUnit, std::fabs(dot - (a == b ? 1.0 : 0.0)));
    }
  }
  if (plan.normal) {
    // Against E^-T * N1 worked out the long way: E = Ab * A1^-1.
    double a1[3][3], ab[3][3], a1it[3][3], abit[3][3];
    double x1[3][4];
    blend::compose(plan.to, x1);
    for (int row = 0; row < 3; ++row) {
      for (int c = 0; c < 3; ++c) {
        a1[row][c] = x1[row][c];
        ab[row][c] = x[row][c];
      }
    }
    if (blend::inverseTranspose(a1, a1it) && blend::inverseTranspose(ab, abit)) {
      // N1 = A1^-T * (A1^T * N1); expected = Ab^-T * A1^T * N1 = Ab^-T * basis.
      double scale = 0.0, diff = 0.0;
      for (int row = 0; row < 3; ++row) {
        for (int c = 0; c < 3; ++c) {
          double e = 0.0;
          for (int k = 0; k < 3; ++k) {
            e += abit[row][k] * plan.basis[k][c];
          }
          scale = std::max(scale, std::fabs(e));
          diff = std::max(diff, std::fabs(e - n[row][c]));
        }
      }
      if (scale > 0.0) {
        g_checks.maxNormal = std::max(g_checks.maxNormal, diff / scale);
      }
    }
  }
  ++g_checks.slots;
}

}  // namespace

namespace {

// Every move the plan uses, at alpha, into g_blended.
void blendMotions(double alpha) {
  const size_t normals = g_used.size() * kMatrixFloats;
  const ZoomScale zoom =
      g_weaponZooms ? weaponZoomScale(g_weaponTo, g_weaponFrom + (g_weaponTo - g_weaponFrom) * alpha) : ZoomScale{};
  const auto zoomed = [&](size_t u) {  // the weapon's matrices end in its own view
    if (g_weaponZooms && (g_motionKeys[g_used[u]].flags & 1) != 0) {
      for (int c = 0; c < 4; ++c) {
        g_blended[u * kMatrixFloats + c] = static_cast<float>(g_blended[u * kMatrixFloats + c] * zoom.x);
        g_blended[u * kMatrixFloats + 4 + c] = static_cast<float>(g_blended[u * kMatrixFloats + 4 + c] * zoom.y);
      }
    }
  };
  writeBones(alpha);
  for (size_t u = 0; u < g_used.size(); ++u) {
    const Motion& m = g_motions[g_used[u]];
    if (m.skin >= 0 || m.attach >= 0) {
      std::copy_n(&g_own[normals + u * kMatrixFloats], kMatrixFloats, &g_blended[normals + u * kMatrixFloats]);
      float(*pos)[4] = reinterpret_cast<float(*)[4]>(&g_blended[u * kMatrixFloats]);
      float(*nrm)[4] = reinterpret_cast<float(*)[4]>(&g_blended[normals + u * kMatrixFloats]);
      if (m.skin >= 0) {
        writeSkin(g_skins[m.skin], pos, nrm, m.normal);
      } else {
        writeAttached(g_attached[m.attach], alpha, m, pos, nrm);
      }
      continue;
    }
    if (m.lerp >= 0) {
      const Lerp& lerp = g_lerps[m.lerp];
      for (uint32_t i = 0; i < kMatrixFloats; ++i) {
        const float a = lerp.from[i / 4][i % 4], b = lerp.to[i / 4][i % 4];
        g_blended[u * kMatrixFloats + i] = static_cast<float>(a + (b - a) * alpha);
      }
      std::copy_n(&g_own[normals + u * kMatrixFloats], kMatrixFloats, &g_blended[normals + u * kMatrixFloats]);
      zoomed(u);
      continue;
    }
    if (m.swing >= 0) {
      std::copy_n(&g_own[normals + u * kMatrixFloats], kMatrixFloats, &g_blended[normals + u * kMatrixFloats]);
      writeSwing(g_swings[m.swing], alpha, m.normal, reinterpret_cast<float(*)[4]>(&g_blended[u * kMatrixFloats]),
                 reinterpret_cast<float(*)[4]>(&g_blended[normals + u * kMatrixFloats]));
      zoomed(u);
      continue;
    }
    Parts parts;
    for (int i = 0; i < 3; ++i) {
      parts.t[i] = m.from.t[i] + (m.to.t[i] - m.from.t[i]) * alpha;
      parts.s[i] = m.from.s[i] + (m.to.s[i] - m.from.s[i]) * alpha;
    }
    parts.q = blend::slerpAt(m.turn, alpha);
    float(*pos)[4] = reinterpret_cast<float(*)[4]>(&g_blended[u * kMatrixFloats]);
    float(*nrm)[4] = reinterpret_cast<float(*)[4]>(&g_blended[normals + u * kMatrixFloats]);
    blend::composeWithNormal(parts, m.basis, pos, nrm);
    // The normal's padding column stays the frame's own.
    for (int r = 0; r < 3; ++r) {
      nrm[r][3] = g_own[normals + u * kMatrixFloats + r * 4 + 3];
    }
    if (g_verify) {
      check(m, pos, nrm, alpha);
    }
    zoomed(u);
  }
}

}  // namespace

uint32_t writeObjectBlend(unsigned frame, double alpha) {
  if (!objectBlendPending(frame)) {
    return 0;
  }
  alpha = std::clamp(alpha, 0.0, 1.0);
  const Timer timer{g_times.writeUs, g_times.writeMaxUs, g_times.writes};
  writeVertexBlend(frame, alpha);  // particles, tracers and faces
  g_writtenBlocks += g_counts.blocks;
  // At alpha 1 the frame's own floats, as they were: the picture is the game's.
  const bool own = alpha >= 1.0;
  if (!own) {
    blendMotions(alpha);
  }
  const std::vector<float>& data = own ? g_own : g_blended;
  aurora_replay_copy(g_copies.data(), static_cast<uint32_t>(g_copies.size()), g_copiesId, data.data(),
                     static_cast<uint32_t>(data.size() * sizeof(float)));
  g_carriedSamples.resize(g_carriedRefs.size());
  for (size_t i = 0; i < g_carriedRefs.size(); ++i) {
    const auto [object, motion] = g_carriedRefs[i];
    const float* m = &data[static_cast<size_t>(g_motions[motion].used) * kMatrixFloats];
    g_carriedSamples[i] = {object, {m[3], m[7], m[11]}};
  }
  return g_counts.blocks;
}

BlendTimes takeBlendTimes() {
  BlendTimes t = g_times;
  if (t.plans != 0) {
    t.planUs /= static_cast<double>(t.plans);
  }
  if (t.writes != 0) {
    t.writeUs /= static_cast<double>(t.writes);
    t.blocksPerWrite = static_cast<double>(g_writtenBlocks) / static_cast<double>(t.writes);
  }
  g_times = {};
  g_writtenBlocks = 0;
  return t;
}

void printBlendChecks(std::FILE* out) {
  if (!g_verify) {
    return;
  }
  std::fprintf(out,
               "blend checks: %llu blended matrices; translation off the segment between updates by %.3g at most, "
               "along it off alpha by %.3g; rotation off orthonormal by %.3g; normal matrix off E^-T N by %.3g "
               "(relative)\n",
               static_cast<unsigned long long>(g_checks.slots), g_checks.maxOffSegment, g_checks.maxOffAlpha,
               g_checks.maxUnit, g_checks.maxNormal);
}

}  // namespace pc
