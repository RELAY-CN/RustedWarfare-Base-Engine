#include "rw_terrain_internal.h"
#include "rw_internal.h"

static int8_t ground_cost(rw_tile_properties tile, int32_t type) {
    uint8_t f = tile.flags;
    if (!(f & RW_TILE_PRESENT)) return 0;
    int water = type == RW_MOVE_WATER || type == RW_MOVE_HOVER || type == RW_MOVE_OVER_CLIFF_WATER;
    int cliff = type == RW_MOVE_HOVER || type == RW_MOVE_OVER_CLIFF || type == RW_MOVE_OVER_CLIFF_WATER;
    if (((f & RW_TILE_WATER) && !water) || ((f & RW_TILE_CLIFF) && !cliff) ||
        ((f & RW_TILE_LARGE_CLIFF) && type != RW_MOVE_OVER_CLIFF && type != RW_MOVE_OVER_CLIFF_WATER) ||
        (f & RW_TILE_LAVA) || (type == RW_MOVE_WATER && !(f & (RW_TILE_WATER | RW_TILE_BRIDGE))))
        return -1;
    return tile.cost;
}

static int8_t terrain_cost(rw_map_tile tile, int32_t type) {
    if (type == RW_MOVE_NONE || type == RW_MOVE_AIR) return 0;
    if (tile.override_tile.flags & RW_TILE_PRESENT) return ground_cost(tile.override_tile, type);
    /* 先判地面通行性，物件非零代价优先于地面自身的岩石代价。 */
    int8_t base_cost = tile.ground.cost;
    tile.ground.cost = 0;
    if (ground_cost(tile.ground, type) == -1) return -1;
    if (tile.item.flags & RW_TILE_PRESENT) {
        if ((type == RW_MOVE_LAND && (tile.item.flags & RW_TILE_RESOURCE)) ||
            ((tile.item.flags & RW_TILE_LARGE_CLIFF) && type != RW_MOVE_OVER_CLIFF && type != RW_MOVE_OVER_CLIFF_WATER))
            return -1;
        if (tile.item.cost) return tile.item.cost;
    }
    return tile.ground.flags & RW_TILE_PRESENT ? base_cost : 0;
}

void rw_terrain_build_layer(rw_tile_cost *cells, const rw_map_tile *tiles, int32_t type,
                            int32_t width, int32_t height) {
    size_t count = (size_t)width * (size_t)height;
    for (size_t i = 0; i < count; ++i)
        cells[i] = (rw_tile_cost){.terrain=terrain_cost(tiles[i], type)};
    rw_terrain_clearance(cells,type,width,height);
}

void rw_terrain_clearance(rw_tile_cost *cells, int32_t type, int32_t width, int32_t height) {
    int clearance = type != RW_MOVE_NONE && type != RW_MOVE_BUILDING && type != RW_MOVE_AIR;
    for (int32_t x = 0; x < width; ++x) for (int32_t y = 0; y < height; ++y) {
        size_t index = (size_t)x * (size_t)height + (size_t)y;
        int distance = 4;
        if (clearance) {
            /* 原版右侧和下侧边界采样在 size+1，左侧和上侧在 -1。 */
            if (x + 1 < distance) distance = x + 1;
            if (y + 1 < distance) distance = y + 1;
            if (width + 1 - x < distance) distance = width + 1 - x;
            if (height + 1 - y < distance) distance = height + 1 - y;
            if (cells[index].terrain == -1 || cells[index].building == -1) distance = 0;
        } else distance = -1;
        cells[index].clearance = (int8_t)distance;
    }
    if (!clearance) return;
    for (int32_t x = 0; x < width; ++x) for (int32_t y = 0; y < height; ++y) {
        if (cells[(size_t)x * (size_t)height + (size_t)y].clearance != 0) continue;
        for (int32_t dx = -3; dx <= 3; ++dx) for (int32_t dy = -3; dy <= 3; ++dy) {
            int32_t nx = x + dx, ny = y + dy;
            if (nx < 0 || nx >= width || ny < 0 || ny >= height) continue;
            int32_t ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
            int8_t distance = (int8_t)(ax > ay ? ax : ay);
            rw_tile_cost *neighbor = &cells[(size_t)nx * (size_t)height + (size_t)ny];
            if (neighbor->clearance > distance) neighbor->clearance = distance;
        }
    }
}

static int32_t java_short(int32_t value) {
    uint32_t bits = (uint32_t)value & 0xffffu;
    return bits <= INT16_MAX ? (int32_t)bits : (int32_t)bits - 65536;
}

rw_grid_point rw_terrain_grid(const rw_world_config *cfg, rw_vec2 point, int narrow) {
    int32_t x = rw_java_int(point.x * (1.0f / (float)cfg->tile_width));
    int32_t y = rw_java_int(point.y * (1.0f / (float)cfg->tile_height));
    return narrow ? (rw_grid_point){java_short(x),java_short(y)} : (rw_grid_point){x,y};
}

static void enqueue_tile(uint32_t index, int16_t id, const rw_tile_cost *cells,
                         int16_t *groups, uint32_t *queue, size_t *end) {
    if (!groups[index] && cells[index].terrain != -1) {
        groups[index] = id;
        queue[(*end)++] = index;
    }
}

void rw_terrain_build_groups(const rw_tile_cost *cells, uint32_t count, uint32_t height,
                             int16_t *groups, uint32_t *queue) {
    int32_t next = 1;
    for (uint32_t seed = 0; seed < count; ++seed) {
        if (groups[seed]) continue;
        /* 原版 short 溢出后停止扫描，剩余未标记格（含障碍）保留 0。 */
        if (next > INT16_MAX) break;
        if (cells[seed].terrain == -1) {
            groups[seed] = -1;
            continue;
        }
        int16_t id = (int16_t)next++;
        size_t end = 0;
        enqueue_tile(seed,id,cells,groups,queue,&end);
        for (size_t i = 0; i < end; ++i) {
            uint32_t cell = queue[i], y = cell % height;
            if (cell >= height) enqueue_tile(cell-height,id,cells,groups,queue,&end);
            if (cell < count-height) enqueue_tile(cell+height,id,cells,groups,queue,&end);
            if (y > 0) enqueue_tile(cell-1,id,cells,groups,queue,&end);
            if (y + 1 < height) enqueue_tile(cell+1,id,cells,groups,queue,&end);
        }
    }
}

void rw_terrain_update_clearance(rw_tile_cost *cells, const rw_world_config *cfg,
                                 const rw_unit_state *unit, rw_tile_rect rect) {
    /* 原版更新范围用单位中心和 short 坐标，不使用建筑锚点；右、下界不包含。 */
    rw_grid_point center = rw_terrain_grid(cfg,(rw_vec2){unit->motion.x,unit->motion.y},1);
    int32_t cx = center.x, cy = center.y;
    int32_t left = java_short(cx - 5 + rect.left), right = java_short(cx + 5 + rect.right);
    int32_t top = java_short(cy - 5 + rect.top), bottom = java_short(cy + 5 + rect.bottom);
    if (left < 0) left = 0;
    if (top < 0) top = 0;
    if (right > cfg->map_width) right = cfg->map_width;
    if (bottom > cfg->map_height) bottom = cfg->map_height;
    size_t height = (size_t)cfg->map_height;
    for (int32_t x = left; x < right; ++x) for (int32_t y = top; y < bottom; ++y) {
        int8_t distance = 4;
        for (int32_t dx = -3; dx <= 3; ++dx) for (int32_t dy = -3; dy <= 3; ++dy) {
            int32_t nx = x + dx, ny = y + dy;
            /* 局部算法把每个越界格当作障碍，包括 width 与 height 本身。 */
            if (nx >= 0 && nx < cfg->map_width && ny >= 0 && ny < cfg->map_height) {
                const rw_tile_cost *c = &cells[(size_t)nx * height + (size_t)ny];
                if (c->terrain != -1 && c->building != -1) continue;
            }
            int32_t ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
            int32_t d = ax > ay ? ax : ay;
            if (d < distance) distance = (int8_t)d;
        }
        cells[(size_t)x * height + (size_t)y].clearance = distance;
    }
}

void rw_terrain_mark_unit(rw_tile_cost *cells, int32_t type, const rw_world_config *cfg,
                          const rw_unit_state *unit, const rw_unit_footprint *fp) {
    if (type == RW_MOVE_AIR || (unit->flags & RW_UNIT_DEAD) || fp->kind == RW_FOOTPRINT_EXCLUDED) return;
    float sx = 1.0f / (float)cfg->tile_width, sy = 1.0f / (float)cfg->tile_height;
    int building = fp->kind == RW_FOOTPRINT_BUILDING;
    int32_t cx, cy;
    rw_tile_rect rect;
    float inner = unit->radius + 5.0f, outer = unit->radius + 10.0f;
    if (building) {
        cx = rw_java_int((unit->motion.x - fp->anchor_x + 1.0f) * sx);
        cy = rw_java_int((unit->motion.y - fp->anchor_y + 1.0f) * sy);
        rect = type == RW_MOVE_BUILDING ? fp->placement : fp->movement;
    } else {
        if (!(unit->flags & RW_UNIT_COLLIDABLE) ||
            (unit->flags & (RW_UNIT_MOVING | RW_UNIT_AIRBORNE | RW_UNIT_SUBMERGED | RW_UNIT_TRANSPORTED))) return;
        cx = rw_java_int(unit->motion.x * sx); cy = rw_java_int(unit->motion.y * sy);
        int16_t extent = outer < 10.0f ? 0 : outer < 20.0f ? 1 : 2;
        rect = (rw_tile_rect){(int16_t)-extent,(int16_t)-extent,extent,extent};
    }
    int32_t left = cx + rect.left, top = cy + rect.top;
    int32_t right = cx + rect.right, bottom = cy + rect.bottom;
    if (left < 0) left = 0;
    if (top < 0) top = 0;
    if (right >= cfg->map_width) right = cfg->map_width - 1;
    if (bottom >= cfg->map_height) bottom = cfg->map_height - 1;
    for (int32_t x = left; x <= right; ++x) for (int32_t y = top; y <= bottom; ++y) {
        rw_tile_cost *cell = &cells[(size_t)x * (size_t)cfg->map_height + (size_t)y];
        if (building) { cell->building = -1; continue; }
        float px = (float)(x * cfg->tile_width + cfg->tile_width/2);
        float py = (float)(y * cfg->tile_height + cfg->tile_height/2);
        float d = rw_distance_sq(px,py,unit->motion.x,unit->motion.y);
        /* 外圈按 Java 的 (byte)(old + 6 * 0.333) 截断，每次只加一。 */
        int value = cell->object + (d < inner * inner ? 6 : d < outer * outer ? 1 : 0);
        cell->object = (int8_t)(value > 127 ? 127 : value);
    }
}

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
