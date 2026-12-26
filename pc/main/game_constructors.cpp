// The game's static constructors.
//
// The GameCube's start-up code runs them right before main(), with the SDK usable: the first one that allocates makes
// the game's heap, which starts the OS, the disc, video and the controllers (src/memory/MallocInit.cpp). Windows would
// run them before the port's main(), when Aurora hasn't started. So tools/game_object.py moves the game objects' list
// of constructors from .ctors to .gctor, and main() runs that list when the SDK is ready.
//
// The linker puts the list in the order of the source files, which is the original's (tools/gen_sources.py), and
// libgcc walks it from its end (__do_global_ctors).

#include "game_constructors.hpp"

namespace {
using Constructor = void (*)();
}

// The linker sorts .gctor's parts by what follows the $: these two go around the game's .gctor$m. Not const, or they
// would go to a read-only section of the same name.
extern "C" {
__attribute__((section(".gctor$a"), used)) Constructor pcGameConstructorsBegin = nullptr;
__attribute__((section(".gctor$z"), used)) Constructor pcGameConstructorsEnd = nullptr;
}

namespace pc {

void runGameConstructors() {
  const Constructor* begin = &pcGameConstructorsBegin;
  const Constructor* c = &pcGameConstructorsEnd;
  __asm__("" : "+r"(begin), "+r"(c));  // to the compiler, two variables that no pointer leads between
  while (--c != begin) {
    if (*c != nullptr) {  // padding between two files' parts
      (*c)();
    }
  }
}

}  // namespace pc
