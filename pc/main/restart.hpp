// The game's hand-off between modules.
//
// On the GameCube the game ends a level by saving the shell's state in a block
// at 0x80003100, loading the next ELF from the disc over itself and jumping to
// it: the program starts from nothing and finds the block. Here the program
// starts again in the same process (inplace_restart.hpp) with the block where
// it is. With --restart-mode process, or where that can't be done, the block is
// kept in a file and the process starts itself again.
#pragma once

#include "options.hpp"

namespace pc {

// Reads the block the last run left, if this process was started by one.
void loadRestartState(const Options& options);

void setRestartArguments(int argc, char** argv, const char* userPath);

// A player's level end (not a test run): the process before keeps its window, with the last picture, over this
// one's until this one has shown its first frames, so the screen never shows the desktop or an empty window between
// the two. setRestartHandover takes --restart-handover's event at start; restartFramePresented, after each frame
// presented, tells the process before to close once there have been a few.
void setRestartHandover(unsigned long long event);
void restartFramePresented(void* window);

}  // namespace pc
