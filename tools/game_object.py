#!/usr/bin/env python3
"""The compiler launcher for game code (pc/main/CMakeLists.txt): compiles, then moves what the compiler put in the
object's .bss and .data into sections of the port's own.

Game code's globals go to .gdata and .gbss (pc/game_prelude.h), but #pragma clang section doesn't reach the guard
variables of function-local statics, which the compiler leaves in .bss with the host's. A restart of the game inside
the process has to put those back too, as a new process has them, so they go to .pchostz (and anything in .data to
.pchost, with the PC_HOST_STATIC statics).

The game's static constructors go from .ctors, which Windows' start-up code runs before main(), to .gctor, which
pc/main/game_constructors.cpp runs when the SDK is ready.

llvm-objcopy can't rename COFF sections, so this renames them in the object's section table: the names are 8 bytes
there, and the new ones fit.

It also refuses an object that calls the C++ library's operator new or delete: the game's are pcGameNew and so on
(pc/game_prelude.h), and memory from one heap freed in the other damages it. The compiler falls back to the library's
name in one case: when the code takes the operator's address after <new> is included. A lambda that calls it is right.
"""

import os
import struct
import subprocess
import sys

RENAMES = {b".bss": b".pchostz", b".data": b".pchost", b".ctors": b".gctor$m"}


HOST_OPERATORS = {b"_Znwy", b"_Znay", b"_ZdlPv", b"_ZdaPv", b"_ZdlPvy", b"_ZdaPvy"}


def host_operators(data, at, count, size):
    """The C++ library's operators among the undefined names of a symbol table of count entries of size bytes."""
    strings = at + count * size
    found = set()
    i = 0
    while i < count:
        entry = at + i * size
        name = bytes(data[entry:entry + 8])
        if name[:4] == b"\0\0\0\0":
            start = strings + struct.unpack_from("<I", name, 4)[0]
            name = bytes(data[start:data.index(0, start)])
        else:
            name = name.rstrip(b"\0")
        section = struct.unpack_from("<i" if size == 20 else "<h", data, entry + 12)[0]
        if section == 0 and name in HOST_OPERATORS:
            found.add(name.decode())
        i += 1 + data[entry + size - 1]  # the auxiliary entries
    return sorted(found)


def finish_object(path):
    with open(path, "r+b") as f:
        data = bytearray(f.read())
        if len(data) >= 56 and struct.unpack_from("<HH", data, 0) == (0, 0xFFFF):  # /bigobj
            sections = struct.unpack_from("<I", data, 44)[0]
            table = 56
            symbols = struct.unpack_from("<II", data, 48) + (20,)
        else:
            sections = struct.unpack_from("<H", data, 2)[0]
            size_of_optional = struct.unpack_from("<H", data, 16)[0]
            table = 20 + size_of_optional
            symbols = struct.unpack_from("<II", data, 8) + (18,)
        host = host_operators(data, *symbols)
        changed = False
        for i in range(sections):
            at = table + 40 * i
            name = bytes(data[at:at + 8]).rstrip(b"\0")
            new = RENAMES.get(name)
            if new is not None:
                data[at:at + 8] = new.ljust(8, b"\0")
                changed = True
        if changed:
            f.seek(0)
            f.write(data)
    return host


def main():
    args = sys.argv[1:]
    result = subprocess.run(args).returncode
    if result != 0:
        return result
    for i, arg in enumerate(args):
        if arg == "-o" and i + 1 < len(args):
            out = args[i + 1]
            break
        if arg.startswith("-o") and len(arg) > 2:
            out = arg[2:]
            break
    else:
        return 0  # nothing written (a dependency scan, say)
    if out.endswith(".obj") or out.endswith(".o"):
        host = finish_object(out)
        if host:
            os.remove(out)
            print(f"{out}: error: game code uses the C++ library's {', '.join(host)}; see tools/game_object.py",
                  file=sys.stderr)
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
