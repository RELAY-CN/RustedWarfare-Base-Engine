/* 注入真实重编队的逐次分配失败，验证死亡事务及资源释放。 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REQUIRE(expr) do { if (!(expr)) { fprintf(stderr,"%d: %s\n",__LINE__,#expr); abort(); } } while (0)

static size_t allocation_calls, fail_at, live_allocations;
static void *allocations[4096];
static void remember(void *p) {
    if (!p) return;
    for (size_t i=0;i<4096;++i) if (!allocations[i]) { allocations[i]=p; ++live_allocations; return; }
    abort();
}
static void *checked_malloc(size_t size) {
    if (++allocation_calls == fail_at) return NULL;
    void *p=malloc(size); remember(p); return p;
}
static void *checked_calloc(size_t count, size_t size) {
    if (++allocation_calls == fail_at) return NULL;
    void *p=calloc(count,size); remember(p); return p;
}
static void checked_free(void *p) {
    if (!p) return;
    for (size_t i=0;i<4096;++i) if (allocations[i]==p) { allocations[i]=NULL; --live_allocations; break; }
    free(p);
}
#define malloc checked_malloc
#define calloc checked_calloc
#define free checked_free
#include "../src/rw_world.c"
#include "../src/rw_formation.c"
#undef malloc
#undef calloc
#undef free

static rw_world *fixture(uint32_t policy, uint32_t *leader) {
    rw_world *w=NULL;
    rw_world_config config={6,32,32,20,20,-1,0};
    REQUIRE(RW_OK == rw_world_create(&config,&w));
    rw_tile_cost land[1024]={{0}};
    for (unsigned i=0;i<1024;++i) land[i].clearance=4;
    REQUIRE(RW_OK == rw_world_set_cost_layer(w,RW_MOVE_LAND,land,1024));
    for (uint32_t id=1;id<=6;++id) {
        rw_unit_state u={.id=id,.radius=8,.mass=100,
            .flags=RW_UNIT_ORDERABLE|RW_UNIT_MOBILE|RW_UNIT_CAN_MOVE|RW_UNIT_ACTIVE|RW_UNIT_COLLIDABLE,
            .motion={.x=100+20*(float)id,.y=120,.speed=1.5f,.y_scale=1,.turn_speed=4,.acceleration=.12f}};
        rw_health_state h={.health=100,.max_health=100,.build_progress=1};
        REQUIRE(RW_OK == rw_world_add(w,&u));
        REQUIRE(RW_OK == rw_world_set_health(w,id,&h));
        REQUIRE(RW_OK == rw_world_enable_lifecycle(w,id,policy,1));
        rw_unit_path_options options={0};
        REQUIRE(RW_OK == rw_world_plan_unit_path(w,id,(rw_vec2){450,300},&options));
        options.flags=RW_PATH_LOCKSTEP;
        REQUIRE(RW_OK == rw_world_queue_unit_path(w,id,(rw_vec2){550,450},&options));
    }
    for (uint32_t id=1;id<=6;++id) {
        rw_target_state targets={id%6+1,2,3};
        uint32_t refs[]={id%6+1,(id+1)%6+1,id};
        REQUIRE(RW_OK == rw_world_set_targets(w,id,&targets,refs));
    }
    const uint32_t ids[]={1,2,3,4,5,6};
    rw_move_order order={{475,325},RW_PATH_LOCKSTEP};
    REQUIRE(RW_OK == rw_world_command_move(w,ids,6,&order,0));
    REQUIRE(RW_OK == rw_world_collide(w,0,-1,0));
    *leader=0;
    for (uint32_t i=0;i<6;++i) if (w->current.entries[i].unit.leader_priority)
        *leader=w->current.entries[i].unit.id;
    REQUIRE(*leader);
    return w;
}

int main(void) {
    unsigned failures=0;
    for (unsigned mode=0;mode<4;++mode) for (size_t nth=1;;++nth) {
        fail_at=0;
        uint32_t leader;
        rw_world *w=fixture(mode&1 ? RW_DEATH_KEEP_WRECK : 0,&leader);
        rw_world_entry before[6];
        uint32_t targets_before[6][3];
        uint32_t order_before[6];
        int32_t heads[RW_GRID_CELLS],tails[RW_GRID_CELLS];
        memcpy(before,w->current.entries,sizeof(before));
        for (unsigned i=0;i<6;++i) memcpy(targets_before[i],before[i].turret_targets,sizeof(targets_before[i]));
        memcpy(order_before,w->order,sizeof(order_before));
        memcpy(heads,w->current.heads,sizeof(heads));
        memcpy(tails,w->current.tails,sizeof(tails));
        int32_t object_head=w->current.object_head,object_tail=w->current.object_tail;
        uint64_t group=w->last_group;
        size_t initial_live=live_allocations;
        allocation_calls=0; fail_at=nth;
        rw_damage_result damage={99,7},unchanged=damage;
        int32_t result=mode&2 ? rw_world_damage(w,leader,101,NULL,1,&damage) : rw_world_kill(w,leader);
        fail_at=0;
        if (result==RW_ALLOCATION) {
            REQUIRE(initial_live==live_allocations && group==w->last_group);
            REQUIRE(!memcmp(before,w->current.entries,sizeof(before)));
            for (unsigned i=0;i<6;++i)
                REQUIRE(!memcmp(targets_before[i],w->current.entries[i].turret_targets,sizeof(targets_before[i])));
            REQUIRE(!memcmp(order_before,w->order,sizeof(order_before)));
            REQUIRE(!memcmp(heads,w->current.heads,sizeof(heads)) && !memcmp(tails,w->current.tails,sizeof(tails)));
            REQUIRE(w->count==6 && w->current.object_count==6);
            REQUIRE(w->current.object_head==object_head && w->current.object_tail==object_tail);
            REQUIRE(!memcmp(&unchanged,&damage,sizeof(damage)));
            ++failures;
            REQUIRE(RW_OK == rw_world_damage(w,leader,101,NULL,1,&damage));
        } else REQUIRE(RW_OK == result);
        rw_object_state state;
        REQUIRE(RW_OK == rw_world_get_object(w,leader,&state));
        REQUIRE(!state.lifecycle.listed && state.health.dead && !state.move.count && !state.path.count);
        REQUIRE(state.path.pending && !state.collision.neighbors.count);
        rw_target_state targets;
        uint32_t refs[3];
        REQUIRE(RW_OK == rw_world_get_targets(w,leader,&targets,refs,3));
        REQUIRE(!targets.attack_target_id && !refs[0] && !refs[1] && refs[2]==leader);
        REQUIRE(5 == rw_world_count(w));
        REQUIRE((mode&1 ? 6u : 5u) == rw_world_object_count(w));
        rw_world_destroy(w);
        REQUIRE(!live_allocations);
        if (result==RW_OK) break;
    }
    REQUIRE(failures>0);
    uint32_t leader;
    rw_world *w=fixture(RW_DEATH_KEEP_WRECK,&leader);
    rw_target_state replacement={1,1,2},actual;
    uint32_t refs[]={1,2},original[3],after[3];
    REQUIRE(RW_OK == rw_world_get_targets(w,leader,&actual,original,3));
    rw_target_state before=actual;
    size_t initial_live=live_allocations;
    allocation_calls=0; fail_at=1;
    REQUIRE(RW_ALLOCATION == rw_world_set_targets(w,leader,&replacement,refs));
    fail_at=0;
    REQUIRE(initial_live==live_allocations);
    REQUIRE(RW_OK == rw_world_get_targets(w,leader,&actual,after,3));
    REQUIRE(!memcmp(&before,&actual,sizeof(before)) && !memcmp(original,after,sizeof(original)));
    rw_world_destroy(w);
    REQUIRE(!live_allocations);
    printf("Lifecycle allocation rollback: %u injected failures, 4 scenarios, no partial state or retained allocations\n",failures);
    puts("Target replacement allocation rollback passed");
    return 0;
}
