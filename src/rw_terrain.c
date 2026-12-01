#include "rw_terrain_internal.h"
#include "rw_internal.h"

rw_tile_info rw_terrain_sample(const rw_world_config *config, const rw_tile_cost *layer,
                               int32_t movement_type, int32_t x, int32_t y) {
    if (x < 0 || y < 0 || x >= config->map_width || y >= config->map_height)
        return (rw_tile_info){1, 1, -1, -1};
    if (movement_type == RW_MOVE_AIR) return (rw_tile_info){0, 0, 0, 4};
    rw_tile_cost cell = layer[(size_t)x * (size_t)config->map_height + (size_t)y];
    int fixed = cell.terrain == -1 || cell.object == -1;
    int blocked = fixed || cell.building == -1;
    return (rw_tile_info){blocked, fixed, blocked ? -1 : cell.terrain + cell.building + 10 * cell.object,
                          cell.clearance};
}

typedef struct terrain_view {
    const rw_world_config *config;
    const rw_tile_cost *layer;
    int32_t movement_type;
} terrain_view;

static rw_tile_info tile(terrain_view view, int32_t x, int32_t y) {
    return rw_terrain_sample(view.config, view.layer, view.movement_type, x, y);
}

static int slide(terrain_view view, rw_vec2 from, rw_vec2 to, int32_t x, int32_t y,
                 rw_vec2 *result) {
    /* 只有地图边沿附近的矩形才可能有可通行的相邻格。也避免在饱和整数上加一。 */
    if (x < -1 || y < -1 || x > view.config->map_width || y > view.config->map_height)
        return 0;
    float left = (float)x, top = (float)y, right = (float)(x + 1), bottom = (float)(y + 1);
    int down = from.y < to.y, east = from.x < to.x;
    float row = down ? top : bottom, col = east ? left : right;
    int hit = 0;
    *result = to;
    if (!tile(view, x, y + (down ? -1 : 1)).blocked &&
        rw_segments_intersect(from, to, (rw_vec2){left,row}, (rw_vec2){right,row})) {
        result->y = down ? top - 0.01f : bottom + 0.01f;
        hit = 1;
    }
    /* 同时命中两条边时，原版最后选择竖边，并保留目标 y。 */
    if (!tile(view, x + (east ? -1 : 1), y).blocked &&
        rw_segments_intersect(from, to, (rw_vec2){col,top}, (rw_vec2){col,bottom})) {
        *result = (rw_vec2){east ? left - 0.01f : right + 0.01f, to.y};
        hit = 1;
    }
    return hit;
}

int32_t rw_terrain_move(const rw_world_config *config, const rw_tile_cost *layer,
                        rw_terrain_state *state, rw_motion *motion, rw_vec2 target, float delta) {
    terrain_view view = {config, layer, state->movement_type};
    float sx = 1.0f / (float)config->tile_width, sy = 1.0f / (float)config->tile_height;
    rw_vec2 from = {motion->x * sx, motion->y * sy}, to = {target.x * sx, target.y * sy};
    int32_t x = rw_floor_int(from.x), y = rw_floor_int(from.y);
    int32_t tx = rw_floor_int(to.x), ty = rw_floor_int(to.y);
    int obstructed = 0, hold = 0;
    if ((x != tx || y != ty) && state->ignore_time == 0.0f && tile(view, tx, ty).blocked) {
        rw_vec2 edge = from;
        int hit = 0;
        if (x != tx && y != ty) {
            int vertical = tile(view, x, ty).blocked, horizontal = tile(view, tx, y).blocked;
            hold = vertical && horizontal;
            if (!hold && vertical) hit = slide(view, from, to, x, ty, &edge);
            if (!hold && !hit && horizontal) hit = slide(view, from, to, tx, y, &edge);
        }
        if (!hold && !hit) hit = slide(view, from, to, tx, ty, &edge);
        hold = !hit;
        /* 从已阻挡格进入仅被建筑占据的目标格时，原版允许脱困。 */
        if (tile(view, x, y).blocked && !tile(view, tx, ty).blocked_ignoring_buildings)
            hold = 0;
        else {
            obstructed = 1;
            if (hit) target = (rw_vec2){edge.x * (float)config->tile_width,
                                        edge.y * (float)config->tile_height};
        }
    }
    if (obstructed) {
        state->blocked_time += delta;
        state->clear_steps = 0;
        if (!rw_finite_game_value(state->blocked_time)) return RW_INVALID;
    } else if (state->blocked_time != 0.0f && delta > 0.0f) {
        ++state->clear_steps;
        if (state->clear_steps >= 3) state->blocked_time = 0.0f;
    }
    if (!hold) {
        if (!rw_finite_game_value(target.x) || !rw_finite_game_value(target.y)) return RW_INVALID;
        motion->x = target.x;
        motion->y = target.y;
    }
    return RW_OK;
}
