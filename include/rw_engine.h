#ifndef RW_ENGINE_H
#define RW_ENGINE_H

#include <stdint.h>

#if defined(_WIN32) && defined(RW_BUILD_SHARED)
#define RW_API __declspec(dllexport)
#elif defined(_WIN32) && defined(RW_USE_SHARED)
#define RW_API __declspec(dllimport)
#elif defined(__GNUC__)
#define RW_API __attribute__((visibility("default")))
#else
#define RW_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define RW_ABI_VERSION 1u
#define RW_NEIGHBOR_CAPACITY 10u

/* ABI 只使用 32 位标量；没有跨语言 bool、指针所有权或隐式全局世界。 */
enum rw_status { RW_OK = 0, RW_INVALID = -1, RW_FLOAT_ENV = -2 };

typedef struct rw_motion {
    float x, y, vx, vy, push_x, push_y;
    float heading, target_heading, angular_velocity, throttle;
    float speed, acceleration, deceleration, y_scale;
    float turn_speed, turn_acceleration, turn_lock;
    uint32_t reversing, inertia, strafe, moved;
} rw_motion;

typedef struct rw_body {
    float x, y, push_x, push_y, radius, mass, formation_age, moving_time;
    uint32_t id;
    int32_t layer, team;
    uint32_t excluded_id, leader_id, leader_priority, mobile, orderable;
    int32_t push_divisor;
    uint32_t handles_collision, last_contact;
    int32_t last_contact_tick;
} rw_body;

typedef struct rw_neighbors {
    uint32_t count;
    uint32_t ids[RW_NEIGHBOR_CAPACITY];
    float scores[RW_NEIGHBOR_CAPACITY];
} rw_neighbors;

typedef struct rw_vec2 { float x, y; } rw_vec2;

/* 航点跟随阶段的输入。目标可以是当前航点或编队临时指定的世界坐标。 */
enum rw_drive_flags {
    RW_DRIVE_TARGET = 1u, RW_DRIVE_FORMATION_LEADER = 2u, RW_DRIVE_HAS_LEADER = 4u,
    RW_DRIVE_CLOSE_FORMATION = 8u, RW_DRIVE_ALIGN_FIRST = 16u,
    RW_DRIVE_AIM_STRAFE = 32u, RW_DRIVE_CONTACT_REACHED = 64u
};
typedef struct rw_drive_input {
    rw_vec2 target;
    float reverse_speed, bearing_y_scale;
    uint32_t remaining_nodes, formation_size, flags;
} rw_drive_input;

RW_API uint32_t rw_abi_version(void);
RW_API uint32_t rw_motion_size(void);
RW_API uint32_t rw_body_size(void);
RW_API int32_t rw_check_float_environment(void);
RW_API uint32_t rw_float_bits(float value);
RW_API float rw_float_from_bits(uint32_t bits);

/* 标量接口保留 Java 浮点比较语义，包括 -0；有效域见 docs/compatibility.md。 */
RW_API float rw_sin_deg(float angle);
RW_API float rw_cos_deg(float angle);
RW_API float rw_sqrt(float value);
RW_API float rw_atan2(float y, float x);
RW_API float rw_abs(float value);
RW_API float rw_approach_zero(float value, float step);
RW_API float rw_approach(float value, float target, float step);
RW_API float rw_clamp(float value, float lower, float upper);
RW_API float rw_angle_delta(float current, float target, float limit);
RW_API float rw_distance_sq(float ax, float ay, float bx, float by);
RW_API float rw_distance(float ax, float ay, float bx, float by);
RW_API float rw_bearing(float ax, float ay, float bx, float by);
RW_API float rw_lerp(float a, float b, float t);
RW_API int32_t rw_java_int(float value);
RW_API int32_t rw_floor_int(float value);
RW_API int32_t rw_segments_intersect(rw_vec2 a, rw_vec2 b, rw_vec2 c, rw_vec2 d);

/* 空地运动学：调用者提供速度/目标方向，碰撞偏移在移动时限幅并消费。 */
RW_API int32_t rw_motion_step(rw_motion *state, float delta);
/* 返回原版转向前的角差；reverse_changed 通知宿主处理炮塔锁定等附属状态。
 * 三个可写对象必须互不重叠；失败时包括两个输出参数在内均保持不变。 */
RW_API int32_t rw_motion_turn(rw_motion *state, float target, float delta,
                            uint32_t allow_reverse, uint32_t reverse_if_large,
                            float *remaining_angle, uint32_t *reverse_changed);
/* 在转向锁计时之后、位置积分之前调用。reached 指示本帧的到点条件。 */
RW_API int32_t rw_motion_drive(rw_motion *state, const rw_drive_input *input, float delta,
                              uint32_t *reached);

/* 成功返回是否发生推开/入表（0 或 1）；错误返回负值且不修改状态。 */
RW_API int32_t rw_collision_pair(rw_body *a, rw_body *b, float delta, int32_t tick);
/* list/other 从全零初始化，count <= 10；list 不得与任何输入对象重叠。
 * 所有 scores 均须初始化、有限且非负，有效 ids 非零；插入后不重排 score。 */
RW_API int32_t rw_collision_collect(rw_neighbors *list, const rw_body *a,
                                   const rw_body *b, const rw_neighbors *other);

#ifdef __cplusplus
}
#endif
#endif
