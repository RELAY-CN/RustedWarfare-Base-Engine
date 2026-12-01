#ifndef RW_TERRAIN_INTERNAL_H
#define RW_TERRAIN_INTERNAL_H
#include "rw_terrain.h"

rw_tile_info rw_terrain_sample(const rw_world_config *config, const rw_tile_cost *layer,
                               int32_t movement_type, int32_t x, int32_t y);
int32_t rw_terrain_move(const rw_world_config *config, const rw_tile_cost *layer,
                        rw_terrain_state *state, rw_motion *motion, rw_vec2 target, float delta);
#endif
