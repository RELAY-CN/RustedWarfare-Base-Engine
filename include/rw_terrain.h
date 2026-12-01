#ifndef RW_TERRAIN_H
#define RW_TERRAIN_H
#include "rw_world.h"

#ifdef __cplusplus
extern "C" {
#endif

enum rw_movement_type {
    RW_MOVE_NONE, RW_MOVE_LAND, RW_MOVE_BUILDING, RW_MOVE_AIR, RW_MOVE_WATER,
    RW_MOVE_HOVER, RW_MOVE_OVER_CLIFF, RW_MOVE_OVER_CLIFF_WATER, RW_MOVE_TYPE_COUNT
};

/* 三层代价均保留 Java byte 的有符号语义，-1 表示阻挡。 */
typedef struct rw_tile_cost {
    int8_t terrain, building, object, clearance;
} rw_tile_cost;

typedef struct rw_terrain_state {
    int32_t movement_type;
    float ignore_time, blocked_time;
    int32_t clear_steps;
} rw_terrain_state;

typedef struct rw_tile_info {
    int32_t blocked, blocked_ignoring_buildings, cost, clearance;
} rw_tile_info;

enum rw_tile_flags {
    RW_TILE_PRESENT = 1, RW_TILE_WATER = 2, RW_TILE_BRIDGE = 4, RW_TILE_LAVA = 8,
    RW_TILE_CLIFF = 16, RW_TILE_LARGE_CLIFF = 32, RW_TILE_RESOURCE = 64
};

typedef struct rw_tile_properties { uint8_t flags; int8_t cost; } rw_tile_properties;
typedef struct rw_map_tile { rw_tile_properties ground, item, override_tile; } rw_map_tile;

/* 从列主序的地图格一次构造全部移动类型的初始代价和净空。 */
RW_API int32_t rw_world_set_map_tiles(rw_world *world, const rw_map_tile *tiles, uint32_t count);
RW_API int32_t rw_world_get_cost_layer(const rw_world *world, int32_t movement_type,
                                       rw_tile_cost *cells, uint32_t count);

/* 复制一个移动类型的地图，索引为 x * map_height + y。替换失败保留旧数据。 */
RW_API int32_t rw_world_set_cost_layer(rw_world *world, int32_t movement_type,
                                       const rw_tile_cost *cells, uint32_t count);
RW_API int32_t rw_world_tile_info(const rw_world *world, int32_t movement_type,
                                  int32_t x, int32_t y, rw_tile_info *info);
RW_API int32_t rw_world_set_terrain_state(rw_world *world, uint32_t id, const rw_terrain_state *state);
RW_API int32_t rw_world_get_terrain_state(const rw_world *world, uint32_t id, rw_terrain_state *state);

#ifdef __cplusplus
}
#endif
#endif
