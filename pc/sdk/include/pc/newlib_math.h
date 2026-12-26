#ifndef PC_NEWLIB_MATH_H
#define PC_NEWLIB_MATH_H

/* The game's C library is Newlib, whose maths round the last bit their own way, and movement and collision amplify
 * it. These are Newlib's functions, built from the decomp's copy of its sources (pc/sdk/CMakeLists.txt) and checked
 * against the original's machine code (tests/newlib_math_tests.cpp). pc/game_prelude.h gives
 * game code these under the standard names.
 *
 * sqrt, sqrtf, fabs, fabsf and ceil stay the host's: they are exact in both. */

#ifdef __cplusplus
extern "C" {
#endif
double pcNl_acos(double x);
double pcNl_asin(double x);
double pcNl_exp(double x);
double pcNl_log(double x);
double pcNl_log10(double x);
double pcNl_atan(double x);
double pcNl_ceil(double x);
double pcNl_cos(double x);
double pcNl_floor(double x);
double pcNl_sin(double x);
double pcNl_tan(double x);
double pcNl_atan2(double a, double b);
double pcNl_fmod(double a, double b);
double pcNl_pow(double a, double b);
double pcNl_frexp(double x, int* e);
double pcNl_ldexp(double x, int e);
float pcNl_acosf(float x);
float pcNl_asinf(float x);
float pcNl_atanf(float x);
float pcNl_cosf(float x);
float pcNl_floorf(float x);
float pcNl_sinf(float x);
float pcNl_tanf(float x);
float pcNl_atan2f(float a, float b);
float pcNl_fmodf(float a, float b);
float pcNl_powf(float a, float b);
#ifdef __cplusplus
}
#endif

#endif
