// EAGL's skinning upload: C++ for the decomp's eagl_skin_upload.s and eagl_skin_matrices.s.

#include <dolphin/gx.h>

#include <cstring>

namespace {
// A paired-single multiply-add rounds once. The product of two floats is exact in a double, so this is as close
// without needing FMA instructions.
inline f32 madd(f32 a, f32 b, f32 sum) { return static_cast<f32>(static_cast<f64>(a) * b + sum); }
}  // namespace

// Loads a position and a normal matrix for each 16-byte record, at the matrix indices 0, 3, 6...: the display list picks
// them. A record has three weights and an unused word. A weight's low byte is also its bone's number in the palette. A
// second weight of zero means the first bone alone, whatever its weight. The palette's 4x4 matrices have the translation
// in the last column; transform, the model-view matrix, has it in the last row. Everything is in host byte order.
// Told what each upload's matrices are made of (pc/main/skin_pose.cpp), if set.
extern "C" {
void (*pcSkinHook)(const void* records, u32 count, const f32 (*palette)[4][4], const f32 (*view)[4],
                   const f32 (*made)[3][4]) = nullptr;
}

extern "C" void SkinGeneratePosAndNormalMatrices(void* records, unsigned int count, void* palette, void* transform) {
  const auto* bones = static_cast<const f32(*)[4][4]>(palette);
  const auto* view = static_cast<const f32(*)[4]>(transform);
  const auto* record = static_cast<const u8*>(records);
  f32 made[10][3][4];
  for (u32 index = 0; index < count; ++index, record += 16) {
    f32 weight[3];
    u32 word[3];
    std::memcpy(weight, record, sizeof weight);
    std::memcpy(word, record, sizeof word);

    f32 bone[4][4];
    const auto& a = bones[word[0] & 0xff];
    if (weight[1] == 0.0f) {
      std::memcpy(bone, a, sizeof bone);
    } else {
      const auto& b = bones[word[1] & 0xff];
      const auto& c = bones[word[2] & 0xff];
      for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
          const f32 first = a[row][column] * weight[0];
          bone[row][column] = madd(c[row][column], weight[2], madd(b[row][column], weight[1], first));
        }
      }
    }

    f32 out[3][4];
    for (int row = 0; row < 3; ++row) {
      for (int column = 0; column < 4; ++column) {
        f32 sum = bone[0][column] * view[0][row];
        for (int i = 1; i < 4; ++i)
          sum = madd(bone[i][column], view[i][row], sum);
        out[row][column] = sum;
      }
    }
    GXLoadPosMtxImm(out, index * 3);
    GXLoadNrmMtxImm(out, index * 3);
    if (index < 10) {
      std::memcpy(made[index], out, sizeof(out));
    }
  }
  if (pcSkinHook != nullptr) {
    pcSkinHook(records, count, bones, view, made);
  }
}
