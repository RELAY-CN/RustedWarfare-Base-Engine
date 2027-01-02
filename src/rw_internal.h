#ifndef RW_INTERNAL_H
#define RW_INTERNAL_H
#include "rw_engine.h"
#include "rw_combat.h"
#include <math.h>
#include <stddef.h>
#include <stdint.h>

int rw_valid_motion(const rw_motion *state);
int32_t rw_motion_integrate(rw_motion *state, float delta, rw_vec2 *candidate, int advance_lock);
int32_t rw_drive_stage(rw_motion *state, const rw_drive_input *input, float delta,
                       uint32_t *reached, uint32_t *advancing);
int rw_valid_body(const rw_body *body);
int rw_valid_health(const rw_health_state *state);
int rw_valid_turret_motion(const rw_turret_motion *state);
int rw_valid_weapon(const rw_weapon_state *weapon);
int rw_valid_ammo(const rw_weapon_ammo *ammo);
int rw_valid_weapon_area(const rw_weapon_area *area);
int32_t rw_projectile_move(rw_projectile_state *projectile, rw_projectile_flight *flight, rw_vec2 destination,
                           float height, float target_radius, float shield, int building, int instant, float delta, int *hit);

/* 明确支持域避免无穷循环/中间值溢出；拒绝时公共操作不产生部分修改。 */
static inline int rw_finite_game_value(float value) {
    return isfinite(value) && value >= -1000000.0f && value <= 1000000.0f;
}

/* 指针必须指向有效对象；差值比较避免地址加法溢出及无关指针的关系比较。 */
static inline int rw_ranges_overlap(const void *a, size_t asize, const void *b, size_t bsize) {
    uintptr_t x = (uintptr_t)a, y = (uintptr_t)b;
    return x <= y ? y - x < asize : x - y < bsize;
}
#endif
