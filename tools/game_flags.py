"""How the port compiles the decomp's game code: one definition, used by
gen_sources.py (written into build/gen/decomp_sources.cmake for the build) and by
the checks (compile_check.py, proto_check.py, layout_check.py).

Flags, and why each is needed:

  -DTARGET_PC              Aurora's headers switch to their PC types (s32 = int, ...)
  -include game_prelude.h  routes some SDK calls to pc/sdk wrappers (never Aurora or pc/sdk)
  -fsigned-char            MWCC's plain char is signed; gen_sources.py fails if a game
                           file is ever built with -char unsigned
  -fno-strict-aliasing     decomp code reinterprets memory through other types freely
  -fdeclspec               __declspec in decomp headers (DwiHashMap.h); not -fms-extensions,
                           which would quietly allow pointer-to-int truncating casts
  -mno-ms-bitfields        GCC's bit-field packing, as the original's compiler has: mingw's default gives each
                           change of type a new unit, which makes the saved player profile too big
  -Werror=unknown-attributes
                           clang ignores the original's __attribute__((address(...))): writes to a hardware
                           register would compile and go nowhere
  -Wno-c++11-narrowing     constant tables that put values over 127 in char arrays
  -fwrapv, -fno-delete-null-pointer-checks, -fno-strict-return
                           the code was written for a 2001 compiler: it overflows signed ints,
                           tests `this` for null, and some functions whose result nobody
                           reads have no return statement. Clang would optimise on all three
  -fno-sized-deallocation, -fno-aligned-allocation
                           every new and delete must reach the game's own operators, which have
                           only the plain forms (renamed in game_prelude.h)
  -Wno-register            MWCC-era `register` locals, an error in C++17
  -mfma, -ffp-contract=off the Gekko's fused multiply-add (fmadds, fmsubs, fnmadds, fnmsubs) rounds once, as
                           x86's FMA3 does. MWCC fuses a*b+c with -fp_contract on, which most game files
                           have: gen_sources.py lists those files (DECOMP_FP_CONTRACT_SOURCES) and the build
                           compiles them with -ffp-contract=on (clang fuses within an expression, which gave
                           the original's results in parity runs); the rest don't fuse, there or here. Rounding twice instead is far from harmless:
                           collision and movement amplify the last bit, and the player walking down the
                           landing craft's ramp in 6_1 left a different path within 20 updates. FMA3 needs
                           a 2013 or later CPU (Intel Haswell, AMD Piledriver); main() checks for it

Rising Sun's own notes: SN ProDG (GCC 2.95) fuses products too, by other rules than CodeWarrior; which files and
expressions is still to be worked out from the original's code, so nothing is fused yet.

Language: C++, .c files included, but for the few the decomp builds as C (gen_sources.py, DECOMP_C_SOURCES).

Include order: the port's own headers first, then Aurora's SDK headers (they replace the decomp's
include/dolphin-sdk, which is GameCube layouts), then the game's. The game's sources and headers are the generated
copy in build/gen/game (tools/game_src.py), where `long` is 32 bits and the port's patches are applied. The C and C++
libraries are the host's: the game's STLport is replaced by libc++, under STLport's namespace name (_STL, in the
prelude) and with an ABI namespace of its own (pc/game_libcxx/__config_site), and the containers still allocate from the game's heap through its operator new.
"""
import os
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
# The Windows cross compiler (cmake/windows-x64.cmake), so the checks see what the build sees.
CXX = str(Path(os.environ.get("LLVM_MINGW", ROOT / "build/tools/llvm-mingw")) / "bin/x86_64-w64-mingw32-clang++")
GAME_SRC = ROOT / "build/gen/game"
PRELUDE = ROOT / "pc/sdk/include/pc/game_prelude.h"

COMMON = [
    "-DTARGET_PC",
    "-fsigned-char",
    "-fno-strict-aliasing",
    "-fwrapv",
    "-fno-delete-null-pointer-checks",
    "-fno-strict-return",
    "-fno-sized-deallocation",
    "-fno-aligned-allocation",
    "-fdeclspec",
    "-mno-ms-bitfields",
    "-Werror=unknown-attributes",
    "-Wno-c++11-narrowing",
    "-Wno-register",
    "-D_LIBCPP_ENABLE_CXX17_REMOVED_UNARY_BINARY_FUNCTION",
    "-mfma",
    "-ffp-contract=off",
]
CXX_STD = "-std=gnu++20"
CXX_ONLY = ("-fno-sized-deallocation", "-fno-aligned-allocation", "-Wno-c++11-narrowing", "-Wno-register")


def include_dirs(decomp, game_src=GAME_SRC):
    return [ROOT / "pc/game_libcxx", ROOT / "pc/sdk/include", ROOT / "extern/aurora/include", game_src / "include/game",
            game_src / "include/game-containers", game_src / "include", game_src / "src/lua",
            game_src / "src/endian", game_src / "src/bpd", game_src / "src/triggers", game_src / "src/flexprop"]


def compile_args(decomp, game_src=GAME_SRC, c=False):
    """Compiler arguments for a game file, without the compiler or the source."""
    args = ["-x", "c", "-std=gnu99"] if c else ["-x", "c++", CXX_STD]
    args += [f for f in COMMON if not (c and f in CXX_ONLY)] + ["-include", str(PRELUDE)]
    args += [f"-I{d}" for d in include_dirs(decomp, game_src)]
    return args


def cmake_block():
    """The flags as CMake variables, for build/gen/decomp_sources.cmake."""
    both = " ".join(f'"{f}"' for f in COMMON if f not in CXX_ONLY)
    cxx = " ".join(f'"{f}"' for f in (CXX_STD, *(f for f in COMMON if f in CXX_ONLY)))
    root = Path("${PROJECT_SOURCE_DIR}")
    dirs = "".join(f'  "{str(d).replace(str(ROOT), str(root))}"\n' for d in include_dirs(None))
    return (f"set(DECOMP_GAME_FLAGS {both})\n"
            f"set(DECOMP_GAME_CXX_FLAGS {cxx})  # all but DECOMP_C_SOURCES\n"
            f'set(DECOMP_GAME_C_FLAGS "-std=gnu99")\n'
            f'set(DECOMP_GAME_PRELUDE "${{PROJECT_SOURCE_DIR}}/pc/sdk/include/pc/game_prelude.h")\n'
            f"set(DECOMP_GAME_INCLUDES\n{dirs})\n")
