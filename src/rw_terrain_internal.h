#ifndef RW_TERRAIN_INTERNAL_H
#define RW_TERRAIN_INTERNAL_H
#include "rw_terrain.h"
float rw_path_delay(const rw_path_request *request, int32_t width, int32_t height, uint32_t flags);
rw_grid_point rw_terrain_grid(const rw_world_config *cfg, rw_vec2 point, int narrow);
int32_t rw_path_solve(const rw_tile_cost *cells, const int16_t *groups, int32_t width, int32_t height,
                      const rw_path_request *request, rw_grid_point *points, uint32_t capacity, uint32_t *count,
                      rw_grid_point **owned);

rw_tile_info rw_terrain_sample(const rw_world_config *config, const rw_tile_cost *layer,
                               int32_t movement_type, int32_t x, int32_t y);
void rw_terrain_build_layer(rw_tile_cost *cells, const rw_map_tile *tiles, int32_t type,
                            int32_t width, int32_t height);
void rw_terrain_clearance(rw_tile_cost *cells, int32_t type, int32_t width, int32_t height);
void rw_terrain_build_groups(const rw_tile_cost *cells, uint32_t count, uint32_t height,
                             int16_t *groups, uint32_t *queue);
void rw_terrain_update_clearance(rw_tile_cost *cells, const rw_world_config *cfg,
                                 const rw_unit_state *unit, rw_tile_rect rect);
void rw_terrain_mark_unit(rw_tile_cost *cells, int32_t type, const rw_world_config *cfg,
                          const rw_unit_state *unit, const rw_unit_footprint *footprint);
int32_t rw_terrain_move(const rw_world_config *config, const rw_tile_cost *layer,
                        rw_terrain_state *state, rw_motion *motion, rw_vec2 target, float delta);
#endif
