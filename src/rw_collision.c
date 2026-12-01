#include "rw_engine.h"
#include "rw_internal.h"

int rw_valid_body(const rw_body *b) {
    if (!b || b->id == 0) return 0;
    const float values[] = {b->x, b->y, b->push_x, b->push_y, b->radius,
                           b->mass, b->formation_age, b->moving_time};
    for (uint32_t i = 0; i < sizeof(values) / sizeof(values[0]); ++i)
        if (!rw_finite_game_value(values[i])) return 0;
    return b->mass > 0.0f && b->push_divisor >= 0 && b->mobile <= 1 &&
           b->orderable <= 1 && b->leader_priority <= 1 && b->handles_collision <= 1 &&
           (!b->mobile || b->orderable);
}

static int eligible(const rw_body *a, const rw_body *b) {
    return a->id != b->id && a->layer != -1 && a->layer == b->layer &&
           a->excluded_id != b->id && b->excluded_id != a->id;
}

static int valid_neighbors(const rw_neighbors *list) {
    if (!list || list->count > RW_NEIGHBOR_CAPACITY) return 0;
    for (uint32_t i = 0; i < RW_NEIGHBOR_CAPACITY; ++i)
        if (!isfinite(list->scores[i]) || list->scores[i] < 0.0f ||
            (i < list->count && list->ids[i] == 0)) return 0;
    return 1;
}

static float body_distance(const rw_body *a, const rw_body *b) {
    return rw_distance_sq(a->x + a->push_x, a->y + a->push_y,
                          b->x + b->push_x, b->y + b->push_y);
}

static float mass_share(const rw_body *a, const rw_body *b) {
    float ma = a->mass, mb = b->mass;
    if (a->team == b->team && b->orderable) {
        float factor = a->formation_age > 200.0f || b->formation_age > 200.0f ? 5.0f : 1.7f;
        int related = 0;
        if (a->leader_id == b->id) { mb *= factor; related = 1; }
        if (b->leader_id == a->id) { ma *= factor; related = 1; }
        if (!related) {
            if (a->leader_priority && b->leader_id != 0) ma *= factor;
            else if (b->leader_priority && a->leader_id != 0) mb *= factor;
            else if (a->moving_time == 0.0f && b->moving_time != 0.0f) ma *= factor;
            else if (b->moving_time == 0.0f && a->moving_time != 0.0f) mb *= factor;
        }
    }
    return b->mobile ? ma / (ma + mb) : 0.0f;
}

int32_t rw_collision_pair(rw_body *a, rw_body *b, float delta, int32_t tick) {
    if (!rw_valid_body(a) || !rw_valid_body(b) || !a->orderable ||
        !rw_finite_game_value(delta) || delta < 0.0f) return RW_INVALID;
    if (a != b && rw_ranges_overlap(a, sizeof(*a), b, sizeof(*b))) return RW_INVALID;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    if (!eligible(a, b)) return 0;
    float distance_sq = body_distance(a, b);
    float radius = a->radius + b->radius;
    /* 贴合不推开；负半径和仍按原版先平方再比较。 */
    if (!(distance_sq < radius * radius) || b->handles_collision || a->handles_collision)
        return 0;
    float angle = rw_bearing(a->x + a->push_x, a->y + a->push_y,
                             b->x + b->push_x, b->y + b->push_y);
    float penetration = radius - rw_sqrt(distance_sq) + 0.001f;
    if (penetration <= 0.0f) return 0;
    int32_t divisor = a->push_divisor > b->push_divisor ? a->push_divisor : b->push_divisor;
    if (divisor != 0) {
        float step = penetration / (float)divisor * delta;
        if (step > penetration) step = penetration;
        penetration = step;
    }
    penetration *= 0.95f;
    if (penetration > 1.0f) penetration *= 0.7f;
    if (penetration > 3.0f) penetration = 3.0f + (penetration - 3.0f) * 0.7f;
    if (penetration > 6.0f) penetration = 6.0f + (penetration - 6.0f) * 0.7f;
    if (penetration > 10.0f) penetration = 10.0f + (penetration - 10.0f) * 0.7f;
    float share = mass_share(a, b);
    float cos_angle = rw_cos_deg(angle), sin_angle = rw_sin_deg(angle);
    rw_body next_a = *a, next_b = *b;
    if (b->mobile) {
        float push = penetration * share;
        next_b.push_x += cos_angle * push;
        next_b.push_y += sin_angle * push;
    }
    float push = penetration * (1.0f - share);
    next_a.push_x -= cos_angle * push;
    next_a.push_y -= sin_angle * push;
    next_a.last_contact = b->id;
    next_a.last_contact_tick = tick;
    if (b->orderable) {
        next_b.last_contact = a->id;
        next_b.last_contact_tick = tick;
    }
    if (!rw_valid_body(&next_a) || !rw_valid_body(&next_b)) return RW_INVALID;
    *a = next_a;
    *b = next_b;
    return 1;
}

int32_t rw_collision_collect(rw_neighbors *list, const rw_body *a,
                              const rw_body *b, const rw_neighbors *other) {
    if (!valid_neighbors(list) || !rw_valid_body(a) || !rw_valid_body(b) ||
        !a->orderable || (other && !valid_neighbors(other))) return RW_INVALID;
    if (rw_ranges_overlap(list, sizeof(*list), a, sizeof(*a)) ||
        rw_ranges_overlap(list, sizeof(*list), b, sizeof(*b)) ||
        (other && rw_ranges_overlap(list, sizeof(*list), other, sizeof(*other)))) return RW_INVALID;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    if (!eligible(a, b)) return 0;
    if (b->orderable && other)
        for (uint32_t i = 0; i < other->count; ++i)
            if (other->ids[i] == a->id) return 0;
    float score = body_distance(a, b);
    float radius = a->radius + b->radius;
    if (score < radius * radius) score = 0.0f;
    uint32_t insertion = 0;
    while (insertion < list->count && !(score < list->scores[insertion])) ++insertion;
    if (insertion == RW_NEIGHBOR_CAPACITY) return 0;
    if (list->count < RW_NEIGHBOR_CAPACITY) ++list->count;
    for (uint32_t i = list->count - 1; i > insertion; --i)
        list->ids[i] = list->ids[i - 1];
    /* 原版仅移动候选引用，没有平移 score；兼容实现必须保留这一行为。 */
    list->ids[insertion] = b->id;
    list->scores[insertion] = score;
    return 1;
}
