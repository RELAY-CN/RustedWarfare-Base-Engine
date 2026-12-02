#include "rw_formation_internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static rw_group_member *choose_leader(rw_group_member *members, uint32_t count, rw_vec2 target) {
    rw_group_member *best = NULL;
    float score = -1.0f;
    for (uint32_t i = 0; i < count; ++i) {
        rw_group_member *m = members + i;
        if (m->unit->leader_id || m->unit->leader_priority) continue;
        float d = rw_distance(target.x,target.y,m->unit->motion.x,m->unit->motion.y);
        if (m->formation->preferred_leader) d -= 160.0f;
        /* -1 也可能是扣分后的实际距离。保留原版的哨兵比较。 */
        if (score == -1.0f || d < score) { best = m; score = d; }
    }
    return best;
}

static uint32_t collect_followers(rw_group_member *members, uint32_t count, rw_group_member *leader,
                                  uint32_t loose, rw_group_member **followers, float *max_radius) {
    const rw_motion *origin = &leader->unit->motion;
    uint32_t n = 0;
    for (unsigned pass = 0; pass < 3; ++pass) {
        for (uint32_t i = 0; i < count; ++i) {
            rw_group_member *m = members + i;
            if (m->unit->leader_id || m->unit->leader_priority || m->movement_type != leader->movement_type) continue;
            const rw_motion *motion = &m->unit->motion;
            float d = rw_distance_sq(motion->x,motion->y,origin->x,origin->y);
            if ((pass == 0 && d > 3600.0f) || (pass == 1 && d > 14400.0f)) continue;
            if (!(loose && d < 160000.0f) && (d >= 40000.0f || n >= 25)) continue;
            if (!loose && rw_abs(motion->speed-origin->speed) >= 0.4f) continue;
            m->unit->leader_id = leader->unit->id;
            if (m->unit->radius > *max_radius) *max_radius = m->unit->radius;
            ++n;
        }
    }
    /* 上述三遍只决定入组资格，排槽时重新使用世界顺序。 */
    n = 0;
    for (uint32_t i = 0; i < count; ++i)
        if (members[i].unit->leader_id == leader->unit->id) followers[n++] = members+i;
    return n;
}

static void make_slots(rw_vec2 *slots, uint32_t count, float radius, float angle) {
    float spacing = 2.0f + radius * 2.0f * 1.5f;
    float c = rw_cos_deg(angle), s = rw_sin_deg(angle);
    for (uint32_t i = 0; i < count; ++i) {
        int32_t row = (int32_t)((i+1)/7), index = (int32_t)((i+1)%7);
        int32_t column = index%2 ? -(index+1)/2 : index/2;
        float side = (float)column*spacing, back = (float)-row*spacing;
        slots[i] = (rw_vec2){back*c-side*s,side*c+back*s};
    }
}

static float slot_cost(const rw_group_member *m, const rw_motion *origin, rw_vec2 offset) {
    return rw_distance_sq(m->unit->motion.x,m->unit->motion.y,origin->x+offset.x,origin->y+offset.y);
}

static int32_t rounded_distance(float squared) {
    /* 原版先收窄为 Java int，再对单精度平方根执行 Math.round。 */
    return (int32_t)floor((double)rw_sqrt((float)rw_java_int(squared)) + 0.5);
}

static void assign_slots(rw_group_member **followers, uint32_t count, const rw_motion *origin,
                         rw_vec2 *slots, uint32_t available, float angle) {
    for (uint32_t assigned = 0; assigned < count; ++assigned) {
        float worst = -1.0f;
        uint32_t remove = 0;
        rw_formation_state *selected = NULL;
        for (uint32_t i = 0; i < count; ++i) {
            rw_group_member *m = followers[i];
            if (m->formation->slot_pending) continue;
            uint32_t nearest = 0;
            float cost = slot_cost(m,origin,slots[0]);
            for (uint32_t j = 1; j < available; ++j) {
                float d = slot_cost(m,origin,slots[j]);
                if (d < cost) { cost = d; nearest = j; }
            }
            if (cost > worst) { selected = m->formation; worst = cost; remove = nearest; }
        }
        selected->slot_pending = 1;
        selected->direction = angle;
        selected->offset = slots[remove];
        selected->distance_sq = worst;
        --available;
        memmove(slots+remove,slots+remove+1,(available-remove)*sizeof(*slots));
    }
}

static void improve_slots(rw_group_member **followers, uint32_t count, const rw_motion *origin) {
    for (;;) {
        rw_group_member *m = NULL, *swap = NULL;
        float worst = 100.0f;
        for (uint32_t i = 0; i < count; ++i) {
            rw_formation_state *f = followers[i]->formation;
            if (f->slot_pending && f->distance_sq > worst) { worst = f->distance_sq; m = followers[i]; }
        }
        if (!m) return;
        rw_formation_state *f = m->formation;
        f->slot_pending = 0;
        int32_t base = rounded_distance(worst), best = 0;
        for (uint32_t i = 0; i < count; ++i) {
            rw_group_member *other = followers[i];
            if (other == m || other->formation->distance_sq <= 0.0f) continue;
            int32_t change = rounded_distance(slot_cost(m,origin,other->formation->offset)) +
                             rounded_distance(slot_cost(other,origin,f->offset)) -
                             rounded_distance(other->formation->distance_sq) - base;
            if (change < best) { best = change; swap = other; }
        }
        if (!swap) continue;
        rw_vec2 old = f->offset;
        f->offset = swap->formation->offset;
        swap->formation->offset = old;
        f->distance_sq = slot_cost(m,origin,f->offset);
        swap->formation->distance_sq = slot_cost(swap,origin,old);
    }
}

int32_t rw_assign_formation(rw_group_member *members, uint32_t count, rw_vec2 target,
                            uint32_t loose, int32_t time_ms, uint64_t group, uint64_t *last_group) {
    if (!count) return RW_OK;
    rw_group_member **followers = calloc(count,sizeof(*followers));
    rw_vec2 *slots = calloc(count,sizeof(*slots));
    if (!followers || !slots) { free(followers); free(slots); return RW_ALLOCATION; }
    rw_vec2 center = {0};
    for (uint32_t i = 0; i < count; ++i) {
        center.x += members[i].unit->motion.x;
        center.y += members[i].unit->motion.y;
    }
    float angle = rw_bearing(center.x/(float)count,center.y/(float)count,target.x,target.y);
    for (uint32_t i = 0; i < count; ++i) {
        rw_unit_state *u = members[i].unit;
        rw_formation_state *f = members[i].formation;
        f->preferred_leader = f->size > 1 && u->leader_priority &&
            (f->size <= 7 || rw_abs(rw_angle_delta(f->direction,angle,360.0f)) <= 80.0f);
        f->updated_ms = time_ms;
        f->slot_pending = 0;
        f->offset = (rw_vec2){0};
        u->leader_id = u->leader_priority = 0;
        u->moving_time = 0.0f;
    }
    rw_group_member *leader;
    uint32_t assigned_groups = 0;
    while ((leader = choose_leader(members,count,target)) != NULL) {
        /* 第一组复用当前命令的组号，只有后续分组分配新号。 */
        if (assigned_groups++) {
            group = ++*last_group;
            if (!group) { free(slots); free(followers); return RW_CAPACITY; }
        }
        rw_order_group order_group = {group, assigned_groups == 1 ? loose : 0};
        leader->unit->leader_priority = 1;
        float radius = 0.0f;
        uint32_t n = collect_followers(members,count,leader,loose,followers,&radius);
        uint32_t raw_size = (n+1) & UINT32_C(0xffff);
        int32_t size = raw_size < 32768u ? (int32_t)raw_size : (int32_t)raw_size-65536;
        *leader->order_group = order_group;
        leader->formation->group_id = (uint32_t)group;
        leader->formation->size = size;
        for (uint32_t i = 0; i < n; ++i) {
            *followers[i]->order_group = order_group;
            followers[i]->formation->group_id = (uint32_t)group;
            followers[i]->formation->size = size;
        }
        uint32_t available = n + (n%2);
        make_slots(slots,available,radius,angle);
        assign_slots(followers,n,&leader->unit->motion,slots,available,angle);
        improve_slots(followers,n,&leader->unit->motion);
    }
    free(slots); free(followers);
    return RW_OK;
}
