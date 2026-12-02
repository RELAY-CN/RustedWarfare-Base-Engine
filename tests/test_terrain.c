#include "rw_terrain.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "%d: %s\n", __LINE__, #expr); return 1; } } while (0)

static int occupancy(void) {
    rw_world_config cfg = {.capacity=2, .map_width=6, .map_height=5, .tile_width=20, .tile_height=20};
    rw_map_tile tiles[30] = {0};
    rw_tile_cost cells[30];
    rw_world *w = NULL;
    CHECK(rw_world_create(&cfg, &w) == RW_OK);
    CHECK(rw_world_set_map_tiles(w, tiles, 30) == RW_OK);
    rw_unit_state unit = {.id=1, .mass=1, .radius=8, .motion={.x=50, .y=50}, .flags=RW_UNIT_COLLIDABLE};
    rw_unit_state building = {.id=2, .mass=1, .motion={.x=-18, .y=10}};
    rw_unit_footprint footprint = {.kind=RW_FOOTPRINT_BUILDING, .anchor_x=5,
        .movement={-2,-1,1,1}, .placement={-2,-1,2,2}};
    CHECK(rw_world_add(w, &unit) == RW_OK && rw_world_add(w, &building) == RW_OK);
    CHECK(rw_world_set_footprint(w, 2, &footprint) == RW_OK);
    CHECK(rw_world_rebuild_buildings(w) == RW_OK);
    CHECK(rw_world_get_cost_layer(w, RW_MOVE_LAND, cells, 30) == RW_OK);
    CHECK(cells[0].building == -1 && cells[1].building == -1 && cells[2].building == 0);
    CHECK(cells[5].building == 0 && cells[12].object == 0);
    CHECK(rw_world_get_cost_layer(w, RW_MOVE_BUILDING, cells, 30) == RW_OK);
    CHECK(cells[7].building == -1 && cells[8].building == 0 && cells[10].building == 0);
    CHECK(rw_world_prepare_path(w, RW_MOVE_LAND, 0) == RW_OK);
    unit.motion.x = 90;
    CHECK(rw_world_set(w, &unit) == RW_OK && rw_world_rebuild_buildings(w) == RW_OK);
    /* 普通请求在 tick 0 写入 -40；恰好达到 50 时仍读旧缓存。 */
    CHECK(rw_world_collide(w, 0, 0, 10) == RW_OK);
    CHECK(rw_world_prepare_path(w, RW_MOVE_LAND, 0) == RW_OK);
    CHECK(rw_world_get_cost_layer(w, RW_MOVE_LAND, cells, 30) == RW_OK);
    CHECK(cells[12].object == 6 && cells[22].object == 0);
    CHECK(rw_world_collide(w, 0, 0, 11) == RW_OK && rw_world_prepare_path(w, RW_MOVE_LAND, 0) == RW_OK);
    CHECK(rw_world_get_cost_layer(w, RW_MOVE_LAND, cells, 30) == RW_OK);
    CHECK(cells[12].object == 0 && cells[22].object == 6);
    CHECK(rw_world_get_cost_layer(w, RW_MOVE_HOVER, cells, 30) == RW_OK && cells[22].object == 0);
    CHECK(rw_world_prepare_path(w, RW_MOVE_HOVER, 1) == RW_OK);
    CHECK(rw_world_remove(w, 1) == RW_OK);
    CHECK(rw_world_collide(w, 0, 0, 41) == RW_OK && rw_world_prepare_path(w, RW_MOVE_HOVER, 1) == RW_OK);
    CHECK(rw_world_get_cost_layer(w, RW_MOVE_HOVER, cells, 30) == RW_OK && cells[22].object == 6);
    rw_grid_point p = {4,2}, hit = {-1,-1};
    CHECK(rw_world_trace_tiles(w, RW_MOVE_HOVER, p, p, 1, 0, 0, 0, &hit) == 1);
    CHECK(hit.x == p.x && hit.y == p.y);
    CHECK(rw_world_collide(w, 0, 0, 42) == RW_OK);
    CHECK(rw_world_trace_tiles(w, RW_MOVE_HOVER, p, p, 1, 0, 0, 1, &hit) == 0);
    CHECK(rw_world_get_cost_layer(w, RW_MOVE_HOVER, cells, 30) == RW_OK && cells[22].object == 0);
    rw_world_destroy(w);
    return 0;
}

static int building_events(void) {
    rw_world_config cfg = {.capacity=1, .map_width=12, .map_height=12, .tile_width=20, .tile_height=20};
    rw_map_tile tiles[144] = {0};
    rw_tile_cost cells[144];
    rw_world *w = NULL;
    rw_unit_state building = {.id=1, .mass=1, .motion={.x=180,.y=180}};
    rw_unit_footprint fp = {.kind=RW_FOOTPRINT_BUILDING};
    CHECK(rw_world_create(&cfg, &w) == RW_OK);
    CHECK(rw_world_set_map_tiles(w, tiles, 144) == RW_OK);
    CHECK(rw_world_add(w, &building) == RW_OK);
    CHECK(rw_world_set_footprint(w, 1, &fp) == RW_OK);
    for (int i = 0; i < 50; ++i) CHECK(rw_world_building_changed(w, 1) == RW_OK);
    CHECK(rw_world_get_cost_layer(w, RW_MOVE_LAND, cells, 144) == RW_OK);
    CHECK(cells[117].clearance == 0 && cells[143].clearance == 1);
    CHECK(rw_world_get_cost_layer(w, RW_MOVE_WATER, cells, 144) == RW_OK);
    CHECK(cells[117].building == -1 && cells[117].clearance == 4);
    building.flags |= RW_UNIT_DEAD;
    CHECK(rw_world_set(w, &building) == RW_OK && rw_world_building_changed(w, 1) == RW_OK);
    CHECK(rw_world_prepare_path(w, RW_MOVE_LAND, 0) == RW_OK);
    CHECK(rw_world_get_cost_layer(w, RW_MOVE_LAND, cells, 144) == RW_OK && cells[117].building == -1);
    CHECK(rw_world_prepare_path(w, RW_MOVE_LAND, 1) == RW_OK);
    CHECK(rw_world_get_cost_layer(w, RW_MOVE_LAND, cells, 144) == RW_OK);
    CHECK(cells[117].building == 0 && cells[117].clearance == 4 && cells[143].clearance == 2);
    CHECK(rw_world_get_cost_layer(w, RW_MOVE_HOVER, cells, 144) == RW_OK && cells[117].building == -1);
    CHECK(rw_world_step(w, 0) == RW_OK);
    CHECK(rw_world_get_cost_layer(w, RW_MOVE_HOVER, cells, 144) == RW_OK);
    CHECK(cells[117].building == 0 && cells[117].clearance == 0 && cells[143].clearance == 1);
    CHECK(rw_world_prepare_path(w, RW_MOVE_HOVER, 1) == RW_OK);
    CHECK(rw_world_get_cost_layer(w, RW_MOVE_HOVER, cells, 144) == RW_OK && cells[117].clearance == 4);
    rw_world_destroy(w);
    return 0;
}

static int synchronous_path(void) {
    enum { width=31, height=54, size=width*height };
    rw_tile_cost cells[size];
    rw_grid_point points[45];
    rw_path_request r = {.start={22,47},.end={5,2},.movement_type=RW_MOVE_OVER_CLIFF_WATER,
                         .goal_radius=1,.clearance_threshold=2};
    rw_world *w = NULL;
    rw_world_config cfg = {.capacity=1,.map_width=width,.map_height=height,.tile_width=20,.tile_height=20};
    uint32_t count = 0;
    for (int i=0; i<size; ++i) cells[i] = (rw_tile_cost){.clearance=4};
    CHECK(rw_world_create(&cfg,&w) == RW_OK);
    CHECK(rw_world_set_cost_layer(w,r.movement_type,cells,size) == RW_OK);
    points[0] = (rw_grid_point){-1,-1};
    CHECK(rw_world_find_path(w,&r,points,44,&count) == RW_CAPACITY && count == 45);
    CHECK(points[0].x == -1 && points[0].y == -1);
    CHECK(rw_world_find_path(w,&r,points,45,&count) == RW_OK && count == 45);
    for (int i=0; i<45; ++i) {
        /* 原版在第 22 个格点开始向左转，错误的同分排序会改变整段对角线。 */
        int expected_x = i < 21 ? 23 : i < 39 ? 43-i : 5;
        CHECK(points[i].x == expected_x && points[i].y == 46-i);
    }
    r.start = (rw_grid_point){-1,100};
    r.end = (rw_grid_point){0,height-1};
    CHECK(rw_world_find_path(w,&r,NULL,0,&count) == RW_CAPACITY && count == 1);
    CHECK(rw_world_find_path(w,&r,points,1,&count) == RW_OK && points[0].x == 0 && points[0].y == height-1);
    CHECK(rw_world_set_cost_layer(w,RW_MOVE_NONE,cells,size) == RW_OK);
    r.movement_type = RW_MOVE_NONE;
    r.end.x++;
    CHECK(rw_world_find_path(w,&r,NULL,0,&count) == RW_OK && count == 0);
    rw_world_destroy(w);
    return 0;
}

static int scheduled_paths(void) {
    rw_world_config cfg = {.capacity=1,.map_width=6,.map_height=5,.tile_width=20,.tile_height=20};
    rw_tile_cost cells[30] = {{0}};
    rw_world *w = NULL;
    rw_path_job *locked = NULL, *early = NULL, *offline = NULL;
    rw_path_request r = {.end={4,0},.movement_type=RW_MOVE_LAND};
    rw_path_timing timing;
    rw_grid_point points[4] = {{-1,-1}};
    uint32_t n = 99;
    CHECK(rw_world_create(&cfg,&w) == RW_OK);
    CHECK(rw_world_queue_path(w,&r,0,&offline) == RW_NOT_FOUND && !offline);
    cells[7].object = 9;
    CHECK(rw_world_set_cost_layer(w,RW_MOVE_LAND,cells,30) == RW_OK);
    CHECK(rw_world_queue_path(w,&r,8,&locked) == RW_INVALID && !locked);
    CHECK(rw_world_queue_path(w,&r,RW_PATH_LOCKSTEP,&locked) == RW_OK);
    CHECK(rw_world_get_cost_layer(w,RW_MOVE_LAND,cells,30) == RW_OK && cells[7].object == 0);
    CHECK(rw_world_queue_path(w,&r,RW_PATH_LOCKSTEP,&early) == RW_OK);
    CHECK(rw_world_queue_path(w,&r,RW_PATH_LOW_PRIORITY,&offline) == RW_OK);
    rw_path_job_destroy(early);
    CHECK(rw_path_job_read(locked,points,4,&n) == 0 && !n && points[0].x == -1);
    CHECK(rw_path_job_timing(offline,&timing) == RW_OK && timing.initial == 410 && timing.readable);
    CHECK(rw_path_job_read(offline,points,3,&n) == RW_CAPACITY && n == 4 && points[0].x == -1);
    cells[10].terrain = -1;
    CHECK(rw_world_set_cost_layer(w,RW_MOVE_LAND,cells,30) == RW_OK);
    CHECK(rw_world_collide(w,100,0,100) == RW_OK);
    rw_unit_state u = {.id=1,.mass=1,.flags=RW_UNIT_ORDERABLE|RW_UNIT_CAN_MOVE|RW_UNIT_ACTIVE,
                       .motion={.x=19,.push_x=5}};
    rw_terrain_state water = {.movement_type=RW_MOVE_WATER};
    CHECK(rw_world_add(w,&u) == RW_OK && rw_world_set_terrain_state(w,1,&water) == RW_OK);
    CHECK(rw_world_step(w,10) == RW_NOT_FOUND);
    CHECK(rw_path_job_timing(locked,&timing) == RW_OK && timing.remaining == 12 && !timing.released);
    CHECK(rw_world_remove(w,1) == RW_OK);
    CHECK(rw_world_step(w,0.25f) == RW_OK && rw_world_step(w,11.75f) == RW_OK);
    CHECK(rw_path_job_timing(locked,&timing) == RW_OK && timing.remaining == 0 && !timing.readable);
    CHECK(rw_world_step(w,0) == RW_OK && rw_path_job_read(locked,points,4,&n) == 1 && n == 4);
    for (unsigned i=0; i<n; ++i) CHECK(points[i].x == (int)i+1 && points[i].y == 0);
    CHECK(rw_world_step(w,400) == RW_OK);
    CHECK(rw_path_job_timing(offline,&timing) == RW_OK && timing.remaining == -2 && !timing.released);
    CHECK(rw_world_step(w,0) == RW_OK);
    CHECK(rw_path_job_timing(offline,&timing) == RW_OK && timing.released && timing.remaining == 0);
    rw_path_job_destroy(locked);
    CHECK(rw_world_queue_path(w,&r,RW_PATH_URGENT_REFRESH,&early) == RW_OK);
    rw_world_destroy(w);
    return 0;
}

static int unit_paths(void) {
    rw_world_config cfg = {.capacity=2,.map_width=128,.map_height=4,.tile_width=17,.tile_height=23};
    rw_world *w = NULL;
    rw_tile_cost cells[512] = {{0}};
    rw_unit_state u = {.id=1,.mass=1,.flags=RW_UNIT_ORDERABLE|RW_UNIT_ACTIVE|RW_UNIT_CAN_MOVE,
                       .motion={.x=1,.y=1}};
    rw_unit_path_options options = {0};
    rw_unit_path_state state;
    rw_vec2 points[RW_UNIT_PATH_CAPACITY], target = {2041.25f,1};
    CHECK(rw_world_create(&cfg,&w) == RW_OK);
    CHECK(rw_world_set_cost_layer(w,RW_MOVE_LAND,cells,512) == RW_OK && rw_world_add(w,&u) == RW_OK);
    CHECK(rw_world_queue_unit_path(w,1,target,&options) == RW_OK);
    CHECK(rw_world_get_unit_path(w,1,&state,NULL,0) == RW_OK && state.pending && !state.count);
    CHECK(rw_world_step(w,0) == RW_OK);
    CHECK(rw_world_get_unit_path(w,1,&state,points,120) == RW_OK && !state.pending && state.count == 120);
    CHECK(state.truncated && points[119].x == 2048 && points[119].y == 11);
    target.x = 18.5f;
    CHECK(rw_world_queue_unit_path(w,1,target,&options) == RW_OK);
    options.flags = 128;
    CHECK(rw_world_queue_unit_path(w,1,(rw_vec2){0,0},&options) == RW_INVALID);
    u.id = 2; u.motion.push_x = 5;
    rw_terrain_state water = {.movement_type=RW_MOVE_WATER};
    CHECK(rw_world_add(w,&u) == RW_OK && rw_world_set_terrain_state(w,2,&water) == RW_OK);
    CHECK(rw_world_step(w,1) == RW_NOT_FOUND);
    CHECK(rw_world_get_unit_path(w,1,&state,NULL,0) == RW_CAPACITY);
    CHECK(state.pending && state.count == 120 && state.single_node_count == 0 && state.target.x == 18.5f);
    CHECK(rw_world_remove(w,2) == RW_OK && rw_world_step(w,1) == RW_OK);
    CHECK(rw_world_get_unit_path(w,1,&state,points,1) == RW_OK);
    CHECK(!state.pending && !state.truncated && state.count == 1 && state.single_node_count == 1);
    CHECK(points[0].x == 18.5f && points[0].y == 1);
    options.flags = RW_PATH_LOCKSTEP;
    CHECK(rw_world_queue_unit_path(w,1,target,&options) == RW_OK);
    CHECK(rw_world_step(w,12) == RW_OK && rw_world_step(w,0) == RW_OK);
    CHECK(rw_world_get_unit_path(w,1,&state,points,1) == RW_OK && state.pending);
    CHECK(rw_world_step(w,0) == RW_OK);
    CHECK(rw_world_get_unit_path(w,1,&state,points,1) == RW_OK && !state.pending && state.single_node_count == 2);
    CHECK(rw_world_queue_unit_path(w,1,target,&options) == RW_OK);
    /* 同格改目标后旧请求仍会交付；末点用接收时的目标，提交失败保留当前航点。 */
    rw_vec2 adjusted = {20.125f,2.75f};
    CHECK(rw_world_plan_unit_path(w,1,adjusted,&options) == RW_OK);
    CHECK(rw_world_get_unit_path(w,1,&state,points,1) == RW_OK && state.pending && state.count == 1);
    CHECK(points[0].x == adjusted.x && points[0].y == adjusted.y && !state.single_node_count);
    options.flags = 128;
    CHECK(rw_world_plan_unit_path(w,1,(rw_vec2){34,5},&options) == RW_INVALID);
    CHECK(rw_world_step(w,12) == RW_OK && rw_world_step(w,0) == RW_OK && rw_world_step(w,0) == RW_OK);
    CHECK(rw_world_get_unit_path(w,1,&state,points,1) == RW_OK && !state.pending && state.single_node_count == 1);
    CHECK(points[0].x == adjusted.x && points[0].y == adjusted.y && state.target.x == adjusted.x);
    /* 接收的末点恰在当前位置。后一个单位更新失败时，消费、驾驶计时与精确末点一起回滚。 */
    rw_route_driver driver = {.bearing_y_scale=1};
    options.flags = 0;
    target = (rw_vec2){1.25f,1.5f};
    CHECK(rw_world_set_route_driver(w,1,&driver) == RW_OK);
    CHECK(rw_world_queue_unit_path(w,1,target,&options) == RW_OK);
    u.id = 3;
    CHECK(rw_world_add(w,&u) == RW_OK && rw_world_set_terrain_state(w,3,&water) == RW_OK);
    CHECK(rw_world_step(w,1) == RW_NOT_FOUND);
    CHECK(rw_world_get_unit_path(w,1,&state,points,1) == RW_OK && state.pending && state.count == 1);
    CHECK(points[0].x == adjusted.x && points[0].y == adjusted.y && state.single_node_count == 0);
    CHECK(rw_world_remove(w,3) == RW_OK && rw_world_step(w,1) == RW_OK);
    CHECK(rw_world_get_unit_path(w,1,&state,NULL,0) == RW_OK && !state.pending && !state.count);
    CHECK(state.single_node_count == 1 && rw_world_step(w,1) == RW_OK);
    CHECK(rw_world_get_unit_path(w,1,&state,NULL,0) == RW_OK && state.single_node_count == 1);
    CHECK(rw_world_remove(w,1) == RW_OK);
    rw_world_destroy(w);
    return 0;
}

static int move_orders(void) {
    rw_world_config cfg = {.capacity=2,.map_width=10,.map_height=4,.tile_width=20,.tile_height=20};
    rw_world *w = NULL;
    rw_tile_cost layer[40] = {{0}}, snapshot[40];
    layer[4*4].terrain = -1;
    layer[5*4].object = 7;
    rw_unit_state u = {.id=1,.mass=1,.flags=RW_UNIT_ORDERABLE|RW_UNIT_CAN_MOVE|RW_UNIT_ACTIVE|RW_UNIT_REFRESH_POSITION,
                       .motion={.x=10,.y=10,.speed=2,.turn_speed=5,.acceleration=.1f,.deceleration=.2f,.y_scale=1}};
    rw_move_order move = {.target={181,10},.path_flags=RW_PATH_LOCKSTEP};
    rw_move_status status;
    rw_unit_path_state path;
    CHECK(rw_world_create(&cfg,&w) == RW_OK && rw_world_set_cost_layer(w,RW_MOVE_LAND,layer,40) == RW_OK);
    CHECK(rw_world_add(w,&u) == RW_OK && rw_world_queue_move(w,1,&move) == RW_OK);
    u.id=2; u.motion.push_x=1;
    CHECK(rw_world_add(w,&u) == RW_OK);
    rw_terrain_state water = {.movement_type=RW_MOVE_WATER};
    CHECK(rw_world_set_terrain_state(w,2,&water) == RW_OK);
    /* 第一单位已提交绕行并刷新占位，第二单位失败。两个操作和已消费的首次更新标记应同时还原。 */
    for (int i=0;i<2;++i) {
        CHECK(rw_world_step(w,1) == RW_NOT_FOUND);
        CHECK(rw_world_get_move(w,1,&status) == RW_OK && status.count == 1 && status.elapsed == 0 && status.replan_delay == 0);
        CHECK(rw_world_get_unit_path(w,1,&path,NULL,0) == RW_OK && !path.pending && !path.count);
        CHECK(rw_world_get_cost_layer(w,RW_MOVE_LAND,snapshot,40) == RW_OK && !memcmp(layer,snapshot,sizeof(layer)));
    }
    CHECK(rw_world_remove(w,2) == RW_OK && rw_world_step(w,1) == RW_OK);
    CHECK(rw_world_get_unit_path(w,1,&path,NULL,0) == RW_OK && path.pending);
    rw_collision_state collision;
    CHECK(rw_world_get(w,1,&u,&collision) == RW_OK && u.motion.moved && !(u.flags & RW_UNIT_REFRESH_POSITION));
    CHECK(rw_world_get_cost_layer(w,RW_MOVE_LAND,snapshot,40) == RW_OK && snapshot[5*4].object == 0);
    for (unsigned i=1;i<RW_MOVE_QUEUE_CAPACITY;++i) CHECK(rw_world_queue_move(w,1,&move) == RW_OK);
    CHECK(rw_world_queue_move(w,1,&move) == RW_CAPACITY);
    CHECK(rw_world_get_move(w,1,&status) == RW_OK && status.count == RW_MOVE_QUEUE_CAPACITY && status.elapsed == 1);
    CHECK(rw_world_clear_moves(w,1) == RW_OK);
    CHECK(rw_world_get_move(w,1,&status) == RW_OK && !status.count && !status.elapsed && !status.replan_delay);
    for (int i=0;i<60;++i) CHECK(rw_world_step(w,1) == RW_OK);
    CHECK(rw_world_get(w,1,&u,&collision) == RW_OK && u.motion.x == 10 && u.motion.y == 10);
    rw_world_destroy(w);
    return 0;
}

static int terrain_groups(void) {
    /* 棋盘上相邻对角不能连通，最后一个可用 short 编号之后保留原版的零尾部。 */
    enum { side=256, count=side*side };
    rw_world_config cfg = {.capacity=1,.map_width=side,.map_height=side,.tile_width=1,.tile_height=1};
    rw_tile_cost *cells = calloc(count,sizeof(*cells));
    int16_t *ids = malloc(count*sizeof(*ids));
    rw_world *w = NULL;
    CHECK(cells && ids && rw_world_create(&cfg,&w) == RW_OK);
    for (unsigned i = 0; i < count; ++i)
        if (((i / side) + (i % side)) % 2) cells[i].terrain = -1;
    CHECK(rw_world_set_cost_layer(w,RW_MOVE_LAND,cells,count) == RW_OK);
    CHECK(rw_world_get_groups(w,RW_MOVE_LAND,ids,count) == RW_OK);
    CHECK(ids[0] == 1 && ids[1] == -1 && ids[2] == 2 && ids[count-3] == INT16_MAX);
    CHECK(ids[count-2] == 0 && ids[count-1] == 0);
    memset(cells,0,count*sizeof(*cells));
    cells[1].building = -1;
    CHECK(rw_world_set_cost_layer(w,RW_MOVE_LAND,cells,count) == RW_OK);
    CHECK(rw_world_get_groups(w,RW_MOVE_LAND,ids,count) == RW_OK);
    for (int i = 0; i < count; ++i) CHECK(ids[i] == 1);
    CHECK(rw_world_get_groups(w,RW_MOVE_AIR,ids,count) == RW_NOT_FOUND);
    rw_world_destroy(w);
    free(cells);
    free(ids);
    return 0;
}

static int formation_rollback(void) {
    rw_world_config cfg = {.capacity=3,.map_width=12,.map_height=8,.tile_width=20,.tile_height=20};
    rw_tile_cost land[96] = {{0}};
    for (unsigned i=0; i<96; ++i) land[i].clearance = 4;
    rw_world *w = NULL;
    CHECK(rw_world_create(&cfg,&w) == RW_OK);
    CHECK(rw_world_set_cost_layer(w,RW_MOVE_LAND,land,96) == RW_OK);
    rw_unit_state unit = {.mass=100,.radius=7,.flags=RW_UNIT_MOBILE|RW_UNIT_ORDERABLE|RW_UNIT_ACTIVE|RW_UNIT_CAN_MOVE,
        .motion={.x=50,.y=70,.speed=1,.y_scale=1,.turn_speed=4,.acceleration=.12f}};
    rw_move_order order = {{210,90},RW_PATH_LOCKSTEP};
    uint32_t ids[] = {1,2};
    for (uint32_t id=1; id<=3; ++id) {
        unit.id = id;
        unit.motion.x += 22;
        unit.motion.push_x = id == 3 ? 1.0f : 0.0f;
        CHECK(rw_world_add(w,&unit) == RW_OK);
        if (id <= 2) CHECK(rw_world_queue_move(w,id,&order) == RW_OK);
    }
    CHECK(rw_world_form_moves(w,(uint32_t[]){1,1},2,0) == RW_INVALID);
    CHECK(rw_world_form_moves(w,ids,2,0) == RW_OK);
    rw_terrain_state water = {.movement_type=RW_MOVE_WATER};
    CHECK(rw_world_set_terrain_state(w,3,&water) == RW_OK);
    rw_formation_state formation[2], after;
    rw_unit_state units[2], actual;
    rw_collision_state collision;
    for (unsigned i=0; i<2; ++i) {
        CHECK(rw_world_get_formation(w,ids[i],&formation[i]) == RW_OK && formation[i].group_id == 1);
        CHECK(rw_world_get(w,ids[i],&units[i],&collision) == RW_OK);
    }
    for (int attempt=0; attempt<2; ++attempt) {
        CHECK(rw_world_step(w,1) == RW_NOT_FOUND);
        for (unsigned i=0; i<2; ++i) {
            rw_move_status move;
            CHECK(rw_world_get_formation(w,ids[i],&after) == RW_OK && !memcmp(&after,&formation[i],sizeof(after)));
            CHECK(rw_world_get(w,ids[i],&actual,&collision) == RW_OK && !memcmp(&actual,&units[i],sizeof(actual)));
            CHECK(rw_world_get_move(w,ids[i],&move) == RW_OK && move.count == 1 && move.elapsed == 0);
        }
    }
    CHECK(rw_world_remove(w,3) == RW_OK && rw_world_step(w,1) == RW_OK);
    CHECK(rw_world_remove(w,2) == RW_OK);
    CHECK(rw_world_get(w,1,&actual,&collision) == RW_OK && actual.leader_id == 0 && actual.leader_priority);
    CHECK(rw_world_get_formation(w,1,&after) == RW_OK && after.size == 1);
    rw_world_destroy(w);
    return 0;
}

static int move_commands(void) {
    rw_world_config cfg = {.capacity=3,.map_width=32,.map_height=32,.tile_width=20,.tile_height=20};
    rw_world *w = NULL;
    CHECK(rw_world_create(&cfg,&w) == RW_OK);
    rw_tile_cost land[1024] = {{0}};
    for (unsigned i=0; i<1024; ++i) land[i].clearance = 4;
    CHECK(RW_OK == rw_world_set_cost_layer(w,RW_MOVE_LAND,land,1024));
    rw_unit_state unit = {.mass=100,.radius=7,.flags=RW_UNIT_MOBILE|RW_UNIT_ORDERABLE|RW_UNIT_ACTIVE|RW_UNIT_CAN_MOVE,
        .motion={.x=50,.y=70,.speed=1,.y_scale=1,.turn_speed=4}};
    uint32_t ids[] = {1,2,3};
    for (uint32_t id=1; id<=3; ++id) {
        unit.id = id;
        unit.motion.x += 22;
        CHECK(RW_OK == rw_world_add(w,&unit));
    }
    rw_move_order order = {{410,390},0};
    CHECK(RW_NOT_FOUND == rw_world_command_move(w,(uint32_t[]){1,9},2,&order,0));
    CHECK(RW_INVALID == rw_world_command_move(w,(uint32_t[]){1,1},2,&order,0));
    CHECK(RW_INVALID == rw_world_command_move(w,ids,3,&order,8));
    CHECK(RW_OK == rw_world_command_move(w,ids,3,&order,0));
    rw_formation_state group;
    CHECK(RW_OK == rw_world_get_formation(w,1,&group) && group.group_id == 1 && group.size == 3);
    CHECK(RW_OK == rw_world_step(w,1));
    rw_move_status before, after;
    CHECK(RW_OK == rw_world_get_move(w,1,&before) && before.elapsed == 1);
    order.target.x += 3;
    CHECK(RW_OK == rw_world_command_move(w,ids,3,&order,RW_COMMAND_APPEND|RW_COMMAND_MERGE_TAIL));
    CHECK(RW_OK == rw_world_get_move(w,1,&after) && after.count == 1 && after.target.x == 413 && after.elapsed == 0);
    order.target.x += 3.01f;
    CHECK(RW_OK == rw_world_command_move(w,ids,3,&order,RW_COMMAND_APPEND|RW_COMMAND_MERGE_TAIL));
    CHECK(RW_OK == rw_world_get_move(w,1,&after) && after.count == 2 && after.target.x == 413);
    rw_move_order queued = {{-1,-2},0};
    CHECK(RW_OK == rw_world_get_queued_move(w,1,1,&queued) && queued.target.x == order.target.x);
    CHECK(RW_NOT_FOUND == rw_world_get_queued_move(w,1,2,&queued) && queued.target.x == order.target.x);
    for (unsigned i=2;i<RW_MOVE_QUEUE_CAPACITY;++i)
        CHECK(RW_OK == rw_world_queue_move(w,1,&order));
    /* 一个单位已满时仍向同批其他单位下令，原版不会清空满队的队首。 */
    CHECK(RW_OK == rw_world_command_move(w,ids,3,&order,RW_COMMAND_APPEND));
    CHECK(RW_OK == rw_world_get_move(w,1,&after) && after.count == RW_MOVE_QUEUE_CAPACITY && after.target.x == 413);
    CHECK(RW_OK == rw_world_get_move(w,2,&after) && after.count == 3);
    CHECK(RW_OK == rw_world_get_move(w,1,&before));
    CHECK(RW_NOT_FOUND == rw_world_command_move(w,(uint32_t[]){1,9},2,&order,0));
    CHECK(RW_OK == rw_world_get_move(w,1,&after) && !memcmp(&before,&after,sizeof(after)));
    CHECK(RW_OK == rw_world_command_move(w,ids,3,&order,0));
    CHECK(RW_OK == rw_world_get_move(w,1,&after) && after.count == 1 && after.target.x == order.target.x);
    rw_world_destroy(w);
    return 0;
}

int main(void) {
    CHECK(occupancy() == 0);
    CHECK(building_events() == 0);
    CHECK(terrain_groups() == 0);
    CHECK(synchronous_path() == 0);
    CHECK(scheduled_paths() == 0);
    CHECK(unit_paths() == 0);
    CHECK(move_orders() == 0);
    CHECK(formation_rollback() == 0);
    CHECK(move_commands() == 0);
    rw_world_config cfg = {.capacity=2, .map_width=4, .map_height=3, .tile_width=20, .tile_height=20};
    rw_world *w = NULL;
    CHECK(rw_world_create(&cfg, &w) == RW_OK);
    rw_tile_cost cells[12] = {{0}};
    cells[1 * 3 + 1] = (rw_tile_cost){0,-1,0,0};
    cells[3 * 3 + 1] = (rw_tile_cost){7,2,4,3};
    CHECK(rw_world_set_cost_layer(w, RW_MOVE_LAND, cells, 12) == RW_OK);
    rw_tile_info info;
    CHECK(rw_world_tile_info(w, RW_MOVE_LAND, 3, 1, &info) == RW_OK);
    CHECK(info.cost == 49 && info.clearance == 3 && !info.blocked);
    CHECK(rw_world_tile_info(w, RW_MOVE_LAND, 1, 1, &info) == RW_OK);
    CHECK(info.blocked && !info.blocked_ignoring_buildings && info.cost == -1);
    CHECK(rw_world_tile_info(w, RW_MOVE_AIR, -1, 0, &info) == RW_OK && info.blocked);
    CHECK(rw_world_tile_info(w, RW_MOVE_AIR, 1, 1, &info) == RW_OK && !info.blocked && info.clearance == 4);

    rw_unit_state unit = {.id=1, .mass=1, .motion={.x=19, .y=30, .push_x=5},
        .flags=RW_UNIT_ORDERABLE | RW_UNIT_MOBILE | RW_UNIT_CAN_MOVE | RW_UNIT_ACTIVE};
    rw_collision_state collision;
    rw_terrain_state terrain;
    CHECK(rw_world_add(w, &unit) == RW_OK);
    CHECK(rw_world_step(w, 1) == RW_OK);
    CHECK(rw_world_get(w, 1, &unit, &collision) == RW_OK);
    CHECK(unit.motion.x == (1.0f - 0.01f) * 20 && unit.motion.y == 30);
    CHECK(rw_world_get_terrain_state(w, 1, &terrain) == RW_OK && terrain.blocked_time == 1);
    for (int i = 1; i <= 3; ++i) {
        unit.motion.push_x = -1;
        CHECK(rw_world_set(w, &unit) == RW_OK && rw_world_step(w, 1) == RW_OK);
        CHECK(rw_world_get(w, 1, &unit, &collision) == RW_OK);
        CHECK(rw_world_get_terrain_state(w, 1, &terrain) == RW_OK);
        CHECK(terrain.clear_steps == i && terrain.blocked_time == (i == 3 ? 0 : 1));
    }
    /* 出发格也是阻挡格时，只被建筑挡住的目标允许通过。 */
    cells[1].terrain = -1;
    CHECK(rw_world_set_cost_layer(w, RW_MOVE_LAND, cells, 12) == RW_OK);
    unit.motion.x = 19;
    unit.motion.push_x = 2;
    CHECK(rw_world_set(w, &unit) == RW_OK && rw_world_step(w, 1) == RW_OK);
    CHECK(rw_world_get(w, 1, &unit, &collision) == RW_OK && unit.motion.x == 21);
    cells[3].terrain = -1;
    cells[4].terrain = -1;
    CHECK(rw_world_set_cost_layer(w, RW_MOVE_LAND, cells, 12) == RW_OK);
    unit.motion.x = unit.motion.y = 19;
    unit.motion.push_x = unit.motion.push_y = 2;
    CHECK(rw_world_set(w, &unit) == RW_OK && rw_world_step(w, 1) == RW_OK);
    CHECK(rw_world_get(w, 1, &unit, &collision) == RW_OK && unit.motion.x == 19 && unit.motion.y == 19);
    CHECK(rw_world_get_terrain_state(w, 1, &terrain) == RW_OK && terrain.blocked_time == 1);

    unit.motion.push_x = unit.motion.push_y = 2;
    CHECK(rw_world_set(w, &unit) == RW_OK);
    unit.id = 2;
    CHECK(rw_world_add(w, &unit) == RW_OK);
    rw_terrain_state water = {.movement_type=RW_MOVE_WATER};
    CHECK(rw_world_set_terrain_state(w, 2, &water) == RW_OK);
    CHECK(rw_world_step(w, 1) == RW_NOT_FOUND);
    rw_terrain_state actual;
    CHECK(rw_world_get_terrain_state(w, 1, &actual) == RW_OK && !memcmp(&actual, &terrain, sizeof(actual)));
    CHECK(rw_world_get(w, 1, &unit, &collision) == RW_OK && unit.motion.push_x == 2);
    rw_world_destroy(w);
    puts("C terrain contract checks passed");
    return 0;
}
