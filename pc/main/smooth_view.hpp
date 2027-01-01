// Frames between game updates: the last frame drawn again, with the camera, objects and particles partway to the next
// (pc/view.h).
#pragma once

#include <string>
#include <vector>

namespace pc {

struct SmoothOptions {
  int fps = 0;           // how many frames a second to present at most; 0: as many as the GPU can draw
  bool lockstep = false; // no time passes between updates
  bool latency = false;  // print what was shown every few seconds
  // --blend-test: instead, redraw every game frame at these alphas, read each back and compare it with the game's
  // frames, writing testDir/blend_test.csv and, every testEvery frames, the pictures.
  std::vector<float> testAlphas;
  std::string testDir;
  int testEvery = 0;
  int testFrom = 0;
};

void initSmoothView(const SmoothOptions& options);

// A new frame limit (0: none).
void setPresentRate(int fps);

// --view-log: write each game frame's camera, and how well the frame before foresaw it, to `path`, and a line "shot" for
// each of the player's shots: the frame, its start, yaw and pitch, the eye, yaw and pitch a redraw would show then, and half
// that view's width. Headless too.
void initViewLog(const std::string& path);

// Game thread, just before the frame is handed to Aurora: attaches what this update reported to the frame.
void attachFrameView();
// The in-place restart (inplace_restart.hpp): frames of the program before are no longer drawn again.
void rebootSmoothView();

// What a frame carries, for blending its objects: false if it has nothing.
// Whether the port presents frames itself (then Aurora's own vsync stays off).
bool presentPaced();

struct FrameInfo {
  unsigned frame = 0;       // the game frame's number, from 1
  bool hasView = false;
  float view[3][4]{};       // world to eye
  bool continuous = false;  // the camera moved from the frame before's without a cut or a jump
  float step = 1.0f;        // the update's steps
  // Half the width of the weapon's own view, in radians, the update before and now; 0 if it isn't known.
  float weaponFrom = 0.0f, weaponTo = 0.0f;
};
bool frameInfo(const void* user, FrameInfo& out);

// What to multiply a picture's x and y by, drawn `drawn` wide (half its view, in radians), to show it `shown` wide.
struct ZoomScale {
  double x = 1.0, y = 1.0;
};
ZoomScale zoomScale(double drawn, double shown);
// The weapon's: the game takes the tangent of its angles twice (CPlayerWeaponObject::DrawWeapon).
ZoomScale weaponZoomScale(double drawn, double shown);

}  // namespace pc
