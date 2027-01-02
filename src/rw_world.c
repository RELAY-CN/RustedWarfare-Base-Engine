#include "rw_world.h"
#include "rw_lifecycle.h"
#include "rw_internal.h"
#include "rw_terrain_internal.h"
#include "rw_formation_internal.h"
#include <stdlib.h>
#include <string.h>

#define RW_GRID_SIDE 32u
#define RW_GRID_CELLS (RW_GRID_SIDE * RW_GRID_SIDE)
#define RW_UNIT_FLAGS_MASK 16383u
/* 原版普通队伍上限 100，另有中立和特殊队伍。 */
enum { FIRST_TEAM=-2, TEAM_LIMIT=100, TEAM_SLOTS=TEAM_LIMIT-FIRST_TEAM };

typedef struct rw_unit_route {
    rw_path_job *job;
    rw_vec2 points[RW_UNIT_PATH_CAPACITY];
    uint32_t count, truncated;
} rw_unit_route;

/* 订单共用一条队列。修复和回收的实际坐标每帧从同一个目标引用读取。 */
typedef struct rw_order {
    rw_move_order move;
    uint32_t target_id, build_kind, reclaim;
} rw_order;

typedef struct rw_world_entry {
    rw_unit_state unit;
    uint64_t creation_order;
    rw_health_state health;
    rw_income_state income;
    rw_factory_state factory;
    /* 三级矿机的两个不同动作能同时排队，每种至多一次。进度和长度仍由工厂维护。 */
    uint32_t extractor_targets[2];
    uint32_t producer_id;
    rw_builder_state builder;
    uint32_t build_cost;
    int32_t build_failure_ms;
    float paid_build_progress;
    rw_target_state targets;
    rw_target_profile target_profile;
    uint32_t *turret_targets;
    rw_turret_state *turrets;
    rw_turret_runtime *turret_runtime;
    rw_weapon_state *weapons;
    rw_weapon_ammo *ammo;
    rw_weapon_area *weapon_area;
    rw_combat_stats combat_stats;
    uint32_t turret_state_count, turret_offset;
    float target_timer;
    float attack_timer;
    rw_attachment_state attachment;
    rw_attachment_slot *attachments;
    rw_attachment_transform *attachment_transforms;
    uint32_t *attachment_targets;
    uint32_t *attachment_cargo;
    uint32_t *attachment_options;
    uint32_t *cargo, cargo_count;
    rw_transport_rules transport;
    rw_unload_rules unload;
    rw_unload_state exclusion;
    uint32_t clear_exclusion;
    uint32_t *transport_tags;
    uint32_t transport_parent_id, transport_configured;
    rw_cargo_condition cargo_condition;
    void *cargo_condition_context;
    float height;
    rw_death_fall_state fall;
    uint32_t has_fall;
    rw_event_state events;
    rw_event_listener *listeners;
    uint32_t has_health;
    rw_collision_state collision;
    rw_terrain_state terrain;
    rw_unit_footprint footprint;
    rw_formation_state formation;
    rw_unit_route *route, *incoming;
    rw_vec2 path_target;
    rw_route_driver driver;
    rw_order *orders;
    rw_order_group order_groups[RW_MOVE_QUEUE_CAPACITY];
    uint32_t order_head, order_count, order_control;
    float order_elapsed, near_time, replan_delay;
    uint32_t driving, route_index, route_cleared;
    int32_t single_node_count;
    int32_t previous, next;
    uint32_t listed, marked;
    int64_t death_ms;
    uint32_t lifecycle_enabled, death_policy, present, removed, team_registered;
    int32_t object_previous, object_next;
} rw_world_entry;

typedef struct rw_projectile {
    uint64_t creation_order;
    rw_projectile_state state;
    rw_projectile_flight flight;
    rw_projectile_area area;
    rw_vec2 ground;
    size_t hit_offset;
} rw_projectile;

typedef struct rw_projectile_list {
    rw_projectile *items;
    uint32_t count, capacity, offset;
} rw_projectile_list;

/* 各弹体按更新顺序紧邻存放已命中 ID，尾部暂存本次范围查询的候选槽号。 */
typedef struct rw_area_hits {
    uint32_t *items;
    size_t count, capacity, offset;
} rw_area_hits;

typedef struct rw_world_bank {
    rw_world_entry *entries;
    int32_t heads[RW_GRID_CELLS], tails[RW_GRID_CELLS];
    int32_t object_head, object_tail;
    uint32_t object_count;
    rw_queued_event *events;
    uint32_t event_count, event_capacity;
    uint64_t last_created;
    uint32_t last_unit_id;
    rw_projectile_list shots;
    rw_area_hits hits;
    rw_team_economy accounts[TEAM_SLOTS];
    rw_team_build_state build_resources[TEAM_SLOTS];
} rw_world_bank;

struct rw_path_job {
    rw_world *owner;
    rw_path_timing timing;
    rw_grid_point *points;
    uint32_t count;
    rw_path_job *next, **link;
};

/* 帧内扩容先保留旧数组，失败时连同原回收时机一起恢复。数组中的对象资源由事务处理。 */
typedef struct rw_unit_storage {
    rw_world_entry *current, *pending;
    uint32_t *order, *table, *queue;
    uint32_t capacity, table_size;
} rw_unit_storage;

/* 帧中规划使用新 tick 和已更新单位的位置。成功后才释放旧代价层与旧路线。 */
typedef struct rw_path_frame {
    rw_tile_cost *old_layers[RW_MOVE_TYPE_COUNT];
    int32_t refresh_ticks[RW_MOVE_TYPE_COUNT], tick, time_ms;
    uint8_t clearance_changes[RW_MOVE_TYPE_COUNT], building_changes[RW_MOVE_TYPE_COUNT];
    int routes_changed, search_index_ready;
    uint32_t next_shot, kept_shots;
    uint32_t initial_count, initial_used;
    rw_unit_storage old_storage;
} rw_path_frame;

struct rw_world {
    rw_world_config config;
    float grid_x_scale, grid_y_scale;
    uint32_t used, count, storage_capacity, table_size;
    uint64_t last_group;
    int32_t random_seed;
    float income_multiplier;
    uint8_t account_index[TEAM_SLOTS], account_count;
    uint32_t unit_limits[TEAM_SLOTS];
    uint32_t *order, *table, *queue;
    rw_world_bank current, pending;
    rw_tile_cost *layers[RW_MOVE_TYPE_COUNT];
    uint8_t *ground_flags;
    int16_t *groups[RW_MOVE_TYPE_COUNT];
    int32_t object_refresh_tick[RW_MOVE_TYPE_COUNT];
    uint8_t building_changes[RW_MOVE_TYPE_COUNT], clearance_changes[RW_MOVE_TYPE_COUNT];
    rw_path_job *waiting, *delivered;
    int terrain_enabled;
    rw_path_frame *frame;
    /* 动态清舱回调期间禁止再次修改同一世界，避免双缓冲被嵌套提交破坏。 */
    uint32_t callback_depth;
};

static void begin_step(rw_world *w);
static void commit_step(rw_world *w, int32_t time_ms, int32_t tick);
static int32_t remove_active_object(rw_world *w, uint32_t slot);
static int32_t detach_pending(rw_world *w, uint32_t slot);
static int32_t spawn_builder(rw_world *w, const rw_world_entry *center);
static void discard_event_changes(rw_world *w);
static void object_view(const rw_world_entry *entry, rw_object_state *state);

static void link_job(rw_path_job **head, rw_path_job *job) {
    job->next = *head;
    job->link = head;
    if (*head) (*head)->link = &job->next;
    *head = job;
}

static void unlink_job(rw_path_job *job) {
    *job->link = job->next;
    if (job->next) job->next->link = job->link;
}

void rw_path_job_destroy(rw_path_job *job) {
    /* 任务链表属于世界事务，回调期间不能绕过 world 入口删除它。 */
    if (!job || job->owner->callback_depth) return;
    unlink_job(job);
    free(job->points);
    free(job);
}

static void free_route(rw_unit_route *route) {
    if (route) {
        rw_path_job_destroy(route->job);
        free(route);
    }
}

static void free_motion_resources(rw_world_entry *entry) {
    free_route(entry->route);
    free_route(entry->incoming);
    free(entry->orders);
    entry->route = entry->incoming = NULL;
    entry->orders = NULL;
}

static void free_entry_resources(rw_world_entry *entry) {
    free_motion_resources(entry);
    free(entry->turret_targets);
    entry->turret_targets = NULL;
    free(entry->turrets);
    entry->turrets = NULL;
    free(entry->turret_runtime);
    entry->turret_runtime = NULL;
    free(entry->weapons);
    entry->weapons = NULL;
    free(entry->ammo);
    entry->ammo = NULL;
    free(entry->weapon_area);
    entry->weapon_area = NULL;
    entry->turret_offset = 0;
    entry->turret_state_count = 0;
    free(entry->attachments);
    entry->attachments = NULL;
    free(entry->attachment_transforms);
    entry->attachment_transforms = NULL;
    free(entry->attachment_targets);
    entry->attachment_targets = NULL;
    free(entry->attachment_cargo);
    entry->attachment_cargo = NULL;
    free(entry->attachment_options);
    entry->attachment_options = NULL;
    free(entry->cargo);
    entry->cargo = NULL;
    entry->cargo_count = 0;
    free(entry->transport_tags);
    entry->transport_tags = NULL;
    free(entry->listeners);
    entry->listeners = NULL;
}

static void unlink_object(rw_world_bank *bank, uint32_t slot) {
    rw_world_entry *e = &bank->entries[slot];
    if (!e->present) return;
    if (e->object_previous < 0) bank->object_head = e->object_next;
    else bank->entries[e->object_previous].object_next = e->object_next;
    if (e->object_next < 0) bank->object_tail = e->object_previous;
    else bank->entries[e->object_next].object_previous = e->object_previous;
    e->object_previous = e->object_next = -1;
    e->present = 0;
    --bank->object_count;
}

static void compact_active_order(rw_world *w) {
    uint32_t count = 0;
    for (uint32_t i = 0; i < w->count; ++i)
        if (w->current.entries[w->order[i]].listed) w->order[count++] = w->order[i];
    w->count = count;
}

_Static_assert(sizeof(rw_unit_state) == 152, "unit ABI layout");
_Static_assert(sizeof(rw_collision_state) == 100, "collision ABI layout");
_Static_assert(sizeof(rw_team_economy)==24 && sizeof(rw_income_state)==12,"economy ABI layout");
_Static_assert(sizeof(rw_upgrade_state)==12,"upgrade ABI layout");
_Static_assert(sizeof(rw_factory_state)==24 && sizeof(rw_team_population)==12,"factory ABI layout");
_Static_assert(sizeof(rw_builder_state)==16 && sizeof(rw_team_build_state)==8,"construction ABI layout");
_Static_assert(sizeof(rw_lifecycle_state) == 24, "lifecycle ABI layout");
_Static_assert(sizeof(rw_object_state) == 416, "object ABI layout");
_Static_assert(sizeof(rw_attachment_state) == 28, "attachment ABI layout");
_Static_assert(sizeof(rw_death_fall_state) == 24, "death fall ABI layout");
_Static_assert(sizeof(rw_transport_rules) == 24, "transport rules ABI layout");

uint32_t rw_unit_state_size(void) { return (uint32_t)sizeof(rw_unit_state); }
uint32_t rw_collision_state_size(void) { return (uint32_t)sizeof(rw_collision_state); }
uint32_t rw_team_economy_size(void) { return (uint32_t)sizeof(rw_team_economy); }
uint32_t rw_income_state_size(void) { return (uint32_t)sizeof(rw_income_state); }
uint32_t rw_upgrade_state_size(void) { return (uint32_t)sizeof(rw_upgrade_state); }
uint32_t rw_factory_state_size(void) { return (uint32_t)sizeof(rw_factory_state); }
uint32_t rw_team_population_size(void) { return (uint32_t)sizeof(rw_team_population); }
uint32_t rw_builder_state_size(void) { return (uint32_t)sizeof(rw_builder_state); }
uint32_t rw_team_build_state_size(void) { return (uint32_t)sizeof(rw_team_build_state); }
uint32_t rw_lifecycle_state_size(void) { return (uint32_t)sizeof(rw_lifecycle_state); }
uint32_t rw_object_state_size(void) { return (uint32_t)sizeof(rw_object_state); }
uint32_t rw_attachment_state_size(void) { return (uint32_t)sizeof(rw_attachment_state); }
uint32_t rw_death_fall_state_size(void) { return (uint32_t)sizeof(rw_death_fall_state); }
uint32_t rw_transport_rules_size(void) { return (uint32_t)sizeof(rw_transport_rules); }
uint32_t rw_unload_rules_size(void) { return (uint32_t)sizeof(rw_unload_rules); }
uint32_t rw_unload_state_size(void) { return (uint32_t)sizeof(rw_unload_state); }
_Static_assert(sizeof(rw_event_state) == 12, "event state ABI layout");
_Static_assert(sizeof(rw_event_listener) == 20, "event listener ABI layout");
_Static_assert(sizeof(rw_queued_event) == 36, "queued event ABI layout");
uint32_t rw_event_state_size(void) { return (uint32_t)sizeof(rw_event_state); }
uint32_t rw_event_listener_size(void) { return (uint32_t)sizeof(rw_event_listener); }
uint32_t rw_queued_event_size(void) { return (uint32_t)sizeof(rw_queued_event); }

static int32_t java_signed(uint32_t raw) {
    int32_t result;
    memcpy(&result, &raw, sizeof(result));
    return result;
}

static int32_t add_java_int(int32_t a, int32_t b) {
    return java_signed((uint32_t)a+(uint32_t)b);
}

static rw_body body_view(const rw_world_entry *entry) {
    const rw_unit_state *u = &entry->unit;
    return (rw_body){
        .x=u->motion.x, .y=u->motion.y, .push_x=u->motion.push_x, .push_y=u->motion.push_y,
        .radius=u->radius, .mass=u->mass, .formation_age=u->formation_age, .moving_time=u->moving_time,
        .id=u->id, .layer=entry->collision.layer, .team=u->team, .excluded_id=u->excluded_id,
        .leader_id=u->leader_id, .leader_priority=u->leader_priority,
        .mobile=(u->flags & RW_UNIT_MOBILE) != 0, .orderable=(u->flags & RW_UNIT_ORDERABLE) != 0,
        .push_divisor=u->push_divisor, .handles_collision=u->handles_collision,
        .last_contact=u->last_contact, .last_contact_tick=u->last_contact_tick
    };
}

static int valid_unit(const rw_unit_state *u) {
    if (!u || (u->flags & ~RW_UNIT_FLAGS_MASK) || u->collision_dirty > 1 ||
        ((u->flags & (RW_UNIT_AUTO_TARGET|RW_UNIT_BUILDER)) && !(u->flags & RW_UNIT_ORDERABLE)) ||
        ((u->flags & RW_UNIT_BUILDER) && !(u->flags & RW_UNIT_MOBILE)) ||
        !rw_valid_motion(&u->motion)) return 0;
    rw_world_entry e = {.unit=*u};
    rw_body b = body_view(&e);
    return rw_valid_body(&b);
}

static uint32_t hash_id(uint32_t id) {
    id ^= id >> 16;
    id *= UINT32_C(0x7feb352d);
    id ^= id >> 15;
    return id;
}

static int32_t find_slot(const rw_world *world, uint32_t id) {
    if (!id) return -1;
    /* 帧内生成的单位可参与寻路和碰撞，宿主回调只能读到提交前的对象。 */
    const rw_world_entry *entries=world->frame && !world->callback_depth ? world->pending.entries : world->current.entries;
    uint32_t index = hash_id(id) & (world->table_size - 1u);
    while (world->table[index]) {
        uint32_t slot = world->table[index] - 1u;
        if (entries[slot].unit.id == id) return (int32_t)slot;
        index = (index + 1u) & (world->table_size - 1u);
    }
    return -1;
}

static void index_slot(rw_world *w, uint32_t slot) {
    const rw_world_bank *bank=w->frame ? &w->pending : &w->current;
    uint32_t index = hash_id(bank->entries[slot].unit.id) & (w->table_size - 1u);
    while (w->table[index]) index = (index + 1u) & (w->table_size - 1u);
    w->table[index] = slot + 1u;
}

static void rebuild_index(rw_world *w) {
    const rw_world_bank *bank=w->frame ? &w->pending : &w->current;
    memset(w->table,0,w->table_size*sizeof(*w->table));
    for (uint32_t i=0; i<w->used; ++i) if (bank->entries[i].unit.id) index_slot(w,i);
}

static void mark_reference(rw_world *w, uint32_t id, uint32_t *length) {
    int32_t slot = find_slot(w, id);
    if (slot < 0 || w->current.entries[slot].marked) return;
    w->current.entries[slot].marked = 1;
    w->queue[(*length)++] = (uint32_t)slot;
}

static void mark_unit_references(rw_world *w, const rw_unit_state *unit, uint32_t *length) {
    mark_reference(w, unit->excluded_id, length);
    mark_reference(w, unit->leader_id, length);
    mark_reference(w, unit->last_contact, length);
}

static void collect_unreferenced(rw_world *w, const rw_unit_state *incoming) {
    for (uint32_t i = 0; i < w->used; ++i) w->current.entries[i].marked = 0;
    uint32_t length = 0;
    /* 在途弹体要保留发射者和目标，即使此时已不在活列表。 */
    for (uint32_t i=0; i<w->current.shots.count; ++i) {
        const rw_projectile_state *p=&w->current.shots.items[w->current.shots.offset+i].state;
        mark_reference(w,p->source_id,&length);
        mark_reference(w,p->target_id,&length);
    }
    const rw_area_hits *hits=&w->current.hits;
    for (size_t i=0; i<hits->count; ++i) mark_reference(w,hits->items[hits->offset+i],&length);
    /* 全对象列表中的残骸也拥有生命周期，不能因已离开活列表而被回收。 */
    for (int32_t i = w->current.object_head; i >= 0; i = w->current.entries[i].object_next)
        mark_reference(w, w->current.entries[i].unit.id, &length);
    /* 普通移除可保留空间桶引用，随后换队还可能重新登记。两者都需要保留该对象。 */
    for (uint32_t i = 0; i < w->used; ++i)
        if (w->current.entries[i].collision.cell_x >= 0 || w->current.entries[i].team_registered)
            mark_reference(w,w->current.entries[i].unit.id,&length);
    for (uint32_t i = 0; i < w->current.event_count; ++i) {
        mark_reference(w,w->current.events[i].receiver_id,&length);
        mark_reference(w,w->current.events[i].source_id,&length);
    }
    /* 添加中的单位也是根；它可能引用刚从世界移除、尚未回收的对象。 */
    if (incoming) mark_unit_references(w, incoming, &length);
    for (uint32_t i = 0; i < length; ++i) {
        rw_world_entry *e = &w->current.entries[w->queue[i]];
        mark_unit_references(w, &e->unit, &length);
        mark_reference(w,e->producer_id,&length);
        for (uint32_t j=0; j<e->order_count; ++j)
            mark_reference(w,e->orders[(e->order_head+j)%RW_MOVE_QUEUE_CAPACITY].target_id,&length);
        if (e->has_health) mark_reference(w,e->health.last_attacker_id,&length);
        mark_reference(w,e->targets.attack_target_id,&length);
        mark_reference(w,e->attachment.parent_id,&length);
        mark_reference(w,e->transport_parent_id,&length);
        mark_reference(w,e->exclusion.carrier_id,&length);
        for (uint32_t j = 0; j < e->cargo_count; ++j) mark_reference(w,e->cargo[j],&length);
        for (uint32_t j = 0; j < e->attachment.stored_slot_count; ++j)
            mark_reference(w,e->attachments[j].unit_id,&length);
        /* 数组尾部超出实际炮塔数量的槽位仍是原版对象引用。 */
        for (uint32_t j = 0; j < e->targets.stored_turret_count; ++j)
            mark_reference(w,e->turret_targets[j],&length);
        /* 候选数组未使用的旧槽位也仍是 Java 对象引用，不能提前释放。 */
        for (uint32_t j = 0; j < RW_NEIGHBOR_CAPACITY; ++j)
            mark_reference(w, e->collision.neighbors.ids[j], &length);
    }
    for (uint32_t i = 0; i < w->used; ++i) {
        if (!w->current.entries[i].marked) {
            free_entry_resources(&w->current.entries[i]);
            w->current.entries[i]=(rw_world_entry){0};
        }
    }
    rebuild_index(w);
}

static rw_unit_storage replace_storage(rw_world *w, rw_unit_storage next) {
    rw_unit_storage previous={w->current.entries,w->pending.entries,w->order,w->table,w->queue,
                              w->storage_capacity,w->table_size};
    w->current.entries=next.current;
    w->pending.entries=next.pending;
    w->order=next.order;
    w->table=next.table;
    w->queue=next.queue;
    w->storage_capacity=next.capacity;
    w->table_size=next.table_size;
    return previous;
}

static void free_storage(rw_unit_storage buffers) {
    free(buffers.current); free(buffers.pending);
    free(buffers.order); free(buffers.table); free(buffers.queue);
}

static int32_t reserve_slot(rw_world *w, const rw_unit_state *incoming, uint32_t *slot) {
    if (w->used < w->storage_capacity) { *slot = w->used++; return RW_OK; }
    /* 回收会释放已提交的资源。生产帧将回收推迟到提交成功之后。 */
    if (!w->frame) collect_unreferenced(w, incoming);
    const rw_world_bank *bank=w->frame ? &w->pending : &w->current;
    for (uint32_t i = 0; i < w->used; ++i)
        if (!bank->entries[i].unit.id) { *slot = i; return RW_OK; }
    if (w->storage_capacity > UINT32_C(0x10000000)) return RW_ALLOCATION;
    uint32_t capacity = w->storage_capacity * 2u;
    uint32_t table_size = w->table_size * 2u;
    if (SIZE_MAX / capacity < sizeof(rw_world_entry)) return RW_ALLOCATION;
    rw_unit_storage next={.capacity=capacity,.table_size=table_size};
    next.current=calloc(capacity,sizeof(*next.current));
    next.pending=calloc(capacity,sizeof(*next.pending));
    next.table=calloc(table_size,sizeof(*next.table));
    next.queue=calloc(capacity,sizeof(*next.queue));
    next.order=calloc(capacity,sizeof(*next.order));
    if (!next.current || !next.pending || !next.table || !next.queue || !next.order) {
        free_storage(next);
        return RW_ALLOCATION;
    }
    memcpy(next.current,w->current.entries,w->used*sizeof(*next.current));
    if (w->frame) memcpy(next.pending,w->pending.entries,w->used*sizeof(*next.pending));
    memcpy(next.order,w->order,w->count*sizeof(*next.order));
    rw_unit_storage old=replace_storage(w,next);
    /* 每个帧首单位至多创建一个对象，新单位首帧没有生产订单，一次翻倍足够。 */
    if (w->frame) w->frame->old_storage=old;
    else free_storage(old);
    rebuild_index(w);
    *slot = w->used++;
    return RW_OK;
}

static int32_t grid_axis(float value, float scale) {
    int32_t cell = rw_java_int(value * scale);
    return cell < 0 ? 0 : cell >= (int32_t)RW_GRID_SIDE ? (int32_t)RW_GRID_SIDE - 1 : cell;
}

static void unlink_cell(rw_world_bank *bank, uint32_t slot) {
    rw_world_entry *e = &bank->entries[slot];
    if (e->collision.cell_x < 0) return;
    uint32_t cell = (uint32_t)e->collision.cell_x * RW_GRID_SIDE + (uint32_t)e->collision.cell_y;
    if (e->previous < 0) bank->heads[cell] = e->next;
    else bank->entries[e->previous].next = e->next;
    if (e->next < 0) bank->tails[cell] = e->previous;
    else bank->entries[e->next].previous = e->previous;
    e->previous = e->next = -1;
    e->collision.cell_x = e->collision.cell_y = -1;
}

static void update_cell(const rw_world *world, rw_world_bank *bank, uint32_t slot) {
    rw_world_entry *e = &bank->entries[slot];
    if (e->unit.flags & RW_UNIT_DEAD) { unlink_cell(bank, slot); return; }
    int32_t x = grid_axis(e->unit.motion.x, world->grid_x_scale);
    int32_t y = grid_axis(e->unit.motion.y, world->grid_y_scale);
    if (x == e->collision.cell_x && y == e->collision.cell_y && e->unit.team == e->collision.cell_team)
        return;
    unlink_cell(bank, slot);
    uint32_t cell = (uint32_t)x * RW_GRID_SIDE + (uint32_t)y;
    e->collision.cell_x = x; e->collision.cell_y = y; e->collision.cell_team = e->unit.team;
    e->previous = bank->tails[cell];
    if (e->previous < 0) bank->heads[cell] = (int32_t)slot;
    else bank->entries[e->previous].next = (int32_t)slot;
    bank->tails[cell] = (int32_t)slot;
}

int32_t rw_world_create(const rw_world_config *config, rw_world **result) {
    if (!config || !result || !config->capacity || config->capacity > 1048576u ||
        config->map_width <= 0 || config->map_height <= 0 ||
        config->tile_width <= 0 || config->tile_height <= 0) return RW_INVALID;
    int64_t width = (int64_t)config->map_width * config->tile_width;
    int64_t height = (int64_t)config->map_height * config->tile_height;
    if (width < RW_GRID_SIDE || height < RW_GRID_SIDE || width > 1000000 || height > 1000000)
        return RW_INVALID;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    rw_world *w = calloc(1, sizeof(*w));
    if (!w) return RW_ALLOCATION;
    w->config = *config;
    w->income_multiplier=1.0f;
    for (int i = 0; i < RW_MOVE_TYPE_COUNT; ++i) w->object_refresh_tick[i] = -99;
    w->storage_capacity = config->capacity;
    w->grid_x_scale = 1.0f / (float)(width / RW_GRID_SIDE);
    w->grid_y_scale = 1.0f / (float)(height / RW_GRID_SIDE);
    w->table_size = 2;
    while (w->table_size < config->capacity * 2u) w->table_size *= 2u;
    w->table = calloc(w->table_size, sizeof(*w->table));
    w->order = calloc(config->capacity, sizeof(*w->order));
    w->queue = calloc(config->capacity, sizeof(*w->queue));
    w->current.entries = calloc(config->capacity, sizeof(*w->current.entries));
    w->pending.entries = calloc(config->capacity, sizeof(*w->pending.entries));
    if (!w->table || !w->order || !w->queue || !w->current.entries || !w->pending.entries) {
        rw_world_destroy(w);
        return RW_ALLOCATION;
    }
    for (uint32_t i = 0; i < RW_GRID_CELLS; ++i) w->current.heads[i] = w->current.tails[i] = -1;
    w->current.object_head = w->current.object_tail = -1;
    *result = w;
    return RW_OK;
}

void rw_world_destroy(rw_world *world) {
    if (!world) return;
    if (world->callback_depth) return;
    for (uint32_t i=0; i<world->used; ++i) free_entry_resources(&world->current.entries[i]);
    while (world->waiting) rw_path_job_destroy(world->waiting);
    while (world->delivered) rw_path_job_destroy(world->delivered);
    for (int i = 0; i < RW_MOVE_TYPE_COUNT; ++i) {
        free(world->layers[i]);
        free(world->groups[i]);
    }
    free_storage(replace_storage(world,(rw_unit_storage){0}));
    free(world->ground_flags);
    free(world->current.events);
    free(world->current.shots.items);
    free(world->current.hits.items);
    free(world);
}

static uint32_t next_unit_id(rw_world *world) {
    uint32_t id=world->pending.last_unit_id;
    do {
        if (++id==0) id=1;
    } while (find_slot(world,id)>=0);
    world->pending.last_unit_id=id;
    return id;
}

static int32_t add_unit(rw_world *world, const rw_unit_state *unit, rw_world_entry **added) {
    rw_world_bank *bank=world->frame ? &world->pending : &world->current;
    if (bank->last_created==UINT64_MAX) return RW_CAPACITY;
    if (world->count>=world->config.capacity) {
        if (!world->frame) return RW_CAPACITY;
        /* 本帧死亡的对象要等提交才从 order 中移除，已释放的活单位名额立即生效。 */
        uint32_t alive=0;
        for (uint32_t i=0; i<world->count; ++i) alive+=bank->entries[world->order[i]].listed;
        if (alive>=world->config.capacity) return RW_CAPACITY;
    }
    uint32_t slot;
    int32_t status = reserve_slot(world, unit, &slot);
    if (status != RW_OK) return status;
    rw_world_entry *e = &bank->entries[slot];
    *e = (rw_world_entry){.unit=*unit, .creation_order=++bank->last_created,
                          .collision={.layer=1, .cell_x=-1, .cell_y=-1, .cell_team=-99},
                          .paid_build_progress=1, .build_failure_ms=-9999,
                          .attachment={.slot=-1,.attached_ms=-9999,.collidable_on_detach=1},
                          .terrain={.movement_type=RW_MOVE_LAND}, .transport={.slots_needed=1},
                          .unload={.angle=180,.move_distance=70},
                          .previous=-1, .next=-1, .listed=1, .present=1,
                          .object_previous=bank->object_tail, .object_next=-1};
    if (bank->object_tail < 0) bank->object_head = (int32_t)slot;
    else bank->entries[bank->object_tail].object_next = (int32_t)slot;
    bank->object_tail = (int32_t)slot;
    ++bank->object_count;
    if (unit->id>bank->last_unit_id) bank->last_unit_id=unit->id;
    index_slot(world, slot);
    world->order[world->count++] = slot;
    if (added) *added=e;
    /* 新单位先进入世界列表；空间索引在原版对应帧阶段统一更新。 */
    return RW_OK;
}

int32_t rw_world_add(rw_world *world, const rw_unit_state *unit) {
    if (!world || world->callback_depth || !valid_unit(unit) || find_slot(world, unit->id) >= 0) return RW_INVALID;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    return add_unit(world,unit,NULL);
}

int32_t rw_world_set(rw_world *world, const rw_unit_state *unit) {
    if (!world || world->callback_depth || !valid_unit(unit)) return RW_INVALID;
    int32_t slot = find_slot(world, unit->id);
    if (slot < 0 || !world->current.entries[slot].listed) return RW_NOT_FOUND;
    if ((unit->flags ^ world->current.entries[slot].unit.flags) & (RW_UNIT_MOBILE | RW_UNIT_ORDERABLE | RW_UNIT_BUILDER))
        return RW_INVALID;
    /* 生命值装入后 DEAD/ACTIVE 是其投影，禁止另一入口建立矛盾事实源。 */
    if (world->current.entries[slot].has_health &&
        ((unit->flags ^ world->current.entries[slot].unit.flags) & (RW_UNIT_DEAD | RW_UNIT_ACTIVE)))
        return RW_INVALID;
    const rw_world_entry *e = &world->current.entries[slot];
    if (e->lifecycle_enabled && ((unit->flags & RW_UNIT_ATTACHED) != 0) != (e->attachment.parent_id != 0))
        return RW_INVALID;
    if (e->attachment.parent_id && (unit->flags & RW_UNIT_COLLIDABLE)) return RW_INVALID;
    if (e->transport_configured && ((unit->flags & RW_UNIT_TRANSPORTED) != 0) != (e->transport_parent_id != 0))
        return RW_INVALID;
    if (unit->excluded_id!=e->unit.excluded_id) world->current.entries[slot].clear_exclusion=0;
    world->current.entries[slot].unit = *unit;
    return RW_OK;
}

int32_t rw_world_get(const rw_world *world, uint32_t id,
                     rw_unit_state *unit, rw_collision_state *collision) {
    if (!world || !unit || !collision || rw_ranges_overlap(unit, sizeof(*unit), collision, sizeof(*collision)))
        return RW_INVALID;
    int32_t slot = find_slot(world, id);
    if (slot < 0 || !world->current.entries[slot].listed) return RW_NOT_FOUND;
    *unit = world->current.entries[slot].unit;
    *collision = world->current.entries[slot].collision;
    return RW_OK;
}

int32_t rw_world_remove(rw_world *world, uint32_t id) {
    if (!world || world->callback_depth) return RW_INVALID;
    int32_t slot = find_slot(world, id);
    if (slot < 0 || !world->current.entries[slot].listed) return RW_NOT_FOUND;
    return remove_active_object(world,(uint32_t)slot);
}

uint32_t rw_world_count(const rw_world *world) {
    if (!world) return 0;
    return world->frame ? world->frame->initial_count : world->count;
}

/* 索引从一开始，零表示尚未装入。帧只复制已配置的队伍，按队号访问和编码。 */
static int32_t account_slot(const rw_world *w, int32_t team) {
    if (team<FIRST_TEAM || team>=TEAM_LIMIT) return RW_INVALID;
    uint8_t index=w->account_index[team-FIRST_TEAM];
    return index ? (int32_t)index-1 : RW_NOT_FOUND;
}

int32_t rw_world_set_team_economy(rw_world *w, int32_t team, const rw_team_economy *economy) {
    if (!w || w->callback_depth || !economy || !isfinite(economy->credits) || !isfinite(economy->pending_credits))
        return RW_INVALID;
    int32_t slot=account_slot(w,team);
    if (slot==RW_INVALID) return RW_INVALID;
    if (slot==RW_NOT_FOUND) {
        slot=w->account_count++;
        w->account_index[team-FIRST_TEAM]=w->account_count;
        w->unit_limits[slot]=w->config.capacity;
    }
    w->current.accounts[slot]=*economy;
    return RW_OK;
}

int32_t rw_world_get_team_economy(const rw_world *w, int32_t team, rw_team_economy *economy) {
    if (!w || !economy) return RW_INVALID;
    int32_t slot=account_slot(w,team);
    if (slot<0) return slot;
    *economy=w->current.accounts[slot];
    return RW_OK;
}

int32_t rw_world_set_income_multiplier(rw_world *w, float multiplier) {
    if (!w || w->callback_depth || !rw_finite_game_value(multiplier) || multiplier<0) return RW_INVALID;
    w->income_multiplier=multiplier;
    return RW_OK;
}

int32_t rw_world_get_income_multiplier(const rw_world *w, float *multiplier) {
    if (!w || !multiplier) return RW_INVALID;
    *multiplier=w->income_multiplier;
    return RW_OK;
}

typedef struct rw_building_type {
    float build_rate[3], period, income[3];
    uint32_t cost;
    float health, mass, radius;
    rw_tile_rect area;
    int on_resource;
} rw_building_type;

/* 施工速率已乘目标科技等级系数。随包 fabricatorT3 的 techLevel 仍为 2。
 * 原生建筑每 10 帧结算四分之一，1.15 替换类型每 40 帧结算全额。 */
static const rw_building_type building_types[]={
    [RW_INCOME_EXTRACTOR]={{.001f,.0005f,.00025f},10,{8,12,18},700,800,3000,18,{0,-1,0,0},1},
    [RW_INCOME_FABRICATOR]={{.0006f,.0003f,.00015f},10,{2,7,14},1500,800,3000,25,{-1,-1,1,1},0},
    [RW_INCOME_COMMAND_CENTER]={.build_rate={.0005f},.period=10,.income={18},.cost=3000},
    [RW_INCOME_EXTRACTOR_115]={{.001f,.0005f,.00025f},40,{8,12,20},700,800,9000,18,{0,0,0,0},1},
    [RW_INCOME_FABRICATOR_115]={{.0005f,.0002f,.00015f},40,{2,7,14},2200,500,9000,20,{-1,-1,1,1},0},
    [RW_INCOME_EXTRACTOR_OVERCLOCKED]={{0,0,.00025f},40,{0,0,30},14100,1100,9000,18,{0,0,0,0},1},
    [RW_INCOME_EXTRACTOR_REINFORCED]={{0,0,.00025f},40,{0,0,20},10100,4700,9000,18,{0,0,0,0},1}
};

/* 1.15 随包制造仪只有一个不主动射击的炮塔。仅在宿主未装入槽位时按类型建立初始状态。 */
static int32_t init_fabricator_turret(rw_world_entry *entry, uint32_t kind, uint32_t policy) {
    if (kind!=RW_INCOME_FABRICATOR_115 || !(policy&RW_DEATH_BUILDING) || entry->turret_state_count ||
        entry->targets.turret_count || entry->targets.stored_turret_count) return RW_OK;
    uint32_t *targets=calloc(1,sizeof(*targets));
    rw_turret_state *turrets=calloc(2,sizeof(*turrets));
    rw_turret_runtime *runtime=calloc(2,sizeof(*runtime));
    if (!targets || !turrets || !runtime) {
        free(targets);
        free(turrets);
        free(runtime);
        return RW_ALLOCATION;
    }
    turrets[0].motion=(rw_turret_motion){.turn_speed=8,.turn_acceleration=-1,.turn_deceleration=-1};
    runtime[0]=(rw_turret_runtime){.linked_turret=-1,.aim_tolerance=5,.reload_delay=50,.flags=RW_TURRET_RETURN_TO_IDLE};
    entry->targets.turret_count=entry->targets.stored_turret_count=1;
    entry->turret_state_count=1;
    entry->turret_targets=targets;
    entry->turrets=turrets;
    entry->turret_runtime=runtime;
    return RW_OK;
}

int32_t rw_world_set_income(rw_world *w, uint32_t id, const rw_income_state *income) {
    if (!w || w->callback_depth || !income || !rw_finite_game_value(income->timer) ||
        income->kind>=sizeof(building_types)/sizeof(*building_types)) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    rw_world_entry *entry=&w->current.entries[slot];
    if (income->kind==RW_INCOME_NONE) {
        if (income->level || income->timer!=0.0f) return RW_INVALID;
    } else if (!(entry->unit.flags&RW_UNIT_ORDERABLE) || (entry->unit.flags&RW_UNIT_BUILDER) ||
               !income->level || income->level>3 ||
               !building_types[income->kind].income[income->level-1]) return RW_INVALID;
    if (entry->income.kind!=income->kind || entry->income.level!=income->level) {
        if (entry->factory.count) return RW_INVALID;
        int32_t status=init_fabricator_turret(entry,income->kind,entry->death_policy);
        if (status!=RW_OK) return status;
        entry->factory=(rw_factory_state){0};
    }
    entry->income=*income;
    return RW_OK;
}

int32_t rw_world_get_income(const rw_world *w, uint32_t id, rw_income_state *income) {
    if (!w || !income) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    *income=w->current.entries[slot].income;
    return RW_OK;
}

static void add_credits(rw_team_economy *account, float amount) {
    /* 先按 binary32 计算增量，最后一次加法才提升到队伍的 binary64 余额。 */
    account->credits+=(double)amount;
    if (account->credits>999999999.0) account->credits=999999999.0;
}

int32_t rw_world_add_credits(rw_world *w, int32_t team, float amount) {
    if (!w || w->callback_depth || !isfinite(amount)) return RW_INVALID;
    int32_t slot=account_slot(w,team);
    if (slot<0) return slot;
    if (rw_check_float_environment()!=RW_OK) return RW_FLOAT_ENV;
    add_credits(&w->current.accounts[slot],amount);
    return RW_OK;
}

static uint32_t spend_credits(rw_team_economy *account, double amount) {
    if (amount>0 && account->credits<amount) return 0;
    account->credits-=amount;
    return 1;
}

int32_t rw_world_try_spend_credits(rw_world *w, int32_t team, double amount, uint32_t *paid) {
    if (!w || w->callback_depth || !paid || !isfinite(amount) || amount<0.0) return RW_INVALID;
    int32_t slot=account_slot(w,team);
    if (slot<0) return slot;
    if (rw_check_float_environment()!=RW_OK) return RW_FLOAT_ENV;
    *paid=spend_credits(&w->current.accounts[slot],amount);
    return RW_OK;
}

int32_t rw_world_set_team_unit_limit(rw_world *w, int32_t team, uint32_t limit) {
    if (!w || w->callback_depth || limit>INT32_MAX) return RW_INVALID;
    int32_t slot=account_slot(w,team);
    if (slot<0) return slot;
    w->unit_limits[slot]=limit;
    return RW_OK;
}

int32_t rw_world_get_team_population(const rw_world *w, int32_t team, rw_team_population *population) {
    if (!w || !population) return RW_INVALID;
    int32_t slot=account_slot(w,team);
    if (slot<0) return slot;
    uint64_t units=0,queued=0;
    for (uint32_t i=0; i<w->used; ++i) {
        const rw_world_entry *entry=&w->current.entries[i];
        if (entry->unit.team!=team) continue;
        if (entry->income.kind==RW_INCOME_COMMAND_CENTER) queued+=entry->factory.count;
        if (entry->team_registered && !entry->income.kind && entry->footprint.kind!=RW_FOOTPRINT_BUILDING) ++units;
    }
    if (units+queued>UINT32_MAX) return RW_CAPACITY;
    *population=(rw_team_population){w->unit_limits[slot],(uint32_t)(units+queued),(uint32_t)queued};
    return RW_OK;
}

/* 原生订单记录生命增量，随包 convertTo 记录换型后的生命上限。秒数按每秒 60 步换算。 */
static const struct { double cost; float rate, health; } factory_orders[][2]={
    [RW_INCOME_EXTRACTOR]={{1200,.0006f,200},{2500,.0003f,1000}},
    [RW_INCOME_FABRICATOR]={{3000,.0003f,500},{5000,.0002f,1300}},
    [RW_INCOME_COMMAND_CENTER]={{500,.002f,0}},
    [RW_INCOME_EXTRACTOR_115]={{1400,.0006f,1000},{4000,.0003f,2000}},
    /* 65.6s 和 93.3s 的原版 binary32 结果。MSVC 严格浮点模式禁止静态初始化时做除法。 */
    [RW_INCOME_FABRICATOR_115]={{4400,2.5406503e-4f,1000},{7500,1.7863522e-4f,2200}}
};

/* 强化矿机标价 10100，动作只收 3000。退回普通形态是独立的免费动作，完成时给付资金。 */
static const struct { double cost, refund; float rate, return_rate; } extractor_actions[]={
    [RW_INCOME_EXTRACTOR_OVERCLOCKED]={8000,4000,.0002f,3.3333333e-4f},
    [RW_INCOME_EXTRACTOR_REINFORCED]={3000,2000,.0007f,.003f}
};

static int extractor_variant(uint32_t kind) {
    return kind==RW_INCOME_EXTRACTOR_OVERCLOCKED || kind==RW_INCOME_EXTRACTOR_REINFORCED;
}

static int32_t refund_orders(rw_world *w, rw_world_bank *bank, rw_world_entry *entry, uint32_t index, uint32_t count) {
    int32_t slot=account_slot(w,entry->unit.team);
    if (slot<0) return slot;
    if (rw_check_float_environment()!=RW_OK) return RW_FLOAT_ENV;
    /* 原版退费直接加回造价，绕过收入倍率和余额上限，工厂进度保留至下个有效帧。 */
    if (entry->extractor_targets[0]) {
        for (uint32_t i=index; i<index+count; ++i)
            bank->accounts[slot].credits+=extractor_actions[entry->extractor_targets[i]].cost;
        if (!index) {
            entry->extractor_targets[0]=count<entry->factory.count ? entry->extractor_targets[1] : 0;
            entry->factory.item_progress=-1;
        }
        entry->extractor_targets[1]=0;
    } else {
        double cost=factory_orders[entry->income.kind][entry->income.level-1].cost;
        for (uint32_t i=0; i<count; ++i) bank->accounts[slot].credits+=cost;
    }
    entry->factory.count-=count;
    if (!entry->factory.count) entry->factory.item_progress=0;
    return RW_OK;
}

static int32_t factory_order(rw_world *w, uint32_t id, uint32_t target_level, uint32_t target_kind,
                             uint32_t cancel, uint32_t *accepted) {
    if (!w || w->callback_depth || !accepted || cancel>1) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    rw_world_entry *entry=&w->current.entries[slot];
    if (!entry->listed || !entry->has_health || entry->health.dead) return RW_NOT_FOUND;
    rw_income_state *income=&entry->income;
    rw_factory_state *queue=&entry->factory;
    int builder=income->kind==RW_INCOME_COMMAND_CENTER;
    uint32_t index=0;
    if (target_kind) {
        int available=target_kind==RW_INCOME_EXTRACTOR_115 ? extractor_variant(income->kind) :
            income->kind==RW_INCOME_EXTRACTOR_115 && income->level==3;
        /* 仅这两种换型可同时存在。其他工厂可能积累更多相同订单，不能按其数量遍历换型槽。 */
        if (entry->extractor_targets[0]!=target_kind) index=1;
        int queued=entry->extractor_targets[index]==target_kind;
        if (!available || queued!=(cancel!=0)) {
            *accepted=0;
            return RW_OK;
        }
    } else if (income->kind==RW_INCOME_NONE || income->kind>=sizeof(factory_orders)/sizeof(*factory_orders) ||
               (cancel && !queue->count) ||
               (builder ? target_level!=0 : target_level!=income->level+1 || (!cancel && queue->count))) {
        *accepted=0;
        return RW_OK;
    }
    if (cancel) {
        int32_t result=refund_orders(w,&w->current,entry,index,1);
        if (result!=RW_OK) return result;
        *accepted=1;
    } else {
        if (builder) {
            rw_team_population population;
            int32_t status=rw_world_get_team_population(w,entry->unit.team,&population);
            if (status!=RW_OK) return status;
            if (population.occupied>=population.limit) {
                *accepted=0;
                return RW_OK;
            }
        }
        double cost=target_kind ? extractor_actions[target_kind].cost : factory_orders[income->kind][income->level-1].cost;
        int32_t result=rw_world_try_spend_credits(w,entry->unit.team,cost,accepted);
        if (result!=RW_OK || !*accepted) return result;
        if (target_kind) entry->extractor_targets[queue->count]=target_kind;
        if (!queue->count) queue->item_progress=-1;
        ++queue->count;
    }
    if (entry->lifecycle_enabled) entry->team_registered=1;
    return RW_OK;
}

int32_t rw_world_try_upgrade(rw_world *w, uint32_t id, uint32_t target_level,
                             uint32_t cancel, uint32_t *accepted) {
    if (target_level<2 || target_level>3) return RW_INVALID;
    return factory_order(w,id,target_level,0,cancel,accepted);
}

int32_t rw_world_try_produce_builder(rw_world *w, uint32_t id, uint32_t cancel, uint32_t *accepted) {
    return factory_order(w,id,0,0,cancel,accepted);
}

int32_t rw_world_try_convert_extractor(rw_world *w, uint32_t id, uint32_t target_kind,
                                       uint32_t cancel, uint32_t *accepted) {
    if (target_kind!=RW_INCOME_EXTRACTOR_115 && !extractor_variant(target_kind)) return RW_INVALID;
    return factory_order(w,id,0,target_kind,cancel,accepted);
}

int32_t rw_world_get_queued_extractor_kind(const rw_world *w, uint32_t id, uint32_t index, uint32_t *kind) {
    if (!w || !kind) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    const rw_world_entry *entry=&w->current.entries[slot];
    if (index>=entry->factory.count) return RW_NOT_FOUND;
    *kind=entry->extractor_targets[0] ? entry->extractor_targets[index] : 0;
    return RW_OK;
}

int32_t rw_world_set_rally(rw_world *w, uint32_t id, const rw_vec2 *point) {
    if (!w || w->callback_depth || (point && (!rw_finite_game_value(point->x) || !rw_finite_game_value(point->y))))
        return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    rw_world_entry *entry=&w->current.entries[slot];
    if (!entry->listed || (entry->unit.flags&RW_UNIT_DEAD)) return RW_NOT_FOUND;
    if (entry->income.kind!=RW_INCOME_COMMAND_CENTER) return RW_INVALID;
    entry->factory.has_rally=point!=NULL;
    entry->factory.rally=point ? *point : (rw_vec2){0};
    return RW_OK;
}

int32_t rw_world_get_factory(const rw_world *w, uint32_t id, rw_factory_state *state) {
    if (!w || !state) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    *state=w->current.entries[slot].factory;
    return RW_OK;
}

int32_t rw_world_get_producer_id(const rw_world *w, uint32_t id, uint32_t *producer_id) {
    if (!w || !producer_id) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    *producer_id=w->current.entries[slot].producer_id;
    return RW_OK;
}

int32_t rw_world_get_builder(const rw_world *w, uint32_t id, rw_builder_state *state) {
    if (!w || !state) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0 || !(w->current.entries[slot].unit.flags&RW_UNIT_BUILDER)) return RW_NOT_FOUND;
    *state=w->current.entries[slot].builder;
    return RW_OK;
}

int32_t rw_world_get_build_failure_ms(const rw_world *w, uint32_t id, int32_t *time_ms) {
    if (!w || !time_ms) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0 || !(w->current.entries[slot].unit.flags&RW_UNIT_BUILDER)) return RW_NOT_FOUND;
    *time_ms=w->current.entries[slot].build_failure_ms;
    return RW_OK;
}

int32_t rw_world_set_build_cost(rw_world *w, uint32_t id, uint32_t credits) {
    if (!w || w->callback_depth || credits>INT32_MAX) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    w->current.entries[slot].build_cost=credits;
    return RW_OK;
}

int32_t rw_world_get_build_cost(const rw_world *w, uint32_t id, uint32_t *credits) {
    if (!w || !credits) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    *credits=w->current.entries[slot].build_cost;
    return RW_OK;
}

int32_t rw_world_get_team_build_state(const rw_world *w, int32_t team, rw_team_build_state *state) {
    if (!w || !state) return RW_INVALID;
    int32_t slot=account_slot(w,team);
    if (slot<0) return slot;
    *state=w->current.build_resources[slot];
    return RW_OK;
}

int32_t rw_world_get_upgrade(const rw_world *w, uint32_t id, rw_upgrade_state *state) {
    if (!w || !state) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    const rw_world_entry *entry=&w->current.entries[slot];
    const rw_factory_state *queue=&entry->factory;
    if (entry->income.kind==RW_INCOME_COMMAND_CENTER || entry->income.level==3) *state=(rw_upgrade_state){0};
    else *state=(rw_upgrade_state){queue->count ? entry->income.level+1 : 0,queue->progress,queue->item_progress};
    return RW_OK;
}

static int bundled_building(uint32_t kind) {
    return kind==RW_INCOME_EXTRACTOR_115 || kind==RW_INCOME_FABRICATOR_115;
}

static void convert_building(rw_world_entry *entry, float health, float shield) {
    /* 随包换型按原比例重算生命、护盾，保留收入计时，清除旧造价的分批费用覆盖。 */
    rw_health_state *hp=&entry->health;
    hp->health=hp->max_health==0 ? health : hp->health/hp->max_health*health;
    hp->max_health=health;
    hp->shield=hp->max_shield==0 ? shield : hp->shield/hp->max_shield*shield;
    hp->max_shield=shield;
    entry->build_cost=0;
}

static int32_t finish_extractor_conversion(rw_world *w, rw_world_entry *entry, uint32_t target) {
    /* 转型后旧形态的队尾动作全部失效，原版按实际支付的金额退还。 */
    if (entry->factory.count==2) {
        int32_t result=refund_orders(w,&w->pending,entry,1,1);
        if (result!=RW_OK) return result;
    }
    if (target==RW_INCOME_EXTRACTOR_115) {
        int32_t account=account_slot(w,entry->unit.team);
        if (account<0) return account;
        w->pending.accounts[account].credits+=extractor_actions[entry->income.kind].refund;
        convert_building(entry,factory_orders[target][1].health,0);
    } else {
        convert_building(entry,building_types[target].health,target==RW_INCOME_EXTRACTOR_REINFORCED ? 800.0f : 0.0f);
    }
    entry->income.kind=target;
    entry->extractor_targets[0]=0;
    entry->factory=(rw_factory_state){0};
    return rw_valid_health(&entry->health) ? RW_OK : RW_INVALID;
}

static void regenerate_reinforced_extractor(rw_health_state *hp, float delta) {
    /* 强化矿机在处理当帧订单前恢复，换型生效帧从新类型取得初始护盾。 */
    if (hp->health<hp->max_health) {
        hp->health+=.1f*delta;
        if (hp->health>hp->max_health) hp->health=hp->max_health;
    }
    if (hp->max_shield==0) return;
    hp->shield=rw_clamp(hp->shield+.15f*delta,0,hp->max_shield);
    if (hp->shield_hit!=0) {
        hp->shield_hit-=hp->shield_hit*.02f*delta;
        hp->shield_hit=rw_approach_zero(hp->shield_hit,4.0f*delta);
        if (hp->shield_hit>50) hp->shield_hit=50;
    }
}

static int32_t step_factory(rw_world *w, rw_world_entry *entry, float delta) {
    rw_income_state *income=&entry->income;
    rw_factory_state *order=&entry->factory;
    /* 工厂先推进队首，完工帧按新等级入账。取消后立即重下单从零开始。 */
    if (!order->count) {
        order->progress=0;
        return RW_OK;
    }
    uint32_t tier=income->level-1;
    if (order->item_progress<0) order->progress=0;
    uint32_t target=entry->extractor_targets[0];
    float rate;
    if (target==RW_INCOME_EXTRACTOR_115) rate=extractor_actions[income->kind].return_rate;
    else if (target) rate=extractor_actions[target].rate;
    else rate=factory_orders[income->kind][tier].rate;
    order->progress+=rate*delta;
    order->item_progress=order->progress;
    if (order->progress<1) return RW_OK;
    if (target) return finish_extractor_conversion(w,entry,target);
    --order->count;
    order->progress=0;
    order->item_progress=order->count ? -1.0f : 0.0f;
    if (income->kind==RW_INCOME_COMMAND_CENTER) return spawn_builder(w,entry);
    float health=factory_orders[income->kind][tier].health;
    if (bundled_building(income->kind)) {
        convert_building(entry,health,0);
    } else {
        entry->health.health+=health;
        entry->health.max_health+=health;
    }
    if (!rw_valid_health(&entry->health)) return RW_INVALID;
    ++income->level;
    return RW_OK;
}

static int32_t step_income(rw_world *w, rw_world_entry *entry, float delta) {
    rw_income_state *income=&entry->income;
    const rw_building_type *type=&building_types[income->kind];
    income->timer+=delta;
    /* 原版每次更新最多结算一个周期，超过的时间留给后续帧。 */
    float period=type->period;
    if (income->timer<=period-0.1f) return RW_OK;
    income->timer-=period;
    if (!rw_finite_game_value(income->timer)) return RW_INVALID;
    int32_t slot=account_slot(w,entry->unit.team);
    if (slot<0) return slot;
    rw_team_economy *account=&w->pending.accounts[slot];
    float amount=type->income[income->level-1]*(period/40.0f);
    int32_t difficulty=account->ai_difficulty;
    if (difficulty) {
        float factor=1.0f+(float)difficulty*(difficulty>0 ? 0.4f:0.3f);
        if (difficulty==3) factor+=1.5f;
        if (factor<0.1f) factor=0.1f;
        amount*=factor;
    }
    add_credits(account,amount*w->income_multiplier);
    return RW_OK;
}

static void update_active_flag(rw_world_entry *entry) {
    if (entry->health.build_progress >= 1) entry->unit.flags |= RW_UNIT_ACTIVE;
    else entry->unit.flags &= ~(uint32_t)RW_UNIT_ACTIVE;
}

int32_t rw_world_set_health(rw_world *w, uint32_t id, const rw_health_state *state) {
    if (!w || w->callback_depth || !rw_valid_health(state)) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].listed) return RW_NOT_FOUND;
    if (state->last_attacker_id && find_slot(w,state->last_attacker_id) < 0) return RW_NOT_FOUND;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    rw_world_entry *e = &w->current.entries[slot];
    if ((e->lifecycle_enabled || e->factory.count) && state->dead != e->health.dead) return RW_INVALID;
    e->health = *state;
    e->has_health = 1;
    e->unit.flags &= ~(uint32_t)RW_UNIT_DEAD;
    if (state->dead) e->unit.flags |= RW_UNIT_DEAD;
    update_active_flag(e);
    return RW_OK;
}

static void apply_build_progress(rw_world_entry *entry, float progress) {
    int completed=entry->health.build_progress >= 1;
    /* 原版在跨越完工阈值时重新登记，重复完工保留快照中可能超过 1 的原值。 */
    if (completed && progress >= 1) return;
    if (completed != (progress >= 1)) entry->team_registered=1;
    entry->health.build_progress=progress >= 1 ? 1.0f : progress;
    update_active_flag(entry);
}

int32_t rw_world_set_build_progress(rw_world *w, uint32_t id, float progress) {
    if (!w || w->callback_depth || !rw_finite_game_value(progress)) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].listed || !w->current.entries[slot].lifecycle_enabled)
        return RW_NOT_FOUND;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    apply_build_progress(&w->current.entries[slot],progress);
    return RW_OK;
}

int32_t rw_world_set_paid_build_progress(rw_world *w, uint32_t id, float progress) {
    if (!w || w->callback_depth || !rw_finite_game_value(progress)) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot < 0) return RW_NOT_FOUND;
    w->current.entries[slot].paid_build_progress=progress;
    return RW_OK;
}

int32_t rw_world_get_paid_build_progress(const rw_world *w, uint32_t id, float *progress) {
    if (!w || !progress) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot < 0) return RW_NOT_FOUND;
    *progress=w->current.entries[slot].paid_build_progress;
    return RW_OK;
}

int32_t rw_world_get_health(const rw_world *w, uint32_t id, rw_health_state *state) {
    if (!w || !state) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].listed || !w->current.entries[slot].has_health)
        return RW_NOT_FOUND;
    *state = w->current.entries[slot].health;
    return RW_OK;
}

int32_t rw_world_health_damage(rw_world *w, uint32_t id, float amount,
                               const rw_damage_factors *factors, uint32_t attacker_id,
                               rw_damage_result *result) {
    if (!w || w->callback_depth || !result) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].listed || !w->current.entries[slot].has_health ||
        (attacker_id && find_slot(w,attacker_id) < 0)) return RW_NOT_FOUND;
    /* 基础入口不改变死亡/建造状态，二者投影在此保持不变。 */
    return rw_health_damage(&w->current.entries[slot].health,amount,factors,attacker_id,w->config.time_ms,result);
}

int32_t rw_world_health_repair(rw_world *w, uint32_t id, float amount, const rw_damage_factors *factors) {
    if (!w || w->callback_depth) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].listed || !w->current.entries[slot].has_health)
        return RW_NOT_FOUND;
    return rw_health_repair(&w->current.entries[slot].health,amount,factors);
}

int32_t rw_world_set_targets(rw_world *w, uint32_t id, const rw_target_state *state,
                             const uint32_t *turret_target_ids) {
    if (!w || w->callback_depth || !state || state->turret_count > INT32_MAX || state->stored_turret_count > INT32_MAX ||
        (state->stored_turret_count && (!turret_target_ids || state->turret_count > state->stored_turret_count)))
        return RW_INVALID;
    size_t bytes = (size_t)state->stored_turret_count * sizeof(*turret_target_ids);
    if (bytes / sizeof(*turret_target_ids) != state->stored_turret_count) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0) return RW_NOT_FOUND;
    rw_world_entry *e = &w->current.entries[slot];
    if (state->attack_target_id && !(e->unit.flags & RW_UNIT_ORDERABLE)) return RW_INVALID;
    if (e->turret_runtime && (!state->stored_turret_count || state->turret_count!=e->turret_state_count))
        return RW_INVALID;
    if (state->attack_target_id && find_slot(w,state->attack_target_id) < 0) return RW_NOT_FOUND;
    for (uint32_t i = 0; i < state->stored_turret_count; ++i)
        if (turret_target_ids[i] && find_slot(w,turret_target_ids[i]) < 0) return RW_NOT_FOUND;
    uint32_t *copy = NULL;
    if (bytes) {
        copy = malloc(bytes);
        if (!copy) return RW_ALLOCATION;
        memcpy(copy,turret_target_ids,bytes);
    }
    free(e->turret_targets);
    e->turret_targets = copy;
    e->targets = *state;
    return RW_OK;
}

int32_t rw_world_get_targets(const rw_world *w, uint32_t id, rw_target_state *state,
                             uint32_t *turret_target_ids, uint32_t capacity) {
    size_t bytes = (size_t)capacity * sizeof(*turret_target_ids);
    if (!w || !state || (capacity && (!turret_target_ids || bytes / sizeof(*turret_target_ids) != capacity ||
        rw_ranges_overlap(state,sizeof(*state),turret_target_ids,bytes)))) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0) return RW_NOT_FOUND;
    const rw_world_entry *e = &w->current.entries[slot];
    *state = e->targets;
    if (capacity < state->stored_turret_count) return RW_CAPACITY;
    if (state->stored_turret_count)
        memcpy(turret_target_ids,e->turret_targets,(size_t)state->stored_turret_count*sizeof(*turret_target_ids));
    return RW_OK;
}

static int valid_target_profile(const rw_target_profile *profile) {
    return profile && !(profile->flags & ~(uint32_t)(RW_TARGET_ATTACK_ENABLED | RW_TARGET_SEARCH_ENABLED |
        RW_TARGET_RANGE_LIMITED | RW_TARGET_UNTARGETABLE | RW_TARGET_TEAM_MASK)) &&
        rw_finite_game_value(profile->attack_range) && profile->attack_range >= 0.0f &&
        profile->attack_mode <= RW_ATTACK_AGGRESSIVE;
}

int32_t rw_world_set_target_profile(rw_world *w, uint32_t id, const rw_target_profile *profile) {
    if (!w || w->callback_depth || !valid_target_profile(profile)) return RW_INVALID;
    int32_t slot = find_slot(w, id);
    if (slot < 0) return RW_NOT_FOUND;
    w->current.entries[slot].target_profile = *profile;
    return RW_OK;
}

int32_t rw_world_get_target_profile(const rw_world *w, uint32_t id, rw_target_profile *profile) {
    if (!w || !profile) return RW_INVALID;
    int32_t slot = find_slot(w, id);
    if (slot < 0) return RW_NOT_FOUND;
    *profile = w->current.entries[slot].target_profile;
    return RW_OK;
}

int32_t rw_world_set_target_timer(rw_world *w, uint32_t id, float timer) {
    if (!w || w->callback_depth || !rw_finite_game_value(timer)) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot < 0) return RW_NOT_FOUND;
    w->current.entries[slot].target_timer=timer;
    return RW_OK;
}

int32_t rw_world_get_target_timer(const rw_world *w, uint32_t id, float *timer) {
    if (!w || !timer) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot < 0) return RW_NOT_FOUND;
    *timer=w->current.entries[slot].target_timer;
    return RW_OK;
}

int32_t rw_world_set_attack_timer(rw_world *w, uint32_t id, float timer) {
    if (!w || w->callback_depth || !rw_finite_game_value(timer)) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot < 0) return RW_NOT_FOUND;
    w->current.entries[slot].attack_timer=timer;
    return RW_OK;
}

int32_t rw_world_get_attack_timer(const rw_world *w, uint32_t id, float *timer) {
    if (!w || !timer) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot < 0) return RW_NOT_FOUND;
    *timer=w->current.entries[slot].attack_timer;
    return RW_OK;
}

int32_t rw_world_set_turrets(rw_world *w, uint32_t id, const rw_turret_state *turrets, uint32_t count) {
    if (!w || w->callback_depth || count > INT32_MAX || (count && !turrets)) return RW_INVALID;
    if (count && SIZE_MAX/count < 2*sizeof(*turrets)) return RW_INVALID;
    size_t bytes=(size_t)count*sizeof(*turrets);
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    rw_world_entry *entry=&w->current.entries[slot];
    if (entry->turret_runtime && count!=entry->turret_state_count) return RW_INVALID;
    for (uint32_t i=0; i<count; ++i)
        if (!rw_valid_turret_motion(&turrets[i].motion) || !rw_finite_game_value(turrets[i].mount_x) ||
            !rw_finite_game_value(turrets[i].mount_y)) return RW_INVALID;
    rw_turret_state *copy=NULL;
    if (bytes) {
        /* 两段共用一次分配，帧只切换偏移，失败时当前段仍可读取。 */
        copy=malloc(2*bytes);
        if (!copy) return RW_ALLOCATION;
        memcpy(copy+entry->turret_offset,turrets,bytes);
    }
    free(entry->turrets);
    entry->turrets=copy;
    entry->turret_state_count=count;
    return RW_OK;
}

int32_t rw_world_get_turrets(const rw_world *w, uint32_t id, rw_turret_state *turrets,
                             uint32_t capacity, uint32_t *count) {
    if (capacity && SIZE_MAX / capacity < sizeof(*turrets)) return RW_INVALID;
    size_t bytes=(size_t)capacity*sizeof(*turrets);
    if (!w || !count || (capacity && (!turrets || bytes/sizeof(*turrets)!=capacity ||
        rw_ranges_overlap(turrets,bytes,count,sizeof(*count))))) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    const rw_world_entry *entry=&w->current.entries[slot];
    *count=entry->turret_state_count;
    if (capacity<entry->turret_state_count) return RW_CAPACITY;
    if (entry->turret_state_count)
        memcpy(turrets,entry->turrets+entry->turret_offset,(size_t)entry->turret_state_count*sizeof(*turrets));
    return RW_OK;
}

static int valid_turret_runtime(const rw_turret_runtime *r) {
    const float fields[]={r->previous_angle,r->lock_timer,r->reload_timer,r->idle_offset,r->aim_x,r->aim_y,
                          r->aim_tolerance,r->reload_delay,r->recoil_distance,r->recoil_out,r->recoil_return};
    for (size_t i=0; i<sizeof(fields)/sizeof(fields[0]); ++i)
        if (!rw_finite_game_value(fields[i])) return 0;
    return !(r->flags & ~(uint32_t)(RW_TURRET_RETURN_TO_IDLE|RW_TURRET_ALIGNED)) &&
        r->aim_tolerance>=0 && r->reload_delay>=0 && r->recoil_out>=0 && r->recoil_return>=0 &&
        (!r->recoil_distance || (r->recoil_out>0 && r->recoil_return>0));
}

int32_t rw_world_set_turret_runtime(rw_world *w, uint32_t id, const rw_turret_runtime *runtime, uint32_t count) {
    if (!w || w->callback_depth || count>INT32_MAX || (count && (!runtime || SIZE_MAX/count<2*sizeof(*runtime))))
        return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    rw_world_entry *entry=&w->current.entries[slot];
    if (entry->weapons && !count) return RW_INVALID;
    if (count && (!(entry->unit.flags & RW_UNIT_ORDERABLE) || count!=entry->turret_state_count ||
        count!=entry->targets.turret_count || !entry->turret_targets)) return RW_INVALID;
    for (uint32_t i=0; i<count; ++i) {
        int32_t parent=runtime[i].linked_turret;
        /* 关联只允许指向独立槽，排除自引用、环及依赖遍历次序的多级链。 */
        if (!valid_turret_runtime(&runtime[i]) || (parent!=-1 &&
            ((uint32_t)parent>=count || runtime[parent].linked_turret!=-1))) return RW_INVALID;
    }
    rw_turret_runtime *copy=NULL;
    if (count) {
        size_t bytes=(size_t)count*sizeof(*runtime);
        copy=malloc(2*bytes);
        if (!copy) return RW_ALLOCATION;
        memcpy(copy+entry->turret_offset,runtime,bytes);
    } else if (entry->turret_offset) {
        memcpy(entry->turrets,entry->turrets+entry->turret_offset,entry->turret_state_count*sizeof(*entry->turrets));
        entry->turret_offset=0;
    }
    free(entry->turret_runtime);
    entry->turret_runtime=copy;
    return RW_OK;
}

int32_t rw_world_get_turret_runtime(const rw_world *w, uint32_t id, rw_turret_runtime *runtime,
                                     uint32_t capacity, uint32_t *count) {
    if (!w || !count || (capacity && (!runtime || SIZE_MAX/capacity<sizeof(*runtime) ||
        rw_ranges_overlap(runtime,(size_t)capacity*sizeof(*runtime),count,sizeof(*count))))) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    const rw_world_entry *entry=&w->current.entries[slot];
    *count=entry->turret_runtime ? entry->turret_state_count : 0;
    if (capacity<*count) return RW_CAPACITY;
    if (*count) memcpy(runtime,entry->turret_runtime+entry->turret_offset,(size_t)*count*sizeof(*runtime));
    return RW_OK;
}

int32_t rw_world_set_weapons(rw_world *w, uint32_t id, const rw_weapon_state *weapons, uint32_t count) {
    if (!w || w->callback_depth || (count && (!weapons || SIZE_MAX/count<2*sizeof(*weapons)))) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    rw_world_entry *e=&w->current.entries[slot];
    if (count && (!e->turret_runtime || count!=e->turret_state_count)) return RW_INVALID;
    for (uint32_t i=0; i<count; ++i) if (!rw_valid_weapon(&weapons[i])) return RW_INVALID;
    rw_weapon_state *copy=NULL;
    if (count) {
        size_t bytes=(size_t)count*sizeof(*weapons);
        copy=malloc(2*bytes);
        if (!copy) return RW_ALLOCATION;
        memcpy(copy+e->turret_offset,weapons,bytes);
    }
    free(e->weapons);
    e->weapons=copy;
    if (!count) {
        free(e->ammo);
        e->ammo=NULL;
        free(e->weapon_area);
        e->weapon_area=NULL;
    }
    return RW_OK;
}

int32_t rw_world_get_weapons(const rw_world *w, uint32_t id, rw_weapon_state *weapons,
                             uint32_t capacity, uint32_t *count) {
    if (!w || !count || (capacity && (!weapons || SIZE_MAX/capacity<sizeof(*weapons) ||
        rw_ranges_overlap(weapons,(size_t)capacity*sizeof(*weapons),count,sizeof(*count))))) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    const rw_world_entry *e=&w->current.entries[slot];
    *count=e->weapons ? e->turret_state_count : 0;
    if (capacity<*count) return RW_CAPACITY;
    if (*count) memcpy(weapons,e->weapons+e->turret_offset,(size_t)*count*sizeof(*weapons));
    return RW_OK;
}

int32_t rw_world_set_ammo(rw_world *w, uint32_t id, const rw_weapon_ammo *ammo, uint32_t count) {
    if (!w || w->callback_depth || (count && (!ammo || SIZE_MAX/count<sizeof(*ammo)))) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    rw_world_entry *entry=&w->current.entries[slot];
    if (count && (!entry->weapons || count!=entry->turret_state_count)) return RW_INVALID;
    for (uint32_t i=0;i<count;++i) if (!rw_valid_ammo(&ammo[i])) return RW_INVALID;
    rw_weapon_ammo *copy=NULL;
    if (count) {
        size_t bytes=(size_t)count*sizeof(*ammo);
        copy=malloc(bytes);
        if (!copy) return RW_ALLOCATION;
        memcpy(copy,ammo,bytes);
    }
    free(entry->ammo);
    entry->ammo=copy;
    return RW_OK;
}

int32_t rw_world_get_ammo(const rw_world *w, uint32_t id, rw_weapon_ammo *ammo, uint32_t capacity, uint32_t *count) {
    if (!w || !count || (capacity && (!ammo || SIZE_MAX/capacity<sizeof(*ammo) ||
        rw_ranges_overlap(ammo,(size_t)capacity*sizeof(*ammo),count,sizeof(*count))))) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    const rw_world_entry *entry=&w->current.entries[slot];
    *count=entry->ammo ? entry->turret_state_count : 0;
    if (capacity<*count) return RW_CAPACITY;
    if (*count) memcpy(ammo,entry->ammo,(size_t)*count*sizeof(*ammo));
    return RW_OK;
}

int32_t rw_world_set_weapon_area(rw_world *w, uint32_t id, const rw_weapon_area *area, uint32_t count) {
    if (!w || w->callback_depth || (count && (!area || SIZE_MAX/count<sizeof(*area)))) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    rw_world_entry *entry=&w->current.entries[slot];
    if (count && (!entry->weapons || count!=entry->turret_state_count)) return RW_INVALID;
    for (uint32_t i=0;i<count;++i) if (!rw_valid_weapon_area(&area[i])) return RW_INVALID;
    rw_weapon_area *copy=NULL;
    if (count) {
        size_t bytes=(size_t)count*sizeof(*area);
        copy=malloc(bytes);
        if (!copy) return RW_ALLOCATION;
        memcpy(copy,area,bytes);
    }
    free(entry->weapon_area);
    entry->weapon_area=copy;
    return RW_OK;
}

int32_t rw_world_get_weapon_area(const rw_world *w, uint32_t id, rw_weapon_area *area,
                                 uint32_t capacity, uint32_t *count) {
    if (!w || !count || (capacity && (!area || SIZE_MAX/capacity<sizeof(*area) ||
        rw_ranges_overlap(area,(size_t)capacity*sizeof(*area),count,sizeof(*count))))) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    const rw_world_entry *entry=&w->current.entries[slot];
    *count=entry->weapon_area ? entry->turret_state_count : 0;
    if (capacity<*count) return RW_CAPACITY;
    if (*count) memcpy(area,entry->weapon_area,(size_t)*count*sizeof(*area));
    return RW_OK;
}

int32_t rw_world_set_random_seed(rw_world *w, int32_t seed) {
    if (!w || w->callback_depth) return RW_INVALID;
    w->random_seed=seed;
    return RW_OK;
}

int32_t rw_world_get_random_seed(const rw_world *w, int32_t *seed) {
    if (!w || !seed) return RW_INVALID;
    *seed=w->random_seed;
    return RW_OK;
}

int32_t rw_world_set_combat_stats(rw_world *w, uint32_t id, const rw_combat_stats *stats) {
    if (!w || w->callback_depth || !stats || !isfinite(stats->damage_dealt) ||
        !isfinite(stats->health_delta_age) || stats->health_delta_age<0) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    w->current.entries[slot].combat_stats=*stats;
    return RW_OK;
}

int32_t rw_world_get_combat_stats(const rw_world *w, uint32_t id, rw_combat_stats *stats) {
    if (!w || !stats) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    *stats=w->current.entries[slot].combat_stats;
    return RW_OK;
}

uint32_t rw_world_projectile_count(const rw_world *w) { return w ? w->current.shots.count : 0; }

int32_t rw_world_projectile_at(const rw_world *w, uint32_t ordinal, rw_projectile_state *projectile) {
    if (!w || !projectile) return RW_INVALID;
    const rw_projectile_list *shots=&w->current.shots;
    if (ordinal>=shots->count) return RW_NOT_FOUND;
    *projectile=shots->items[shots->offset+ordinal].state;
    return RW_OK;
}

int32_t rw_world_projectile_ground_at(const rw_world *w, uint32_t ordinal, rw_vec2 *ground) {
    if (!w || !ground) return RW_INVALID;
    const rw_projectile_list *shots=&w->current.shots;
    if (ordinal>=shots->count) return RW_NOT_FOUND;
    const rw_projectile *shot=&shots->items[shots->offset+ordinal];
    if (shot->state.target_id) return RW_NOT_FOUND;
    *ground=shot->ground;
    return RW_OK;
}

int32_t rw_world_projectile_flight_at(const rw_world *w, uint32_t ordinal, rw_projectile_flight *flight) {
    if (!w || !flight) return RW_INVALID;
    const rw_projectile_list *shots=&w->current.shots;
    if (ordinal>=shots->count) return RW_NOT_FOUND;
    *flight=shots->items[shots->offset+ordinal].flight;
    return RW_OK;
}

int32_t rw_world_projectile_area_at(const rw_world *w, uint32_t ordinal, rw_projectile_area *area,
                                    uint32_t *hit_ids, uint32_t capacity) {
    if (!w || !area || (capacity && (!hit_ids || SIZE_MAX/capacity<sizeof(*hit_ids) ||
        rw_ranges_overlap(hit_ids,(size_t)capacity*sizeof(*hit_ids),area,sizeof(*area))))) return RW_INVALID;
    const rw_projectile_list *shots=&w->current.shots;
    if (ordinal>=shots->count) return RW_NOT_FOUND;
    const rw_projectile *shot=&shots->items[shots->offset+ordinal];
    *area=shot->area;
    if (capacity<area->hit_count) return RW_CAPACITY;
    const rw_area_hits *hits=&w->current.hits;
    if (area->hit_count) memcpy(hit_ids,hits->items+hits->offset+shot->hit_offset,
                                (size_t)area->hit_count*sizeof(*hit_ids));
    return RW_OK;
}

int32_t rw_world_enable_lifecycle(rw_world *w, uint32_t id, uint32_t policy, uint32_t registered) {
    const uint32_t allowed = RW_DEATH_KEEP_WRECK | RW_DEATH_CLEAR_COLLIDABLE | RW_DEATH_BUILDING |
        RW_DEATH_CLEAR_CARGO | RW_DEATH_KILL_CARGO | RW_DEATH_DEFER_CARGO | RW_DEATH_IGNORE_HEALTH;
    if (!w || w->callback_depth || (policy & ~allowed) || registered > 1) return RW_INVALID;
    if ((policy & (RW_DEATH_KILL_CARGO | RW_DEATH_DEFER_CARGO)) && !(policy & RW_DEATH_CLEAR_CARGO))
        return RW_INVALID;
    if ((policy & RW_DEATH_DEFER_CARGO) && !(policy & RW_DEATH_KEEP_WRECK)) return RW_INVALID;
    if ((policy & RW_DEATH_CLEAR_CARGO) && (policy & RW_DEATH_BUILDING)) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].listed || !w->current.entries[slot].has_health) return RW_NOT_FOUND;
    rw_world_entry *e = &w->current.entries[slot];
    /* 建筑必须显式选择基础回调；裸 ATTACHED 标志不能替代双向关系。 */
    if (e->lifecycle_enabled || e->health.dead ||
        ((policy & RW_DEATH_BUILDING) != 0) != (e->footprint.kind == RW_FOOTPRINT_BUILDING) ||
        ((policy & RW_DEATH_BUILDING) && (!(e->unit.flags & RW_UNIT_ORDERABLE) || (e->unit.flags & RW_UNIT_MOBILE))) ||
        (e->unit.flags & RW_UNIT_ATTACHED)) return RW_INVALID;
    int32_t status=init_fabricator_turret(e,e->income.kind,policy);
    if (status!=RW_OK) return status;
    e->lifecycle_enabled = 1;
    e->death_policy = policy;
    e->team_registered = registered;
    return RW_OK;
}

int32_t rw_world_configure_attachments(rw_world *w, uint32_t id, const uint32_t *keep_alive,
                                      uint32_t count, uint32_t collidable) {
    if (!w || w->callback_depth || count > 32768u || (count && !keep_alive) || collidable > 1) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].lifecycle_enabled) return RW_NOT_FOUND;
    rw_world_entry *e = &w->current.entries[slot];
    if (!e->listed || e->health.dead || !(e->unit.flags & RW_UNIT_ORDERABLE) ||
        e->attachment.parent_id || e->attachment.stored_slot_count) return RW_INVALID;
    for (uint32_t i = 0; i < count; ++i) if (keep_alive[i] > 1) return RW_INVALID;
    rw_attachment_slot *copy = count ? calloc(count,sizeof(*copy)) : NULL;
    if (count && !copy) return RW_ALLOCATION;
    for (uint32_t i = 0; i < count; ++i) copy[i].keep_alive_when_parent_dies = keep_alive[i];
    free(e->attachments);
    e->attachments = copy;
    free(e->attachment_transforms);
    e->attachment_transforms = NULL;
    free(e->attachment_targets);
    e->attachment_targets = NULL;
    free(e->attachment_cargo);
    e->attachment_cargo = NULL;
    free(e->attachment_options);
    e->attachment_options = NULL;
    e->attachment.slot_count = count;
    e->attachment.collidable_on_detach = collidable;
    return RW_OK;
}

uint32_t rw_attachment_transform_size(void) { return (uint32_t)sizeof(rw_attachment_transform); }

int32_t rw_world_set_attachment_transforms(rw_world *w, uint32_t id,
                                          const rw_attachment_transform *transforms, uint32_t count) {
    if (!w || w->callback_depth || !count || !transforms) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].lifecycle_enabled) return RW_NOT_FOUND;
    rw_world_entry *e = &w->current.entries[slot];
    if (!e->listed || e->health.dead || e->attachment.stored_slot_count ||
        count != e->attachment.slot_count) return RW_INVALID;
    for (uint32_t i=0; i<count; ++i) {
        const rw_attachment_transform *t=&transforms[i];
        if (!rw_finite_game_value(t->x) || !rw_finite_game_value(t->y) || !rw_finite_game_value(t->height) ||
            !rw_finite_game_value(t->idle_dir) || !rw_finite_game_value(t->idle_dir_reversing) ||
            !isfinite(t->blend_duration_ms) || t->blend_duration_ms < 0 ||
            t->rotate_with_parent > 1 || t->lock_rotation > 1) return RW_INVALID;
    }
    size_t bytes=(size_t)count*sizeof(*transforms);
    rw_attachment_transform *copy=malloc(bytes);
    if (!copy) return RW_ALLOCATION;
    memcpy(copy,transforms,bytes);
    free(e->attachment_transforms);
    e->attachment_transforms=copy;
    return RW_OK;
}

int32_t rw_world_set_attachment_targets(rw_world *w, uint32_t id, const uint32_t *flags, uint32_t count) {
    if (!w || w->callback_depth || !count || !flags) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].lifecycle_enabled) return RW_NOT_FOUND;
    rw_world_entry *e=&w->current.entries[slot];
    if (!e->listed || e->health.dead || e->attachment.stored_slot_count ||
        count != e->attachment.slot_count) return RW_INVALID;
    const uint32_t allowed=RW_ATTACHMENT_ONLY_PARENT_TARGET|RW_ATTACHMENT_INHERIT_TARGET_IF_EMPTY;
    for (uint32_t i=0; i<count; ++i) if (flags[i] & ~allowed) return RW_INVALID;
    uint32_t *copy=malloc((size_t)count*sizeof(*copy));
    if (!copy) return RW_ALLOCATION;
    memcpy(copy,flags,(size_t)count*sizeof(*copy));
    free(e->attachment_targets);
    e->attachment_targets=copy;
    return RW_OK;
}

int32_t rw_world_set_height(rw_world *w, uint32_t id, float height) {
    if (!w || w->callback_depth || !rw_finite_game_value(height)) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot < 0) return RW_NOT_FOUND;
    w->current.entries[slot].height=height;
    return RW_OK;
}

int32_t rw_world_get_height(const rw_world *w, uint32_t id, float *height) {
    if (!w || !height) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot < 0) return RW_NOT_FOUND;
    *height=w->current.entries[slot].height;
    return RW_OK;
}

int32_t rw_world_set_death_fall(rw_world *w, uint32_t id, const rw_death_fall_state *state) {
    if (!w || w->callback_depth || !state || !rw_finite_game_value(state->velocity) ||
        !rw_finite_game_value(state->acceleration) || !rw_finite_game_value(state->movement_lock) ||
        state->keep_wreck > 1 || state->landed > 1 || state->finished > 1) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].lifecycle_enabled) return RW_NOT_FOUND;
    rw_world_entry *e=&w->current.entries[slot];
    if (!(e->unit.flags & RW_UNIT_ORDERABLE) || (e->death_policy & RW_DEATH_BUILDING)) return RW_INVALID;
    e->fall=*state;
    e->has_fall=1;
    return RW_OK;
}

int32_t rw_world_get_death_fall(const rw_world *w, uint32_t id, rw_death_fall_state *state) {
    if (!w || !state) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].has_fall) return RW_NOT_FOUND;
    *state=w->current.entries[slot].fall;
    return RW_OK;
}

static void set_transport_parent(rw_world_entry *entry, uint32_t parent_id) {
    entry->transport_parent_id=parent_id;
    entry->transport_configured=1;
    entry->unit.flags &= ~(uint32_t)RW_UNIT_TRANSPORTED;
    if (parent_id) entry->unit.flags |= RW_UNIT_TRANSPORTED;
}

int32_t rw_world_set_transport_parent(rw_world *w, uint32_t id, uint32_t parent_id) {
    if (!w || w->callback_depth) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot < 0 || (parent_id && find_slot(w,parent_id) < 0)) return RW_NOT_FOUND;
    set_transport_parent(&w->current.entries[slot],parent_id);
    return RW_OK;
}

int32_t rw_world_get_transport_parent(const rw_world *w, uint32_t id, uint32_t *parent_id) {
    if (!w || !parent_id) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].transport_configured) return RW_NOT_FOUND;
    *parent_id=w->current.entries[slot].transport_parent_id;
    return RW_OK;
}

int32_t rw_world_set_cargo(rw_world *w, uint32_t id, const uint32_t *ids, uint32_t count) {
    if (!w || w->callback_depth || count > INT32_MAX || (count && (!ids || SIZE_MAX/count < sizeof(*ids)))) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot < 0) return RW_NOT_FOUND;
    for (uint32_t i=0; i<count; ++i) if (find_slot(w,ids[i]) < 0) return RW_NOT_FOUND;
    uint32_t *copy=count ? malloc((size_t)count*sizeof(*copy)) : NULL;
    if (count && !copy) return RW_ALLOCATION;
    if (count) memcpy(copy,ids,(size_t)count*sizeof(*copy));
    rw_world_entry *e=&w->current.entries[slot];
    free(e->cargo);
    e->cargo=copy;
    e->cargo_count=count;
    return RW_OK;
}

int32_t rw_world_get_cargo(const rw_world *w, uint32_t id, uint32_t *count,
                          uint32_t *ids, uint32_t capacity) {
    if (!w || !count || (capacity && (!ids || SIZE_MAX/capacity < sizeof(*ids))) ||
        rw_ranges_overlap(count,sizeof(*count),ids,(size_t)capacity*sizeof(*ids))) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot < 0) return RW_NOT_FOUND;
    const rw_world_entry *e=&w->current.entries[slot];
    *count=e->cargo_count;
    if (capacity < e->cargo_count) return RW_CAPACITY;
    if (e->cargo_count) memcpy(ids,e->cargo,(size_t)e->cargo_count*sizeof(*ids));
    return RW_OK;
}

int32_t rw_world_set_transport_rules(rw_world *w, uint32_t id, const rw_transport_rules *rules,
                                     const uint32_t *tags) {
    const uint32_t flags=RW_TRANSPORT_COUNT_UNITS | RW_TRANSPORT_UNLOADING | RW_TRANSPORT_ALLOW_NEUTRAL |
        RW_TRANSPORT_BLOCK_AIR_WATER | RW_TRANSPORT_BLOCK_CARRIERS | RW_TRANSPORT_CANNOT_BE_LOADED |
        RW_TRANSPORT_ADOPT_TEAM | RW_TRANSPORT_NEUTRAL_WHEN_EMPTY | RW_TRANSPORT_KEEP_CARGO_TEAM;
    if (!w || w->callback_depth || !rules || rules->capacity<0 || (rules->flags & ~flags) ||
        rules->movement_mask >> RW_MOVE_TYPE_COUNT ||
        (uint64_t)rules->tag_count + rules->accepted_tag_count > INT32_MAX) return RW_INVALID;
    uint32_t count=rules->tag_count+rules->accepted_tag_count;
    if (count && (!tags || SIZE_MAX/count < sizeof(*tags))) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    for (uint32_t i=0; i<count; ++i) if (!tags[i]) return RW_INVALID;
    uint32_t *copy=count ? malloc((size_t)count*sizeof(*tags)) : NULL;
    if (count && !copy) return RW_ALLOCATION;
    if (count) memcpy(copy,tags,(size_t)count*sizeof(*tags));
    rw_world_entry *e=&w->current.entries[slot];
    free(e->transport_tags);
    e->transport_tags=copy;
    e->transport=*rules;
    return RW_OK;
}

int32_t rw_world_set_unload_rules(rw_world *w, uint32_t id, const rw_unload_rules *rules) {
    if (!w || w->callback_depth || !rules || rules->keep_height>1 || rules->keep_orders>1 ||
        !rw_finite_game_value(rules->offset_x) || !rw_finite_game_value(rules->offset_y) ||
        !rw_finite_game_value(rules->angle) || !rw_finite_game_value(rules->height_offset) ||
        !rw_finite_game_value(rules->move_distance)) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    w->current.entries[slot].unload=*rules;
    return RW_OK;
}

int32_t rw_world_get_unload_state(const rw_world *w, uint32_t id, rw_unload_state *state) {
    if (!w || !state) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    *state=w->current.entries[slot].exclusion;
    return RW_OK;
}

int32_t rw_world_cargo_slots_used(const rw_world *w, uint32_t id, int32_t *used) {
    if (!w || !used) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    const rw_world_entry *parent=&w->current.entries[slot];
    int32_t total=0;
    if (parent->transport.flags & RW_TRANSPORT_COUNT_UNITS) total=(int32_t)parent->cargo_count;
    else for (uint32_t i=0; i<parent->cargo_count; ++i) {
        int32_t member=find_slot(w,parent->cargo[i]);
        if (member<0) return RW_NOT_FOUND;
        total=add_java_int(total,w->current.entries[member].transport.slots_needed);
    }
    *used=total;
    return RW_OK;
}

static int matches_cargo_tags(const rw_world_entry *parent, const rw_world_entry *child) {
    const rw_transport_rules *rules=&parent->transport;
    if (!rules->accepted_tag_count) return 1;
    for (uint32_t i=0; i<rules->accepted_tag_count; ++i)
        for (uint32_t j=0; j<child->transport.tag_count; ++j)
            if (parent->transport_tags[rules->tag_count+i]==child->transport_tags[j]) return 1;
    return 0;
}

int32_t rw_world_can_load_cargo(const rw_world *w, uint32_t parent_id, uint32_t child_id,
                                uint32_t allow_other_team, uint32_t *allowed) {
    if (!w || !allowed || allow_other_team>1) return RW_INVALID;
    int32_t p=find_slot(w,parent_id), c=find_slot(w,child_id);
    if (p<0 || c<0) return RW_NOT_FOUND;
    const rw_world_entry *parent=&w->current.entries[p], *child=&w->current.entries[c];
    const rw_transport_rules *rules=&parent->transport;
    if (!rules->capacity || (rules->flags & RW_TRANSPORT_UNLOADING) || !(parent->unit.flags & RW_UNIT_ACTIVE)) {
        *allowed=0;
        return RW_OK;
    }
    int32_t used;
    int32_t result=rw_world_cargo_slots_used(w,parent_id,&used);
    if (result!=RW_OK) return result;
    int32_t needed=(rules->flags & RW_TRANSPORT_COUNT_UNITS) ? 1 : child->transport.slots_needed;
    int32_t movement=child->terrain.movement_type;
    /* 跨队豁免只影响队伍检查，不能绕过类型、占用或既有父关系。 */
    *allowed=add_java_int(used,needed)<=rules->capacity && p!=c &&
        (allow_other_team || parent->unit.team==child->unit.team ||
         ((rules->flags & RW_TRANSPORT_ALLOW_NEUTRAL) && parent->unit.team==-1)) &&
        matches_cargo_tags(parent,child) &&
        (!rules->movement_mask || (rules->movement_mask & (1u<<movement))) &&
        (!(rules->flags & RW_TRANSPORT_BLOCK_CARRIERS) || !child->transport.capacity) &&
        (!(rules->flags & RW_TRANSPORT_BLOCK_AIR_WATER) || (movement!=RW_MOVE_AIR && movement!=RW_MOVE_WATER)) &&
        child->footprint.kind!=RW_FOOTPRINT_BUILDING && !(child->transport.flags & RW_TRANSPORT_CANNOT_BE_LOADED) &&
        !(child->unit.flags & (RW_UNIT_TRANSPORTED | RW_UNIT_ATTACHED));
    return RW_OK;
}

int32_t rw_world_try_load_cargo(rw_world *w, uint32_t parent_id, uint32_t child_id,
                                uint32_t allow_other_team, uint32_t *loaded) {
    if (!w || w->callback_depth || !loaded) return RW_INVALID;
    uint32_t allowed;
    int32_t result=rw_world_can_load_cargo(w,parent_id,child_id,allow_other_team,&allowed);
    if (result!=RW_OK) return result;
    if (allowed) result=rw_world_load_cargo_unchecked(w,parent_id,child_id);
    if (result==RW_OK) *loaded=allowed;
    return result;
}

static int32_t resolve_cargo_kill(rw_world *w, rw_world_entry *parent,
                                  uint32_t fallback, uint32_t *kill_contents) {
    *kill_contents = fallback;
    /* 原版空舱不会读取表达式；同一父对象的一次清舱只求值一次。 */
    if (!parent->cargo_count || !parent->cargo_condition) return RW_OK;
    rw_object_state state;
    object_view(parent,&state);
    ++w->callback_depth;
    int32_t result=parent->cargo_condition(parent->cargo_condition_context,&state);
    --w->callback_depth;
    if (result < 0) return result;
    if (result > 1) return RW_INVALID;
    *kill_contents=(uint32_t)result;
    return RW_OK;
}

static int32_t clear_cargo_pending(rw_world *w, uint32_t slot, uint32_t kill_contents,
                                   uint32_t resolve_condition) {
    rw_world_entry *parent=&w->pending.entries[slot];
    if (resolve_condition) {
        int32_t result=resolve_cargo_kill(w,parent,kill_contents,&kill_contents);
        if (result!=RW_OK) return result;
    }
    for (uint32_t i=0; i<parent->cargo_count; ++i) {
        int32_t child_slot=find_slot(w,parent->cargo[i]);
        /* 货舱是可达性根，但事务中的旧快照仍可能含已失效 ID；先报错才能避免越界解引用。 */
        if (child_slot < 0) return RW_NOT_FOUND;
        rw_world_entry *child=&w->pending.entries[child_slot];
        if (kill_contents && !child->has_health) return RW_NOT_FOUND;
        /* 原版逐项读取父位置，不能预计算：货舱快照允许重复及自引用。 */
        set_transport_parent(child,0);
        child->unit.motion.x=parent->unit.motion.x+rw_cos_deg(parent->unit.motion.heading)*-9.0f;
        child->unit.motion.y=parent->unit.motion.y+rw_sin_deg(parent->unit.motion.heading)*-9.0f;
        if (!rw_finite_game_value(child->unit.motion.x) || !rw_finite_game_value(child->unit.motion.y))
            return RW_INVALID;
        if (kill_contents) child->health.health=-1.0f;
    }
    parent->cargo_count=0;
    return RW_OK;
}

int32_t rw_world_clear_cargo(rw_world *w, uint32_t id, uint32_t kill_contents) {
    if (!w || w->callback_depth || kill_contents>1) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot<0) return RW_NOT_FOUND;
    if (rw_check_float_environment()!=RW_OK) return RW_FLOAT_ENV;
    begin_step(w);
    int32_t result=clear_cargo_pending(w,(uint32_t)slot,kill_contents,0);
    if (result==RW_OK) commit_step(w,w->config.time_ms,w->config.tick);
    return result;
}

int32_t rw_world_set_cargo_condition(rw_world *w, uint32_t id,
                                     rw_cargo_condition condition, void *context) {
    if (!w || w->callback_depth) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot < 0) return RW_NOT_FOUND;
    if (!condition && context) return RW_INVALID;
    w->current.entries[slot].cargo_condition=condition;
    w->current.entries[slot].cargo_condition_context=condition ? context : NULL;
    return RW_OK;
}

/* 哈希 v4 的槽开关字保留低位建造开关，保队默认关闭，原有状态编码不变。 */
enum { SLOT_BUILD = 1u, SLOT_KEEP_TEAM = 2u, SLOT_UNLOAD_POSITION = 4u };

static uint32_t attachment_options(const rw_world_entry *parent, uint32_t index) {
    return parent->attachment_options ? parent->attachment_options[index] : SLOT_BUILD;
}

static int32_t set_attachment_switches(rw_world *w, uint32_t id, const uint32_t *enabled,
                                       uint32_t count, uint32_t option) {
    if (!w || w->callback_depth || !count || !enabled) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].lifecycle_enabled) return RW_NOT_FOUND;
    rw_world_entry *e=&w->current.entries[slot];
    if (!e->listed || e->health.dead || e->attachment.stored_slot_count ||
        count != e->attachment.slot_count) return RW_INVALID;
    for (uint32_t i=0; i<count; ++i) if (enabled[i]>1) return RW_INVALID;
    uint32_t *copy=malloc((size_t)count*sizeof(*copy));
    if (!copy) return RW_ALLOCATION;
    if (option) {
        for (uint32_t i=0; i<count; ++i)
            copy[i]=(attachment_options(e,i) & ~option) | (enabled[i] ? option:0);
    } else memcpy(copy,enabled,(size_t)count*sizeof(*copy));
    uint32_t **switches=option ? &e->attachment_options : &e->attachment_cargo;
    free(*switches);
    *switches=copy;
    return RW_OK;
}

int32_t rw_world_set_attachment_cargo(rw_world *w, uint32_t id, const uint32_t *enabled, uint32_t count) {
    return set_attachment_switches(w,id,enabled,count,0);
}

int32_t rw_world_set_attachment_build(rw_world *w, uint32_t id, const uint32_t *enabled, uint32_t count) {
    return set_attachment_switches(w,id,enabled,count,SLOT_BUILD);
}

int32_t rw_world_set_attachment_keep_team(rw_world *w, uint32_t id, const uint32_t *enabled, uint32_t count) {
    return set_attachment_switches(w,id,enabled,count,SLOT_KEEP_TEAM);
}

int32_t rw_world_set_attachment_unload_position(rw_world *w, uint32_t id, const uint32_t *enabled, uint32_t count) {
    return set_attachment_switches(w,id,enabled,count,SLOT_UNLOAD_POSITION);
}

static void inherit_build_progress(const rw_world_entry *parent, rw_world_entry *child, uint32_t index) {
    if (!(attachment_options(parent,index) & SLOT_BUILD)) return;
    float progress=parent->health.build_progress;
    apply_build_progress(child,progress);
    /* 已结算进度直接取父单位主进度的原始位，不随子单位主进度封顶。 */
    child->paid_build_progress=progress;
}

static int32_t copy_attachment_slots(rw_world *w, rw_world_entry *parent) {
    if (parent->attachments != w->current.entries[find_slot(w,parent->unit.id)].attachments) return RW_OK;
    size_t bytes=(size_t)parent->attachment.slot_count*sizeof(*parent->attachments);
    rw_attachment_slot *copy=malloc(bytes);
    if (!copy) return RW_ALLOCATION;
    memcpy(copy,parent->attachments,bytes);
    parent->attachments=copy;
    return RW_OK;
}

static void finish_attachment_changes(rw_world *w, int32_t result) {
    /* 自动补槽、解绑与整帧共用写时复制；失败只释放新数组。 */
    for (uint32_t i=0; i<w->used; ++i) {
        rw_world_entry *old=&w->current.entries[i], *next=&w->pending.entries[i];
        rw_world_entry *discard=result==RW_OK ? old:next;
        if (old->attachments!=next->attachments) free(discard->attachments);
        if (old->cargo!=next->cargo) free(discard->cargo);
    }
}

static int attachment_cycle(const rw_world *w, const rw_world_bank *bank,
                            const rw_world_entry *parent, uint32_t child_id) {
    for (const rw_world_entry *ancestor=parent;;) {
        if (ancestor->unit.id==child_id) return 1;
        if (!ancestor->attachment.parent_id) return 0;
        ancestor=&bank->entries[find_slot(w,ancestor->attachment.parent_id)];
    }
}

static void attach_to_slot(rw_world_entry *parent, rw_world_entry *child, uint32_t index, int32_t time_ms) {
    if (!parent->attachment.stored_slot_count) parent->attachment.parent_heading=parent->unit.motion.heading;
    if (parent->attachment.stored_slot_count<=index) parent->attachment.stored_slot_count=index+1;
    parent->attachments[index].unit_id=child->unit.id;
    child->attachment.parent_id=parent->unit.id;
    child->attachment.slot=(int32_t)index;
    child->attachment.attached_ms=time_ms;
    child->unit.flags=(child->unit.flags|RW_UNIT_ATTACHED)&~(uint32_t)RW_UNIT_COLLIDABLE;
}

static int32_t update_attachments_pending(rw_world *w, rw_world_entry *parent, int32_t time_ms) {
    if (!parent->attachment.slot_count || parent->health.dead) return RW_OK;
    /* 补槽按定义正序，每个空槽都从有序货舱头部找；成功后货舱成员仍保留。 */
    if (parent->attachment_cargo) for (uint32_t i=0; i<parent->attachment.slot_count; ++i) {
        if (!parent->attachment_cargo[i] || parent->attachments[i].unit_id) continue;
        for (uint32_t j=0; j<parent->cargo_count; ++j) {
            rw_world_entry *child=&w->pending.entries[find_slot(w,parent->cargo[j])];
            if (!(child->unit.flags&RW_UNIT_ORDERABLE) || child->attachment.parent_id || child==parent) continue;
            if (!child->lifecycle_enabled) return RW_NOT_FOUND;
            if (attachment_cycle(w,&w->pending,parent,child->unit.id)) return RW_INVALID;
            int32_t result=copy_attachment_slots(w,parent);
            if (result!=RW_OK) return result;
            attach_to_slot(parent,child,i,time_ms);
            set_transport_parent(child,0);
            break;
        }
    }
    if (!parent->attachment.stored_slot_count) return RW_OK;
    const rw_motion *p=&parent->unit.motion;
    float rotation=p->heading-parent->attachment.parent_heading;
    parent->attachment.parent_heading=p->heading;
    float cosine=rw_cos_deg(p->heading), sine=rw_sin_deg(p->heading);
    /* 槽按末尾优先；嵌套父何时更新由世界创建顺序决定，不能改为拓扑遍历。 */
    for (uint32_t i=parent->attachment.stored_slot_count; i; --i) {
        uint32_t id=parent->attachments[i-1].unit_id;
        if (!id) continue;
        rw_world_entry *child=&w->pending.entries[find_slot(w,id)];
        if (child->health.dead) {
            int32_t result=detach_pending(w,(uint32_t)find_slot(w,id));
            if (result!=RW_OK) return result;
            continue;
        }
        if (parent->transport_configured) {
            /* 旧裸标志不携带对象身份，要求宿主装入真实引用，不能把它猜成自身或挂载父。 */
            if (!child->transport_configured && (child->unit.flags & RW_UNIT_TRANSPORTED)) return RW_INVALID;
            uint32_t transport=child->transport_parent_id;
            if (parent->transport_parent_id) {
                if (!transport) transport=parent->transport_parent_id;
            } else if (transport != parent->unit.id) transport=0;
            set_transport_parent(child,transport);
        }
        if (parent->attachment_transforms) {
            const rw_attachment_transform *t=&parent->attachment_transforms[i-1];
            rw_motion *m=&child->unit.motion;
            float x=cosine*t->y-sine*t->x;
            float y=sine*t->y+cosine*t->x;
            x=x+p->x; y=y+p->y;
            float height=parent->height+t->height;
            int32_t start=child->attachment.attached_ms;
            /* 原版时限含两端且 int 加法可回绕，混合系数不乘帧步长。 */
            if (start >= 0 && add_java_int(start,rw_java_int(t->blend_duration_ms)) >= time_ms && start <= time_ms) {
                m->x+=(x-m->x)*0.05f; m->y+=(y-m->y)*0.05f;
                child->height+=(height-child->height)*0.05f;
            } else { m->x=x; m->y=y; child->height=height; }
            if (child->footprint.kind != RW_FOOTPRINT_BUILDING) {
                float turn=rotation;
                int rotate=t->rotate_with_parent && rotation != 0.0f;
                if (t->lock_rotation) {
                    float target=p->heading+(p->reversing ? t->idle_dir_reversing:t->idle_dir);
                    turn=rw_angle_delta(m->heading,target,360.0f);
                    rotate=(double)rw_abs(turn) > 0.01;
                }
                if (rotate) {
                    m->heading+=turn;
                    if (m->heading > 180.0f) m->heading-=360.0f;
                    if (m->heading < -180.0f) m->heading+=360.0f;
                }
            }
            if (!rw_valid_motion(m) || !rw_finite_game_value(child->height)) return RW_INVALID;
        }
        if (child->health.build_progress < 1) inherit_build_progress(parent,child,i-1);
        if (parent->attachment_targets) {
            uint32_t flags=parent->attachment_targets[i-1];
            /* 原版先强制覆盖，再补空目标；只有强制覆盖将索敌计时置为 5，即使父目标为空。 */
            if (flags & RW_ATTACHMENT_ONLY_PARENT_TARGET) {
                child->targets.attack_target_id=parent->targets.attack_target_id;
                child->target_timer=5.0f;
            }
            if ((flags & RW_ATTACHMENT_INHERIT_TARGET_IF_EMPTY) && !child->targets.attack_target_id)
                child->targets.attack_target_id=parent->targets.attack_target_id;
        }
    }
    return RW_OK;
}

static int32_t check_attachment(const rw_world *w, const rw_world_bank *bank, const rw_world_entry *parent,
                                const rw_world_entry *child, uint32_t index) {
    if (!parent->lifecycle_enabled || !child->lifecycle_enabled) return RW_NOT_FOUND;
    if (!parent->listed || !child->listed || parent->health.dead || child->health.dead ||
        !(parent->unit.flags & RW_UNIT_ORDERABLE) || !(child->unit.flags & RW_UNIT_ORDERABLE) ||
        index >= parent->attachment.slot_count || parent->attachments[index].unit_id ||
        child->attachment.parent_id ||
        ((child->unit.flags & RW_UNIT_TRANSPORTED) && !child->transport_configured)) return RW_INVALID;
    /* 公共入口维护无环双向关系，级联可用世界预分配栈，避免深挂载耗尽 C 调用栈。 */
    if (attachment_cycle(w,bank,parent,child->unit.id)) return RW_INVALID;
    return RW_OK;
}

int32_t rw_world_attach(rw_world *w, uint32_t parent_id, uint32_t child_id, uint32_t index) {
    if (!w || w->callback_depth || parent_id == child_id) return RW_INVALID;
    int32_t parent_slot = find_slot(w,parent_id), child_slot = find_slot(w,child_id);
    if (parent_slot < 0 || child_slot < 0) return RW_NOT_FOUND;
    rw_world_entry *parent = &w->current.entries[parent_slot], *child = &w->current.entries[child_slot];
    int32_t result=check_attachment(w,&w->current,parent,child,index);
    if (result != RW_OK) return result;
    attach_to_slot(parent,child,index,w->config.time_ms);
    return RW_OK;
}

static int32_t finish_attachment_update(rw_world *w, int32_t result) {
    finish_attachment_changes(w,result);
    if (result == RW_OK) commit_step(w,w->config.time_ms,w->config.tick);
    else discard_event_changes(w);
    return result;
}

int32_t rw_world_update_attachments(rw_world *w, uint32_t id) {
    if (!w || w->callback_depth) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot < 0 || (!w->current.entries[slot].attachment.slot_count &&
                     !w->current.entries[slot].transport_configured)) return RW_NOT_FOUND;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    begin_step(w);
    int32_t result=update_attachments_pending(w,&w->pending.entries[slot],w->config.time_ms);
    return finish_attachment_update(w,result);
}

int32_t rw_world_attach_created(rw_world *w, uint32_t id, const uint32_t *child_ids, uint32_t count) {
    if (!w || w->callback_depth || !count || !child_ids) return RW_INVALID;
    int32_t slot=find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].lifecycle_enabled) return RW_NOT_FOUND;
    const rw_world_entry *current=&w->current.entries[slot];
    if (!current->listed || current->health.dead || count!=current->attachment.slot_count) return RW_INVALID;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    begin_step(w);
    rw_world_entry *parent=&w->pending.entries[slot];
    int32_t result=RW_OK;
    int attached=0;
    for (uint32_t i=count; i; --i) {
        uint32_t index=i-1;
        if (!child_ids[index]) continue;
        int32_t child_slot=find_slot(w,child_ids[index]);
        if (child_slot < 0) { result=RW_NOT_FOUND; break; }
        rw_world_entry *child=&w->pending.entries[child_slot];
        result=check_attachment(w,&w->pending,parent,child,index);
        if (result!=RW_OK) break;
        if (!attached) {
            result=copy_attachment_slots(w,parent);
            if (result!=RW_OK) break;
        }
        /* 新建子单位跳过平滑。创建时判断父进度，后续更新才判断子进度。 */
        attach_to_slot(parent,child,index,-9999);
        if (parent->health.build_progress < 1) inherit_build_progress(parent,child,index);
        attached=1;
    }
    if (result==RW_OK && attached) result=update_attachments_pending(w,parent,w->config.time_ms);
    return finish_attachment_update(w,result);
}

int32_t rw_world_get_attachments(const rw_world *w, uint32_t id, rw_attachment_state *state,
                                 rw_attachment_slot *slots, uint32_t capacity) {
    size_t bytes = (size_t)capacity*sizeof(*slots);
    if (!w || !state || (capacity && (!slots || bytes/sizeof(*slots) != capacity ||
        rw_ranges_overlap(state,sizeof(*state),slots,bytes)))) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0) return RW_NOT_FOUND;
    const rw_world_entry *e = &w->current.entries[slot];
    *state = e->attachment;
    if (capacity < state->slot_count) return RW_CAPACITY;
    if (state->slot_count) memcpy(slots,e->attachments,(size_t)state->slot_count*sizeof(*slots));
    return RW_OK;
}

uint32_t rw_world_object_count(const rw_world *w) { return w ? w->current.object_count : 0; }

int32_t rw_world_object_id_at(const rw_world *w, uint32_t ordinal, uint32_t *id) {
    if (!w || !id) return RW_INVALID;
    if (ordinal >= w->current.object_count) return RW_NOT_FOUND;
    int32_t slot = w->current.object_head;
    while (ordinal--) slot = w->current.entries[slot].object_next;
    *id = w->current.entries[slot].unit.id;
    return RW_OK;
}

int32_t rw_world_team_unit_counts(const rw_world *w, int32_t team, rw_team_unit_counts *counts) {
    if (!w || !counts) return RW_INVALID;
    rw_team_unit_counts result = {0};
    /* 仍被引用的活对象即使已从活列表移除，换队后也会重新登记。 */
    for (uint32_t i = 0; i < w->used; ++i) {
        const rw_world_entry *e = &w->current.entries[i];
        if (!e->team_registered || e->unit.team != team) continue;
        ++result.total;
        if (e->health.build_progress < 1) ++result.incomplete;
        else ++result.completed;
    }
    *counts = result;
    return RW_OK;
}

static int valid_movement_type(int32_t type) { return type >= 0 && type < RW_MOVE_TYPE_COUNT; }

int32_t rw_world_set_footprint(rw_world *w, uint32_t id, const rw_unit_footprint *fp) {
    if (!w || w->callback_depth || !fp || fp->kind < RW_FOOTPRINT_UNIT || fp->kind > RW_FOOTPRINT_EXCLUDED ||
        !rw_finite_game_value(fp->anchor_x) || !rw_finite_game_value(fp->anchor_y)) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].listed) return RW_NOT_FOUND;
    const rw_world_entry *e = &w->current.entries[slot];
    if (e->lifecycle_enabled && ((e->death_policy & RW_DEATH_BUILDING) != 0) !=
        (fp->kind == RW_FOOTPRINT_BUILDING)) return RW_INVALID;
    w->current.entries[slot].footprint = *fp;
    return RW_OK;
}

static void rebuild_dynamic_layer(const rw_world *w, rw_tile_cost *cells, int32_t type, int buildings, int objects) {
    size_t count = (size_t)w->config.map_width * (size_t)w->config.map_height;
    for (size_t i = 0; i < count; ++i) {
        if (buildings) cells[i].building = 0;
        if (objects) cells[i].object = 0;
    }
    for (uint32_t i = 0; i < w->count; ++i) {
        const rw_world_bank *bank = w->frame ? &w->pending : &w->current;
        const rw_world_entry *e = &bank->entries[w->order[i]];
        if ((e->footprint.kind == RW_FOOTPRINT_BUILDING && buildings) ||
            (e->footprint.kind == RW_FOOTPRINT_UNIT && objects))
            rw_terrain_mark_unit(cells,type,&w->config,&e->unit,&e->footprint);
    }
}

static int32_t rebuild_all_layers(rw_world *w, int objects) {
    if (!w) return RW_INVALID;
    if (!w->terrain_enabled) return RW_NOT_FOUND;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    for (int32_t type = 0; type < RW_MOVE_TYPE_COUNT; ++type) {
        if (!w->layers[type]) continue;
        rebuild_dynamic_layer(w,w->layers[type],type,1,objects);
        rw_terrain_clearance(w->layers[type],type,w->config.map_width,w->config.map_height);
    }
    return RW_OK;
}

int32_t rw_world_rebuild_occupancy(rw_world *w) { return !w || w->callback_depth ? RW_INVALID : rebuild_all_layers(w,1); }
int32_t rw_world_rebuild_buildings(rw_world *w) { return !w || w->callback_depth ? RW_INVALID : rebuild_all_layers(w,0); }

enum { RW_BUILDING_CHANGE_LIMIT = 50 };

/* 51 同时表示本周期配额已用完且仍有重建待执行。 */
static uint8_t record_change(uint8_t *count) {
    if (*count <= RW_BUILDING_CHANGE_LIMIT) ++*count;
    return *count;
}

static void notify_building_change(rw_world *w, const rw_world_entry *e) {
    for (int32_t type = 0; type < RW_MOVE_TYPE_COUNT; ++type) {
        if (!w->layers[type]) continue;
        if (record_change(&w->building_changes[type]) <= RW_BUILDING_CHANGE_LIMIT)
            rebuild_dynamic_layer(w,w->layers[type],type,1,0);
        if (type == RW_MOVE_LAND || type == RW_MOVE_HOVER ||
            type == RW_MOVE_OVER_CLIFF || type == RW_MOVE_OVER_CLIFF_WATER) {
            if (record_change(&w->clearance_changes[type]) <= RW_BUILDING_CHANGE_LIMIT)
                rw_terrain_update_clearance(w->layers[type],&w->config,&e->unit,e->footprint.movement);
        }
    }
}

static int32_t notify_frame_building_change(rw_world *w, const rw_world_entry *e) {
    /* 后序单位立即读取新占位；保留旧层和计数，帧中任意失败都能回滚。 */
    size_t bytes=(size_t)w->config.map_width*(size_t)w->config.map_height*sizeof(rw_tile_cost);
    for (unsigned type=0; type<RW_MOVE_TYPE_COUNT; ++type) {
        if (!w->layers[type] || w->frame->old_layers[type]) continue;
        rw_tile_cost *copy=malloc(bytes);
        if (!copy) return RW_ALLOCATION;
        memcpy(copy,w->layers[type],bytes);
        w->frame->old_layers[type]=w->layers[type];
        w->layers[type]=copy;
    }
    notify_building_change(w,e);
    return RW_OK;
}

int32_t rw_world_building_changed(rw_world *w, uint32_t id) {
    if (!w || w->callback_depth) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].listed || !w->terrain_enabled) return RW_NOT_FOUND;
    const rw_world_entry *e = &w->current.entries[slot];
    if (e->footprint.kind != RW_FOOTPRINT_BUILDING) return RW_INVALID;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    notify_building_change(w,e);
    return RW_OK;
}

static void finish_path_tick(rw_world *w, float delta) {
    for (int32_t type = 0; type < RW_MOVE_TYPE_COUNT; ++type) {
        if (w->building_changes[type] > RW_BUILDING_CHANGE_LIMIT) rebuild_dynamic_layer(w,w->layers[type],type,1,0);
        w->building_changes[type] = 0;
    }
    for (rw_path_job *job = w->waiting, *next; job; job = next) {
        next = job->next;
        /* 先判断再扣时间，恰好归零或超减都在下次帧末发布。 */
        if (job->timing.remaining <= 0) {
            job->timing.remaining = 0;
            job->timing.released = job->timing.readable = 1;
            unlink_job(job);
            link_job(&w->delivered,job);
        } else job->timing.remaining -= delta;
    }
}

typedef struct { int objects, clearance; } path_refresh;

static path_refresh required_refresh(const rw_world *w, int32_t type, uint32_t urgent) {
    return (path_refresh){
        .objects=add_java_int(w->object_refresh_tick[type],urgent ? 30 : 50) < (w->frame ? w->frame->tick : w->config.tick),
        .clearance=urgent && w->clearance_changes[type] > RW_BUILDING_CHANGE_LIMIT
    };
}

static void refresh_cells(const rw_world *w, rw_tile_cost *cells, int32_t type, path_refresh refresh) {
    if (refresh.objects || refresh.clearance)
        rebuild_dynamic_layer(w,cells,type,refresh.clearance,refresh.objects);
    if (refresh.clearance)
        rw_terrain_clearance(cells,type,w->config.map_width,w->config.map_height);
}

static void commit_refresh(rw_world *w, int32_t type, uint32_t urgent, path_refresh refresh) {
    if (refresh.objects) {
        int32_t tick = w->frame ? w->frame->tick : w->config.tick;
        w->object_refresh_tick[type] = urgent ? tick : add_java_int(tick,-40);
    }
    if (urgent) w->clearance_changes[type] = 0;
}

int32_t rw_world_prepare_path(rw_world *w, int32_t type, uint32_t urgent) {
    if (!w || w->callback_depth || !valid_movement_type(type) || urgent > 1) return RW_INVALID;
    if (!w->layers[type]) return RW_NOT_FOUND;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    path_refresh refresh = required_refresh(w,type,urgent);
    refresh_cells(w,w->layers[type],type,refresh);
    commit_refresh(w,type,urgent,refresh);
    return RW_OK;
}

static int trace_cells(const rw_world *w, const rw_tile_cost *cells, int32_t type,
                       rw_grid_point start, rw_grid_point end, int32_t budget,
                       int32_t min_clearance, int32_t skip_cost, rw_grid_point *hit) {
    int64_t dx = (int64_t)end.x - start.x, dy = (int64_t)end.y - start.y;
    int sx = dx > 0 ? 1 : -1, sy = dy > 0 ? 1 : -1;
    dx *= sx; dy *= sy;
    int64_t error = dx - dy;
    int32_t cost = 0;
    for (;;) {
        rw_tile_info cell = rw_terrain_sample(&w->config,cells,type,start.x,start.y);
        int blocked = (min_clearance != 0 && cell.clearance < min_clearance) ||
                      (budget != 0 ? cell.cost == -1 : cell.blocked);
        if (!blocked && budget != 0) {
            if (skip_cost > 0) --skip_cost;
            else cost = add_java_int(cost,cell.cost);
            blocked = cost >= budget;
        }
        if (blocked) { *hit = start; return 1; }
        if (start.x == end.x && start.y == end.y) return 0;
        /* 误差相等时原版同时走两轴，中间两个旁格不参与本次格线查询。 */
        int move_x = error >= 0, move_y = error <= 0;
        if (move_x) { start.x += sx; error -= 2*dy; }
        if (move_y) { start.y += sy; error += 2*dx; }
    }
}

int32_t rw_world_trace_tiles(rw_world *w, int32_t type, rw_grid_point start, rw_grid_point end,
                             int32_t budget, int32_t min_clearance, int32_t skip_cost,
                             uint32_t refresh, rw_grid_point *hit) {
    if (!w || w->callback_depth || !hit || !valid_movement_type(type) || refresh > 1) return RW_INVALID;
    if (!w->layers[type]) return RW_NOT_FOUND;
    if (refresh) {
        int32_t status = rw_world_prepare_path(w,type,1);
        if (status != RW_OK) return status;
    }
    return trace_cells(w,w->layers[type],type,start,end,budget,min_clearance,skip_cost,hit);
}

int32_t rw_world_set_map_tiles(rw_world *w, const rw_map_tile *tiles, uint32_t count) {
    if (!w || w->callback_depth || !tiles || (int64_t)w->config.map_width * w->config.map_height != count ||
        w->config.map_width >= INT16_MAX || w->config.map_height >= INT16_MAX ||
        SIZE_MAX / count < sizeof(rw_tile_cost)) return RW_INVALID;
    uint8_t *ground=malloc(count);
    if (!ground) return RW_ALLOCATION;
    for (uint32_t i=0; i<count; ++i) {
        /* 原版选址只查询物件层的资源点。地表的同名位与通行代价均不能替代它。 */
        ground[i]=tiles[i].ground.flags & ~(uint8_t)RW_TILE_RESOURCE;
        if (tiles[i].item.flags&RW_TILE_PRESENT) ground[i]|=tiles[i].item.flags&RW_TILE_RESOURCE;
    }
    rw_tile_cost *layers[RW_MOVE_TYPE_COUNT];
    for (int32_t i = 0; i < RW_MOVE_TYPE_COUNT; ++i) {
        layers[i] = malloc((size_t)count * sizeof(*layers[i]));
        if (!layers[i]) {
            for (int32_t j = 0; j < i; ++j) free(layers[j]);
            free(ground);
            return RW_ALLOCATION;
        }
        rw_terrain_build_layer(layers[i], tiles, i, w->config.map_width, w->config.map_height);
    }
    for (int32_t i = 0; i < RW_MOVE_TYPE_COUNT; ++i) {
        free(w->layers[i]);
        free(w->groups[i]);
        w->groups[i] = NULL;
        w->layers[i] = layers[i];
        w->object_refresh_tick[i] = -99;
        w->building_changes[i] = w->clearance_changes[i] = 0;
    }
    free(w->ground_flags);
    w->ground_flags=ground;
    w->terrain_enabled = 1;
    return RW_OK;
}

int32_t rw_world_set_cost_layer(rw_world *w, int32_t type, const rw_tile_cost *cells, uint32_t count) {
    if (!w || w->callback_depth || !cells || !valid_movement_type(type) ||
        (int64_t)w->config.map_width * w->config.map_height != count ||
        SIZE_MAX / count < sizeof(*cells)) return RW_INVALID;
    rw_tile_cost *copy = malloc((size_t)count * sizeof(*copy));
    if (!copy) return RW_ALLOCATION;
    memcpy(copy, cells, (size_t)count * sizeof(*copy));
    free(w->layers[type]);
    free(w->groups[type]);
    w->groups[type] = NULL;
    w->layers[type] = copy;
    w->object_refresh_tick[type] = -99;
    w->building_changes[type] = w->clearance_changes[type] = 0;
    w->terrain_enabled = 1;
    return RW_OK;
}

int32_t rw_world_tile_info(const rw_world *w, int32_t type, int32_t x, int32_t y, rw_tile_info *info) {
    if (!w || !info || !valid_movement_type(type)) return RW_INVALID;
    if (!w->layers[type] && type != RW_MOVE_AIR) return RW_NOT_FOUND;
    *info = rw_terrain_sample(&w->config, w->layers[type], type, x, y);
    return RW_OK;
}

int32_t rw_world_get_cost_layer(const rw_world *w, int32_t type, rw_tile_cost *cells, uint32_t count) {
    if (!w || !cells || !valid_movement_type(type) ||
        (int64_t)w->config.map_width * w->config.map_height != count) return RW_INVALID;
    if (!w->layers[type]) return RW_NOT_FOUND;
    memcpy(cells, w->layers[type], (size_t)count * sizeof(*cells));
    return RW_OK;
}

static int has_groups(int32_t type) {
    return type == RW_MOVE_LAND || type >= RW_MOVE_WATER;
}

static int32_t prepare_groups(rw_world *w, int32_t type, uint32_t count) {
    if (!w->groups[type]) {
        /* 代价层已通过大小校验。失败时保留原世界和调用方输出。 */
        int16_t *ids = calloc(count,sizeof(*ids));
        uint32_t *queue = malloc((size_t)count * sizeof(*queue));
        if (!ids || !queue) { free(ids); free(queue); return RW_ALLOCATION; }
        rw_terrain_build_groups(w->layers[type],count,(uint32_t)w->config.map_height,ids,queue);
        free(queue);
        w->groups[type] = ids;
    }
    return RW_OK;
}

int32_t rw_world_get_groups(rw_world *w, int32_t type, int16_t *groups, uint32_t count) {
    if (!w || w->callback_depth || !groups || !valid_movement_type(type) ||
        (int64_t)w->config.map_width * w->config.map_height != count) return RW_INVALID;
    if (!w->layers[type] || !has_groups(type)) return RW_NOT_FOUND;
    int32_t result = prepare_groups(w,type,count);
    if (result != RW_OK) return result;
    memcpy(groups,w->groups[type],(size_t)count * sizeof(*groups));
    return RW_OK;
}

static int32_t prepare_request(rw_world *w, const rw_path_request *r) {
    if (!w || !r || !valid_movement_type(r->movement_type) ||
        r->has_heading > 1 || r->allow_reverse > 1 || r->prefer_clearance > 1 ||
        (r->has_heading && !rw_finite_game_value(r->heading)) || r->goal_radius < 0 ||
        r->goal_radius > INT16_MAX || w->config.map_width >= INT16_MAX ||
        w->config.map_height >= INT16_MAX) return RW_INVALID;
    if (!w->layers[r->movement_type]) return RW_NOT_FOUND;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    if (has_groups(r->movement_type)) {
        return prepare_groups(w,r->movement_type,(uint32_t)(w->config.map_width * w->config.map_height));
    }
    return RW_OK;
}

static int valid_path_output(rw_grid_point *points, uint32_t capacity, uint32_t *count) {
    size_t bytes = (size_t)capacity * sizeof(*points);
    return count && (!capacity || (points && bytes / sizeof(*points) == capacity &&
        !rw_ranges_overlap(points,bytes,count,sizeof(*count))));
}

int32_t rw_world_find_path(rw_world *w, const rw_path_request *r,
                           rw_grid_point *points, uint32_t capacity, uint32_t *count) {
    if (!w || w->callback_depth || !valid_path_output(points,capacity,count)) return RW_INVALID;
    int32_t status = prepare_request(w,r);
    if (status != RW_OK) return status;
    return rw_path_solve(w->layers[r->movement_type],w->groups[r->movement_type],w->config.map_width,
                         w->config.map_height,r,points,capacity,count,NULL);
}

static int32_t solve_job(rw_world *w, const rw_tile_cost *cells, const rw_path_request *r,
                         uint32_t flags, rw_path_job **result) {
    rw_path_job *job = calloc(1,sizeof(*job));
    if (!job) return RW_ALLOCATION;
    int32_t status = rw_path_solve(cells,w->groups[r->movement_type],w->config.map_width,w->config.map_height,
                                   r,NULL,0,&job->count,&job->points);
    if (status != RW_OK) { free(job); return status; }
    float delay = rw_path_delay(r,w->config.map_width,w->config.map_height,flags);
    job->owner = w;
    job->timing = (rw_path_timing){delay,delay,0,!(flags & RW_PATH_LOCKSTEP)};
    link_job(&w->waiting,job);
    *result = job;
    return RW_OK;
}

static void make_direct_route(const rw_world_config *cfg, rw_vec2 start, rw_vec2 target, rw_unit_route *route,
                              int airborne, int escaping) {
    rw_vec2 goal = {
        rw_clamp(target.x,0,(float)(cfg->tile_width*cfg->map_width)),
        rw_clamp(target.y,0,(float)(cfg->tile_height*cfg->map_height))
    };
    if (airborne && !escaping) { route->points[route->count++] = goal; return; }
    float heading = rw_bearing(start.x,start.y,goal.x,goal.y);
    float length = rw_distance(start.x,start.y,goal.x,goal.y);
    float cosine = rw_cos_deg(heading), sine = rw_sin_deg(heading);
    if (escaping) {
        if (length > 60.0f) { length = 60.0f; route->truncated = 1; }
        route->points[route->count++] = (rw_vec2){start.x+cosine*length,start.y+sine*length};
        return;
    }
    int steps = rw_java_int(length*0.05f-1.0f);
    for (int i=0; i<steps; ++i) {
        start.x += cosine*20.0f;
        start.y += sine*20.0f;
        if (!i && steps >= 4) continue;
        route->points[route->count++] = start;
        /* 直达路线保留到第 119 点。达到上限时不再写精确终点。 */
        if (route->count == RW_UNIT_PATH_CAPACITY-1) { route->truncated = 1; return; }
    }
    route->points[route->count++] = goal;
}

static int32_t submit_path(rw_world *w, const rw_path_request *r, uint32_t flags, rw_path_job **result,
                           const rw_unit_state *planner, rw_vec2 target, rw_unit_route *direct) {
    if (!result || flags & ~(uint32_t)(RW_PATH_LOCKSTEP | RW_PATH_LOW_PRIORITY | RW_PATH_URGENT_REFRESH))
        return RW_INVALID;
    int32_t status = prepare_request(w,r);
    if (status != RW_OK) return status;
    int32_t type = r->movement_type;
    rw_tile_cost *cells = w->layers[type];
    rw_vec2 start = {0};
    rw_grid_point from = {0};
    if (planner) {
        start = (rw_vec2){planner->motion.x,planner->motion.y};
        from = rw_terrain_grid(&w->config,start,0);
        rw_tile_info tile = rw_terrain_sample(&w->config,cells,type,from.x,from.y);
        int escaping = tile.blocked && !tile.blocked_ignoring_buildings;
        if (escaping || (planner->flags & RW_UNIT_AIRBORNE)) {
            make_direct_route(&w->config,start,target,direct,1,escaping);
            return RW_OK;
        }
    }
    uint32_t urgent = planner != NULL || (flags & RW_PATH_URGENT_REFRESH) != 0;
    path_refresh refresh = required_refresh(w,type,urgent);
    /* 只有需要刷新时才复制该层。求解失败仍保留请求前的缓存内容与刷新时钟。 */
    if (refresh.objects || refresh.clearance) {
        size_t bytes = (size_t)w->config.map_width * (size_t)w->config.map_height * sizeof(*cells);
        cells = malloc(bytes);
        if (!cells) return RW_ALLOCATION;
        memcpy(cells,w->layers[type],bytes);
        refresh_cells(w,cells,type,refresh);
    }
    rw_grid_point hit;
    if (planner && !trace_cells(w,cells,type,from,rw_terrain_grid(&w->config,target,0),
                                80,r->prefer_clearance ? 3 : 0,1,&hit))
        make_direct_route(&w->config,start,target,direct,0,0);
    else status = solve_job(w,cells,r,flags,result);
    if (status != RW_OK) {
        if (cells != w->layers[type]) free(cells);
        return status;
    }
    if (cells != w->layers[type]) {
        if (w->frame && !w->frame->old_layers[type]) w->frame->old_layers[type] = w->layers[type];
        else free(w->layers[type]);
        w->layers[type] = cells;
    }
    commit_refresh(w,type,urgent,refresh);
    return RW_OK;
}

int32_t rw_world_queue_path(rw_world *w, const rw_path_request *r, uint32_t flags, rw_path_job **result) {
    if (!w || w->callback_depth) return RW_INVALID;
    return submit_path(w,r,flags,result,NULL,(rw_vec2){0},NULL);
}

int32_t rw_path_job_timing(const rw_path_job *job, rw_path_timing *timing) {
    if (!job || !timing) return RW_INVALID;
    *timing = job->timing;
    return RW_OK;
}

int32_t rw_path_job_read(const rw_path_job *job, rw_grid_point *points, uint32_t capacity, uint32_t *count) {
    if (!job || !valid_path_output(points,capacity,count)) return RW_INVALID;
    if (!job->timing.readable) { *count = 0; return 0; }
    *count = job->count;
    if (capacity < job->count) return RW_CAPACITY;
    if (job->count) memcpy(points,job->points,(size_t)job->count * sizeof(*points));
    return 1;
}

/* 帧内替换路线：仅释放本事务新建的资源，已提交状态的路线留给提交或回滚。 */
static void drop_route(rw_world *w, int32_t slot, rw_unit_route *route) {
    if (!w->frame) { free_route(route); return; }
    const rw_world_entry *old = &w->current.entries[slot];
    if (route != old->route && route != old->incoming) free_route(route);
}

static int32_t request_unit_path(rw_world *w, uint32_t id, rw_vec2 target,
                                 const rw_unit_path_options *options, int plan) {
    if (!w || !options || !rw_finite_game_value(target.x) || !rw_finite_game_value(target.y)) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0) return RW_NOT_FOUND;
    rw_world_entry *e = &(w->frame ? w->pending.entries : w->current.entries)[slot];
    if (!e->listed) return RW_NOT_FOUND;
    if (!(e->unit.flags & RW_UNIT_ORDERABLE) || options->allow_reverse > 1) return RW_INVALID;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    const rw_motion *motion = &e->unit.motion;
    rw_path_request r = {
        .start=rw_terrain_grid(&w->config,(rw_vec2){motion->x,motion->y},1),
        .end=rw_terrain_grid(&w->config,target,1), .movement_type=e->terrain.movement_type,
        .goal_radius=options->goal_radius, .clearance_threshold=options->clearance_threshold,
        .heading=motion->heading,.has_heading=1,.allow_reverse=options->allow_reverse || motion->reversing,
        .prefer_clearance=options->prefer_clearance
    };
    rw_unit_route *route = calloc(1,sizeof(*route));
    if (!route) return RW_ALLOCATION;
    /* 原版在提交期间把请求者标记为移动，刷新该层时跳过自身占位。 */
    uint32_t flags = e->unit.flags;
    e->unit.flags |= RW_UNIT_MOVING;
    int32_t status = submit_path(w,&r,options->flags,&route->job,plan ? &e->unit : NULL,target,route);
    if (!plan || status != RW_OK) e->unit.flags = flags;
    if (status != RW_OK) { free(route); return status; }
    if (target.x != e->path_target.x || target.y != e->path_target.y) e->single_node_count = 0;
    e->path_target = target;
    rw_path_job *job = route->job;
    if (w->frame) w->frame->routes_changed = 1;
    else if (!e->order_count) e->order_control = 0;
    if (!job) {
        /* 新的直达路线立刻可见；尚未交付的逐格请求仍可在之后覆盖它。 */
        drop_route(w,slot,e->route);
        e->route = route;
        e->route_index = e->route_cleared = 0;
        return RW_OK;
    }
    route->truncated = job->count >= RW_UNIT_PATH_CAPACITY;
    route->count = route->truncated ? RW_UNIT_PATH_CAPACITY : job->count;
    for (uint32_t i=0; i<route->count; ++i) {
        route->points[i] = (rw_vec2){
            (float)(job->points[i].x*w->config.tile_width + w->config.tile_width/2),
            (float)(job->points[i].y*w->config.tile_height + w->config.tile_height/2)
        };
    }
    drop_route(w,slot,e->incoming);
    e->incoming = route;
    return RW_OK;
}

int32_t rw_world_queue_unit_path(rw_world *w, uint32_t id, rw_vec2 target, const rw_unit_path_options *options) {
    if (w && w->callback_depth) return RW_INVALID;
    return request_unit_path(w,id,target,options,0);
}

int32_t rw_world_plan_unit_path(rw_world *w, uint32_t id, rw_vec2 target, const rw_unit_path_options *options) {
    if (w && w->callback_depth) return RW_INVALID;
    return request_unit_path(w,id,target,options,1);
}

int32_t rw_world_set_route_driver(rw_world *w, uint32_t id, const rw_route_driver *driver) {
    if (!w || w->callback_depth || (driver && (!rw_finite_game_value(driver->reverse_speed) ||
        !rw_finite_game_value(driver->bearing_y_scale) || driver->align_first > 1))) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].listed) return RW_NOT_FOUND;
    rw_world_entry *e = &w->current.entries[slot];
    if (!(e->unit.flags & RW_UNIT_ORDERABLE)) return RW_INVALID;
    if (!driver && e->order_count) return RW_INVALID;
    e->driving = driver != NULL;
    if (!e->order_count) e->order_control = 0;
    if (driver) e->driver = *driver;
    return RW_OK;
}

static void clear_waypoints(rw_world_entry *e) {
    e->route_index = e->route ? e->route->count : 0;
    e->route_cleared = 1;
    e->single_node_count = 0;
    e->unit.formation_age = e->formation.last_node_age = e->replan_delay = 0;
}

static void finish_order(rw_world_entry *e) {
    e->builder.working=0;
    e->order_head = (e->order_head+1) % RW_MOVE_QUEUE_CAPACITY;
    --e->order_count;
    e->order_elapsed = e->near_time = 0;
    if (!e->order_count) e->formation.follow_lag = e->formation.follow_idle = e->unit.moving_time = 0;
    clear_waypoints(e);
}

static int valid_move_order(const rw_move_order *order) {
    return order && !(order->path_flags & ~(uint32_t)RW_PATH_LOCKSTEP) &&
        rw_finite_game_value(order->target.x) && rw_finite_game_value(order->target.y);
}

static void enable_order_driver(rw_world_entry *e) {
    if (!e->driving) e->driver = (rw_route_driver){.reverse_speed=0.6f,.bearing_y_scale=1};
    e->driving = e->order_control = 1;
}

static void append_order(rw_world_entry *e, rw_order order, rw_order_group group) {
    uint32_t index = (e->order_head+e->order_count)%RW_MOVE_QUEUE_CAPACITY;
    e->orders[index] = order;
    e->order_groups[index] = group;
    ++e->order_count;
}

static int32_t copy_orders(rw_world_entry *e) {
    rw_order *copy=malloc(RW_MOVE_QUEUE_CAPACITY*sizeof(*copy));
    if (!copy) return RW_ALLOCATION;
    if (e->orders) memcpy(copy,e->orders,RW_MOVE_QUEUE_CAPACITY*sizeof(*copy));
    e->orders=copy;
    return RW_OK;
}

static int is_move_order(const rw_order *order) {
    return !order->target_id && !order->build_kind;
}

static int32_t queue_order(rw_world *w, uint32_t id, rw_order order, uint32_t append) {
    int32_t slot = find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].listed) return RW_NOT_FOUND;
    rw_world_entry *e = &w->current.entries[slot];
    if (!(e->unit.flags & RW_UNIT_ORDERABLE)) return RW_INVALID;
    if (!is_move_order(&order) && !(e->unit.flags&RW_UNIT_BUILDER)) return RW_INVALID;
    if (append && e->order_count == RW_MOVE_QUEUE_CAPACITY) return RW_CAPACITY;
    /* 替换订单会重编跟随者，提前分配以便任一步失败时保留旧队列。 */
    rw_order *orders=e->orders;
    if (!orders) {
        orders=malloc(RW_MOVE_QUEUE_CAPACITY*sizeof(*orders));
        if (!orders) return RW_ALLOCATION;
    }
    if (!append) {
        int32_t status=rw_world_clear_moves(w,id);
        if (status!=RW_OK) {
            if (!e->orders) free(orders);
            return status;
        }
        e=&w->current.entries[slot];
    }
    e->orders=orders;
    enable_order_driver(e);
    append_order(e,order,(rw_order_group){0});
    return RW_OK;
}

int32_t rw_world_queue_move(rw_world *w, uint32_t id, const rw_move_order *order) {
    if (!w || w->callback_depth || !valid_move_order(order)) return RW_INVALID;
    return queue_order(w,id,(rw_order){.move=*order},1);
}

static rw_order target_order(uint32_t target_id, uint32_t reclaim) {
    /* 原版目标型订单的原始坐标由重置入口写为 (2,2)，目标引用决定实际位置。 */
    return (rw_order){.move.target={2,2},.target_id=target_id,.reclaim=reclaim};
}

static int32_t queue_target_order(rw_world *w, uint32_t id, uint32_t target_id, uint32_t append, uint32_t reclaim) {
    if (!w || w->callback_depth || append>1 || !target_id) return RW_INVALID;
    int32_t target=find_slot(w,target_id);
    if (target<0 || !w->current.entries[target].listed) return RW_NOT_FOUND;
    return queue_order(w,id,target_order(target_id,reclaim),append);
}

int32_t rw_world_command_repair(rw_world *w, uint32_t id, uint32_t target_id, uint32_t append) {
    return queue_target_order(w,id,target_id,append,0);
}

int32_t rw_world_command_reclaim(rw_world *w, uint32_t id, uint32_t target_id, uint32_t append) {
    return queue_target_order(w,id,target_id,append,1);
}

int32_t rw_world_command_build(rw_world *w, uint32_t id, uint32_t kind, const rw_vec2 *point, uint32_t append) {
    if (!w || w->callback_depth || !point || append>1 ||
        kind>=sizeof(building_types)/sizeof(*building_types) || kind==RW_INCOME_COMMAND_CENTER || !building_types[kind].build_rate[0] ||
        !rw_finite_game_value(point->x) || !rw_finite_game_value(point->y)) return RW_INVALID;
    return queue_order(w,id,(rw_order){.move.target=*point,.build_kind=kind},append);
}

static uint32_t work_target(const rw_world_entry *e) {
    return e->order_count ? e->orders[e->order_head].target_id : 0;
}

static const rw_order *queued_order(const rw_world *w, uint32_t id, uint32_t index) {
    int32_t slot=find_slot(w,id);
    if (slot<0) return NULL;
    const rw_world_entry *e=&w->current.entries[slot];
    if (!e->listed || index>=e->order_count) return NULL;
    return &e->orders[(e->order_head+index)%RW_MOVE_QUEUE_CAPACITY];
}

static int32_t queued_work_target(const rw_world *w, uint32_t id, uint32_t index, uint32_t *target_id, uint32_t reclaim) {
    if (!w || !target_id) return RW_INVALID;
    const rw_order *order=queued_order(w,id,index);
    if (!order) return RW_NOT_FOUND;
    *target_id=order->reclaim==reclaim ? order->target_id : 0;
    return RW_OK;
}

int32_t rw_world_get_queued_repair_target(const rw_world *w, uint32_t id, uint32_t index, uint32_t *target_id) {
    return queued_work_target(w,id,index,target_id,0);
}

int32_t rw_world_get_queued_reclaim_target(const rw_world *w, uint32_t id, uint32_t index, uint32_t *target_id) {
    return queued_work_target(w,id,index,target_id,1);
}

int32_t rw_world_get_queued_build_kind(const rw_world *w, uint32_t id, uint32_t index, uint32_t *kind) {
    if (!w || !kind) return RW_INVALID;
    const rw_order *order=queued_order(w,id,index);
    if (!order) return RW_NOT_FOUND;
    *kind=order->build_kind;
    return RW_OK;
}

static rw_move_status move_view(const rw_world_entry *e) {
    rw_move_status status = {.count=e->order_count,.elapsed=e->order_elapsed,
                             .near_time=e->near_time,.replan_delay=e->replan_delay};
    if (e->order_count) status.target = e->orders[e->order_head].move.target;
    return status;
}

int32_t rw_world_get_move(const rw_world *w, uint32_t id, rw_move_status *status) {
    if (!w || !status) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].listed) return RW_NOT_FOUND;
    *status = move_view(&w->current.entries[slot]);
    return RW_OK;
}

int32_t rw_world_get_formation(const rw_world *w, uint32_t id, rw_formation_state *state) {
    if (!w || !state) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].listed) return RW_NOT_FOUND;
    *state = w->current.entries[slot].formation;
    return RW_OK;
}

int32_t rw_world_get_queued_move(const rw_world *w, uint32_t id, uint32_t index, rw_move_order *order) {
    if (!w || !order) return RW_INVALID;
    const rw_order *queued=queued_order(w,id,index);
    if (!queued) return RW_NOT_FOUND;
    *order=queued->move;
    return RW_OK;
}

static int32_t form_group(rw_world *w, uint64_t group, uint32_t loose, uint64_t *last_group) {
    rw_group_member *members = calloc(w->count,sizeof(*members));
    if (!members) return RW_ALLOCATION;
    uint32_t n = 0;
    rw_vec2 target = {0};
    for (uint32_t i = 0; i < w->count; ++i) {
        rw_world_entry *e = &w->pending.entries[w->order[i]];
        if (!e->listed || !e->order_count || e->order_groups[e->order_head].serial != group ||
            !(e->unit.flags & RW_UNIT_CAN_MOVE)) continue;
        target = e->orders[e->order_head].move.target;
        members[n++] = (rw_group_member){&e->unit,&e->formation,e->terrain.movement_type,&e->order_groups[e->order_head]};
    }
    int32_t result = rw_assign_formation(members,n,target,loose,w->config.time_ms,group,last_group);
    free(members);
    return result;
}

int32_t rw_world_form_moves(rw_world *w, const uint32_t *ids, uint32_t count, uint32_t loose) {
    if (!w || w->callback_depth || !ids || !count || count > w->count || loose > 1) return RW_INVALID;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    memset(w->queue,0,w->used*sizeof(*w->queue));
    for (uint32_t i = 0; i < count; ++i) {
        int32_t slot = find_slot(w,ids[i]);
        if (slot < 0 || !w->current.entries[slot].listed) return RW_NOT_FOUND;
        const rw_world_entry *e=&w->current.entries[slot];
        if (w->queue[slot] || !e->order_count || !is_move_order(&e->orders[e->order_head])) return RW_INVALID;
        w->queue[slot] = 1;
    }
    begin_step(w);
    uint64_t group = w->last_group+1u, last_group = group;
    if (!group) return RW_CAPACITY;
    for (uint32_t i = 0; i < w->used; ++i) {
        rw_world_entry *e = &w->pending.entries[i];
        if (w->queue[i]) e->order_groups[e->order_head] = (rw_order_group){group,loose};
    }
    int32_t result = form_group(w,group,loose,&last_group);
    if (result == RW_OK) {
        w->last_group = last_group;
        commit_step(w,w->config.time_ms,w->config.tick);
    }
    return result;
}

static int32_t clear_moves_pending(rw_world *w, rw_world_entry *e, uint64_t *last_group) {
    if (e->order_count) e->builder.working=0;
    e->order_head = e->order_count = 0;
    e->order_elapsed = e->near_time = e->formation.follow_lag = e->formation.follow_idle = e->unit.moving_time = 0;
    clear_waypoints(e);
    rw_order_group regroup = {0};
    for (uint32_t i = 0; i < w->count; ++i) {
        rw_world_entry *other = &w->pending.entries[w->order[i]];
        if (!other->listed || other->unit.leader_id != e->unit.id) continue;
        other->unit.leader_id = 0;
        regroup = other->order_count ? other->order_groups[other->order_head] : (rw_order_group){0};
    }
    if (regroup.serial) {
        int32_t result = form_group(w,regroup.serial,regroup.loose,last_group);
        if (result != RW_OK) return result;
    }
    e->unit.leader_id = 0;
    return RW_OK;
}

static int32_t clear_lifecycle_pending(rw_world *w, rw_world_entry *e, uint64_t *last_group) {
    if (!(e->unit.flags & RW_UNIT_ORDERABLE)) return RW_OK;
    int32_t result = clear_moves_pending(w,e,last_group);
    if (result != RW_OK) return result;
    /* 同帧新路线可能被后序父对象的级联死亡清掉；旧资源仍留给事务提交或回滚。 */
    const rw_world_entry *old = &w->current.entries[e-w->pending.entries];
    if (e->route != old->route && e->route != old->incoming) free_route(e->route);
    /* 原版清除已交付航点和候选引用，但待交付寻路请求仍由对象持有。 */
    e->route = NULL;
    e->route_index = 0;
    e->collision.neighbors = (rw_neighbors){0};
    return RW_OK;
}

static int valid_event(uint32_t event) {
    return event >= RW_EVENT_DESTROYED && event <= RW_EVENT_KILLED_UNIT;
}

int32_t rw_world_set_events(rw_world *w, uint32_t id, const rw_event_state *state,
                            const rw_event_listener *listeners) {
    if (!w || w->callback_depth || !state || !state->type_id || !isfinite(state->energy) ||
        state->listener_count > INT32_MAX || (state->listener_count && !listeners)) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].lifecycle_enabled) return RW_NOT_FOUND;
    if (!(w->current.entries[slot].unit.flags & RW_UNIT_ORDERABLE)) return RW_INVALID;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    uint32_t count = state->listener_count;
    if (count && SIZE_MAX / count < sizeof(*listeners)) return RW_INVALID;
    for (uint32_t i = 0; i < count; ++i) {
        const rw_event_listener *l = &listeners[i];
        if (!valid_event(l->event) || (l->action_flags & ~(uint32_t)RW_EVENT_ADD_ENERGY) ||
            l->recursion_limit > 100 || l->message_target > RW_MESSAGE_EVENT_SOURCE || !isfinite(l->energy_add))
            return RW_INVALID;
    }
    rw_event_listener *copy = count ? malloc((size_t)count*sizeof(*copy)) : NULL;
    if (count && !copy) return RW_ALLOCATION;
    if (count) memcpy(copy,listeners,(size_t)count*sizeof(*copy));
    rw_world_entry *e = &w->current.entries[slot];
    free(e->listeners);
    e->listeners = copy;
    e->events = *state;
    return RW_OK;
}

int32_t rw_world_get_events(const rw_world *w, uint32_t id, rw_event_state *state,
                            rw_event_listener *listeners, uint32_t capacity) {
    if (!w || !state || (capacity && !listeners) ||
        (capacity && SIZE_MAX / capacity < sizeof(*listeners)) ||
        rw_ranges_overlap(state,sizeof(*state),listeners,(size_t)capacity*sizeof(*listeners))) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0) return RW_NOT_FOUND;
    const rw_world_entry *e = &w->current.entries[slot];
    *state = e->events;
    if (capacity < e->events.listener_count) return RW_CAPACITY;
    if (e->events.listener_count) memcpy(listeners,e->listeners,(size_t)e->events.listener_count*sizeof(*listeners));
    return RW_OK;
}

uint32_t rw_world_event_count(const rw_world *w) { return w ? w->current.event_count : 0; }

int32_t rw_world_event_at(const rw_world *w, uint32_t ordinal, rw_queued_event *event) {
    if (!w || !event) return RW_INVALID;
    if (ordinal >= w->current.event_count) return RW_NOT_FOUND;
    *event = w->current.events[ordinal];
    return RW_OK;
}

static void discard_event_changes(rw_world *w) {
    if (w->pending.events != w->current.events) free(w->pending.events);
    w->pending.events = w->current.events;
    w->pending.event_count = w->current.event_count;
    w->pending.event_capacity = w->current.event_capacity;
}

static int32_t reserve_events(rw_world *w, uint32_t needed) {
    rw_world_bank *b = &w->pending;
    if (b->events != w->current.events && b->event_capacity >= needed) return RW_OK;
    uint32_t capacity = b->event_capacity ? b->event_capacity : 8;
    while (capacity < needed) {
        if (capacity > (uint32_t)INT32_MAX / 2) { capacity = needed; break; }
        capacity *= 2;
    }
    if (SIZE_MAX / capacity < sizeof(*b->events)) return RW_ALLOCATION;
    rw_queued_event *copy = malloc((size_t)capacity*sizeof(*copy));
    if (!copy) return RW_ALLOCATION;
    if (b->event_count) memcpy(copy,b->events,(size_t)b->event_count*sizeof(*copy));
    if (b->events != w->current.events) free(b->events);
    b->events = copy;
    b->event_capacity = capacity;
    return RW_OK;
}

static int32_t emit_event_pending(rw_world *w, uint32_t slot, uint32_t event, uint32_t source) {
    const rw_world_entry *e = &w->pending.entries[slot];
    uint32_t count = 0;
    for (uint32_t i = 0; i < e->events.listener_count; ++i) count += e->listeners[i].event == event;
    if (!count) return RW_OK;
    if (count > (uint32_t)INT32_MAX - w->pending.event_count) return RW_CAPACITY;
    int32_t result = reserve_events(w,w->pending.event_count+count);
    if (result != RW_OK) return result;
    /* 监听器逆序入队；条目保留旧定义的动作，即使接收者随后被移除或换类型。 */
    for (uint32_t i = e->events.listener_count; i; --i) if (e->listeners[i-1].event == event)
        w->pending.events[w->pending.event_count++] = (rw_queued_event){e->unit.id,source,e->events.type_id,i-1,e->listeners[i-1]};
    return RW_OK;
}

int32_t rw_world_emit_event(rw_world *w, uint32_t id, uint32_t event, uint32_t source_id) {
    if (!w || w->callback_depth || !valid_event(event)) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0 || (source_id && find_slot(w,source_id) < 0)) return RW_NOT_FOUND;
    begin_step(w);
    int32_t result = emit_event_pending(w,(uint32_t)slot,event,source_id);
    if (result != RW_OK) { discard_event_changes(w); return result; }
    commit_step(w,w->config.time_ms,w->config.tick);
    return RW_OK;
}

static int32_t process_events_pending(rw_world *w) {
    if (!w->pending.event_count) return RW_OK;
    int32_t result = reserve_events(w,w->pending.event_count);
    if (result != RW_OK) return result;
    /* 每轮只执行开始时的快照；新事件按自身监听器上限进入下一轮。 */
    for (uint32_t round = 0; round < 105 && w->pending.event_count; ++round) {
        uint32_t count = w->pending.event_count;
        for (uint32_t i = count; i; --i) {
            rw_queued_event event = w->pending.events[i-1];
            rw_world_entry *e = &w->pending.entries[find_slot(w,event.receiver_id)];
            if (e->events.type_id != event.type_id) continue;
            if (event.listener.action_flags & RW_EVENT_ADD_ENERGY) {
                float energy = e->events.energy + event.listener.energy_add;
                if (!isfinite(energy)) return RW_INVALID;
                e->events.energy = energy;
            }
            uint32_t target = event.listener.message_target == RW_MESSAGE_SELF ? event.receiver_id :
                event.listener.message_target == RW_MESSAGE_EVENT_SOURCE ? event.source_id : 0;
            if (target) {
                result = emit_event_pending(w,(uint32_t)find_slot(w,target),RW_EVENT_NEW_MESSAGE,event.receiver_id);
                if (result != RW_OK) return result;
            }
        }
        uint32_t kept = 0;
        for (uint32_t i = count; i < w->pending.event_count; ++i)
            if (round < w->pending.events[i].listener.recursion_limit)
                w->pending.events[kept++] = w->pending.events[i];
        w->pending.event_count = kept;
    }
    w->pending.event_count = 0;
    return RW_OK;
}

int32_t rw_world_process_events(rw_world *w) {
    if (!w || w->callback_depth) return RW_INVALID;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    begin_step(w);
    int32_t result = process_events_pending(w);
    if (result != RW_OK) { discard_event_changes(w); return result; }
    commit_step(w,w->config.time_ms,w->config.tick);
    return RW_OK;
}

static int32_t change_team_pending(rw_world *w, uint32_t root, int32_t team) {
    if (w->pending.entries[root].unit.team==team) return RW_OK;
    /* 死亡解绑时外层正在使用生命周期栈。独立栈按舱序、槽序深入，退出时才发事件。 */
    struct team_frame { uint32_t slot, next; };
    struct team_frame *stack=calloc(w->used,sizeof(*stack));
    if (!stack) return RW_ALLOCATION;
    stack[0].slot=root;
    uint32_t depth=1;
    int32_t result=RW_OK;
    while (depth) {
        struct team_frame *frame=&stack[depth-1];
        rw_world_entry *e=&w->pending.entries[frame->slot];
        if (!frame->next) {
            /* 先改队伍，重复成员、回边和原已同队的分支都会短路。 */
            e->unit.team=team;
            e->team_registered=e->lifecycle_enabled && !e->health.dead;
        }
        uint32_t cargo=(e->transport.flags & RW_TRANSPORT_KEEP_CARGO_TEAM) ? 0:e->cargo_count;
        uint32_t i=frame->next++, id;
        if (i<cargo) id=e->cargo[i];
        else if (i-cargo<e->attachment.stored_slot_count) {
            if (attachment_options(e,i-cargo) & SLOT_KEEP_TEAM) continue;
            id=e->attachments[i-cargo].unit_id;
            if (!id) continue;
        } else {
            result=emit_event_pending(w,frame->slot,RW_EVENT_TEAM_CHANGED,0);
            if (result!=RW_OK) break;
            --depth;
            continue;
        }
        int32_t child=find_slot(w,id);
        if (child<0) { result=RW_NOT_FOUND; break; }
        if (w->pending.entries[child].unit.team!=team)
            stack[depth++]=(struct team_frame){(uint32_t)child,0};
    }
    free(stack);
    return result;
}

static int32_t cargo_transfer_pending(rw_world *w, uint32_t parent, uint32_t child, int entering) {
    rw_world_entry *carrier=&w->pending.entries[parent];
    int32_t result;
    if (entering && (carrier->transport.flags & RW_TRANSPORT_ADOPT_TEAM) && carrier->unit.team==-1) {
        result=change_team_pending(w,parent,w->pending.entries[child].unit.team);
        if (result!=RW_OK) return result;
    }
    result=emit_event_pending(w,parent,
        entering ? RW_EVENT_TRANSPORTING_NEW_UNIT:RW_EVENT_TRANSPORT_UNLOADED_OR_REMOVED,
        w->pending.entries[child].unit.id);
    if (result!=RW_OK) return result;
    result=emit_event_pending(w,child,entering ? RW_EVENT_ENTERED_TRANSPORT:RW_EVENT_LEFT_TRANSPORT,
        carrier->unit.id);
    if (result!=RW_OK) return result;
    if (!entering && (carrier->transport.flags & RW_TRANSPORT_NEUTRAL_WHEN_EMPTY) && !carrier->cargo_count)
        return change_team_pending(w,parent,-1);
    return RW_OK;
}

static int32_t append_cargo_copy(rw_world_entry *parent, uint32_t child_id) {
    uint32_t count=parent->cargo_count;
    if (count>=INT32_MAX || SIZE_MAX/(count+1)<sizeof(uint32_t)) return RW_CAPACITY;
    uint32_t *cargo=malloc((size_t)(count+1)*sizeof(*cargo));
    if (!cargo) return RW_ALLOCATION;
    if (count) memcpy(cargo,parent->cargo,(size_t)count*sizeof(*cargo));
    cargo[count]=child_id;
    parent->cargo=cargo;
    parent->cargo_count=count+1;
    return RW_OK;
}

int32_t rw_world_load_cargo_unchecked(rw_world *w, uint32_t parent_id, uint32_t child_id) {
    if (!w || w->callback_depth) return RW_INVALID;
    int32_t parent_slot=find_slot(w,parent_id), child_slot=find_slot(w,child_id);
    if (parent_slot<0 || child_slot<0) return RW_NOT_FOUND;
    begin_step(w);
    int32_t result=append_cargo_copy(&w->pending.entries[parent_slot],child_id);
    if (result!=RW_OK) return result;
    set_transport_parent(&w->pending.entries[child_slot],parent_id);
    result=cargo_transfer_pending(w,(uint32_t)parent_slot,(uint32_t)child_slot,1);
    return finish_attachment_update(w,result);
}

static uint32_t cargo_index(const rw_world_entry *parent, uint32_t id) {
    for (uint32_t i=0; i<parent->cargo_count; ++i) if (parent->cargo[i]==id) return i;
    return parent->cargo_count;
}

static int32_t take_cargo_pending(rw_world *w, uint32_t parent_slot, uint32_t i) {
    rw_world_entry *parent=&w->pending.entries[parent_slot];
    if (i==parent->cargo_count) return RW_OK;
    if (i+1<parent->cargo_count && parent->cargo==w->current.entries[parent_slot].cargo) {
        size_t bytes=(size_t)parent->cargo_count*sizeof(*parent->cargo);
        uint32_t *copy=malloc(bytes);
        if (!copy) return RW_ALLOCATION;
        memcpy(copy,parent->cargo,bytes);
        parent->cargo=copy;
    }
    --parent->cargo_count;
    if (i<parent->cargo_count)
        memmove(parent->cargo+i,parent->cargo+i+1,(size_t)(parent->cargo_count-i)*sizeof(*parent->cargo));
    return RW_OK;
}

static int32_t remove_cargo_pending(rw_world *w, uint32_t parent_slot, uint32_t slot, int clear_transport) {
    rw_world_entry *child=&w->pending.entries[slot], *parent=&w->pending.entries[parent_slot];
    /* 解绑只依据舱内成员；显式移出依据运输父，即使快照中缺少成员也派发事件。 */
    uint32_t i=cargo_index(parent,child->unit.id);
    if (i==parent->cargo_count && !clear_transport) return RW_OK;
    int32_t result=take_cargo_pending(w,parent_slot,i);
    if (result!=RW_OK) return result;
    if (clear_transport) set_transport_parent(child,0);
    return cargo_transfer_pending(w,parent_slot,slot,0);
}

int32_t rw_world_remove_cargo(rw_world *w, uint32_t parent_id, uint32_t child_id) {
    if (!w || w->callback_depth) return RW_INVALID;
    int32_t parent_slot=find_slot(w,parent_id), child_slot=find_slot(w,child_id);
    if (parent_slot<0 || child_slot<0) return RW_NOT_FOUND;
    if (w->current.entries[child_slot].transport_parent_id!=parent_id) return RW_OK;
    begin_step(w);
    int32_t result=remove_cargo_pending(w,(uint32_t)parent_slot,(uint32_t)child_slot,1);
    return finish_attachment_update(w,result);
}

static int32_t detach_pending(rw_world *w, uint32_t slot) {
    rw_world_entry *child = &w->pending.entries[slot];
    if (!child->attachment.parent_id) return RW_OK;
    int32_t parent_slot = find_slot(w,child->attachment.parent_id);
    rw_world_entry *parent = &w->pending.entries[parent_slot];
    int32_t result=copy_attachment_slots(w,parent);
    if (result!=RW_OK) return result;
    result=remove_cargo_pending(w,(uint32_t)parent_slot,slot,0);
    if (result!=RW_OK) return result;
    parent->attachments[child->attachment.slot].unit_id = 0;
    child->attachment.parent_id = 0;
    child->attachment.slot = -1;
    child->unit.flags &= ~(uint32_t)(RW_UNIT_ATTACHED | RW_UNIT_COLLIDABLE);
    if (child->attachment.collidable_on_detach && !child->health.dead) child->unit.flags |= RW_UNIT_COLLIDABLE;
    return emit_event_pending(w,(uint32_t)parent_slot,RW_EVENT_ATTACHMENT_REMOVED,parent->unit.id);
}

/* 分配、失效与死亡共用目标槽的写时复制，同一帧最多复制一次，保留实际槽以外的尾部。 */
static int32_t copy_turret_targets(rw_world *w, rw_world_entry *entry) {
    if (entry->turret_targets!=w->current.entries[find_slot(w,entry->unit.id)].turret_targets) return RW_OK;
    size_t bytes=(size_t)entry->targets.stored_turret_count*sizeof(*entry->turret_targets);
    uint32_t *copy=malloc(bytes);
    if (!copy) return RW_ALLOCATION;
    memcpy(copy,entry->turret_targets,bytes);
    entry->turret_targets=copy;
    return RW_OK;
}

static int32_t append_projectile(rw_world *w, rw_projectile shot) {
    rw_projectile_list *shots=&w->pending.shots;
    if (w->pending.last_created==UINT64_MAX || shots->count==INT32_MAX) return RW_CAPACITY;
    if (shots->count==shots->capacity) {
        /* 连续射击复用两段存储。扩容时保留已提交段，整个事务成功后才释放。 */
        uint32_t capacity=shots->capacity ? shots->capacity*2u : 8u;
        if (SIZE_MAX/capacity<2*sizeof(*shots->items)) return RW_ALLOCATION;
        rw_projectile *copy=malloc((size_t)capacity*2*sizeof(*copy));
        if (!copy) return RW_ALLOCATION;
        if (shots->count) memcpy(copy,shots->items+shots->offset,shots->count*sizeof(*copy));
        if (shots->items!=w->current.shots.items) free(shots->items);
        *shots=(rw_projectile_list){copy,shots->count,capacity,0};
    }
    shot.creation_order=++w->pending.last_created;
    shot.area.remaining=shot.area.definition.duration;
    shots->items[shots->offset+shots->count++]=shot;
    return RW_OK;
}

static int32_t fire_fabricator_explosion(rw_world *w, rw_world_entry *entry) {
    static const float damage[]={350,450,850};
    const rw_motion *body=&entry->unit.motion;
    float angle=entry->turret_state_count ? entry->turrets[entry->turret_offset].motion.angle : body->heading;
    /* 炮口在转轴前方一个单位。瞬时弹的地面目标固定在建筑中心。 */
    rw_projectile shot={
        .state={.source_id=entry->unit.id,.x=body->x+rw_cos_deg(angle),.y=body->y+rw_sin_deg(angle),
                .height=entry->height,.heading=angle,.speed=1,.lifetime=99},
        .ground={body->x,body->y},
        .area.definition={damage[entry->income.level-1],90,0,35,RW_AREA_INSTANT|RW_AREA_FRIENDLY_FIRE}
    };
    if (!rw_finite_game_value(shot.state.x) || !rw_finite_game_value(shot.state.y)) return RW_INVALID;
    /* 类型发射回调先累加对象 ID 和 1，弹体工厂再递增一次，均按 Java int 回绕。 */
    entry->combat_stats.random_counter=java_signed((uint32_t)entry->combat_stats.random_counter+entry->unit.id+2u);
    return append_projectile(w,shot);
}

static int32_t kill_one_pending(rw_world *w, uint32_t slot, uint64_t *last_group, int force_remove) {
    rw_world_entry *e = &w->pending.entries[slot];
    if (e->turret_targets) for (uint32_t i = 0; i < e->targets.turret_count; ++i) {
        if (!e->turret_targets[i]) continue;
        int32_t result=copy_turret_targets(w,e);
        if (result!=RW_OK) return result;
        memset(e->turret_targets,0,(size_t)e->targets.turret_count*sizeof(*e->turret_targets));
        break;
    }
    e->team_registered = 0;
    e->listed = 0;
    e->health.dead = 1;
    e->unit.flags |= RW_UNIT_DEAD;
    e->death_ms = (int64_t)(w->frame ? w->frame->time_ms : w->config.time_ms);
    if (e->health.health > 0) e->health.health = 0;
    unlink_cell(&w->pending,slot);
    /* 基础建筑在未建成时直接移除，不调用完成建筑的残骸回调。 */
    uint32_t policy = force_remove ? 0 : e->death_policy;
    if ((policy & (RW_DEATH_BUILDING | RW_DEATH_CLEAR_CARGO)) && e->health.build_progress < 1)
        policy &= ~(uint32_t)(RW_DEATH_KEEP_WRECK | RW_DEATH_CLEAR_COLLIDABLE);
    if ((policy&RW_DEATH_BUILDING) && e->income.kind==RW_INCOME_FABRICATOR_115 && e->health.build_progress>=1) {
        int32_t result=fire_fabricator_explosion(w,e);
        if (result!=RW_OK) return result;
    }
    if (policy & RW_DEATH_CLEAR_COLLIDABLE) e->unit.flags &= ~(uint32_t)RW_UNIT_COLLIDABLE;
    if ((e->death_policy & RW_DEATH_CLEAR_CARGO) &&
        (force_remove || !(policy & RW_DEATH_DEFER_CARGO) || e->health.build_progress<1)) {
        int32_t result=clear_cargo_pending(w,slot,(e->death_policy & RW_DEATH_KILL_CARGO)!=0,1);
        if (result!=RW_OK) return result;
    }
    if (!(policy & RW_DEATH_KEEP_WRECK)) {
        int32_t result = clear_lifecycle_pending(w,e,last_group);
        if (result != RW_OK) return result;
        unlink_object(&w->pending,slot);
        e->removed = 1;
    }
    e->unit.leader_id = 0;
    if (e->unit.flags & RW_UNIT_ORDERABLE) e->targets.attack_target_id = 0;
    return clear_lifecycle_pending(w,e,last_group);
}

enum lifecycle_operation { KILL_OBJECT, REMOVE_ACTIVE_OBJECT, REMOVE_OBJECT, FORCE_REMOVE_OBJECT };

static int32_t lifecycle_pending(rw_world *w, uint32_t root, uint64_t *last_group,
                                 enum lifecycle_operation operation) {
    /* j.a() 先清舱再执行组件；bu() 则先清挂载，随后死亡/强制移除入口才清剩余货物。 */
    if (operation==REMOVE_OBJECT && (w->pending.entries[root].death_policy & RW_DEATH_CLEAR_CARGO)) {
        int32_t result=clear_cargo_pending(w,root,
            (w->pending.entries[root].death_policy & RW_DEATH_KILL_CARGO)!=0,1);
        if (result!=RW_OK) return result;
    }
    if (operation == KILL_OBJECT && !w->pending.entries[root].health.dead) {
        int32_t result = emit_event_pending(w,root,RW_EVENT_DESTROYED,0);
        if (result != RW_OK) return result;
    }
    uint32_t depth = 0;
    w->queue[depth++] = root;
    w->pending.entries[root].marked = w->pending.entries[root].attachment.stored_slot_count;
    while (depth) {
        uint32_t slot = w->queue[depth-1];
        rw_world_entry *e = &w->pending.entries[slot];
        if (e->marked) {
            rw_attachment_slot attachment = e->attachments[--e->marked];
            if (!attachment.unit_id) continue;
            uint32_t child_slot = (uint32_t)find_slot(w,attachment.unit_id);
            int32_t result = detach_pending(w,child_slot);
            if (result != RW_OK) return result;
            if (!attachment.keep_alive_when_parent_dies) {
                if (!w->pending.entries[child_slot].health.dead) {
                    result = emit_event_pending(w,child_slot,RW_EVENT_DESTROYED,0);
                    if (result != RW_OK) return result;
                }
                w->queue[depth++] = child_slot;
                w->pending.entries[child_slot].marked = w->pending.entries[child_slot].attachment.stored_slot_count;
            }
            continue;
        }
        /* 子槽倒序清理完后，父对象才解除自己的挂载。ci() 绕过类型死亡回调。 */
        int32_t result = detach_pending(w,slot);
        if (result != RW_OK) return result;
        if (e->factory.count) {
            result=refund_orders(w,&w->pending,e,0,e->factory.count);
            if (result!=RW_OK) return result;
        }
        if (slot != root || operation == KILL_OBJECT || operation == FORCE_REMOVE_OBJECT) {
            if (operation == REMOVE_ACTIVE_OBJECT && rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
            result = kill_one_pending(w,slot,last_group,slot != root || operation == FORCE_REMOVE_OBJECT);
        } else {
            if (operation == REMOVE_OBJECT)
                result = clear_lifecycle_pending(w,e,last_group);
            else if (e->order_control || e->orders) {
                if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
                result = clear_moves_pending(w,e,last_group);
                e->collision.neighbors = (rw_neighbors){0};
            }
            if (result != RW_OK) return result;
            e->team_registered = e->listed = 0;
            e->removed = 1;
            unlink_object(&w->pending,slot);
            if (operation == REMOVE_ACTIVE_OBJECT) {
                e->unit.flags |= RW_UNIT_DEAD;
                if (e->has_health) e->health.dead = 1;
                /* 本帧新建的路线没有其他持有者，提交前直接释放。 */
                const rw_world_entry *kept = &w->current.entries[slot];
                if (e->route != kept->route && e->route != kept->incoming) free_route(e->route);
                if (e->incoming != kept->route && e->incoming != kept->incoming) free_route(e->incoming);
                e->route = e->incoming = NULL;
                e->orders = NULL;
                unlink_cell(&w->pending,slot);
            }
        }
        if (result != RW_OK) return result;
        --depth;
    }
    return RW_OK;
}

static void release_unused(const rw_world_entry *discard, const rw_world_entry *keep) {
    if (discard->route != keep->route && discard->route != keep->incoming) free_route(discard->route);
    if (discard->incoming != keep->route && discard->incoming != keep->incoming) free_route(discard->incoming);
    if (discard->turret_targets != keep->turret_targets) free(discard->turret_targets);
    if (discard->turrets != keep->turrets) free(discard->turrets);
    if (discard->turret_runtime != keep->turret_runtime) free(discard->turret_runtime);
    if (discard->orders != keep->orders) free(discard->orders);
}

static void finish_entry_changes(rw_world *w, int32_t result) {
    finish_attachment_changes(w,result);
    /* 帧外受击和强制死亡也能创建弹体，失败时共用同一条释放路径。 */
    if (result!=RW_OK) {
        if (w->pending.shots.items!=w->current.shots.items) free(w->pending.shots.items);
        w->pending.shots=w->current.shots;
        if (w->pending.hits.items!=w->current.hits.items) free(w->pending.hits.items);
        w->pending.hits=w->current.hits;
    }
    /* 一个事务可能解绑外层父和杀死多级子：按整个写集回收，失败只释放新资源。 */
    for (uint32_t i = 0; i < w->used; ++i) {
        rw_world_entry *old = &w->current.entries[i], *next = &w->pending.entries[i];
        if (result == RW_OK) release_unused(old,next);
        else release_unused(next,old);
    }
}

static int32_t finish_lifecycle(rw_world *w, uint64_t last_group, int32_t result) {
    finish_entry_changes(w,result);
    if (result != RW_OK) { discard_event_changes(w); return result; }
    w->last_group = last_group;
    commit_step(w,w->config.time_ms,w->config.tick);
    compact_active_order(w);
    return RW_OK;
}

static int32_t unload_position(const rw_world *w, const rw_world_entry *parent, int32_t type,
                               float angle, float side, uint32_t force, rw_vec2 *point, uint32_t *found) {
    const rw_motion *p=&parent->unit.motion;
    const rw_unload_rules *r=&parent->unload;
    float cosine=rw_cos_deg(angle), sine=rw_sin_deg(angle);
    point->x=p->x+cosine*r->offset_y-sine*r->offset_x;
    point->y=p->y+sine*r->offset_y+cosine*r->offset_x;
    point->x+=rw_cos_deg(p->heading+90.0f)*side;
    point->y+=rw_sin_deg(p->heading+90.0f)*side;
    *found=1;
    if (force || parent->footprint.kind==RW_FOOTPRINT_BUILDING) return RW_OK;
    /* 逐次累加以保留每一步的 binary32 舍入。界外格无需读取代价层。 */
    const rw_vec2 shifts[]={{10,0},{-20,0},{-10,10},{0,-20}};
    for (size_t i=0;; ++i) {
        rw_grid_point tile=rw_terrain_grid(&w->config,*point,0);
        if (tile.x>=0 && tile.x<w->config.map_width && tile.y>=0 && tile.y<w->config.map_height) {
            rw_tile_info info;
            int32_t result=rw_world_tile_info(w,type,tile.x,tile.y,&info);
            if (result!=RW_OK) return result;
            if (!info.blocked) return RW_OK;
        }
        if (i==sizeof(shifts)/sizeof(*shifts)) break;
        point->x+=shifts[i].x;
        point->y+=shifts[i].y;
    }
    *found=0;
    return RW_OK;
}

static int32_t unload_orders_pending(rw_world *w, rw_world_entry *child, const rw_unload_rules *rules,
                                     float direction, uint64_t *last_group) {
    if (!(child->unit.flags & RW_UNIT_ORDERABLE)) return RW_OK;
    if (rules->keep_orders) {
        clear_waypoints(child);
        return RW_OK;
    }
    int32_t result=clear_moves_pending(w,child,last_group);
    if (result!=RW_OK) return result;
    child->formation.group_id=0;
    if (rules->move_distance==0) return RW_OK;
    rw_move_order order={{child->unit.motion.x+rw_cos_deg(direction)*rules->move_distance,
                          child->unit.motion.y+rw_sin_deg(direction)*rules->move_distance},0};
    if (!valid_move_order(&order)) return RW_INVALID;
    /* 原队列仍由已提交状态持有，直到离舱事件和换队也成功。 */
    child->orders=malloc(RW_MOVE_QUEUE_CAPACITY*sizeof(*child->orders));
    if (!child->orders) return RW_ALLOCATION;
    enable_order_driver(child);
    append_order(child,(rw_order){.move=order},(rw_order_group){0});
    return RW_OK;
}

static int32_t unload_pending(rw_world *w, uint32_t parent_slot, uint32_t child_slot, rw_vec2 point,
                              float angle, float side, uint64_t *last_group) {
    rw_world_entry *parent=&w->pending.entries[parent_slot], *child=&w->pending.entries[child_slot];
    const rw_unload_rules *rules=&parent->unload;
    int in_place=0;
    set_transport_parent(child,0);
    if (child->attachment.parent_id==parent->unit.id) {
        in_place=(attachment_options(parent,(uint32_t)child->attachment.slot) & SLOT_UNLOAD_POSITION)!=0;
        /* 同一乘员可能重复入舱。解绑会再移出一次并在解绑事件前发出相应的离舱事件。 */
        int32_t result=detach_pending(w,child_slot);
        if (result!=RW_OK) return result;
    }
    if (!in_place) {
        rw_motion *m=&child->unit.motion;
        m->x=point.x;
        m->y=point.y;
        m->heading=angle;
        m->vx=m->vy=m->push_y=0;
        m->push_x=.1f;
        child->height=(rules->keep_height ? child->height:parent->height)+rules->height_offset;
        if (!rw_valid_motion(m) || !rw_finite_game_value(child->height)) return RW_INVALID;
    }
    child->exclusion=(rw_unload_state){parent->unit.id,in_place ? 85.0f:45.0f};
    child->clear_exclusion=0;
    int32_t result=unload_orders_pending(w,child,rules,angle+side,last_group);
    if (result!=RW_OK) return result;
    return cargo_transfer_pending(w,parent_slot,child_slot,0);
}

static int32_t unload_cargo(rw_world *w, uint32_t parent_id, uint32_t child_id, uint32_t force,
                            uint32_t negative_side, int last, uint32_t *unloaded) {
    if (!w || w->callback_depth || !unloaded || force>1 || negative_side>1) return RW_INVALID;
    int32_t parent_slot=find_slot(w,parent_id);
    if (parent_slot<0) return RW_NOT_FOUND;
    const rw_world_entry *parent=&w->current.entries[parent_slot];
    if (last) {
        if (!parent->cargo_count) { *unloaded=0; return RW_OK; }
        child_id=parent->cargo[parent->cargo_count-1];
        negative_side=parent->cargo_count%2==0;
    }
    int32_t child_slot=find_slot(w,child_id);
    if (child_slot<0) return RW_NOT_FOUND;
    if (rw_check_float_environment()!=RW_OK) return RW_FLOAT_ENV;
    uint32_t index=last ? parent->cargo_count-1:cargo_index(parent,child_id);
    float angle=parent->unit.motion.heading+parent->unload.angle;
    float side=negative_side ? -7.0f:7.0f;
    rw_vec2 point;
    uint32_t found;
    int32_t result=unload_position(w,parent,w->current.entries[child_slot].terrain.movement_type,
                                   angle,side,force,&point,&found);
    if (result!=RW_OK) return result;
    if (!found && index+1==parent->cargo_count) { *unloaded=0; return RW_OK; }
    begin_step(w);
    uint64_t last_group=w->last_group;
    result=take_cargo_pending(w,(uint32_t)parent_slot,index);
    if (result==RW_OK && found) {
        result=unload_pending(w,(uint32_t)parent_slot,(uint32_t)child_slot,point,angle,side,&last_group);
    } else if (result==RW_OK) {
        rw_world_entry *next=&w->pending.entries[parent_slot];
        /* 受阻的非尾成员已取得独立副本，缺少成员时才需要扩容。 */
        if (index==parent->cargo_count) result=append_cargo_copy(next,child_id);
        else next->cargo[next->cargo_count++]=child_id;
    }
    result=finish_lifecycle(w,last_group,result);
    if (result==RW_OK) *unloaded=found;
    return result;
}

int32_t rw_world_unload_cargo(rw_world *w, uint32_t parent_id, uint32_t child_id,
                              uint32_t force, uint32_t negative_side, uint32_t *unloaded) {
    return unload_cargo(w,parent_id,child_id,force,negative_side,0,unloaded);
}

int32_t rw_world_unload_last_cargo(rw_world *w, uint32_t parent_id, uint32_t force, uint32_t *unloaded) {
    return unload_cargo(w,parent_id,0,force,0,1,unloaded);
}

static int32_t remove_active_object(rw_world *w, uint32_t slot) {
    begin_step(w);
    uint64_t last_group = w->last_group;
    int32_t result = lifecycle_pending(w,slot,&last_group,REMOVE_ACTIVE_OBJECT);
    return finish_lifecycle(w,last_group,result);
}

int32_t rw_world_detach(rw_world *w, uint32_t id) {
    if (!w || w->callback_depth) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0) return RW_NOT_FOUND;
    begin_step(w);
    int32_t result = detach_pending(w,(uint32_t)slot);
    return finish_lifecycle(w,w->last_group,result);
}

static int32_t lifecycle_slot(const rw_world *w, uint32_t id) {
    if (!w) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].lifecycle_enabled) return RW_NOT_FOUND;
    return slot;
}

int32_t rw_world_kill(rw_world *w, uint32_t id) {
    if (w && w->callback_depth) return RW_INVALID;
    int32_t slot = lifecycle_slot(w,id);
    if (slot < 0) return slot;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    begin_step(w);
    uint64_t last_group = w->last_group;
    int32_t result = lifecycle_pending(w,(uint32_t)slot,&last_group,KILL_OBJECT);
    result = finish_lifecycle(w,last_group,result);
    /* 现有重编队不读取地图；全部可能失败的工作结束后再执行无分配的地图通知。 */
    if (result == RW_OK && (w->current.entries[slot].death_policy & RW_DEATH_BUILDING))
        notify_building_change(w,&w->current.entries[slot]);
    return result;
}

static uint32_t health_death_requested(uint32_t policy, rw_health_state *health) {
    /* 原版类型分支先于 dead 检查；显式强制死亡和基础数值接口不经过这里。 */
    if (policy & RW_DEATH_IGNORE_HEALTH) {
        if (health->health<=-1.0f) health->health=-1.0f;
        return 0;
    }
    return !health->dead && health->health<=0;
}

int32_t rw_world_check_death(rw_world *w, uint32_t id) {
    if (w && w->callback_depth) return RW_INVALID;
    int32_t slot = lifecycle_slot(w,id);
    if (slot < 0) return slot;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    rw_world_entry *e=&w->current.entries[slot];
    return health_death_requested(e->death_policy,&e->health) ? rw_world_kill(w,id):RW_OK;
}

static int32_t damage_pending(rw_world *w, uint32_t slot, float amount, const rw_damage_factors *factors,
                              uint32_t attacker_id, rw_damage_result *damage, uint64_t *last_group) {
    rw_world_entry *target=&w->pending.entries[slot];
    int32_t time=w->frame ? w->frame->time_ms : w->config.time_ms;
    int32_t result=rw_health_damage(&target->health,amount,factors,attacker_id,time,damage);
    if (result!=RW_OK) return result;
    damage->death_requested=health_death_requested(target->death_policy,&target->health);
    if (!damage->death_requested) return RW_OK;
    result=lifecycle_pending(w,slot,last_group,KILL_OBJECT);
    if (result==RW_OK && w->frame && (target->death_policy&RW_DEATH_BUILDING))
        result=notify_frame_building_change(w,target);
    return result;
}

int32_t rw_world_damage(rw_world *w, uint32_t id, float amount, const rw_damage_factors *factors,
                        uint32_t attacker_id, rw_damage_result *result) {
    if (!w || w->callback_depth || !result || (factors && rw_ranges_overlap(factors,sizeof(*factors),result,sizeof(*result)))) return RW_INVALID;
    int32_t slot = lifecycle_slot(w,id);
    if (slot < 0) return slot;
    if (attacker_id && find_slot(w,attacker_id) < 0) return RW_NOT_FOUND;
    rw_damage_result damage;
    begin_step(w);
    uint64_t last_group = w->last_group;
    int32_t status=damage_pending(w,(uint32_t)slot,amount,factors,attacker_id,&damage,&last_group);
    status = finish_lifecycle(w,last_group,status);
    if (status != RW_OK) return status;
    if (damage.death_requested && (w->current.entries[slot].death_policy & RW_DEATH_BUILDING))
        notify_building_change(w,&w->current.entries[slot]);
    *result = damage;
    return RW_OK;
}

int32_t rw_world_remove_object(rw_world *w, uint32_t id) {
    if (w && w->callback_depth) return RW_INVALID;
    int32_t slot = lifecycle_slot(w,id);
    if (slot < 0) return slot;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    begin_step(w);
    uint64_t last_group = w->last_group;
    int32_t status = lifecycle_pending(w,(uint32_t)slot,&last_group,REMOVE_OBJECT);
    return finish_lifecycle(w,last_group,status);
}

int32_t rw_world_remove_wreck(rw_world *w, uint32_t id) {
    if (w && w->callback_depth) return RW_INVALID;
    int32_t slot = lifecycle_slot(w,id);
    if (slot < 0) return slot;
    if (!w->current.entries[slot].health.dead) return RW_INVALID;
    return rw_world_remove_object(w,id);
}

int32_t rw_world_clear_moves(rw_world *w, uint32_t id) {
    if (!w || w->callback_depth) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].listed) return RW_NOT_FOUND;
    if (!(w->current.entries[slot].unit.flags & RW_UNIT_ORDERABLE)) return RW_INVALID;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    begin_step(w);
    uint64_t last_group = w->last_group;
    int32_t result = clear_moves_pending(w,&w->pending.entries[slot],&last_group);
    if (result != RW_OK) return result;
    w->last_group = last_group;
    commit_step(w,w->config.time_ms,w->config.tick);
    return RW_OK;
}

int32_t rw_world_command_move(rw_world *w, const uint32_t *ids, uint32_t count,
                               const rw_move_order *order, uint32_t flags) {
    const uint32_t allowed = RW_COMMAND_APPEND|RW_COMMAND_MERGE_TAIL|RW_COMMAND_LOOSE;
    if (!w || w->callback_depth || !ids || !count || count > w->count || !valid_move_order(order) || (flags & ~allowed))
        return RW_INVALID;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    memset(w->queue,0,w->used*sizeof(*w->queue));
    for (uint32_t i=0; i<count; ++i) {
        int32_t slot = find_slot(w,ids[i]);
        if (slot < 0 || !w->current.entries[slot].listed) return RW_NOT_FOUND;
        if (w->queue[slot] || !(w->current.entries[slot].unit.flags & RW_UNIT_ORDERABLE)) return RW_INVALID;
        w->queue[slot] = 1;
    }
    uint64_t group = w->last_group+1u, last_group = group;
    if (!group) return RW_CAPACITY;
    begin_step(w);
    int32_t result = RW_OK;
    /* 两个状态银行共享只读队列；本次写集先复制，才能在重编队分配失败时整体回滚。 */
    for (uint32_t i=0; i<count; ++i) {
        rw_world_entry *e = &w->pending.entries[find_slot(w,ids[i])];
        if (e->unit.flags & RW_UNIT_DEAD) continue;
        result=copy_orders(e);
        if (result!=RW_OK) break;
    }
    /* 原版逐遍读取当时的领队标记，不能在开始时把名单固定分成两组。 */
    for (uint32_t pass=0; pass<2 && result==RW_OK; ++pass) {
        for (uint32_t i=0; i<count; ++i) {
            rw_world_entry *e = &w->pending.entries[find_slot(w,ids[i])];
            if ((e->unit.flags & RW_UNIT_DEAD) || e->unit.leader_priority != pass) continue;
            if (!(flags & RW_COMMAND_APPEND)) {
                result = clear_moves_pending(w,e,&last_group);
                if (result != RW_OK) break;
            } else if ((flags & RW_COMMAND_MERGE_TAIL) && e->order_count) {
                const rw_order *tail=&e->orders[(e->order_head+e->order_count-1)%RW_MOVE_QUEUE_CAPACITY];
                if (is_move_order(tail) && rw_abs(order->target.x-tail->move.target.x)<=3 &&
                    rw_abs(order->target.y-tail->move.target.y)<=3) {
                    if (e->order_count == 1) finish_order(e);
                    else --e->order_count;
                }
            }
        }
    }
    uint32_t loose = (flags & RW_COMMAND_LOOSE) != 0;
    if (result == RW_OK) {
        for (uint32_t i=0; i<count; ++i) {
            rw_world_entry *e = &w->pending.entries[find_slot(w,ids[i])];
            if (e->unit.flags & RW_UNIT_DEAD) continue;
            enable_order_driver(e);
            /* 原版满队写入不可执行的备用槽，有效的 29 项保持不变。 */
            if (e->order_count < RW_MOVE_QUEUE_CAPACITY)
                append_order(e,(rw_order){.move=*order},(rw_order_group){group,loose});
        }
        result = form_group(w,group,loose,&last_group);
    }
    for (uint32_t i=0; i<count; ++i) {
        int32_t slot = find_slot(w,ids[i]);
        rw_order *old = w->current.entries[slot].orders, *next = w->pending.entries[slot].orders;
        if (old != next) free(result == RW_OK ? old : next);
    }
    if (result == RW_OK) {
        w->last_group = last_group;
        commit_step(w,w->config.time_ms,w->config.tick);
    }
    return result;
}

static rw_unit_path_state path_view(const rw_world_entry *e) {
    rw_unit_path_state state = {.target=e->path_target,.pending=e->incoming != NULL,
                               .single_node_count=e->single_node_count};
    if (e->route) {
        state.count = e->route->count-e->route_index;
        state.truncated = !e->route_cleared && e->route->truncated;
    }
    return state;
}

int32_t rw_world_get_unit_path(const rw_world *w, uint32_t id, rw_unit_path_state *state,
                               rw_vec2 *points, uint32_t capacity) {
    size_t bytes = (size_t)capacity * sizeof(*points);
    if (!w || !state || (capacity && (!points || bytes / sizeof(*points) != capacity ||
        rw_ranges_overlap(points,bytes,state,sizeof(*state))))) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0 || !w->current.entries[slot].listed) return RW_NOT_FOUND;
    const rw_world_entry *e = &w->current.entries[slot];
    const rw_unit_route *route = e->route;
    *state = path_view(e);
    if (route) {
        if (capacity < state->count) return RW_CAPACITY;
        if (state->count) memcpy(points,route->points+e->route_index,(size_t)state->count*sizeof(*points));
    }
    return RW_OK;
}

static void object_view(const rw_world_entry *e, rw_object_state *state) {
    memset(state,0,sizeof(*state));
    state->unit = e->unit;
    state->collision = e->collision;
    state->health = e->health;
    state->lifecycle = (rw_lifecycle_state){e->death_ms,e->listed,e->present,e->removed,e->team_registered};
    state->formation = e->formation;
    state->move = move_view(e);
    state->path = path_view(e);
}

int32_t rw_world_get_object(const rw_world *w, uint32_t id, rw_object_state *state) {
    if (!w || !state) return RW_INVALID;
    int32_t slot = find_slot(w,id);
    if (slot < 0) return RW_NOT_FOUND;
    const rw_world_entry *e = &w->current.entries[slot];
    object_view(e,state);
    return RW_OK;
}

int32_t rw_world_set_terrain_state(rw_world *w, uint32_t id, const rw_terrain_state *state) {
    if (!w || w->callback_depth || !state || !valid_movement_type(state->movement_type) ||
        !rw_finite_game_value(state->ignore_time) || !rw_finite_game_value(state->blocked_time) ||
        state->clear_steps < 0 || state->clear_steps > 3 ||
        (state->clear_steps == 3 && state->blocked_time != 0.0f)) return RW_INVALID;
    int32_t slot = find_slot(w, id);
    if (slot < 0 || !w->current.entries[slot].listed) return RW_NOT_FOUND;
    w->current.entries[slot].terrain = *state;
    return RW_OK;
}

int32_t rw_world_get_terrain_state(const rw_world *w, uint32_t id, rw_terrain_state *state) {
    if (!w || !state) return RW_INVALID;
    int32_t slot = find_slot(w, id);
    if (slot < 0 || !w->current.entries[slot].listed) return RW_NOT_FOUND;
    *state = w->current.entries[slot].terrain;
    return RW_OK;
}

int32_t rw_world_id_at(const rw_world *world, uint32_t ordinal, uint32_t *id) {
    if (!world || !id) return RW_INVALID;
    if (ordinal >= rw_world_count(world)) return RW_NOT_FOUND;
    *id = world->current.entries[world->order[ordinal]].unit.id;
    return RW_OK;
}

int32_t rw_world_clock(const rw_world *world, int32_t *time_ms, int32_t *tick) {
    if (!world || !time_ms || !tick || rw_ranges_overlap(time_ms, sizeof(*time_ms), tick, sizeof(*tick)))
        return RW_INVALID;
    *time_ms = world->config.time_ms; *tick = world->config.tick;
    return RW_OK;
}

static void begin_step(rw_world *w) {
    memcpy(w->pending.accounts,w->current.accounts,w->account_count*sizeof(*w->current.accounts));
    memcpy(w->pending.build_resources,w->current.build_resources,w->account_count*sizeof(*w->current.build_resources));
    memcpy(w->pending.entries, w->current.entries, w->used * sizeof(*w->current.entries));
    memcpy(w->pending.heads, w->current.heads, sizeof(w->current.heads));
    memcpy(w->pending.tails, w->current.tails, sizeof(w->current.tails));
    w->pending.object_head = w->current.object_head;
    w->pending.object_tail = w->current.object_tail;
    w->pending.object_count = w->current.object_count;
    w->pending.events = w->current.events;
    w->pending.event_count = w->current.event_count;
    w->pending.event_capacity = w->current.event_capacity;
    w->pending.last_created = w->current.last_created;
    w->pending.last_unit_id = w->current.last_unit_id;
    w->pending.shots = w->current.shots;
    w->pending.hits = w->current.hits;
}

static void commit_step(rw_world *w, int32_t time_ms, int32_t tick) {
    if (w->pending.events != w->current.events) free(w->current.events);
    if (w->pending.shots.items != w->current.shots.items) free(w->current.shots.items);
    if (w->pending.hits.items != w->current.hits.items) free(w->current.hits.items);
    rw_world_bank temporary = w->current;
    w->current = w->pending; w->pending = temporary;
    w->config.time_ms = time_ms; w->config.tick = tick;
}

/* 正向矩形查询。每个对象至多属于一个桶，队列容量覆盖全部保留槽。 */
static uint32_t nearby_slots(rw_world *w, float center_x, float center_y, float radius) {
    rw_world_bank *bank = &w->pending;
    uint32_t count=0;
    float left = center_x - radius, right = center_x + radius;
    float top = center_y - radius, bottom = center_y + radius;
    int32_t x0 = grid_axis(left - 50.0f, w->grid_x_scale);
    int32_t x1 = grid_axis(right + 50.0f, w->grid_x_scale);
    int32_t y0 = grid_axis(top - 50.0f, w->grid_y_scale);
    int32_t y1 = grid_axis(bottom + 50.0f, w->grid_y_scale);
    for (int32_t x = x0; x <= x1; ++x) for (int32_t y = y0; y <= y1; ++y) {
        uint32_t cell = (uint32_t)x * RW_GRID_SIDE + (uint32_t)y;
        for (int32_t candidate = bank->heads[cell]; candidate >= 0; candidate = bank->entries[candidate].next) {
            const rw_unit_state *u=&bank->entries[candidate].unit;
            if (left-u->radius<=u->motion.x && u->motion.x<=right+u->radius &&
                top-u->radius<=u->motion.y && u->motion.y<=bottom+u->radius)
                w->queue[count++]=(uint32_t)candidate;
        }
    }
    return count;
}

static int32_t collect_candidates(rw_world *w, uint32_t slot, float radius) {
    rw_world_entry *e=&w->pending.entries[slot];
    rw_body a=body_view(e);
    uint32_t count=nearby_slots(w,a.x,a.y,radius);
    for (uint32_t i=0;i<count;++i) {
        if (w->queue[i]==slot) continue;
        rw_world_entry *other=&w->pending.entries[w->queue[i]];
        rw_body b=body_view(other);
        int32_t result=rw_collision_collect(&e->collision.neighbors,&a,&b,
            b.orderable ? &other->collision.neighbors : NULL);
        if (result<0) return result;
    }
    return RW_OK;
}

static void store_contact(rw_world_entry *entry, const rw_body *body) {
    entry->unit.motion.push_x = body->push_x;
    entry->unit.motion.push_y = body->push_y;
    entry->unit.last_contact = body->last_contact;
    entry->unit.last_contact_tick = body->last_contact_tick;
}

static int32_t collide_pending(rw_world *w, float delta, int32_t time_ms, int32_t tick) {
    rw_world_bank *bank = &w->pending;
    for (uint32_t i = 0; i < w->count; ++i)
        if (bank->entries[w->order[i]].listed) update_cell(w, bank, w->order[i]);
    for (uint32_t i = 0; i < w->count; ++i) {
        rw_world_entry *e = &bank->entries[w->order[i]];
        if (!e->listed) continue;
        uint32_t flags = e->unit.flags;
        e->collision.layer = (flags & RW_UNIT_AIRBORNE) ? 3 : (flags & RW_UNIT_SUBMERGED) ? 2 : 1;
        if (!(flags & RW_UNIT_COLLIDABLE) || (flags & RW_UNIT_TRANSPORTED)) e->collision.layer = -1;
    }
    uint32_t ordinal=0;
    for (uint32_t i = 0; i < w->count; ++i) {
        uint32_t slot = w->order[i];
        rw_world_entry *e = &bank->entries[slot];
        if (!e->listed) continue;
        uint32_t active_index=ordinal++;
        rw_unit_state *u = &e->unit;
        if (!(u->flags & RW_UNIT_ORDERABLE) || (!u->motion.moved && !u->collision_dirty) ||
            !(u->flags & RW_UNIT_CAN_MOVE) || u->next_query_ms > time_ms) continue;
        u->collision_dirty = 0; u->motion.moved = 1;
        float radius;
        int32_t delay;
        if (u->flags & RW_UNIT_MOVING) {
            radius = u->radius + 7.0f;
            delay = e->collision.neighbors.count > 9 ? 200 : 50;
        } else { radius = u->radius + 5.0f; delay = 250; }
        u->next_query_ms = add_java_int(time_ms, delay + (int32_t)(active_index % 50u));
        e->collision.neighbors.count = 0;
        int32_t result = collect_candidates(w, slot, radius);
        if (result < 0) return result;
        if (e->collision.neighbors.count > 9 && u->spawned_ms > add_java_int(time_ms, -400)) {
            u->next_query_ms = add_java_int(time_ms, 5 + (int32_t)(active_index % 5u));
            u->collision_dirty = 1;
        }
    }
    for (uint32_t i = 0; i < w->count; ++i) {
        rw_world_entry *e = &bank->entries[w->order[i]];
        if (!e->listed) continue;
        rw_unit_state *u = &e->unit;
        if (!(u->flags & RW_UNIT_ORDERABLE) || !u->motion.moved ||
            !(u->flags & RW_UNIT_CAN_MOVE) || !e->collision.neighbors.count) continue;
        u->collision_dirty = 1;
        for (uint32_t j = 0; j < e->collision.neighbors.count; ++j) {
            int32_t candidate = find_slot(w, e->collision.neighbors.ids[j]);
            if (candidate < 0) return RW_INVALID;
            rw_world_entry *other = &bank->entries[candidate];
            rw_body a = body_view(e), b = body_view(other);
            int32_t result = rw_collision_pair(&a, &b, delta, tick);
            if (result < 0) return result;
            store_contact(e, &a); store_contact(other, &b);
            if (result && e->formation.group_id && e->formation.group_id == other->formation.group_id) {
                if (!e->order_count && other->order_count) finish_order(other);
                if (!other->order_count && e->order_count) finish_order(e);
            }
        }
    }
    return RW_OK;
}

static float target_search_range(const rw_target_profile *profile) {
    switch (profile->attack_mode) {
        case RW_ATTACK_OUT_OF_RANGE: return profile->attack_range + 250.0f;
        case RW_ATTACK_GUARD_AREA: return profile->attack_range + 150.0f;
        case RW_ATTACK_AGGRESSIVE: return profile->attack_range + 180.0f;
        default: return profile->attack_range;
    }
}

static int attack_classes_match(const rw_target_profile *attacker, const rw_target_profile *target) {
    return !(attacker->attack_classes | target->target_classes) ||
        (attacker->attack_classes & target->target_classes);
}

static int hostile_team(const rw_world_entry *source, int32_t team) {
    const rw_target_profile *profile=&source->target_profile;
    if (team==-1 || source->unit.team==-1 || team==source->unit.team) return 0;
    return !(profile->flags&RW_TARGET_TEAM_MASK) ||
        ((uint32_t)team<32 && (profile->hostile_teams&(UINT32_C(1)<<team)));
}

static int target_is_eligible(const rw_world_entry *attacker, const rw_world_entry *target) {
    const rw_target_profile *profile = &attacker->target_profile;
    int32_t team=target->unit.team;
    if (team==attacker->unit.team || (target->unit.flags & (RW_UNIT_DEAD | RW_UNIT_TRANSPORTED)) ||
        (target->target_profile.flags & RW_TARGET_UNTARGETABLE)) return 0;
    /* 旧宿主只提供 AUTO_TARGET 和缓存引用，未声明武器或类别。 */
    if (!(profile->flags & RW_TARGET_ATTACK_ENABLED))
        return !profile->flags && !profile->attack_classes && !profile->target_classes &&
            !profile->hostile_teams && !profile->attack_range && !profile->attack_mode;
    if (!hostile_team(attacker,team) || profile->attack_mode==RW_ATTACK_HOLD_FIRE ||
        profile->attack_mode==RW_ATTACK_RETURN_FIRE) return 0;
    return attack_classes_match(profile,&target->target_profile);
}

static void prepare_search_index(rw_world *world) {
    /* 首次搜索前只补入尚未入桶的新单位。已有桶在帧末碰撞前统一刷新。 */
    if (world->frame->search_index_ready) return;
    for (uint32_t i=0; i<world->count; ++i) {
        uint32_t slot=world->order[i];
        rw_world_entry *entry=&world->pending.entries[slot];
        if (entry->listed && entry->collision.cell_x<0) update_cell(world,&world->pending,slot);
    }
    world->frame->search_index_ready=1;
}

static void search_target(rw_world *world, rw_world_entry *attacker, float radius) {
    rw_world_bank *bank=&world->pending;
    prepare_search_index(world);
    const rw_motion *origin=&attacker->unit.motion;
    float left=origin->x-radius, right=origin->x+radius, top=origin->y-radius, bottom=origin->y+radius;
    int32_t x0=grid_axis(left,world->grid_x_scale), x1=grid_axis(right,world->grid_x_scale);
    int32_t y0=grid_axis(top,world->grid_y_scale), y1=grid_axis(bottom,world->grid_y_scale);
    float range=attacker->target_profile.attack_range;
    float limit=radius*radius+1.0f, best_distance=limit;
    const rw_world_entry *best=NULL;
    int best_priority=0;
    for (int32_t x=x0; x<=x1; ++x) for (int32_t y=y0; y<=y1; ++y) {
        uint32_t cell=(uint32_t)x*RW_GRID_SIDE+(uint32_t)y;
        for (int32_t slot=bank->heads[cell]; slot>=0; slot=bank->entries[slot].next) {
            const rw_world_entry *target=&bank->entries[slot];
            const rw_motion *pos=&target->unit.motion;
            if (pos->x<left || pos->x>right || pos->y<top || pos->y>bottom ||
                !target_is_eligible(attacker,target)) continue;
            float distance=rw_distance_sq(origin->x,origin->y,pos->x,pos->y);
            if (distance>=limit) continue;
            /* 合并原版两轮搜索。可反击且在武器射程内者优先，等距按队号、桶和入桶顺序。 */
            int priority=distance<range*range && (target->unit.flags & RW_UNIT_ORDERABLE) &&
                (target->target_profile.flags & RW_TARGET_ATTACK_ENABLED) &&
                attack_classes_match(&target->target_profile,&attacker->target_profile);
            if (priority<best_priority) continue;
            if (priority==best_priority && (distance>best_distance ||
                (distance==best_distance && best && target->unit.team>=best->unit.team))) continue;
            best=target;
            best_priority=priority;
            best_distance=distance;
        }
    }
    if (best) attacker->targets.attack_target_id=best->unit.id;
}

static int32_t step_idle_turrets(rw_world_entry *entry, float delta) {
    uint32_t count=entry->turret_state_count, old=entry->turret_offset;
    uint32_t next=count-old;
    memcpy(entry->turrets+next,entry->turrets+old,count*sizeof(*entry->turrets));
    memcpy(entry->turret_runtime+next,entry->turret_runtime+old,count*sizeof(*entry->turret_runtime));
    if (entry->weapons) memcpy(entry->weapons+next,entry->weapons+old,count*sizeof(*entry->weapons));
    entry->turret_offset=next;
    for (uint32_t i=0; i<count; ++i) {
        rw_turret_runtime *r=&entry->turret_runtime[next+i];
        if (r->lock_timer!=0.0f) {
            r->lock_timer=rw_approach_zero(r->lock_timer,delta);
            continue;
        }
        rw_turret_motion *motion=&entry->turrets[next+i].motion;
        float idle=entry->unit.motion.heading+r->idle_offset;
        if (!(r->flags&RW_TURRET_RETURN_TO_IDLE) || motion->angle==idle) continue;
        /* 原版在半度内直接停转并延迟回正，不把角度吸附到目标值。 */
        if (rw_abs(rw_angle_delta(motion->angle,idle,360.0f))<0.5f) {
            motion->angular_velocity=0.0f;
            r->lock_timer=20.0f;
            continue;
        }
        float remaining;
        int32_t result=rw_turret_turn(motion,idle,delta,&remaining);
        if (result!=RW_OK) return result;
    }
    return RW_OK;
}

static rw_vec2 turret_origin(const rw_motion *unit, const rw_turret_state *state, const rw_turret_runtime *r) {
    rw_vec2 origin={unit->x,unit->y};
    if (state->mount_x!=0.0f || state->mount_y!=0.0f) {
        float cosine=rw_cos_deg(unit->heading), sine=rw_sin_deg(unit->heading);
        origin.x+=cosine*state->mount_x-sine*state->mount_y;
        origin.y+=sine*state->mount_x+cosine*state->mount_y;
    }
    if (r->reload_timer!=0.0f && r->recoil_distance!=0.0f) {
        /* 后坐位移使用递减前的装填计时，先缩回再返回挂点。 */
        float elapsed=r->reload_delay-r->reload_timer, offset=0.0f;
        if (elapsed<r->recoil_out) offset=elapsed/r->recoil_out*r->recoil_distance;
        else if (elapsed<r->recoil_out+r->recoil_return)
            offset=r->recoil_distance-(elapsed-r->recoil_out)/r->recoil_return*r->recoil_distance;
        if (offset!=0.0f) {
            origin.x+=rw_cos_deg(state->motion.angle)*offset;
            origin.y+=rw_sin_deg(state->motion.angle)*offset;
        }
    }
    return origin;
}

/* 散布逐次窄化坐标加法，再按 Java int 回绕。余数使用有符号值，区间上界不含。 */
static float shot_offset(const rw_world *w, const rw_world_entry *e, float range, uint32_t salt) {
    int32_t low=rw_java_int(-range), high=rw_java_int(range);
    if (low>=high) return (float)low;
    uint32_t tick=(uint32_t)w->frame->tick+1u, id=e->unit.id;
    int32_t value=java_signed((uint32_t)w->random_seed+id*1313u);
    const rw_motion *pos=&e->unit.motion;
    value=rw_java_int((float)value+pos->x*13.0f);
    value=rw_java_int((float)value+pos->y*13.0f);
    value=rw_java_int((float)value+pos->x*130.0f);
    value=rw_java_int((float)value+pos->y*130.0f);
    uint32_t raw=(uint32_t)value+(uint32_t)e->combat_stats.random_counter*(13131u+tick);
    raw+=salt*(133u*(uint32_t)high+id+1u+tick*1313u);
    raw+=tick*13u+(uint32_t)(java_signed(tick)%10);
    int32_t width=java_signed((uint32_t)high-(uint32_t)low);
    int32_t remainder=(int32_t)((int64_t)java_signed(raw)%width);
    return (float)(low+(remainder<0 ? -remainder : remainder));
}

static int32_t fire_weapon(rw_world *w, rw_world_entry *entry, uint32_t index) {
    uint32_t slot=entry->turret_offset+index;
    rw_weapon_state *weapon=&entry->weapons[slot];
    rw_turret_runtime *runtime=&entry->turret_runtime[slot];
    const rw_turret_state *state=&entry->turrets[slot];
    runtime->reload_timer=runtime->reload_delay+weapon->reload_extra;
    if (!rw_finite_game_value(runtime->reload_timer)) return RW_INVALID;
    uint32_t target_id=entry->turret_targets[index];
    rw_weapon_ammo ammo={.speed=weapon->projectile_speed,.lifetime=weapon->projectile_lifetime,.damage=weapon->damage};
    if (entry->ammo && (entry->ammo[index].flags&RW_AMMO_ENABLED)) {
        uint32_t mask=entry->ammo[index].target_classes;
        const rw_world_entry *target=&w->pending.entries[find_slot(w,target_id)];
        if (!mask || (mask&target->target_profile.target_classes)) ammo=entry->ammo[index];
    }
    float x=entry->unit.motion.x, y=entry->unit.motion.y;
    if (!(ammo.flags&RW_AMMO_FROM_CENTER)) {
        rw_vec2 origin=turret_origin(&entry->unit.motion,state,runtime);
        x=origin.x+rw_cos_deg(state->motion.angle)*weapon->barrel_length;
        y=origin.y+rw_sin_deg(state->motion.angle)*weapon->barrel_length;
    }
    if (!rw_finite_game_value(x) || !rw_finite_game_value(y)) return RW_INVALID;
    int offset=!(ammo.flags&RW_AMMO_NO_AIM_OFFSET);
    rw_projectile shot={
        .state={.source_id=entry->unit.id,.target_id=target_id,.turret_index=index,
            .x=x,.y=y,.aim_x=offset ? runtime->aim_x:0,.aim_y=offset ? runtime->aim_y:0,
            .speed=ammo.speed,.lifetime=ammo.lifetime,.damage=ammo.damage},.flight=ammo.flight};
    if (entry->weapon_area) shot.area.definition=entry->weapon_area[index];
    int32_t result=append_projectile(w,shot);
    if (result!=RW_OK) return result;
    /* 本发沿用瞄准时的偏移，下一发按主目标半径重取。 */
    int32_t primary=find_slot(w,entry->targets.attack_target_id);
    float range=w->pending.entries[primary].unit.radius*weapon->spread;
    runtime->aim_x=shot_offset(w,entry,range,index+1u);
    runtime->aim_y=shot_offset(w,entry,range,index+2u);
    weapon->flags^=RW_WEAPON_ALTERNATE;
    return valid_turret_runtime(runtime) ? RW_OK : RW_INVALID;
}

static int32_t track_turrets(rw_world *w, rw_world_entry *entry, float delta, int assign, int in_range) {
    rw_turret_runtime *runtime=entry->turret_runtime+entry->turret_offset;
    rw_turret_state *states=entry->turrets+entry->turret_offset;
    uint32_t primary=entry->targets.attack_target_id;
    const rw_motion *unit=&entry->unit.motion;
    for (uint32_t i=0; i<entry->turret_state_count; ++i) {
        rw_turret_runtime *r=&runtime[i];
        r->flags&=~(uint32_t)RW_TURRET_ALIGNED;
        uint32_t id=assign ? primary : entry->turret_targets[i];
        int32_t slot=find_slot(w,id);
        const rw_world_entry *target=slot<0 ? NULL : &w->pending.entries[slot];
        if (in_range && id && id!=primary) {
            float range=entry->target_profile.attack_range;
            if (!target || !target_is_eligible(entry,target) ||
                rw_distance_sq(unit->x,unit->y,target->unit.motion.x,target->unit.motion.y)>=range*range) id=0;
        }
        if (entry->turret_targets[i]!=id) {
            int32_t result=copy_turret_targets(w,entry);
            if (result!=RW_OK) return result;
            entry->turret_targets[i]=id;
        }
        if (!in_range || !id || !target || r->linked_turret!=-1) continue;
        rw_turret_state *state=&states[i];
        r->previous_angle=state->motion.angle;
        float remaining=179.0f;
        if (r->lock_timer>=0.0f) {
            if (r->lock_timer<70.0f) r->lock_timer=70.0f;
            rw_vec2 origin=turret_origin(unit,state,r);
            if (!isfinite(origin.x) || !isfinite(origin.y)) return RW_INVALID;
            float bearing=rw_bearing(origin.x,origin.y,target->unit.motion.x+r->aim_x,target->unit.motion.y+r->aim_y);
            int32_t result=rw_turret_turn(&state->motion,bearing,delta,&remaining);
            if (result!=RW_OK) return result;
        }
        if (rw_abs(remaining)<r->aim_tolerance) r->flags|=RW_TURRET_ALIGNED;
    }
    /* 关联槽在所有主槽完成瞄准后才读取其朝向。任一槽就绪都会阻止全单位预热消退。 */
    int hold=0;
    rw_weapon_state *weapons=entry->weapons ? entry->weapons+entry->turret_offset : NULL;
    for (uint32_t i=0; i<entry->turret_state_count; ++i) {
        int32_t parent=runtime[i].linked_turret;
        uint32_t aim=parent==-1 ? i : (uint32_t)parent;
        if (!entry->turret_targets[i] || !(runtime[aim].flags&RW_TURRET_ALIGNED)) continue;
        if (parent!=-1) states[i].motion.angle=states[parent].motion.angle;
        if (!weapons) continue;
        rw_weapon_state *weapon=&weapons[i];
        int ready=runtime[i].reload_timer==0.0f;
        hold|=ready;
        int continuous=(weapon->flags&RW_WEAPON_CONTINUOUS_WARMUP)!=0;
        int enabled=ready && (weapon->flags&RW_WEAPON_ENABLED);
        if (!continuous && !enabled) continue;
        if (weapon->warmup<weapon->warmup_delay) {
            weapon->warmup+=delta;
            if (!rw_finite_game_value(weapon->warmup)) return RW_INVALID;
            if (!continuous) continue;
        } else weapon->warmup=continuous ? weapon->warmup_delay : 0.0f;
        if (!enabled) continue;
        int32_t result=fire_weapon(w,entry,i);
        if (result!=RW_OK) return result;
    }
    if (weapons && !hold) for (uint32_t i=0; i<entry->turret_state_count; ++i)
        if (weapons[i].warmup!=0.0f)
            weapons[i].warmup=rw_approach_zero(weapons[i].warmup,weapons[i].warmup_decay*delta);
    return RW_OK;
}

static int32_t step_targets(rw_world *world, rw_world_entry *entry, float delta) {
    const rw_target_profile *profile=&entry->target_profile;
    const rw_motion *pos=&entry->unit.motion;
    float radius=target_search_range(profile);
    int inherited=0, out_of_range=0;
    uint32_t target_id=entry->targets.attack_target_id;
    if (target_id) {
        int32_t parent_slot=find_slot(world,entry->attachment.parent_id);
        const rw_world_entry *parent=parent_slot<0 ? NULL : &world->pending.entries[parent_slot];
        /* 继承父单位相同目标时，跳过失效清理与超距重选。 */
        inherited=parent && parent->attachment_targets && entry->attachment.slot>=0 &&
            (uint32_t)entry->attachment.slot<parent->attachment.slot_count &&
            (parent->attachment_targets[entry->attachment.slot]&RW_ATTACHMENT_INHERIT_TARGET_IF_EMPTY) &&
            parent->targets.attack_target_id==target_id;
        int32_t slot=find_slot(world,target_id);
        const rw_world_entry *target=slot<0 ? NULL : &world->pending.entries[slot];
        if (!inherited) {
            if (!target || !target_is_eligible(entry,target)) entry->targets.attack_target_id=0;
            else {
                float distance=rw_distance_sq(pos->x,pos->y,target->unit.motion.x,target->unit.motion.y);
                if ((profile->flags & RW_TARGET_RANGE_LIMITED) && distance>=radius*radius)
                    entry->targets.attack_target_id=0;
                out_of_range=distance>=profile->attack_range*profile->attack_range;
            }
        }
    }
    entry->target_timer=rw_approach_zero(entry->target_timer,delta);
    entry->attack_timer=rw_approach_zero(entry->attack_timer,delta);
    if (!(profile->flags & RW_TARGET_ATTACK_ENABLED))
        return entry->weapons ? track_turrets(world,entry,delta,0,0) : RW_OK;
    float interval=20.0f+fmodf(pos->x,5.0f)+fmodf(pos->y,5.0f);
    if ((!entry->targets.attack_target_id || out_of_range) && entry->target_timer==0.0f &&
        (profile->flags & RW_TARGET_SEARCH_ENABLED)) {
        entry->target_timer=interval;
        search_target(world,entry,radius);
        if (entry->targets.attack_target_id) entry->attack_timer=0.0f;
    }
    /* 搜索命中会在同一帧进入炮塔目标分配周期。 */
    int assign=entry->targets.attack_target_id && entry->attack_timer==0.0f;
    if (assign) entry->attack_timer=interval;
    if (!entry->turret_runtime) return RW_OK;
    int32_t slot=find_slot(world,entry->targets.attack_target_id);
    int in_range=inherited;
    if (slot>=0) {
        const rw_motion *target=&world->pending.entries[slot].unit.motion;
        in_range|=rw_distance_sq(pos->x,pos->y,target->x,target->y)<profile->attack_range*profile->attack_range;
    }
    return track_turrets(world,entry,delta,assign,in_range);
}

int32_t rw_world_collide(rw_world *world, float delta, int32_t time_ms, int32_t tick) {
    if (!world || world->callback_depth || !rw_finite_game_value(delta) || delta < 0.0f) return RW_INVALID;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    begin_step(world);
    int32_t result = collide_pending(world, delta, time_ms, tick);
    if (result != RW_OK) return result;
    commit_step(world, time_ms, tick);
    return RW_OK;
}

/* 直到整帧成功才写入共享航点数组；本帧驾驶仍须读取刚接收的精确末点。 */
static rw_vec2 route_point(const rw_world *w, const rw_world_entry *e, uint32_t index) {
    const rw_unit_route *r = e->route;
    if (r->job && !r->truncated && index+1 == r->count) {
        rw_grid_point last = r->job->points[index];
        rw_grid_point goal = rw_terrain_grid(&w->config,e->path_target,0);
        if (last.x == goal.x && last.y == goal.y) return e->path_target;
    }
    return r->points[index];
}

static float node_distance(const rw_world *w, const rw_world_entry *e, uint32_t index) {
    rw_vec2 p = route_point(w,e,index);
    return rw_distance_sq(e->unit.motion.x,e->unit.motion.y,p.x,p.y);
}

static int matching_orders(const rw_world_entry *a, const rw_world_entry *b, uint32_t index) {
    if (a->order_count <= index || b->order_count <= index) return 0;
    const rw_order *p=&a->orders[(a->order_head+index)%RW_MOVE_QUEUE_CAPACITY];
    const rw_order *q=&b->orders[(b->order_head+index)%RW_MOVE_QUEUE_CAPACITY];
    return p->target_id==q->target_id && p->reclaim==q->reclaim && p->build_kind==q->build_kind &&
           rw_abs(p->move.target.x-q->move.target.x)<=1 && rw_abs(p->move.target.y-q->move.target.y)<=1;
}

static int has_followers(const rw_world *w, uint32_t id) {
    for (uint32_t i = 0; i < w->count; ++i)
        if (w->pending.entries[w->order[i]].unit.leader_id == id) return 1;
    return 0;
}

static void complete_move(rw_world *w, rw_world_entry *e) {
    if (e->unit.leader_priority || e->formation.size != 0) {
        for (uint32_t i = 0; i < w->count; ++i) {
            rw_world_entry *other = &w->pending.entries[w->order[i]];
            if (other->unit.leader_id != e->unit.id || (e->order_count < 2 && other->order_count < 2)) continue;
            float d = rw_distance_sq(e->unit.motion.x,e->unit.motion.y,other->unit.motion.x,other->unit.motion.y);
            if (matching_orders(e,other,1) && d < 108900.0f) finish_order(other);
            else other->unit.leader_id = 0;
        }
    }
    finish_order(e);
}

static int32_t drive_route(rw_world *w, rw_world_entry *e, int32_t tick, float delta,
                           int use_route, const rw_vec2 *direct_target, uint32_t formation_flags) {
    rw_unit_state *u = &e->unit;
    rw_unit_route *route = e->route;
    uint32_t count = route ? route->count-e->route_index : 0;
    rw_drive_input input = {.reverse_speed=e->driver.reverse_speed,.bearing_y_scale=e->driver.bearing_y_scale};
    if ((direct_target || (count && use_route)) && (u->flags & RW_UNIT_CAN_MOVE)) {
        if (!direct_target && u->motion.speed > 5.0f && count >= 2 &&
            (node_distance(w,e,e->route_index) < 36.0f || node_distance(w,e,e->route_index+1) < 361.0f)) {
            ++e->route_index;
            --count;
            e->formation.last_node_age = u->formation_age;
            u->formation_age = 0;
        }
        input.flags = RW_DRIVE_TARGET | formation_flags;
        if (e->orders) {
            if (u->leader_priority) input.flags |= RW_DRIVE_FORMATION_LEADER;
            if (u->leader_id) input.flags |= RW_DRIVE_HAS_LEADER;
            input.formation_size = e->formation.size > 1 ? (uint32_t)e->formation.size : 0;
        }
        if (e->driver.align_first && !e->route_index) input.flags |= RW_DRIVE_ALIGN_FIRST;
        input.target = direct_target ? *direct_target : route_point(w,e,e->route_index);
        input.remaining_nodes = count;
        if (u->last_contact && (u->last_contact_tick == tick || u->last_contact_tick == add_java_int(tick,-1))) {
            int32_t slot = find_slot(w,u->last_contact);
            if (slot >= 0) {
                const rw_unit_state *other = &w->pending.entries[slot].unit;
                float radius = other->radius + 2.0f;
                if (rw_distance_sq(other->motion.x,other->motion.y,input.target.x,input.target.y) < radius*radius)
                    input.flags |= RW_DRIVE_CONTACT_REACHED;
            }
        }
    }
    uint32_t reached, advancing;
    int32_t result = rw_drive_stage(&u->motion,&input,delta,&reached,&advancing);
    if (result != RW_OK) return result;
    if (!(input.flags & RW_DRIVE_TARGET)) {
        u->flags &= ~(uint32_t)RW_UNIT_MOVING;
        return RW_OK;
    }
    u->flags |= RW_UNIT_MOVING;
    if (advancing) {
        float d = rw_distance_sq(u->motion.x,u->motion.y,input.target.x,input.target.y);
        /* 原版用本帧目标油门累计 W，跳过次优航点时保留计时。 */
        u->formation_age += delta;
        if (u->formation_age > 200.0f && d < 3600.0f && route && route->count-e->route_index >= 2) {
            e->formation.last_node_age = u->formation_age;
            ++e->route_index;
        }
        if ((u->formation_age > 600.0f && route && route->count-e->route_index >= 2) ||
            (u->formation_age > 80.0f && e->terrain.blocked_time > 30.0f)) {
            clear_waypoints(e);
        }
        if (u->formation_age > 40.0f && route && route->count-e->route_index >= 2 &&
            node_distance(w,e,e->route_index+1) < d) {
            e->formation.last_node_age = u->formation_age;
            ++e->route_index;
        }
    }
    if (reached) {
        if (route && e->route_index < route->count) ++e->route_index;
        e->formation.last_node_age = u->formation_age;
        u->formation_age = 0;
        if (count == 1) {
            u->moving_time = e->formation.follow_lag = 0;
            if (e->order_count && is_move_order(&e->orders[e->order_head]) && !route->truncated && !u->leader_id)
                complete_move(w,e);
        }
    }
    return RW_OK;
}

static int32_t build_target(rw_world *w, rw_world_entry *worker, rw_world_entry *target, float delta) {
    float rate=building_types[target->income.kind].build_rate[target->income.level-1];
    float progress=target->health.build_progress+rate*delta;
    if (target->build_cost) {
        /* 先按 float 算出未结算的进度差，再以提升为 double 的 0.001f 分批付款。 */
        const double batch=.001f;
        float paid=target->paid_build_progress;
        double due=progress-paid;
        double portion=0;
        if (progress>1) portion=1.0f-paid;
        else if (due>=batch) {
            double batches=due/batch;
            int32_t whole=batches>=INT32_MAX ? INT32_MAX : (int32_t)batches;
            portion=whole*batch;
        }
        if (portion>0) {
            int32_t slot=account_slot(w,worker->unit.team);
            if (slot<0) return slot;
            rw_team_build_state *resources=&w->pending.build_resources[slot];
            if (resources->credits_short || !spend_credits(&w->pending.accounts[slot],target->build_cost*portion)) {
                resources->credits_short=1;
                worker->builder.waiting_for_credits=1;
                return RW_OK;
            }
        }
        target->paid_build_progress=(float)(paid+portion);
    }
    apply_build_progress(target,progress);
    worker->builder.waiting_for_credits=0;
    return RW_OK;
}

static int over_water(const rw_world *w, rw_grid_point cell) {
    /* 原版水面判定把地图外视为水；液体判定则先检查地表格是否存在。 */
    if (cell.x<0 || cell.y<0 || cell.x>=w->config.map_width || cell.y>=w->config.map_height) return 1;
    size_t index=(size_t)cell.x*(size_t)w->config.map_height+(size_t)cell.y;
    return w->layers[RW_MOVE_OVER_CLIFF][index].terrain==-1 && w->layers[RW_MOVE_WATER][index].terrain!=-1;
}

/* 矿机只要求中心资源点；制造仪逐格检查放置层和资源点。 */
static int valid_build_site(const rw_world *w, const rw_building_type *type, rw_grid_point cell) {
    if (type->on_resource) {
        return cell.x>=0 && cell.y>=0 && cell.x<w->config.map_width && cell.y<w->config.map_height &&
            (w->ground_flags[(size_t)cell.x*(size_t)w->config.map_height+(size_t)cell.y]&RW_TILE_RESOURCE);
    }
    rw_tile_rect area=type->area;
    for (int32_t x=cell.x+area.left; x<=cell.x+area.right; ++x) {
        for (int32_t y=cell.y+area.top; y<=cell.y+area.bottom; ++y) {
            if (rw_terrain_sample(&w->config,w->layers[RW_MOVE_BUILDING],RW_MOVE_BUILDING,x,y).blocked) return 0;
            if (w->ground_flags[(size_t)x*(size_t)w->config.map_height+(size_t)y]&RW_TILE_RESOURCE) return 0;
        }
    }
    return 1;
}

static int32_t clear_site_wrecks(rw_world *w, const rw_world_entry *building, uint64_t *last_group) {
    const rw_unit_footprint *fp=&building->footprint;
    float x=building->unit.motion.x-fp->anchor_x,y=building->unit.motion.y-fp->anchor_y;
    float left=x+(float)(fp->placement.left*w->config.tile_width)-10;
    float top=y+(float)(fp->placement.top*w->config.tile_height)-10;
    float right=x+(float)(fp->placement.right*w->config.tile_width)+10;
    float bottom=y+(float)(fp->placement.bottom*w->config.tile_height)+10;
    /* 按原版全对象表的快照遍历，移除残骸不能截断后续对象。 */
    for (int32_t i=w->current.object_head; i>=0; i=w->current.entries[i].object_next) {
        const rw_world_entry *e=&w->pending.entries[i];
        const rw_unit_state *u=&e->unit;
        if (!e->present || e->listed || !(u->flags&RW_UNIT_DEAD) || !(u->flags&RW_UNIT_ORDERABLE)) continue;
        if (u->motion.x+u->radius<=left || u->motion.x-u->radius>=right ||
            u->motion.y+u->radius<=top || u->motion.y-u->radius>=bottom) continue;
        int32_t status=lifecycle_pending(w,(uint32_t)i,last_group,REMOVE_OBJECT);
        if (status!=RW_OK) return status;
    }
    return RW_OK;
}

static int32_t place_building(rw_world *w, rw_world_entry *worker, uint64_t *last_group) {
    if (!w->ground_flags) return RW_NOT_FOUND;
    const rw_order *order=&worker->orders[worker->order_head];
    uint32_t kind=order->build_kind;
    const rw_building_type *type=&building_types[kind];
    float ax=(float)(w->config.tile_width/2),ay=(float)(w->config.tile_height/2);
    rw_vec2 raw={order->move.target.x-ax+1,order->move.target.y-ay+1};
    rw_grid_point cell=rw_terrain_grid(&w->config,raw,0);
    float x=(float)(cell.x*w->config.tile_width)+ax,y=(float)(cell.y*w->config.tile_height)+ay;
    /* 原版先构造临时建筑再检查选址及费用。正常拒绝消耗 ID，事务失败则回滚。 */
    uint32_t id=next_unit_id(w),existing=0;
    int blocked=!valid_build_site(w,type,cell);
    for (uint32_t i=0; i<w->count; ++i) {
        const rw_world_entry *other=&w->pending.entries[w->order[i]];
        if (!other->listed || (other->unit.flags&RW_UNIT_DEAD) ||
            (!other->income.kind && other->footprint.kind!=RW_FOOTPRINT_BUILDING)) continue;
        float distance=rw_distance_sq(x,y,other->unit.motion.x,other->unit.motion.y);
        if (distance<81) blocked=1;
        float reach=type->radius+other->unit.radius;
        if (!existing && other->unit.team==worker->unit.team && other->income.kind==kind && distance<reach*reach)
            existing=other->unit.id;
    }
    if (blocked) {
        if (!existing) {
            finish_order(worker);
            return RW_OK;
        }
        id=existing;
    } else {
        int32_t account=account_slot(w,worker->unit.team);
        if (account<0) return account;
        if (!spend_credits(&w->pending.accounts[account],type->cost)) {
            worker->build_failure_ms=w->frame->time_ms;
            if (worker->order_elapsed>=1000) finish_order(worker);
            return RW_OK;
        }
        rw_unit_state unit={.id=id,.team=worker->unit.team,.flags=RW_UNIT_ORDERABLE|RW_UNIT_REFRESH_POSITION,
            .mass=type->mass,.radius=type->radius,
            .motion={.x=x,.y=y,.heading=-90,.y_scale=1},.spawned_ms=w->frame->time_ms,.next_query_ms=-9999};
        uint32_t worker_slot=(uint32_t)(worker-w->pending.entries);
        rw_world_entry *building;
        int32_t status=add_unit(w,&unit,&building);
        if (status!=RW_OK) return status;
        worker=&w->pending.entries[worker_slot];
        building->producer_id=worker->unit.id;
        building->has_health=building->lifecycle_enabled=building->team_registered=1;
        building->health=(rw_health_state){.health=type->health,.max_health=type->health,.last_damage_ms=-9999};
        building->paid_build_progress=0;
        building->income=(rw_income_state){kind,1,0};
        building->terrain.movement_type=RW_MOVE_NONE;
        building->footprint=(rw_unit_footprint){RW_FOOTPRINT_BUILDING,ax,ay,type->area,type->area};
        building->death_policy=RW_DEATH_BUILDING|(type->on_resource ? 0u : RW_DEATH_KEEP_WRECK);
        status=init_fabricator_turret(building,kind,building->death_policy);
        if (status!=RW_OK) return status;
        status=clear_site_wrecks(w,building,last_group);
        if (status!=RW_OK) return status;
        status=notify_frame_building_change(w,building);
        if (status!=RW_OK) return status;
    }
    /* 原位转换队首，保留已经等待的订单时间。写入前复制，避免污染已提交队列。 */
    int32_t status=copy_orders(worker);
    if (status!=RW_OK) return status;
    worker->orders[worker->order_head]=target_order(id,0);
    worker->build_failure_ms=-9999;
    clear_waypoints(worker);
    return RW_OK;
}

static double reclaim_price(const rw_income_state *income) {
    uint32_t kind=income->kind;
    double price=building_types[kind].cost;
    if (extractor_variant(kind)) return price;
    if (income->level>=2) price+=factory_orders[kind][0].cost;
    /* 原生 ar.b(3) 实际再次累加二级费用。随包类型按当前 INI 总价返还。 */
    if (income->level==3) {
        uint32_t tier=bundled_building(kind) ? 1u : 0u;
        price+=factory_orders[kind][tier].cost;
    }
    return price;
}

static int32_t reclaim_target(rw_world *w, rw_world_entry *worker, rw_world_entry *target, float delta,
                              uint64_t *last_group) {
    rw_health_state *hp=&target->health;
    const int complete=hp->build_progress>=1;
    worker->builder.waiting_for_credits=0;
    /* 原版在订单开始的 100 步内保护低进度建筑，达到一半进度后按生命比例判断。 */
    if (worker->order_elapsed<100) {
        int protected_site=hp->build_progress<.5f ? !target->build_cost : hp->max_health!=0 && hp->health/hp->max_health<.5f;
        if (protected_site) return RW_OK;
    }
    int32_t account=account_slot(w,worker->unit.team);
    if (complete) {
        float amount=.2f*5.1f*delta;
        hp->health=amount>=hp->health ? -1.0f : hp->health-amount;
        if (hp->health>0) return RW_OK;
    } else {
        float amount=.001f*5.1f*delta;
        if (amount>hp->build_progress) amount=hp->build_progress;
        hp->build_progress-=amount;
        target->paid_build_progress=hp->build_progress;
        if (target->build_cost) {
            if (account<0) return account;
            w->pending.accounts[account].credits+=target->build_cost*(double)amount;
        }
        if (hp->build_progress>0) return RW_OK;
    }
    if (account<0) return account;
    /* 退款先把 0.8f 提升为 double，分两笔直接入账。强制移除另退未完成的工厂订单。 */
    w->pending.accounts[account].credits+=reclaim_price(&target->income)*(double).8f;
    if (complete && target->build_cost) w->pending.accounts[account].credits+=target->build_cost*(double).8f;
    uint32_t slot=(uint32_t)(target-w->pending.entries);
    int32_t status=lifecycle_pending(w,slot,last_group,FORCE_REMOVE_OBJECT);
    if (status!=RW_OK) return status;
    if (target->footprint.kind==RW_FOOTPRINT_BUILDING) return notify_frame_building_change(w,target);
    return RW_OK;
}

static int32_t work_in_range(rw_world *w, rw_world_entry *e, rw_world_entry *target, float delta,
                             uint64_t *last_group) {
    rw_builder_state *state=&e->builder;
    rw_health_state *health=&target->health;
    state->working=1;
    if (state->warmup<30) {
        state->warmup+=delta;
        return RW_OK;
    }
    state->warmup=30;
    if (e->orders[e->order_head].reclaim) return reclaim_target(w,e,target,delta,last_group);
    if (health->build_progress<1) return build_target(w,e,target,delta);
    /* 建造者直接修复生命。恰好到达上限时，下一帧才在资格检查处结束。 */
    health->health+=.2f*delta;
    if (health->health>health->max_health) {
        health->health=health->max_health;
        finish_order(e);
        state->working=1;
    }
    state->waiting_for_credits=0;
    return RW_OK;
}

typedef struct rw_order_goal {
    rw_vec2 point;
    int32_t radius;
} rw_order_goal;

static int32_t update_builder_order(rw_world *w, rw_world_entry *e, float delta, rw_order_goal *goal,
                                    uint64_t *last_group) {
    const rw_order *order=&e->orders[e->order_head];
    uint32_t kind=order->build_kind;
    float extra=e->builder.working && order->target_id ? 5.0f : 0.0f;
    e->builder.working=0;
    rw_world_entry *target=NULL;
    if (order->target_id) {
        int32_t slot=find_slot(w,order->target_id);
        if (slot<0) return RW_NOT_FOUND;
        target=&w->pending.entries[slot];
        if (!target->listed || (target->unit.flags&(RW_UNIT_DEAD|RW_UNIT_TRANSPORTED))) {
            complete_move(w,e);
            return RW_OK;
        }
        kind=target->income.kind;
        int eligible=order->reclaim ? kind && target->unit.team==e->unit.team :
            kind || (target->footprint.kind==RW_FOOTPRINT_BUILDING && target->health.build_progress>=1);
        if (target==e || !target->has_health || !eligible) {
            finish_order(e);
            return RW_OK;
        }
        if (!order->reclaim && target->health.build_progress>=1 && target->health.health>=target->health.max_health) {
            complete_move(w,e);
            return RW_OK;
        }
        goal->point=(rw_vec2){target->unit.motion.x,target->unit.motion.y};
    }
    rw_motion *motion=&e->unit.motion;
    float range=85;
    /* 仅原生矿机的 ar.a 在水面增加距离，随包 extractorT1 的类型方法返回 0。 */
    if (kind==RW_INCOME_EXTRACTOR && w->terrain_enabled) {
        rw_grid_point cell=rw_terrain_grid(&w->config,(rw_vec2){motion->x,motion->y},0);
        if (over_water(w,cell)) range+=110;
    }
    if (rw_distance_sq(motion->x,motion->y,goal->point.x,goal->point.y)>(range+extra)*(range+extra)) {
        if (!(e->unit.flags&RW_UNIT_CAN_MOVE) || (!target && e->single_node_count>3)) {
            finish_order(e);
            return RW_OK;
        }
        goal->radius=(int32_t)((range-41)/((float)w->config.tile_width*1.414f));
        if (e->replan_delay>90) e->replan_delay=90;
        return 1;
    }
    /* 初始费用不足后，原版在超过 200 毫秒或时钟倒退超过 1000 毫秒时再试。 */
    int32_t now=w->frame->time_ms;
    if (!target && now<=add_java_int(e->build_failure_ms,200) && now>=add_java_int(e->build_failure_ms,-1000))
        return RW_OK;
    float error,angle=rw_bearing(motion->x,motion->y,goal->point.x,goal->point.y);
    uint32_t changed;
    int32_t result=rw_motion_turn(motion,angle,delta,0,0,&error,&changed);
    if (result!=RW_OK) return result;
    /* 新建允许角差恰为 30 度，施工仅在严格小于 30 度时预热。 */
    if (target) return rw_abs(error)<30 ? work_in_range(w,e,target,delta,last_group) : RW_OK;
    return rw_abs(error)<=30 ? place_building(w,e,last_group) : RW_OK;
}

static int32_t update_order(rw_world *w, rw_world_entry *e, float delta, rw_order_goal *goal, uint64_t *last_group) {
    e->replan_delay = rw_approach_zero(e->replan_delay,delta);
    if (e->unit.motion.throttle != 0.0f) e->unit.moving_time = rw_approach_zero(e->unit.moving_time,delta);
    if (!work_target(e)) e->builder.working=0;
    if (!e->order_count) return 0;
    e->order_elapsed += delta;
    const rw_order *order=&e->orders[e->order_head];
    goal->point=order->move.target;
    if (!is_move_order(order)) return update_builder_order(w,e,delta,goal,last_group);
    float distance = rw_distance_sq(e->unit.motion.x,e->unit.motion.y,goal->point.x,goal->point.y);
    if (distance < 1681.0f) e->near_time += delta;
    float radius = e->near_time > 340.0f ? 36.0f : e->near_time > 240.0f ? 16.0f : 7.0f;
    if (distance >= radius*radius && (e->unit.flags & RW_UNIT_CAN_MOVE)) return 1;
    complete_move(w,e);
    return 0;
}

static rw_vec2 formation_target(const rw_world *w, const rw_world_entry *leader, rw_vec2 offset,
                                int32_t age, uint32_t *flags) {
    const rw_motion *m = &leader->unit.motion;
    rw_vec2 p = {m->x,m->y};
    uint32_t total = leader->route && !leader->route_cleared ? leader->route->count : 0;
    uint32_t start = leader->route_index, count = total ? total-start : 0;
    if (age < 3000 && total > 2 && start <= 2 && count > 2) {
        p = route_point(w,leader,start+2);
        *flags = RW_DRIVE_CLOSE_FORMATION;
    } else if (age < 1500 && total && !start) {
        rw_vec2 first = route_point(w,leader,0);
        float angle = rw_bearing(m->x,m->y,first.x,first.y);
        float distance = 80.0f;
        if (age > 300) distance -= (float)(age-300)*0.06666667f;
        p.x += rw_cos_deg(angle)*distance;
        p.y += rw_sin_deg(angle)*distance;
        *flags = RW_DRIVE_CLOSE_FORMATION;
    } else if (total >= 2 && count) {
        rw_vec2 first = route_point(w,leader,start);
        rw_vec2 second = count > 1 ? route_point(w,leader,start+1) : first;
        int32_t distance = (int32_t)floor((double)rw_sqrt((float)rw_java_int(
                              rw_distance_sq(m->x,m->y,first.x,first.y)))+0.5);
        float t = rw_clamp(1.0f-((float)distance-15.0f)*0.05f,0,2);
        rw_vec2 diff = {second.x-first.x,second.y-first.y};
        if (t <= 1) { diff.x *= t; diff.y *= t; }
        else if (count >= 3) {
            rw_vec2 third = route_point(w,leader,start+2);
            diff.x += (third.x-second.x)*(t-1.0f);
            diff.y += (third.y-second.y)*(t-1.0f);
        }
        return (rw_vec2){first.x+offset.x+diff.x,first.y+offset.y+diff.y};
    }
    return (rw_vec2){p.x+offset.x,p.y+offset.y};
}

static int32_t drive_follower(rw_world *w, rw_world_entry *e, rw_world_entry *leader, float delta, int32_t tick) {
    const rw_motion *m = &leader->unit.motion;
    rw_unit_state *u = &e->unit;
    rw_vec2 offset = e->formation.offset;
    uint32_t elapsed = (uint32_t)w->frame->time_ms - (uint32_t)leader->formation.updated_ms;
    int32_t age;
    memcpy(&age,&elapsed,sizeof(age));
    float d = rw_distance_sq(u->motion.x,u->motion.y,m->x+offset.x,m->y+offset.y);
    float blocked = e->terrain.blocked_time;
    if (age > 300 || blocked > 1) e->formation.follow_lag += delta;
    if (e->formation.follow_lag > 300 || (age > 300 && d > 250000) ||
        (blocked > 1 && (u->moving_time != 0 || e->formation.follow_lag > 10))) u->moving_time = 90.0f;
    if (u->moving_time != 0) {
        rw_vec2 target = {m->x,m->y};
        if (leader->route && leader->route->count-leader->route_index > 8)
            target = route_point(w,leader,leader->route_index+8);
        float radius = u->radius+leader->unit.radius+15.0f;
        if (rw_distance_sq(u->motion.x,u->motion.y,target.x,target.y) < radius*radius)
            e->formation.follow_lag = u->moving_time = 0.0f;
        int had_point = e->route && e->route_index < e->route->count;
        if (!e->incoming && had_point && e->replan_delay > 30 &&
            (rw_abs(e->path_target.x-target.x)>300 || rw_abs(e->path_target.y-target.y)>300)) e->replan_delay=30;
        if (!e->incoming && e->replan_delay == 0) {
            rw_unit_path_options options = {.flags=e->orders[e->order_head].move.path_flags,
                                            .allow_reverse=e->driver.reverse_speed>0.95f};
            e->replan_delay = 700;
            int32_t result = request_unit_path(w,u->id,target,&options,1);
            if (result != RW_OK) return result;
        }
        return drive_route(w,e,tick,delta,had_point,NULL,0);
    }
    clear_waypoints(e);
    float reset_radius = blocked <= 1 ? 60.0f : 45.0f;
    if (d < reset_radius*reset_radius) e->formation.follow_lag = 0;
    if (!leader->order_count) {
        e->formation.follow_idle += delta;
        float radius = e->formation.follow_idle > 600 ? 260.0f : e->formation.follow_idle > 360 ? 140.0f :
                       e->formation.follow_idle > 180 ? 70.0f : e->formation.follow_idle > 120 ? 50.0f : 16.0f;
        if (d < radius*radius) {
            float angle;
            uint32_t changed;
            uint32_t reverse = u->motion.reversing && e->driver.reverse_speed > 0.95f;
            int32_t status = rw_motion_turn(&u->motion,e->formation.direction,delta,reverse,reverse,&angle,&changed);
            if (status != RW_OK) return status;
            if (rw_abs(angle) < 3.0f) { finish_order(e); u->leader_id = 0; }
            return drive_route(w,e,tick,delta,0,NULL,0);
        }
    }
    uint32_t flags = 0;
    rw_vec2 target = formation_target(w,leader,offset,age,&flags);
    return drive_route(w,e,tick,delta,0,&target,flags);
}

static int32_t drive_order(rw_world *w, rw_world_entry *e, float delta, int32_t tick, const rw_order_goal *goal) {
    int have_point = e->route && e->route_index < e->route->count;
    if (e->unit.leader_id) {
        int32_t slot = find_slot(w,e->unit.leader_id);
        rw_world_entry *leader = slot < 0 ? NULL : &w->pending.entries[slot];
        if (!leader || !leader->listed || (leader->unit.flags & (RW_UNIT_DEAD|RW_UNIT_TRANSPORTED)) ||
            !(leader->unit.flags & RW_UNIT_ACTIVE)) e->unit.leader_id = 0;
        else if (goal && (!leader->order_count || matching_orders(e,leader,0)))
            return drive_follower(w,e,leader,delta,tick);
    }
    if (!goal) return drive_route(w,e,tick,delta,0,NULL,0);
    const rw_vec2 *destination=&goal->point;
    if (e->unit.leader_priority && e->formation.size > 1 && have_point && e->route->count-e->route_index >= 2) {
        float limit = e->unit.motion.speed > 0.5f ? 150.0f : 300.0f;
        /* 编队人数保留分组时的值；实际跟随者离队后不能继续刷新领队计时。 */
        if ((e->unit.formation_age > limit || e->formation.last_node_age > limit) && has_followers(w,e->unit.id))
            e->formation.updated_ms = w->frame->time_ms;
    }
    const rw_order *order = &e->orders[e->order_head];
    if (e->terrain.ignore_time != 0) return drive_route(w,e,tick,delta,0,destination,0);
    if (!e->incoming) {
        int truncated = e->route && !e->route_cleared && e->route->truncated;
        float limit=order->target_id ? (float)goal->radius : 150.0f;
        int shifted = rw_abs(e->path_target.x-destination->x) > limit ||
                      rw_abs(e->path_target.y-destination->y) > limit;
        if (shifted && e->replan_delay > 30) e->replan_delay = 30;
        if ((!have_point && (e->replan_delay == 0 || (truncated && e->replan_delay < 450))) ||
            (shifted && e->replan_delay == 0)) {
            rw_unit_path_options options = {.flags=order->move.path_flags,.goal_radius=goal->radius,.allow_reverse=e->driver.reverse_speed>0.95f,
                .prefer_clearance=e->unit.leader_priority && e->formation.size > 1};
            e->replan_delay = 500;
            int32_t result = request_unit_path(w,e->unit.id,*destination,&options,1);
            if (result != RW_OK) return result;
            if (e->route && !e->incoming && e->route->truncated && e->route->count == 1)
                e->replan_delay = 10;
        }
    }
    /* 原版在开始规划前取得本帧航点；首条直达路径也从下一帧开始驾驶。 */
    return drive_route(w,e,tick,delta,have_point,NULL,0);
}

static int32_t over_liquid(const rw_world *w, const rw_motion *motion, int *liquid) {
    *liquid=0;
    if (!w->terrain_enabled) return RW_OK;
    rw_grid_point p=rw_terrain_grid(&w->config,(rw_vec2){motion->x,motion->y},0);
    if (p.x < 0 || p.y < 0 || p.x >= w->config.map_width || p.y >= w->config.map_height) return RW_OK;
    if (!w->ground_flags) return RW_NOT_FOUND;
    size_t index=(size_t)p.x*(size_t)w->config.map_height+(size_t)p.y;
    uint8_t ground=w->ground_flags[index];
    if (!(ground & RW_TILE_PRESENT)) return RW_OK;
    /* 地面水/熔岩优先于覆盖层；其余地块才组合两个静态通行层。 */
    *liquid=(ground & (RW_TILE_WATER | RW_TILE_LAVA)) != 0 || over_water(w,p);
    return RW_OK;
}

static int32_t spawn_builder(rw_world *w, const rw_world_entry *center) {
    const rw_unit_state *parent=&center->unit;
    const rw_factory_state *factory=&center->factory;
    rw_unit_state unit={
        .id=next_unit_id(w),.team=parent->team,.radius=10,.mass=3000,
        .flags=RW_UNIT_MOBILE|RW_UNIT_ORDERABLE|RW_UNIT_CAN_MOVE|RW_UNIT_COLLIDABLE|RW_UNIT_ACTIVE|
               RW_UNIT_REFRESH_POSITION|RW_UNIT_BUILDER,
        .motion={.x=parent->motion.x,.y=parent->motion.y+5,.heading=90,.acceleration=.04f,
                 .deceleration=.1f,.y_scale=1,.turn_acceleration=.35f},
        .spawned_ms=w->frame->time_ms,.next_query_ms=-9999
    };
    int liquid;
    int32_t status=over_liquid(w,&unit.motion,&liquid);
    if (status!=RW_OK) return status;
    /* 出厂航点相对工厂中心计算。设置集结点时先短距离驶离，再向集结点右侧一单位移动。 */
    float distance=parent->radius*(factory->has_rally ? 2.0f : 3.0f);
    float cosine=rw_cos_deg(unit.motion.heading),sine=rw_sin_deg(unit.motion.heading);
    rw_move_order exit_order={{parent->motion.x+cosine*distance,parent->motion.y+sine*distance},0};
    rw_move_order rally={factory->rally,0};
    if (factory->has_rally) rally.target.x+=1;
    else {
        exit_order.target.x-=sine;
        exit_order.target.y+=cosine;
    }
    if (!valid_unit(&unit) || !valid_move_order(&exit_order) || !valid_move_order(&rally)) return RW_INVALID;
    /* 扩容可能移动两个数组，加入后只使用已保存的值。 */
    uint32_t producer_id=parent->id,has_rally=factory->has_rally;
    rw_world_entry *builder;
    status=add_unit(w,&unit,&builder);
    if (status!=RW_OK) return status;
    builder->producer_id=producer_id;
    builder->has_health=builder->lifecycle_enabled=builder->team_registered=1;
    builder->health=(rw_health_state){.health=170,.max_health=170,.build_progress=1,.last_damage_ms=-9999};
    builder->death_policy=RW_DEATH_KEEP_WRECK|RW_DEATH_CLEAR_COLLIDABLE;
    builder->terrain.ignore_time=liquid ? 60.0f : 30.0f;
    if (distance!=0 || has_rally) {
        builder->orders=malloc(RW_MOVE_QUEUE_CAPACITY*sizeof(*builder->orders));
        if (!builder->orders) return RW_ALLOCATION;
        enable_order_driver(builder);
        if (distance!=0) append_order(builder,(rw_order){.move=exit_order},(rw_order_group){0});
        if (has_rally) append_order(builder,(rw_order){.move=rally},(rw_order_group){0});
    }
    return RW_OK;
}

static int32_t step_death_fall(rw_world *w, uint32_t slot, float delta, uint64_t *last_group) {
    rw_world_entry *e=&w->pending.entries[slot];
    rw_death_fall_state *fall=&e->fall;
    rw_motion *motion=&e->unit.motion;
    if (!e->has_fall || fall->finished) return RW_OK;
    int slow=(e->death_policy & RW_DEATH_DEFER_CARGO) != 0;
    if (e->height > 0.0f) {
        int drift=slow && (motion->throttle != 0.0f || motion->vx != 0.0f || motion->vy != 0.0f);
        fall->velocity+=(drift ? 0.017f : fall->acceleration)*delta;
        e->height-=fall->velocity*delta;
        if (drift) {
            float dx=0.0f, dy=0.0f;
            if ((e->unit.flags & RW_UNIT_CAN_MOVE) && !(e->unit.flags & RW_UNIT_ATTACHED) && fall->movement_lock == 0.0f) {
                if (motion->inertia) { dx=motion->vx*delta; dy=motion->vy*delta; }
                else if (motion->throttle != 0.0f) {
                    float heading=motion->strafe ? motion->target_heading : motion->heading;
                    float distance=motion->speed*motion->throttle*delta;
                    dx=rw_cos_deg(heading)*distance;
                    dy=rw_sin_deg(heading)*distance;
                }
            }
            motion->x+=dx;
            motion->y+=dy;
        }
    } else if (!fall->landed) {
        /* 跨过零高度的当帧只下降；落地清舱与后续沉没必须各占一次更新。 */
        fall->landed=1;
        if (slow) {
            int32_t result=clear_cargo_pending(w,slot,(e->death_policy & RW_DEATH_KILL_CARGO)!=0,1);
            if (result==RW_OK && !fall->keep_wreck)
                result=lifecycle_pending(w,slot,last_group,FORCE_REMOVE_OBJECT);
            if (result!=RW_OK) return result;
        }
        /* shortcut: 此接口只推进运动和清理状态；完整效果系统接入时补污迹对象及共享随机流。 */
        fall->velocity=0.0f;
    } else {
        int liquid;
        int32_t result=over_liquid(w,motion,&liquid);
        if (result!=RW_OK) return result;
        if (liquid) {
            if (e->height > -10.0f) {
                fall->velocity+=0.0008f*delta;
                e->height-=fall->velocity*delta;
            } else fall->finished=1;
        } else {
            e->height=0.0f;
            fall->finished=1;
        }
    }
    return rw_finite_game_value(e->height) && rw_finite_game_value(fall->velocity) &&
        rw_valid_motion(motion) ? RW_OK : RW_INVALID;
}

static int32_t projectile_hit(rw_world *w, uint32_t source_id, uint32_t slot, float amount, uint64_t *last_group) {
    rw_world_entry *target=&w->pending.entries[slot];
    if (target->unit.flags&RW_UNIT_DEAD) return RW_OK;
    if (!target->lifecycle_enabled) return RW_NOT_FOUND;
    if (amount<0.0f) return rw_health_repair(&target->health,-amount,NULL);
    int alive=target->health.health>0.0f;
    rw_damage_result damage;
    int32_t result=damage_pending(w,slot,amount,NULL,source_id,&damage,last_group);
    if (result!=RW_OK) return result;
    uint32_t source=(uint32_t)find_slot(w,source_id);
    rw_combat_stats *stats=&w->pending.entries[source].combat_stats;
    /* 伤害统计使用弹头标称值，含护盾吸收和溢出。击杀事件在目标死亡回调后入队。 */
    stats->damage_dealt+=amount;
    if (!isfinite(stats->damage_dealt)) return RW_INVALID;
    if (!alive || (!target->health.dead && target->health.health>=0.0f)) return RW_OK;
    stats->kills=add_java_int(stats->kills,1);
    return emit_event_pending(w,source,RW_EVENT_KILLED_UNIT,target->unit.id);
}

static int32_t reserve_hits(rw_world *w, size_t extra) {
    rw_area_hits *hits=&w->pending.hits;
    size_t limit=SIZE_MAX/(2*sizeof(*hits->items));
    if (extra>limit-hits->count) return RW_ALLOCATION;
    size_t required=hits->count+extra;
    if (required<=hits->capacity) return RW_OK;
    size_t capacity=hits->capacity*2;
    if (capacity<required || capacity>limit) capacity=required;
    uint32_t *copy=malloc(2*capacity*sizeof(*copy));
    if (!copy) return RW_ALLOCATION;
    if (hits->count) memcpy(copy,hits->items+hits->offset,hits->count*sizeof(*copy));
    if (hits->items!=w->current.hits.items) free(hits->items);
    *hits=(rw_area_hits){copy,hits->count,capacity,0};
    return RW_OK;
}

static int area_target(const rw_projectile_area *area, const rw_world_entry *source,
                       const rw_world_entry *target, float radius, float *amount) {
    const rw_unit_state *unit=&target->unit;
    uint32_t flags=area->definition.flags;
    if (unit->flags&RW_UNIT_TRANSPORTED) return 0;
    if (hostile_team(source,unit->team)) {
        if (flags&RW_AREA_NON_HOSTILE_ONLY) return 0;
    } else {
        /* 友伤只放开本队和中立单位，其他同阵营队伍仍然免疫。 */
        if (!(flags&(RW_AREA_FRIENDLY_FIRE|RW_AREA_NON_HOSTILE_ONLY))) return 0;
        if (unit->team!=source->unit.team && unit->team!=-1 && source->unit.team!=-1) return 0;
    }
    if (target->height < -5.0f && area->height>=-2.0f && !(flags&RW_AREA_UNDERWATER)) return 0;
    if (!(flags&RW_AREA_AIR_AND_GROUND)) {
        int air=!(flags&RW_AREA_GROUND_ONLY) && area->height>=5.0f;
        if (((unit->flags&RW_UNIT_AIRBORNE)!=0)!=air) return 0;
    }
    float squared=rw_distance_sq(area->x,area->y,unit->motion.x,unit->motion.y);
    if (!(flags&RW_AREA_EDGE_DISTANCE) && squared>radius*radius) return 0;
    /* 原版此处使用 StrictMath.sqrt，衰减加数为 double，最后才窄化为 float。 */
    float distance=(float)sqrt((double)squared);
    if (flags&RW_AREA_EDGE_DISTANCE) {
        distance-=unit->radius;
        if (distance<0) distance=0;
    }
    if (distance>radius || distance<area->definition.minimum_radius) return 0;
    float factor=1.0f-distance/area->definition.radius;
    factor=(float)((double)factor+0.1);
    if (factor>1.0f || (flags&RW_AREA_NO_FALLOFF)) factor=1.0f;
    *amount=factor*area->definition.damage;
    return 1;
}

static int32_t apply_area(rw_world *w, rw_projectile *shot, float radius, uint64_t *last_group) {
    rw_projectile_area *area=&shot->area;
    float query=radius+((area->definition.flags&RW_AREA_EDGE_DISTANCE) ? 150.0f : 0.0f);
    prepare_search_index(w);
    uint32_t count=nearby_slots(w,area->x,area->y,query);
    if (!count) return RW_OK;
    int32_t result=reserve_hits(w,count);
    if (result!=RW_OK) return result;
    rw_area_hits *hits=&w->pending.hits;
    uint32_t *ids=hits->items+hits->offset+shot->hit_offset;
    /* 死亡会摘桶并复用世界队列。同一批候选互异，只需与查询前已命中的 ID 比对。 */
    uint32_t prior=area->hit_count;
    uint32_t *slots=ids+prior;
    memcpy(slots,w->queue,(size_t)count*sizeof(*slots));
    const rw_world_entry *source=&w->pending.entries[find_slot(w,shot->state.source_id)];
    for (uint32_t i=0;i<count;++i) {
        uint32_t slot=slots[i];
        const rw_world_entry *target=&w->pending.entries[slot];
        uint32_t j=0;
        while (j<prior && ids[j]!=target->unit.id) ++j;
        if (j<prior) continue;
        float amount;
        if (!area_target(area,source,target,radius,&amount)) continue;
        result=projectile_hit(w,shot->state.source_id,slot,amount,last_group);
        if (result!=RW_OK) return result;
        /* 原版把查询后才因级联死亡的候选也加入列表，实际受击入口会跳过死者。 */
        ids[area->hit_count++]=target->unit.id;
        ++hits->count;
    }
    return RW_OK;
}

static int32_t step_area(rw_world *w, rw_projectile *shot, float delta, uint64_t *last_group) {
    rw_projectile_area *area=&shot->area;
    const rw_weapon_area *def=&area->definition;
    area->remaining=rw_approach_zero(area->remaining,delta);
    if (!def->damage || !def->radius) return RW_OK;
    int expanding=def->duration>0 && !(def->flags&RW_AREA_DELAYED);
    if (!expanding && area->remaining>0) return RW_OK;
    rw_area_hits *hits=&w->pending.hits;
    if (area->hit_count) {
        int32_t result=reserve_hits(w,area->hit_count);
        if (result!=RW_OK) return result;
        const rw_area_hits *old=&w->current.hits;
        memcpy(hits->items+hits->offset+hits->count,old->items+old->offset+shot->hit_offset,
               (size_t)area->hit_count*sizeof(*old->items));
    }
    shot->hit_offset=hits->count;
    hits->count+=area->hit_count;
    if (expanding) {
        float progress=1.0f-area->remaining/def->duration;
        int32_t result=apply_area(w,shot,def->radius*progress,last_group);
        if (result!=RW_OK || area->remaining>0) return result;
    }
    /* 扩展结束还会再查一次，前一次结算可能让载具释放新目标。 */
    int32_t result=apply_area(w,shot,def->radius,last_group);
    hits->count=shot->hit_offset;
    return result;
}

static void retarget_projectile(rw_world *w, rw_projectile *shot) {
    rw_projectile_state *p=&shot->state;
    rw_world_bank *bank=&w->pending;
    const rw_world_entry *source=&bank->entries[find_slot(w,p->source_id)];
    float radius=shot->flight.retarget_radius;
    float x=p->x+rw_cos_deg(p->heading)*shot->flight.retarget_lead;
    float y=p->y+rw_sin_deg(p->heading)*shot->flight.retarget_lead;
    int32_t x0=grid_axis(x-radius,w->grid_x_scale), x1=grid_axis(x+radius,w->grid_x_scale);
    int32_t y0=grid_axis(y-radius,w->grid_y_scale), y1=grid_axis(y+radius,w->grid_y_scale);
    float best=radius*radius;
    prepare_search_index(w);
    /* 原版矩形查询的迭代器反向取出结果。主目标可替换更近的候选，之后仍能被更近者替换。 */
    for (int32_t cx=x1;cx>=x0;--cx) for (int32_t cy=y1;cy>=y0;--cy) {
        uint32_t cell=(uint32_t)cx*RW_GRID_SIDE+(uint32_t)cy;
        for (int32_t slot=bank->tails[cell];slot>=0;slot=bank->entries[slot].previous) {
            const rw_world_entry *candidate=&bank->entries[slot];
            const rw_motion *pos=&candidate->unit.motion;
            if (pos->x<x-radius || pos->x>x+radius || pos->y<y-radius || pos->y>y+radius ||
                !target_is_eligible(source,candidate)) continue;
            float distance=rw_distance_sq(x,y,pos->x,pos->y);
            if (distance>=radius*radius || (distance>=best && candidate->unit.id!=source->targets.attack_target_id))
                continue;
            p->target_id=candidate->unit.id;
            best=distance;
        }
    }
}

static int32_t step_projectiles(rw_world *w, uint64_t through, float delta, uint64_t *last_group) {
    rw_projectile_list *shots=&w->pending.shots;
    rw_path_frame *frame=w->frame;
    while (frame->next_shot<shots->count) {
        /* 命中可引发连锁死亡并扩容弹体数组，当前弹必须脱离数组后再结算。 */
        rw_projectile current=shots->items[shots->offset+frame->next_shot];
        if (current.creation_order>through) break;
        ++frame->next_shot;
        rw_projectile_state *p=&current.state;
        int32_t slot=find_slot(w,p->target_id);
        if (slot>=0 && (current.flight.flags&RW_FLIGHT_RETARGET) && (w->pending.entries[slot].unit.flags&RW_UNIT_DEAD)) {
            retarget_projectile(w,&current);
            slot=find_slot(w,p->target_id);
        }
        if (p->target_id && slot<0) return RW_NOT_FOUND;
        const rw_world_entry *target=slot>=0 ? &w->pending.entries[slot] : NULL;
        rw_vec2 destination=current.ground;
        if (target) destination=(rw_vec2){target->unit.motion.x+p->aim_x,target->unit.motion.y+p->aim_y};
        float height=target ? target->height : 0.0f;
        rw_projectile_area *area=&current.area;
        int instant=(area->definition.flags&RW_AREA_INSTANT)!=0;
        int hit;
        int32_t result=rw_projectile_move(p,&current.flight,destination,height,target ? target->unit.radius : 0.0f,
                                          target ? target->health.shield : 0.0f,
                                          target && target->footprint.kind==RW_FOOTPRINT_BUILDING,instant,delta,&hit);
        if (result!=RW_OK) return result;
        if (!area->exploded && (hit || (!p->lifetime && (area->definition.flags&RW_AREA_ON_EXPIRY)))) {
            area->exploded=1;
            area->x=instant ? destination.x : p->x;
            area->y=instant ? destination.y : p->y;
            area->height=instant ? height : p->height;
            if (hit && target) {
                result=projectile_hit(w,p->source_id,(uint32_t)slot,p->damage,last_group);
                if (result!=RW_OK) return result;
            }
        }
        if (area->exploded) {
            result=step_area(w,&current,delta,last_group);
            if (result!=RW_OK) return result;
        }
        if (area->exploded ? area->remaining!=0.0f : p->lifetime!=0.0f) {
            shots->items[shots->offset+frame->kept_shots++]=current;
        }
    }
    return RW_OK;
}

static int32_t step_units(rw_world *world, float delta, int32_t tick, uint64_t *last_group) {
    rw_projectile_list *shots=&world->pending.shots;
    rw_area_hits *hits=&world->pending.hits;
    hits->offset=hits->capacity-hits->offset;
    hits->count=0;
    shots->offset=shots->capacity-shots->offset;
    if (shots->count) memcpy(shots->items+shots->offset,shots->items+world->current.shots.offset,
                             shots->count*sizeof(*shots->items));
    /* 帧首对象全部更新后固定一次新增列表的边界。第二轮再产生的对象留到下一帧。 */
    int32_t original=world->current.object_head;
    uint32_t added=world->count;
    uint64_t last_added=0;
    for (;;) {
        int32_t slot=original;
        if (original>=0) original=world->current.entries[original].object_next;
        else {
            if (!last_added) {
                int32_t result=step_projectiles(world,world->current.last_created,delta,last_group);
                if (result!=RW_OK) return result;
                last_added=world->pending.last_created;
            }
            if (added>=world->count) break;
            slot=(int32_t)world->order[added++];
            if (world->pending.entries[slot].creation_order>last_added) break;
        }
        rw_world_entry *entry = &world->pending.entries[slot];
        if (world->frame->next_shot<shots->count) {
            int32_t result=step_projectiles(world,entry->creation_order-1,delta,last_group);
            if (result!=RW_OK) return result;
        }
        if (!entry->present) continue;
        rw_unit_state *u = &entry->unit;
        if (entry->lifecycle_enabled && !entry->health.dead && entry->health.health_delta!=0.0f) {
            float *age=&entry->combat_stats.health_delta_age;
            float amount=entry->health.max_health * *age * 0.005f * delta;
            entry->health.health_delta=rw_approach_zero(entry->health.health_delta,amount);
            *age+=delta+0.2f * *age * delta;
            if (entry->health.health_delta==0.0f) *age=0.0f;
            if (!isfinite(*age) || !rw_valid_health(&entry->health)) return RW_INVALID;
        }
        /* 基类先检查生命；前序载具清舱的后序货物可以同帧死亡并继续坠落。 */
        if (entry->lifecycle_enabled && !entry->health.dead &&
            health_death_requested(entry->death_policy,&entry->health)) {
            int32_t result=lifecycle_pending(world,(uint32_t)slot,last_group,KILL_OBJECT);
            if (result==RW_OK && (entry->death_policy & RW_DEATH_BUILDING))
                result=notify_frame_building_change(world,entry);
            if (result!=RW_OK) return result;
        }
        /* 自动死亡可能已移除无残骸对象；移除后不能再推进其运动或坠落。 */
        if (!entry->present) continue;
        if (!(u->flags & RW_UNIT_ORDERABLE)) continue;
        u->motion.moved = 0;
        if (entry->terrain.ignore_time != 0.0f)
            entry->terrain.ignore_time = rw_approach_zero(entry->terrain.ignore_time, delta);
        if (u->flags & RW_UNIT_DEAD) {
            int32_t result=step_death_fall(world,(uint32_t)slot,delta,last_group);
            if (result!=RW_OK) return result;
            continue;
        }
        if ((u->flags & RW_UNIT_TRANSPORTED) || !(u->flags & RW_UNIT_ACTIVE)) {
            int32_t result=update_attachments_pending(world,entry,world->frame->time_ms);
            if (result != RW_OK) return result;
            continue;
        }
        /* 归零帧仍排除载具。仅在下一次有效更新清掉由卸载写入的排除项。 */
        if (entry->exclusion.carrier_id || entry->clear_exclusion) {
            entry->exclusion.remaining=rw_approach_zero(entry->exclusion.remaining,delta);
            u->excluded_id=entry->exclusion.carrier_id;
            entry->clear_exclusion=u->excluded_id && !entry->exclusion.remaining;
            if (!entry->exclusion.remaining) entry->exclusion.carrier_id=0;
        }
        int32_t result;
        if (u->flags&RW_UNIT_BUILDER) {
            /* 建造者每帧按当前位置读取地形。出厂的忽略阻挡时长只在生成时确定。 */
            int liquid;
            result=over_liquid(world,&u->motion,&liquid);
            if (result!=RW_OK) return result;
            u->motion.speed=liquid ? .6f : .8f;
            u->motion.turn_speed=liquid ? 1.7f : 3.8f;
        }
        if (entry->turret_runtime) {
            result=step_idle_turrets(entry,delta);
            if (result!=RW_OK) return result;
        }
        if (entry->driving && u->motion.turn_lock>0) u->motion.turn_lock=rw_approach_zero(u->motion.turn_lock,delta);
        rw_order_goal goal={0};
        int32_t moving=entry->order_control ? update_order(world,entry,delta,&goal,last_group) : 0;
        if (moving<0) return moving;
        /* 建造指令可能扩容，后续阶段须从新数组重新取得建造者。 */
        entry=&world->pending.entries[slot];
        u=&entry->unit;
        if (u->flags&RW_UNIT_BUILDER) {
            /* 目标阶段读取前一帧的持续工作位。首次进入姿态和离开姿态的帧都衰减预热。 */
            rw_builder_state *state=&entry->builder;
            /* 回收完成帧仍持有订单，已死亡的目标立即停止维持预热。 */
            uint32_t target_id=work_target(entry);
            int32_t slot_target=state->working && target_id ? find_slot(world,target_id) : -1;
            uint32_t sustaining=slot_target>=0 && !world->pending.entries[slot_target].health.dead;
            if (!state->sustaining || !sustaining) state->warmup=rw_approach_zero(state->warmup,1.3f*delta);
            state->sustaining=sustaining;
        }
        /* 原版在目标阶段之前处理回正与锁定，之后才递减装填计时并提交位移。 */
        if (u->flags & RW_UNIT_AUTO_TARGET) {
            result=step_targets(world,entry,delta);
            if (result!=RW_OK) return result;
        }
        if (entry->turret_runtime) for (uint32_t i=0; i<entry->turret_state_count; ++i) {
            rw_turret_runtime *r=&entry->turret_runtime[entry->turret_offset+i];
            if (r->reload_timer!=0.0f) r->reload_timer=rw_approach_zero(r->reload_timer,delta);
        }
        if (entry->incoming && entry->incoming->job->timing.readable) {
            /* 交付覆盖本帧早先的直达路线时同样回收。 */
            drop_route(world,slot,entry->route);
            entry->route = entry->incoming;
            entry->route_index = entry->route_cleared = 0;
            entry->incoming = NULL;
            if (entry->route->count == 1)
                entry->single_node_count = entry->single_node_count == 127 ? -128 : entry->single_node_count+1;
            world->frame->routes_changed = 1;
        }
        if (entry->driving) {
            result = entry->order_control ? drive_order(world,entry,delta,tick,moving ? &goal : NULL) :
                                            drive_route(world,entry,tick,delta,1,NULL,0);
            if (result != RW_OK) return result;
        }
        if (u->flags & RW_UNIT_CAN_MOVE) {
            int attached = (u->flags & RW_UNIT_ATTACHED) != 0;
            rw_vec2 candidate = {u->motion.x, u->motion.y};
            result = rw_motion_integrate(&u->motion, delta,
                                         attached || world->terrain_enabled ? &candidate : NULL, !entry->driving);
            if (result != RW_OK) return result;
            if (world->terrain_enabled && !attached && u->motion.moved) {
                int32_t type = entry->terrain.movement_type;
                if (!world->layers[type] && type != RW_MOVE_AIR) return RW_NOT_FOUND;
                result = rw_terrain_move(&world->config, world->layers[type], &entry->terrain,
                                         &u->motion, candidate, delta);
                if (result != RW_OK) return result;
            }
        } else {
            if (!entry->driving && u->motion.turn_lock > 0.0f)
                u->motion.turn_lock = rw_approach_zero(u->motion.turn_lock, delta);
            if (u->motion.push_x != 0.0f || u->motion.push_y != 0.0f) {
                u->motion.push_x = u->motion.push_y = 0.0f;
                u->motion.moved = 1;
            }
        }
        if (u->flags & RW_UNIT_REFRESH_POSITION) {
            u->flags &= ~(uint32_t)RW_UNIT_REFRESH_POSITION;
            u->motion.moved = 1;
        }
        result=update_attachments_pending(world,entry,world->frame->time_ms);
        if (result != RW_OK) return result;
        if (entry->income.kind) {
            if (entry->income.kind==RW_INCOME_EXTRACTOR_REINFORCED) {
                regenerate_reinforced_extractor(&entry->health,delta);
                if (!rw_valid_health(&entry->health)) return RW_INVALID;
            }
            result=step_factory(world,entry,delta);
            if (result!=RW_OK) return result;
            result=step_income(world,&world->pending.entries[slot],delta);
            if (result!=RW_OK) return result;
        }
    }
    int32_t result=step_projectiles(world,last_added,delta,last_group);
    if (result!=RW_OK) return result;
    uint32_t next=world->frame->next_shot, kept=world->frame->kept_shots;
    uint32_t deferred=shots->count-next;
    if (deferred && kept!=next) memmove(shots->items+shots->offset+kept,shots->items+shots->offset+next,
                                        (size_t)deferred*sizeof(*shots->items));
    shots->count=kept+deferred;
    return RW_OK;
}

int32_t rw_world_step(rw_world *world, float delta) {
    if (!world || world->callback_depth || !rw_finite_game_value(delta) || delta < 0.0f) return RW_INVALID;
    if (rw_check_float_environment() != RW_OK) return RW_FLOAT_ENV;
    begin_step(world);
    int32_t time_ms = rw_java_int((float)world->config.time_ms + delta * 16.666666f);
    int32_t tick = add_java_int(world->config.tick,1);
    rw_path_frame frame = {.tick=tick,.time_ms=time_ms,.initial_count=world->count,.initial_used=world->used};
    memcpy(frame.refresh_ticks,world->object_refresh_tick,sizeof(frame.refresh_ticks));
    memcpy(frame.clearance_changes,world->clearance_changes,sizeof(frame.clearance_changes));
    memcpy(frame.building_changes,world->building_changes,sizeof(frame.building_changes));
    world->frame = &frame;
    uint64_t last_group=world->last_group;
    int32_t result = step_units(world,delta,tick,&last_group);
    if (result == RW_OK) result = collide_pending(world,delta,time_ms,tick);
    if (result == RW_OK) result = process_events_pending(world);
    if (result==RW_OK) for (uint32_t i=0;i<world->account_count;++i) {
        rw_team_economy *account=&world->pending.accounts[i];
        rw_team_build_state *resources=&world->pending.build_resources[i];
        resources->timer+=delta;
        if (resources->timer>90) *resources=(rw_team_build_state){0};
        /* 预计扣款按已提交的更新次数过期，与 delta 无关。 */
        account->pending_ticks=add_java_int(account->pending_ticks,1);
        if (account->pending_ticks>1000 && account->pending_credits!=0.0) account->pending_credits=0.0;
    }
    world->frame = NULL;
    for (unsigned i=0; i<RW_MOVE_TYPE_COUNT; ++i) {
        if (!frame.old_layers[i]) continue;
        if (result == RW_OK) free(frame.old_layers[i]);
        else {
            free(world->layers[i]);
            world->layers[i] = frame.old_layers[i];
        }
    }
    if (result == RW_OK && frame.routes_changed) for (uint32_t i=0; i<world->used; ++i) {
        rw_world_entry *next = &world->pending.entries[i];
        rw_unit_route *r = next->route;
        if (r && r->job) {
            if (r->count) r->points[r->count-1] = route_point(world,next,r->count-1);
            rw_path_job_destroy(r->job);
            r->job = NULL;
        }
    }
    finish_entry_changes(world,result);
    if (result != RW_OK) {
        if (world->count!=frame.initial_count) {
            uint32_t end=world->used;
            if (frame.old_storage.current) {
                end=frame.old_storage.capacity;
                free_storage(replace_storage(world,frame.old_storage));
            }
            /* 丢弃的新槽可能随下一个无关事务换入 current，不能留下已释放的订单指针。 */
            memset(world->pending.entries+frame.initial_used,0,
                   (size_t)(end-frame.initial_used)*sizeof(*world->pending.entries));
            world->count=frame.initial_count;
            world->used=frame.initial_used;
            rebuild_index(world);
        }
        discard_event_changes(world);
        memcpy(world->object_refresh_tick,frame.refresh_ticks,sizeof(frame.refresh_ticks));
        memcpy(world->clearance_changes,frame.clearance_changes,sizeof(frame.clearance_changes));
        memcpy(world->building_changes,frame.building_changes,sizeof(frame.building_changes));
        return result;
    }
    world->last_group=last_group;
    commit_step(world,time_ms,tick);
    compact_active_order(world);
    if (frame.old_storage.current) {
        free_storage(frame.old_storage);
        collect_unreferenced(world,NULL);
    }
    finish_path_tick(world,delta);
    return RW_OK;
}

/*
 * 状态哈希只读取 current 银行。所有标量按 little-endian 编码，避免把 C 结构布局、
 * padding 或指针地址变成跨编译器的第二事实源；变量长度数组先写入元素数量。
 */
typedef struct rw_state_hasher { uint64_t value; } rw_state_hasher;

static void state_hash_byte(rw_state_hasher *hash, uint8_t value) {
    hash->value ^= value;
    hash->value *= UINT64_C(1099511628211);
}

static void state_hash_u32(rw_state_hasher *hash, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) state_hash_byte(hash, (uint8_t)(value >> (i * 8u)));
}

static void state_hash_u64(rw_state_hasher *hash, uint64_t value) {
    for (unsigned i = 0; i < 8; ++i) state_hash_byte(hash, (uint8_t)(value >> (i * 8u)));
}

static void state_hash_i16(rw_state_hasher *hash, int16_t value) {
    state_hash_byte(hash, (uint8_t)(uint16_t)value);
    state_hash_byte(hash, (uint8_t)((uint16_t)value >> 8));
}

static void state_hash_i32(rw_state_hasher *hash, int32_t value) {
    state_hash_u32(hash, (uint32_t)value);
}

static void state_hash_i64(rw_state_hasher *hash, int64_t value) {
    state_hash_u64(hash, (uint64_t)value);
}

static void state_hash_float(rw_state_hasher *hash, float value) {
    state_hash_u32(hash, rw_float_bits(value));
}

static void state_hash_double(rw_state_hasher *hash, double value) {
    uint64_t raw;
    memcpy(&raw,&value,sizeof(raw));
    state_hash_u64(hash,raw);
}

static void state_hash_bytes(rw_state_hasher *hash, const void *data, size_t count) {
    const uint8_t *bytes = (const uint8_t *)data;
    for (size_t i = 0; i < count; ++i) state_hash_byte(hash, bytes[i]);
}

static void state_hash_motion(rw_state_hasher *hash, const rw_motion *motion) {
    state_hash_float(hash, motion->x); state_hash_float(hash, motion->y);
    state_hash_float(hash, motion->vx); state_hash_float(hash, motion->vy);
    state_hash_float(hash, motion->push_x); state_hash_float(hash, motion->push_y);
    state_hash_float(hash, motion->heading); state_hash_float(hash, motion->target_heading);
    state_hash_float(hash, motion->angular_velocity); state_hash_float(hash, motion->throttle);
    state_hash_float(hash, motion->speed); state_hash_float(hash, motion->acceleration);
    state_hash_float(hash, motion->deceleration); state_hash_float(hash, motion->y_scale);
    state_hash_float(hash, motion->turn_speed); state_hash_float(hash, motion->turn_acceleration);
    state_hash_float(hash, motion->turn_lock);
    state_hash_u32(hash, motion->reversing); state_hash_u32(hash, motion->inertia);
    state_hash_u32(hash, motion->strafe); state_hash_u32(hash, motion->moved);
}

static void state_hash_unit(rw_state_hasher *hash, const rw_unit_state *unit) {
    state_hash_motion(hash, &unit->motion);
    state_hash_float(hash, unit->radius); state_hash_float(hash, unit->mass);
    state_hash_float(hash, unit->formation_age); state_hash_float(hash, unit->moving_time);
    state_hash_u32(hash, unit->id); state_hash_i32(hash, unit->team);
    state_hash_u32(hash, unit->excluded_id); state_hash_u32(hash, unit->leader_id);
    state_hash_u32(hash, unit->leader_priority); state_hash_i32(hash, unit->push_divisor);
    state_hash_u32(hash, unit->handles_collision); state_hash_u32(hash, unit->last_contact);
    state_hash_i32(hash, unit->last_contact_tick); state_hash_u32(hash, unit->flags);
    state_hash_i32(hash, unit->spawned_ms); state_hash_i32(hash, unit->next_query_ms);
    state_hash_u32(hash, unit->collision_dirty);
}

static void state_hash_neighbors(rw_state_hasher *hash, const rw_neighbors *neighbors) {
    state_hash_u32(hash, neighbors->count);
    for (unsigned i = 0; i < RW_NEIGHBOR_CAPACITY; ++i) state_hash_u32(hash, neighbors->ids[i]);
    for (unsigned i = 0; i < RW_NEIGHBOR_CAPACITY; ++i) state_hash_float(hash, neighbors->scores[i]);
}

static void state_hash_collision(rw_state_hasher *hash, const rw_collision_state *collision) {
    state_hash_neighbors(hash, &collision->neighbors);
    state_hash_i32(hash, collision->layer); state_hash_i32(hash, collision->cell_x);
    state_hash_i32(hash, collision->cell_y); state_hash_i32(hash, collision->cell_team);
}

static void state_hash_health(rw_state_hasher *hash, const rw_health_state *health) {
    state_hash_float(hash, health->health); state_hash_float(hash, health->max_health);
    state_hash_float(hash, health->shield); state_hash_float(hash, health->max_shield);
    state_hash_float(hash, health->shield_hit); state_hash_float(hash, health->shield_disabled);
    state_hash_float(hash, health->health_delta); state_hash_float(hash, health->build_progress);
    state_hash_i32(hash, health->last_damage_ms); state_hash_u32(hash, health->last_attacker_id);
    state_hash_u32(hash, health->dead);
}

static void state_hash_terrain(rw_state_hasher *hash, const rw_terrain_state *terrain) {
    state_hash_i32(hash, terrain->movement_type); state_hash_float(hash, terrain->ignore_time);
    state_hash_float(hash, terrain->blocked_time); state_hash_i32(hash, terrain->clear_steps);
}

static void state_hash_footprint(rw_state_hasher *hash, const rw_unit_footprint *footprint) {
    state_hash_i32(hash, footprint->kind); state_hash_float(hash, footprint->anchor_x);
    state_hash_float(hash, footprint->anchor_y);
    state_hash_i16(hash, footprint->movement.left); state_hash_i16(hash, footprint->movement.top);
    state_hash_i16(hash, footprint->movement.right); state_hash_i16(hash, footprint->movement.bottom);
    state_hash_i16(hash, footprint->placement.left); state_hash_i16(hash, footprint->placement.top);
    state_hash_i16(hash, footprint->placement.right); state_hash_i16(hash, footprint->placement.bottom);
}

static void state_hash_formation(rw_state_hasher *hash, const rw_formation_state *formation) {
    state_hash_u32(hash, formation->group_id); state_hash_u32(hash, formation->preferred_leader);
    state_hash_u32(hash, formation->slot_pending); state_hash_i32(hash, formation->size);
    state_hash_i32(hash, formation->updated_ms); state_hash_float(hash, formation->offset.x);
    state_hash_float(hash, formation->offset.y); state_hash_float(hash, formation->direction);
    state_hash_float(hash, formation->distance_sq); state_hash_float(hash, formation->follow_lag);
    state_hash_float(hash, formation->follow_idle); state_hash_float(hash, formation->last_node_age);
}

static void state_hash_driver(rw_state_hasher *hash, const rw_route_driver *driver) {
    state_hash_float(hash, driver->reverse_speed); state_hash_float(hash, driver->bearing_y_scale);
    state_hash_u32(hash, driver->align_first);
}

static void state_hash_listener(rw_state_hasher *hash, const rw_event_listener *listener) {
    state_hash_u32(hash, listener->event); state_hash_u32(hash, listener->action_flags);
    state_hash_u32(hash, listener->recursion_limit); state_hash_u32(hash, listener->message_target);
    state_hash_float(hash, listener->energy_add);
}

static void state_hash_job(rw_state_hasher *hash, const rw_path_job *job) {
    state_hash_float(hash, job->timing.initial); state_hash_float(hash, job->timing.remaining);
    state_hash_u32(hash, job->timing.released); state_hash_u32(hash, job->timing.readable);
    state_hash_u32(hash, job->count);
    for (uint32_t i = 0; i < job->count; ++i) {
        state_hash_i32(hash, job->points[i].x); state_hash_i32(hash, job->points[i].y);
    }
}

static void state_hash_job_list(rw_state_hasher *hash, const rw_path_job *job) {
    uint32_t count = 0;
    for (const rw_path_job *current = job; current; current = current->next) ++count;
    state_hash_u32(hash, count);
    for (const rw_path_job *current = job; current; current = current->next) state_hash_job(hash, current);
}

static void state_hash_route(rw_state_hasher *hash, const rw_unit_route *route) {
    state_hash_u32(hash, route != NULL);
    if (!route) return;
    state_hash_u32(hash, route->count); state_hash_u32(hash, route->truncated);
    for (uint32_t i = 0; i < route->count; ++i) {
        state_hash_float(hash, route->points[i].x); state_hash_float(hash, route->points[i].y);
    }
    state_hash_u32(hash, route->job != NULL);
    if (route->job) state_hash_job(hash, route->job);
}

static void state_hash_flight(rw_state_hasher *hash, const rw_projectile_flight *flight) {
    state_hash_float(hash,flight->target_speed); state_hash_float(hash,flight->acceleration);
    state_hash_float(hash,flight->move_height); state_hash_float(hash,flight->peak_height);
    state_hash_float(hash,flight->vertical_speed); state_hash_float(hash,flight->retarget_radius);
    state_hash_float(hash,flight->retarget_lead); state_hash_u32(hash,flight->flags);
}

static void state_hash_area(rw_state_hasher *hash, const rw_weapon_area *area) {
    state_hash_float(hash,area->damage); state_hash_float(hash,area->radius);
    state_hash_float(hash,area->minimum_radius); state_hash_float(hash,area->duration);
    state_hash_u32(hash,area->flags);
}

static void state_hash_entry(rw_state_hasher *hash, const rw_world_entry *entry) {
    state_hash_unit(hash, &entry->unit);
    state_hash_u64(hash,entry->creation_order);
    state_hash_i32(hash,entry->combat_stats.random_counter);
    state_hash_float(hash,entry->combat_stats.damage_dealt);
    state_hash_i32(hash,entry->combat_stats.kills);
    state_hash_float(hash,entry->combat_stats.health_delta_age);
    state_hash_u32(hash,entry->income.kind);
    state_hash_u32(hash,entry->income.level);
    state_hash_float(hash,entry->income.timer);
    state_hash_u32(hash,entry->factory.count);
    state_hash_float(hash,entry->factory.progress);
    state_hash_float(hash,entry->factory.item_progress);
    state_hash_u32(hash,entry->factory.has_rally);
    state_hash_float(hash,entry->factory.rally.x);
    state_hash_float(hash,entry->factory.rally.y);
    if (entry->income.level==3 && (entry->income.kind==RW_INCOME_EXTRACTOR_115 || extractor_variant(entry->income.kind))) {
        for (uint32_t i=0; i<entry->factory.count; ++i) state_hash_u32(hash,entry->extractor_targets[i]);
    }
    state_hash_u32(hash,entry->producer_id);
    state_hash_u32(hash,entry->build_cost);
    if (entry->unit.flags&RW_UNIT_BUILDER) {
        state_hash_float(hash,entry->builder.warmup);
        state_hash_u32(hash,entry->builder.working);
        state_hash_u32(hash,entry->builder.sustaining);
        state_hash_u32(hash,entry->builder.waiting_for_credits);
        state_hash_i32(hash,entry->build_failure_ms);
    }
    state_hash_u32(hash, entry->has_health);
    if (entry->has_health) state_hash_health(hash, &entry->health);
    state_hash_float(hash, entry->paid_build_progress);
    state_hash_u32(hash, entry->targets.attack_target_id);
    state_hash_u32(hash, entry->targets.turret_count);
    state_hash_u32(hash, entry->targets.stored_turret_count);
    for (uint32_t i = 0; i < entry->targets.stored_turret_count; ++i)
        state_hash_u32(hash, entry->turret_targets[i]);
    state_hash_u32(hash, entry->target_profile.attack_classes);
    state_hash_u32(hash, entry->target_profile.target_classes);
    state_hash_u32(hash, entry->target_profile.hostile_teams);
    state_hash_u32(hash, entry->target_profile.flags);
    state_hash_float(hash, entry->target_profile.attack_range);
    state_hash_u32(hash, entry->target_profile.attack_mode);
    state_hash_u32(hash, entry->turret_state_count);
    state_hash_u32(hash, entry->turret_runtime!=NULL);
    state_hash_u32(hash, entry->weapons!=NULL);
    state_hash_u32(hash, entry->ammo!=NULL);
    state_hash_u32(hash, entry->weapon_area!=NULL);
    for (uint32_t i = 0; i < entry->turret_state_count; ++i) {
        const rw_turret_state *state=&entry->turrets[entry->turret_offset+i];
        const rw_turret_motion *motion=&state->motion;
        state_hash_float(hash,motion->angle); state_hash_float(hash,motion->angular_velocity);
        state_hash_float(hash,motion->turn_speed); state_hash_float(hash,motion->turn_acceleration);
        state_hash_float(hash,motion->turn_deceleration);
        state_hash_float(hash,state->mount_x); state_hash_float(hash,state->mount_y);
        if (entry->turret_runtime) {
            const rw_turret_runtime *r=&entry->turret_runtime[entry->turret_offset+i];
            state_hash_float(hash,r->previous_angle); state_hash_float(hash,r->lock_timer);
            state_hash_float(hash,r->reload_timer); state_hash_float(hash,r->idle_offset);
            state_hash_float(hash,r->aim_x); state_hash_float(hash,r->aim_y);
            state_hash_float(hash,r->aim_tolerance); state_hash_float(hash,r->reload_delay);
            state_hash_float(hash,r->recoil_distance); state_hash_float(hash,r->recoil_out);
            state_hash_float(hash,r->recoil_return); state_hash_i32(hash,r->linked_turret);
            state_hash_u32(hash,r->flags);
        }
        if (entry->weapons) {
            const rw_weapon_state *weapon=&entry->weapons[entry->turret_offset+i];
            state_hash_float(hash,weapon->warmup); state_hash_float(hash,weapon->warmup_delay);
            state_hash_float(hash,weapon->warmup_decay); state_hash_float(hash,weapon->reload_extra);
            state_hash_float(hash,weapon->barrel_length); state_hash_float(hash,weapon->spread);
            state_hash_float(hash,weapon->projectile_speed); state_hash_float(hash,weapon->projectile_lifetime);
            state_hash_float(hash,weapon->damage); state_hash_u32(hash,weapon->flags);
        }
        if (entry->ammo) {
            const rw_weapon_ammo *ammo=&entry->ammo[i];
            state_hash_u32(hash,ammo->target_classes); state_hash_u32(hash,ammo->flags);
            state_hash_float(hash,ammo->speed); state_hash_float(hash,ammo->lifetime);
            state_hash_float(hash,ammo->damage); state_hash_flight(hash,&ammo->flight);
        }
        if (entry->weapon_area) state_hash_area(hash,&entry->weapon_area[i]);
    }
    state_hash_float(hash, entry->target_timer);
    state_hash_float(hash, entry->attack_timer);
    state_hash_u32(hash, entry->attachment.parent_id); state_hash_i32(hash, entry->attachment.slot);
    state_hash_i32(hash, entry->attachment.attached_ms);
    state_hash_u32(hash, entry->attachment.slot_count);
    state_hash_u32(hash, entry->attachment.stored_slot_count);
    state_hash_float(hash, entry->attachment.parent_heading);
    state_hash_u32(hash, entry->attachment.collidable_on_detach);
    for (uint32_t i = 0; i < entry->attachment.slot_count; ++i) {
        state_hash_u32(hash, entry->attachments[i].unit_id);
        state_hash_u32(hash, entry->attachments[i].keep_alive_when_parent_dies);
        state_hash_u32(hash, attachment_options(entry,i));
    }
    state_hash_u32(hash, entry->attachment_transforms != NULL);
    if (entry->attachment_transforms) for (uint32_t i = 0; i < entry->attachment.slot_count; ++i) {
        const rw_attachment_transform *transform = &entry->attachment_transforms[i];
        state_hash_float(hash, transform->x); state_hash_float(hash, transform->y);
        state_hash_float(hash, transform->height); state_hash_float(hash, transform->blend_duration_ms);
        state_hash_float(hash, transform->idle_dir); state_hash_float(hash, transform->idle_dir_reversing);
        state_hash_u32(hash, transform->rotate_with_parent); state_hash_u32(hash, transform->lock_rotation);
    }
    state_hash_u32(hash, entry->attachment_targets != NULL);
    if (entry->attachment_targets)
        for (uint32_t i = 0; i < entry->attachment.slot_count; ++i)
            state_hash_u32(hash, entry->attachment_targets[i]);
    state_hash_u32(hash, entry->attachment_cargo != NULL);
    if (entry->attachment_cargo)
        for (uint32_t i = 0; i < entry->attachment.slot_count; ++i)
            state_hash_u32(hash, entry->attachment_cargo[i]);
    state_hash_u32(hash, entry->cargo_count);
    for (uint32_t i = 0; i < entry->cargo_count; ++i) state_hash_u32(hash, entry->cargo[i]);
    state_hash_u32(hash, entry->transport_parent_id); state_hash_u32(hash, entry->transport_configured);
    const rw_transport_rules *rules=&entry->transport;
    state_hash_i32(hash, rules->capacity); state_hash_i32(hash, rules->slots_needed);
    state_hash_u32(hash, rules->flags); state_hash_u32(hash, rules->movement_mask);
    state_hash_u32(hash, rules->tag_count); state_hash_u32(hash, rules->accepted_tag_count);
    for (uint32_t i=0; i<rules->tag_count+rules->accepted_tag_count; ++i)
        state_hash_u32(hash, entry->transport_tags[i]);
    const rw_unload_rules *unload=&entry->unload;
    state_hash_float(hash, unload->offset_x); state_hash_float(hash, unload->offset_y);
    state_hash_float(hash, unload->angle); state_hash_float(hash, unload->height_offset);
    state_hash_u32(hash, unload->keep_height); state_hash_float(hash, unload->move_distance);
    state_hash_u32(hash, unload->keep_orders);
    state_hash_u32(hash, entry->exclusion.carrier_id); state_hash_float(hash, entry->exclusion.remaining);
    state_hash_u32(hash, entry->clear_exclusion);
    /* 只记录是否安装条件；具体实现和宿主 context 必须由宿主另外核对。 */
    state_hash_u32(hash, entry->cargo_condition != NULL);
    state_hash_float(hash, entry->height); state_hash_u32(hash, entry->has_fall);
    if (entry->has_fall) {
        state_hash_float(hash, entry->fall.velocity); state_hash_float(hash, entry->fall.acceleration);
        state_hash_float(hash, entry->fall.movement_lock); state_hash_u32(hash, entry->fall.keep_wreck);
        state_hash_u32(hash, entry->fall.landed); state_hash_u32(hash, entry->fall.finished);
    }
    state_hash_u32(hash, entry->events.type_id); state_hash_float(hash, entry->events.energy);
    state_hash_u32(hash, entry->events.listener_count);
    for (uint32_t i = 0; i < entry->events.listener_count; ++i)
        state_hash_listener(hash, &entry->listeners[i]);
    state_hash_collision(hash, &entry->collision);
    state_hash_terrain(hash, &entry->terrain); state_hash_footprint(hash, &entry->footprint);
    state_hash_formation(hash, &entry->formation);
    state_hash_route(hash, entry->route); state_hash_route(hash, entry->incoming);
    state_hash_float(hash, entry->path_target.x); state_hash_float(hash, entry->path_target.y);
    state_hash_driver(hash, &entry->driver);
    /* 已分配的空订单队列仍会影响 drive_route 的编队分支，保留这个逻辑标志。 */
    state_hash_u32(hash, entry->orders != NULL);
    state_hash_u32(hash, entry->order_count);
    for (uint32_t i = 0; i < entry->order_count; ++i) {
        uint32_t index = (entry->order_head + i) % RW_MOVE_QUEUE_CAPACITY;
        state_hash_float(hash, entry->orders[index].move.target.x);
        state_hash_float(hash, entry->orders[index].move.target.y);
        state_hash_u32(hash, entry->orders[index].move.path_flags);
        state_hash_u32(hash, entry->orders[index].target_id);
        state_hash_u32(hash, entry->orders[index].build_kind);
        state_hash_u32(hash, entry->orders[index].reclaim);
        state_hash_u64(hash, entry->order_groups[index].serial);
        state_hash_u32(hash, entry->order_groups[index].loose);
    }
    state_hash_u32(hash, entry->order_control); state_hash_float(hash, entry->order_elapsed);
    state_hash_float(hash, entry->near_time); state_hash_float(hash, entry->replan_delay);
    state_hash_u32(hash, entry->driving); state_hash_u32(hash, entry->route_index);
    state_hash_u32(hash, entry->route_cleared); state_hash_i32(hash, entry->single_node_count);
    state_hash_u32(hash, entry->listed); state_hash_u32(hash, entry->present);
    state_hash_u32(hash, entry->removed); state_hash_u32(hash, entry->team_registered);
    state_hash_u32(hash, entry->lifecycle_enabled); state_hash_u32(hash, entry->death_policy);
    state_hash_i64(hash, entry->death_ms);
}

uint32_t rw_world_state_hash_version(void) { return RW_WORLD_STATE_HASH_VERSION; }

static int state_hash_entry_order(const void *left, const void *right) {
    const rw_world_entry *a = *(const rw_world_entry *const *)left;
    const rw_world_entry *b = *(const rw_world_entry *const *)right;
    return (a->unit.id > b->unit.id) - (a->unit.id < b->unit.id);
}

int32_t rw_world_state_hash(const rw_world *world, uint32_t *hash_lo, uint32_t *hash_hi) {
    if (!world || world->callback_depth || world->frame || !hash_lo || !hash_hi ||
        rw_ranges_overlap(hash_lo, sizeof(*hash_lo), hash_hi, sizeof(*hash_hi))) return RW_INVALID;
    uint32_t retained = 0;
    for (uint32_t i = 0; i < world->used; ++i) retained += world->current.entries[i].unit.id != 0;
    if (retained && SIZE_MAX / retained < sizeof(rw_world_entry *)) return RW_ALLOCATION;
    const rw_world_entry **entries = retained ? malloc((size_t)retained * sizeof(*entries)) : NULL;
    if (retained && !entries) return RW_ALLOCATION;
    uint32_t index = 0;
    for (uint32_t i = 0; i < world->used; ++i)
        if (world->current.entries[i].unit.id) entries[index++] = &world->current.entries[i];
    /* 按稳定 ID 编码所有保留对象，包含只被候选/事件/货舱引用的移除对象；不编码槽号。 */
    if (retained > 1) qsort(entries, retained, sizeof(*entries), state_hash_entry_order);
    rw_state_hasher hash = {.value = UINT64_C(14695981039346656037)};
    state_hash_u32(&hash, RW_WORLD_STATE_HASH_VERSION);
    state_hash_u32(&hash, world->config.capacity);
    state_hash_i32(&hash, world->config.map_width); state_hash_i32(&hash, world->config.map_height);
    state_hash_i32(&hash, world->config.tile_width); state_hash_i32(&hash, world->config.tile_height);
    state_hash_i32(&hash, world->config.time_ms); state_hash_i32(&hash, world->config.tick);
    state_hash_u64(&hash, world->last_group);
    state_hash_u32(&hash, retained);
    for (uint32_t i = 0; i < retained; ++i) state_hash_entry(&hash, entries[i]);
    free(entries);
    state_hash_u32(&hash, world->count);
    for (uint32_t i = 0; i < world->count; ++i)
        state_hash_u32(&hash, world->current.entries[world->order[i]].unit.id);
    state_hash_u32(&hash, world->current.object_count);
    for (int32_t slot = world->current.object_head; slot >= 0;
         slot = world->current.entries[slot].object_next)
        state_hash_u32(&hash, world->current.entries[slot].unit.id);
    for (uint32_t cell = 0; cell < RW_GRID_CELLS; ++cell) {
        uint32_t count = 0;
        for (int32_t slot = world->current.heads[cell]; slot >= 0;
             slot = world->current.entries[slot].next) ++count;
        state_hash_u32(&hash, count);
        for (int32_t slot = world->current.heads[cell]; slot >= 0;
             slot = world->current.entries[slot].next)
            state_hash_u32(&hash, world->current.entries[slot].unit.id);
    }
    state_hash_u32(&hash, world->current.event_count);
    for (uint32_t i = 0; i < world->current.event_count; ++i) {
        const rw_queued_event *event = &world->current.events[i];
        state_hash_u32(&hash, event->receiver_id); state_hash_u32(&hash, event->source_id);
        state_hash_u32(&hash, event->type_id); state_hash_u32(&hash, event->listener_index);
        state_hash_listener(&hash, &event->listener);
    }
    state_hash_u32(&hash, world->terrain_enabled != 0);
    uint64_t tile_count = (uint64_t)world->config.map_width * (uint64_t)world->config.map_height;
    state_hash_u64(&hash, tile_count);
    for (int32_t type = 0; type < RW_MOVE_TYPE_COUNT; ++type) {
        state_hash_u32(&hash, world->layers[type] != NULL);
        if (world->layers[type]) for (size_t i = 0; i < (size_t)tile_count; ++i) {
            const rw_tile_cost *cell = &world->layers[type][i];
            state_hash_byte(&hash, (uint8_t)cell->terrain); state_hash_byte(&hash, (uint8_t)cell->building);
            state_hash_byte(&hash, (uint8_t)cell->object); state_hash_byte(&hash, (uint8_t)cell->clearance);
        }
        /* 连通区是静态 terrain 的惰性派生缓存；只读预热或失败寻路不应改变哈希。 */
        state_hash_i32(&hash, world->object_refresh_tick[type]);
        state_hash_u32(&hash, world->building_changes[type]);
        state_hash_u32(&hash, world->clearance_changes[type]);
    }
    state_hash_u32(&hash, world->ground_flags != NULL);
    if (world->ground_flags) state_hash_bytes(&hash, world->ground_flags, (size_t)tile_count);
    state_hash_job_list(&hash, world->waiting); state_hash_job_list(&hash, world->delivered);
    state_hash_i32(&hash,world->random_seed);
    state_hash_u64(&hash,world->current.last_created);
    state_hash_u32(&hash,world->current.last_unit_id);
    const rw_projectile_list *shots=&world->current.shots;
    state_hash_u32(&hash,shots->count);
    for (uint32_t i=0; i<shots->count; ++i) {
        const rw_projectile *shot=&shots->items[shots->offset+i];
        const rw_projectile_state *p=&shot->state;
        state_hash_u64(&hash,shot->creation_order);
        state_hash_u32(&hash,p->source_id); state_hash_u32(&hash,p->target_id);
        if (!p->target_id) {
            state_hash_float(&hash,shot->ground.x);
            state_hash_float(&hash,shot->ground.y);
        }
        state_hash_u32(&hash,p->turret_index);
        state_hash_float(&hash,p->x); state_hash_float(&hash,p->y); state_hash_float(&hash,p->height);
        state_hash_float(&hash,p->heading); state_hash_float(&hash,p->aim_x); state_hash_float(&hash,p->aim_y);
        state_hash_float(&hash,p->speed); state_hash_float(&hash,p->lifetime);
        state_hash_float(&hash,p->age); state_hash_float(&hash,p->damage);
        state_hash_flight(&hash,&shot->flight);
        const rw_projectile_area *area=&shot->area;
        state_hash_area(&hash,&area->definition);
        state_hash_float(&hash,area->remaining); state_hash_u32(&hash,area->exploded);
        state_hash_float(&hash,area->x); state_hash_float(&hash,area->y); state_hash_float(&hash,area->height);
        state_hash_u32(&hash,area->hit_count);
        const rw_area_hits *hits=&world->current.hits;
        for (uint32_t j=0;j<area->hit_count;++j)
            state_hash_u32(&hash,hits->items[hits->offset+shot->hit_offset+j]);
    }
    state_hash_float(&hash,world->income_multiplier);
    state_hash_u32(&hash,world->account_count);
    for (int32_t team=FIRST_TEAM;team<TEAM_LIMIT;++team) {
        int32_t slot=account_slot(world,team);
        if (slot<0) continue;
        const rw_team_economy *account=&world->current.accounts[slot];
        state_hash_i32(&hash,team);
        state_hash_double(&hash,account->credits); state_hash_double(&hash,account->pending_credits);
        state_hash_i32(&hash,account->pending_ticks); state_hash_i32(&hash,account->ai_difficulty);
        state_hash_u32(&hash,world->unit_limits[slot]);
        state_hash_float(&hash,world->current.build_resources[slot].timer);
        state_hash_u32(&hash,world->current.build_resources[slot].credits_short);
    }
    *hash_lo = (uint32_t)hash.value;
    *hash_hi = (uint32_t)(hash.value >> 32);
    return RW_OK;
}
