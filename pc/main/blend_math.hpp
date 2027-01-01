// Blending an object's matrix between two game updates (object_blend.cpp). Pure math, tested in
// pc/sdk/tests/blend_tests.cpp.
//
// A matrix M = [A | t] (3x4, row-major, as GX loads it) is taken apart as translation t, rotation R and a scale per
// local axis s, A = R * diag(s): s is the length of A's columns and R the columns divided by it. That is exact for
// every matrix built from translations, rotations and per-axis scales applied in the object's own frame, which is how
// the game builds node and bone matrices. A mirrored matrix (negative determinant) takes the sign on its first axis,
// so two mirrored matrices still blend. What doesn't fit (sheared, degenerate, or mirrored at only one end) isn't
// blended. Polar decomposition would also take sheared matrices apart, but only into a rotation and a symmetric
// stretch that blend without meaning; the game makes none, so checking for them is enough.
//
// Blending at alpha: t and s are lerped, R is slerped as a unit quaternion the short way round. At alpha 0 and 1 this
// gives back the two matrices up to rounding; callers that need the frame's own bytes at alpha 1 use them directly.
//
// Normals: if a draw's position matrix changes from M1 to Mb = E * M1, its normal matrix changes from N1 to
// E^-T * N1 (3x3 parts). With E = Ab * A1^-1, E^-T = Ab^-T * A1^T, and Ab^-T = Rb * diag(1/sb). So the blended normal
// matrix is Rb * diag(1/sb) * (A1^T * N1), whatever convention the game used for N1.
#pragma once

namespace pc::blend {

struct Quat {
  double w = 1.0, x = 0.0, y = 0.0, z = 0.0;
};

// A matrix taken apart.
struct Parts {
  double t[3]{};
  Quat q;
  double s[3]{1.0, 1.0, 1.0};
};

// Takes m apart; false if it is sheared (columns further than `shearLimit` from perpendicular, as the largest dot
// product of two unit columns), degenerate, or not finite.
bool decompose(const double m[3][4], Parts& out, double shearLimit = 1e-2);

// The rotation matrix of a quaternion, which needn't be unit length (it is normalised).
void rotationMatrix(const Quat& q, double r[3][3]);
// A rotation matrix's quaternion (Shepperd's method), unit length, w >= 0.
Quat quatFromRotation(const double r[3][3]);
double length(const Quat& q);

// From a to b the short way round, unit length.
Quat slerp(const Quat& a, const Quat& b, double alpha);
// slerp(a, b, alpha) for many alphas: the angle worked out once.
struct SlerpPlan {
  Quat a, b;  // b on a's side
  double theta = 0.0, sinTheta = 0.0;
  bool linear = true;  // nearly the same: lerp, then normalise
};
SlerpPlan prepareSlerp(const Quat& a, const Quat& b);
Quat slerpAt(const SlerpPlan& plan, double alpha);

// The angle between two rotations, in degrees.
double angleDegrees(const Quat& a, const Quat& b);
// The cosine of half the angle between two unit quaternions' rotations, |a . b|: 1 for the same rotation.
double halfAngleCos(const Quat& a, const Quat& b);
// The rotation a after b: a * b.
Quat multiply(const Quat& a, const Quat& b);
// Parts of a matrix X moved by a rigid change D (rotation `turn`, as quatFromRotation of D's 3x3): the parts of D * X,
// without taking D * X apart again.
void moveParts(const double d[3][4], const Quat& turn, Parts& p);

// The parts blended at alpha, and put back together.
Parts blendParts(const Parts& a, const Parts& b, double alpha);
void compose(const Parts& p, double out[3][4]);

// For normals: A^T * N for the 3x3 parts of a position matrix and its normal matrix (precomputed once per frame).
void normalBasis(const double m[3][4], const double n[3][3], double out[3][3]);
// The blended normal matrix: R(p.q) * diag(1/p.s) * basis.
void blendedNormal(const Parts& p, const double basis[3][3], double out[3][3]);
// Both at once, from one rotation matrix: what a redraw writes for a slot.
void composeWithNormal(const Parts& p, const double basis[3][3], float pos[3][4], float nrm[3][4]);
// The inverse transpose of a 3x3 matrix; false if it is singular.
bool inverseTranspose(const double a[3][3], double out[3][3]);

// Whether a move from a to b is within the limits: how far it moved, and turned in degrees.
struct Limits {
  double move = 2.0;
  double turnDegrees = 45.0;
};
struct Step {
  double move = 0.0;
  double turnDegrees = 0.0;
  bool flip = false;  // mirrored at one end only: can't be blended
};
Step stepBetween(const Parts& a, const Parts& b);
bool withinLimits(const Step& step, const Limits& limits);

// Any matrix as a rotation after a stretch, m = R * stretch (its polar decomposition): what is left of a weighted sum of
// bones' matrices is near a rotation. False if it is degenerate, mirrored or not finite.
bool polar(const double m[3][3], Quat& q, double stretch[3][3]);

// A rigid move from (a, ta) to (b, tb) along its screw: one turn about a line and a slide along it. Something swung round
// goes along its arc, where blending its turn and its place apart would cut the corner.
struct Screw {
  SlerpPlan turn;
  double from[3]{}, to[3]{}, centre[3]{}, slide[3]{};
  Quat start;         // a's inverse, to turn back from
  bool line = true;  // hardly turns: its place goes straight
};
Screw prepareScrew(const Quat& a, const double ta[3], const Quat& b, const double tb[3]);
void screwAt(const Screw& screw, double alpha, Quat& q, double t[3]);

// alpha from the time since the frame was handed over, in update periods: [0, 1], never past either end.
double alphaAt(double sinceFrameNs, double updateNs);

// The transform taking the frame before's eye space to this frame's: D = V_N * V_{N-1}^-1, for world-to-eye views V:
// a rotation, give or take the little a moving carrier shrinks it, and a translation. An object at P in the frame before's eye space was at D * P in this
// frame's.
void eyeChange(const double viewNow[3][4], const double viewBefore[3][4], double out[3][4]);
// out = a * b for 3x4 affine matrices.
void multiply(const double a[3][4], const double b[3][4], double out[3][4]);

// The inverse of a 3x4 affine matrix (all zero where it is singular), and a point moved by one.
void invert(const double m[3][4], double out[3][4]);
void transform(const double m[3][4], const double v[3], double out[3]);

// A skeleton's bone from one pose to the next. Its matrix takes the model's rest pose to the eye. It turns about its own
// joint, and the joint stays where its parent's bone has it, so neighbours never come apart on the way.
struct BoneMove {
  int parent;  // its parent's place in the same list, before its own; -1: none
  bool whole;  // can't be taken apart: blended number by number
  SlerpPlan turn;
  double stretchFrom[3][3], stretchTo[3][3];
  double joint[3];                // in the model's rest pose
  double hangFrom[3], hangTo[3];  // the joint in its parent's rest pose; in eye space if it has none
  double from[3][4], to[3][4];
};
struct Matrix {
  double m[3][4];
};
void prepareBone(BoneMove& bone, const double from[3][4], const double jointFrom[3], const double to[3][4],
                 const double jointTo[3], int parent, const BoneMove* bones);
// parentNow: the parent's at the same alpha, or null.
void boneAt(const BoneMove& bone, const Matrix* parentNow, double alpha, Matrix& out);

}  // namespace pc::blend
