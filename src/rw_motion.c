#include "rw_engine.h"
#include "rw_internal.h"

int rw_valid_motion(const rw_motion *s) {
    if (!s) return 0;
    const float values[] = {s->x, s->y, s->vx, s->vy, s->push_x, s->push_y,
        s->heading, s->target_heading, s->angular_velocity, s->throttle,
        s->speed, s->acceleration, s->deceleration, s->y_scale,
        s->turn_speed, s->turn_acceleration, s->turn_lock};
    for (uint32_t i = 0; i < sizeof(values) / sizeof(values[0]); ++i)
        if (!rw_finite_game_value(values[i])) return 0;
    return s->speed >= 0.0f && s->acceleration >= 0.0f && s->deceleration >= 0.0f &&
           s->turn_speed >= 0.0f && s->turn_acceleration >= 0.0f &&
           s->inertia <= 1 && s->strafe <= 1 && s->reversing <= 1 && s->moved <= 1;
}

static void damp_velocity(rw_motion *s, float delta) {
    /* 原版这两行使用 binary64 常量 0.05；不能改成全 float。 */
    s->vx = (float)((double)s->vx - (double)s->vx * 0.05 * (double)delta);
    s->vy = (float)((double)s->vy - (double)s->vy * 0.05 * (double)delta);
}

int32_t rw_motion_integrate(rw_motion *state, float delta, rw_vec2 *candidate) {
    if (!rw_valid_motion(state) || !rw_finite_game_value(delta) || delta < 0.0f)
        return RW_INVALID;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    rw_motion s = *state;
    s.moved = 0;
    if (s.turn_lock > 0.0f) s.turn_lock = rw_approach_zero(s.turn_lock, delta);
    int drifting = s.vx != 0.0f || s.vy != 0.0f;
    if (s.throttle != 0.0f || drifting) {
        float angle = s.strafe ? s.target_heading : s.heading;
        if (!s.inertia) {
            float distance = s.speed * s.throttle * delta;
            s.x += rw_cos_deg(angle) * distance;
            s.y += rw_sin_deg(angle) * distance * s.y_scale;
            if (drifting) {
                s.x += s.vx * delta;
                s.y += s.vy * delta * s.y_scale;
                if (rw_distance_sq(0, 0, s.vx, s.vy) > s.speed * s.speed)
                    damp_velocity(&s, delta);
                float step = 0.5f * s.speed * delta;
                s.vx = rw_approach(s.vx, 0.0f, step);
                s.vy = rw_approach(s.vy, 0.0f, step);
            }
        } else {
            float accel, target_x, target_y;
            if (s.throttle != 0.0f) {
                accel = s.acceleration * 1.41f;
                target_x = rw_cos_deg(angle) * s.speed * s.throttle;
                target_y = rw_sin_deg(angle) * s.speed * s.throttle;
            } else {
                accel = s.deceleration * 1.41f;
                target_x = target_y = 0.0f;
            }
            float error_sq = rw_distance_sq(s.vx, s.vy, target_x, target_y);
            if (error_sq > s.speed * s.speed) damp_velocity(&s, delta);
            float step = accel * delta;
            if (error_sq < step * step) {
                s.vx = target_x;
                s.vy = target_y;
            } else {
                float direction = rw_bearing(s.vx, s.vy, target_x, target_y);
                s.vx += rw_cos_deg(direction) * step;
                s.vy += rw_sin_deg(direction) * step;
            }
            s.x += s.vx * delta;
            s.y += s.vy * delta * s.y_scale;
        }
        s.moved = 1;
    }
    if (s.push_x != 0.0f || s.push_y != 0.0f) {
        s.x += rw_clamp(s.push_x, -9.0f, 9.0f);
        s.y += rw_clamp(s.push_y, -9.0f, 9.0f);
        s.push_x = s.push_y = 0.0f;
        s.moved = 1;
    }
    /* 世界在地形检测后提交候选位置；挂载单位则只消费推开并更新速度。 */
    rw_vec2 destination = {s.x, s.y};
    if (candidate) { s.x = state->x; s.y = state->y; }
    if (!rw_valid_motion(&s)) return RW_INVALID;
    if (candidate) *candidate = destination;
    *state = s;
    return RW_OK;
}

int32_t rw_motion_step(rw_motion *state, float delta) {
    return rw_motion_integrate(state, delta, NULL);
}

int32_t rw_motion_turn(rw_motion *state, float target, float delta,
                       uint32_t allow_reverse, uint32_t reverse_if_large,
                       float *remaining_angle, uint32_t *reverse_changed) {
    if (!rw_valid_motion(state) || !remaining_angle || !reverse_changed ||
        !rw_finite_game_value(target) || !rw_finite_game_value(delta) || delta < 0.0f ||
        allow_reverse > 1 || reverse_if_large > 1) return RW_INVALID;
    if (rw_ranges_overlap(state, sizeof(*state), remaining_angle, sizeof(*remaining_angle)) ||
        rw_ranges_overlap(state, sizeof(*state), reverse_changed, sizeof(*reverse_changed)) ||
        rw_ranges_overlap(remaining_angle, sizeof(*remaining_angle), reverse_changed, sizeof(*reverse_changed)))
        return RW_INVALID;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    rw_motion s = *state;
    uint32_t previous_reverse = s.reversing;
    s.target_heading = target;
    float angle = 0.0f;
    if (rw_abs(s.heading - target) < 0.01f) {
        if (allow_reverse && s.reversing) s.reversing = 0;
    } else {
        angle = rw_angle_delta(s.heading, target, 360.0f);
        if (allow_reverse) {
            if (reverse_if_large && rw_abs(angle) > 100.0f) {
                angle = rw_angle_delta(s.heading, target + 180.0f, 360.0f);
                s.reversing = 1;
            } else if (s.reversing) s.reversing = 0;
        }
        if (rw_abs(angle) < 0.01f) angle = 0.0f;
        else if (s.turn_lock <= 0.0f) {
            float direction = angle > 0.0f ? 1.0f : -1.0f;
            float change;
            if (s.turn_acceleration <= 0.0f) {
                change = direction * s.turn_speed * delta;
                if (rw_abs(change) > rw_abs(angle)) change = angle;
            } else {
                float braking = rw_abs(s.angular_velocity) / s.turn_acceleration;
                float speed = rw_abs(angle) < braking ? s.turn_acceleration : s.turn_speed;
                s.angular_velocity = rw_approach(s.angular_velocity, direction * speed,
                                                 s.turn_acceleration * delta);
                change = s.angular_velocity * delta;
                if (rw_abs(change) > rw_abs(angle)) {
                    s.angular_velocity = 0.0f;
                    change = angle;
                }
            }
            s.heading += change;
            /* 这里只修正一圈，与原版旋转增量入口相同。 */
            if (s.heading > 180.0f) s.heading -= 360.0f;
            if (s.heading < -180.0f) s.heading += 360.0f;
        }
    }
    if (!rw_valid_motion(&s)) return RW_INVALID;
    *state = s;
    *remaining_angle = angle;
    *reverse_changed = previous_reverse != s.reversing;
    return RW_OK;
}
