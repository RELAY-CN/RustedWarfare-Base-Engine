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

static uint64_t checked_hash(rw_world *w) {
    uint32_t low,high;
    REQUIRE(RW_OK == rw_world_state_hash(w,&low,&high));
    return ((uint64_t)high << 32) | low;
}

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

static int32_t attachment_operation(rw_world *w, unsigned mode, uint32_t root, rw_damage_result *damage) {
    if (mode==0) return rw_world_kill(w,root);
    if (mode==1) return rw_world_damage(w,root,101,NULL,0,damage);
    if (mode==2) return rw_world_remove(w,root);
    if (mode==4) return rw_world_remove_object(w,root);
    return rw_world_detach(w,root);
}

static void attachment_rollback(void) {
    unsigned failures=0;
    for (unsigned mode=0;mode<5;++mode) for (size_t nth=1;;++nth) {
        uint32_t root;
        fail_at=0;
        rw_world *w=fixture(RW_DEATH_KEEP_WRECK|RW_DEATH_CLEAR_COLLIDABLE|
            RW_DEATH_CLEAR_CARGO|RW_DEATH_KILL_CARGO,&root);
        uint32_t outer=root%6+1,nested=(root+1)%6+1,leaf=(root+2)%6+1,survivor=(root+3)%6+1;
        uint32_t keep[]={1,0,0};
        rw_event_listener listeners[]={
            {RW_EVENT_DESTROYED,RW_EVENT_ADD_ENERGY,1,RW_MESSAGE_SELF,7},
            {RW_EVENT_ATTACHMENT_REMOVED,RW_EVENT_ADD_ENERGY,1,RW_MESSAGE_SELF,1},
            {RW_EVENT_NEW_MESSAGE,RW_EVENT_ADD_ENERGY,1,RW_MESSAGE_NONE,2}};
        rw_event_state events={1,0,3};
        rw_attachment_transform transforms[3]={{.y=10},{.height=5},{.blend_duration_ms=500}};
        for (uint32_t id=1;id<=6;++id) {
            REQUIRE(RW_OK == rw_world_configure_attachments(w,id,keep,3,1));
            REQUIRE(RW_OK == rw_world_set_attachment_transforms(w,id,transforms,3));
            uint32_t target_rules[]={1,2,3};
            REQUIRE(RW_OK == rw_world_set_attachment_targets(w,id,target_rules,3));
            REQUIRE(RW_OK == rw_world_set_events(w,id,&events,listeners));
        }
        REQUIRE(RW_OK == rw_world_emit_event(w,root,RW_EVENT_NEW_MESSAGE,outer));
        rw_queued_event queued;
        REQUIRE(RW_OK == rw_world_event_at(w,0,&queued));
        REQUIRE(RW_OK == rw_world_attach(w,outer,root,2));
        REQUIRE(RW_OK == rw_world_attach(w,root,nested,2));
        REQUIRE(RW_OK == rw_world_attach(w,nested,leaf,2));
        REQUIRE(RW_OK == rw_world_attach(w,root,survivor,0));
        REQUIRE(RW_OK == rw_world_set_cargo(w,outer,&root,1));
        uint32_t passenger=(root+4)%6+1;
        REQUIRE(RW_OK == rw_world_set_cargo(w,root,(uint32_t[]){nested,survivor,passenger},3));
        REQUIRE(RW_OK == rw_world_set_transport_parent(w,passenger,root));
        REQUIRE(RW_OK == rw_world_set_cargo(w,nested,&leaf,1));
        rw_world_entry before[6];
        rw_attachment_slot slots[6][3];
        uint32_t targets[6][3],order[6],cargo[6][3];
        memcpy(before,w->current.entries,sizeof(before));
        memcpy(order,w->order,sizeof(order));
        for (unsigned i=0;i<6;++i) {
            memcpy(slots[i],before[i].attachments,sizeof(slots[i]));
            memcpy(targets[i],before[i].turret_targets,sizeof(targets[i]));
            if (before[i].cargo_count) memcpy(cargo[i],before[i].cargo,before[i].cargo_count*sizeof(uint32_t));
        }
        size_t live=live_allocations;
        uint64_t group=w->last_group;
        uint64_t hash_before=checked_hash(w);
        rw_damage_result damage={99,7},old_damage=damage;
        allocation_calls=0; fail_at=nth;
        int32_t result=attachment_operation(w,mode,root,&damage);
        fail_at=0;
        if (result==RW_ALLOCATION) {
            ++failures;
            REQUIRE(hash_before == checked_hash(w));
            REQUIRE(live==live_allocations && group==w->last_group);
            REQUIRE(!memcmp(before,w->current.entries,sizeof(before)));
            REQUIRE(!memcmp(order,w->order,sizeof(order)));
            REQUIRE(!memcmp(&damage,&old_damage,sizeof(damage)));
            REQUIRE(w->count==6 && w->current.object_count==6);
            REQUIRE(1 == rw_world_event_count(w));
            REQUIRE(!memcmp(&queued,w->current.events,sizeof(queued)));
            for (unsigned i=0;i<6;++i) {
                REQUIRE(!memcmp(slots[i],w->current.entries[i].attachments,sizeof(slots[i])));
                REQUIRE(!memcmp(targets[i],w->current.entries[i].turret_targets,sizeof(targets[i])));
                if (before[i].cargo_count)
                    REQUIRE(!memcmp(cargo[i],w->current.entries[i].cargo,before[i].cargo_count*sizeof(uint32_t)));
            }
            REQUIRE(RW_OK == attachment_operation(w,mode,root,&damage));
        } else REQUIRE(RW_OK == result);
        rw_object_state object;
        REQUIRE(RW_OK == rw_world_get_object(w,leaf,&object));
        REQUIRE(mode==3 ? object.lifecycle.listed : object.lifecycle.removed);
        REQUIRE(RW_OK == rw_world_get_object(w,survivor,&object));
        REQUIRE(object.lifecycle.listed && !object.health.dead);
        REQUIRE(RW_OK == rw_world_get_object(w,passenger,&object));
        REQUIRE(!object.health.dead && object.lifecycle.listed);
        REQUIRE(object.health.health==((mode==0 || mode==1 || mode==4) ? -1.0f:100.0f));
        uint32_t carrier;
        REQUIRE(RW_OK == rw_world_get_transport_parent(w,passenger,&carrier));
        REQUIRE(carrier==((mode==0 || mode==1 || mode==4) ? 0:root));
        REQUIRE(rw_world_event_count(w)>1);
        REQUIRE(RW_OK == rw_world_process_events(w));
        REQUIRE(0 == rw_world_event_count(w));
        rw_world_destroy(w);
        REQUIRE(!live_allocations);
        if (result==RW_OK) break;
    }
    REQUIRE(failures>=10);
    printf("Attachment allocation rollback: %u injected failures, kill/damage/remove/detach, no retained allocations\n",failures);
}

static void cargo_rollback(void) {
    unsigned failures=0, unload_failures=0;
    for (unsigned mode=0; mode<13; ++mode) for (size_t nth=1;; ++nth) {
        fail_at=0;
        rw_world *w=NULL;
        rw_world_config cfg={3,32,32,20,20,123,0};
        REQUIRE(RW_OK == rw_world_create(&cfg,&w));
        for (uint32_t id=1; id<=3; ++id) {
            rw_unit_state u={.id=id,.mass=100,.radius=5,.flags=RW_UNIT_ORDERABLE|RW_UNIT_ACTIVE,
                .team=mode==6 && id==1 ? -1 : (int32_t)id,
                .motion={.x=100,.y=100,.y_scale=1}};
            rw_health_state h={.health=100,.max_health=100,.build_progress=1};
            REQUIRE(RW_OK == rw_world_add(w,&u));
            REQUIRE(RW_OK == rw_world_set_health(w,id,&h));
            REQUIRE(RW_OK == rw_world_enable_lifecycle(w,id,1,0));
        }
        uint32_t keep[]={1,1}, cargo[]={3,2}, flags[]={1,1};
        REQUIRE(RW_OK == rw_world_configure_attachments(w,1,keep,2,1));
        REQUIRE(RW_OK == rw_world_set_attachment_cargo(w,1,flags,2));
        REQUIRE(RW_OK == rw_world_set_cargo(w,1,cargo,2));
        REQUIRE(RW_OK == rw_world_set_transport_parent(w,2,1));
        REQUIRE(RW_OK == rw_world_set_transport_parent(w,3,1));
        rw_event_listener listener={RW_EVENT_NEW_MESSAGE,RW_EVENT_ADD_ENERGY,1,0,2};
        rw_event_state events={1,0,1};
        REQUIRE(RW_OK == rw_world_set_events(w,1,&events,&listener));
        REQUIRE(RW_OK == rw_world_emit_event(w,1,RW_EVENT_NEW_MESSAGE,0));
        rw_transport_rules rules={.capacity=3,.slots_needed=1,.tag_count=1};
        if (mode==6) rules.flags=RW_TRANSPORT_ALLOW_NEUTRAL|RW_TRANSPORT_ADOPT_TEAM;
        if (mode==9) {
            rules.flags=RW_TRANSPORT_NEUTRAL_WHEN_EMPTY;
            REQUIRE(RW_OK == rw_world_set_cargo(w,1,cargo,1));
            REQUIRE(RW_OK == rw_world_attach(w,1,3,0));
            listener.event=RW_EVENT_TEAM_CHANGED;
            REQUIRE(RW_OK == rw_world_set_events(w,3,&events,&listener));
        }
        REQUIRE(RW_OK == rw_world_set_transport_rules(w,1,&rules,(uint32_t[]){7}));
        if (mode==12) {
            REQUIRE(RW_OK == rw_world_set_cargo(w,1,cargo,1));
            REQUIRE(RW_OK == rw_world_set_unload_rules(w,1,&(rw_unload_rules){.offset_y=10000}));
        }
        if (mode==10 || mode==11) {
            REQUIRE(RW_OK == rw_world_attach(w,1,2,0));
            REQUIRE(RW_OK == rw_world_queue_move(w,2,&(rw_move_order){{17,31},0}));
        }
        if ((mode>=4 && mode<=6) || mode==10 || mode==11) {
            int leaving=mode==5 || mode>=10;
            /* 父事件恰好填满初始队列，再让子事件触发扩容。 */
            rw_event_listener batch[7]={0};
            for (size_t i=0; i<7; ++i)
                batch[i].event=leaving ? RW_EVENT_TRANSPORT_UNLOADED_OR_REMOVED:RW_EVENT_TRANSPORTING_NEW_UNIT;
            events.listener_count=7;
            REQUIRE(RW_OK == rw_world_set_events(w,1,&events,batch));
            events.listener_count=1;
            listener.event=leaving ? RW_EVENT_LEFT_TRANSPORT:RW_EVENT_ENTERED_TRANSPORT;
            REQUIRE(RW_OK == rw_world_set_events(w,2,&events,&listener));
            if (!leaving) REQUIRE(RW_OK == rw_world_set_transport_parent(w,2,0));
        }
        uint32_t loaded=99;
        uint64_t hash_before=checked_hash(w);
        rw_world_entry before[3];
        memcpy(before,w->current.entries,sizeof(before));
        rw_attachment_slot slots[2];
        memcpy(slots,before[0].attachments,sizeof(slots));
        rw_queued_event queued=w->current.events[0];
        size_t live=live_allocations;
        allocation_calls=0; fail_at=nth;
        int32_t result=mode==0 ? rw_world_set_cargo(w,1,cargo,1) :
            mode==1 ? rw_world_set_attachment_cargo(w,1,flags,2) :
            mode==2 ? rw_world_update_attachments(w,1) : mode==3 ? rw_world_step(w,1) :
            mode==4 ? rw_world_load_cargo_unchecked(w,1,2) : mode==5 ? rw_world_remove_cargo(w,1,2) :
            mode==6 ? rw_world_try_load_cargo(w,1,2,0,&loaded) :
            mode==7 ? rw_world_set_transport_rules(w,1,&rules,(uint32_t[]){8}) :
            mode==8 ? rw_world_set_attachment_keep_team(w,1,flags,2) :
            mode==9 ? rw_world_detach(w,3) : mode==10 ? rw_world_unload_last_cargo(w,1,1,&loaded) :
            mode==11 ? rw_world_unload_cargo(w,1,3,1,0,&loaded) : rw_world_unload_cargo(w,1,2,0,0,&loaded);
        fail_at=0;
        if (result==RW_ALLOCATION) {
            ++failures;
            REQUIRE(live==live_allocations && !memcmp(before,w->current.entries,sizeof(before)));
            REQUIRE(!memcmp(cargo,w->current.entries[0].cargo,before[0].cargo_count*sizeof(*cargo)));
            REQUIRE(!memcmp(slots,w->current.entries[0].attachments,sizeof(slots)));
            REQUIRE(!memcmp(&queued,w->current.events,sizeof(queued)));
            REQUIRE(w->config.time_ms==123 && w->config.tick==0 && w->current.event_count==1);
            if (mode>=10) ++unload_failures;
            REQUIRE(loaded==99 && hash_before==checked_hash(w));
            REQUIRE(RW_OK == rw_world_step(w,1));
        } else {
            REQUIRE(RW_OK == result);
            if (mode==6 || mode==10 || mode==11) REQUIRE(loaded==1);
            if (mode==12) REQUIRE(!loaded);
        }
        rw_world_destroy(w);
        REQUIRE(!live_allocations);
        if (result==RW_OK) break;
    }
    REQUIRE(failures>=25 && unload_failures>=7);
    printf("Cargo allocation rollback: %u injected failures, set/rules/update/step/load/remove/unload, no retained allocations\n",failures);
}

static void cargo_invalid_reference(void) {
    rw_world *w=NULL;
    rw_world_config config={2,32,32,20,20,0,0};
    REQUIRE(RW_OK == rw_world_create(&config,&w));
    for (uint32_t id=1; id<=2; ++id) {
        rw_unit_state unit={.id=id,.radius=5,.mass=100,
            .flags=RW_UNIT_ORDERABLE|RW_UNIT_ACTIVE,
            .motion={.x=100,.y=100,.y_scale=1}};
        rw_health_state health={.health=100,.max_health=100,.build_progress=1};
        REQUIRE(RW_OK == rw_world_add(w,&unit));
        REQUIRE(RW_OK == rw_world_set_health(w,id,&health));
        REQUIRE(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK,0));
    }
    REQUIRE(RW_OK == rw_world_set_cargo(w,1,(uint32_t[]){2},1));
    /* 仅模拟事务级联删除留下的失效快照，公开 setter 本身会拒绝该 ID。 */
    w->current.entries[0].cargo[0]=99;
    int32_t used=17;
    REQUIRE(RW_NOT_FOUND == rw_world_cargo_slots_used(w,1,&used) && used==17);
    REQUIRE(RW_NOT_FOUND == rw_world_clear_cargo(w,1,0));
    w->current.entries[0].unit.team=-1;
    rw_transport_rules rules={.flags=RW_TRANSPORT_ADOPT_TEAM};
    REQUIRE(RW_OK == rw_world_set_transport_rules(w,1,&rules,NULL));
    uint64_t before=checked_hash(w);
    REQUIRE(RW_NOT_FOUND == rw_world_load_cargo_unchecked(w,1,2));
    REQUIRE(before==checked_hash(w));
    uint32_t count=0, id=0;
    REQUIRE(RW_CAPACITY == rw_world_get_cargo(w,1,&count,NULL,0) && count==1);
    REQUIRE(RW_OK == rw_world_get_cargo(w,1,&count,&id,1) && id==99);
    rw_world_destroy(w);
    REQUIRE(!live_allocations);
    puts("Cargo invalid references return not found without dereference or partial commit");
}

static int32_t event_operation(rw_world *w, unsigned mode) {
    if (mode==0) {
        rw_event_state state={2,9,1};
        rw_event_listener listener={RW_EVENT_NEW_MESSAGE,RW_EVENT_ADD_ENERGY,0,RW_MESSAGE_NONE,4};
        return rw_world_set_events(w,1,&state,&listener);
    }
    if (mode==1) return rw_world_emit_event(w,1,RW_EVENT_NEW_MESSAGE,2);
    if (mode==2) return rw_world_process_events(w);
    return rw_world_step(w,1);
}

static void event_rollback(void) {
    unsigned failures=0;
    /* 两个监听器产生下一轮消息，覆盖已更新能量后的队列扩容失败及整帧回滚。 */
    for (unsigned mode=0;mode<4;++mode) for (size_t nth=1;;++nth) {
        fail_at=0;
        rw_world *w=NULL;
        rw_world_config config={2,32,32,20,20,0,0};
        REQUIRE(RW_OK == rw_world_create(&config,&w));
        for (uint32_t id=1;id<=2;++id) {
            rw_unit_state unit={.id=id,.radius=8,.mass=100,
                .flags=RW_UNIT_ORDERABLE|RW_UNIT_ACTIVE|RW_UNIT_MOBILE|RW_UNIT_CAN_MOVE,
                .motion={.x=100+20*(float)id,.y=100,.y_scale=1,.vx=1}};
            rw_health_state health={.health=100,.max_health=100,.build_progress=1};
            REQUIRE(RW_OK == rw_world_add(w,&unit));
            REQUIRE(RW_OK == rw_world_set_health(w,id,&health));
            REQUIRE(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK,0));
        }
        rw_event_listener listeners[]={
            {RW_EVENT_NEW_MESSAGE,RW_EVENT_ADD_ENERGY,1,RW_MESSAGE_SELF,1},
            {RW_EVENT_NEW_MESSAGE,RW_EVENT_ADD_ENERGY,1,RW_MESSAGE_SELF,2}};
        rw_event_state state={1,5,2};
        REQUIRE(RW_OK == rw_world_set_events(w,1,&state,listeners));
        REQUIRE(RW_OK == rw_world_emit_event(w,1,RW_EVENT_NEW_MESSAGE,2));
        REQUIRE(RW_OK == rw_world_emit_event(w,1,RW_EVENT_NEW_MESSAGE,2));
        rw_world_entry before[2];
        rw_queued_event queued[4];
        memcpy(before,w->current.entries,sizeof(before));
        memcpy(queued,w->current.events,sizeof(queued));
        size_t live=live_allocations;
        allocation_calls=0; fail_at=nth;
        int32_t result=event_operation(w,mode);
        fail_at=0;
        if (result==RW_ALLOCATION) {
            ++failures;
            REQUIRE(live==live_allocations);
            REQUIRE(!memcmp(before,w->current.entries,sizeof(before)));
            REQUIRE(4 == rw_world_event_count(w));
            REQUIRE(!memcmp(queued,w->current.events,sizeof(queued)));
            REQUIRE(!memcmp(listeners,w->current.entries[0].listeners,sizeof(listeners)));
            REQUIRE(w->config.time_ms==0 && w->config.tick==0);
            REQUIRE(RW_OK == event_operation(w,mode));
        } else REQUIRE(RW_OK == result);
        rw_event_listener actual[2];
        REQUIRE(RW_OK == rw_world_get_events(w,1,&state,actual,2));
        REQUIRE((mode==0 ? 9.f : mode==1 ? 5.f : 23.f) == state.energy);
        REQUIRE((mode==0 ? 4u : mode==1 ? 6u : 0u) == rw_world_event_count(w));
        if (mode==3) REQUIRE(w->current.entries[0].unit.motion.x>before[0].unit.motion.x);
        rw_world_destroy(w);
        REQUIRE(!live_allocations);
        if (result==RW_OK) break;
    }
    REQUIRE(failures>=8);
    printf("Event allocation rollback: %u injected failures, replace/emit/process/step, no partial state or retained allocations\n",failures);
}

static void fall_rollback(void) {
    unsigned failures=0;
    for (unsigned building=0; building<2; ++building) for (size_t nth=1;;++nth) {
        fail_at=0;
        uint32_t leader;
        rw_world *w=fixture(RW_DEATH_KEEP_WRECK|RW_DEATH_CLEAR_CARGO|
            RW_DEATH_KILL_CARGO|RW_DEATH_DEFER_CARGO,&leader);
        if (building) {
            /* 内部夹具保留路线和编队，用来在通知占位后继续触发真实分配。 */
            w->current.entries[0].footprint=(rw_unit_footprint){.kind=RW_FOOTPRINT_BUILDING,.movement={-1,-1,1,1}};
            w->current.entries[0].death_policy=RW_DEATH_BUILDING|RW_DEATH_KEEP_WRECK;
            w->current.entries[0].unit.flags &= ~(uint32_t)(RW_UNIT_MOBILE|RW_UNIT_CAN_MOVE);
            w->current.entries[0].health.health=-1;
            REQUIRE(RW_OK == rw_world_rebuild_buildings(w));
        } else {
            REQUIRE(RW_OK == rw_world_set_cargo(w,1,(uint32_t[]){2,3},2));
            REQUIRE(RW_OK == rw_world_set_transport_parent(w,2,1));
            REQUIRE(RW_OK == rw_world_set_transport_parent(w,3,1));
            rw_death_fall_state fall={.acceleration=.06f};
            REQUIRE(RW_OK == rw_world_set_death_fall(w,1,&fall));
            REQUIRE(RW_OK == rw_world_kill(w,1));
        }
        rw_world_entry before[6]; memcpy(before,w->current.entries,sizeof(before));
        rw_tile_cost land[1024]; memcpy(land,w->layers[RW_MOVE_LAND],sizeof(land));
        rw_world_config config=w->config;
        uint32_t count=w->count, object_count=w->current.object_count;
        uint64_t group=w->last_group;
        size_t initial=live_allocations;
        allocation_calls=0; fail_at=nth;
        int32_t result=rw_world_step(w,0);
        fail_at=0;
        if (result==RW_ALLOCATION) {
            REQUIRE(initial==live_allocations && group==w->last_group);
            REQUIRE(count==w->count && object_count==w->current.object_count);
            REQUIRE(!memcmp(&config,&w->config,sizeof(config)));
            REQUIRE(!memcmp(before,w->current.entries,sizeof(before)));
            REQUIRE(!memcmp(land,w->layers[RW_MOVE_LAND],sizeof(land)));
            REQUIRE(!w->building_changes[RW_MOVE_LAND] && !w->clearance_changes[RW_MOVE_LAND]);
            ++failures;
            REQUIRE(RW_OK == rw_world_step(w,0));
        } else REQUIRE(RW_OK == result);
        REQUIRE(w->current.entries[0].health.dead);
        if (!building) {
            REQUIRE(w->current.entries[0].removed && w->current.entries[0].fall.landed);
            REQUIRE(w->current.entries[1].health.dead && w->current.entries[2].health.dead);
        }
        rw_world_destroy(w);
        REQUIRE(!live_allocations);
        if (result==RW_OK) break;
    }
    REQUIRE(failures>2);
    printf("Fall/frame death rollback: %u injected failures, no partial state or retained allocations\n",failures);
}

static void frame_route_death(void) {
    unsigned failures=0;
    for (unsigned route_kind=0; route_kind<3; ++route_kind) for (size_t nth=1;;++nth) {
    fail_at=0;
    rw_world *w=NULL;
    rw_world_config config={2,16,16,20,20,0,0};
    REQUIRE(RW_OK == rw_world_create(&config,&w));
    rw_tile_cost land[256]={{0}};
    for (unsigned i=0;i<256;++i) land[i].clearance=4;
    REQUIRE(RW_OK == rw_world_set_cost_layer(w,RW_MOVE_LAND,land,256));
    for (uint32_t id=1;id<=2;++id) {
        rw_unit_state unit={.id=id,.radius=1,.mass=1,
            .flags=RW_UNIT_MOBILE|RW_UNIT_ORDERABLE|RW_UNIT_CAN_MOVE|RW_UNIT_ACTIVE,
            .motion={.x=50,.y=50,.speed=1,.y_scale=1,.turn_speed=4,.acceleration=.1f}};
        rw_health_state health={.health=id==1 ? 100.0f:-1.0f,.max_health=100,.build_progress=1};
        REQUIRE(RW_OK == rw_world_add(w,&unit));
        REQUIRE(RW_OK == rw_world_set_health(w,id,&health));
        REQUIRE(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK,1));
    }
    REQUIRE(RW_OK == rw_world_configure_attachments(w,2,(uint32_t[]){0},1,1));
    REQUIRE(RW_OK == rw_world_attach(w,2,1,0));
    /* 父的目标复制发生在子路线清理之后，覆盖已释放新路线后的整帧失败。 */
    REQUIRE(RW_OK == rw_world_set_targets(w,2,&(rw_target_state){1,1,1},(uint32_t[]){1}));
    rw_unit_path_options options={.flags=RW_PATH_LOCKSTEP};
    if (route_kind==1) {
        REQUIRE(RW_OK == rw_world_plan_unit_path(w,1,(rw_vec2){80,80},&options));
    } else if (route_kind==2) {
        REQUIRE(RW_OK == rw_world_queue_unit_path(w,1,(rw_vec2){250,250},&options));
        w->current.entries[0].incoming->job->timing.readable=1;
    }
    rw_move_order order={{250,250},0};
    REQUIRE(RW_OK == rw_world_queue_move(w,1,&order));
    /* 静态连通区是可复用缓存，先生成后再统计本帧事务的资源。 */
    int16_t groups[256];
    REQUIRE(RW_OK == rw_world_get_groups(w,RW_MOVE_LAND,groups,256));
    rw_world_entry before[2]; memcpy(before,w->current.entries,sizeof(before));
    size_t initial=live_allocations;
    allocation_calls=0; fail_at=nth;
    int32_t result=rw_world_step(w,1);
    fail_at=0;
    if (result==RW_ALLOCATION) {
        REQUIRE(initial==live_allocations);
        REQUIRE(!memcmp(before,w->current.entries,sizeof(before)));
        REQUIRE(w->count==2 && w->current.object_count==2 && w->config.tick==0);
        REQUIRE(w->current.entries[1].turret_targets[0]==1);
        ++failures;
        REQUIRE(RW_OK == rw_world_step(w,1));
    } else REQUIRE(RW_OK == result);
    REQUIRE(w->current.entries[0].removed && !w->current.entries[0].route);
    rw_world_destroy(w);
    REQUIRE(!live_allocations);
    if (result==RW_OK) break;
    }
    REQUIRE(failures>=6);
    printf("Frame route/death rollback: %u injected failures, new/existing/delivered routes, no retained allocations\n",failures);
}

static void turret_frame_rollback(void) {
    rw_world *w=NULL;
    rw_world_config config={2,64,64,20,20,0,0};
    REQUIRE(RW_OK == rw_world_create(&config,&w));
    rw_unit_state unit={.id=1,.mass=1,.radius=1,.motion={.y_scale=1},
        .flags=RW_UNIT_ORDERABLE|RW_UNIT_AUTO_TARGET|RW_UNIT_ACTIVE};
    REQUIRE(RW_OK == rw_world_add(w,&unit));
    unit.id=2; unit.team=1; unit.motion.x=60;
    REQUIRE(RW_OK == rw_world_add(w,&unit));
    rw_target_profile profile={.flags=RW_TARGET_ATTACK_ENABLED|RW_TARGET_SEARCH_ENABLED,.attack_range=100};
    REQUIRE(RW_OK == rw_world_set_target_profile(w,1,&profile));
    REQUIRE(RW_OK == rw_world_set_targets(w,1,&(rw_target_state){0,1,2},(uint32_t[]){0,1}));
    rw_turret_state turret={.motion={.angle=45,.turn_speed=5}};
    rw_turret_runtime runtime={.linked_turret=-1,.reload_timer=25,.flags=RW_TURRET_RETURN_TO_IDLE};
    REQUIRE(RW_OK == rw_world_set_turrets(w,1,&turret,1));
    uint64_t before=checked_hash(w);
    size_t initial=live_allocations;
    allocation_calls=0; fail_at=1;
    REQUIRE(RW_ALLOCATION == rw_world_set_turret_runtime(w,1,&runtime,1));
    fail_at=0;
    REQUIRE(before==checked_hash(w) && initial==live_allocations);
    REQUIRE(RW_OK == rw_world_set_turret_runtime(w,1,&runtime,1));
    REQUIRE(before!=checked_hash(w));
    before=checked_hash(w);
    initial=live_allocations;
    /* 回正已经写入备用段，分配目标数组失败时仍应读到原角度及空目标。 */
    allocation_calls=0; fail_at=1;
    REQUIRE(RW_ALLOCATION == rw_world_step(w,1));
    fail_at=0;
    REQUIRE(initial==live_allocations && before==checked_hash(w));
    uint32_t count=0;
    REQUIRE(RW_OK == rw_world_get_turrets(w,1,&turret,1,&count) && turret.motion.angle==45);
    REQUIRE(RW_OK == rw_world_step(w,1));
    REQUIRE(RW_OK == rw_world_get_turrets(w,1,&turret,1,&count) && turret.motion.angle==35);
    REQUIRE(RW_OK == rw_world_get_turret_runtime(w,1,&runtime,1,&count) && runtime.reload_timer==24);
    REQUIRE(w->current.entries[0].turret_targets[0]==2 && w->current.entries[0].turret_targets[1]==1);
    allocation_calls=0;
    REQUIRE(RW_OK == rw_world_step(w,1) && allocation_calls==0);
    REQUIRE(RW_OK == rw_world_step(w,1) && allocation_calls==0);
    REQUIRE(RW_OK == rw_world_set_turret_runtime(w,1,NULL,0));
    REQUIRE(RW_OK == rw_world_get_turrets(w,1,&turret,1,&count) && turret.motion.angle==25);
    rw_world_destroy(w);
    REQUIRE(live_allocations==0);
    puts("Turret tick: allocation rollback, double-buffer retry and steady tracking passed");
}

static void explosion_rollback(void) {
    enum { BUILDINGS=18 };
    rw_world *w=NULL;
    rw_world_config config={BUILDINGS,16,16,20,20,0,0};
    REQUIRE(RW_OK==rw_world_create(&config,&w));
    rw_map_tile tiles[256]={0};
    REQUIRE(RW_OK==rw_world_set_map_tiles(w,tiles,256));
    rw_unit_footprint fp={.kind=RW_FOOTPRINT_BUILDING,.anchor_x=10,.anchor_y=10};
    rw_income_state income={RW_INCOME_FABRICATOR_115,1,0};
    for (uint32_t id=1;id<=BUILDINGS;++id) {
        rw_unit_state unit={.id=id,.mass=9000,.radius=20,.flags=RW_UNIT_ORDERABLE|RW_UNIT_ACTIVE,
            .motion={.x=id==1 ? 110.0f : 130.0f,.y=110,.heading=-90,.y_scale=1}};
        rw_health_state health={.health=100,.max_health=500,.build_progress=1};
        REQUIRE(RW_OK==rw_world_add(w,&unit));
        REQUIRE(RW_OK==rw_world_set_health(w,id,&health));
        REQUIRE(RW_OK==rw_world_set_footprint(w,id,&fp));
        REQUIRE(RW_OK==rw_world_enable_lifecycle(w,id,RW_DEATH_BUILDING|RW_DEATH_KEEP_WRECK,1));
        if (id==1) {
            uint64_t hash=checked_hash(w);
            size_t initial=live_allocations;
            for (size_t nth=1;nth<=3;++nth) {
                allocation_calls=0; fail_at=nth;
                REQUIRE(RW_ALLOCATION==rw_world_set_income(w,id,&income));
                fail_at=0;
                REQUIRE(initial==live_allocations && hash==checked_hash(w));
            }
        }
        REQUIRE(RW_OK==rw_world_set_income(w,id,&income));
    }
    REQUIRE(RW_OK==rw_world_rebuild_occupancy(w));
    uint64_t hash=checked_hash(w);
    size_t initial=live_allocations;
    allocation_calls=0; fail_at=1;
    REQUIRE(RW_ALLOCATION==rw_world_kill(w,1));
    fail_at=0;
    REQUIRE(initial==live_allocations && hash==checked_hash(w));
    REQUIRE(RW_OK==rw_world_kill(w,1));
    hash=checked_hash(w);
    initial=live_allocations;
    size_t failures=0;
    /* 第一颗弹结算期间连续跨过 8、16 两次扩容，任一后续分配失败都须恢复原数组。 */
    for (size_t nth=1;;++nth) {
        allocation_calls=0; fail_at=nth;
        int32_t result=rw_world_step(w,10);
        fail_at=0;
        if (result==RW_OK) break;
        REQUIRE(result==RW_ALLOCATION && hash==checked_hash(w));
        REQUIRE(initial==live_allocations && rw_world_count(w)==BUILDINGS-1 && rw_world_projectile_count(w)==1);
        ++failures;
    }
    REQUIRE(failures>=11 && rw_world_projectile_count(w)==BUILDINGS && !rw_world_count(w));
    rw_projectile_area wave;
    uint32_t ids[BUILDINGS];
    REQUIRE(RW_OK==rw_world_projectile_area_at(w,0,&wave,ids,BUILDINGS));
    REQUIRE(wave.hit_count==BUILDINGS-1 && wave.remaining==25);
    for (uint32_t i=0;i<BUILDINGS;++i) {
        rw_projectile_state shot;
        REQUIRE(RW_OK==rw_world_projectile_at(w,i,&shot) && shot.age==10 && shot.source_id==i+1);
        if (i) REQUIRE(ids[i-1]==i+1);
    }
    REQUIRE(RW_OK==rw_world_step(w,25) && !rw_world_projectile_count(w));
    rw_world_destroy(w);
    REQUIRE(!live_allocations);
    printf("Fabricator rollback: %zu allocation failures, nested shot growth and retry passed\n",failures+4);
}

static void area_frame_rollback(void) {
    rw_world *w=NULL;
    rw_world_config config={10,32,32,20,20,0,0};
    REQUIRE(RW_OK==rw_world_create(&config,&w));
    for (uint32_t id=1;id<=10;++id) {
        rw_unit_state unit={.id=id,.mass=100,.radius=1,.motion={.x=140+10*(float)id,.y=120,.y_scale=1},
            .team=1,.flags=RW_UNIT_ORDERABLE|RW_UNIT_ACTIVE};
        if (id==1) {
            unit.team=0;
            unit.motion.x=100;
            unit.flags|=RW_UNIT_AUTO_TARGET;
        }
        rw_health_state health={.health=100,.max_health=100,.build_progress=1};
        REQUIRE(RW_OK==rw_world_add(w,&unit));
        REQUIRE(RW_OK==rw_world_set_health(w,id,&health));
        REQUIRE(RW_OK==rw_world_enable_lifecycle(w,id,0,1));
    }
    rw_target_profile profile={.flags=RW_TARGET_ATTACK_ENABLED,.attack_range=100};
    rw_turret_state turrets[2]={0};
    rw_turret_runtime runtime[2];
    rw_weapon_state weapons[2];
    rw_weapon_area areas[2];
    for (unsigned i=0;i<2;++i) {
        runtime[i]=(rw_turret_runtime){.linked_turret=-1,.aim_tolerance=5,.reload_delay=50};
        weapons[i]=(rw_weapon_state){.damage=1,.flags=RW_WEAPON_ENABLED};
        areas[i]=(rw_weapon_area){2,80,0,i ? 4.0f : 2.0f,RW_AREA_INSTANT|RW_AREA_NO_FALLOFF};
    }
    REQUIRE(RW_OK==rw_world_set_target_profile(w,1,&profile));
    REQUIRE(RW_OK==rw_world_set_targets(w,1,&(rw_target_state){2,2,2},(uint32_t[]){2,2}));
    REQUIRE(RW_OK==rw_world_set_turrets(w,1,turrets,2));
    REQUIRE(RW_OK==rw_world_set_turret_runtime(w,1,runtime,2));
    REQUIRE(RW_OK==rw_world_set_weapons(w,1,weapons,2));
    REQUIRE(RW_OK==rw_world_set_weapon_area(w,1,areas,2));
    uint64_t original=checked_hash(w);
    areas[0].damage=10;
    allocation_calls=0; fail_at=1;
    REQUIRE(RW_ALLOCATION==rw_world_set_weapon_area(w,1,areas,2));
    fail_at=0;
    REQUIRE(original==checked_hash(w));
    unsigned failures=0;
    for (unsigned frame=1;frame<=4;++frame) {
        uint64_t before=checked_hash(w);
        size_t initial=live_allocations;
        for (size_t nth=1;;++nth) {
            allocation_calls=0; fail_at=nth;
            int32_t result=rw_world_step(w,1);
            fail_at=0;
            if (result==RW_OK) break;
            REQUIRE(result==RW_ALLOCATION && allocation_calls==nth);
            REQUIRE(initial==live_allocations && before==checked_hash(w));
            ++failures;
        }
        /* 第一发先结束，第二发压到下标零后仍保留自己的命中顺序。 */
        REQUIRE(rw_world_projectile_count(w)==(frame==1 ? 2u : frame<4 ? 1u : 0u));
        if (frame<4) {
            rw_projectile_area area;
            uint32_t ids[10];
            REQUIRE(RW_OK==rw_world_projectile_area_at(w,frame==1 ? 1u : 0u,&area,ids,10));
            REQUIRE(area.hit_count==2*frame+1 && area.remaining==4-(float)frame);
            for (uint32_t i=0;i<area.hit_count;++i) REQUIRE(ids[i]==i+2);
        }
    }
    rw_combat_stats stats;
    REQUIRE(failures>=3 && RW_OK==rw_world_get_combat_stats(w,1,&stats));
    REQUIRE(stats.damage_dealt==38 && !w->current.hits.count);
    rw_world_destroy(w);
    REQUIRE(!live_allocations);
    printf("Area rollback: %u failures, overlapping waves, ordered hit lists and compaction passed\n",failures);
}

static void weapon_frame_rollback(void) {
    rw_world *w=NULL;
    rw_world_config config={3,16,16,20,20,0,0};
    REQUIRE(RW_OK==rw_world_create(&config,&w));
    rw_map_tile tiles[256]={0};
    REQUIRE(RW_OK==rw_world_set_map_tiles(w,tiles,256));
    rw_unit_state unit={.id=1,.mass=100,.radius=8,.motion={.x=110,.y=110,.y_scale=1},
        .flags=RW_UNIT_ORDERABLE|RW_UNIT_ACTIVE|RW_UNIT_AUTO_TARGET};
    rw_health_state health={.health=100,.max_health=100,.build_progress=1};
    REQUIRE(RW_OK==rw_world_add(w,&unit));
    REQUIRE(RW_OK==rw_world_set_health(w,1,&health));
    REQUIRE(RW_OK==rw_world_enable_lifecycle(w,1,0,1));
    unit.id=2; unit.team=1; unit.motion.x=150;
    REQUIRE(RW_OK==rw_world_add(w,&unit));
    rw_unit_footprint building={.kind=RW_FOOTPRINT_BUILDING,.anchor_x=10,.anchor_y=10};
    REQUIRE(RW_OK==rw_world_set_footprint(w,2,&building));
    REQUIRE(RW_OK==rw_world_set_health(w,2,&health));
    REQUIRE(RW_OK==rw_world_enable_lifecycle(w,2,RW_DEATH_BUILDING|RW_DEATH_KEEP_WRECK,1));
    REQUIRE(RW_OK==rw_world_rebuild_occupancy(w));
    REQUIRE(w->layers[RW_MOVE_LAND][7*16+5].building==-1);
    REQUIRE(RW_OK==rw_world_set_targets(w,2,&(rw_target_state){1,1,1},(uint32_t[]){1}));
    rw_event_listener kill={RW_EVENT_KILLED_UNIT,RW_EVENT_ADD_ENERGY,1,RW_MESSAGE_EVENT_SOURCE,1};
    rw_event_listener message={RW_EVENT_NEW_MESSAGE,RW_EVENT_ADD_ENERGY,1,RW_MESSAGE_NONE,5};
    REQUIRE(RW_OK==rw_world_set_events(w,1,&(rw_event_state){1,0,1},&kill));
    REQUIRE(RW_OK==rw_world_set_events(w,2,&(rw_event_state){2,0,1},&message));
    enum { SALVO=9 };
    rw_turret_state turrets[SALVO]={0};
    rw_turret_runtime runtime[SALVO];
    rw_weapon_state weapons[SALVO];
    uint32_t refs[SALVO]={0};
    for (unsigned i=0;i<SALVO;++i) {
        runtime[i]=(rw_turret_runtime){.linked_turret=-1,.aim_tolerance=5};
        weapons[i]=(rw_weapon_state){.projectile_speed=10,.projectile_lifetime=50,.damage=100,.flags=RW_WEAPON_ENABLED};
    }
    rw_target_profile profile={.flags=RW_TARGET_ATTACK_ENABLED|RW_TARGET_SEARCH_ENABLED,.attack_range=100};
    REQUIRE(RW_OK==rw_world_set_target_profile(w,1,&profile));
    REQUIRE(RW_OK==rw_world_set_targets(w,1,&(rw_target_state){0,SALVO,SALVO},refs));
    REQUIRE(RW_OK==rw_world_set_turrets(w,1,turrets,SALVO));
    REQUIRE(RW_OK==rw_world_set_turret_runtime(w,1,runtime,SALVO));
    REQUIRE(RW_OK==rw_world_set_weapons(w,1,weapons,SALVO));
    rw_weapon_ammo ammo[SALVO]={0};
    ammo[0]=(rw_weapon_ammo){.flags=RW_AMMO_ENABLED,.speed=10,.lifetime=50,.damage=100,
        .flight={.target_speed=12,.acceleration=1}};
    REQUIRE(RW_OK==rw_world_set_ammo(w,1,ammo,SALVO));
    uint64_t before=checked_hash(w);
    size_t initial=live_allocations;
    ammo[0].flight.acceleration=3;
    allocation_calls=0; fail_at=1;
    REQUIRE(RW_ALLOCATION==rw_world_set_ammo(w,1,ammo,SALVO));
    fail_at=0;
    REQUIRE(initial==live_allocations && before==checked_hash(w));
    allocation_calls=0; fail_at=1;
    REQUIRE(RW_ALLOCATION==rw_world_set_weapons(w,1,weapons,SALVO));
    fail_at=0;
    REQUIRE(initial==live_allocations && before==checked_hash(w));
    unsigned failures=0;
    for (int frame=0;frame<2;++frame) {
        if (frame) {
            /* 观察者创建于首轮齐射之后。它更新前旧弹已经摧毁建筑。 */
            unit.id=3; unit.team=0; unit.motion.x=210;
            REQUIRE(RW_OK==rw_world_add(w,&unit));
            REQUIRE(RW_OK==rw_world_set_targets(w,3,&(rw_target_state){2,0,0},NULL));
            REQUIRE(RW_OK==rw_world_set_target_profile(w,3,&profile));
        }
        before=checked_hash(w);
        initial=live_allocations;
        for (size_t nth=1;;++nth) {
            allocation_calls=0; fail_at=nth;
            int32_t result=rw_world_step(w,frame ? 3.5f : 1.0f);
            fail_at=0;
            if (result==RW_OK) break;
            REQUIRE(result==RW_ALLOCATION && allocation_calls==nth);
            REQUIRE(initial==live_allocations && before==checked_hash(w));
            REQUIRE(rw_world_projectile_count(w)==(frame ? (uint32_t)SALVO:0u));
            ++failures;
        }
        REQUIRE(rw_world_projectile_count(w)==SALVO);
        for (unsigned i=0;i<SALVO;++i) {
            rw_projectile_state shot;
            REQUIRE(RW_OK==rw_world_projectile_at(w,i,&shot));
            REQUIRE(shot.turret_index==i && shot.age==(frame ? 3.5f:1.0f));
            if (!frame) REQUIRE(shot.speed==(i ? 10.0f:11.0f));
        }
    }
    REQUIRE(failures>=12 && w->count==2 && w->current.entries[1].health.dead);
    REQUIRE(!w->current.entries[2].targets.attack_target_id);
    REQUIRE(w->layers[RW_MOVE_LAND][7*16+5].building==0);
    REQUIRE(w->building_changes[RW_MOVE_LAND]==0 && w->clearance_changes[RW_MOVE_LAND]==1);
    REQUIRE(w->current.entries[0].events.energy==1 && w->current.entries[1].events.energy==5);
    REQUIRE(w->current.entries[0].combat_stats.kills==1 && w->current.entries[0].combat_stats.damage_dealt==100);
    allocation_calls=0;
    REQUIRE(RW_OK==rw_world_step(w,1) && !rw_world_projectile_count(w) && !allocation_calls);
    rw_world_destroy(w);
    REQUIRE(!live_allocations);
    printf("Weapon rollback: %u failures, ordered volleys, lethal impact, occupancy and kill notification passed\n",failures);
}

static void repair_rollback(void) {
    rw_world *w=NULL;
    rw_world_config cfg={3,32,32,20,20,0,0};
    REQUIRE(RW_OK==rw_world_create(&cfg,&w));
    rw_unit_state builder={.id=1,.mass=3000,.flags=RW_UNIT_ORDERABLE|RW_UNIT_MOBILE|RW_UNIT_ACTIVE|RW_UNIT_BUILDER,
        .motion={.x=100,.y=100,.y_scale=1}};
    rw_unit_state mine={.id=2,.team=1,.mass=3000,.flags=RW_UNIT_ORDERABLE,.motion={.x=150,.y=100,.y_scale=1}};
    REQUIRE(RW_OK==rw_world_add(w,&builder));
    REQUIRE(RW_OK==rw_world_add(w,&mine));
    REQUIRE(RW_OK==rw_world_set_health(w,2,&(rw_health_state){.health=100,.max_health=100,.build_progress=.9995f}));
    REQUIRE(RW_OK==rw_world_enable_lifecycle(w,2,0,0));
    REQUIRE(RW_OK==rw_world_set_paid_build_progress(w,2,.9995f));
    REQUIRE(RW_OK==rw_world_set_build_cost(w,2,1200));
    REQUIRE(RW_OK==rw_world_set_income(w,2,&(rw_income_state){RW_INCOME_EXTRACTOR,1,9}));
    REQUIRE(RW_OK==rw_world_set_team_economy(w,0,&(rw_team_economy){.credits=100}));
    uint64_t before=checked_hash(w);
    fail_at=allocation_calls+1;
    REQUIRE(RW_ALLOCATION==rw_world_command_repair(w,1,2,0));
    fail_at=0;
    REQUIRE(before==checked_hash(w));
    REQUIRE(RW_OK==rw_world_command_repair(w,1,2,0));
    REQUIRE(RW_OK==rw_world_step(w,1) && RW_OK==rw_world_step(w,30));
    /* 施工先扣建造者资金并完工，后序建筑同帧结算收入失败，整帧回滚。 */
    before=checked_hash(w);
    REQUIRE(RW_NOT_FOUND==rw_world_step(w,1) && before==checked_hash(w));
    REQUIRE(RW_OK==rw_world_set_team_economy(w,1,&(rw_team_economy){0}));
    REQUIRE(RW_OK==rw_world_step(w,1));
    rw_team_economy account;
    REQUIRE(RW_OK==rw_world_get_team_economy(w,0,&account) && account.credits==100-1200.0*(1-.9995f));
    REQUIRE(RW_OK==rw_world_get_team_economy(w,1,&account) && account.credits==2);
    /* 追加命令仍引用被移除目标，扩容回收时不能复用其 ID。 */
    REQUIRE(RW_OK==rw_world_queue_move(w,1,&(rw_move_order){{100,120},0}));
    REQUIRE(RW_OK==rw_world_command_repair(w,1,2,1));
    REQUIRE(RW_OK==rw_world_step(w,1));
    REQUIRE(RW_OK==rw_world_remove(w,2));
    for (uint32_t id=3; id<=4; ++id) {
        REQUIRE(RW_OK==rw_world_add(w,&(rw_unit_state){.id=id,.mass=1}));
    }
    uint32_t target=0;
    REQUIRE(RW_OK==rw_world_get_queued_repair_target(w,1,1,&target) && target==2);
    REQUIRE(find_slot(w,2)>=0);
    rw_world_destroy(w);
    REQUIRE(!live_allocations);
}

static void reclaim_rollback(rw_world *w, double price, float upgrade) {
    /* 复用刚刚开工的制造仪，触发拆除和未完成升级的两笔退款。 */
    uint32_t accepted=0;
    REQUIRE(RW_OK==rw_world_set_build_progress(w,3,1));
    REQUIRE(RW_OK==rw_world_add_credits(w,0,upgrade));
    REQUIRE(RW_OK==rw_world_try_upgrade(w,3,2,0,&accepted) && accepted);
    REQUIRE(RW_OK==rw_world_command_reclaim(w,1,3,0));
    REQUIRE(RW_OK==rw_world_step(w,1) && RW_OK==rw_world_step(w,30));
    uint64_t hash=checked_hash(w);
    size_t retained=live_allocations;
    rw_team_economy account;
    REQUIRE(RW_OK==rw_world_get_team_economy(w,0,&account));
    double expected=account.credits+price*(double).8f+upgrade;
    for (size_t nth=1; nth<=RW_MOVE_TYPE_COUNT; ++nth) {
        fail_at=allocation_calls+nth;
        int32_t result=rw_world_step(w,800);
        fail_at=0;
        REQUIRE(result==RW_ALLOCATION && hash==checked_hash(w) && retained==live_allocations);
    }
    REQUIRE(RW_OK==rw_world_step(w,800));
    REQUIRE(RW_OK==rw_world_get_team_economy(w,0,&account) && account.credits==expected);
    REQUIRE(rw_world_count(w)==1 && rw_world_object_count(w)==1);
    rw_combat_stats stats;
    REQUIRE(!rw_world_projectile_count(w) && RW_OK==rw_world_get_combat_stats(w,3,&stats) && !stats.random_counter);
    rw_tile_info tile;
    REQUIRE(RW_OK==rw_world_tile_info(w,RW_MOVE_LAND,5,8,&tile) && !tile.blocked);
}

static void placement_rollback(uint32_t kind, double price, float upgrade) {
    size_t failures=0;
    for (size_t nth=1;; ++nth) {
        rw_world *w=NULL;
        rw_world_config cfg={2,12,12,20,20,100,0};
        REQUIRE(RW_OK==rw_world_create(&cfg,&w));
        rw_map_tile tiles[144]={0};
        for (size_t i=0; i<144; ++i) tiles[i].ground.flags=RW_TILE_PRESENT;
        REQUIRE(RW_OK==rw_world_set_map_tiles(w,tiles,144));
        REQUIRE(RW_OK==rw_world_set_team_economy(w,0,&(rw_team_economy){.credits=price}));
        rw_unit_state builder={.id=1,.mass=3000,.flags=RW_UNIT_ORDERABLE|RW_UNIT_MOBILE|RW_UNIT_ACTIVE|RW_UNIT_BUILDER,
            .motion={.x=110,.y=110,.heading=90,.y_scale=1}};
        rw_unit_state wreck={.id=2,.mass=3000,.radius=10,.flags=RW_UNIT_ORDERABLE,
            .motion={.x=110,.y=170,.y_scale=1}};
        REQUIRE(RW_OK==rw_world_add(w,&builder));
        REQUIRE(RW_OK==rw_world_add(w,&wreck));
        REQUIRE(RW_OK==rw_world_set_health(w,2,&(rw_health_state){.health=50,.max_health=50,.build_progress=1}));
        REQUIRE(RW_OK==rw_world_enable_lifecycle(w,2,RW_DEATH_KEEP_WRECK,1));
        REQUIRE(RW_OK==rw_world_kill(w,2) && rw_world_object_count(w)==2);
        REQUIRE(RW_OK==rw_world_command_build(w,1,kind,&(rw_vec2){110,170},0));
        REQUIRE(RW_OK==rw_world_queue_move(w,1,&(rw_move_order){{50,50},0}));
        uint64_t hash=checked_hash(w);
        size_t retained=live_allocations;
        allocation_calls=0;
        fail_at=nth;
        int32_t result=rw_world_step(w,1);
        fail_at=0;
        uint32_t value;
        if (result!=RW_OK) {
            ++failures;
            REQUIRE(result==RW_ALLOCATION && hash==checked_hash(w));
            REQUIRE(retained==live_allocations && w->storage_capacity==2);
            REQUIRE(RW_OK==rw_world_get_queued_build_kind(w,1,0,&value) && value==kind);
            REQUIRE(RW_OK==rw_world_collide(w,0,100,0));
            REQUIRE(RW_OK==rw_world_step(w,1));
        }
        /* 原有残骸被清掉，场上只保留建造者和新建筑；施工转换必须保留队尾移动。 */
        REQUIRE(rw_world_object_count(w)==2 && rw_world_count(w)==2);
        REQUIRE(RW_OK==rw_world_get_queued_repair_target(w,1,0,&value) && value==3);
        rw_move_order move;
        REQUIRE(RW_OK==rw_world_get_queued_move(w,1,1,&move) && move.target.x==50 && move.target.y==50);
        rw_team_economy account;
        REQUIRE(RW_OK==rw_world_get_team_economy(w,0,&account) && account.credits==0);
        if (result==RW_OK) reclaim_rollback(w,price,upgrade);
        rw_world_destroy(w);
        REQUIRE(!live_allocations);
        if (result==RW_OK) break;
    }
    REQUIRE(failures>=14);
    printf("Placement rollback: %zu failures, wreck removal, footprint and queued orders passed\n",failures);
}

static int32_t inspect_production_frame(void *context, const rw_object_state *parent) {
    rw_world *w=context;
    uint32_t id=0;
    rw_factory_state factory;
    rw_team_population population;
    REQUIRE(parent->unit.id==UINT32_MAX);
    REQUIRE(rw_world_count(w)==3 && rw_world_object_count(w)==3);
    REQUIRE(RW_NOT_FOUND==rw_world_id_at(w,3,&id));
    REQUIRE(RW_NOT_FOUND==rw_world_get_producer_id(w,3,&id));
    REQUIRE(RW_OK==rw_world_get_factory(w,1,&factory) && factory.count==1);
    REQUIRE(RW_OK==rw_world_get_team_population(w,0,&population) && population.queued==1);
    REQUIRE(RW_INVALID==rw_world_try_produce_builder(w,1,1,&id));
    return RW_NOT_FOUND;
}

static void production_callback_rollback(void) {
    /* 出厂后才清舱。回调只可读到帧首状态，失败后换一次缓冲再重试，ID 从 UINT32_MAX 回绕。 */
    rw_world *w=NULL;
    rw_world_config cfg={4,32,32,20,20,0,0};
    REQUIRE(RW_OK==rw_world_create(&cfg,&w));
    REQUIRE(RW_OK==rw_world_set_team_economy(w,0,&(rw_team_economy){.credits=500}));
    rw_health_state health={.health=100,.max_health=100,.build_progress=1};
    const uint32_t ids[]={1,UINT32_MAX,2};
    for (uint32_t i=0; i<3; ++i) {
        rw_unit_state unit={.id=ids[i],.radius=30,.mass=3000,.flags=RW_UNIT_ACTIVE|RW_UNIT_ORDERABLE,
            .motion={.x=100+100*(float)i,.y=200,.y_scale=1}};
        REQUIRE(RW_OK==rw_world_add(w,&unit));
        REQUIRE(RW_OK==rw_world_set_health(w,unit.id,&health));
        REQUIRE(RW_OK==rw_world_enable_lifecycle(w,unit.id,i==1 ? RW_DEATH_CLEAR_CARGO : 0,1));
    }
    REQUIRE(RW_OK==rw_world_set_income(w,1,&(rw_income_state){RW_INCOME_COMMAND_CENTER,1,0}));
    uint32_t accepted=0;
    REQUIRE(RW_OK==rw_world_try_produce_builder(w,1,0,&accepted) && accepted);
    REQUIRE(RW_OK==rw_world_step(w,499));
    REQUIRE(RW_OK==rw_world_set_cargo(w,UINT32_MAX,&ids[2],1));
    REQUIRE(RW_OK==rw_world_set_transport_parent(w,2,UINT32_MAX));
    REQUIRE(RW_OK==rw_world_set_cargo_condition(w,UINT32_MAX,inspect_production_frame,w));
    health.health=-1;
    REQUIRE(RW_OK==rw_world_set_health(w,UINT32_MAX,&health));
    uint64_t hash=checked_hash(w);
    size_t retained=live_allocations;
    REQUIRE(RW_NOT_FOUND==rw_world_step(w,1));
    REQUIRE(hash==checked_hash(w) && retained==live_allocations);
    REQUIRE(RW_OK==rw_world_set_cargo_condition(w,UINT32_MAX,NULL,NULL));
    REQUIRE(RW_OK==rw_world_collide(w,0,w->config.time_ms,w->config.tick));
    REQUIRE(RW_OK==rw_world_step(w,1));
    uint32_t producer=0;
    REQUIRE(RW_OK==rw_world_get_producer_id(w,3,&producer) && producer==1);
    rw_world_destroy(w);
    REQUIRE(!live_allocations);
}

static void production_rollback(void) {
    /* 先填满存储，再移除两个单位。出厂时扩容并在同帧追加两套移动订单。 */
    size_t failures=0;
    for (size_t nth=0;;++nth) {
        rw_world *w=NULL;
        rw_world_config cfg={4,32,32,20,20,0,0};
        REQUIRE(RW_OK==rw_world_create(&cfg,&w));
        REQUIRE(RW_OK==rw_world_set_team_economy(w,0,&(rw_team_economy){.credits=1500}));
        for (uint32_t i=1;i<=4;++i) {
            rw_unit_state center={.id=i,.radius=30,.mass=3000,.flags=RW_UNIT_ACTIVE|RW_UNIT_ORDERABLE,
                .motion={.x=100*(float)i,.y=200,.y_scale=1}};
            REQUIRE(RW_OK==rw_world_add(w,&center));
            if (i>2) continue;
            rw_health_state health={.health=4000,.max_health=4000,.build_progress=1};
            REQUIRE(RW_OK==rw_world_set_health(w,i,&health));
            REQUIRE(RW_OK==rw_world_set_income(w,i,&(rw_income_state){RW_INCOME_COMMAND_CENTER,1,0}));
            uint32_t accepted;
            REQUIRE(RW_OK==rw_world_try_produce_builder(w,i,0,&accepted) && accepted);
        }
        REQUIRE(RW_OK==rw_world_step(w,499));
        uint64_t hash=checked_hash(w);
        REQUIRE(RW_CAPACITY==rw_world_step(w,1) && hash==checked_hash(w));
        REQUIRE(RW_OK==rw_world_remove(w,3));
        if (!nth) {
            hash=checked_hash(w);
            REQUIRE(RW_CAPACITY==rw_world_step(w,1) && hash==checked_hash(w));
        }
        REQUIRE(RW_OK==rw_world_remove(w,4));
        hash=checked_hash(w);
        size_t retained=live_allocations;
        rw_world_entry *storage=w->current.entries;
        allocation_calls=0;
        fail_at=nth;
        int32_t result=rw_world_step(w,1);
        fail_at=0;
        if (result!=RW_OK) {
            ++failures;
            REQUIRE(result==RW_ALLOCATION && checked_hash(w)==hash);
            REQUIRE(retained==live_allocations && storage==w->current.entries && w->storage_capacity==4);
            REQUIRE(rw_world_count(w)==2 && find_slot(w,5)<0 && find_slot(w,6)<0);
            REQUIRE(RW_OK==rw_world_collide(w,0,w->config.time_ms,w->config.tick));
            REQUIRE(RW_OK==rw_world_step(w,1));
        }
        REQUIRE(rw_world_count(w)==4);
        for (uint32_t i=1;i<=2;++i) {
            uint32_t producer;
            REQUIRE(RW_OK==rw_world_get_producer_id(w,i+4,&producer) && producer==i);
            rw_move_status order;
            REQUIRE(RW_OK==rw_world_get_move(w,i+4,&order) && order.count==1 && order.elapsed==1);
        }
        rw_world_destroy(w);
        REQUIRE(!live_allocations);
        if (nth && result==RW_OK) break;
    }
    REQUIRE(failures>=7);
    printf("Factory rollback: %zu failures, simultaneous spawns and capacity retry passed\n",failures);
}

int main(void) {
    frame_route_death();
    turret_frame_rollback();
    weapon_frame_rollback();
    area_frame_rollback();
    explosion_rollback();
    production_rollback();
    production_callback_rollback();
    repair_rollback();
    placement_rollback(RW_INCOME_FABRICATOR,1500,3000);
    placement_rollback(RW_INCOME_FABRICATOR_115,2200,4400);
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
    uint64_t hash_before=checked_hash(w);
    uint32_t hash_low=123,hash_high=456;
    size_t hash_live=live_allocations;
    allocation_calls=0; fail_at=1;
    REQUIRE(RW_ALLOCATION == rw_world_state_hash(w,&hash_low,&hash_high));
    fail_at=0;
    REQUIRE(123 == hash_low && 456 == hash_high && hash_live == live_allocations);
    REQUIRE(hash_before == checked_hash(w));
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
    /* 目标数组复制失败时，建筑通知配额、阻挡与局部净空都不得先提交。 */
    rw_world_config config={1,16,16,20,20,0,0};
    REQUIRE(RW_OK == rw_world_create(&config,&w));
    rw_map_tile tiles[256]={0};
    REQUIRE(RW_OK == rw_world_set_map_tiles(w,tiles,256));
    rw_unit_state u={.id=1,.radius=10,.mass=3000,.flags=RW_UNIT_ORDERABLE|RW_UNIT_ACTIVE,
        .motion={.x=110,.y=110,.y_scale=1}};
    rw_unit_footprint fp={.kind=RW_FOOTPRINT_BUILDING,.anchor_x=10,.anchor_y=10,.movement={-1,-1,1,1}};
    rw_health_state health={.health=100,.max_health=100,.build_progress=1};
    REQUIRE(RW_OK == rw_world_add(w,&u));
    REQUIRE(RW_OK == rw_world_set_footprint(w,1,&fp));
    REQUIRE(RW_OK == rw_world_set_health(w,1,&health));
    REQUIRE(RW_OK == rw_world_enable_lifecycle(w,1,RW_DEATH_BUILDING|RW_DEATH_KEEP_WRECK,0));
    replacement=(rw_target_state){1,1,1}; refs[0]=1;
    REQUIRE(RW_OK == rw_world_set_targets(w,1,&replacement,refs));
    REQUIRE(RW_OK == rw_world_rebuild_occupancy(w));
    rw_turret_state turret={.motion={.turn_speed=1},.mount_x=4,.mount_y=-6};
    REQUIRE(RW_OK == rw_world_set_turrets(w,1,&turret,1));
    rw_world_entry saved_turrets=w->current.entries[0];
    initial_live=live_allocations; allocation_calls=0; fail_at=1;
    turret.mount_x=99;
    REQUIRE(RW_ALLOCATION == rw_world_set_turrets(w,1,&turret,1));
    fail_at=0;
    REQUIRE(!memcmp(&saved_turrets,&w->current.entries[0],sizeof(saved_turrets)));
    REQUIRE(live_allocations==initial_live && w->current.entries[0].turrets[0].mount_x==4);
    puts("Turret replacement allocation failure preserves prior state");
    rw_tile_cost layers[RW_MOVE_TYPE_COUNT][256];
    for (unsigned type=0;type<RW_MOVE_TYPE_COUNT;++type) memcpy(layers[type],w->layers[type],sizeof(layers[type]));
    initial_live=live_allocations; allocation_calls=0; fail_at=1;
    REQUIRE(RW_ALLOCATION == rw_world_kill(w,1));
    fail_at=0;
    REQUIRE(initial_live==live_allocations && w->count==1 && !w->current.entries[0].health.dead);
    for (unsigned type=0;type<RW_MOVE_TYPE_COUNT;++type) {
        REQUIRE(!memcmp(layers[type],w->layers[type],sizeof(layers[type])));
        REQUIRE(!w->building_changes[type] && !w->clearance_changes[type]);
    }
    rw_damage_result damage={.remaining=99,.death_requested=7},old_damage=damage;
    rw_object_state before_building,after_building;
    REQUIRE(RW_OK == rw_world_get_object(w,1,&before_building));
    allocation_calls=0; fail_at=1;
    REQUIRE(RW_ALLOCATION == rw_world_damage(w,1,101,NULL,0,&damage));
    fail_at=0;
    REQUIRE(RW_OK == rw_world_get_object(w,1,&after_building));
    REQUIRE(initial_live==live_allocations && !memcmp(&before_building,&after_building,sizeof(before_building)));
    REQUIRE(!memcmp(&old_damage,&damage,sizeof(damage)));
    for (unsigned type=0;type<RW_MOVE_TYPE_COUNT;++type) {
        REQUIRE(!memcmp(layers[type],w->layers[type],sizeof(layers[type])));
        REQUIRE(!w->building_changes[type] && !w->clearance_changes[type]);
    }
    REQUIRE(RW_OK == rw_world_kill(w,1));
    REQUIRE(w->layers[RW_MOVE_LAND][5*16+5].building==0);
    REQUIRE(w->building_changes[RW_MOVE_LAND]==1 && w->clearance_changes[RW_MOVE_LAND]==1);
    rw_world_destroy(w);
    REQUIRE(!live_allocations);
    puts("Building kill/damage preserve state, output, occupancy and quotas on allocation failure");
    w=fixture(RW_DEATH_KEEP_WRECK,&leader);
    uint32_t keep=1;
    rw_attachment_transform transform={.height=15};
    REQUIRE(RW_OK == rw_world_configure_attachments(w,1,&keep,1,1));
    REQUIRE(RW_OK == rw_world_set_attachment_transforms(w,1,&transform,1));
    rw_world_entry saved=w->current.entries[0];
    initial_live=live_allocations;
    allocation_calls=0; fail_at=1;
    transform.height=30;
    REQUIRE(RW_ALLOCATION == rw_world_set_attachment_transforms(w,1,&transform,1));
    fail_at=0;
    REQUIRE(!memcmp(&saved,&w->current.entries[0],sizeof(saved)));
    REQUIRE(15 == w->current.entries[0].attachment_transforms[0].height && live_allocations==initial_live);
    uint32_t target_rule=RW_ATTACHMENT_ONLY_PARENT_TARGET;
    REQUIRE(RW_OK == rw_world_set_attachment_targets(w,1,&target_rule,1));
    saved=w->current.entries[0]; initial_live=live_allocations;
    allocation_calls=0; fail_at=1;
    target_rule=RW_ATTACHMENT_INHERIT_TARGET_IF_EMPTY;
    REQUIRE(RW_ALLOCATION == rw_world_set_attachment_targets(w,1,&target_rule,1));
    fail_at=0;
    REQUIRE(!memcmp(&saved,&w->current.entries[0],sizeof(saved)) && live_allocations==initial_live);
    REQUIRE(RW_ATTACHMENT_ONLY_PARENT_TARGET == w->current.entries[0].attachment_targets[0]);
    REQUIRE(RW_OK == rw_world_set_attachment_build(w,1,(uint32_t[]){0},1));
    saved=w->current.entries[0]; initial_live=live_allocations;
    allocation_calls=0; fail_at=1;
    REQUIRE(RW_ALLOCATION == rw_world_set_attachment_build(w,1,&keep,1));
    allocation_calls=0;
    REQUIRE(RW_ALLOCATION == rw_world_attach_created(w,1,(uint32_t[]){2},1));
    fail_at=0;
    REQUIRE(!memcmp(&saved,&w->current.entries[0],sizeof(saved)) && live_allocations==initial_live);
    REQUIRE(!w->current.entries[0].attachment_options[0]);
    REQUIRE(RW_OK == rw_world_attach(w,1,2,0));
    allocation_calls=0; fail_at=1;
    REQUIRE(RW_OK == rw_world_update_attachments(w,1) && allocation_calls==0);
    fail_at=0;
    rw_world_destroy(w);
    REQUIRE(!live_allocations);
    puts("Attachment transforms: replacement failure rolls back, updates allocate nothing, lifecycle releases definitions");
    attachment_rollback();
    cargo_rollback();
    cargo_invalid_reference();
    event_rollback();
    fall_rollback();
    return 0;
}
