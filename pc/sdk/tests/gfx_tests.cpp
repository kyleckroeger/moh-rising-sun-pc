// Tests for loaded graphics data (pc/gx_data.h), with recording stand-ins for Aurora's GX.

#include <pc/gx_data.h>

#include <cstring>
#include <vector>

#include "test.hpp"

namespace {
struct Array {
  GXAttr attr;
  const void* data;
  u32 size;
  u8 stride;
  bool le;
};
std::vector<Array> g_arrays;
const void* g_list;
u32 g_listSize;
int g_destroyed;
f32 g_position[10][3][4], g_normal[10][3][4];
int g_loads;
}  // namespace

extern "C" {
void GXDestroyTexObj(GXTexObj*) { ++g_destroyed; }
void GXDestroyTlutObj(GXTlutObj*) {}
void GXSetArray(GXAttr attr, const void* data, u32 size, u8 stride, bool le) {
  g_arrays.push_back({attr, data, size, stride, le});
}
void GXLoadPosMtxImm(const void* m, u32 id) {
  std::memcpy(g_position[id / 3], m, 48);
  ++g_loads;
}
void GXLoadNrmMtxImm(const void* m, u32 id) { std::memcpy(g_normal[id / 3], m, 48); }
void GXCallDisplayList(const void* list, u32 size) {
  g_list = list;
  g_listSize = size;
}
}

TEST(gfx, mesh_list_sizes_come_from_its_indices) {
  alignas(32) u8 list[128] = {};
  // Three vertices, 16-bit indices: position, normal, colour, texcoord.
  const u8 indices[] = {0, 1, 0, 2, 0, 3, 1, 0, 1, 4, 0, 0, 0, 1, 0, 9, 0, 0, 0, 7, 0, 2, 0, 5};
  std::memcpy(list + 52, indices, sizeof indices);
  const unsigned size = pc::gxBuildMeshList(list, 0x98, 3, true);
  CHECK(size == 48 + 4 + 24);
  CHECK(list[48] == 0 && list[49] == 0x98 && list[50] == 0 && list[51] == 3);
  CHECK(std::memcmp(list + 52, indices, sizeof indices) == 0);

  int position, normal, color, texcoord;
  pc::gxCallMeshList(list, size, {&position, &normal, &color, &texcoord});
  CHECK(g_list == list + 48 && g_listSize == 28);
  CHECK(g_arrays.size() == 4);
  const Array expected[4] = {{GX_VA_POS, &position, 261 * 12, 12, false},
                             {GX_VA_NRM, &normal, 8 * 3, 3, false},
                             {GX_VA_CLR0, &color, 4 * 4, 4, false},
                             {GX_VA_TEX0, &texcoord, 257 * 8, 8, false}};
  for (int i = 0; i < 4; ++i) {
    CHECK(g_arrays[i].attr == expected[i].attr && g_arrays[i].data == expected[i].data);
    CHECK(g_arrays[i].size == expected[i].size && g_arrays[i].stride == expected[i].stride);
    CHECK(!g_arrays[i].le);
  }
}

TEST(gfx, mesh_list_with_8_bit_indices) {
  alignas(32) u8 list[64] = {};
  const u8 indices[] = {200, 1, 2, 3, 4, 5, 6, 255};
  std::memcpy(list + 52, indices, sizeof indices);
  CHECK(pc::gxBuildMeshList(list, 0x90, 2, false) == 60);
  pc::gxCallMeshList(list, 60, {});
  CHECK(g_arrays[0].size == 201 * 12 && g_arrays[1].size == 6 * 3);
  CHECK(g_arrays[2].size == 7 * 4 && g_arrays[3].size == 256 * 8);
}

TEST(gfx, objects_stay_where_they_are) {
  int owner, other;
  pc::GxTexture* texture = pc::gxNewTexture(&owner);
  texture->tex.dummy[0] = 1;
  CHECK(pc::gxNewTexture(&other) != texture);
  CHECK(g_destroyed == 0);
  CHECK(pc::gxNewTexture(&owner) == texture && g_destroyed == 1 && texture->tex.dummy[0] == 0);

  const unsigned handle = pc::gxNewObjects(&owner, 64);
  CHECK(handle != 0);
  char* memory = static_cast<char*>(pc::gxObjects(handle));
  memory[5] = 1;
  CHECK(pc::gxNewObjects(&other, 64) != handle);
  CHECK(pc::gxNewObjects(&owner, 32) == handle && pc::gxObjects(handle) == memory && memory[5] == 0);

  u8 words[8] = {0x3f, 0x80, 0, 0, 0xc0, 0, 0, 0};
  pc::wordsToHost(words, 2);
  float values[2];
  std::memcpy(values, words, 8);
  CHECK(values[0] == 1.0f && values[1] == -2.0f);
}

// A scene drawn on the side leaves the texture objects as they were, set up again in it or changed in place.
TEST(gfx, textures_are_put_back) {
  int owners[300];  // more than a block
  pc::GxTexture* textures[300];
  for (int i = 0; i < 300; ++i) {
    textures[i] = pc::gxNewTexture(&owners[i]);
    textures[i]->tex.dummy[0] = 100 + i;
    textures[i]->tlut.dummy[0] = 1000 + i;
  }
  g_destroyed = 0;
  pc::gxTexturesKeep();
  CHECK(pc::gxNewTexture(&owners[1]) == textures[1]);
  CHECK(g_destroyed == 0 && textures[1]->tex.dummy[0] == 0);  // Aurora keeps the one that comes back
  textures[1]->tex.dummy[0] = 7;
  pc::gxNewTexture(&owners[1])->tex.dummy[0] = 8;
  CHECK(g_destroyed == 1);
  textures[290]->tex.dummy[0] = 9;
  int added;
  pc::GxTexture* fresh = pc::gxNewTexture(&added);
  fresh->tex.dummy[0] = 10;
  pc::gxTexturesPutBack();
  CHECK(g_destroyed == 3);  // the second one of owners[1], and the new one
  for (int i = 0; i < 300; ++i) {
    CHECK(textures[i]->tex.dummy[0] == static_cast<u32>(100 + i) &&
          textures[i]->tlut.dummy[0] == static_cast<u32>(1000 + i));
  }
  CHECK(fresh->tex.dummy[0] == 0 && pc::gxNewTexture(&added) == fresh);
  CHECK(pc::gxNewTexture(&owners[1]) == textures[1] && g_destroyed == 5);  // as ever, outside such a scene
}

extern "C" void SkinGeneratePosAndNormalMatrices(void* records, unsigned int count, void* palette, void* transform);

// A point moved by the loaded matrix must be the weighted mean of the point moved by each bone, then by the view.
TEST(gfx, skin_matrices_blend_bones) {
  f32 bones[3][4][4] = {{{0, -1, 0, 5}, {1, 0, 0, 6}, {0, 0, 1, 7}, {0, 0, 0, 1}},
                        {{1, 0, 0, -2}, {0, 0, -1, 3}, {0, 1, 0, 4}, {0, 0, 0, 1}},
                        {{2, 0, 0, 1}, {0, 2, 0, 1}, {0, 0, 2, 1}, {0, 0, 0, 1}}};
  f32 view[4][4] = {{0, 0, 1, 0}, {0, 1, 0, 0}, {-1, 0, 0, 0}, {10, 20, 30, 1}};
  // A weight's low byte is its bone's number.
  const auto weigh = [](f32 weight, u32 bone) {
    u32 word;
    std::memcpy(&word, &weight, 4);
    word = (word & ~0xffu) | bone;
    std::memcpy(&weight, &word, 4);
    return weight;
  };
  f32 records[2][4] = {{weigh(0.5f, 2), weigh(0.25f, 0), weigh(0.25f, 1), 0}, {weigh(1.0f, 1), 0, 0, 0}};
  g_loads = 0;
  SkinGeneratePosAndNormalMatrices(records, 2, bones, view);
  CHECK(g_loads == 2);

  const f32 point[4] = {1.5f, -2.0f, 3.0f, 1};
  for (int record = 0; record < 2; ++record) {
    f64 moved[4] = {};
    const f64 weights[2][3] = {{0.25, 0.25, 0.5}, {0, 1, 0}};
    for (int bone = 0; bone < 3; ++bone)
      for (int row = 0; row < 4; ++row)
        for (int i = 0; i < 4; ++i)
          moved[row] += weights[record][bone] * bones[bone][row][i] * point[i];
    for (int row = 0; row < 3; ++row) {
      f64 expected = 0, got = 0;
      for (int i = 0; i < 4; ++i) {
        expected += moved[i] * view[i][row];
        got += static_cast<f64>(g_position[record][row][i]) * point[i];
      }
      CHECK(got - expected < 1e-3 && expected - got < 1e-3);
      CHECK(std::memcmp(g_position[record][row], g_normal[record][row], 12) == 0);
    }
  }
}
