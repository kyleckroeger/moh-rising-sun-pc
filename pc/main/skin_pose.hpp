// The bones behind each skinned draw, for moving soldiers between updates (object_blend.cpp).
//
// The GPU only gets sums of bones' matrices, in which a joint can't be found again. So the skinning upload
// (pc/sdk/gx/skin.cpp) hands over what each matrix is made of, and the draw where the skeleton's joints are. Blending
// then turns each bone about its own joint, which stays where its parent has it, and sums them as the game did.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

namespace pc {

struct SkinPose {
  uint32_t object;            // the tag's object bits
  uint32_t first, count;      // its bones in SkinFrame.bones
};
struct SkinBone {
  float m[3][4];    // the model's rest pose to eye space
  float joint[3];   // in eye space
  int32_t parent;   // -1: none
};
// A matrix made for the GPU: up to three bones of its pose and their weights.
struct SkinSum {
  float m[3][4];
  float weight[3];
  uint8_t bone[3];
  uint8_t slot;  // the GPU's matrix slot
};
struct SkinCall {
  uint64_t tag;
  uint32_t pose;
  uint32_t first, count;  // in SkinFrame.sums
};
struct SkinFrame {
  unsigned frame = 0;
  std::vector<SkinPose> poses;
  std::vector<SkinBone> bones;
  std::vector<SkinSum> sums;
  std::vector<SkinCall> calls;  // in the order of the draws: a tag's are together

  // The pose of an object (the tag's object bits), or -1.
  int findPose(uint32_t object) const;
  // What the matrix m in `slot` of a tag's block is made of, or null. nth: the block's place among its tag's.
  const SkinSum* find(uint64_t tag, uint32_t nth, int slot, const float (*m)[4], uint32_t& pose) const;
};

void initSkinPoses();
void rebootSkinPoses();
// Game thread: whose draws follow (AuroraSetDrawTag's), and the frame they are all in.
void skinPoseTag(uint64_t tag);
void finishSkinFrame(unsigned frame);
// Render worker: a frame's, or null.
std::shared_ptr<const SkinFrame> skinFrame(unsigned frame);

}  // namespace pc
