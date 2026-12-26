#include "original_data.hpp"

#include <dolphin/dvd.h>
#include <pc/game_types.h>

#include <cstdio>
#include <cstring>
#include <vector>

namespace pc {
namespace {

constexpr char kExecutable[] = "/MOH3RDVD.ELF";

// The parts of a big-endian ELF file's headers that say where its memory comes from.
constexpr size_t kProgramHeaders = 0x1c, kProgramHeaderSize = 0x2a, kProgramHeaderCount = 0x2c;
constexpr size_t kSegmentOffset = 4, kSegmentAddress = 8, kSegmentFileSize = 16;

bool readDiscFile(const char* path, std::vector<unsigned char>& bytes) {
  DVDFileInfo file;
  if (!DVDOpen(path, &file)) {
    return false;
  }
  const u32 size = file.length;
  bytes.resize((size + 31) & ~31u);
  const s32 got = DVDReadPrio(&file, bytes.data(), static_cast<s32>(bytes.size()), 0, 2);
  DVDClose(&file);
  if (got < static_cast<s32>(size)) {
    return false;
  }
  bytes.resize(size);
  return true;
}

// Where the file has `size` bytes of memory at `address`, or null.
const unsigned char* find(const std::vector<unsigned char>& elf, u32 address, u32 size) {
  const u32 headers = readBE<u32>(&elf[kProgramHeaders]);
  const u16 step = readBE<u16>(&elf[kProgramHeaderSize]);
  const u16 count = readBE<u16>(&elf[kProgramHeaderCount]);
  if (headers + static_cast<size_t>(step) * count > elf.size()) {
    return nullptr;
  }
  for (u16 i = 0; i < count; ++i) {
    const unsigned char* segment = &elf[headers + static_cast<size_t>(step) * i];
    const u32 start = readBE<u32>(segment + kSegmentAddress);
    const u32 length = readBE<u32>(segment + kSegmentFileSize);
    const size_t at = static_cast<size_t>(readBE<u32>(segment + kSegmentOffset)) + (address - start);
    if (address >= start && address - start <= length && size <= length - (address - start) && at + size <= elf.size()) {
      return &elf[at];
    }
  }
  return nullptr;
}

}  // namespace

bool loadOriginalData() {
  std::vector<unsigned char> elf;
  if (!readDiscFile(kExecutable, elf) || elf.size() < 0x34 || std::memcmp(elf.data(), "\x7f" "ELF", 4) != 0) {
    std::fprintf(stderr, "can't read %s from the disc\n", kExecutable + 1);
    return false;
  }
  for (const OriginalData& data : originalData) {
    const unsigned char* from = find(elf, data.address, data.size);
    if (from == nullptr) {
      std::fprintf(stderr, "%s isn't in the disc's %s\n", data.name, kExecutable + 1);
      return false;
    }
    std::memcpy(data.destination, from, data.size);
  }
  return true;
}

}  // namespace pc
