// Tests for blending objects' matrices between game updates (pc/main/blend_math.cpp).

#include "../../main/blend_math.hpp"

#include <cmath>

#include "test.hpp"

namespace {

using namespace pc::blend;

constexpr double kPi = 3.14159265358979323846;

bool near(double a, double b, double tolerance = 1e-9) { return std::fabs(a - b) <= tolerance; }

// Rotation by `degrees` about a unit axis.
Quat axisAngle(double x, double y, double z, double degrees) {
  const double n = std::sqrt(x * x + y * y + z * z);
  const double h = degrees * kPi / 360.0;
  return {std::cos(h), std::sin(h) * x / n, std::sin(h) * y / n, std::sin(h) * z / n};
}

void matrix(const Quat& q, const double s[3], const double t[3], double out[3][4]) {
  Parts p;
  p.q = q;
  for (int i = 0; i < 3; ++i) {
    p.s[i] = s[i];
    p.t[i] = t[i];
  }
  compose(p, out);
}

bool sameMatrix(const double a[3][4], const double b[3][4], double tolerance) {
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 4; ++c) {
      if (!near(a[r][c], b[r][c], tolerance)) {
        return false;
      }
    }
  }
  return true;
}

}  // namespace

TEST(blend, decompose_gives_back_translation_rotation_and_scale) {
  const Quat q = axisAngle(0.3, -1.0, 0.5, 73.0);
  const double s[3] = {1.5, 0.25, 3.0};
  const double t[3] = {10.0, -4.0, 0.125};
  double m[3][4];
  matrix(q, s, t, m);
  Parts p;
  CHECK(decompose(m, p));
  for (int i = 0; i < 3; ++i) {
    CHECK(near(p.t[i], t[i]) && near(p.s[i], s[i], 1e-12));
  }
  CHECK(angleDegrees(p.q, q) < 1e-6);
  CHECK(near(length(p.q), 1.0, 1e-12));
  double back[3][4];
  compose(p, back);
  CHECK(sameMatrix(back, m, 1e-12));
}

TEST(blend, decompose_takes_a_mirror_on_the_first_axis) {
  const double s[3] = {-2.0, 1.0, 1.0};
  const double t[3] = {1.0, 2.0, 3.0};
  double m[3][4];
  matrix(axisAngle(0, 0, 1, 30.0), s, t, m);
  Parts p;
  CHECK(decompose(m, p));
  CHECK(near(p.s[0], -2.0, 1e-12) && near(p.s[1], 1.0, 1e-12));
  double back[3][4];
  compose(p, back);
  CHECK(sameMatrix(back, m, 1e-12));
  // Mirrored at one end only: not blended.
  Parts plain;
  const double one[3] = {2.0, 1.0, 1.0};
  matrix(axisAngle(0, 0, 1, 30.0), one, t, m);
  CHECK(decompose(m, plain));
  CHECK(stepBetween(plain, p).flip && !withinLimits(stepBetween(plain, p), Limits{}));
}

TEST(blend, decompose_refuses_shear_and_degenerate_matrices) {
  double sheared[3][4] = {{1, 0.5, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
  Parts p;
  CHECK(!decompose(sheared, p));
  double flat[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 0, 0}};
  CHECK(!decompose(flat, p));
  double bad[3][4] = {{1, 0, 0, NAN}, {0, 1, 0, 0}, {0, 0, 1, 0}};
  CHECK(!decompose(bad, p));
  // Float rounding is not shear.
  double rounded[3][4] = {{1, 1e-6f, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
  CHECK(decompose(rounded, p));
}

TEST(blend, slerp_halfway_and_the_short_way_round) {
  const Quat a = axisAngle(0, 0, 1, 10.0);
  const Quat b = axisAngle(0, 0, 1, 50.0);
  CHECK(angleDegrees(slerp(a, b, 0.5), axisAngle(0, 0, 1, 30.0)) < 1e-6);
  CHECK(angleDegrees(slerp(a, b, 0.25), axisAngle(0, 0, 1, 20.0)) < 1e-6);
  // -b is the same rotation: still the short way.
  const Quat nb{-b.w, -b.x, -b.y, -b.z};
  CHECK(angleDegrees(slerp(a, nb, 0.5), axisAngle(0, 0, 1, 30.0)) < 1e-6);
  // Nearly the same: still unit length.
  const Quat c = axisAngle(1, 1, 0, 10.001);
  const Quat d = axisAngle(1, 1, 0, 10.0);
  CHECK(near(length(slerp(c, d, 0.3)), 1.0, 1e-12));
  CHECK(near(angleDegrees(a, b), 40.0, 1e-9));
}

TEST(blend, alpha_0_and_1_give_back_the_two_matrices) {
  double m0[3][4], m1[3][4];
  const double s0[3] = {1, 1, 1}, s1[3] = {1.1, 1, 0.9};
  const double t0[3] = {0, 0, -5}, t1[3] = {0.3, 0.1, -5.2};
  matrix(axisAngle(0.2, 1, 0, 5.0), s0, t0, m0);
  matrix(axisAngle(0.2, 1, 0.1, 25.0), s1, t1, m1);
  Parts a, b;
  CHECK(decompose(m0, a) && decompose(m1, b));
  double out[3][4];
  compose(blendParts(a, b, 0.0), out);
  CHECK(sameMatrix(out, m0, 1e-12));
  compose(blendParts(a, b, 1.0), out);
  CHECK(sameMatrix(out, m1, 1e-12));
  // Halfway: the translation's midpoint, scale's mean, rotation's half.
  const Parts h = blendParts(a, b, 0.5);
  CHECK(near(h.t[0], 0.15) && near(h.t[2], -5.1) && near(h.s[0], 1.05) && near(h.s[2], 0.95));
  CHECK(near(angleDegrees(a.q, h.q), angleDegrees(h.q, b.q), 1e-6));
}

TEST(blend, alpha_comes_from_time_and_stays_between_0_and_1) {
  CHECK(alphaAt(0.0, 16.0) == 0.0);
  CHECK(alphaAt(-3.0, 16.0) == 0.0);
  CHECK(alphaAt(8.0, 16.0) == 0.5);
  CHECK(alphaAt(16.0, 16.0) == 1.0);
  CHECK(alphaAt(40.0, 16.0) == 1.0);  // never extrapolated
}

TEST(blend, inverse_transpose) {
  const double a[3][3] = {{2, 0.5, 0}, {0.1, 1, 0.3}, {0, -0.2, 3}};
  double it[3][3];
  CHECK(inverseTranspose(a, it));
  // a^T * a^-T = I, that is sum_k a[k][r] * it[k][c] = delta.
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 3; ++c) {
      double v = 0.0;
      for (int k = 0; k < 3; ++k) {
        v += a[k][r] * it[k][c];
      }
      CHECK(near(v, r == c ? 1.0 : 0.0, 1e-12));
    }
  }
  const double singular[3][3] = {{1, 2, 3}, {2, 4, 6}, {0, 0, 1}};
  CHECK(!inverseTranspose(singular, it));
}

TEST(blend, normals_follow_as_the_inverse_transpose) {
  // A normal matrix in the usual convention, N1 = A1^-T: the blended one must be Ab^-T. And in another convention
  // (the rotation alone), E^-T * N1.
  double m0[3][4], m1[3][4];
  const double s0[3] = {1, 2, 1}, s1[3] = {1.2, 2.1, 0.8};
  const double t[3] = {0, 0, 0};
  matrix(axisAngle(1, 0, 0, 0.0), s0, t, m0);
  matrix(axisAngle(1, 2, 3, 40.0), s1, t, m1);
  Parts a, b;
  CHECK(decompose(m0, a) && decompose(m1, b));
  double a1[3][3], n1[3][3];
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 3; ++c) {
      a1[r][c] = m1[r][c];
    }
  }
  CHECK(inverseTranspose(a1, n1));
  double basis[3][3];
  normalBasis(m1, n1, basis);
  for (double alpha : {0.0, 0.3, 0.5, 1.0}) {
    const Parts p = blendParts(a, b, alpha);
    double mb[3][4], ab[3][3], expected[3][3], got[3][3];
    compose(p, mb);
    for (int r = 0; r < 3; ++r) {
      for (int c = 0; c < 3; ++c) {
        ab[r][c] = mb[r][c];
      }
    }
    CHECK(inverseTranspose(ab, expected));
    blendedNormal(p, basis, got);
    for (int r = 0; r < 3; ++r) {
      for (int c = 0; c < 3; ++c) {
        CHECK(near(got[r][c], expected[r][c], 1e-9));
      }
    }
  }
  // Rotation-only normals: at alpha 1 they come back as they were.
  double rot[3][3];
  Parts unscaled = b;
  unscaled.s[0] = unscaled.s[1] = unscaled.s[2] = 1.0;
  rotationMatrix(unscaled.q, rot);
  normalBasis(m1, rot, basis);
  double got[3][3];
  blendedNormal(blendParts(a, b, 1.0), basis, got);
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 3; ++c) {
      CHECK(near(got[r][c], rot[r][c], 1e-9));
    }
  }
}

TEST(blend, compose_with_normal_matches_compose_and_blended_normal) {
  double m0[3][4], m1[3][4];
  const double s0[3] = {1, 2, 1}, s1[3] = {1.2, 2.1, 0.8};
  const double t0[3] = {1, 2, 3}, t1[3] = {1.5, 2, 2};
  matrix(axisAngle(0, 1, 0, 5.0), s0, t0, m0);
  matrix(axisAngle(1, 2, 3, 40.0), s1, t1, m1);
  Parts a, b;
  CHECK(decompose(m0, a) && decompose(m1, b));
  double basis[3][3];
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 3; ++c) {
      basis[r][c] = 0.1 * r + 0.3 * c + (r == c ? 1.0 : 0.0);
    }
  }
  const SlerpPlan turn = prepareSlerp(a.q, b.q);
  for (double alpha : {0.0, 0.3, 0.7}) {
    Parts p = blendParts(a, b, alpha);
    CHECK(angleDegrees(slerpAt(turn, alpha), p.q) < 1e-9);
    double m[3][4], n[3][3];
    float pos[3][4], nrm[3][4];
    compose(p, m);
    blendedNormal(p, basis, n);
    composeWithNormal(p, basis, pos, nrm);
    for (int r = 0; r < 3; ++r) {
      for (int c = 0; c < 4; ++c) {
        CHECK(near(pos[r][c], m[r][c], 1e-5));
      }
      for (int c = 0; c < 3; ++c) {
        CHECK(near(nrm[r][c], n[r][c], 1e-5));
      }
    }
  }
}

TEST(blend, limits_reject_long_moves_and_turns) {
  Parts a, b;
  b.t[0] = 1.5;
  CHECK(withinLimits(stepBetween(a, b), Limits{}));
  b.t[0] = 2.5;
  CHECK(!withinLimits(stepBetween(a, b), Limits{}));
  b.t[0] = 0.0;
  b.q = axisAngle(0, 1, 0, 44.0);
  CHECK(withinLimits(stepBetween(a, b), Limits{}));
  b.q = axisAngle(0, 1, 0, 46.0);
  CHECK(!withinLimits(stepBetween(a, b), Limits{}));
  // The weapon's limits in eye space.
  const Limits weapon{0.1, 20.0};
  b.q = axisAngle(0, 1, 0, 19.0);
  b.t[1] = 0.09;
  CHECK(withinLimits(stepBetween(a, b), weapon));
  b.t[1] = 0.11;
  CHECK(!withinLimits(stepBetween(a, b), weapon));
}

TEST(blend, eye_change_moves_the_frame_befores_eye_space_into_this_ones) {
  // Two views of a camera that moved and turned; a world point seen from each.
  double v0[3][4], v1[3][4];
  const double one[3] = {1, 1, 1};
  const double p0[3] = {0, 0, 0};
  // V = [R | -R p]: a camera at p turned by R^T.
  auto view = [&](const Quat& q, const double p[3], double out[3][4]) {
    double r[3][3];
    rotationMatrix(q, r);
    for (int i = 0; i < 3; ++i) {
      for (int j = 0; j < 3; ++j) {
        out[i][j] = r[i][j];
      }
      out[i][3] = -(r[i][0] * p[0] + r[i][1] * p[1] + r[i][2] * p[2]);
    }
  };
  const double p1[3] = {0.5, -0.2, 0.1};
  view(axisAngle(0, 0, 1, 12.0), p0, v0);
  view(axisAngle(0, 0, 1, 15.0), p1, v1);
  double d[3][4];
  eyeChange(v1, v0, d);
  const double w[3][4] = {{1, 0, 0, 3}, {0, 1, 0, 4}, {0, 0, 1, 5}};
  double e0[3][4], e1[3][4], moved[3][4];
  multiply(v0, w, e0);
  multiply(v1, w, e1);
  multiply(d, e0, moved);
  CHECK(sameMatrix(moved, e1, 1e-12));
  (void)one;
}

TEST(blend, eye_change_is_right_for_a_view_that_something_carrying_the_camera_has_shrunk) {
  // 1_9's plane: between two animation poses the camera's axes are 0.9997 long, 360 m from the map's origin.
  const double at[2][3] = {{-44.0, -356.5, 83.3}, {-43.9, -356.1, 82.8}};
  const double scale[2] = {0.9997, 1.0};
  double v[2][3][4];
  for (int k = 0; k < 2; ++k) {
    double r[3][3];
    rotationMatrix(axisAngle(0.2, 1.0, -0.4, 30.0 + k), r);
    for (int i = 0; i < 3; ++i) {
      for (int j = 0; j < 3; ++j) {
        v[k][i][j] = scale[k] * r[i][j];
      }
      v[k][i][3] = -(v[k][i][0] * at[k][0] + v[k][i][1] * at[k][1] + v[k][i][2] * at[k][2]);
    }
  }
  const double w[3][4] = {{1, 0, 0, -44.5}, {0, 1, 0, -355.0}, {0, 0, 1, 82.0}};
  double d[3][4], e0[3][4], e1[3][4], moved[3][4];
  multiply(v[0], w, e0);
  multiply(v[1], w, e1);
  eyeChange(v[1], v[0], d);
  multiply(d, e0, moved);
  CHECK(sameMatrix(moved, e1, 1e-9));
  eyeChange(v[0], v[1], d);
  multiply(d, e1, moved);
  CHECK(sameMatrix(moved, e0, 1e-9));
}

TEST(blend, half_angle_cosine_is_the_cosine_of_half_the_turn_either_sign) {
  const Quat a = axisAngle(0.2, 1.0, -0.4, 30.0);
  const Quat b = axisAngle(0.2, 1.0, -0.4, 70.0);
  CHECK(near(halfAngleCos(a, b), std::cos(20.0 * kPi / 180.0), 1e-12));
  CHECK(near(halfAngleCos(a, a), 1.0, 1e-12));
  const Quat negated{-b.w, -b.x, -b.y, -b.z};  // the same rotation
  CHECK(near(halfAngleCos(a, negated), halfAngleCos(a, b), 1e-15));
  // Thresholds compare it the other way round from angles: more turn, smaller cosine.
  CHECK(halfAngleCos(a, axisAngle(0.2, 1.0, -0.4, 80.0)) < halfAngleCos(a, b));
}

TEST(blend, quaternion_product_is_the_rotations_one_after_the_other) {
  const Quat a = axisAngle(1, 0, 0, 40.0);
  const Quat b = axisAngle(0, 1, 0.5, -65.0);
  double ra[3][3], rb[3][3], rab[3][3];
  rotationMatrix(a, ra);
  rotationMatrix(b, rb);
  rotationMatrix(multiply(a, b), rab);
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) {
      const double want = ra[i][0] * rb[0][j] + ra[i][1] * rb[1][j] + ra[i][2] * rb[2][j];
      CHECK(near(rab[i][j], want, 1e-12));
    }
  }
}

TEST(blend, moved_parts_match_the_moved_matrix_taken_apart) {
  // The plan reuses the frame before's parts of a matrix, moved by the camera's change, instead of taking the moved
  // matrix apart again: both must give the same blend.
  const Quat q = axisAngle(0.3, -1.0, 0.5, 73.0);
  const double s[3] = {-1.5, 0.25, 3.0};  // mirrored, as decompose allows
  const double t[3] = {10.0, -4.0, 0.125};
  double x[3][4];
  matrix(q, s, t, x);
  double d[3][4];
  const double one[3] = {1, 1, 1};
  const double dt[3] = {0.4, -2.0, 7.5};
  const Quat turn = axisAngle(0.1, 0.9, 0.2, 11.0);
  matrix(turn, one, dt, d);
  Parts moved;
  CHECK(decompose(x, moved));
  double dr[3][3];
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) {
      dr[i][j] = d[i][j];
    }
  }
  moveParts(d, quatFromRotation(dr), moved);
  double dx[3][4];
  multiply(d, x, dx);
  Parts direct;
  CHECK(decompose(dx, direct));
  for (int i = 0; i < 3; ++i) {
    CHECK(near(moved.t[i], direct.t[i], 1e-12) && near(moved.s[i], direct.s[i], 1e-12));
  }
  CHECK(halfAngleCos(moved.q, direct.q) > 1.0 - 1e-12);
  double back[3][4];
  compose(moved, back);
  CHECK(sameMatrix(back, dx, 1e-12));
}

TEST(blend, polar_takes_the_turn_out_of_a_sum_of_rotations) {
  double a[3][3], b[3][3], sum[3][3], stretch[3][3], r[3][3];
  rotationMatrix(axisAngle(0.2, 1.0, -0.4, 100.0), a);
  rotationMatrix(axisAngle(0.2, 1.0, -0.4, 140.0), b);
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) {
      sum[i][j] = 0.5 * (a[i][j] + b[i][j]);
    }
  }
  Quat q;
  CHECK(polar(sum, q, stretch));
  CHECK(angleDegrees(q, axisAngle(0.2, 1.0, -0.4, 120.0)) < 1e-4);  // half way
  rotationMatrix(q, r);
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) {
      CHECK(near(r[i][0] * stretch[0][j] + r[i][1] * stretch[1][j] + r[i][2] * stretch[2][j], sum[i][j], 1e-9));
    }
  }
  const double flat[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 0}};
  CHECK(!polar(flat, q, stretch));
}

TEST(blend, a_screw_keeps_what_swings_round_a_point_at_its_distance) {
  // 150 degrees about the point (1, 2, 3), sliding 0.5 along the axis.
  const Quat a = axisAngle(1, 0, 0, 20.0), b = multiply(axisAngle(0, 0, 1, 150.0), a);
  const double from[3] = {3.0, 2.0, 3.0};
  const double angle = 150.0 * kPi / 180.0;
  const double to[3] = {1.0 + 2.0 * std::cos(angle), 2.0 + 2.0 * std::sin(angle), 3.5};
  const Screw screw = prepareScrew(a, from, b, to);
  Quat q;
  double t[3];
  for (const double alpha : {0.0, 0.25, 0.5, 1.0}) {
    screwAt(screw, alpha, q, t);
    CHECK(near(std::hypot(t[0] - 1.0, t[1] - 2.0), 2.0, 1e-9) && near(t[2], 3.0 + 0.5 * alpha, 1e-9));
    CHECK(angleDegrees(q, multiply(axisAngle(0, 0, 1, 150.0 * alpha), a)) < 1e-4);
  }
  for (int i = 0; i < 3; ++i) {
    CHECK(near(t[i], to[i], 1e-9));
  }
  // No turn: straight there.
  screwAt(prepareScrew(a, from, a, to), 0.5, q, t);
  CHECK(near(t[0], 0.5 * (from[0] + to[0]), 1e-12));
}

TEST(blend, bones_stay_joined_and_keep_their_length) {
  // An upper arm and a forearm, far from the model's origin, both turning a long way while the body moves.
  const double restUpper[3] = {0.2, 1.5, 0.0}, restFore[3] = {0.5, 1.5, 0.0}, hand[3] = {0.8, 1.5, 0.0};
  const auto place = [](const Quat& q, const double rest[3], const double at[3], double out[3][4]) {
    double r[3][3];
    rotationMatrix(q, r);
    for (int i = 0; i < 3; ++i) {
      for (int j = 0; j < 3; ++j) {
        out[i][j] = r[i][j];
      }
      out[i][3] = at[i] - r[i][0] * rest[0] - r[i][1] * rest[1] - r[i][2] * rest[2];
    }
  };
  const double shoulder[2][3] = {{4.0, 1.0, -9.0}, {4.3, 1.1, -9.1}};
  const Quat upper[2] = {axisAngle(0, 0, 1, -70.0), axisAngle(0.3, 0, 1, 60.0)};
  const Quat fore[2] = {axisAngle(0, 1, 1, 10.0), axisAngle(1, 0.2, 0, 120.0)};
  double m[2][2][3][4], elbow[2][3];
  for (int i = 0; i < 2; ++i) {
    place(upper[i], restUpper, shoulder[i], m[0][i]);
    transform(m[0][i], restFore, elbow[i]);
    place(fore[i], restFore, elbow[i], m[1][i]);
  }
  BoneMove bones[2];
  prepareBone(bones[0], m[0][0], shoulder[0], m[0][1], shoulder[1], -1, bones);
  prepareBone(bones[1], m[1][0], elbow[0], m[1][1], elbow[1], 0, bones);
  for (const double alpha : {0.0, 0.25, 0.5, 0.75, 1.0}) {
    Matrix now[2];
    boneAt(bones[0], nullptr, alpha, now[0]);
    boneAt(bones[1], &now[0], alpha, now[1]);
    double a[3], b[3], top[3], end[3];
    transform(now[0].m, restFore, a);
    transform(now[1].m, restFore, b);
    transform(now[0].m, restUpper, top);
    transform(now[1].m, hand, end);
    CHECK(near(std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]), 0.0, 1e-9));
    CHECK(near(std::hypot(a[0] - top[0], a[1] - top[1], a[2] - top[2]), 0.3, 1e-9));
    CHECK(near(std::hypot(end[0] - b[0], end[1] - b[1], end[2] - b[2]), 0.3, 1e-9));
    for (int i = 0; i < 3; ++i) {
      CHECK(near(top[i], shoulder[0][i] + (shoulder[1][i] - shoulder[0][i]) * alpha, 1e-9));
    }
    if (alpha == 0.0 || alpha == 1.0) {
      CHECK(sameMatrix(now[0].m, m[0][alpha == 1.0], 1e-9) && sameMatrix(now[1].m, m[1][alpha == 1.0], 1e-9));
    }
  }
}
