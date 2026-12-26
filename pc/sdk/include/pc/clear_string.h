// A string for the game's maps whose unused bytes are zero.
#pragma once

#include <string>

namespace pc {

// The host library's string keeps a short text in itself and leaves the bytes behind it as they were, which in the
// game's maps is whatever the stack held: other bytes every run. Nothing reads them, but game memory couldn't be
// compared between runs (pc/main/fingerprint.cpp).
inline std::string clearString(const char *text) {
    std::string s;  // an empty one is all zero
    s = text;
    return s;
}

} // namespace pc
