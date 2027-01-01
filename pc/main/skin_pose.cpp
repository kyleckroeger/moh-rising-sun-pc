#include "skin_pose.hpp"

#include <pc/draw_tag.h>

#include <algorithm>
#include <cstring>
#include <deque>
#include <mutex>

extern "C" void (*pcSkinHook)(const void* records, u32 count, const f32 (*palette)[4][4], const f32 (*view)[4],
                              const f32 (*made)[3][4]);

namespace pc {
namespace {

// Game thread.
std::shared_ptr<SkinFrame> g_now;
uint64_t g_tag = 0;
std::vector<int> g_parents;
std::vector<float> g_joints;
int g_pose = -1;  // of the draws since pcSkinBones

std::mutex g_lock;
std::deque<std::shared_ptr<const SkinFrame>> g_done;
constexpr size_t kKept = 8;  // more than the frames on their way to the GPU

int poseNow(const f32 (*palette)[4][4], const f32 (*view)[4]) {
  const uint32_t object = static_cast<uint32_t>(g_tag >> 32) & 0xFFFFFFu;
  const int had = g_now->findPose(object);
  if (had >= 0) {
    return g_now->poses[had].count == g_parents.size() ? had : -1;  // its head, or its see-through part
  }
  const uint32_t first = static_cast<uint32_t>(g_now->bones.size()), count = static_cast<uint32_t>(g_parents.size());
  for (uint32_t i = 0; i < count; ++i) {
    SkinBone& bone = g_now->bones.emplace_back();
    bone.parent = g_parents[i] < static_cast<int>(i) ? g_parents[i] : -1;
    for (int row = 0; row < 3; ++row) {
      for (int column = 0; column < 4; ++column) {
        double sum = 0.0;
        for (int k = 0; k < 4; ++k) {
          sum += static_cast<double>(palette[i][k][column]) * view[k][row];
        }
        bone.m[row][column] = static_cast<float>(sum);
      }
      const float* joint = &g_joints[3 * i];
      bone.joint[row] = static_cast<float>(static_cast<double>(joint[0]) * view[0][row] +
                                           static_cast<double>(joint[1]) * view[1][row] +
                                           static_cast<double>(joint[2]) * view[2][row] + view[3][row]);
    }
  }
  g_now->poses.push_back({object, first, count});
  return static_cast<int>(g_now->poses.size()) - 1;
}

void skinned(const void* records, u32 count, const f32 (*palette)[4][4], const f32 (*view)[4], const f32 (*made)[3][4]) {
  if (g_tag == 0 || g_parents.empty() || count == 0 || count > 10) {
    return;
  }
  if (g_now == nullptr) {
    g_now = std::make_shared<SkinFrame>();
  }
  if (g_pose < 0) {
    g_pose = poseNow(palette, view);
  }
  if (g_pose < 0) {
    return;
  }
  const uint32_t first = static_cast<uint32_t>(g_now->sums.size());
  const auto* record = static_cast<const uint8_t*>(records);
  for (u32 i = 0; i < count; ++i, record += 16) {
    SkinSum& sum = g_now->sums.emplace_back();
    std::memcpy(sum.m, made[i], sizeof(sum.m));
    std::memcpy(sum.weight, record, sizeof(sum.weight));
    sum.slot = static_cast<uint8_t>(i);
    const bool one = sum.weight[1] == 0.0f;
    for (int k = 0; k < 3; ++k) {
      uint32_t word;
      std::memcpy(&word, &sum.weight[k], sizeof(word));
      sum.bone[k] = static_cast<uint8_t>(word);
      if (one) {
        sum.weight[k] = k == 0 ? 1.0f : 0.0f;
      }
      if (sum.bone[k] >= g_parents.size()) {
        sum.bone[k] = 0;
        sum.weight[k] = 0.0f;
      }
    }
  }
  g_now->calls.push_back({g_tag, static_cast<uint32_t>(g_pose), first, count});
}

}  // namespace

int SkinFrame::findPose(uint32_t object) const {
  for (size_t i = 0; i < poses.size(); ++i) {
    if (poses[i].object == object) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

const SkinSum* SkinFrame::find(uint64_t tag, uint32_t nth, int slot, const float (*m)[4], uint32_t& pose) const {
  const auto of = [](const SkinCall& a, uint64_t b) { return a.tag < b; };
  const auto from = std::lower_bound(calls.begin(), calls.end(), tag, of);
  size_t count = 0;
  while (from + count != calls.end() && from[count].tag == tag) {
    ++count;
  }
  // The matrix is from this block's own upload, or is left from one before it.
  for (size_t i = 0; i < count; ++i) {
    const size_t start = std::min<size_t>(nth, count - 1);
    const SkinCall& call = from[(start + count - i) % count];
    if (static_cast<uint32_t>(slot) < call.count) {
      const SkinSum& sum = sums[call.first + slot];
      if (std::memcmp(sum.m, m, sizeof(sum.m)) == 0) {
        pose = call.pose;
        return &sum;
      }
    }
  }
  return nullptr;
}

void initSkinPoses() { pcSkinHook = skinned; }

void rebootSkinPoses() {
  g_now.reset();
  g_tag = 0;
  g_parents.clear();
  g_pose = -1;
}

void skinPoseTag(uint64_t tag) { g_tag = (tag >> 56) == PC_DRAW_SKINNED ? tag : 0; }

void finishSkinFrame(unsigned frame) {
  if (pcSkinHook == nullptr) {
    return;
  }
  if (g_now == nullptr) {
    g_now = std::make_shared<SkinFrame>();
  }
  g_now->frame = frame;
  std::stable_sort(g_now->calls.begin(), g_now->calls.end(),
                   [](const SkinCall& a, const SkinCall& b) { return a.tag < b.tag; });
  std::lock_guard lock{g_lock};
  g_done.push_back(std::move(g_now));
  g_now.reset();
  if (g_done.size() > kKept) {
    g_done.pop_front();
  }
}

std::shared_ptr<const SkinFrame> skinFrame(unsigned frame) {
  std::lock_guard lock{g_lock};
  for (const auto& done : g_done) {
    if (done->frame == frame) {
      return done;
    }
  }
  return nullptr;
}

}  // namespace pc

extern "C" void pcSkinBones(const int* parents, const f32* joints, int count) {
  pc::g_parents.assign(parents, parents + count);
  pc::g_joints.assign(joints, joints + 3 * count);
  pc::g_pose = -1;
}
