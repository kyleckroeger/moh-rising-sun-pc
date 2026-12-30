#include "game_keys.hpp"

#include <SDL3/SDL_timer.h>
#include <dolphin/dvd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace pc {
namespace {

constexpr const char* kArchive = "DATA/SHELL/shell.viv";
constexpr const char* kPicture = "Keyboard_OFF.gsh";
constexpr uint32_t kDirectoryBytes = 64 * 1024;  // the archive's list of files lies within this

uint32_t be(const uint8_t* p, int bytes) {
  uint32_t v = 0;
  for (int i = 0; i < bytes; ++i) {
    v = v << 8 | p[i];
  }
  return v;
}

bool readAt(DVDFileInfo* file, std::vector<uint8_t>* out, uint32_t offset, uint32_t size) {
  // The disc reads whole 32-byte blocks from 4-byte aligned offsets, as the GameCube's did.
  const uint32_t start = offset & ~3u;
  const uint32_t length = (offset - start + size + 31) & ~31u;
  std::vector<uint8_t> buffer(length);
  const s32 read = DVDReadPrio(file, buffer.data(), static_cast<s32>(length), static_cast<s32>(start), 2);
  if (read < static_cast<s32>(offset - start + size)) {
    return false;
  }
  out->assign(buffer.begin() + (offset - start), buffer.begin() + (offset - start + size));
  return true;
}

// Where a file is in a C0FB archive (a .viv), from the archive's first bytes: a count, then each file's offset and size
// (3 bytes each) and name.
bool findInArchive(const std::vector<uint8_t>& head, const char* name, uint32_t* offset, uint32_t* size) {
  if (head.size() < 6 || head[0] != 0xc0 || head[1] != 0xfb) {
    return false;
  }
  size_t at = 6;
  for (uint32_t left = be(&head[4], 2); left > 0; --left) {
    const auto end = at + 6 < head.size() ? std::find(head.begin() + at + 6, head.end(), 0) : head.end();
    if (end == head.end()) {
      return false;
    }
    if (std::strcmp(reinterpret_cast<const char*>(&head[at + 6]), name) == 0) {
      *offset = be(&head[at], 3);
      *size = be(&head[at + 3], 3);
      return true;
    }
    at = static_cast<size_t>(end - head.begin()) + 1;
  }
  return false;
}

const char* load(keycaps::GameKeyArt* art) {
  DVDFileInfo file{};
  if (!DVDOpen(kArchive, &file)) {
    return "shell.viv isn't on the disc";
  }
  std::vector<uint8_t> head, picture;
  uint32_t offset = 0, size = 0;
  const bool ok = readAt(&file, &head, 0, std::min<uint32_t>(file.length, kDirectoryBytes)) &&
                  findInArchive(head, kPicture, &offset, &size) && readAt(&file, &picture, offset, size);
  DVDClose(&file);
  if (!ok) {
    return "the keyboard's picture couldn't be read from shell.viv";
  }
  keycaps::Image keyboard;
  if (!decodeShellPicture(picture.data(), picture.size(), &keyboard)) {
    return "the keyboard isn't a picture the port reads";
  }
  return cutGameKey(keyboard, art) ? nullptr : "the keyboard's picture isn't the one the port knows";
}

}  // namespace

bool decodeShellPicture(const uint8_t* file, size_t size, keycaps::Image* out) {
  constexpr size_t kRecord = 0x30, kPixels = 0x40;
  if (size < kPixels || std::memcmp(file, "SHPG", 4) != 0 || file[kRecord] != 0x19) {
    return false;
  }
  const size_t palette = kRecord + be(file + kRecord + 1, 3);
  const int width = static_cast<int>(be(file + kRecord + 4, 2)), height = static_cast<int>(be(file + kRecord + 6, 2));
  const size_t across = static_cast<size_t>(width + 7) / 8, down = static_cast<size_t>(height + 3) / 4;
  if (width <= 0 || height <= 0 || palette < kPixels + across * down * 32 || palette + 16 > size) {
    return false;
  }
  // The palette: RGB5A3, 5 bits a channel, or 4 with 3 of opacity.
  uint8_t colors[256][4]{};
  const size_t count = std::min<size_t>(256, (size - palette - 16) / 2);
  for (size_t i = 0; i < count; ++i) {
    const uint32_t c = be(file + palette + 16 + i * 2, 2);
    for (int k = 0; k < 3; ++k) {
      const uint32_t v = c & 0x8000 ? c >> (10 - 5 * k) & 31 : c >> (8 - 4 * k) & 15;
      colors[i][k] = static_cast<uint8_t>(c & 0x8000 ? v << 3 | v >> 2 : v * 17);
    }
    const uint32_t a = c >> 12 & 7;
    colors[i][3] = static_cast<uint8_t>(c & 0x8000 ? 255 : a << 5 | a << 2 | a >> 1);
  }
  out->width = width;
  out->height = height;
  out->rgba.assign(static_cast<size_t>(width) * height * 4, 0);
  const uint8_t* p = file + kPixels;
  for (size_t tile = 0; tile < across * down; ++tile) {
    for (int i = 0; i < 32; ++i, ++p) {
      const size_t x = tile % across * 8 + i % 8, y = tile / across * 4 + i / 8;
      if (x < static_cast<size_t>(width) && y < static_cast<size_t>(height)) {
        std::memcpy(&out->rgba[(y * width + x) * 4], colors[*p], 4);
      }
    }
  }
  return true;
}

bool cutGameKey(const keycaps::Image& keyboard, keycaps::GameKeyArt* art) {
  if (keyboard.width != 640 || keyboard.height != 394) {
    return false;
  }
  // The key as the picture has it, seen a little from the front: wider than high. And the full stop on it.
  constexpr float kX = 495.0f, kY = 261.5f, kHalfWidth = 19.6f, kHalfHeight = 18.1f;
  constexpr int kDotX0 = 491, kDotX1 = 502, kDotY0 = 266, kDotY1 = 276;
  constexpr int kSize = 96;
  constexpr float kFace = 0.84f;  // the face's radius, of the key's; the rest is the metal rim
  const auto lum = [](const uint8_t* p) { return (p[0] * 3 + p[1] * 6 + p[2]) / 10; };
  const auto at = [](keycaps::Image& image, int x, int y) {
    return &image.rgba[(static_cast<size_t>(y) * image.width + x) * 4];
  };
  keycaps::Image picture = keyboard;
  if (lum(at(picture, 495, 255)) < 200 || lum(at(picture, 496, 271)) > 160) {
    return false;  // a gold face, a brown dot
  }
  for (int y = kDotY0; y <= kDotY1; ++y) {  // the gold on its left runs into the gold on its right
    const uint8_t *left = at(picture, kDotX0 - 1, y), *right = at(picture, kDotX1 + 1, y);
    for (int x = kDotX0; x <= kDotX1; ++x) {
      const float t = static_cast<float>(x - kDotX0 + 1) / static_cast<float>(kDotX1 - kDotX0 + 2);
      for (int k = 0; k < 3; ++k) {
        at(picture, x, y)[k] = static_cast<uint8_t>(std::lround(left[k] + (right[k] - left[k]) * t));
      }
    }
  }
  art->key.width = art->key.height = kSize;
  art->key.rgba.assign(kSize * kSize * 4, 0);
  art->lit = art->key;
  for (int y = 0; y < kSize; ++y) {
    for (int x = 0; x < kSize; ++x) {
      const float dx = (x + 0.5f) / kSize * 2 - 1, dy = (y + 0.5f) / kSize * 2 - 1;
      const float r = std::hypot(dx, dy);
      float color[4];
      keycaps::sample(picture, kX + dx * kHalfWidth, kY + dy * kHalfHeight, color);
      uint8_t* key = at(art->key, x, y);
      for (int k = 0; k < 3; ++k) {
        key[k] = static_cast<uint8_t>(std::lround(color[k] * 255));
      }
      key[3] = static_cast<uint8_t>(std::lround(std::clamp((1 - r) * kSize * 0.5f + 0.5f, 0.0f, 1.0f) * 255));
      // The other key: a dark brown face, as the keyboard's SEND and backspace have, shaded as the gold one is.
      uint8_t* dark = at(art->lit, x, y);
      const float shade = std::clamp((lum(key) - 170) / 80.0f, 0.0f, 1.0f);
      const float face = std::clamp((kFace - r) * kSize * 0.5f + 0.5f, 0.0f, 1.0f);
      constexpr float kDeep[3] = {50, 41, 34}, kPale[3] = {104, 84, 66};
      for (int k = 0; k < 3; ++k) {
        const float brown = kDeep[k] + (kPale[k] - kDeep[k]) * shade;
        dark[k] = static_cast<uint8_t>(std::lround(key[k] + (brown - key[k]) * face));
      }
      dark[3] = key[3];
    }
  }
  art->face = kFace * 0.5f;
  constexpr uint8_t kInk[3] = {104, 62, 42}, kGold[3] = {250, 222, 140};  // the letters' brown; SEND's gold
  std::copy_n(kInk, 3, art->label);
  std::copy_n(kGold, 3, art->litLabel);
  return true;
}

bool loadGameKeys() {
  const uint64_t start = SDL_GetTicksNS();
  keycaps::GameKeyArt art;
  if (const char* problem = load(&art)) {
    std::fprintf(stderr, "prompts: the game's keys aren't used (%s); the port's keycaps show instead\n", problem);
    return false;
  }
  keycaps::setGameKeyArt(art);
  keycaps::setStyle(keycaps::Style::GameKey);
  std::fprintf(stderr, "prompts: the game's keys, cut from the disc in %.1f ms\n",
               static_cast<double>(SDL_GetTicksNS() - start) / 1e6);
  return true;
}

}  // namespace pc
