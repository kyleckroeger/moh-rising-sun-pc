// The wide pass (pc/sdk/include/pc/widescreen.h, wide_pass.cpp): complete sides on a wider screen.
#pragma once

#include <string>

namespace pc {

// enabled: whenever aspect = fill widens the view, draw the whole of it (needs game memory write-watched).
void initWidePass(bool enabled);
// How much more than the screen the pass draws on each side (1: none): frames between updates show it from a view that
// has turned since.
void setWideMargin(float margin);
// The same, from the settings overlay.
void setWidePass(bool enabled);
// The in-place restart (inplace_restart.hpp).
void rebootWidePass();
// What the pass did this frame (--wide-stats).
struct WidePassStats {
  int passes = 0;
  int pagesTaken = 0;     // pages of game memory copied into the shadow at the start
  int pagesRestored = 0;  // and put back at the end
  int violations = 0;     // OS calls that can't be rolled back (pcOSSandboxEnd)
  double takeUs = 0;      // taking game memory's state
  double drawUs = 0;      // the game code of the pass
  double drainUs = 0;     // waiting for Aurora to finish it
  double restoreUs = 0;   // putting game memory back
  double totalUs = 0;
};
const WidePassStats& widePassStats();

// --wide-stats FILE: per game frame, what the wide pass cost.
// dumpMemory: also write game memory to FILE.mem at that frame.
void initWideStats(const std::string& path, int dumpMemory, bool append);  // append: after a restart in a new process
void endWidePassFrame(int frame);

}  // namespace pc
