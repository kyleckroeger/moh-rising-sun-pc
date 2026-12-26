/* What newlib's own maths sources (extern/decomp/src/newlib/libm) need of math.h, with the port's names for the
 * functions (pc/newlib_math.h) so that they stand beside the host's. */
#pragma once
#include <machine/ieeefp.h>
#include <pc/newlib_math_names.h>
#define NEWLIB_LOCAL(type, name, ...) type pcNl_##name(__VA_ARGS__);
#ifdef __cplusplus
extern "C" {
#endif
NEWLIB_LOCAL(double, fabs, double)
NEWLIB_LOCAL(double, sqrt, double)
NEWLIB_LOCAL(double, scalbn, double, int)
NEWLIB_LOCAL(double, copysign, double, double)
NEWLIB_LOCAL(int, finite, double)
NEWLIB_LOCAL(float, fabsf, float)
NEWLIB_LOCAL(float, sqrtf, float)
NEWLIB_LOCAL(float, scalbnf, float, int)
NEWLIB_LOCAL(float, copysignf, float, float)
#ifdef __cplusplus
}
#endif
#define ceil pcNl_ceil
#define fabs pcNl_fabs
#define sqrt pcNl_sqrt
#define scalbn pcNl_scalbn
#define copysign pcNl_copysign
#define finite pcNl_finite
#define fabsf pcNl_fabsf
#define sqrtf pcNl_sqrtf
#define scalbnf pcNl_scalbnf
#define copysignf pcNl_copysignf
#define __ieee754_acos acos
#define __ieee754_acosf acosf
#define __ieee754_asin asin
#define __ieee754_asinf asinf
#define __ieee754_atan2 atan2
#define __ieee754_atan2f atan2f
#define __ieee754_exp exp
#define __ieee754_fmod fmod
#define __ieee754_fmodf fmodf
#define __ieee754_log log
#define __ieee754_log10 log10
#define __ieee754_pow pow
#define __ieee754_powf powf
#define __ieee754_sqrt sqrt
#define __ieee754_sqrtf sqrtf
