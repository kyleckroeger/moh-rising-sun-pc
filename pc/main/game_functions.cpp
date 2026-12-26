// Functions of the game that no source file of the decomp gives the port's build: built like the game's own files.

#include "CAIStatus.h"
#include "CAIStatusInline.h"
#include "DebugMsg.h"
#include "ISceneNode.h"
#include "MathFun.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>

// Empty in the released game. MOH_DEBUG=1 in the environment prints the messages.
void DebugMsg(const char* format, ...) {
  static const bool enabled = std::getenv("MOH_DEBUG") != nullptr;
  if (!enabled) {
    return;
  }
  va_list args;
  va_start(args, format);
  std::vfprintf(stderr, format, args);
  va_end(args);
}

// Defined inline or as a template in headers that some of their callers don't include. The original's compiler left a
// copy in the files that had them; clang does so only where they are used.
template int MathFunClamp<int>(int, int, int);
template float MathFunClamp<float>(float, float, float);
__attribute__((used)) static void (CMatrix::*const getSlot)(unsigned int) = &CMatrix::GetSlot;
__attribute__((used)) static void (CAIStatus::*const setVarValue)(aistatus_var, int) = &CAIStatus::SetVarValue;

// The game's rand and srand (pc/game_prelude.h renames them): Newlib's (src/newlib/stdlib/rand.c in the decomp).
static unsigned int randNext = 1;
void srand(unsigned int seed) { randNext = seed; }
int rand() {
  randNext = randNext * 1103515245 + 12345;
  return static_cast<int>(randNext & 0x7fffffff);
}
