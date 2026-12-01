#include "rw_terrain_internal.h"
#include "rw_internal.h"
#include <stdlib.h>
#include <string.h>

typedef struct { int32_t pos; int64_t score; } path_node;
typedef struct { path_node *data; size_t count, capacity; } node_list;
typedef struct { node_list best, rest; int64_t minimum; } open_list;
typedef struct { int64_t cost; uint8_t dir, seen, root, closed; } visit;
typedef struct {
    const rw_tile_cost *cells;
    const int16_t *groups;
    int32_t width, height;
} path_map;
static const int8_t dx[8] = {1,1,0,-1,-1,-1,0,1};
static const int8_t dy[8] = {0,1,1,1,0,-1,-1,-1};

static int append(node_list *list, path_node node) {
    if (list->count == list->capacity) {
        if (list->capacity > SIZE_MAX / (2 * sizeof(node))) return 0;
        size_t capacity = list->capacity ? list->capacity * 2 : 64;
        path_node *data = realloc(list->data,capacity * sizeof(node));
        if (!data) return 0;
        list->data = data;
        list->capacity = capacity;
    }
    list->data[list->count++] = node;
    return 1;
}

static int offer(open_list *q, path_node node) {
    if (node.score < q->minimum) {
        for (size_t i = 0; i < q->best.count; ++i)
            if (!append(&q->rest,q->best.data[i])) return 0;
        q->best.count = 0;
        q->minimum = node.score;
    }
    return append(node.score == q->minimum ? &q->best : &q->rest,node);
}

/* 原版分两个数组管理同分节点。尾部替换和倒序收集会影响等价路线。 */
static int take(open_list *q, int32_t *pos) {
    if (!q->best.count) {
        q->minimum = INT64_MAX;
        if (!q->rest.count) return 0;
        for (size_t i = 0; i < q->rest.count; ++i)
            if (q->rest.data[i].score < q->minimum) q->minimum = q->rest.data[i].score;
        for (size_t i = q->rest.count; i-- > 0;) {
            if (q->rest.data[i].score != q->minimum) continue;
            if (!append(&q->best,q->rest.data[i])) return -1;
            q->rest.data[i] = q->rest.data[--q->rest.count];
        }
    }
    *pos = q->best.data[--q->best.count].pos;
    return 1;
}

static int32_t clip(int32_t n, int32_t size) { return n < 0 ? 0 : n < size ? n : size-1; }

float rw_path_delay(const rw_path_request *r, int32_t width, int32_t height, uint32_t flags) {
    int x = abs(clip(r->start.x,width)-clip(r->end.x,width));
    int y = abs(clip(r->start.y,height)-clip(r->end.y,height));
    int distance = x > y ? x : y;
    float delay;
    if (!(flags & RW_PATH_LOCKSTEP)) delay = distance < 1000 ? 180.0f : 360.0f;
    else if (distance < 15) delay = 12;
    else if (distance < 50) delay = 16;
    else if (distance < 200) delay = 24;
    else if (distance < 400) delay = 50;
    else if (distance < 1000) delay = 100;
    else if (distance < 2000) delay = 200;
    else delay = 300;
    return flags & RW_PATH_LOW_PRIORITY ? delay * 2 + 50 : delay;
}
static int32_t estimate(int32_t x, int32_t y, rw_grid_point target) {
    int ax = abs(x-target.x), ay = abs(y-target.y);
    return 11*(ax+ay) - 7*(ax < ay ? ax : ay);
}
static int32_t tile_cost(rw_tile_cost c) {
    return c.terrain == -1 || c.building == -1 || c.object == -1 ? -1 : c.terrain+c.building+10*c.object;
}

static int acceptable(const path_map *m, int32_t pos, int group, int allow_zero) {
    if (group < 0) return tile_cost(m->cells[pos]) != -1;
    return m->groups[pos] == group || (allow_zero && m->groups[pos] == 0);
}

static int32_t nearest(const path_map *m, rw_grid_point target, int radius, int group, int any) {
    int32_t best = -1;
    float best_distance = -1;
    int32_t right = clip(target.x+radius,m->width), bottom = clip(target.y+radius,m->height);
    for (int32_t x = clip(target.x-radius,m->width); x <= right; ++x) {
        for (int32_t y = clip(target.y-radius,m->height); y <= bottom; ++y) {
            int32_t pos = x*m->height+y;
            if (!acceptable(m,pos,group,!any)) continue;
            if (any) return pos;
            float distance = rw_distance_sq((float)x,(float)y,(float)target.x,(float)target.y);
            if (best < 0 || distance < best_distance) { best = pos; best_distance = distance; }
        }
    }
    return best;
}

static void adjust_target(const path_map *m, rw_grid_point *target, int *radius, int group, int window) {
    if (nearest(m,*target,*radius,group,1) >= 0) return;
    int32_t pos = nearest(m,*target,window,group,0);
    if (pos < 0) pos = nearest(m,*target,INT16_MAX,group,0);
    if (pos >= 0) {
        *target = (rw_grid_point){pos/m->height,pos%m->height};
        *radius = 0;
    }
}

static int direction(float heading) {
    int n = rw_java_int(heading / 360.0f * 8.0f + 0.5f);
    for (int i = 0; i < 2; ++i) {
        if (n < 0) n += 8;
        if (n > 7) n -= 8;
    }
    return n >= 0 && n < 8 ? n : 0;
}

static int turn_cost(int from, int to, int reverse) {
    int d = abs(from-to);
    if (d > 4) d = 8-d;
    static const int normal[5] = {0,4,21,25,25}, backward[5] = {0,4,21,4,0};
    return reverse ? backward[d] : normal[d];
}

static int expand(const path_map *m, const rw_path_request *r, visit *v, open_list *q,
                  int32_t pos, rw_grid_point target, int side) {
    visit *at = &v[pos];
    at->closed = 1;
    int x = pos / m->height, y = pos % m->height;
    int span = m->groups && m->cells[pos].clearance > 1 ? 1 : 2;
    int first = at->root ? 0 : at->dir-span, last = at->root ? 7 : at->dir+span;
    for (int d = first; d <= last; ++d) {
        int dir = (d+8)%8, nx = x+dx[dir], ny = y+dy[dir];
        if (nx < 0 || nx >= m->width || ny < 0 || ny >= m->height) continue;
        int next = nx*m->height+ny, cost = tile_cost(m->cells[next]);
        if (cost == -1 || v[next].closed) continue;
        if ((dir & 1) && (tile_cost(m->cells[x*m->height+ny]) == -1 ||
                          tile_cost(m->cells[nx*m->height+y]) == -1)) continue;
        int64_t total = at->cost + (dir & 1 ? 15 : 11) + cost;
        if (!at->root || !side) total += turn_cost(at->dir,dir,at->root && r->allow_reverse);
        if (m->groups) {
            int clearance = m->cells[next].clearance;
            total += (4-clearance)*(r->prefer_clearance ? 7 : 1);
            if (r->clearance_threshold > 0 && clearance <= r->clearance_threshold) total += 100;
        }
        if (v[next].seen && total >= v[next].cost) continue;
        v[next] = (visit){.cost=total,.dir=(uint8_t)dir,.seen=1};
        int64_t score = total + estimate(nx,ny,target);
        if (!offer(q,(path_node){next,score})) return 0;
    }
    return 1;
}

static int32_t parent(const visit *v, int32_t pos, int height) {
    if (v[pos].root) return -1;
    int dir = v[pos].dir;
    return pos - dx[dir]*height - dy[dir];
}

static int32_t prepare_output(rw_grid_point **out, uint32_t capacity, uint32_t *count,
                              uint32_t length, rw_grid_point **owned) {
    if (owned && length) {
        size_t bytes = (size_t)length * sizeof(**out);
        if (bytes / sizeof(**out) != length) return RW_ALLOCATION;
        *out = malloc(bytes);
        if (!*out) return RW_ALLOCATION;
        *owned = *out;
    }
    *count = length;
    return owned || capacity >= length ? RW_OK : RW_CAPACITY;
}

static int32_t emit(const visit *visits[2], const int32_t join[2], int size, int height,
                    rw_grid_point *out, uint32_t capacity, uint32_t *count, rw_grid_point **owned) {
    uint32_t lengths[2] = {0,0};
    for (int side = 0; side < 2; ++side) {
        for (int pos = join[side]; pos >= 0; pos = parent(visits[side],pos,height)) {
            if (pos >= size || ++lengths[side] > (uint32_t)size) return RW_INVALID;
        }
    }
    uint32_t n = lengths[0]+lengths[1];
    /* 原版仅在路径还有第二个格点时剔除起点。 */
    uint32_t skip = n > 1;
    int32_t status = prepare_output(&out,capacity,count,n-skip,owned);
    if (status != RW_OK) return status;
    for (int side = 0; side < 2; ++side) {
        uint32_t i = 0;
        for (int pos = join[side]; pos >= 0; pos = parent(visits[side],pos,height), ++i) {
            uint32_t index = side ? lengths[0]+i : lengths[0]-1-i;
            if (index >= skip) out[index-skip] = (rw_grid_point){pos/height,pos%height};
        }
    }
    return RW_OK;
}

int32_t rw_path_solve(const rw_tile_cost *cells, const int16_t *groups, int32_t width, int32_t height,
                      const rw_path_request *r, rw_grid_point *points, uint32_t capacity, uint32_t *count,
                      rw_grid_point **owned) {
    path_map m = {cells,groups,width,height};
    rw_grid_point start = {clip(r->start.x,width),clip(r->start.y,height)};
    rw_grid_point goal = {clip(r->end.x,width),clip(r->end.y,height)}, target = goal;
    if (start.x == goal.x && start.y == goal.y) {
        int32_t result = prepare_output(&points,capacity,count,1,owned);
        if (result != RW_OK) return result;
        points[0] = start;
        return RW_OK;
    }
    if (r->movement_type == RW_MOVE_NONE) { *count = 0; return RW_OK; }
    int size = width*height, radius = r->goal_radius;
    int32_t begin = start.x*height+start.y;
    if (groups && groups[begin] != -1) adjust_target(&m,&target,&radius,groups[begin],25);
    adjust_target(&m,&target,&radius,-1,9);
    int32_t end = target.x*height+target.y;
    visit *v[2] = {calloc((size_t)size,sizeof(visit)),calloc((size_t)size,sizeof(visit))};
    open_list q[2] = {{.minimum=INT64_MAX},{.minimum=INT64_MAX}};
    int status = RW_ALLOCATION;
    int32_t initial_score = estimate(start.x,start.y,target);
    if (!v[0] || !v[1] || !offer(&q[0],(path_node){begin,initial_score}) ||
        !offer(&q[1],(path_node){end,initial_score})) goto finish;
    v[0][begin] = (visit){.seen=1,.root=1,.dir=(uint8_t)(r->has_heading ? direction(r->heading) : 0)};
    v[1][end] = (visit){.seen=1,.root=1};
    int32_t join[2] = {-1,-1}, pos;
    int side = 0, forward = 400;
    for (;;) {
        if (forward) --forward;
        else side ^= 1;
        int available = take(&q[side],&pos);
        if (available < 0) goto finish;
        if (!available) {
            if (side) continue;
            /* 路径不通时在所有已发现节点中按列选择最接近原目标的位置。 */
            float best = -1.0f;
            for (int i = 0; i < size; ++i) if (v[0][i].seen) {
                float d = rw_distance_sq((float)(i/height),(float)(i%height),(float)goal.x,(float)goal.y);
                if (best < 0.0f || d < best) { best = d; join[0] = i; }
            }
            break;
        }
        if (v[1-side][pos].closed) {
            int previous = parent(v[side],pos,height);
            if (previous >= 0) { join[side] = previous; join[1-side] = pos; }
            break;
        }
        if (!side && (pos == end || (abs(pos/height-goal.x) <= r->goal_radius &&
                                     abs(pos%height-goal.y) <= r->goal_radius))) {
            join[0] = pos;
            break;
        }
        if (!expand(&m,r,v[side],&q[side],pos,side ? start : target,side)) goto finish;
    }
    const visit *paths[2] = {v[0],v[1]};
    status = emit(paths,join,size,height,points,capacity,count,owned);
finish:
    for (int i = 0; i < 2; ++i) { free(q[i].best.data); free(q[i].rest.data); free(v[i]); }
    return status;
}
