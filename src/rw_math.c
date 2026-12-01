#include "rw_engine.h"
#include <float.h>
#include <fenv.h>
#include <limits.h>
#include <math.h>
#include <string.h>

#if defined(__FAST_MATH__)
#error "rw_engine requires strict floating point (no fast-math)"
#endif
_Static_assert(sizeof(float) == 4 && FLT_RADIX == 2 && FLT_MANT_DIG == 24 &&
               FLT_MIN_EXP == -125 && FLT_MAX_EXP == 128,
               "IEEE-754 binary32 is required");
_Static_assert(sizeof(double) == 8 && DBL_MANT_DIG == 53 &&
               DBL_MIN_EXP == -1021 && DBL_MAX_EXP == 1024, "binary64 is required");
_Static_assert(FLT_EVAL_METHOD == 0, "excess floating precision is unsupported");
_Static_assert(sizeof(rw_motion) == 84, "motion ABI changed");
_Static_assert(sizeof(rw_body) == 80, "body ABI changed");
_Static_assert(sizeof(rw_neighbors) == 84 && sizeof(rw_vec2) == 8, "geometry ABI changed");
_Static_assert(_Alignof(rw_motion) == 4 && _Alignof(rw_body) == 4 &&
               _Alignof(rw_neighbors) == 4 && _Alignof(rw_vec2) == 4, "ABI alignment changed");

#include "rw_tables.inc"

uint32_t rw_abi_version(void) { return RW_ABI_VERSION; }
uint32_t rw_motion_size(void) { return (uint32_t)sizeof(rw_motion); }
uint32_t rw_body_size(void) { return (uint32_t)sizeof(rw_body); }
uint32_t rw_float_bits(float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}
float rw_float_from_bits(uint32_t bits) {
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

int32_t rw_check_float_environment(void) {
    volatile float smallest_normal = 0x1p-126f;
    volatile float half = smallest_normal * 0.5f;
    volatile float restored = half * 2.0f;
    /* 同时检测 FTZ 和 DAZ；不修改调用方的线程浮点环境。 */
    return fegetround() == FE_TONEAREST && half != 0.0f && restored == smallest_normal
           ? RW_OK : RW_FLOAT_ENV;
}

int32_t rw_java_int(float value) {
    if (isnan(value)) return 0;
    if (value >= 0x1p31f) return INT32_MAX;
    if (value <= -0x1p31f) return INT32_MIN;
    return (int32_t)value;
}

int32_t rw_floor_int(float value) {
    if (value > 0.0f) return rw_java_int(value);
    if (value < 0.0f) {
        int32_t result = rw_java_int(value);
        /* 原版对负整数也减一；Java int 的回绕必须显式保留。 */
        return result == INT32_MIN ? INT32_MAX : result - 1;
    }
    return 0;
}

float rw_sin_deg(float angle) {
    return rw_sin_table[(uint32_t)rw_java_int(angle * 22.755556f) & 8191u];
}
float rw_cos_deg(float angle) {
    return rw_cos_table[(uint32_t)rw_java_int(angle * 22.755556f) & 8191u];
}
float rw_sqrt(float value) { return (float)sqrt((double)value); }
float rw_abs(float value) {
    uint32_t raw = rw_float_bits(value);
    uint32_t magnitude = raw & UINT32_C(0x7fffffff);
    /* MSVC /fp:strict 仍会把条件取负折叠为 fabs，丢失 -0。
     * 显式保留零与 NaN 的原始位，其他数仅清除符号位。 */
    return rw_float_from_bits(magnitude != 0 && magnitude <= UINT32_C(0x7f800000)
                              ? magnitude : raw);
}

static int32_t atan_index(float numerator, float denominator, float scale) {
    float ratio = scale * numerator / denominator;
    double index = (double)ratio + 0.5;
    if (isnan(index)) return 0;
    if (index >= 1025.0 || index <= -1.0) return -1;
    return (int32_t)index;
}

float rw_atan2(float y, float x) {
    int32_t index;
    uint32_t octant;
    if (x >= 0.0f) {
        if (y >= 0.0f) {
            if (x >= y) { index = atan_index(y, x, 1024.0f); octant = 0; }
            else { index = atan_index(x, y, 1024.0f); octant = 1; }
        } else {
            if (x >= -y) { index = atan_index(y, x, -1024.0f); octant = 2; }
            else { index = atan_index(x, y, -1024.0f); octant = 3; }
        }
    } else if (y >= 0.0f) {
        if (-x >= y) { index = atan_index(y, x, -1024.0f); octant = 4; }
        else { index = atan_index(x, y, -1024.0f); octant = 5; }
    } else {
        if (x <= y) { index = atan_index(y, x, 1024.0f); octant = 6; }
        else { index = atan_index(x, y, 1024.0f); octant = 7; }
    }
    /* 仅超出有限游戏坐标域时触发；该 libm 路径不作跨平台位级保证。 */
    if (index < 0) return (float)atan2((double)y, (double)x);
    float a = rw_atan_table[index];
    switch (octant) {
    case 0: return a;
    case 1: return 1.5707964f - a;
    case 2: return -a;
    case 3: return a - 1.5707964f;
    case 4: return 3.1415927f - a;
    case 5: return a + 1.5707964f;
    case 6: return a - 3.1415927f;
    default: return -1.5707964f - a;
    }
}

float rw_approach_zero(float value, float step) {
    if (value > step) return value - step;
    if (value < -step) return value + step;
    return 0.0f;
}
float rw_approach(float value, float target, float step) {
    if (value > target + step) return value - step;
    if (value < target - step) return value + step;
    return target;
}
float rw_clamp(float value, float lower, float upper) {
    if (value > upper) return upper;
    if (value < lower) return lower;
    return value;
}
float rw_angle_delta(float current, float target, float limit) {
    float delta = fmodf(target, 360.0f) - fmodf(current, 360.0f);
    if (delta > 180.0f) delta -= 360.0f;
    if (delta < -180.0f) delta += 360.0f;
    if (delta > limit) return limit;
    if (delta < -limit) return -limit;
    return delta;
}
float rw_distance_sq(float ax, float ay, float bx, float by) {
    float dx = ax - bx, dy = ay - by;
    return dx * dx + dy * dy;
}
float rw_distance(float ax, float ay, float bx, float by) {
    return rw_sqrt(rw_distance_sq(ax, ay, bx, by));
}
float rw_bearing(float ax, float ay, float bx, float by) {
    return rw_atan2(by - ay, bx - ax) * 57.29578f;
}
float rw_lerp(float a, float b, float t) { return a + (b - a) * t; }

int32_t rw_segments_intersect(rw_vec2 a, rw_vec2 b, rw_vec2 c, rw_vec2 d) {
    float divisor = (d.y - c.y) * (b.x - a.x) - (d.x - c.x) * (b.y - a.y);
    float first = (d.x - c.x) * (a.y - c.y) - (d.y - c.y) * (a.x - c.x);
    float second = (b.x - a.x) * (a.y - c.y) - (b.y - a.y) * (a.x - c.x);
    /* 共线线段在原版中返回 false，包括重合线段。 */
    if (divisor == 0.0f) return 0;
    first /= divisor;
    second /= divisor;
    return first >= 0.0f && first <= 1.0f && second >= 0.0f && second <= 1.0f;
}
