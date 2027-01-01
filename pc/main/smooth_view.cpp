// Frames between game updates.
//
// The game updates and draws 29.97 times a second, and that stays exactly as on the GameCube. To present more often,
// Aurora keeps the last frame it drew and asks here, whenever it is idle, whether to draw it again
// (aurora_set_replay_hook). A redrawn frame shows the camera, objects (object_blend.cpp) and particles
// (vertex_blend.cpp) partway between updates. Nothing here reaches the game.
//
// The camera. On foot the game places its camera from the player before it moves him, so a frame's camera is an update
// behind the player, and as the frame is drawn the next one's camera is already known (pcReportView). Riding or on a
// mounted gun it is placed after, and the "next" camera is the frame's own. Either way, redraws move the camera from
// where the frame before ended to this frame's next one while the next update is due, so walking, turning and riding
// glide. Objects move over the same time from where the update before put them to where this one did: the same update
// as the camera's, so what carries the player stays still in the view.
//
// The mouse. The next camera's angles have all the motion that this update took; motion that has arrived since is
// added in each redraw at once, and the next update takes exactly that. Only the part of a turn that isn't the
// mouse's (the stick, recoil, scripts) is spread over the update.
//
// The zoom. The game narrows the view by 4.67 degrees an update as you aim, in two to six visible steps. Redraws take
// it from where the frame before ended to the next one's, like the camera, by scaling the picture.
//
// The weapon in hand is drawn locked to the view (AuroraSetViewLocked), the sky turns only (AuroraSetViewRotationOnly).
#include "smooth_view.hpp"

#include "blend_math.hpp"
#include "mouse.hpp"
#include "object_blend.hpp"
#include "skin_pose.hpp"
#include "vertex_blend.hpp"

#include <aurora/aurora.h>
#include <aurora/gfx.h>
#include <pc/draw_tag.h>
#include <pc/view.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>

namespace pc {
namespace {

using Clock = std::chrono::steady_clock;

// One game update: two of NTSC's 1001/60000 s.
constexpr double kUpdateNs = 1e9 * 1001.0 / 30000.0;
constexpr double kMaxStep = 4.0;      // a longer camera move in one update is a cut
constexpr double kMaxZoom = 12.0 * M_PI / 180.0;  // half the view's width: a script's or a scope's, not an aim's
constexpr double kMaxWiden = 2.2;     // no wider than this than the frame was drawn: less than the wide pass's margin
constexpr double kMaxTurn = 60.0 * M_PI / 180.0;  // and so is a turn like this that isn't the mouse's

int64_t now() { return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count(); }

using View = f32[3][4];

struct FrameView {
  View view;      // the frame's own camera
  View from;      // where the redraws start: where the frame before's ended
  View next;      // and where they end: the next frame's camera
  View prevView;  // the frame before's own
  f32 extraYaw, extraPitch;  // the turn from `from` to `next` that isn't the mouse's
  f32 rest[3];               // what those turns leave out (a boat's roll), about an axis in eye space, in radians
  f32 limits[4];             // how much further than next the mouse can turn: yaw from, to, pitch from, to
  f32 yawScale, pitchScale;  // the mouse's; 0 if it doesn't turn the view
  f32 zoom, zoomFrom, zoomNext;  // half the view's width: the frame's own, and the redraws' first and last; or 0
  f32 weaponZoom;                // the weapon's own, for each of those
  f32 step;
  BOOL hasView, continuous;
  MouseTotals mouseTaken;
  int64_t frameNs;
  u32 frame;
};
static_assert(sizeof(FrameView) <= AURORA_FRAME_USER_SIZE);

// Game thread.
FrameView g_pending{};
bool g_updated = false;
bool g_cut = false;
f32 g_mouseYaw = 0.0f, g_mousePitch = 0.0f;
FrameView g_last{};
uint64_t g_camera = 0, g_lastCamera = 0;
u32 g_frameCount = 0;
std::FILE* g_viewLog = nullptr;
bool g_lockstep = false;

struct Vec3 {
  double x, y, z;
};

Vec3 normalized(const Vec3& v) {
  const double length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
  return length > 1e-9 ? Vec3{v.x / length, v.y / length, v.z / length} : Vec3{0.0, 0.0, 0.0};
}

using Mat3 = double[3][3];

// Rotation by `angle` about the unit `axis`, right-handed.
void rotation(Mat3& out, const Vec3& a, double angle) {
  const double c = std::cos(angle), s = std::sin(angle), t = 1.0 - c;
  const Mat3 m = {{t * a.x * a.x + c, t * a.x * a.y - s * a.z, t * a.x * a.z + s * a.y},
                  {t * a.x * a.y + s * a.z, t * a.y * a.y + c, t * a.y * a.z - s * a.x},
                  {t * a.x * a.z - s * a.y, t * a.y * a.z + s * a.x, t * a.z * a.z + c}};
  std::memcpy(out, m, sizeof(m));
}

void multiply(Mat3& out, const Mat3& a, const Mat3& b) {
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 3; ++c) {
      out[r][c] = a[r][0] * b[0][c] + a[r][1] * b[1][c] + a[r][2] * b[2][c];
    }
  }
}

void transpose(Mat3& out, const Mat3& a) {
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 3; ++c) {
      out[r][c] = a[c][r];
    }
  }
}

void rotationOf(Mat3& out, const View& view) {
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 3; ++c) {
      out[r][c] = view[r][c];
    }
  }
}

// The view's rotation turned by `yaw` about the world's up axis (z, left as it grows) and `pitch` about the camera's
// horizontal axis (down as it grows). The camera turns by Q = Rz(yaw) * R(right, -pitch) in the world, so the view is
// V * Q^T.
void turned(Mat3& out, const View& view, double yaw, double pitch) {
  Mat3 v, yawTurn, pitchTurn, q, qt;
  rotationOf(v, view);
  const Vec3 forward = {-v[2][0], -v[2][1], -v[2][2]};
  const Vec3 right = normalized({forward.y, -forward.x, 0.0});  // forward x up
  rotation(yawTurn, {0.0, 0.0, 1.0}, yaw);
  rotation(pitchTurn, right, -pitch);
  multiply(q, yawTurn, pitchTurn);
  transpose(qt, q);
  multiply(out, v, qt);
}

// The turn from `at` to `start` in eye space, as an axis times an angle, and `left` of it added to a view's rotation.
void restOf(f32 rest[3], const Mat3& start, const Mat3& at) {
  Mat3 t, e;
  transpose(t, at);
  multiply(e, start, t);
  const Vec3 v = {e[2][1] - e[1][2], e[0][2] - e[2][0], e[1][0] - e[0][1]};
  const double angle = std::atan2(std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z), e[0][0] + e[1][1] + e[2][2] - 1.0);
  const Vec3 axis = normalized(v);
  rest[0] = static_cast<f32>(axis.x * angle);
  rest[1] = static_cast<f32>(axis.y * angle);
  rest[2] = static_cast<f32>(axis.z * angle);
}

void addRest(Mat3& shown, const f32 rest[3], double left) {
  const Vec3 v = {rest[0], rest[1], rest[2]};
  const double angle = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
  if (angle < 1e-9) {
    return;
  }
  Mat3 e, m;
  rotation(e, normalized(v), angle * left);
  multiply(m, e, shown);
  std::memcpy(shown, m, sizeof(m));
}

// The inverse of the view's 3x3, transposed. Not the 3x3 itself: riding, it is no pure rotation (blend::eyeChange).
void inverseOf(Mat3& out, const View& view) {
  Mat3 v;
  rotationOf(v, view);
  if (!blend::inverseTranspose(v, out)) {
    std::memcpy(out, v, sizeof(out));
  }
}

Vec3 position(const View& view) {  // -A^-1 * t
  Mat3 a;
  inverseOf(a, view);
  return {-(a[0][0] * view[0][3] + a[1][0] * view[1][3] + a[2][0] * view[2][3]),
          -(a[0][1] * view[0][3] + a[1][1] * view[1][3] + a[2][1] * view[2][3]),
          -(a[0][2] * view[0][3] + a[1][2] * view[1][3] + a[2][2] * view[2][3])};
}

double distance(const Vec3& a, const Vec3& b) {
  return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

// Widening is kept to what the frame has drawn beside its own view (setWideMargin, less some for turning).
void zoomFix(float fix[4][4], const FrameView& frame, double k) {
  if (frame.zoom <= 0.0f) {
    return;
  }
  ZoomScale s = zoomScale(frame.zoom, frame.zoomFrom + (frame.zoomNext - frame.zoomFrom) * k);
  s.x = std::max(s.x, 1.0 / kMaxWiden);
  s.y = std::max(s.y, 1.0 / kMaxWiden);
  for (int c = 0; c < 4; ++c) {
    fix[0][c] = static_cast<float>(fix[0][c] * s.x);
    fix[1][c] = static_cast<float>(fix[1][c] * s.y);
  }
}

double angleBetween(const Mat3& a, const Mat3& b) {
  // From the sine as well: acos alone can't tell small angles from 0.
  Mat3 bt, d;
  transpose(bt, b);
  multiply(d, a, bt);
  const double s = std::sqrt((d[2][1] - d[1][2]) * (d[2][1] - d[1][2]) + (d[0][2] - d[2][0]) * (d[0][2] - d[2][0]) +
                             (d[1][0] - d[0][1]) * (d[1][0] - d[0][1]));
  return std::atan2(s, d[0][0] + d[1][1] + d[2][2] - 1.0);
}

// The view's yaw (left as it grows, from any fixed direction) and pitch (down as it grows).
double yawOf(const View& view) { return std::atan2(-view[2][1], -view[2][0]); }
double pitchOf(const View& view) { return std::asin(std::clamp(static_cast<double>(view[2][2]), -1.0, 1.0)); }

double wrapped(double angle) { return std::remainder(angle, 2.0 * M_PI); }

// The rotation partway from one view's to another's.
void slerped(Mat3& out, const View& from, const View& to, double alpha) {
  double a[3][4]{}, b[3][4]{}, m[3][4];
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 3; ++c) {
      a[r][c] = from[r][c];
      b[r][c] = to[r][c];
    }
  }
  blend::Parts p, q;
  if (!blend::decompose(a, p) || !blend::decompose(b, q)) {
    rotationOf(out, to);
    return;
  }
  blend::compose(blend::blendParts(p, q, alpha), m);
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 3; ++c) {
      out[r][c] = m[r][c];
    }
  }
}

// The eye-space change that shows a frame drawn from `view` as seen with rotation `shown` from `eye`: V' * V^-1.
void eyeFix(float fix[4][4], const View& view, const Mat3& shown, const Vec3& eye) {
  Mat3 v, vt, turn;
  inverseOf(v, view);
  transpose(vt, v);
  multiply(turn, shown, vt);
  const Vec3 p = position(view);
  const double d[3] = {p.x - eye.x, p.y - eye.y, p.z - eye.z};
  std::memset(fix, 0, sizeof(float[4][4]));
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 3; ++c) {
      fix[r][c] = static_cast<float>(turn[r][c]);
    }
    fix[r][3] = static_cast<float>(shown[r][0] * d[0] + shown[r][1] * d[1] + shown[r][2] * d[2]);
  }
  fix[3][3] = 1.0f;
}

// --- Render worker ---

std::atomic<int64_t> g_intervalNs = 0;  // setPresentRate writes
int64_t g_lastPresentNs = 0;
u32 g_onHand = 0;  // the frame last presented
std::mutex g_replayLock;
u32 g_rebootedAt = 0;  // under the lock: frames up to this one are of the program before, whose textures are gone
float g_lastFix[4][4]{};
double g_lastPhase = -1.0;

bool g_paced = false;

// --latency.
bool g_latency = false;
int64_t g_statsNs = 0;
int64_t g_newFrames = 0, g_redraws = 0, g_same = 0;
Mat3 g_shown{};
Vec3 g_shownEye{};
bool g_hasShown = false;
double g_stepTurn[2]{}, g_stepTurnMax[2]{}, g_stepMove[2]{}, g_stepMoveMax[2]{};
int64_t g_steps[2]{};
uint64_t g_shownMouse = 0;
double g_mouseAgeMs = 0.0, g_mouseAgeMaxMs = 0.0;
int64_t g_mouseShows = 0;

void printLatency(int64_t t) {
  if (!g_latency || t - g_statsNs < 5'000'000'000) {
    return;
  }
  const double seconds = (t - g_statsNs) / 1e9;
  const auto mean = [](double sum, int64_t n) { return sum / static_cast<double>(std::max<int64_t>(n, 1)); };
  std::fprintf(stderr,
               "frames: %.1f/s from the game, %.1f/s redrawn; the camera moved, from one picture to the next, within "
               "an update %.4f (%.4f at most) and %.3f degrees (%.3f), into a new one %.4f (%.4f) and %.3f (%.3f)\n",
               g_newFrames / seconds, g_redraws / seconds, mean(g_stepMove[0], g_steps[0]), g_stepMoveMax[0],
               mean(g_stepTurn[0], g_steps[0]), g_stepTurnMax[0], mean(g_stepMove[1], g_steps[1]), g_stepMoveMax[1],
               mean(g_stepTurn[1], g_steps[1]), g_stepTurnMax[1]);
  if (g_mouseShows != 0) {
    std::fprintf(stderr, "mouse: motion on screen %.2f ms after it arrived on average, %.2f at most\n",
                 g_mouseAgeMs / g_mouseShows, g_mouseAgeMaxMs);
  }
  const BlendTimes times = takeBlendTimes();
  std::fprintf(stderr, "objects: planning %.1f us a game frame (%.1f at most), writing %.1f us a redraw (%.1f, %.0f blocks)\n",
               times.planUs, times.planMaxUs, times.writeUs, times.writeMaxUs, times.blocksPerWrite);
  g_statsNs = t;
  g_newFrames = g_redraws = g_same = g_mouseShows = 0;
  g_mouseAgeMs = g_mouseAgeMaxMs = 0.0;
  for (int i = 0; i < 2; ++i) {
    g_stepTurn[i] = g_stepTurnMax[i] = g_stepMove[i] = g_stepMoveMax[i] = 0.0;
    g_steps[i] = 0;
  }
}

void noteShown(const Mat3& shown, const Vec3& eye, bool cut, bool newFrame, const MouseTotals& motion, int64_t t) {
  if (g_hasShown && !cut) {
    const int i = newFrame ? 1 : 0;
    const double turn = angleBetween(shown, g_shown) * 180.0 / M_PI, move = distance(eye, g_shownEye);
    g_stepTurn[i] += turn;
    g_stepTurnMax[i] = std::max(g_stepTurnMax[i], turn);
    g_stepMove[i] += move;
    g_stepMoveMax[i] = std::max(g_stepMoveMax[i], move);
    ++g_steps[i];
  }
  std::memcpy(g_shown, shown, sizeof(g_shown));
  g_shownEye = eye;
  g_hasShown = true;
  if (motion.count > g_shownMouse) {
    if (const int64_t arrived = mouseArrivalNs(g_shownMouse + 1); arrived != 0) {
      const double age = (t - arrived) / 1e6;
      g_mouseAgeMs += age;
      g_mouseAgeMaxMs = std::max(g_mouseAgeMaxMs, age);
      ++g_mouseShows;
    }
    g_shownMouse = motion.count;
  }
}

// The rotation and the eye a frame is shown with, k of the way from the update before to its own.
Vec3 shownView(const FrameView& frame, double k, const MouseTotals& motion, Mat3& shown) {
  const Vec3 from = position(frame.from), to = position(frame.next);
  if (frame.yawScale != 0.0f || frame.pitchScale != 0.0f) {
    float yaw, pitch;
    mouseLookRadians(motion.x - frame.mouseTaken.x, motion.y - frame.mouseTaken.y, &yaw, &pitch);
    const auto limited = [&](double turn, const f32* limits) {
      return std::clamp(turn, static_cast<double>(limits[0]), static_cast<double>(limits[1]));
    };
    turned(shown, frame.next, limited(yaw * frame.yawScale, frame.limits) - (1.0 - k) * frame.extraYaw,
           limited(pitch * frame.pitchScale, frame.limits + 2) - (1.0 - k) * frame.extraPitch);
    addRest(shown, frame.rest, 1.0 - k);
  } else {
    slerped(shown, frame.from, frame.next, k);
  }
  return {from.x + (to.x - from.x) * k, from.y + (to.y - from.y) * k, from.z + (to.z - from.z) * k};
}

// Whether to draw the frame on hand again now, and from where. A new frame is presented here too, by the first call
// after it is finished (aurora_set_replay_presents).
bool replay(const void* user, float fix[4][4], uint32_t* waitMicros) {
  if (waitMicros == nullptr) {
    return false;
  }
  FrameView frame;
  std::memcpy(&frame, user, sizeof(frame));
  const int64_t t = now();
  *waitMicros = 1000;
  std::lock_guard lock{g_replayLock};
  const bool newFrame = frame.frame != g_onHand;
  if (!newFrame && frame.frame <= g_rebootedAt) {
    return false;
  }
  printLatency(t);
  if (!newFrame) {
    if (!frame.hasView) {
      return false;
    }
    if (const int64_t since = t - g_lastPresentNs; since < g_intervalNs) {
      *waitMicros = static_cast<uint32_t>(std::min<int64_t>((g_intervalNs - since) / 1000 + 1, 1000));
      return false;
    }
  }
  std::memset(fix, 0, sizeof(float[4][4]));
  for (int i = 0; i < 4; ++i) {
    fix[i][i] = 1.0f;
  }
  const double phase = blend::alphaAt(static_cast<double>(t - frame.frameNs), kUpdateNs);
  const bool objects = objectBlendPending(frame.frame) || vertexBlendPending(frame.frame);
  if (frame.hasView) {
    const bool looks = frame.yawScale != 0.0f || frame.pitchScale != 0.0f;
    const MouseTotals motion = looks ? mouseMotion() : MouseTotals{};
    Mat3 shown;
    const double k = phase;
    const Vec3 eye = shownView(frame, k, motion, shown);
    eyeFix(fix, frame.view, shown, eye);
    zoomFix(fix, frame, k);
    if (!newFrame && (!objects || phase == g_lastPhase) && std::memcmp(fix, g_lastFix, sizeof(g_lastFix)) == 0) {
      ++g_same;
      return false;  // it would look the same as what is on screen
    }
    if (g_latency) {
      noteShown(shown, eye, !frame.continuous, newFrame, motion, t);
    }
  }
  if (objects) {
    writeObjectBlend(frame.frame, phase);
  }
  std::memcpy(g_lastFix, fix, sizeof(g_lastFix));
  g_lastPhase = phase;
  g_lastPresentNs = t;
  g_onHand = frame.frame;
  ++(newFrame ? g_newFrames : g_redraws);
  return true;
}

// --- --blend-test ---

std::vector<float> g_testAlphas;
std::FILE* g_testLog = nullptr;
std::filesystem::path g_testDir;
int g_testEvery = 0;
u32 g_testFrom = 0;
std::vector<uint8_t> g_testFrame, g_testPrev;  // the game's frame on hand, RGB, and the one before
u32 g_testNumber = 0, g_testPrevNumber = 0;

// Everything at alpha between the frame before and this one: at 0 the redraw should be the frame before, at 1 this one.
bool testFix(const void* user, int index, float fix[4][4]) {
  FrameView frame;
  std::memcpy(&frame, user, sizeof(frame));
  if (index == -2) {
    writeObjectBlend(frame.frame, 1.0);  // the frame's own matrices back
    return true;
  }
  if (index < 0) {
    return frame.frame + 1 >= g_testFrom;
  }
  if (static_cast<size_t>(index) >= g_testAlphas.size() || frame.frame < g_testFrom) {
    return false;
  }
  const double alpha = g_testAlphas[index];
  writeObjectBlend(frame.frame, alpha);
  std::memset(fix, 0, sizeof(float[4][4]));
  for (int i = 0; i < 4; ++i) {
    fix[i][i] = 1.0f;
  }
  if (frame.continuous && alpha < 1.0) {
    Mat3 shown;
    slerped(shown, frame.prevView, frame.view, alpha);
    const Vec3 a = position(frame.prevView), b = position(frame.view);
    eyeFix(fix, frame.view, shown,
           {a.x + (b.x - a.x) * alpha, a.y + (b.y - a.y) * alpha, a.z + (b.z - a.z) * alpha});
  }
  return true;
}

double difference(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
  if (a.size() != b.size() || a.empty()) {
    return -1.0;
  }
  uint64_t sum = 0;
  for (size_t i = 0; i < a.size(); ++i) {
    sum += std::abs(static_cast<int>(a[i]) - static_cast<int>(b[i]));
  }
  return static_cast<double>(sum) / a.size();
}

void testCapture(const void* user, int index, const uint8_t* rgba, uint32_t width, uint32_t height,
                 uint32_t bytesPerRow) {
  FrameView frame;
  std::memcpy(&frame, user, sizeof(frame));
  std::vector<uint8_t> rgb(static_cast<size_t>(width) * height * 3);
  for (uint32_t y = 0; y < height; ++y) {
    const uint8_t* row = rgba + static_cast<size_t>(y) * bytesPerRow;
    for (uint32_t x = 0; x < width; ++x) {
      std::memcpy(&rgb[(static_cast<size_t>(y) * width + x) * 3], row + x * 4, 3);
    }
  }
  char name[64];
  if (index < 0) {
    std::snprintf(name, sizeof(name), "blend_%06u_game.ppm", frame.frame);
  } else {
    std::snprintf(name, sizeof(name), "blend_%06u_a%.2f.ppm", frame.frame, g_testAlphas[index]);
  }
  if (g_testEvery > 0 && frame.frame % g_testEvery == 0) {
    if (std::FILE* f = std::fopen((g_testDir / name).string().c_str(), "wb")) {
      std::fprintf(f, "P6\n%u %u\n255\n", width, height);
      std::fwrite(rgb.data(), 1, rgb.size(), f);
      std::fclose(f);
    }
  }
  if (index < 0) {
    g_testPrev.swap(g_testFrame);
    g_testPrevNumber = g_testNumber;
    g_testFrame = std::move(rgb);
    g_testNumber = frame.frame;
  }
  const std::vector<uint8_t>& picture = index < 0 ? g_testFrame : rgb;
  const bool follows = g_testPrevNumber + 1 == frame.frame;
  const BlendCounts& c = lastBlendCounts();
  std::fprintf(g_testLog, "%u,%.3f,%d,%.4f,%.4f,%u,%u,%u,%u,%u,%u,%u\n", frame.frame,
               index < 0 ? -1.0 : g_testAlphas[index], frame.continuous ? 1 : 0, difference(picture, g_testFrame),
               follows ? difference(picture, g_testPrev) : -1.0, c.objects, c.rejectMove, c.rejectTurn, c.rejectShape,
               c.rejectNew, c.rejectCount, c.cut);
  std::fflush(g_testLog);
}

}  // namespace

void initSmoothView(const SmoothOptions& options) {
  g_lockstep = options.lockstep;
  g_latency = options.latency;
  g_statsNs = now();
  if (!options.testAlphas.empty()) {
    g_testAlphas = options.testAlphas;
    g_testDir = options.testDir;
    g_testEvery = options.testEvery;
    g_testFrom = static_cast<u32>(options.testFrom);
    std::error_code ec;
    std::filesystem::create_directories(g_testDir, ec);
    const std::string path = (g_testDir / "blend_test.csv").string();
    g_testLog = std::fopen(path.c_str(), "w");
    if (g_testLog == nullptr) {
      std::fprintf(stderr, "can't write %s\n", path.c_str());
      std::exit(2);
    }
    std::fprintf(g_testLog, "frame,alpha,continuous,vs_own,vs_prev,objects,move,turn,shape,new,count,cut\n");
    aurora_set_replay_test(testFix, testCapture);
    return;
  }
  setPresentRate(options.fps);
  g_paced = true;
  // The port paces presenting. Without vsync Aurora presents in mailbox mode, which doesn't tear.
  aurora_enable_vsync(false);
  aurora_set_replay_presents(true);
  aurora_set_replay_hook(replay);
}

void rebootSmoothView() {
  {
    std::lock_guard lock{g_replayLock};
    g_rebootedAt = g_frameCount;
  }
  g_pending = {};
  g_last = {};
  g_camera = g_lastCamera = 0;
  g_updated = g_cut = false;
  g_mouseYaw = g_mousePitch = 0.0f;
}

bool presentPaced() { return g_paced; }

void setPresentRate(int fps) { g_intervalNs = fps > 0 ? 1'000'000'000LL / fps : 0; }

void initViewLog(const std::string& path) {
  if (path.empty()) {
    return;
  }
  g_viewLog = std::fopen(path.c_str(), "w");
  if (g_viewLog == nullptr) {
    std::fprintf(stderr, "can't write %s\n", path.c_str());
    return;
  }
  std::fprintf(g_viewLog, "frame,view,update,continuous,look,x,y,z,yaw,pitch,mouse_yaw,mouse_pitch,extra_yaw,"
                          "extra_pitch,off_place,off_turn,off_mouse\n");
}

void attachFrameView() {
  FrameView& f = g_pending;
  f.frameNs = now();
  f.frame = ++g_frameCount;
  f.mouseTaken = mouseTaken();
  std::memcpy(f.prevView, g_last.view, sizeof(View));
  const bool same = f.hasView && g_last.hasView && g_camera == g_lastCamera && !g_cut;
  f.continuous = same && distance(position(f.view), position(g_last.view)) <= kMaxStep;
  double offPlace = -1.0, offTurn = -1.0, offMouse = -1.0;
  if (f.zoom > 0.0f) {
    if (std::fabs(f.zoomNext - f.zoom) > kMaxZoom || !f.hasView) {
      f.zoomNext = f.zoom;  // there at once, with the next frame
    }
    // From where the last redraw ended. On foot that is this frame's own zoom; riding, the camera isn't an update behind
    // and the frame has the new one already. A mounted gun stays as drawn (scene.cpp), so the view round it does too.
    f.zoomFrom = same && g_last.zoom > 0.0f && pcHeldGun == nullptr &&
                         std::fabs(g_last.zoomNext - f.zoomNext) <= kMaxZoom
                     ? g_last.zoomNext
                     : f.zoom;
  }
  if (f.hasView) {
    std::memcpy(f.from, g_last.next, sizeof(View));
    const double extraYaw = wrapped(yawOf(f.next) - yawOf(f.from) - g_mouseYaw);
    const double extraPitch = pitchOf(f.next) - pitchOf(f.from) - g_mousePitch;
    if (!same || distance(position(f.from), position(f.next)) > kMaxStep || std::fabs(extraYaw) > kMaxTurn ||
        std::fabs(extraPitch) > kMaxTurn) {
      std::memcpy(f.from, f.next, sizeof(View));  // a cut: there at once
    } else {
      f.extraYaw = static_cast<f32>(extraYaw);
      f.extraPitch = static_cast<f32>(extraPitch);
      Mat3 start, at;
      turned(start, f.from, g_mouseYaw, g_mousePitch);
      turned(at, f.next, -extraYaw, -extraPitch);
      restOf(f.rest, start, at);
      // For the log: where the frame before said this one would be drawn from, and how the angles turn the view against
      // what the game did.
      Mat3 a, b;
      rotationOf(a, f.from);
      rotationOf(b, f.view);
      offPlace = distance(position(f.from), position(f.view));
      offTurn = angleBetween(a, b) * 180.0 / M_PI;
      turned(a, f.from, g_mouseYaw + extraYaw, g_mousePitch + extraPitch);
      rotationOf(b, f.next);
      offMouse = angleBetween(a, b) * 180.0 / M_PI;
    }
  }
  if (g_viewLog != nullptr) {
    const Vec3 p = position(f.next);
    std::fprintf(g_viewLog, "%u,%d,%d,%d,%d,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.6f,%.5f,%.5f\n", f.frame,
                 f.hasView, g_updated ? 1 : 0, f.continuous, f.yawScale != 0.0f ? 1 : 0, p.x, p.y, p.z, yawOf(f.next),
                 pitchOf(f.next), g_mouseYaw, g_mousePitch, f.extraYaw, f.extraPitch, offPlace, offTurn, offMouse);
    std::fflush(g_viewLog);
  }
  finishSkinFrame(f.frame);
  aurora_set_frame_user(&f, sizeof(f));
  g_last = f;
  g_lastCamera = g_camera;
  g_pending = {};
  g_updated = g_cut = false;
  g_mouseYaw = g_mousePitch = 0.0f;
}

ZoomScale zoomScale(double drawn, double shown) {
  constexpr double kDown = 0.75;  // the game's half height is this much of the angle (CCamera::ASPECT_4x3)
  return {std::tan(drawn) / std::tan(shown), std::tan(drawn * kDown) / std::tan(shown * kDown)};
}

ZoomScale weaponZoomScale(double drawn, double shown) {
  constexpr double kDown = 0.75;
  const auto side = [](double angle) { return std::tan(std::tan(angle)); };
  return {side(drawn) / side(shown), side(drawn * kDown) / side(shown * kDown)};
}

bool frameInfo(const void* user, FrameInfo& out) {
  FrameView frame;
  std::memcpy(&frame, user, sizeof(frame));
  if (frame.frame == 0) {
    return false;
  }
  out.frame = frame.frame;
  out.hasView = frame.hasView != FALSE;
  std::memcpy(out.view, frame.view, sizeof(out.view));
  out.continuous = frame.continuous != FALSE;
  out.step = frame.step;
  out.weaponFrom = frame.zoomFrom * frame.weaponZoom;
  out.weaponTo = frame.zoomNext * frame.weaponZoom;
  return true;
}

}  // namespace pc

extern "C" void pcReportLook(f32 mouseYaw, f32 mousePitch, f32 yawScale, f32 pitchScale, const f32 limits[4]) {
  // The player's update can run twice, the second time with nothing left to take.
  pc::g_mouseYaw += mouseYaw;
  pc::g_mousePitch += mousePitch;
  pc::g_pending.yawScale = yawScale;
  pc::g_pending.pitchScale = pitchScale;
  // What is left to turn, never backwards.
  for (int i = 0; i < 4; i += 2) {
    pc::g_pending.limits[i] = std::min(limits[i], 0.0f);
    pc::g_pending.limits[i + 1] = std::max(limits[i + 1], 0.0f);
  }
}

extern "C" void pcReportView(const f32 view[3][4], const f32 next[3][4], const void* camera) {
  std::memcpy(pc::g_pending.view, view, sizeof(pc::g_pending.view));
  std::memcpy(pc::g_pending.next, next, sizeof(pc::g_pending.next));
  pc::g_pending.hasView = TRUE;
  pc::g_camera = reinterpret_cast<uintptr_t>(camera);
}

extern "C" void pcReportZoom(f32 half, f32 next, f32 weapon) {
  // Neither can be drawn at 0 or at a right angle.
  const bool good = half > 0.01f && half < 1.4f && next > 0.01f && next < 1.4f;
  pc::g_pending.zoom = good ? half : 0.0f;
  pc::g_pending.zoomNext = good ? next : 0.0f;
  pc::g_pending.weaponZoom = good && weapon > 0.0f && weapon * std::max(half, next) < 0.9f ? weapon : 0.0f;
}

extern "C" void pcReportUpdate(f32 steps) {
  pc::g_updated = true;
  pc::g_pending.step = steps;
}

extern "C" void pcReportViewCut(void) { pc::g_cut = true; }

namespace pc {

// The eye, the yaw and the pitch a redraw would show at this moment. In lockstep no time passes: as an update begins, which
// in play is right after the frame before it is shown.
static Vec3 shownNow(double& yaw, double& pitch) {
  Mat3 shown;
  const double k = g_lockstep ? 0.0 : blend::alphaAt(static_cast<double>(now() - g_last.frameNs), kUpdateNs);
  const Vec3 eye = shownView(g_last, k, mouseMotion(), shown);
  yaw = std::atan2(-shown[2][1], -shown[2][0]);
  pitch = std::asin(std::clamp(shown[2][2], -1.0, 1.0));
  return eye;
}

}  // namespace pc

extern "C" void pcShownAim(s32 port, f32 eye[3], f32 direction[3]) {
  using namespace pc;
  if (port != 0 || !pcShotsAsShown() || !g_last.continuous) {
    return;
  }
  double yaw, pitch;
  const Vec3 at = shownNow(yaw, pitch);
  if (distance(at, {eye[0], eye[1], eye[2]}) > kMaxStep) {
    return;
  }
  eye[0] = static_cast<f32>(at.x);
  eye[1] = static_cast<f32>(at.y);
  eye[2] = static_cast<f32>(at.z);
  direction[0] = static_cast<f32>(std::cos(yaw) * std::cos(pitch));
  direction[1] = static_cast<f32>(std::sin(yaw) * std::cos(pitch));
  direction[2] = static_cast<f32>(-std::sin(pitch));
}

// The shot, then the view a redraw would show at this moment. Turned as the camera's rows are: yaw left as it grows, pitch
// down.
extern "C" void pcReportShot(s32 port, const f32 start[3], const f32 direction[3]) {
  using namespace pc;
  if (g_viewLog == nullptr || port != 0) {
    return;
  }
  double yaw, pitch;
  const Vec3 eye = shownNow(yaw, pitch);
  std::fprintf(g_viewLog, "shot,%u,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f\n", g_frameCount + 1, start[0], start[1],
               start[2], std::atan2(direction[1], direction[0]), -std::asin(std::clamp(direction[2], -1.0f, 1.0f)), eye.x, eye.y,
               eye.z, yaw, pitch, g_last.zoomNext);
}
