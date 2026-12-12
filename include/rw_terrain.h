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

enum rw_footprint_kind { RW_FOOTPRINT_UNIT, RW_FOOTPRINT_BUILDING, RW_FOOTPRINT_EXCLUDED };
typedef struct rw_tile_rect { int16_t left, top, right, bottom; } rw_tile_rect;
typedef struct rw_unit_footprint {
    int32_t kind;
    float anchor_x, anchor_y;
    rw_tile_rect movement, placement;
} rw_unit_footprint;

RW_API int32_t rw_world_set_footprint(rw_world *world, uint32_t id, const rw_unit_footprint *footprint);
/* 按当前世界单位重建已装入地图的建筑、单位占位和净空，供原版对应刷新阶段调用。 */
RW_API int32_t rw_world_rebuild_occupancy(rw_world *world);
RW_API int32_t rw_world_rebuild_buildings(rw_world *world);
/* 在建造或死亡事件发生时通知路径系统，单位此时仍须可查询。 */
RW_API int32_t rw_world_building_changed(rw_world *world, uint32_t id);

typedef struct rw_grid_point { int32_t x, y; } rw_grid_point;
typedef struct rw_path_request {
    rw_grid_point start, end;
    int32_t movement_type, goal_radius, clearance_threshold;
    float heading;
    uint32_t has_heading, allow_reverse, prefer_clearance;
} rw_path_request;
/* 在当前缓存上同步求解；容量不足时返回 RW_CAPACITY，count 给出所需格点数。 */
RW_API int32_t rw_world_find_path(rw_world *world, const rw_path_request *request,
                                  rw_grid_point *points, uint32_t capacity, uint32_t *count);
typedef struct rw_path_job rw_path_job;
enum rw_path_flags { RW_PATH_LOCKSTEP=1, RW_PATH_LOW_PRIORITY=2, RW_PATH_URGENT_REFRESH=4 };
typedef struct rw_path_timing {
    float initial, remaining;
    uint32_t released, readable;
} rw_path_timing;
/* 提交时刷新代价并同步求解，锁步/回放模式在帧末交付。世界销毁时所有任务句柄失效。 */
RW_API int32_t rw_world_queue_path(rw_world *world, const rw_path_request *request,
                                   uint32_t flags, rw_path_job **job);
RW_API int32_t rw_path_job_timing(const rw_path_job *job, rw_path_timing *timing);
/* 等待中返回 0 并将 count 置零；可读时返回 1，容量不足返回 RW_CAPACITY 并报告所需长度。 */
RW_API int32_t rw_path_job_read(const rw_path_job *job, rw_grid_point *points, uint32_t capacity, uint32_t *count);
/* 所属 world 的宿主回调期间不释放；调用方须在回调结束后重新调用。 */
RW_API void rw_path_job_destroy(rw_path_job *job);

#define RW_UNIT_PATH_CAPACITY 120u
typedef struct rw_unit_path_options {
    int32_t goal_radius, clearance_threshold;
    uint32_t allow_reverse, prefer_clearance, flags;
} rw_unit_path_options;
typedef struct rw_unit_path_state {
    rw_vec2 target;
    uint32_t pending, truncated, count;
    int32_t single_node_count;
} rw_unit_path_state;
/* 请求逐格寻路。单位在可读后的有效更新阶段接收航点，等待期间保留当前路线。 */
RW_API int32_t rw_world_queue_unit_path(rw_world *world, uint32_t id, rw_vec2 target,
                                        const rw_unit_path_options *options);
/* 单位独立规划：飞行及建筑脱困、直线代价检查、必要时提交逐格请求。 */
RW_API int32_t rw_world_plan_unit_path(rw_world *world, uint32_t id, rw_vec2 target,
                                       const rw_unit_path_options *options);
/* 让单位自动跟随已经规划的航点。传 NULL 将运动控制交回宿主。 */
typedef struct rw_route_driver {
    float reverse_speed, bearing_y_scale;
    uint32_t align_first;
} rw_route_driver;
RW_API int32_t rw_world_set_route_driver(rw_world *world, uint32_t id, const rw_route_driver *driver);

#define RW_MOVE_QUEUE_CAPACITY 29u
typedef struct rw_move_order { rw_vec2 target; uint32_t path_flags; } rw_move_order;
typedef struct rw_move_status {
    rw_vec2 target;
    uint32_t count;
    float elapsed, near_time, replan_delay;
} rw_move_status;
/* 追加普通移动命令，在单位的有效更新阶段处理；path_flags 可选 RW_PATH_LOCKSTEP。 */
RW_API int32_t rw_world_queue_move(rw_world *world, uint32_t id, const rw_move_order *order);
RW_API int32_t rw_world_get_move(const rw_world *world, uint32_t id, rw_move_status *status);
RW_API int32_t rw_world_clear_moves(rw_world *world, uint32_t id);
enum rw_move_command_flags { RW_COMMAND_APPEND=1, RW_COMMAND_MERGE_TAIL=2, RW_COMMAND_LOOSE=4 };
/* 批量普通移动：默认替换；追加可合并每轴相差不超过 3 的队尾。按 ids 顺序发令，
 * 按世界顺序编队；满队单位忽略新增订单。参数/分配错误时整批保持原状。 */
RW_API int32_t rw_world_command_move(rw_world *world, const uint32_t *ids, uint32_t count,
                                      const rw_move_order *order, uint32_t flags);
/* index 从当前命令的 0 起计；超出有效队列返回 RW_NOT_FOUND，保留输出。 */
RW_API int32_t rw_world_get_queued_move(const rw_world *world, uint32_t id, uint32_t index, rw_move_order *order);
typedef struct rw_formation_state {
    uint32_t group_id, preferred_leader, slot_pending;
    int32_t size, updated_ms;
    rw_vec2 offset;
    float direction, distance_sq;
    float follow_lag, follow_idle, last_node_age;
} rw_formation_state;
/* 将这些单位当前的移动订单编成一组。按世界创建顺序决定等距时的优先级。 */
RW_API int32_t rw_world_form_moves(rw_world *world, const uint32_t *ids, uint32_t count, uint32_t loose);
RW_API int32_t rw_world_get_formation(const rw_world *world, uint32_t id, rw_formation_state *state);
/* 容量不足时只写 state，count 表示当前可用航点数。 */
RW_API int32_t rw_world_get_unit_path(const rw_world *world, uint32_t id, rw_unit_path_state *state,
                                      rw_vec2 *points, uint32_t capacity);
/* 返回 1 并写入首次阻挡格，0 表示整段可通行。refresh 请求原版紧急路径刷新。 */
RW_API int32_t rw_world_trace_tiles(rw_world *world, int32_t movement_type,
                                    rw_grid_point start, rw_grid_point end, int32_t budget,
                                    int32_t min_clearance, int32_t skip_cost, uint32_t refresh,
                                    rw_grid_point *hit);
RW_API int32_t rw_world_prepare_path(rw_world *world, int32_t movement_type, uint32_t urgent);

/* 从列主序的地图格一次构造全部移动类型的初始代价和净空。 */
RW_API int32_t rw_world_set_map_tiles(rw_world *world, const rw_map_tile *tiles, uint32_t count);
RW_API int32_t rw_world_get_cost_layer(const rw_world *world, int32_t movement_type,
                                       rw_tile_cost *cells, uint32_t count);
/* 导出静态地形的四邻域连通区编号，列主序。无分区的移动类型返回 RW_NOT_FOUND。 */
RW_API int32_t rw_world_get_groups(rw_world *world, int32_t movement_type, int16_t *groups, uint32_t count);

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
