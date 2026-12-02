#ifndef RW_WORLD_H
#define RW_WORLD_H

#include "rw_engine.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct rw_world rw_world;

/* 世界按创建顺序更新单位；空间桶保持进入顺序，不能按 ID 重排。 */
enum rw_unit_flags {
    RW_UNIT_MOBILE = 1u << 0,
    RW_UNIT_ORDERABLE = 1u << 1,
    RW_UNIT_CAN_MOVE = 1u << 2,
    RW_UNIT_COLLIDABLE = 1u << 3,
    RW_UNIT_AIRBORNE = 1u << 4,
    RW_UNIT_SUBMERGED = 1u << 5,
    RW_UNIT_TRANSPORTED = 1u << 6,
    RW_UNIT_DEAD = 1u << 7,
    RW_UNIT_MOVING = 1u << 8,
    RW_UNIT_ATTACHED = 1u << 9,
    RW_UNIT_ACTIVE = 1u << 10,
    /* 新建可下令单位首次有效更新时刷新所在格；载入旧单位按保存状态设置。 */
    RW_UNIT_REFRESH_POSITION = 1u << 11
};

typedef struct rw_world_config {
    uint32_t capacity; /* 同时在世界中的单位上限；已移除但被引用的对象由世界继续保留。 */
    int32_t map_width, map_height, tile_width, tile_height;
    int32_t time_ms, tick;
} rw_world_config;

typedef struct rw_unit_state {
    rw_motion motion;
    float radius, mass, formation_age, moving_time;
    uint32_t id;
    int32_t team;
    uint32_t excluded_id, leader_id, leader_priority;
    int32_t push_divisor;
    uint32_t handles_collision, last_contact;
    int32_t last_contact_tick;
    uint32_t flags;
    int32_t spawned_ms, next_query_ms;
    uint32_t collision_dirty;
} rw_unit_state;

typedef struct rw_collision_state {
    rw_neighbors neighbors;
    int32_t layer, cell_x, cell_y, cell_team;
} rw_collision_state;

enum rw_world_status { RW_CAPACITY = -3, RW_NOT_FOUND = -4, RW_ALLOCATION = -5 };

RW_API uint32_t rw_unit_state_size(void);
RW_API uint32_t rw_collision_state_size(void);
RW_API int32_t rw_world_create(const rw_world_config *config, rw_world **result);
RW_API void rw_world_destroy(rw_world *world);
RW_API int32_t rw_world_add(rw_world *world, const rw_unit_state *unit);
RW_API int32_t rw_world_set(rw_world *world, const rw_unit_state *unit);
RW_API int32_t rw_world_get(const rw_world *world, uint32_t id,
                            rw_unit_state *unit, rw_collision_state *collision);
RW_API int32_t rw_world_remove(rw_world *world, uint32_t id);
RW_API uint32_t rw_world_count(const rw_world *world);
RW_API int32_t rw_world_id_at(const rw_world *world, uint32_t ordinal, uint32_t *id);
RW_API int32_t rw_world_clock(const rw_world *world, int32_t *time_ms, int32_t *tick);

/* 仅调度碰撞，不推进时钟或运动；供宿主明确控制原版帧阶段。 */
RW_API int32_t rw_world_collide(rw_world *world, float delta, int32_t time_ms, int32_t tick);
/* 推进时钟、移动、已装入的地形阻挡、空间索引与两遍碰撞。 */
RW_API int32_t rw_world_step(rw_world *world, float delta);

#ifdef __cplusplus
}
#endif
#endif
