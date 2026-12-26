// Plays what AX mixes on the default sound device.
#pragma once

#include <string>

namespace pc {

// Before the game starts. play: use a sound device. dumpPath: also write a .wav, unless empty.
void initAudio(bool play, const std::string& dumpPath);

// How loud everything plays, 0 to 100: from now on, or from initAudio.
void setMasterVolume(int percent);

}  // namespace pc
