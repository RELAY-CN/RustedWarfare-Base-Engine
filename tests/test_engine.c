#include "rw_engine.h"
#include <fenv.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__SSE__) || defined(_M_X64)
#include <xmmintrin.h>
#endif

/* 不用 assert：Release/NDEBUG 下也必须执行并验证契约。 */
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "failed line %d: %s\n", __LINE__, #condition); exit(1); \
} } while (0)

int main(void) {
    CHECK(rw_check_float_environment() == RW_OK);
    rw_motion driving = {.inertia=1,.reversing=1,.y_scale=1};
    rw_drive_input steering = {.reverse_speed=0.6f,.bearing_y_scale=1};
    uint32_t arrived = 9;
    CHECK(rw_motion_drive(&driving,&steering,1,&arrived) == RW_OK);
    CHECK(rw_float_bits(driving.throttle) == 0x80000000u && !arrived);
    rw_motion saved_driver = driving;
    steering.flags = 128;
    CHECK(rw_motion_drive(&driving,&steering,1,&arrived) == RW_INVALID);
    CHECK(memcmp(&saved_driver,&driving,sizeof(driving)) == 0 && !arrived);
    CHECK(rw_abi_version() == 1 && rw_motion_size() == sizeof(rw_motion));
    CHECK(rw_body_size() == sizeof(rw_body));
    CHECK(rw_float_bits(rw_abs(-0.0f)) == 0x80000000u);
    CHECK(rw_float_bits(rw_abs(rw_float_from_bits(0x80000001u))) == 1u);
    CHECK(rw_float_bits(rw_abs(-1.0f)) == 0x3f800000u);
    CHECK(rw_float_bits(rw_sin_deg(0)) == 0x39c90fdbu);
    CHECK(rw_java_int(INFINITY) == INT32_MAX && rw_java_int(-INFINITY) == INT32_MIN);
    CHECK(rw_java_int(NAN) == 0 && rw_floor_int(-1) == -2);
    CHECK(rw_angle_delta(0, 180, 360) == 180);
    CHECK(rw_angle_delta(0, -180, 360) == -180);
    rw_vec2 a = {0,0}, b = {2,2}, c = {0,2}, d = {2,0};
    CHECK(rw_segments_intersect(a,b,c,d) == 1);
    CHECK(rw_segments_intersect(a,b,a,b) == 0);
    rw_body first = {.radius=10, .mass=3000, .id=1, .layer=1, .mobile=1, .orderable=1};
    rw_body second = first;
    second.id = 2;
    second.x = 20;
    CHECK(rw_collision_pair(&first, &second, 1, 42) == 0);
    second.x = 12;
    CHECK(rw_collision_pair(&first, &second, 1, 42) == 1);
    CHECK(rw_float_bits(first.push_x) == 0xc013fb9eu);
    CHECK(rw_float_bits(first.push_y) == 0xba687374u);
    CHECK(rw_float_bits(second.push_x) == 0x4013fb9eu);
    CHECK(first.last_contact == 2 && second.last_contact_tick == 42);
    rw_body before = first;
    CHECK(rw_collision_pair(&first, &second, -1, 42) == RW_INVALID);
    CHECK(memcmp(&before, &first, sizeof first) == 0);
    CHECK(rw_collision_pair(&first, &first, 1, 42) == 0);
    CHECK(rw_collision_pair(NULL, &second, 1, 42) == RW_INVALID);
    rw_body other_before = second;
    second.mass = 0;
    CHECK(rw_collision_pair(&first, &second, 1, 42) == RW_INVALID);
    CHECK(memcmp(&before, &first, sizeof first) == 0 && second.mass == 0);
    second = other_before;
    second.id = first.id;
    CHECK(rw_collision_pair(&first, &second, 1, 42) == 0);
    second = other_before;
    first.radius = second.radius = -10;
    CHECK(rw_collision_pair(&first, &second, 1, 42) == 0);
    first = before; second = other_before;
    rw_neighbors list = {0};
    CHECK(rw_collision_collect(&list, &first, &second, NULL) == 1);
    CHECK(list.count == 1 && list.ids[0] == 2 && list.scores[0] == 0);
    rw_neighbors reciprocal = {.count=1, .ids={1}};
    CHECK(rw_collision_collect(&list, &first, &second, &reciprocal) == 0);
    rw_neighbors list_before = list;
    list.count = RW_NEIGHBOR_CAPACITY + 1;
    CHECK(rw_collision_collect(&list, &first, &second, NULL) == RW_INVALID);
    CHECK(list.count == RW_NEIGHBOR_CAPACITY + 1 && list.ids[0] == list_before.ids[0]);
    list = list_before;
    list.scores[0] = NAN;
    list_before = list;
    CHECK(rw_collision_collect(&list, &first, &second, NULL) == RW_INVALID);
    CHECK(memcmp(&list_before, &list, sizeof list) == 0);
    list = (rw_neighbors){0};
    CHECK(rw_collision_collect(&list, &first, &second, &list) == RW_INVALID);
    rw_motion state = {.speed=2, .y_scale=1, .throttle=1, .heading=45};
    CHECK(rw_motion_step(&state, 1) == RW_OK);
    CHECK(rw_float_bits(state.x) == 0x3fb4f32du && rw_float_bits(state.y) == 0x3fb516b8u);
    state = (rw_motion){.push_x=100, .push_y=-100, .y_scale=1};
    CHECK(rw_motion_step(&state, 0) == RW_OK);
    CHECK(state.x == 9 && state.y == -9 && state.push_x == 0 && state.moved == 1);
    rw_motion snapshot = state;
    CHECK(rw_motion_step(&state, NAN) == RW_INVALID);
    CHECK(memcmp(&snapshot, &state, sizeof state) == 0);
    float angle = 123;
    uint32_t changed = 456;
    CHECK(rw_motion_turn(&state, 90, 1, 2, 0, &angle, &changed) == RW_INVALID);
    CHECK(angle == 123 && changed == 456 && memcmp(&snapshot, &state, sizeof state) == 0);
    CHECK(rw_motion_turn(&state, 90, 1, 0, 0, &state.heading, &changed) == RW_INVALID);
    CHECK(changed == 456 && memcmp(&snapshot, &state, sizeof state) == 0);
    const float constant_turn[] = {-1.0f, -2.5f, -0.0f};
    for (size_t i=0;i<sizeof constant_turn/sizeof constant_turn[0];++i) {
        state = (rw_motion){.turn_speed=5,.turn_acceleration=constant_turn[i],.angular_velocity=7};
        CHECK(rw_motion_turn(&state, 90, 2, 0, 0, &angle, &changed) == RW_OK);
        CHECK(state.heading == 10 && state.angular_velocity == 7 && angle == 90 && !changed);
        CHECK(rw_motion_turn(&state, 11, 2, 0, 0, &angle, &changed) == RW_OK);
        CHECK(state.heading == 11 && state.angular_velocity == 7 && angle == 1 && !changed);
    }
    const float invalid_turn[] = {NAN, INFINITY, -INFINITY, -1000001.0f};
    for (size_t i=0;i<sizeof invalid_turn/sizeof invalid_turn[0];++i) {
        state.turn_acceleration = invalid_turn[i];
        snapshot = state;
        CHECK(rw_motion_turn(&state, 90, 1, 0, 0, &angle, &changed) == RW_INVALID);
        CHECK(angle == 1 && !changed && memcmp(&snapshot, &state, sizeof state) == 0);
    }
    state = (rw_motion){.x=1000000, .speed=100, .throttle=1, .y_scale=1};
    snapshot = state;
    CHECK(rw_motion_step(&state, 1) == RW_INVALID);
    CHECK(memcmp(&snapshot, &state, sizeof state) == 0);
    CHECK(fesetround(FE_DOWNWARD) == 0);
    CHECK(rw_check_float_environment() == RW_FLOAT_ENV);
    CHECK(rw_motion_step(&state, 1) == RW_FLOAT_ENV);
    CHECK(memcmp(&snapshot, &state, sizeof state) == 0);
    CHECK(fesetround(FE_TONEAREST) == 0);
#if defined(__SSE__) || defined(_M_X64)
    unsigned int mxcsr = _mm_getcsr();
    _mm_setcsr(mxcsr | 0x8000u); /* FTZ：输出 subnormal 必须被检测到。 */
    CHECK(rw_check_float_environment() == RW_FLOAT_ENV);
    _mm_setcsr(mxcsr | 0x0040u); /* DAZ：输入 subnormal 必须被检测到。 */
    CHECK(rw_check_float_environment() == RW_FLOAT_ENV);
    _mm_setcsr(mxcsr);
#endif
    puts("C contract checks passed");
    return 0;
}
