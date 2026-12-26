#pragma once

// Artwork that the original keeps in its executable: EA's, so not in this
// repository. The arrays are zeros in the port's executable (game_data.cpp); loadOriginalData
// fills them from the MOH3RDVD.ELF on the player's own disc before the
// game's constructors run.

namespace pc {

struct OriginalData {
  const char* name;      // the original's symbol
  unsigned int address;  // where the original has it: all are in the ELF file's .data
  unsigned int size;     // in bytes, the same there and here; copied as they are, big-endian
  void* destination;
};

inline constexpr int kOriginalDataCount = 5;
extern const OriginalData originalData[kOriginalDataCount];

// Fills them from the open disc. False, with a message, if it can't.
bool loadOriginalData();

}  // namespace pc
