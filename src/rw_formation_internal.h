#ifndef RW_FORMATION_INTERNAL_H
#define RW_FORMATION_INTERNAL_H
#include "rw_terrain.h"

/* 原版订单持有组对象，公开的 32 位组号回绕时两个组仍然不同。 */
typedef struct rw_order_group { uint64_t serial; uint32_t loose; } rw_order_group;

typedef struct rw_group_member {
    rw_unit_state *unit;
    rw_formation_state *formation;
    int32_t movement_type;
    rw_order_group *order_group;
} rw_group_member;

int32_t rw_assign_formation(rw_group_member *members, uint32_t count, rw_vec2 target,
                            uint32_t loose, int32_t time_ms, uint64_t group, uint64_t *last_group);
#endif
