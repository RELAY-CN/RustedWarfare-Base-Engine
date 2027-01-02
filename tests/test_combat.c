#include "rw_lifecycle.h"
#include <fenv.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr,"%d: %s\n",__LINE__,#expr); return 1; } } while (0)

static int events(void) {
    rw_world *w=NULL;
    rw_world_config config={3,64,64,20,20,0,0};
    CHECK(RW_OK == rw_world_create(&config,&w));
    for (uint32_t id=1;id<=3;++id) {
        rw_unit_state u={.id=id,.mass=100,.radius=8,.flags=RW_UNIT_ORDERABLE|RW_UNIT_ACTIVE,
            .motion={.x=100,.y=100,.y_scale=1}};
        rw_health_state h={.health=100,.max_health=100,.build_progress=1};
        CHECK(RW_OK == rw_world_add(w,&u));
        CHECK(RW_OK == rw_world_set_health(w,id,&h));
        CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK,0));
    }
    rw_event_listener listeners[]={
        {RW_EVENT_ATTACHMENT_REMOVED,RW_EVENT_ADD_ENERGY,1,RW_MESSAGE_NONE,16777216.f},
        {RW_EVENT_ATTACHMENT_REMOVED,RW_EVENT_ADD_ENERGY,1,RW_MESSAGE_NONE,-16777216.f},
        {RW_EVENT_ATTACHMENT_REMOVED,RW_EVENT_ADD_ENERGY,1,RW_MESSAGE_NONE,1.f}};
    rw_event_state state={1,0,3};
    CHECK(12 == rw_event_state_size() && 20 == rw_event_listener_size() && 36 == rw_queued_event_size());
    CHECK(RW_OK == rw_world_set_events(w,1,&state,listeners));
    uint32_t keep=0;
    CHECK(RW_OK == rw_world_configure_attachments(w,1,&keep,1,1));
    CHECK(RW_OK == rw_world_attach(w,1,2,0));
    CHECK(0 == rw_world_event_count(w));
    CHECK(RW_OK == rw_world_detach(w,2));
    CHECK(3 == rw_world_event_count(w));
    rw_queued_event event;
    CHECK(RW_OK == rw_world_event_at(w,0,&event));
    CHECK(event.receiver_id==1 && event.source_id==1 && event.listener_index==2);
    CHECK(RW_OK == rw_world_process_events(w));
    CHECK(RW_CAPACITY == rw_world_get_events(w,1,&state,NULL,0) && state.energy==1);
    CHECK(0 == rw_world_event_count(w));
    for (unsigned limit=0;limit<=100;++limit) {
        listeners[0]=(rw_event_listener){RW_EVENT_NEW_MESSAGE,RW_EVENT_ADD_ENERGY,limit,RW_MESSAGE_SELF,1};
        state=(rw_event_state){1,0,1};
        CHECK(RW_OK == rw_world_set_events(w,1,&state,listeners));
        CHECK(RW_OK == rw_world_emit_event(w,1,RW_EVENT_NEW_MESSAGE,2));
        CHECK(RW_OK == rw_world_process_events(w));
        CHECK(RW_CAPACITY == rw_world_get_events(w,1,&state,NULL,0) && state.energy==(float)(limit+1));
    }
    listeners[0]=(rw_event_listener){RW_EVENT_DESTROYED,RW_EVENT_ADD_ENERGY,1,RW_MESSAGE_NONE,7};
    state=(rw_event_state){1,0,1};
    CHECK(RW_OK == rw_world_set_events(w,1,&state,listeners));
    CHECK(RW_OK == rw_world_kill(w,1));
    CHECK(RW_OK == rw_world_kill(w,1));
    CHECK(1 == rw_world_event_count(w));
    CHECK(RW_OK == rw_world_event_at(w,0,&event) && event.source_id==0);
    CHECK(RW_OK == rw_world_step(w,0));
    CHECK(RW_CAPACITY == rw_world_get_events(w,1,&state,NULL,0) && state.energy==7);
    CHECK(RW_OK == rw_world_set_events(w,2,&state,listeners));
    CHECK(RW_OK == rw_world_remove_object(w,2));
    CHECK(0 == rw_world_event_count(w));
    /* 排队条目持有被移除的接收者和事件源，类型更换后跳过旧动作。 */
    CHECK(RW_OK == rw_world_emit_event(w,2,RW_EVENT_DESTROYED,3));
    CHECK(RW_OK == rw_world_remove(w,3));
    rw_unit_state u={.id=4,.mass=100,.radius=8,.motion={.x=100,.y=100,.y_scale=1}};
    CHECK(RW_OK == rw_world_add(w,&u));
    rw_object_state object;
    CHECK(RW_OK == rw_world_get_object(w,2,&object));
    CHECK(RW_OK == rw_world_get_object(w,3,&object));
    state.type_id=2; state.energy=0;
    CHECK(RW_OK == rw_world_set_events(w,2,&state,listeners));
    CHECK(RW_OK == rw_world_process_events(w));
    CHECK(RW_CAPACITY == rw_world_get_events(w,2,&state,NULL,0) && state.energy==0);
    rw_world_destroy(w);
    return 0;
}

static int damage(void) {
    rw_health_state s={.health=100,.max_health=100,.shield=10,.max_shield=10,.build_progress=1};
    rw_damage_result r={0};
    CHECK(RW_OK == rw_health_damage(&s,10,NULL,5,42,&r));
    CHECK(s.health==100 && s.shield==0 && s.shield_hit==10 && r.remaining==0 && !r.death_requested);
    CHECK(s.last_damage_ms==42 && s.last_attacker_id==5 && !s.dead);
    rw_damage_factors factors={2,.5f,3};
    s=(rw_health_state){.health=100,.max_health=100,.shield=10,.max_shield=10,.build_progress=1};
    CHECK(RW_OK == rw_health_damage(&s,6,&factors,0,43,&r));
    CHECK(s.health==97 && s.shield==0 && s.shield_hit==10 && s.health_delta==-3 && r.remaining==-2);
    s=(rw_health_state){.health=10,.max_health=100,.health_delta=-7,.build_progress=1};
    CHECK(RW_OK == rw_health_damage(&s,11,NULL,8,44,&r));
    /* 过量伤害分支在清零生命之后累加 health_delta，不能改成减去旧生命值。 */
    CHECK(s.health==0 && s.health_delta==-7 && r.remaining==1 && r.death_requested && !s.dead);
    s.health=10;
    CHECK(RW_OK == rw_health_damage(&s,10,NULL,8,44,&r));
    CHECK(s.health==0 && s.health_delta==-17 && r.remaining==0 && r.death_requested);
    s=(rw_health_state){.health=100,.max_health=100,.shield=100,.shield_disabled=.01f,.build_progress=.5f};
    CHECK(RW_OK == rw_health_damage(&s,4,NULL,0,-1,&r));
    CHECK(s.health==93 && s.shield==100 && s.last_damage_ms==-1);
    s.dead=1; s.health=0;
    CHECK(RW_OK == rw_health_damage(&s,1,NULL,0,0,&r));
    CHECK(!r.death_requested);
    return 0;
}

static int repair(void) {
    rw_health_state s={.health=40,.max_health=100,.shield=9,.max_shield=10,.build_progress=1};
    CHECK(RW_OK == rw_health_repair(&s,10,NULL));
    CHECK(s.shield==10 && s.health==40);
    rw_damage_factors factors={2,.25f,3};
    s.shield=9;
    CHECK(RW_OK == rw_health_repair(&s,10,&factors));
    CHECK(s.shield==10 && s.health==55);
    CHECK(RW_OK == rw_health_repair(&s,100,NULL));
    CHECK(s.health==100 && s.shield==10);
    return 0;
}

static int turret_turn(void) {
    CHECK(20 == sizeof(rw_turret_motion) && 20 == rw_turret_motion_size());
    rw_turret_motion s={179,7,2,-1,-1};
    float remaining=99;
    CHECK(RW_OK == rw_turret_turn(&s,-179,2,&remaining));
    CHECK(181 == s.angle && 7 == s.angular_velocity && 0 == remaining);
    s=(rw_turret_motion){0,0,2,2,1};
    CHECK(RW_OK == rw_turret_turn(&s,2,1,&remaining));
    CHECK(2 == s.angle && 2 == s.angular_velocity && 0 == remaining);
    /* 恰好转到目标保留角速度，下一次零角差调用也不清除。 */
    CHECK(RW_OK == rw_turret_turn(&s,2,1,&remaining));
    CHECK(2 == s.angular_velocity && 0 == remaining);
    s=(rw_turret_motion){0,0,3,3,1};
    CHECK(RW_OK == rw_turret_turn(&s,2,1,&remaining));
    CHECK(2 == s.angle && 0 == s.angular_velocity && 0 == remaining);
    s=(rw_turret_motion){0,-4,8,1,2};
    CHECK(RW_OK == rw_turret_turn(&s,1,1,&remaining));
    CHECK(1 == s.angle && 0 == s.angular_velocity && 0 == remaining);
    s=(rw_turret_motion){0,-4,8,1,2};
    CHECK(RW_OK == rw_turret_turn(&s,1,.25f,&remaining));
    CHECK(-.9375f == s.angle && -3.75f == s.angular_velocity && 1.9375f == remaining);
    s=(rw_turret_motion){0,4,8,1,2};
    CHECK(RW_OK == rw_turret_turn(&s,1,.25f,&remaining));
    CHECK(.875f == s.angle && 3.5f == s.angular_velocity && .125f == remaining);
    s=(rw_turret_motion){0,1,8,1,0};
    CHECK(RW_OK == rw_turret_turn(&s,10,1,&remaining));
    CHECK(1 == s.angle && 1 == s.angular_velocity && 9 == remaining);
    s=(rw_turret_motion){0,1,8,1,-0.0f};
    CHECK(RW_OK == rw_turret_turn(&s,10,1,&remaining));
    CHECK(2 == s.angle && 2 == s.angular_velocity && 8 == remaining);
    s=(rw_turret_motion){-0.0f,-0.0f,2,-1,-1};
    CHECK(RW_OK == rw_turret_turn(&s,0,0,&remaining));
    CHECK(signbit(s.angle) && signbit(s.angular_velocity) && 0 == remaining);

    rw_turret_motion before=s;
    remaining=99;
    CHECK(RW_INVALID == rw_turret_turn(NULL,0,1,&remaining));
    CHECK(RW_INVALID == rw_turret_turn(&s,0,1,NULL));
    CHECK(RW_INVALID == rw_turret_turn(&s,NAN,1,&remaining));
    CHECK(RW_INVALID == rw_turret_turn(&s,0,-1,&remaining));
    CHECK(RW_INVALID == rw_turret_turn(&s,0,INFINITY,&remaining));
    CHECK(RW_INVALID == rw_turret_turn(&s,0,1,&s.angle));
    CHECK(!memcmp(&before,&s,sizeof(s)) && 99 == remaining);
    s.turn_speed=-1; before=s;
    CHECK(RW_INVALID == rw_turret_turn(&s,0,1,&remaining));
    CHECK(!memcmp(&before,&s,sizeof(s)) && 99 == remaining);
    s=(rw_turret_motion){1000000,0,360,-1,-1}; before=s;
    CHECK(RW_INVALID == rw_turret_turn(&s,0,1,&remaining));
    CHECK(!memcmp(&before,&s,sizeof(s)) && 99 == remaining);
    s=(rw_turret_motion){0,0,2,1,1}; before=s;
    CHECK(0 == fesetround(FE_DOWNWARD));
    CHECK(RW_FLOAT_ENV == rw_turret_turn(&s,10,1,&remaining));
    CHECK(0 == fesetround(FE_TONEAREST));
    CHECK(!memcmp(&before,&s,sizeof(s)) && 99 == remaining);
    return 0;
}

static rw_unit_state world_unit(uint32_t id) {
    return (rw_unit_state){.motion={.y_scale=1}, .id=id, .radius=1, .mass=1,
        .flags=RW_UNIT_ACTIVE | RW_UNIT_ORDERABLE};
}

static int world_health(void) {
    rw_world_config config={.capacity=2,.map_width=64,.map_height=64,.tile_width=20,.tile_height=20,.time_ms=41};
    rw_world *w=NULL;
    CHECK(RW_OK == rw_world_create(&config,&w));
    rw_unit_state a=world_unit(1),b=world_unit(2),read_unit;
    rw_collision_state collision;
    CHECK(RW_OK == rw_world_add(w,&a) && RW_OK == rw_world_add(w,&b));
    rw_health_state s={.health=100,.max_health=100,.shield=10,.max_shield=10,.build_progress=1};
    rw_health_state read={.health=77},before=read;
    CHECK(RW_NOT_FOUND == rw_world_get_health(w,1,&read));
    CHECK(!memcmp(&before,&read,sizeof(read)));
    CHECK(RW_OK == rw_world_set_health(w,1,&s));
    rw_damage_factors factors={2,.5f,3};
    rw_damage_result r={0};
    CHECK(RW_OK == rw_world_health_damage(w,1,6,&factors,2,&r));
    CHECK(RW_OK == rw_world_get_health(w,1,&read));
    CHECK(read.health==97 && read.shield==0 && read.last_attacker_id==2 && read.last_damage_ms==41);
    CHECK(r.remaining==-2 && !r.death_requested);
    before=read;
    rw_damage_result result_before=r;
    CHECK(RW_NOT_FOUND == rw_world_health_damage(w,1,1,NULL,99,&r));
    CHECK(!memcmp(&result_before,&r,sizeof(r)));
    CHECK(RW_OK == rw_world_get_health(w,1,&read) && !memcmp(&before,&read,sizeof(read)));
    read.last_attacker_id=99;
    CHECK(RW_NOT_FOUND == rw_world_set_health(w,1,&read));
    CHECK(RW_OK == rw_world_get_health(w,1,&read) && !memcmp(&before,&read,sizeof(read)));
    CHECK(RW_OK == rw_world_remove(w,2));
    /* 只有伤害来源引用时，扩容/回收也不能重用已移除攻击者的身份。 */
    for (uint32_t id=3;id<40;++id) {
        rw_unit_state temporary=world_unit(id);
        CHECK(RW_OK == rw_world_add(w,&temporary));
        CHECK(RW_OK == rw_world_remove(w,id));
    }
    CHECK(RW_INVALID == rw_world_add(w,&b));
    CHECK(RW_OK == rw_world_health_damage(w,1,1,NULL,2,&r));
    CHECK(RW_OK == rw_world_step(w,1));
    CHECK(RW_OK == rw_world_health_repair(w,1,5,NULL));
    CHECK(RW_OK == rw_world_get_health(w,1,&read));
    CHECK(read.health==96 && read.shield==5 && read.last_attacker_id==2 && read.last_damage_ms==41);
    CHECK(RW_OK == rw_world_health_damage(w,1,0,NULL,0,&r));
    CHECK(RW_OK == rw_world_get_health(w,1,&read) && read.last_damage_ms==57 && read.last_attacker_id==0);
    /* 后续帧失败保留生命值、时钟和投影标志。 */
    b=world_unit(100); b.flags|=RW_UNIT_CAN_MOVE;
    b.motion.x=1000000; b.motion.speed=1; b.motion.throttle=1;
    CHECK(RW_OK == rw_world_add(w,&b));
    before=read;
    CHECK(RW_INVALID == rw_world_step(w,1));
    CHECK(RW_OK == rw_world_get_health(w,1,&read) && !memcmp(&before,&read,sizeof(read)));
    CHECK(RW_OK == rw_world_get(w,1,&read_unit,&collision));
    read_unit.flags^=RW_UNIT_DEAD;
    CHECK(RW_INVALID == rw_world_set(w,&read_unit));
    read_unit.flags^=RW_UNIT_DEAD | RW_UNIT_ACTIVE;
    CHECK(RW_INVALID == rw_world_set(w,&read_unit));
    read.dead=1; read.build_progress=.5f;
    CHECK(RW_OK == rw_world_set_health(w,1,&read));
    CHECK(RW_OK == rw_world_get(w,1,&read_unit,&collision));
    CHECK((read_unit.flags & (RW_UNIT_DEAD|RW_UNIT_ACTIVE))==RW_UNIT_DEAD);
    CHECK(RW_OK == rw_world_health_damage(w,1,1000,NULL,0,&r) && !r.death_requested);
    CHECK(RW_OK == rw_world_get_health(w,1,&read) && read.dead==1 && read.health==0);
    read.dead=0; read.build_progress=1; read.health=1;
    CHECK(RW_OK == rw_world_set_health(w,1,&read));
    CHECK(RW_OK == rw_world_health_damage(w,1,2,NULL,0,&r) && r.death_requested);
    CHECK(RW_OK == rw_world_get_health(w,1,&read) && read.dead==0 && read.health==0);
    before=read;
    CHECK(RW_INVALID == rw_world_health_damage(w,1,1,&factors,0,(rw_damage_result *)&factors));
    CHECK(RW_INVALID == rw_world_health_repair(w,1,-1,NULL));
    read.health=NAN;
    CHECK(RW_INVALID == rw_world_set_health(w,1,&read));
    CHECK(RW_OK == rw_world_get_health(w,1,&read) && !memcmp(&before,&read,sizeof(read)));
    CHECK(RW_OK == rw_world_remove(w,1));
    CHECK(RW_NOT_FOUND == rw_world_get_health(w,1,&read));
    rw_world_destroy(w);
    CHECK(RW_INVALID == rw_world_get_health(NULL,1,&read));
    CHECK(RW_INVALID == rw_world_set_health(NULL,1,&read));
    CHECK(RW_INVALID == rw_world_health_damage(NULL,1,1,NULL,0,&r));
    CHECK(RW_INVALID == rw_world_health_repair(NULL,1,1,NULL));
    return 0;
}

static int lifecycle(void) {
    rw_world_config config={2,64,64,20,20,INT32_MIN,0};
    rw_world *w=NULL;
    CHECK(RW_OK == rw_world_create(&config,&w));
    rw_unit_state a=world_unit(1),b=world_unit(2);
    a.flags|=RW_UNIT_COLLIDABLE; b.team=1;
    CHECK(RW_OK == rw_world_add(w,&a) && RW_OK == rw_world_add(w,&b));
    rw_health_state health={.health=100,.max_health=100,.build_progress=1};
    CHECK(RW_OK == rw_world_set_health(w,1,&health));
    health.build_progress=.5f;
    CHECK(RW_OK == rw_world_set_health(w,2,&health));
    CHECK(RW_OK == rw_world_enable_lifecycle(w,1,RW_DEATH_KEEP_WRECK|RW_DEATH_CLEAR_COLLIDABLE,1));
    CHECK(RW_OK == rw_world_enable_lifecycle(w,2,0,1));
    CHECK(RW_INVALID == rw_world_enable_lifecycle(w,1,0,1));
    health.dead=1;
    CHECK(RW_INVALID == rw_world_set_health(w,2,&health));
    rw_team_unit_counts counts;
    CHECK(RW_OK == rw_world_team_unit_counts(w,0,&counts));
    CHECK(counts.total==1 && counts.completed==1 && counts.incomplete==0);
    CHECK(RW_OK == rw_world_team_unit_counts(w,1,&counts));
    CHECK(counts.total==1 && counts.completed==0 && counts.incomplete==1);
    rw_object_state object,before;
    CHECK(RW_OK == rw_world_get_object(w,1,&before));
    CHECK(RW_OK == rw_world_check_death(w,1));
    CHECK(RW_OK == rw_world_get_object(w,1,&object));
    CHECK(!memcmp(&before,&object,sizeof(object)));
    rw_damage_result result={99,7},old=result;
    rw_damage_factors factors={1,1,1};
    CHECK(RW_INVALID == rw_world_damage(w,1,1,&factors,2,(rw_damage_result *)&factors));
    CHECK(RW_NOT_FOUND == rw_world_damage(w,1,200,NULL,99,&result));
    CHECK(!memcmp(&old,&result,sizeof(result)));
    CHECK(0 == fesetround(FE_DOWNWARD));
    CHECK(RW_FLOAT_ENV == rw_world_kill(w,1));
    CHECK(0 == fesetround(FE_TONEAREST));
    CHECK(RW_OK == rw_world_get_object(w,1,&object));
    CHECK(!memcmp(&before,&object,sizeof(object)));
    CHECK(RW_OK == rw_world_collide(w,0,INT32_MIN,0));
    CHECK(RW_OK == rw_world_damage(w,1,101,NULL,2,&result));
    CHECK(result.remaining==1 && result.death_requested==1);
    CHECK(1 == rw_world_count(w) && 2 == rw_world_object_count(w));
    CHECK(RW_OK == rw_world_get_object(w,1,&object));
    CHECK(object.health.dead && object.health.health==0 && object.health.last_attacker_id==2);
    CHECK(object.lifecycle.death_ms==INT32_MIN && !object.lifecycle.listed && object.lifecycle.present);
    CHECK(!object.lifecycle.removed && !object.lifecycle.team_registered);
    CHECK(object.collision.cell_x==-1 && object.collision.cell_y==-1);
    CHECK(!(object.unit.flags & RW_UNIT_COLLIDABLE) && (object.unit.flags & RW_UNIT_DEAD));
    CHECK(RW_NOT_FOUND == rw_world_get_health(w,1,&health));
    CHECK(RW_OK == rw_world_team_unit_counts(w,0,&counts) && counts.total==0);
    CHECK(RW_OK == rw_world_collide(w,0,-1,0));
    CHECK(RW_OK == rw_world_check_death(w,1));
    CHECK(RW_OK == rw_world_get_object(w,1,&object) && object.lifecycle.death_ms==INT32_MIN);
    CHECK(RW_OK == rw_world_kill(w,1));
    CHECK(RW_OK == rw_world_get_object(w,1,&object) && object.lifecycle.death_ms==-1);
    CHECK(RW_OK == rw_world_kill(w,2));
    CHECK(0 == rw_world_count(w) && 1 == rw_world_object_count(w));
    CHECK(RW_OK == rw_world_get_object(w,2,&object));
    CHECK(object.lifecycle.removed && !object.lifecycle.present && object.health.dead);
    CHECK(RW_OK == rw_world_team_unit_counts(w,1,&counts) && counts.total==0);
    uint32_t id=0;
    CHECK(RW_OK == rw_world_object_id_at(w,0,&id) && id==1);
    /* 残骸是根，受击来源也是引用；回收不能覆盖它们或改变全对象顺序。 */
    for (uint32_t next=3;next<30;++next) {
        rw_unit_state temp=world_unit(next);
        CHECK(RW_OK == rw_world_add(w,&temp));
        CHECK(RW_OK == rw_world_object_id_at(w,1,&id) && id==next);
        CHECK(RW_OK == rw_world_remove(w,next));
    }
    CHECK(RW_OK == rw_world_get_object(w,1,&object));
    CHECK(RW_OK == rw_world_get_object(w,2,&object));
    CHECK(RW_INVALID == rw_world_add(w,&b));
    CHECK(RW_OK == rw_world_remove_wreck(w,1));
    CHECK(0 == rw_world_object_count(w));
    CHECK(RW_OK == rw_world_get_object(w,1,&object) && object.lifecycle.removed);
    for (uint32_t next=30;next<60;++next) {
        rw_unit_state temp=world_unit(next);
        CHECK(RW_OK == rw_world_add(w,&temp) && RW_OK == rw_world_remove(w,next));
    }
    CHECK(RW_NOT_FOUND == rw_world_get_object(w,1,&object));
    CHECK(RW_NOT_FOUND == rw_world_get_object(w,2,&object));
    CHECK(RW_OK == rw_world_add(w,&b));
    health=(rw_health_state){.health=-2,.max_health=100,.build_progress=1};
    CHECK(RW_OK == rw_world_set_health(w,2,&health));
    CHECK(RW_OK == rw_world_enable_lifecycle(w,2,RW_DEATH_KEEP_WRECK,0));
    CHECK(RW_OK == rw_world_check_death(w,2));
    CHECK(RW_OK == rw_world_get_object(w,2,&object) && object.health.health==-2);
    rw_world_destroy(w);
    CHECK(RW_INVALID == rw_world_kill(NULL,1));
    CHECK(RW_INVALID == rw_world_check_death(NULL,1));
    CHECK(RW_INVALID == rw_world_get_object(NULL,1,&object));
    return 0;
}

static int attachment_transforms(void) {
    rw_world_config cfg={3,64,64,20,20,0,0};
    rw_world *w=NULL;
    CHECK(RW_OK == rw_world_create(&cfg,&w));
    for (uint32_t id=1; id<=3; ++id) {
        rw_unit_state u=world_unit(id);
        u.flags &= ~(uint32_t)(RW_UNIT_COLLIDABLE|RW_UNIT_CAN_MOVE);
        u.flags |= RW_UNIT_MOBILE;
        u.motion.x=u.motion.y=u.motion.heading=0;
        rw_health_state h={.health=100,.max_health=100,.build_progress=1};
        CHECK(RW_OK == rw_world_add(w,&u));
        CHECK(RW_OK == rw_world_set_health(w,id,&h));
        CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK,1));
    }
    uint32_t keep=1;
    rw_attachment_transform transform={.x=20,.y=100,.height=40,.blend_duration_ms=500,.rotate_with_parent=1};
    CHECK(32 == rw_attachment_transform_size());
    CHECK(RW_OK == rw_world_configure_attachments(w,1,&keep,1,1));
    CHECK(RW_INVALID == rw_world_set_attachment_transforms(w,1,&transform,0));
    transform.x=NAN;
    CHECK(RW_INVALID == rw_world_set_attachment_transforms(w,1,&transform,1));
    transform.x=20;
    CHECK(RW_OK == rw_world_set_attachment_transforms(w,1,&transform,1));
    CHECK(RW_OK == rw_world_set_height(w,1,60));
    CHECK(RW_INVALID == rw_world_set_height(w,1,INFINITY));
    CHECK(RW_OK == rw_world_attach(w,1,2,0));
    CHECK(RW_INVALID == rw_world_set_attachment_transforms(w,1,&transform,1));
    /* 零步长仍混合 5%，世界推进与单父入口必须共用原版空间变换。 */
    CHECK(RW_OK == rw_world_step(w,0));
    rw_object_state child;
    float height;
    CHECK(RW_OK == rw_world_get_object(w,2,&child));
    CHECK(fabsf(child.unit.motion.x-5)<.01f && fabsf(child.unit.motion.y-1)<.01f);
    CHECK(RW_OK == rw_world_get_height(w,2,&height) && height==5);
    CHECK(RW_OK == rw_world_collide(w,0,500,0));
    CHECK(RW_OK == rw_world_update_attachments(w,1));
    CHECK(RW_OK == rw_world_get_object(w,2,&child) && fabsf(child.unit.motion.x-9.75f)<.01f);
    CHECK(RW_OK == rw_world_collide(w,0,501,0));
    CHECK(RW_OK == rw_world_update_attachments(w,1));
    CHECK(RW_OK == rw_world_get_object(w,2,&child));
    CHECK(fabsf(child.unit.motion.x-100)<.1f && fabsf(child.unit.motion.y-20)<.1f);
    CHECK(RW_OK == rw_world_get_height(w,2,&height) && height==100);
    rw_unit_state parent; rw_collision_state collision;
    CHECK(RW_OK == rw_world_get(w,1,&parent,&collision));
    parent.motion.heading=90;
    CHECK(RW_OK == rw_world_set(w,&parent));
    CHECK(RW_OK == rw_world_update_attachments(w,1));
    CHECK(RW_OK == rw_world_get_object(w,2,&child) && child.unit.motion.heading==90);
    CHECK(fabsf(child.unit.motion.x+20)<.1f && fabsf(child.unit.motion.y-100)<.1f);
    /* 事件失败发生在空间变换之后，必须连父朝向历史、子位置及高度一并回滚。 */
    rw_object_state before=child;
    rw_event_listener listener={RW_EVENT_NEW_MESSAGE,RW_EVENT_ADD_ENERGY,1,RW_MESSAGE_NONE,FLT_MAX};
    rw_event_state event={1,FLT_MAX,1};
    CHECK(RW_OK == rw_world_set_events(w,1,&event,&listener));
    CHECK(RW_OK == rw_world_emit_event(w,1,RW_EVENT_NEW_MESSAGE,0));
    parent.motion.heading=180;
    CHECK(RW_OK == rw_world_set(w,&parent));
    CHECK(RW_OK == rw_world_set_height(w,1,70));
    CHECK(RW_INVALID == rw_world_step(w,1));
    CHECK(RW_OK == rw_world_get_object(w,2,&child) && !memcmp(&before,&child,sizeof(child)));
    CHECK(RW_OK == rw_world_get_height(w,2,&height) && height==100);
    rw_attachment_state state; rw_attachment_slot slot;
    CHECK(RW_OK == rw_world_get_attachments(w,1,&state,&slot,1) && state.parent_heading==90);
    int32_t ms,tick;
    CHECK(RW_OK == rw_world_clock(w,&ms,&tick) && ms==501 && tick==0);
    rw_world_destroy(w);
    return 0;
}

static int attachment_transform_boundaries(void) {
    rw_world_config cfg={3,64,64,20,20,-1,0};
    rw_world *w=NULL;
    CHECK(RW_OK == rw_world_create(&cfg,&w));
    for (uint32_t id=1; id<=3; ++id) {
        rw_unit_state u=world_unit(id);
        u.flags &= ~(uint32_t)(RW_UNIT_COLLIDABLE|RW_UNIT_CAN_MOVE|RW_UNIT_MOBILE);
        u.motion.heading=0;
        rw_health_state h={.health=100,.max_health=100,.build_progress=1};
        CHECK(RW_OK == rw_world_add(w,&u));
        CHECK(RW_OK == rw_world_set_health(w,id,&h));
        if (id==3) {
            rw_unit_footprint footprint={.kind=RW_FOOTPRINT_BUILDING};
            CHECK(RW_OK == rw_world_set_footprint(w,id,&footprint));
        }
        CHECK(RW_OK == rw_world_enable_lifecycle(w,id,
            RW_DEATH_KEEP_WRECK|(id==3 ? RW_DEATH_BUILDING:0),id!=3));
    }
    uint32_t keep[]={1,1};
    rw_attachment_transform transforms[]={{.height=10,.lock_rotation=1,.idle_dir=45},
        {.rotate_with_parent=1}};
    CHECK(RW_OK == rw_world_configure_attachments(w,1,keep,2,1));
    CHECK(RW_OK == rw_world_set_attachment_transforms(w,1,transforms,2));
    CHECK(RW_OK == rw_world_attach(w,1,2,0));
    CHECK(RW_OK == rw_world_attach(w,1,3,1));
    rw_object_state parent, before[2], after;
    CHECK(RW_OK == rw_world_get_object(w,1,&parent));
    parent.unit.motion.heading=90;
    CHECK(RW_OK == rw_world_set(w,&parent.unit));
    CHECK(RW_OK == rw_world_update_attachments(w,1));
    CHECK(RW_OK == rw_world_get_object(w,2,&before[0]) && before[0].unit.motion.heading==135);
    CHECK(RW_OK == rw_world_get_object(w,3,&before[1]) && before[1].unit.motion.heading==0);
    /* 普通非移动单位仍旋转；末槽写入后首槽越界，单父和整帧均不能留下部分状态。 */
    before[1].health.build_progress=.25f;
    CHECK(RW_OK == rw_world_set_health(w,3,&before[1].health));
    CHECK(RW_OK == rw_world_set_paid_build_progress(w,3,.125f));
    CHECK(RW_OK == rw_world_get_object(w,3,&before[1]) && !before[1].lifecycle.team_registered);
    parent.unit.motion.heading=180;
    CHECK(RW_OK == rw_world_set(w,&parent.unit));
    CHECK(RW_OK == rw_world_set_height(w,1,999995));
    for (int step=0; step<2; ++step) {
        CHECK(RW_INVALID == (step ? rw_world_step(w,0):rw_world_update_attachments(w,1)));
        float paid;
        CHECK(RW_OK == rw_world_get_paid_build_progress(w,3,&paid) && paid==.125f);
        for (uint32_t id=2; id<=3; ++id) {
            float height;
            CHECK(RW_OK == rw_world_get_object(w,id,&after) && !memcmp(&before[id-2],&after,sizeof(after)));
            CHECK(RW_OK == rw_world_get_height(w,id,&height) && height==(id==2 ? 10:0));
        }
        rw_attachment_state state; rw_attachment_slot slots[2];
        CHECK(RW_OK == rw_world_get_attachments(w,1,&state,slots,2) && state.parent_heading==90);
        int32_t ms,tick;
        CHECK(RW_OK == rw_world_clock(w,&ms,&tick) && ms==-1 && tick==0);
    }
    rw_world_destroy(w);
    return 0;
}

static int attachment_build(void) {
    rw_world_config cfg={4,64,64,20,20,123,0};
    rw_world *w=NULL;
    CHECK(RW_OK == rw_world_create(&cfg,&w));
    rw_health_state h={.health=100,.max_health=100};
    for (uint32_t id=1; id<=4; ++id) {
        rw_unit_state u=world_unit(id);
        h.build_progress=id==1 ? .5f : id==2 ? .25f : 1;
        CHECK(RW_OK == rw_world_add(w,&u));
        CHECK(RW_OK == rw_world_set_health(w,id,&h));
        CHECK(RW_OK == rw_world_enable_lifecycle(w,id,0,id==1));
    }
    uint32_t keep[]={1,1,1};
    CHECK(RW_OK == rw_world_configure_attachments(w,1,keep,3,1));
    float paid=99;
    CHECK(RW_NOT_FOUND == rw_world_get_paid_build_progress(w,9,&paid) && paid==99);
    CHECK(RW_INVALID == rw_world_get_paid_build_progress(w,1,NULL));
    CHECK(RW_INVALID == rw_world_set_paid_build_progress(w,2,NAN));
    CHECK(RW_OK == rw_world_get_paid_build_progress(w,2,&paid) && paid==1);
    CHECK(RW_OK == rw_world_set_attachment_build(w,1,(uint32_t[]){0,0,0},3));
    CHECK(RW_OK == rw_world_configure_attachments(w,1,keep,3,1));
    CHECK(RW_OK == rw_world_configure_attachments(w,2,keep,2,1));
    uint32_t enabled[]={0,1};
    CHECK(RW_INVALID == rw_world_set_attachment_build(w,2,enabled,1));
    CHECK(RW_INVALID == rw_world_set_attachment_build(w,2,(uint32_t[]){1,2},2));
    CHECK(RW_OK == rw_world_set_attachment_build(w,2,enabled,2));
    enabled[0]=1;
    rw_attachment_transform transforms[]={{.height=10},{.height=5}};
    CHECK(RW_OK == rw_world_set_attachment_transforms(w,2,transforms,2));
    /* 重设槽定义恢复默认值，普通挂载直到更新时才传播进度。 */
    CHECK(RW_OK == rw_world_attach(w,1,2,0));
    rw_object_state child;
    CHECK(RW_OK == rw_world_get_object(w,2,&child) && child.health.build_progress==.25f);
    CHECK(RW_OK == rw_world_update_attachments(w,1));
    CHECK(RW_OK == rw_world_get_object(w,2,&child) && child.health.build_progress==.5f);
    CHECK(!child.lifecycle.team_registered && !(child.unit.flags & RW_UNIT_ACTIVE));
    CHECK(RW_OK == rw_world_get_paid_build_progress(w,2,&paid) && paid==.5f);
    CHECK(RW_INVALID == rw_world_set_attachment_build(w,1,keep,3));
    uint32_t ids[]={4,3};
    CHECK(RW_INVALID == rw_world_attach_created(w,2,NULL,2));
    CHECK(RW_INVALID == rw_world_attach_created(w,2,(uint32_t[]){2,3},2));
    CHECK(RW_INVALID == rw_world_attach_created(w,2,(uint32_t[]){1,3},2));
    CHECK(RW_INVALID == rw_world_attach_created(w,2,ids,1));
    CHECK(RW_INVALID == rw_world_attach_created(w,2,(uint32_t[]){3,3},2));
    CHECK(RW_NOT_FOUND == rw_world_attach_created(w,2,(uint32_t[]){9,3},2));
    CHECK(RW_OK == rw_world_set_height(w,2,999995));
    CHECK(RW_INVALID == rw_world_attach_created(w,2,ids,2));
    rw_attachment_state state;
    CHECK(RW_OK == rw_world_get_attachments(w,3,&state,NULL,0) && state.parent_id==0);
    CHECK(RW_OK == rw_world_get_object(w,3,&child) && child.health.build_progress==1);
    CHECK(!child.lifecycle.team_registered && (child.unit.flags & RW_UNIT_ACTIVE));
    CHECK(RW_OK == rw_world_get_paid_build_progress(w,3,&paid) && paid==1);
    CHECK(RW_OK == rw_world_set_height(w,2,0));
    CHECK(RW_OK == rw_world_attach_created(w,2,ids,2));
    CHECK(RW_OK == rw_world_get_attachments(w,3,&state,NULL,0) && state.attached_ms==-9999);
    CHECK(RW_OK == rw_world_get_object(w,3,&child) && child.health.build_progress==.5f);
    CHECK(child.lifecycle.team_registered && !(child.unit.flags & RW_UNIT_ACTIVE));
    CHECK(RW_OK == rw_world_get_paid_build_progress(w,3,&paid) && paid==.5f);
    CHECK(RW_OK == rw_world_get_object(w,4,&child) && child.health.build_progress==1);
    CHECK(RW_OK == rw_world_get_height(w,4,&paid) && paid==10);
    rw_team_unit_counts counts;
    CHECK(RW_OK == rw_world_team_unit_counts(w,0,&counts));
    CHECK(counts.total==2 && counts.incomplete==2 && counts.completed==0);
    h.build_progress=-0.0f;
    CHECK(RW_OK == rw_world_set_health(w,1,&h));
    CHECK(RW_OK == rw_world_step(w,0));
    CHECK(RW_OK == rw_world_get_object(w,3,&child) && signbit(child.health.build_progress));
    CHECK(RW_OK == rw_world_get_paid_build_progress(w,3,&paid) && paid==0 && signbit(paid));
    h.build_progress=1.25f;
    CHECK(RW_OK == rw_world_set_health(w,1,&h));
    CHECK(RW_OK == rw_world_step(w,0));
    CHECK(RW_OK == rw_world_get_object(w,2,&child) && child.health.build_progress==1);
    CHECK(child.lifecycle.team_registered && (child.unit.flags & RW_UNIT_ACTIVE));
    CHECK(RW_OK == rw_world_get_paid_build_progress(w,2,&paid) && paid==1.25f);
    CHECK(RW_OK == rw_world_get_paid_build_progress(w,3,&paid) && paid==1);
    CHECK(RW_OK == rw_world_team_unit_counts(w,0,&counts));
    CHECK(counts.total==3 && counts.incomplete==0 && counts.completed==3);
    h.build_progress=.75f;
    CHECK(RW_OK == rw_world_set_health(w,1,&h));
    CHECK(RW_OK == rw_world_update_attachments(w,1));
    CHECK(RW_OK == rw_world_get_object(w,2,&child) && child.health.build_progress==1);
    CHECK(RW_OK == rw_world_get_paid_build_progress(w,2,&paid) && paid==1.25f);
    CHECK(RW_OK == rw_world_get_paid_build_progress(w,1,&paid) && paid==1);
    CHECK(RW_INVALID == rw_world_set_build_progress(w,4,NAN));
    CHECK(RW_NOT_FOUND == rw_world_set_build_progress(w,9,.25f));
    CHECK(RW_OK == rw_world_set_build_progress(w,4,1.25f));
    CHECK(RW_OK == rw_world_get_object(w,4,&child) && child.health.build_progress==1);
    CHECK(!child.lifecycle.team_registered);
    CHECK(RW_OK == rw_world_set_build_progress(w,4,-0.0f));
    CHECK(RW_OK == rw_world_get_object(w,4,&child) && signbit(child.health.build_progress));
    CHECK(child.lifecycle.team_registered && !(child.unit.flags & RW_UNIT_ACTIVE));
    CHECK(RW_OK == rw_world_get_paid_build_progress(w,4,&paid) && paid==1);
    CHECK(RW_OK == rw_world_set_build_progress(w,4,1.25f));
    CHECK(RW_OK == rw_world_get_object(w,4,&child) && child.health.build_progress==1);
    CHECK(child.unit.flags & RW_UNIT_ACTIVE);
    CHECK(RW_OK == rw_world_set_build_progress(w,2,.375f));
    CHECK(RW_OK == rw_world_attach_created(w,1,(uint32_t[]){0,0,0},3));
    CHECK(RW_OK == rw_world_get_object(w,2,&child) && child.health.build_progress==.375f);
    rw_world_destroy(w);
    return 0;
}

static int attachment_targets(void) {
    rw_world_config cfg={4,64,64,20,20,-1,0};
    rw_world *w=NULL;
    CHECK(RW_OK == rw_world_create(&cfg,&w));
    for (uint32_t id=1; id<=4; ++id) {
        rw_unit_state u=world_unit(id);
        rw_health_state h={.health=100,.max_health=100,.build_progress=1};
        CHECK(RW_OK == rw_world_add(w,&u));
        CHECK(RW_OK == rw_world_set_health(w,id,&h));
        CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK,1));
    }
    uint32_t keep[]={1,1}, rules[]={RW_ATTACHMENT_ONLY_PARENT_TARGET,RW_ATTACHMENT_INHERIT_TARGET_IF_EMPTY};
    CHECK(RW_OK == rw_world_configure_attachments(w,1,keep,2,1));
    CHECK(RW_INVALID == rw_world_set_attachment_targets(w,1,rules,1));
    rules[0]=4;
    CHECK(RW_INVALID == rw_world_set_attachment_targets(w,1,rules,2));
    rules[0]=RW_ATTACHMENT_ONLY_PARENT_TARGET;
    CHECK(RW_OK == rw_world_set_attachment_targets(w,1,rules,2));
    CHECK(RW_OK == rw_world_attach(w,1,2,0));
    CHECK(RW_OK == rw_world_attach(w,1,3,1));
    CHECK(RW_INVALID == rw_world_set_attachment_targets(w,1,rules,2));
    rw_target_state target={4,0,0}, state;
    CHECK(RW_OK == rw_world_set_targets(w,1,&target,NULL));
    CHECK(RW_OK == rw_world_set_target_timer(w,3,7));
    CHECK(RW_INVALID == rw_world_set_target_timer(w,3,NAN));
    /* 未配置空间变换也能独立继承目标；空目标继承不能重置原索敌计时。 */
    CHECK(RW_OK == rw_world_update_attachments(w,1));
    float timer;
    CHECK(RW_OK == rw_world_get_targets(w,2,&state,NULL,0) && state.attack_target_id==4);
    CHECK(RW_OK == rw_world_get_target_timer(w,2,&timer) && timer==5);
    CHECK(RW_OK == rw_world_get_targets(w,3,&state,NULL,0) && state.attack_target_id==4);
    CHECK(RW_OK == rw_world_get_target_timer(w,3,&timer) && timer==7);
    target.attack_target_id=0;
    CHECK(RW_OK == rw_world_set_targets(w,1,&target,NULL));
    CHECK(RW_OK == rw_world_set_target_timer(w,2,-0.0f));
    CHECK(RW_OK == rw_world_update_attachments(w,1));
    CHECK(RW_OK == rw_world_get_targets(w,2,&state,NULL,0) && !state.attack_target_id);
    CHECK(RW_OK == rw_world_get_target_timer(w,2,&timer) && timer==5);
    CHECK(RW_OK == rw_world_get_targets(w,3,&state,NULL,0) && state.attack_target_id==4);
    CHECK(RW_OK == rw_world_get_target_timer(w,3,&timer) && timer==7);
    /* 正常帧必须自动执行目标更新，且不额外递减武器阶段才维护的计时。 */
    target.attack_target_id=4;
    CHECK(RW_OK == rw_world_set_targets(w,1,&target,NULL));
    CHECK(RW_OK == rw_world_step(w,1));
    CHECK(RW_OK == rw_world_get_targets(w,2,&state,NULL,0) && state.attack_target_id==4);
    CHECK(RW_OK == rw_world_get_target_timer(w,2,&timer) && timer==5);
    CHECK(RW_OK == rw_world_get_target_timer(w,3,&timer) && timer==7);
    target.attack_target_id=0;
    CHECK(RW_OK == rw_world_set_targets(w,2,&target,NULL));
    /* 帧末失败不能提交更早的目标复制和计时重置。 */
    target.attack_target_id=4;
    CHECK(RW_OK == rw_world_set_targets(w,1,&target,NULL));
    CHECK(RW_OK == rw_world_set_target_timer(w,2,9));
    rw_event_listener listener={RW_EVENT_NEW_MESSAGE,RW_EVENT_ADD_ENERGY,1,RW_MESSAGE_NONE,FLT_MAX};
    rw_event_state event={1,FLT_MAX,1};
    CHECK(RW_OK == rw_world_set_events(w,1,&event,&listener));
    CHECK(RW_OK == rw_world_emit_event(w,1,RW_EVENT_NEW_MESSAGE,0));
    CHECK(RW_INVALID == rw_world_step(w,0));
    CHECK(RW_OK == rw_world_get_targets(w,2,&state,NULL,0) && !state.attack_target_id);
    CHECK(RW_OK == rw_world_get_target_timer(w,2,&timer) && timer==9);
    rw_world_destroy(w);
    return 0;
}

static int target_timer_step(void) {
    rw_world_config cfg={8,64,64,20,20,0,0};
    rw_world *w=NULL;
    CHECK(RW_OK == rw_world_create(&cfg,&w));
    for (uint32_t id=1; id<=8; ++id) {
        rw_unit_state u=world_unit(id);
        if (id!=2) u.flags|=RW_UNIT_AUTO_TARGET;
        if (id==5) u.flags&=~(uint32_t)RW_UNIT_ACTIVE;
        if (id==6) u.flags|=RW_UNIT_TRANSPORTED;
        if (id==7) u.flags|=RW_UNIT_DEAD;
        CHECK(RW_OK == rw_world_add(w,&u));
    }
    rw_health_state health={.health=100,.max_health=100,.build_progress=.5f};
    CHECK(RW_OK == rw_world_set_health(w,8,&health));
    rw_unit_state read;
    rw_collision_state collision;
    CHECK(RW_OK == rw_world_get(w,8,&read,&collision) && !(read.flags&RW_UNIT_ACTIVE));
    rw_unit_state invalid=world_unit(9);
    invalid.flags=RW_UNIT_AUTO_TARGET|RW_UNIT_ACTIVE;
    CHECK(RW_INVALID == rw_world_add(w,&invalid));
    CHECK(RW_OK == rw_world_set_target_timer(w,1,7));
    CHECK(RW_OK == rw_world_set_target_timer(w,2,7));
    CHECK(RW_OK == rw_world_set_target_timer(w,3,-7));
    CHECK(RW_OK == rw_world_set_target_timer(w,4,-0.0f));
    CHECK(RW_OK == rw_world_set_target_timer(w,5,7));
    CHECK(RW_OK == rw_world_set_target_timer(w,6,7));
    CHECK(RW_OK == rw_world_set_target_timer(w,7,7));
    CHECK(RW_OK == rw_world_set_target_timer(w,8,7));
    CHECK(RW_OK == rw_world_set_attack_timer(w,1,7));
    CHECK(RW_OK == rw_world_set_attack_timer(w,2,13));
    CHECK(RW_OK == rw_world_set_attack_timer(w,3,-7));
    CHECK(RW_OK == rw_world_set_attack_timer(w,4,-0.0f));
    CHECK(RW_OK == rw_world_set_attack_timer(w,5,13));
    CHECK(RW_OK == rw_world_set_attack_timer(w,6,13));
    CHECK(RW_OK == rw_world_set_attack_timer(w,7,13));
    CHECK(RW_OK == rw_world_set_attack_timer(w,8,13));
    CHECK(RW_INVALID == rw_world_set_attack_timer(w,3,NAN));
    CHECK(RW_NOT_FOUND == rw_world_set_attack_timer(w,9,1));
    CHECK(RW_INVALID == rw_world_get_attack_timer(w,1,NULL));
    CHECK(RW_OK == rw_world_step(w,2));
    float timer,attack_timer;
    CHECK(RW_OK == rw_world_get_target_timer(w,1,&timer) && timer==5);
    CHECK(RW_OK == rw_world_get_target_timer(w,2,&timer) && timer==7);
    CHECK(RW_OK == rw_world_get_target_timer(w,3,&timer) && timer==-5);
    CHECK(RW_OK == rw_world_get_target_timer(w,4,&timer) && rw_float_bits(timer)==0);
    CHECK(RW_OK == rw_world_get_target_timer(w,5,&timer) && timer==7);
    CHECK(RW_OK == rw_world_get_target_timer(w,6,&timer) && timer==7);
    CHECK(RW_OK == rw_world_get_target_timer(w,7,&timer) && timer==7);
    CHECK(RW_OK == rw_world_get_target_timer(w,8,&timer) && timer==7);
    CHECK(RW_OK == rw_world_get_attack_timer(w,1,&attack_timer) && attack_timer==5);
    CHECK(RW_OK == rw_world_get_attack_timer(w,2,&attack_timer) && attack_timer==13);
    CHECK(RW_OK == rw_world_get_attack_timer(w,3,&attack_timer) && attack_timer==-5);
    CHECK(RW_OK == rw_world_get_attack_timer(w,4,&attack_timer) && rw_float_bits(attack_timer)==0);
    CHECK(RW_OK == rw_world_get_attack_timer(w,5,&attack_timer) && attack_timer==13);
    CHECK(RW_OK == rw_world_get_attack_timer(w,6,&attack_timer) && attack_timer==13);
    CHECK(RW_OK == rw_world_get_attack_timer(w,7,&attack_timer) && attack_timer==13);
    CHECK(RW_OK == rw_world_get_attack_timer(w,8,&attack_timer) && attack_timer==13);
    CHECK(RW_OK == rw_world_step(w,6));
    CHECK(RW_OK == rw_world_get_target_timer(w,1,&timer) && rw_float_bits(timer)==0);
    CHECK(RW_OK == rw_world_get_target_timer(w,3,&timer) && rw_float_bits(timer)==0);
    CHECK(RW_OK == rw_world_get_attack_timer(w,1,&attack_timer) && rw_float_bits(attack_timer)==0);
    CHECK(RW_OK == rw_world_get_attack_timer(w,3,&attack_timer) && rw_float_bits(attack_timer)==0);
    CHECK(RW_OK == rw_world_get_attack_timer(w,2,&attack_timer) && attack_timer==13);
    CHECK(RW_OK == rw_world_get_attack_timer(w,5,&attack_timer) && attack_timer==13);
    CHECK(RW_OK == rw_world_get_attack_timer(w,6,&attack_timer) && attack_timer==13);
    CHECK(RW_OK == rw_world_get_attack_timer(w,7,&attack_timer) && attack_timer==13);
    CHECK(RW_OK == rw_world_get_attack_timer(w,8,&attack_timer) && attack_timer==13);
    CHECK(RW_OK == rw_world_set_target_timer(w,1,9));
    CHECK(RW_OK == rw_world_set_attack_timer(w,1,17));
    rw_event_listener listener={RW_EVENT_NEW_MESSAGE,RW_EVENT_ADD_ENERGY,1,RW_MESSAGE_NONE,FLT_MAX};
    rw_event_state event={1,FLT_MAX,1};
    CHECK(RW_OK == rw_world_set_health(w,1,&(rw_health_state){.health=100,.max_health=100,.build_progress=1}));
    CHECK(RW_OK == rw_world_enable_lifecycle(w,1,RW_DEATH_KEEP_WRECK,1));
    CHECK(RW_OK == rw_world_set_events(w,1,&event,&listener));
    CHECK(RW_OK == rw_world_emit_event(w,1,RW_EVENT_NEW_MESSAGE,0));
    CHECK(RW_INVALID == rw_world_step(w,1));
    CHECK(RW_OK == rw_world_get_target_timer(w,1,&timer) && timer==9);
    CHECK(RW_OK == rw_world_get_attack_timer(w,1,&attack_timer) && attack_timer==17);
    rw_world_destroy(w);
    return 0;
}

static int attachment_transport(void) {
    rw_world_config cfg={5,64,64,20,20,-1,0};
    rw_world *w=NULL;
    CHECK(RW_OK == rw_world_create(&cfg,&w));
    for (uint32_t id=1; id<=5; ++id) {
        rw_unit_state u=world_unit(id);
        rw_health_state h={.health=100,.max_health=100,.build_progress=1};
        CHECK(RW_OK == rw_world_add(w,&u));
        CHECK(RW_OK == rw_world_set_health(w,id,&h));
        CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK,1));
    }
    uint32_t keep[]={1,1}, transport=77;
    CHECK(RW_NOT_FOUND == rw_world_get_transport_parent(w,1,&transport) && transport==77);
    CHECK(RW_OK == rw_world_configure_attachments(w,1,keep,2,1));
    CHECK(RW_OK == rw_world_attach(w,1,2,0));
    CHECK(RW_OK == rw_world_attach(w,1,3,1));
    CHECK(RW_NOT_FOUND == rw_world_set_transport_parent(w,1,99));
    CHECK(RW_OK == rw_world_set_transport_parent(w,1,4));
    rw_object_state state;
    CHECK(RW_OK == rw_world_get_object(w,2,&state));
    state.unit.flags |= RW_UNIT_TRANSPORTED;
    CHECK(RW_OK == rw_world_set(w,&state.unit));
    /* 裸运输标志无法恢复身份；末槽更新后遇到它也必须整体回滚。 */
    CHECK(RW_INVALID == rw_world_update_attachments(w,1));
    CHECK(RW_NOT_FOUND == rw_world_get_transport_parent(w,3,&transport) && transport==77);
    CHECK(RW_OK == rw_world_set_transport_parent(w,2,0));
    CHECK(RW_OK == rw_world_set_transport_parent(w,3,5));
    CHECK(RW_OK == rw_world_step(w,0));
    CHECK(RW_OK == rw_world_get_transport_parent(w,2,&transport) && transport==4);
    CHECK(RW_OK == rw_world_get_transport_parent(w,3,&transport) && transport==5);
    CHECK(RW_OK == rw_world_get_object(w,2,&state) && (state.unit.flags&RW_UNIT_TRANSPORTED));
    state.unit.flags &= ~(uint32_t)RW_UNIT_TRANSPORTED;
    CHECK(RW_INVALID == rw_world_set(w,&state.unit));
    /* 父退出运输时，保留直接由挂载父运输的子单位，清理其他运输引用。 */
    CHECK(RW_OK == rw_world_set_transport_parent(w,1,0));
    CHECK(RW_OK == rw_world_set_transport_parent(w,3,1));
    CHECK(RW_OK == rw_world_update_attachments(w,1));
    CHECK(RW_OK == rw_world_get_transport_parent(w,2,&transport) && !transport);
    CHECK(RW_OK == rw_world_get_transport_parent(w,3,&transport) && transport==1);
    CHECK(RW_OK == rw_world_get_object(w,2,&state) && !(state.unit.flags&RW_UNIT_TRANSPORTED));
    /* 帧末失败不能留下较早的运输引用及标志投影。 */
    CHECK(RW_OK == rw_world_set_transport_parent(w,1,4));
    rw_event_listener listener={RW_EVENT_NEW_MESSAGE,RW_EVENT_ADD_ENERGY,1,RW_MESSAGE_NONE,FLT_MAX};
    rw_event_state event={1,FLT_MAX,1};
    CHECK(RW_OK == rw_world_set_events(w,1,&event,&listener));
    CHECK(RW_OK == rw_world_emit_event(w,1,RW_EVENT_NEW_MESSAGE,0));
    CHECK(RW_INVALID == rw_world_step(w,0));
    CHECK(RW_OK == rw_world_get_transport_parent(w,2,&transport) && !transport);
    CHECK(RW_OK == rw_world_get_object(w,2,&state) && !(state.unit.flags&RW_UNIT_TRANSPORTED));
    /* 独占运输引用保留已移除对象，清空后在后续容量回收中释放。 */
    CHECK(RW_OK == rw_world_remove(w,4));
    rw_unit_state unit=world_unit(6);
    CHECK(RW_OK == rw_world_add(w,&unit));
    CHECK(RW_OK == rw_world_get_object(w,4,&state));
    CHECK(RW_OK == rw_world_set_transport_parent(w,1,0));
    for (uint32_t id=7; id<=12; ++id) {
        CHECK(RW_OK == rw_world_remove(w,id-1));
        unit.id=id;
        CHECK(RW_OK == rw_world_add(w,&unit));
    }
    CHECK(RW_NOT_FOUND == rw_world_get_object(w,4,&state));
    rw_world_destroy(w);
    return 0;
}

static int cargo_transfer(void) {
    rw_world *w=NULL;
    rw_world_config cfg={3,64,64,20,20,123,0};
    CHECK(RW_OK == rw_world_create(&cfg,&w));
    const rw_event_listener listeners[]={
        {RW_EVENT_TRANSPORTING_NEW_UNIT,RW_EVENT_ADD_ENERGY,0,0,1},
        {RW_EVENT_ENTERED_TRANSPORT,RW_EVENT_ADD_ENERGY,0,0,2},
        {RW_EVENT_TRANSPORT_UNLOADED_OR_REMOVED,RW_EVENT_ADD_ENERGY,0,0,4},
        {RW_EVENT_LEFT_TRANSPORT,RW_EVENT_ADD_ENERGY,0,0,8}};
    rw_event_state events={1,0,4};
    for (uint32_t id=1; id<=3; ++id) {
        rw_unit_state u=world_unit(id);
        rw_health_state h={.health=100,.max_health=100,.build_progress=1};
        CHECK(RW_OK == rw_world_add(w,&u));
        CHECK(RW_OK == rw_world_set_health(w,id,&h));
        CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK,0));
        CHECK(RW_OK == rw_world_set_events(w,id,&events,listeners));
    }
    CHECK(RW_INVALID == rw_world_load_cargo_unchecked(NULL,1,2));
    CHECK(RW_NOT_FOUND == rw_world_load_cargo_unchecked(w,1,4));
    CHECK(RW_NOT_FOUND == rw_world_remove_cargo(w,4,2));
    CHECK(RW_OK == rw_world_load_cargo_unchecked(w,1,2));
    CHECK(RW_OK == rw_world_load_cargo_unchecked(w,1,3));
    CHECK(RW_OK == rw_world_load_cargo_unchecked(w,1,2));
    uint32_t ids[3], count, parent;
    CHECK(RW_OK == rw_world_get_cargo(w,1,&count,ids,3) && count==3 && ids[0]==2 && ids[1]==3 && ids[2]==2);
    CHECK(RW_OK == rw_world_get_transport_parent(w,2,&parent) && parent==1);
    rw_object_state object;
    CHECK(RW_OK == rw_world_get_object(w,2,&object) && (object.unit.flags & RW_UNIT_TRANSPORTED));
    CHECK(RW_OK == rw_world_remove_cargo(w,3,2) && rw_world_event_count(w)==6);
    CHECK(RW_OK == rw_world_remove_cargo(w,1,2));
    CHECK(RW_OK == rw_world_get_cargo(w,1,&count,ids,3) && count==2 && ids[0]==3 && ids[1]==2);
    CHECK(RW_OK == rw_world_get_transport_parent(w,2,&parent) && parent==0);
    CHECK(RW_OK == rw_world_get_object(w,2,&object) && !(object.unit.flags & RW_UNIT_TRANSPORTED));
    CHECK(RW_OK == rw_world_remove_cargo(w,1,2) && rw_world_event_count(w)==8);
    /* 真实运输父匹配时，即使货舱快照没有该成员也必须清引用并通知双方。 */
    CHECK(RW_OK == rw_world_set_cargo(w,1,NULL,0));
    CHECK(RW_OK == rw_world_remove_cargo(w,1,3) && rw_world_event_count(w)==10);
    CHECK(RW_OK == rw_world_get_transport_parent(w,3,&parent) && parent==0);
    const uint32_t children[]={2,3,2,2,3};
    for (uint32_t i=0; i<10; ++i) {
        rw_queued_event event;
        CHECK(RW_OK == rw_world_event_at(w,i,&event));
        CHECK(event.receiver_id==(i%2 ? children[i/2]:1) && event.source_id==(i%2 ? 1:children[i/2]));
        CHECK(event.listener.event==(i<6 ? 6u:4u)+i%2);
    }
    CHECK(RW_OK == rw_world_process_events(w));
    CHECK(RW_CAPACITY == rw_world_get_events(w,1,&events,NULL,0) && events.energy==11);
    CHECK(RW_CAPACITY == rw_world_get_events(w,2,&events,NULL,0) && events.energy==12);
    CHECK(RW_CAPACITY == rw_world_get_events(w,3,&events,NULL,0) && events.energy==10);
    rw_world_destroy(w);
    return 0;
}

static int cargo_load(void) {
    rw_world *w=NULL;
    rw_world_config cfg={4,64,64,20,20,123,0};
    CHECK(24 == rw_transport_rules_size());
    CHECK(RW_OK == rw_world_create(&cfg,&w));
    for (uint32_t id=1; id<=4; ++id) {
        rw_unit_state u=world_unit(id);
        u.team=id==3 ? 2 : id==4 ? -1 : 1;
        rw_health_state h={.health=100,.max_health=100,.build_progress=1};
        CHECK(RW_OK == rw_world_add(w,&u));
        CHECK(RW_OK == rw_world_set_health(w,id,&h));
        CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK,0));
    }
    uint32_t ok=99,parent=99;
    int32_t used=99;
    CHECK(RW_INVALID == rw_world_try_load_cargo(w,1,2,2,&ok) && ok==99);
    CHECK(RW_NOT_FOUND == rw_world_can_load_cargo(w,1,9,0,&ok) && ok==99);
    CHECK(RW_INVALID == rw_world_try_load_cargo(w,1,2,0,NULL));
    CHECK(RW_NOT_FOUND == rw_world_cargo_slots_used(w,9,&used) && used==99);
    CHECK(RW_OK == rw_world_try_load_cargo(w,1,2,0,&ok) && !ok);
    rw_transport_rules carrier={.capacity=3,.slots_needed=1,.tag_count=1,.accepted_tag_count=2,
        .movement_mask=1u<<RW_MOVE_LAND,.flags=RW_TRANSPORT_BLOCK_CARRIERS};
    rw_transport_rules child={.slots_needed=2,.tag_count=2};
    uint32_t tags[]={2,5,71};
    CHECK(RW_OK == rw_world_set_transport_rules(w,1,&carrier,tags));
    CHECK(RW_OK == rw_world_can_load_cargo(w,1,2,0,&ok) && !ok);
    /* 父的自身标签、子的接收标签都不能让候选通过。 */
    CHECK(RW_OK == rw_world_set_transport_rules(w,2,
        &(rw_transport_rules){.slots_needed=2,.tag_count=1,.accepted_tag_count=1},(uint32_t[]){2,5}));
    CHECK(RW_OK == rw_world_can_load_cargo(w,1,2,0,&ok) && !ok);
    CHECK(RW_OK == rw_world_set_transport_rules(w,2,&child,(uint32_t[]){2,71}));
    tags[2]=0;
    CHECK(RW_INVALID == rw_world_set_transport_rules(w,1,&carrier,tags));
    CHECK(RW_INVALID == rw_world_set_transport_rules(w,1,&carrier,NULL));
    CHECK(RW_INVALID == rw_world_set_transport_rules(w,1,&(rw_transport_rules){.capacity=-1},NULL));
    CHECK(RW_INVALID == rw_world_set_transport_rules(w,1,&(rw_transport_rules){.flags=512},NULL));
    CHECK(RW_INVALID == rw_world_set_transport_rules(w,1,&(rw_transport_rules){.movement_mask=256},NULL));
    CHECK(RW_INVALID == rw_world_set_transport_rules(w,1,
        &(rw_transport_rules){.tag_count=UINT32_MAX,.accepted_tag_count=1},tags));
    CHECK(RW_OK == rw_world_can_load_cargo(w,1,2,0,&ok) && ok);
    CHECK(RW_NOT_FOUND == rw_world_get_transport_parent(w,2,&parent) && parent==99);
    CHECK(RW_OK == rw_world_set_build_progress(w,1,.99f));
    CHECK(RW_OK == rw_world_try_load_cargo(w,1,2,0,&ok) && !ok);
    CHECK(RW_OK == rw_world_set_build_progress(w,1,1));
    CHECK(RW_OK == rw_world_set_build_progress(w,2,.25f));
    CHECK(RW_OK == rw_world_try_load_cargo(w,1,2,0,&ok) && ok);
    CHECK(RW_OK == rw_world_get_transport_parent(w,2,&parent) && parent==1);
    CHECK(RW_OK == rw_world_cargo_slots_used(w,1,&used) && used==2);
    carrier.tag_count=carrier.accepted_tag_count=0;
    carrier.movement_mask=0;
    carrier.flags=RW_TRANSPORT_ALLOW_NEUTRAL;
    CHECK(RW_OK == rw_world_set_transport_rules(w,1,&carrier,NULL));
    CHECK(RW_OK == rw_world_set_transport_rules(w,4,&carrier,NULL));
    CHECK(RW_OK == rw_world_can_load_cargo(w,1,1,0,&ok) && !ok);
    CHECK(RW_OK == rw_world_can_load_cargo(w,4,2,0,&ok) && !ok);
    CHECK(RW_OK == rw_world_can_load_cargo(w,4,3,0,&ok) && ok);
    CHECK(RW_OK == rw_world_can_load_cargo(w,1,3,0,&ok) && !ok);
    CHECK(RW_OK == rw_world_try_load_cargo(w,1,3,1,&ok) && ok);
    CHECK(RW_OK == rw_world_cargo_slots_used(w,1,&used) && used==3);
    CHECK(RW_OK == rw_world_try_load_cargo(w,1,4,1,&ok) && !ok);
    carrier.flags=RW_TRANSPORT_COUNT_UNITS;
    CHECK(RW_OK == rw_world_set_transport_rules(w,1,&carrier,NULL));
    CHECK(RW_OK == rw_world_cargo_slots_used(w,1,&used) && used==2);
    CHECK(RW_OK == rw_world_can_load_cargo(w,1,4,1,&ok) && ok);
    carrier.flags|=RW_TRANSPORT_BLOCK_CARRIERS;
    CHECK(RW_OK == rw_world_set_transport_rules(w,1,&carrier,NULL));
    CHECK(RW_OK == rw_world_can_load_cargo(w,1,4,1,&ok) && !ok);
    carrier.flags=RW_TRANSPORT_COUNT_UNITS|RW_TRANSPORT_UNLOADING;
    CHECK(RW_OK == rw_world_set_transport_rules(w,1,&carrier,NULL));
    CHECK(RW_OK == rw_world_can_load_cargo(w,1,4,1,&ok) && !ok);
    /* 快照允许重复。原版每次查询重读成员消耗，带符号 int 加法会回绕。 */
    carrier.flags=RW_TRANSPORT_BLOCK_AIR_WATER;
    CHECK(RW_OK == rw_world_set_transport_rules(w,1,&carrier,NULL));
    CHECK(RW_OK == rw_world_set_cargo(w,1,(uint32_t[]){2,2},2));
    child=(rw_transport_rules){.slots_needed=INT32_MAX};
    CHECK(RW_OK == rw_world_set_transport_rules(w,2,&child,NULL));
    CHECK(RW_OK == rw_world_cargo_slots_used(w,1,&used) && used==-2);
    CHECK(RW_OK == rw_world_set_terrain_state(w,4,&(rw_terrain_state){.movement_type=RW_MOVE_WATER}));
    CHECK(RW_OK == rw_world_can_load_cargo(w,1,4,1,&ok) && !ok);
    CHECK(RW_OK == rw_world_set_terrain_state(w,4,&(rw_terrain_state){.movement_type=RW_MOVE_HOVER}));
    CHECK(RW_OK == rw_world_can_load_cargo(w,1,4,1,&ok) && ok);
    carrier.flags|=RW_TRANSPORT_CANNOT_BE_LOADED;
    CHECK(RW_OK == rw_world_set_transport_rules(w,4,&carrier,NULL));
    CHECK(RW_OK == rw_world_can_load_cargo(w,1,4,1,&ok) && !ok);
    carrier.flags&=~(uint32_t)RW_TRANSPORT_CANNOT_BE_LOADED;
    CHECK(RW_OK == rw_world_set_transport_rules(w,4,&carrier,NULL));
    CHECK(RW_OK == rw_world_can_load_cargo(w,1,4,1,&ok) && ok);
    rw_world_destroy(w);
    return 0;
}

static int cargo_team(void) {
    rw_world *w=NULL;
    rw_world_config cfg={6,64,64,20,20,123,0};
    CHECK(RW_OK == rw_world_create(&cfg,&w));
    const rw_event_listener listeners[]={
        {.event=RW_EVENT_TEAM_CHANGED}, {.event=RW_EVENT_TRANSPORTING_NEW_UNIT},
        {.event=RW_EVENT_ENTERED_TRANSPORT}, {.event=RW_EVENT_TRANSPORT_UNLOADED_OR_REMOVED},
        {.event=RW_EVENT_LEFT_TRANSPORT}, {.event=RW_EVENT_ATTACHMENT_REMOVED}};
    for (uint32_t id=1; id<=6; ++id) {
        rw_unit_state u=world_unit(id);
        u.team=id==1 ? -1 : id==2 ? 1 : 2;
        rw_health_state h={.health=100,.max_health=100,.build_progress=id==3 ? .5f:1};
        CHECK(RW_OK == rw_world_add(w,&u));
        CHECK(RW_OK == rw_world_set_health(w,id,&h));
        CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK,id!=3));
        CHECK(RW_OK == rw_world_set_events(w,id,&(rw_event_state){1,0,6},listeners));
    }
    rw_transport_rules rules={.capacity=8,.slots_needed=1,
        .flags=RW_TRANSPORT_ADOPT_TEAM|RW_TRANSPORT_NEUTRAL_WHEN_EMPTY};
    CHECK(RW_OK == rw_world_set_transport_rules(w,1,&rules,NULL));
    CHECK(RW_OK == rw_world_configure_attachments(w,1,(uint32_t[]){1,1},2,1));
    CHECK(RW_INVALID == rw_world_set_attachment_keep_team(w,1,(uint32_t[]){1,2},2));
    CHECK(RW_INVALID == rw_world_set_attachment_keep_team(w,1,(uint32_t[]){1},1));
    CHECK(RW_OK == rw_world_set_attachment_keep_team(w,1,(uint32_t[]){0,1},2));
    CHECK(RW_OK == rw_world_set_attachment_build(w,1,(uint32_t[]){0,0},2));
    CHECK(RW_OK == rw_world_attach(w,1,4,0));
    CHECK(RW_OK == rw_world_attach(w,1,5,1));
    CHECK(RW_INVALID == rw_world_set_attachment_keep_team(w,1,(uint32_t[]){1,1},2));
    /* 舱单含重复和环，装入的同队单位 2 不得再向其货物 5 传播。 */
    CHECK(RW_OK == rw_world_set_cargo(w,1,(uint32_t[]){3,3},2));
    CHECK(RW_OK == rw_world_set_cargo(w,3,(uint32_t[]){1,6},2));
    CHECK(RW_OK == rw_world_set_cargo(w,2,(uint32_t[]){5},1));
    CHECK(RW_OK == rw_world_remove_object(w,6));
    uint32_t loaded=99;
    CHECK(RW_OK == rw_world_try_load_cargo(w,1,2,0,&loaded) && !loaded);
    rules.flags|=RW_TRANSPORT_ALLOW_NEUTRAL;
    CHECK(RW_OK == rw_world_set_transport_rules(w,1,&rules,NULL));
    CHECK(RW_OK == rw_world_try_load_cargo(w,1,2,0,&loaded) && loaded);
    rw_object_state state;
    CHECK(RW_OK == rw_world_get_object(w,6,&state) && state.lifecycle.removed && state.lifecycle.team_registered);
    rw_team_unit_counts counts;
    CHECK(RW_OK == rw_world_team_unit_counts(w,1,&counts) && counts.total==5 && counts.incomplete==1);
    CHECK(RW_OK == rw_world_team_unit_counts(w,2,&counts) && counts.total==1);
    CHECK(RW_OK == rw_world_team_unit_counts(w,-1,&counts) && !counts.total);
    CHECK(RW_OK == rw_world_remove_cargo(w,1,2));
    CHECK(RW_OK == rw_world_get_object(w,1,&state) && state.unit.team==1);
    CHECK(RW_OK == rw_world_clear_cargo(w,1,0));
    CHECK(RW_OK == rw_world_get_object(w,1,&state) && state.unit.team==1);
    /* 解绑先移出最后一名货物，换队传播仍能看到正要清除的槽。 */
    CHECK(RW_OK == rw_world_set_cargo(w,1,(uint32_t[]){4},1));
    CHECK(RW_OK == rw_world_detach(w,4));
    CHECK(RW_OK == rw_world_get_object(w,4,&state) && state.unit.team==-1);
    CHECK(RW_OK == rw_world_get_object(w,5,&state) && state.unit.team==2);
    const uint32_t receivers[]={6,3,4,1,1,2,1,2,1,4,4,1,1};
    const uint32_t sources[]={0,0,0,0,2,1,2,1,4,1,0,0,1};
    const uint32_t kinds[]={8,8,8,8,6,7,4,5,4,5,8,8,2};
    CHECK(13==rw_world_event_count(w));
    for (uint32_t i=0; i<13; ++i) {
        rw_queued_event event;
        CHECK(RW_OK == rw_world_event_at(w,i,&event));
        CHECK(event.receiver_id==receivers[i] && event.source_id==sources[i] && event.listener.event==kinds[i]);
    }
    rules.flags|=RW_TRANSPORT_KEEP_CARGO_TEAM;
    CHECK(RW_OK == rw_world_set_transport_rules(w,1,&rules,NULL));
    CHECK(RW_OK == rw_world_set_cargo(w,1,(uint32_t[]){4},1));
    CHECK(RW_OK == rw_world_load_cargo_unchecked(w,1,2));
    CHECK(RW_OK == rw_world_get_object(w,1,&state) && state.unit.team==1);
    CHECK(RW_OK == rw_world_get_object(w,4,&state) && state.unit.team==-1);
    CHECK(RW_OK == rw_world_set_cargo(w,1,NULL,0));
    CHECK(RW_OK == rw_world_remove_cargo(w,1,2));
    CHECK(RW_OK == rw_world_get_object(w,1,&state) && state.unit.team==-1);
    /* 对象 6 已离开两个列表。去掉舱单及事件引用，重新登记的计数仍须跨扩容保留。 */
    CHECK(RW_OK == rw_world_set_cargo(w,3,NULL,0));
    CHECK(RW_OK == rw_world_process_events(w));
    rw_unit_state extra=world_unit(7);
    CHECK(RW_OK == rw_world_add(w,&extra));
    CHECK(RW_OK == rw_world_get_object(w,6,&state) && state.lifecycle.team_registered);
    CHECK(RW_OK == rw_world_team_unit_counts(w,1,&counts) && counts.total==3);
    CHECK(RW_OK == rw_world_kill(w,6));
    CHECK(RW_OK == rw_world_team_unit_counts(w,1,&counts) && counts.total==2);
    rw_world_destroy(w);
    return 0;
}

static int cargo_unload(void) {
    rw_world *w=NULL;
    rw_world_config cfg={3,12,12,10,10,0,0};
    CHECK(28 == rw_unload_rules_size() && 8 == rw_unload_state_size());
    CHECK(RW_OK == rw_world_create(&cfg,&w));
    for (uint32_t id=1; id<=3; ++id) {
        rw_unit_state u=world_unit(id);
        u.motion.x=id==1 ? 65.0f:30.0f;
        u.motion.y=id==1 ? 60.0f:20.0f;
        u.motion.vx=2;
        if (id==3) u.flags=0;
        rw_health_state h={.health=100,.max_health=100,.build_progress=1};
        CHECK(RW_OK == rw_world_add(w,&u));
        CHECK(RW_OK == rw_world_set_health(w,id,&h));
        CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK,0));
        CHECK(RW_OK == rw_world_set_height(w,id,id==1 ? 3.0f:11.0f));
    }
    uint32_t done=99, count, ids[3], parent;
    rw_unload_state state={42,9};
    CHECK(RW_NOT_FOUND == rw_world_get_unload_state(w,4,&state) && state.carrier_id==42);
    CHECK(RW_INVALID == rw_world_unload_cargo(w,1,2,1,2,&done) && done==99);
    CHECK(RW_INVALID == rw_world_unload_last_cargo(w,1,2,&done) && done==99);
    CHECK(RW_OK == rw_world_unload_last_cargo(w,1,0,&done) && !done);
    CHECK(RW_INVALID == rw_world_set_unload_rules(w,1,&(rw_unload_rules){.angle=NAN}));
    CHECK(RW_INVALID == rw_world_set_unload_rules(w,1,&(rw_unload_rules){.keep_orders=2}));
    CHECK(RW_OK == rw_world_load_cargo_unchecked(w,1,2));
    CHECK(RW_OK == rw_world_load_cargo_unchecked(w,1,3));
    done=99;
    CHECK(RW_NOT_FOUND == rw_world_unload_cargo(w,1,2,0,0,&done) && done==99);
    CHECK(RW_OK == rw_world_get_cargo(w,1,&count,ids,3) && count==2 && ids[0]==2 && ids[1]==3);
    rw_tile_cost layer[144];
    memset(layer,-1,sizeof(layer));
    CHECK(RW_OK == rw_world_set_cost_layer(w,RW_MOVE_LAND,layer,144));
    CHECK(RW_OK == rw_world_unload_cargo(w,1,2,0,0,&done) && !done);
    CHECK(RW_OK == rw_world_get_cargo(w,1,&count,ids,3) && count==2 && ids[0]==3 && ids[1]==2);
    CHECK(RW_OK == rw_world_get_transport_parent(w,2,&parent) && parent==1);
    CHECK(RW_OK == rw_world_get_unload_state(w,2,&state) && !state.carrier_id && !state.remaining);
    /* 仅第五个落点开放，按逐步舍入后的原版坐标和驶离目标验收。 */
    layer[4*12+5]=(rw_tile_cost){0};
    CHECK(RW_OK == rw_world_set_cost_layer(w,RW_MOVE_LAND,layer,144));
    CHECK(RW_OK == rw_world_unload_cargo(w,1,2,0,0,&done) && done);
    rw_object_state obj;
    rw_move_order move;
    CHECK(RW_OK == rw_world_get_object(w,2,&obj) && !obj.unit.excluded_id);
    CHECK(obj.unit.motion.x==44.997314f && obj.unit.motion.y==57 && obj.unit.motion.heading==180);
    CHECK(obj.unit.motion.vx==0 && obj.unit.motion.push_x==.1f);
    CHECK(RW_OK == rw_world_get_queued_move(w,2,0,&move));
    CHECK(move.target.x==-24.479538f && move.target.y==48.45789f);
    CHECK(RW_OK == rw_world_get_unload_state(w,2,&state) && state.carrier_id==1 && state.remaining==45);
    CHECK(RW_OK == rw_world_unload_last_cargo(w,1,1,&done) && done);
    CHECK(RW_OK == rw_world_get_unload_state(w,3,&state) && state.remaining==45);
    CHECK(RW_NOT_FOUND == rw_world_get_queued_move(w,3,0,&move));
    /* 缺失成员也执行指定卸载，受阻时补入舱尾。 */
    CHECK(RW_OK == rw_world_unload_cargo(w,1,2,0,1,&done) && !done);
    CHECK(RW_OK == rw_world_get_cargo(w,1,&count,ids,3) && count==1 && ids[0]==2);
    CHECK(RW_OK == rw_world_configure_attachments(w,1,(uint32_t[]){1},1,1));
    CHECK(RW_OK == rw_world_set_attachment_unload_position(w,1,(uint32_t[]){1},1));
    CHECK(RW_OK == rw_world_attach(w,1,2,0));
    CHECK(RW_INVALID == rw_world_set_attachment_unload_position(w,1,(uint32_t[]){0},1));
    CHECK(RW_OK == rw_world_load_cargo_unchecked(w,1,2));
    rw_event_listener listeners[]={{.event=4},{.event=5},{.event=2}};
    for (uint32_t id=1; id<=2; ++id)
        CHECK(RW_OK == rw_world_set_events(w,id,&(rw_event_state){1,0,3},listeners));
    CHECK(RW_OK == rw_world_set_unload_rules(w,1,&(rw_unload_rules){.angle=15,.height_offset=2}));
    CHECK(RW_OK == rw_world_unload_last_cargo(w,1,1,&done) && done);
    CHECK(RW_OK == rw_world_get_cargo(w,1,&count,NULL,0) && !count);
    CHECK(RW_OK == rw_world_get_object(w,2,&obj) && obj.unit.motion.x==44.997314f && obj.unit.motion.heading==180);
    CHECK(RW_NOT_FOUND == rw_world_get_queued_move(w,2,0,&move));
    CHECK(5==rw_world_event_count(w));
    const uint32_t kinds[]={4,5,2,4,5};
    for (uint32_t i=0; i<5; ++i) {
        rw_queued_event event;
        CHECK(RW_OK == rw_world_event_at(w,i,&event) && event.listener.event==kinds[i]);
    }
    CHECK(RW_OK == rw_world_collide(w,1,0,0));
    CHECK(RW_OK == rw_world_get_unload_state(w,2,&state) && state.remaining==85);
    CHECK(RW_OK == rw_world_step(w,84.5f));
    CHECK(RW_OK == rw_world_get_unload_state(w,2,&state) && state.remaining==.5f);
    CHECK(RW_OK == rw_world_get_object(w,2,&obj) && obj.unit.excluded_id==1);
    CHECK(RW_OK == rw_world_step(w,.5f));
    CHECK(RW_OK == rw_world_get_unload_state(w,2,&state) && !state.carrier_id && !state.remaining);
    CHECK(RW_OK == rw_world_get_object(w,2,&obj) && obj.unit.excluded_id==1);
    CHECK(RW_OK == rw_world_step(w,1));
    CHECK(RW_OK == rw_world_get_object(w,2,&obj) && !obj.unit.excluded_id);
    CHECK(RW_OK == rw_world_get_unload_state(w,3,&state) && state.carrier_id==1 && state.remaining==45);
    CHECK(RW_OK == rw_world_get_object(w,3,&obj) && !obj.unit.excluded_id);
    rw_world_destroy(w);
    return 0;
}

static int cargo_unload_timing(void) {
    /* 两单位确实重叠，分别验证独立碰撞入口和整帧更新的原版时序。 */
    for (unsigned step_first=0; step_first<2; ++step_first) {
        rw_world *w=NULL;
        rw_world_config cfg={2,12,12,10,10,0,0};
        CHECK(RW_OK == rw_world_create(&cfg,&w));
        for (uint32_t id=1; id<=2; ++id) {
            rw_unit_state u=world_unit(id);
            u.flags|=RW_UNIT_MOBILE|RW_UNIT_CAN_MOVE|RW_UNIT_COLLIDABLE;
            u.radius=10;
            u.motion.x=u.motion.y=60;
            u.collision_dirty=1;
            CHECK(RW_OK == rw_world_add(w,&u));
        }
        CHECK(RW_OK == rw_world_set_unload_rules(w,1,&(rw_unload_rules){0}));
        CHECK(RW_OK == rw_world_load_cargo_unchecked(w,1,2));
        uint32_t done=0;
        CHECK(RW_OK == rw_world_unload_cargo(w,1,2,1,0,&done) && done);
        rw_object_state child, parent;
        rw_unload_state state;
        CHECK(RW_OK == rw_world_get_object(w,2,&child) && !child.unit.excluded_id);
        CHECK(RW_OK == rw_world_get_unload_state(w,2,&state) && state.carrier_id==1 && state.remaining==45);
        CHECK(RW_OK == rw_world_get_object(w,1,&parent));
        float dx=child.unit.motion.x-parent.unit.motion.x;
        float dy=child.unit.motion.y-parent.unit.motion.y;
        float radius=child.unit.radius+parent.unit.radius;
        CHECK(dx*dx+dy*dy<radius*radius);
        if (step_first) {
            CHECK(RW_OK == rw_world_step(w,0));
            CHECK(RW_OK == rw_world_get_object(w,2,&child) && child.unit.excluded_id==1);
            CHECK(RW_OK == rw_world_get_object(w,1,&parent));
            CHECK(!child.unit.last_contact && !parent.unit.last_contact);
        }
        float child_push_x=child.unit.motion.push_x, child_push_y=child.unit.motion.push_y;
        float parent_push_x=parent.unit.motion.push_x, parent_push_y=parent.unit.motion.push_y;
        CHECK(RW_OK == rw_world_collide(w,1,0,0));
        CHECK(RW_OK == rw_world_get_object(w,2,&child));
        CHECK(RW_OK == rw_world_get_object(w,1,&parent));
        if (step_first) {
            CHECK(child.unit.excluded_id==1);
            CHECK(child_push_x==child.unit.motion.push_x && child_push_y==child.unit.motion.push_y);
            CHECK(!child.unit.last_contact && !parent.unit.last_contact);
            CHECK(parent_push_x==parent.unit.motion.push_x && parent_push_y==parent.unit.motion.push_y);
        } else {
            CHECK(!child.unit.excluded_id && child.unit.motion.push_y!=0);
            CHECK(child.unit.last_contact==1 && parent.unit.last_contact==2);
        }
        CHECK(RW_OK == rw_world_get_unload_state(w,2,&state) && state.carrier_id==1 && state.remaining==45);
        rw_world_destroy(w);
    }

    rw_world *w=NULL;
    rw_world_config cfg={2,12,12,10,10,0,0};
    CHECK(RW_OK == rw_world_create(&cfg,&w));
    for (uint32_t id=1; id<=2; ++id) {
        rw_unit_state u=world_unit(id);
        rw_health_state health={.health=100,.max_health=100,.build_progress=1};
        CHECK(RW_OK == rw_world_add(w,&u));
        CHECK(RW_OK == rw_world_set_health(w,id,&health));
        CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK,0));
    }
    CHECK(RW_OK == rw_world_set_unload_rules(w,1,&(rw_unload_rules){0}));
    CHECK(RW_OK == rw_world_load_cargo_unchecked(w,1,2));
    uint32_t done=0;
    CHECK(RW_OK == rw_world_unload_last_cargo(w,1,1,&done) && done);
    rw_unload_state state;
    rw_object_state child;
    CHECK(RW_OK == rw_world_set_build_progress(w,2,.5f));
    CHECK(RW_OK == rw_world_step(w,1));
    CHECK(RW_OK == rw_world_get_unload_state(w,2,&state) && state.carrier_id==1 && state.remaining==45);
    CHECK(RW_OK == rw_world_get_object(w,2,&child) && !child.unit.excluded_id);
    CHECK(RW_OK == rw_world_set_build_progress(w,2,1));
    CHECK(RW_OK == rw_world_step(w,.5f));
    CHECK(RW_OK == rw_world_get_unload_state(w,2,&state) && state.carrier_id==1 && state.remaining==44.5f);
    CHECK(RW_OK == rw_world_get_object(w,2,&child) && child.unit.excluded_id==1);
    CHECK(RW_OK == rw_world_load_cargo_unchecked(w,1,2));
    CHECK(RW_OK == rw_world_step(w,10));
    CHECK(RW_OK == rw_world_get_unload_state(w,2,&state) && state.carrier_id==1 && state.remaining==44.5f);
    CHECK(RW_OK == rw_world_get_object(w,2,&child) && child.unit.excluded_id==1);
    CHECK(RW_OK == rw_world_remove_cargo(w,1,2));
    CHECK(RW_OK == rw_world_step(w,44.5f));
    CHECK(RW_OK == rw_world_get_unload_state(w,2,&state) && !state.carrier_id && !state.remaining);
    CHECK(RW_OK == rw_world_get_object(w,2,&child) && child.unit.excluded_id==1);
    CHECK(RW_OK == rw_world_set_build_progress(w,2,.5f));
    CHECK(RW_OK == rw_world_step(w,1));
    CHECK(RW_OK == rw_world_get_object(w,2,&child) && child.unit.excluded_id==1);
    CHECK(RW_OK == rw_world_set_build_progress(w,2,1));
    CHECK(RW_OK == rw_world_step(w,0));
    CHECK(RW_OK == rw_world_get_object(w,2,&child) && !child.unit.excluded_id);
    CHECK(RW_OK == rw_world_load_cargo_unchecked(w,1,2));
    CHECK(RW_OK == rw_world_unload_last_cargo(w,1,1,&done) && done);
    CHECK(RW_OK == rw_world_kill(w,2));
    CHECK(RW_OK == rw_world_step(w,1));
    CHECK(RW_OK == rw_world_get_unload_state(w,2,&state) && state.carrier_id==1 && state.remaining==45);
    CHECK(RW_OK == rw_world_get_object(w,2,&child) && child.health.dead && !child.unit.excluded_id);
    rw_world_destroy(w);
    return 0;
}

static int attachment_cargo(void) {
    rw_world_config cfg={6,64,64,20,20,123,0};
    rw_world *w=NULL;
    CHECK(RW_OK == rw_world_create(&cfg,&w));
    for (uint32_t id=1; id<=6; ++id) {
        rw_unit_state u=world_unit(id);
        if (id==6) u.flags=0;
        if (id==5) u.flags|=RW_UNIT_TRANSPORTED;
        rw_health_state h={.health=100,.max_health=100,.build_progress=1};
        CHECK(RW_OK == rw_world_add(w,&u));
        CHECK(RW_OK == rw_world_set_health(w,id,&h));
        CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK,0));
    }
    uint32_t keep[]={1,1,1}, enabled[]={1,0,1}, count=99, cargo[]={6,4,3,2,4}, output[5]={99};
    CHECK(RW_OK == rw_world_get_cargo(w,1,&count,NULL,0) && count==0);
    CHECK(RW_OK == rw_world_configure_attachments(w,1,keep,3,1));
    CHECK(RW_INVALID == rw_world_attach(w,1,5,1));
    CHECK(RW_OK == rw_world_set_attachment_cargo(w,1,enabled,3));
    CHECK(RW_INVALID == rw_world_set_attachment_cargo(w,1,enabled,2));
    CHECK(RW_NOT_FOUND == rw_world_set_cargo(w,1,(uint32_t[]){99},1));
    CHECK(RW_OK == rw_world_set_cargo(w,1,cargo,5));
    CHECK(RW_CAPACITY == rw_world_get_cargo(w,1,&count,output,1) && count==5 && output[0]==99);
    CHECK(RW_OK == rw_world_set_transport_parent(w,1,0));
    CHECK(RW_OK == rw_world_set_transport_parent(w,4,1));
    CHECK(RW_OK == rw_world_set_transport_parent(w,3,5));
    /* 自动补槽按货舱顺序跳过非可下令单位，允许运输引用不同于挂载父。 */
    CHECK(RW_OK == rw_world_step(w,0));
    rw_attachment_state state;
    rw_attachment_slot slots[3];
    CHECK(RW_OK == rw_world_get_attachments(w,1,&state,slots,3));
    CHECK(state.stored_slot_count==3 && slots[0].unit_id==4 && slots[1].unit_id==0 && slots[2].unit_id==3);
    CHECK(RW_OK == rw_world_get_cargo(w,1,&count,output,5) && count==5 && !memcmp(cargo,output,sizeof(cargo)));
    uint32_t carrier=99;
    CHECK(RW_OK == rw_world_get_transport_parent(w,4,&carrier) && carrier==0);
    CHECK(RW_OK == rw_world_get_transport_parent(w,3,&carrier) && carrier==0);
    rw_event_listener listeners[]={
        {RW_EVENT_TRANSPORT_UNLOADED_OR_REMOVED,0,0,0,0},
        {RW_EVENT_LEFT_TRANSPORT,0,0,0,0},
        {RW_EVENT_ATTACHMENT_REMOVED,0,0,0,0}};
    rw_event_state events={1,0,3};
    CHECK(RW_OK == rw_world_set_events(w,1,&events,listeners));
    CHECK(RW_OK == rw_world_set_events(w,4,&events,listeners));
    CHECK(RW_OK == rw_world_set_transport_parent(w,4,5));
    CHECK(RW_OK == rw_world_detach(w,4));
    CHECK(RW_OK == rw_world_get_cargo(w,1,&count,output,5) && count==4);
    CHECK(output[0]==6 && output[1]==3 && output[2]==2 && output[3]==4);
    CHECK(RW_OK == rw_world_get_transport_parent(w,4,&carrier) && carrier==5);
    CHECK(3 == rw_world_event_count(w));
    rw_queued_event event;
    CHECK(RW_OK == rw_world_event_at(w,0,&event) && event.receiver_id==1 && event.source_id==4 && event.listener.event==4);
    CHECK(RW_OK == rw_world_event_at(w,1,&event) && event.receiver_id==4 && event.source_id==1 && event.listener.event==5);
    CHECK(RW_OK == rw_world_event_at(w,2,&event) && event.receiver_id==1 && event.source_id==1 && event.listener.event==2);
    CHECK(RW_OK == rw_world_process_events(w));
    /* 补槽完成后帧末错误必须撤销槽数组、子引用及时间；重试从同一货物开始。 */
    rw_event_listener bad={RW_EVENT_NEW_MESSAGE,RW_EVENT_ADD_ENERGY,1,0,FLT_MAX};
    events=(rw_event_state){2,FLT_MAX,1};
    CHECK(RW_OK == rw_world_set_events(w,1,&events,&bad));
    CHECK(RW_OK == rw_world_emit_event(w,1,RW_EVENT_NEW_MESSAGE,0));
    CHECK(RW_INVALID == rw_world_step(w,1));
    CHECK(RW_OK == rw_world_get_attachments(w,1,&state,slots,3) && slots[0].unit_id==0);
    CHECK(RW_OK == rw_world_get_attachments(w,2,&state,NULL,0) && state.parent_id==0 && state.attached_ms==-9999);
    events.energy=0;
    CHECK(RW_OK == rw_world_set_events(w,1,&events,&bad));
    CHECK(RW_OK == rw_world_update_attachments(w,1));
    CHECK(RW_OK == rw_world_get_attachments(w,1,&state,slots,3) && slots[0].unit_id==2);
    /* 显式挂载允许已装入的真实运输引用，但不承担自动补槽的清空动作。 */
    CHECK(RW_OK == rw_world_attach(w,1,4,1));
    CHECK(RW_OK == rw_world_get_transport_parent(w,4,&carrier) && carrier==5);
    /* 独占货舱引用保活已移除对象；清空后允许下一次容量回收释放。 */
    CHECK(RW_OK == rw_world_set_cargo(w,1,(uint32_t[]){6},1));
    CHECK(RW_OK == rw_world_remove(w,6));
    rw_unit_state unit=world_unit(7);
    rw_object_state object;
    CHECK(RW_OK == rw_world_add(w,&unit));
    CHECK(RW_OK == rw_world_get_object(w,6,&object));
    CHECK(RW_OK == rw_world_set_cargo(w,1,NULL,0));
    for (uint32_t id=8; id<=14; ++id) {
        CHECK(RW_OK == rw_world_remove(w,id-1));
        unit.id=id;
        CHECK(RW_OK == rw_world_add(w,&unit));
    }
    CHECK(RW_NOT_FOUND == rw_world_get_object(w,6,&object));
    rw_world_destroy(w);
    return 0;
}

static int health_death_policy(void) {
    const float values[]={100.0f,0.0f,-0.0f,-.5f,-1.0f,-1.00000011920928955078125f,-1000000.0f};
    rw_world_config cfg={1,64,64,20,20,123,0};
    rw_world *w=NULL;
    CHECK(RW_OK == rw_world_create(&cfg,&w));
    rw_unit_state unit=world_unit(1);
    rw_health_state health={.health=100,.max_health=100,.build_progress=1};
    CHECK(RW_OK == rw_world_add(w,&unit));
    CHECK(RW_OK == rw_world_set_health(w,1,&health));
    CHECK(RW_OK == rw_world_enable_lifecycle(w,1,RW_DEATH_KEEP_WRECK|RW_DEATH_IGNORE_HEALTH,1));
    rw_event_listener listener={RW_EVENT_DESTROYED,0,0,0,0};
    rw_event_state events={1,0,1};
    CHECK(RW_OK == rw_world_set_events(w,1,&events,&listener));
    for (size_t i=0; i<sizeof(values)/sizeof(*values); ++i) {
        health.health=values[i];
        CHECK(RW_OK == rw_world_set_health(w,1,&health));
        rw_damage_result result;
        rw_object_state state;
        /* 基础受击只报告数值死亡请求，不执行自定义类型检查。 */
        CHECK(RW_OK == rw_world_health_damage(w,1,0,NULL,0,&result));
        CHECK((values[i]<=0)==(result.death_requested!=0));
        CHECK(RW_OK == rw_world_get_object(w,1,&state));
        CHECK(rw_float_bits(values[i])==rw_float_bits(state.health.health) && !state.health.dead);
        CHECK(RW_OK == rw_world_check_death(w,1));
        CHECK(RW_OK == rw_world_get_object(w,1,&state));
        float expected=values[i]<=-1.0f ? -1.0f:values[i];
        CHECK(rw_float_bits(expected)==rw_float_bits(state.health.health));
        CHECK(!state.health.dead && state.lifecycle.listed && state.lifecycle.team_registered);
        CHECK(!rw_world_event_count(w));
        /* 受击入口即使没有正伤害也执行类型检查，结果应报告实际死亡请求。 */
        CHECK(RW_OK == rw_world_set_health(w,1,&health));
        CHECK(RW_OK == rw_world_damage(w,1,0,NULL,0,&result));
        CHECK(!result.death_requested);
        CHECK(RW_OK == rw_world_get_object(w,1,&state));
        CHECK(rw_float_bits(expected)==rw_float_bits(state.health.health) && !state.health.dead);
    }
    health.health=100;
    CHECK(RW_OK == rw_world_set_health(w,1,&health));
    rw_damage_result result;
    CHECK(RW_OK == rw_world_damage(w,1,200,NULL,0,&result));
    CHECK(!result.death_requested && result.remaining==100);
    CHECK(RW_OK == rw_world_get_health(w,1,&health) && health.health==0 && !health.dead);
    health.health=-2;
    CHECK(RW_OK == rw_world_set_health(w,1,&health));
    CHECK(0 == fesetround(FE_DOWNWARD));
    int32_t status=rw_world_check_death(w,1);
    CHECK(0 == fesetround(FE_TONEAREST));
    CHECK(RW_FLOAT_ENV == status);
    CHECK(RW_OK == rw_world_get_health(w,1,&health) && health.health==-2);
    CHECK(RW_OK == rw_world_kill(w,1));
    CHECK(1 == rw_world_event_count(w));
    rw_object_state state;
    CHECK(RW_OK == rw_world_get_object(w,1,&state) && state.health.dead && state.health.health==-2);
    /* 类型分支先于 dead 判断：已死对象也规范负生命，不重复发死亡事件。 */
    CHECK(RW_OK == rw_world_check_death(w,1));
    CHECK(RW_OK == rw_world_get_object(w,1,&state) && state.health.health==-1 && state.health.dead);
    CHECK(RW_OK == rw_world_damage(w,1,0,NULL,0,&result) && !result.death_requested);
    CHECK(RW_OK == rw_world_get_object(w,1,&state) && state.health.health==-1 && state.health.dead);
    CHECK(1 == rw_world_event_count(w));
    rw_world_destroy(w);
    return 0;
}

static int cargo_lifecycle(void) {
    /* 死亡先解绑，普通移除先清舱；两条路径的卸载事件和保活子状态不同。 */
    for (unsigned mode=0; mode<5; ++mode) for (unsigned kill=0; kill<2; ++kill) {
        rw_world_config cfg={4,64,64,20,20,123,0};
        rw_world *w=NULL;
        CHECK(RW_OK == rw_world_create(&cfg,&w));
        for (uint32_t id=1; id<=4; ++id) {
            rw_unit_state u=world_unit(id);
            u.motion.x=100; u.motion.y=200; u.motion.heading=0;
            rw_health_state h={.health=100,.max_health=100,.build_progress=mode==4 && id==1 ? .5f:1};
            uint32_t policy=RW_DEATH_KEEP_WRECK|RW_DEATH_CLEAR_CARGO|
                (kill ? RW_DEATH_KILL_CARGO:0)|(mode==3 ? RW_DEATH_DEFER_CARGO:0);
            CHECK(RW_OK == rw_world_add(w,&u));
            CHECK(RW_OK == rw_world_set_health(w,id,&h));
            CHECK(RW_INVALID == rw_world_enable_lifecycle(w,id,RW_DEATH_KILL_CARGO,0));
            CHECK(RW_OK == rw_world_enable_lifecycle(w,id,policy,1));
            CHECK(RW_OK == rw_world_set_transport_parent(w,id,id==1 ? 0:1));
            rw_event_listener listeners[]={{RW_EVENT_TRANSPORT_UNLOADED_OR_REMOVED,0,0,0,0},
                {RW_EVENT_LEFT_TRANSPORT,0,0,0,0},{RW_EVENT_ATTACHMENT_REMOVED,0,0,0,0}};
            rw_event_state events={id,0,3};
            CHECK(RW_OK == rw_world_set_events(w,id,&events,listeners));
        }
        uint32_t keep=1;
        CHECK(RW_OK == rw_world_configure_attachments(w,1,&keep,1,1));
        CHECK(RW_OK == rw_world_attach(w,1,2,0));
        CHECK(RW_OK == rw_world_set_cargo(w,1,(uint32_t[]){3,2,4,3},4));
        rw_damage_result damage;
        CHECK(RW_OK == (mode==0 ? rw_world_remove_object(w,1) : mode==2 ?
            rw_world_damage(w,1,200,NULL,0,&damage) : rw_world_kill(w,1)));
        rw_object_state state;
        CHECK(RW_OK == rw_world_get_object(w,1,&state));
        CHECK((state.health.dead!=0)==(mode!=0) && (state.lifecycle.present!=0)==(mode!=0 && mode!=4));
        uint32_t count, ids[4], parent;
        CHECK(RW_OK == rw_world_get_cargo(w,1,&count,ids,4));
        CHECK(count==(mode==3 ? 3u:0u));
        CHECK((mode==0 ? 1u:3u) == rw_world_event_count(w));
        CHECK(RW_OK == rw_world_get_object(w,2,&state));
        CHECK(!state.health.dead && state.lifecycle.listed);
        CHECK(state.health.health==(mode==0 && kill ? -1.0f:100.0f));
        CHECK(state.unit.motion.x==(mode==0 ? 91.0f:100.0f));
        for (uint32_t id=3; id<=4; ++id) {
            CHECK(RW_OK == rw_world_get_object(w,id,&state));
            CHECK(!state.health.dead && state.lifecycle.listed && state.lifecycle.team_registered);
            CHECK(state.health.health==(mode!=3 && kill ? -1.0f:100.0f));
            CHECK(state.unit.motion.x==(mode==3 ? 100.0f:91.0f));
            CHECK(state.unit.motion.y==(mode==3 ? 200.0f:200.0f+rw_sin_deg(0)*-9.0f));
            CHECK(RW_OK == rw_world_get_transport_parent(w,id,&parent) && parent==(mode==3 ? 1u:0u));
        }
        if (mode==3) {
            CHECK(RW_OK == rw_world_remove_wreck(w,1));
            CHECK(RW_OK == rw_world_get_cargo(w,1,&count,ids,4) && !count);
        }
        CHECK(RW_OK == rw_world_check_death(w,3));
        CHECK(RW_OK == rw_world_get_object(w,3,&state) && state.health.dead==kill);
        rw_world_destroy(w);
    }
    /* 强制移除嵌套载具必须清未挂载货物，不能被子载具的延后死亡策略跳过。 */
    for (unsigned kill=0; kill<2; ++kill) {
        rw_world_config cfg={3,64,64,20,20,0,0};
        rw_world *w=NULL;
        CHECK(RW_OK == rw_world_create(&cfg,&w));
        for (uint32_t id=1; id<=3; ++id) {
            rw_unit_state u=world_unit(id);
            u.motion.x=100.0f*id; u.motion.y=200; u.motion.heading=90;
            rw_health_state h={.health=100,.max_health=100,.build_progress=1};
            CHECK(RW_OK == rw_world_add(w,&u));
            CHECK(RW_OK == rw_world_set_health(w,id,&h));
            CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK|
                RW_DEATH_CLEAR_CARGO|RW_DEATH_DEFER_CARGO|RW_DEATH_IGNORE_HEALTH|(kill ? RW_DEATH_KILL_CARGO:0),1));
        }
        uint32_t keep=0, parent, count;
        CHECK(RW_OK == rw_world_configure_attachments(w,1,&keep,1,1));
        CHECK(RW_OK == rw_world_attach(w,1,2,0));
        CHECK(RW_OK == rw_world_set_cargo(w,2,(uint32_t[]){3},1));
        CHECK(RW_OK == rw_world_set_transport_parent(w,3,2));
        CHECK(RW_OK == rw_world_kill(w,1));
        rw_object_state state;
        CHECK(RW_OK == rw_world_get_object(w,2,&state) && state.health.dead && state.lifecycle.removed);
        CHECK(RW_OK == rw_world_get_cargo(w,2,&count,NULL,0) && !count);
        CHECK(RW_OK == rw_world_get_transport_parent(w,3,&parent) && !parent);
        CHECK(RW_OK == rw_world_get_object(w,3,&state));
        CHECK(!state.health.dead && state.health.health==(kill ? -1.0f:100.0f));
        CHECK(state.unit.motion.x==200.0f+rw_cos_deg(90)*-9.0f);
        CHECK(state.unit.motion.y==200.0f+rw_sin_deg(90)*-9.0f);
        rw_world_destroy(w);
    }
    /* 原版支持重复及自引用快照：自货物改变父位置后，后续成员读取新位置。 */
    rw_world *w=NULL;
    rw_world_config cfg={2,64,64,20,20,0,0};
    CHECK(RW_OK == rw_world_create(&cfg,&w));
    for (uint32_t id=1; id<=2; ++id) {
        rw_unit_state u=world_unit(id);
        u.motion.x=100; u.motion.y=200;
        CHECK(RW_OK == rw_world_add(w,&u));
    }
    CHECK(RW_OK == rw_world_set_cargo(w,1,(uint32_t[]){1,2,1},3));
    CHECK(RW_NOT_FOUND == rw_world_clear_cargo(w,1,1));
    CHECK(RW_INVALID == rw_world_clear_cargo(w,1,2));
    CHECK(RW_OK == rw_world_clear_cargo(w,1,0));
    rw_object_state state;
    CHECK(RW_OK == rw_world_get_object(w,1,&state) && state.unit.motion.x==82);
    CHECK(RW_OK == rw_world_get_object(w,2,&state) && state.unit.motion.x==82);
    CHECK(RW_OK == rw_world_clear_cargo(w,1,1));
    rw_unit_state u=state.unit;
    u.id=1; u.motion.x=-1000000;
    CHECK(RW_OK == rw_world_set(w,&u));
    CHECK(RW_OK == rw_world_set_cargo(w,1,(uint32_t[]){2},1));
    CHECK(RW_INVALID == rw_world_clear_cargo(w,1,0));
    CHECK(RW_OK == rw_world_get_object(w,2,&state) && state.unit.motion.x==82);
    /* 首个成员已改写、后一个缺生命值时，位置、血量、运输和舱序均撤销。 */
    u.motion.x=100;
    CHECK(RW_OK == rw_world_set(w,&u));
    rw_health_state health={.health=100,.max_health=100,.build_progress=1};
    CHECK(RW_OK == rw_world_set_health(w,2,&health));
    CHECK(RW_OK == rw_world_set_transport_parent(w,2,1));
    CHECK(RW_OK == rw_world_set_cargo(w,1,(uint32_t[]){2,1},2));
    rw_object_state before;
    CHECK(RW_OK == rw_world_get_object(w,2,&before));
    CHECK(RW_NOT_FOUND == rw_world_clear_cargo(w,1,1));
    CHECK(RW_OK == rw_world_get_object(w,2,&state) && !memcmp(&before,&state,sizeof(state)));
    uint32_t parent, count, ids[2];
    CHECK(RW_OK == rw_world_get_transport_parent(w,2,&parent) && parent==1);
    CHECK(RW_OK == rw_world_get_cargo(w,1,&count,ids,2) && count==2 && ids[0]==2 && ids[1]==1);
    rw_world_destroy(w);
    return 0;
}

typedef struct cargo_condition_probe {
    int32_t result;
    uint32_t calls, parent_id;
    rw_lifecycle_state lifecycle;
    float health;
} cargo_condition_probe;

static int32_t cargo_condition(void *context, const rw_object_state *parent) {
    cargo_condition_probe *probe=context;
    ++probe->calls;
    probe->parent_id=parent->unit.id;
    probe->lifecycle=parent->lifecycle;
    probe->health=parent->health.health;
    return probe->result;
}

typedef struct cargo_reentry_probe {
    cargo_condition_probe base;
    rw_world *world;
    rw_path_job *job;
    uint32_t child_id;
    int32_t nested_result;
    int32_t group_result;
    int32_t rules_result, load_result;
    uint32_t loaded;
    int16_t groups[4];
} cargo_reentry_probe;

static int32_t cargo_condition_reentrant(void *context, const rw_object_state *parent) {
    cargo_reentry_probe *probe=context;
    ++probe->base.calls;
    probe->base.parent_id=parent->unit.id;
    rw_path_job_destroy(probe->job);
    rw_world_destroy(probe->world);
    probe->group_result=rw_world_get_groups(probe->world,RW_MOVE_LAND,probe->groups,4);
    int32_t kill_result=rw_world_kill(probe->world,probe->child_id);
    int32_t cargo_result=rw_world_set_cargo(probe->world,parent->unit.id,NULL,0);
    probe->rules_result=rw_world_set_transport_rules(probe->world,parent->unit.id,&(rw_transport_rules){0},NULL);
    probe->load_result=rw_world_try_load_cargo(probe->world,parent->unit.id,probe->child_id,0,&probe->loaded);
    probe->nested_result=kill_result != RW_INVALID ? kill_result:cargo_result;
    return probe->nested_result;
}

static int dynamic_cargo_condition(void) {
    /* 动态结果覆盖静态 KILL 位，并在死亡、普通移除和延后落地三条入口各求值一次。 */
    for (unsigned mode=0; mode<3; ++mode) for (unsigned kill=0; kill<2; ++kill) {
        rw_world *w=NULL;
        rw_world_config cfg={2,2,2,100,100,100,0};
        CHECK(RW_OK == rw_world_create(&cfg,&w));
        for (uint32_t id=1; id<=2; ++id) {
            rw_unit_state unit=world_unit(id);
            unit.motion.x=100; unit.motion.y=100;
            unit.flags &= ~(uint32_t)RW_UNIT_COLLIDABLE;
            rw_health_state health={.health=100,.max_health=100,.build_progress=1};
            CHECK(RW_OK == rw_world_add(w,&unit));
            CHECK(RW_OK == rw_world_set_health(w,id,&health));
            uint32_t policy=RW_DEATH_KEEP_WRECK|RW_DEATH_CLEAR_CARGO|RW_DEATH_KILL_CARGO;
            if (mode==2) policy|=RW_DEATH_DEFER_CARGO;
            CHECK(RW_OK == rw_world_enable_lifecycle(w,id,policy,1));
        }
        cargo_condition_probe probe={.result=(int32_t)kill, .calls=0, .parent_id=0};
        CHECK(RW_OK == rw_world_set_cargo_condition(w,1,cargo_condition,&probe));
        CHECK(RW_OK == rw_world_set_cargo(w,1,(uint32_t[]){2},1));
        CHECK(RW_OK == rw_world_set_transport_parent(w,2,1));
        if (mode==2) {
            rw_death_fall_state fall={.acceleration=.06f};
            CHECK(RW_OK == rw_world_set_death_fall(w,1,&fall));
            CHECK(RW_OK == rw_world_set_height(w,1,.01f));
        }
        if (mode==0) CHECK(RW_OK == rw_world_remove_object(w,1));
        else if (mode==1) CHECK(RW_OK == rw_world_kill(w,1));
        else {
            CHECK(RW_OK == rw_world_kill(w,1));
            CHECK(RW_OK == rw_world_step(w,1));
            CHECK(RW_OK == rw_world_step(w,0));
        }
        CHECK(probe.calls==1 && probe.parent_id==1);
        if (mode==0) {
            CHECK(probe.lifecycle.present && probe.lifecycle.listed && !probe.lifecycle.removed);
            CHECK(probe.lifecycle.team_registered && probe.health==100);
        } else {
            CHECK(probe.lifecycle.present && !probe.lifecycle.listed && !probe.lifecycle.removed);
            CHECK(!probe.lifecycle.team_registered && probe.health==0);
        }
        uint32_t count,parent;
        CHECK(RW_OK == rw_world_get_cargo(w,1,&count,NULL,0) && !count);
        rw_object_state object;
        CHECK(RW_OK == rw_world_get_object(w,2,&object));
        CHECK(object.health.health==(kill ? -1.0f:100.0f));
        CHECK(RW_OK == rw_world_get_transport_parent(w,2,&parent) && !parent);
        if (kill) {
            CHECK(RW_OK == rw_world_check_death(w,2));
            CHECK(RW_OK == rw_world_get_object(w,2,&object) && object.health.dead);
        }
        rw_world_destroy(w);
    }
    /* 空舱不读取条件，即使回调返回错误也不阻止死亡。 */
    {
        rw_world *w=NULL;
        rw_world_config cfg={1,2,2,100,100,0,0};
        CHECK(RW_OK == rw_world_create(&cfg,&w));
        rw_unit_state unit=world_unit(1);
        rw_health_state health={.health=100,.max_health=100,.build_progress=1};
        CHECK(RW_OK == rw_world_add(w,&unit) && RW_OK == rw_world_set_health(w,1,&health));
        CHECK(RW_OK == rw_world_enable_lifecycle(w,1,RW_DEATH_KEEP_WRECK|RW_DEATH_CLEAR_CARGO,1));
        cargo_condition_probe probe={.result=RW_NOT_FOUND, .calls=0, .parent_id=0};
        CHECK(RW_OK == rw_world_set_cargo_condition(w,1,cargo_condition,&probe));
        CHECK(RW_OK == rw_world_kill(w,1) && probe.calls==0);
        rw_world_destroy(w);
    }
    /* 显式清舱只使用参数，不读取条件；非法回调结果和 NULL context 参数均不改状态。 */
    {
        rw_world *w=NULL;
        rw_world_config cfg={2,2,2,100,100,0,0};
        CHECK(RW_OK == rw_world_create(&cfg,&w));
        for (uint32_t id=1; id<=2; ++id) {
            rw_unit_state unit=world_unit(id);
            rw_health_state health={.health=100,.max_health=100,.build_progress=1};
            CHECK(RW_OK == rw_world_add(w,&unit) && RW_OK == rw_world_set_health(w,id,&health));
            CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK|RW_DEATH_CLEAR_CARGO,1));
        }
        cargo_condition_probe probe={.result=RW_NOT_FOUND, .calls=0, .parent_id=0};
        CHECK(RW_INVALID == rw_world_set_cargo_condition(w,1,NULL,&probe));
        CHECK(RW_NOT_FOUND == rw_world_set_cargo_condition(w,99,cargo_condition,&probe));
        CHECK(RW_OK == rw_world_set_cargo_condition(w,1,cargo_condition,&probe));
        CHECK(RW_OK == rw_world_set_cargo(w,1,(uint32_t[]){2},1));
        CHECK(RW_OK == rw_world_set_transport_parent(w,2,1));
        rw_object_state before, after;
        CHECK(RW_OK == rw_world_get_object(w,2,&before));
        CHECK(RW_OK == rw_world_clear_cargo(w,1,0) && probe.calls==0);
        CHECK(RW_OK == rw_world_get_object(w,2,&after) && after.health.health==100);
        CHECK(RW_OK == rw_world_set_cargo(w,1,(uint32_t[]){2},1));
        CHECK(RW_OK == rw_world_set_transport_parent(w,2,1));
        CHECK(RW_OK == rw_world_clear_cargo(w,1,1) && probe.calls==0);
        CHECK(RW_OK == rw_world_get_object(w,2,&after) && after.health.health==-1);
        CHECK(RW_OK == rw_world_set_cargo(w,1,(uint32_t[]){2},1));
        CHECK(RW_OK == rw_world_set_transport_parent(w,2,1));
        CHECK(RW_OK == rw_world_set_health(w,2,&(rw_health_state){.health=100,.max_health=100,.build_progress=1}));
        probe.result=2; probe.calls=0;
        CHECK(RW_INVALID == rw_world_kill(w,1) && probe.calls==1);
        CHECK(RW_OK == rw_world_get_object(w,1,&after) && after.health.health==100 && after.lifecycle.listed);
        CHECK(RW_OK == rw_world_get_object(w,2,&after) && after.health.health==100 && after.lifecycle.listed);
        CHECK(RW_OK == rw_world_set_cargo_condition(w,1,NULL,NULL));
        CHECK(RW_OK == rw_world_kill(w,1));
        CHECK(RW_OK == rw_world_get_object(w,2,&after) && after.health.health==100);
        CHECK(RW_OK == rw_world_set_cargo_condition(w,1,cargo_condition,&probe));
        CHECK(RW_OK == rw_world_set_cargo_condition(w,1,NULL,NULL));
        rw_world_destroy(w);
    }
    /* 等待和已交付的任务均属同一世界；回调失败不得删除任务或嵌套提交。 */
    for (unsigned delivered=0; delivered<2; ++delivered) {
        rw_world *w=NULL;
        rw_world_config cfg={2,2,2,100,100,0,0};
        CHECK(RW_OK == rw_world_create(&cfg,&w));
        rw_map_tile tiles[4]={{0}};
        CHECK(RW_OK == rw_world_set_map_tiles(w,tiles,4));
        for (uint32_t id=1; id<=2; ++id) {
            rw_unit_state unit=world_unit(id);
            rw_health_state health={.health=100,.max_health=100,.build_progress=1};
            CHECK(RW_OK == rw_world_add(w,&unit) && RW_OK == rw_world_set_health(w,id,&health));
            CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK|RW_DEATH_CLEAR_CARGO,1));
        }
        CHECK(RW_OK == rw_world_set_cargo(w,1,(uint32_t[]){2},1));
        CHECK(RW_OK == rw_world_set_transport_parent(w,2,1));
        cargo_reentry_probe probe={.base={.result=0},.world=w,.child_id=2,.nested_result=RW_OK,
                                   .group_result=RW_OK,.loaded=99};
        rw_path_request request={.start={0,0},.end={1,1},.movement_type=RW_MOVE_LAND};
        CHECK(RW_OK == rw_world_queue_path(w,&request,RW_PATH_LOCKSTEP,&probe.job));
        rw_path_timing before_timing, after_timing;
        CHECK(RW_OK == rw_path_job_timing(probe.job,&before_timing));
        if (delivered) {
            CHECK(RW_OK == rw_world_step(w,before_timing.remaining+1));
            CHECK(RW_OK == rw_world_step(w,0));
            CHECK(RW_OK == rw_path_job_timing(probe.job,&before_timing) && before_timing.released);
        }
        CHECK(RW_OK == rw_world_set_cargo_condition(w,1,cargo_condition_reentrant,&probe));
        rw_object_state before[2], after;
        CHECK(RW_OK == rw_world_get_object(w,1,&before[0]) && RW_OK == rw_world_get_object(w,2,&before[1]));
        CHECK(RW_INVALID == rw_world_kill(w,1));
        CHECK(probe.base.calls==1 && probe.base.parent_id==1 && probe.group_result==RW_INVALID &&
              probe.nested_result==RW_INVALID);
        CHECK(probe.rules_result==RW_INVALID && probe.load_result==RW_INVALID && probe.loaded==99);
        for (uint32_t id=1; id<=2; ++id)
            CHECK(RW_OK == rw_world_get_object(w,id,&after) && !memcmp(&before[id-1],&after,sizeof(after)));
        uint32_t count, cargo;
        CHECK(RW_OK == rw_world_get_cargo(w,1,&count,&cargo,1) && count==1 && cargo==2);
        CHECK(RW_OK == rw_path_job_timing(probe.job,&after_timing));
        CHECK(!memcmp(&before_timing,&after_timing,sizeof(after_timing)));
        rw_grid_point points[4];
        CHECK((int32_t)delivered == rw_path_job_read(probe.job,points,4,&count));
        CHECK(delivered ? count>0 : count==0);
        rw_path_job_destroy(probe.job);
        CHECK(RW_OK == rw_world_step(w,0));
        rw_world_destroy(w);
    }
    /* 致死受击入口与强制死亡共用动态清舱条件，受击输出和子对象状态一次提交。 */
    {
        rw_world *w=NULL;
        rw_world_config cfg={2,2,2,100,100,0,0};
        CHECK(RW_OK == rw_world_create(&cfg,&w));
        for (uint32_t id=1; id<=2; ++id) {
            rw_unit_state unit=world_unit(id);
            rw_health_state health={.health=100,.max_health=100,.build_progress=1};
            CHECK(RW_OK == rw_world_add(w,&unit) && RW_OK == rw_world_set_health(w,id,&health));
            CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK|RW_DEATH_CLEAR_CARGO,1));
        }
        cargo_condition_probe probe={.result=1,.calls=0,.parent_id=0};
        CHECK(RW_OK == rw_world_set_cargo_condition(w,1,cargo_condition,&probe));
        CHECK(RW_OK == rw_world_set_cargo(w,1,(uint32_t[]){2},1));
        CHECK(RW_OK == rw_world_set_transport_parent(w,2,1));
        rw_damage_result damage={0};
        CHECK(RW_OK == rw_world_damage(w,1,100,NULL,0,&damage));
        CHECK(damage.death_requested && damage.remaining==0 && probe.calls==1 && probe.parent_id==1);
        rw_object_state object;
        CHECK(RW_OK == rw_world_get_object(w,2,&object) && object.health.health==-1 &&
              !(object.unit.flags & RW_UNIT_TRANSPORTED));
        rw_world_destroy(w);
    }
    /* 直接死亡及跨帧落地的条件错误均回滚父子对象、舱序与时钟。 */
    for (unsigned deferred=0; deferred<2; ++deferred) {
        rw_world *w=NULL;
        rw_world_config cfg={2,2,2,100,100,0,0};
        CHECK(RW_OK == rw_world_create(&cfg,&w));
        for (uint32_t id=1; id<=2; ++id) {
            rw_unit_state unit=world_unit(id);
            rw_health_state health={.health=100,.max_health=100,.build_progress=1};
            CHECK(RW_OK == rw_world_add(w,&unit) && RW_OK == rw_world_set_health(w,id,&health));
            CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK|RW_DEATH_CLEAR_CARGO|
                (deferred ? RW_DEATH_DEFER_CARGO:0),1));
        }
        CHECK(RW_OK == rw_world_set_cargo(w,1,(uint32_t[]){2},1));
        CHECK(RW_OK == rw_world_set_transport_parent(w,2,1));
        cargo_condition_probe probe={.result=RW_NOT_FOUND, .calls=0, .parent_id=0};
        CHECK(RW_OK == rw_world_set_cargo_condition(w,1,cargo_condition,&probe));
        if (deferred) {
            CHECK(RW_OK == rw_world_set_death_fall(w,1,&(rw_death_fall_state){.acceleration=.06f}));
            CHECK(RW_OK == rw_world_set_height(w,1,.01f));
            CHECK(RW_OK == rw_world_kill(w,1) && probe.calls==0);
            CHECK(RW_OK == rw_world_step(w,1) && probe.calls==0);
        }
        rw_object_state before[2], after;
        CHECK(RW_OK == rw_world_get_object(w,1,&before[0]) && RW_OK == rw_world_get_object(w,2,&before[1]));
        int32_t time,tick,before_time,before_tick;
        CHECK(RW_OK == rw_world_clock(w,&before_time,&before_tick));
        CHECK(RW_NOT_FOUND == (deferred ? rw_world_step(w,1):rw_world_kill(w,1)) && probe.calls==1);
        for (uint32_t id=1; id<=2; ++id)
            CHECK(RW_OK == rw_world_get_object(w,id,&after) && !memcmp(&before[id-1],&after,sizeof(after)));
        uint32_t count, cargo;
        CHECK(RW_OK == rw_world_get_cargo(w,1,&count,&cargo,1) && count==1 && cargo==2);
        CHECK(RW_OK == rw_world_clock(w,&time,&tick) && time==before_time && tick==before_tick);
        rw_world_destroy(w);
    }
    return 0;
}

static int attachment_lifecycle(void) {
    rw_world_config cfg={6,64,64,20,20,-17,0};
    rw_world *w=NULL;
    CHECK(RW_OK == rw_world_create(&cfg,&w));
    for (uint32_t id=1;id<=6;++id) {
        rw_unit_state u=world_unit(id);
        u.motion.heading=123;
        rw_health_state h={.health=100,.max_health=100,.build_progress=1};
        CHECK(RW_OK == rw_world_add(w,&u));
        CHECK(RW_OK == rw_world_set_health(w,id,&h));
        CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK|RW_DEATH_CLEAR_COLLIDABLE,1));
    }
    const uint32_t keep[]={0,1,0};
    CHECK(RW_OK == rw_world_configure_attachments(w,1,keep,3,1));
    CHECK(RW_OK == rw_world_configure_attachments(w,2,keep,3,1));
    CHECK(RW_OK == rw_world_configure_attachments(w,3,NULL,0,0));
    CHECK(RW_OK == rw_world_attach(w,1,2,2));
    CHECK(RW_OK == rw_world_attach(w,2,3,0));
    CHECK(RW_OK == rw_world_attach(w,1,4,1));
    CHECK(RW_INVALID == rw_world_attach(w,2,1,1));
    CHECK(RW_INVALID == rw_world_attach(w,1,5,2));
    CHECK(RW_INVALID == rw_world_attach(w,1,2,0));
    CHECK(RW_INVALID == rw_world_configure_attachments(w,1,keep,3,1));
    rw_attachment_state state;
    rw_attachment_slot slots[3]={{99,99},{99,99},{99,99}};
    CHECK(28 == rw_attachment_state_size());
    CHECK(RW_CAPACITY == rw_world_get_attachments(w,1,&state,slots,2));
    CHECK(slots[0].unit_id==99 && state.slot_count==3 && state.stored_slot_count==3);
    CHECK(RW_OK == rw_world_get_attachments(w,1,&state,slots,3));
    CHECK(state.parent_heading==123 && slots[0].unit_id==0 && slots[2].unit_id==2);
    CHECK(RW_OK == rw_world_get_attachments(w,2,&state,slots,3));
    CHECK(state.parent_id==1 && state.slot==2 && state.attached_ms==-17);
    rw_unit_state u; rw_collision_state collision;
    CHECK(RW_OK == rw_world_get(w,2,&u,&collision));
    CHECK((u.flags&RW_UNIT_ATTACHED) && !(u.flags&RW_UNIT_COLLIDABLE));
    CHECK(RW_OK == rw_world_set(w,&u));
    u.flags&=~(uint32_t)RW_UNIT_ATTACHED;
    CHECK(RW_INVALID == rw_world_set(w,&u));
    CHECK(RW_OK == rw_world_detach(w,3));
    CHECK(RW_OK == rw_world_get(w,3,&u,&collision) && !(u.flags&RW_UNIT_COLLIDABLE));
    CHECK(RW_OK == rw_world_get_attachments(w,3,&state,NULL,0));
    CHECK(!state.parent_id && state.slot==-1 && state.attached_ms==-17);
    CHECK(RW_OK == rw_world_attach(w,2,3,0));
    CHECK(RW_OK == rw_world_attach(w,2,5,1));
    CHECK(RW_OK == rw_world_collide(w,0,27,0));
    CHECK(RW_OK == rw_world_kill(w,1));
    rw_object_state object;
    CHECK(RW_OK == rw_world_get_object(w,1,&object) && object.lifecycle.present && object.health.dead);
    /* 父死亡用 ci() 级联：子不留残骸，也不执行其清碰撞回调。 */
    CHECK(RW_OK == rw_world_get_object(w,2,&object));
    CHECK(object.lifecycle.removed && object.health.dead && object.lifecycle.death_ms==27);
    CHECK(object.unit.flags&RW_UNIT_COLLIDABLE);
    CHECK(RW_OK == rw_world_get_object(w,3,&object) && object.lifecycle.removed && object.health.dead);
    CHECK(!(object.unit.flags&RW_UNIT_COLLIDABLE));
    CHECK(RW_OK == rw_world_get_object(w,4,&object) && object.lifecycle.listed && !object.health.dead);
    CHECK(object.unit.flags&RW_UNIT_COLLIDABLE);
    CHECK(RW_OK == rw_world_get_object(w,5,&object) && object.lifecycle.listed && !object.health.dead);
    CHECK(3 == rw_world_count(w) && 4 == rw_world_object_count(w));
    CHECK(RW_OK == rw_world_get_attachments(w,1,&state,slots,3));
    CHECK(state.stored_slot_count==3 && !slots[0].unit_id && !slots[1].unit_id && !slots[2].unit_id);
    CHECK(RW_OK == rw_world_detach(w,1));
    rw_world_destroy(w);

    CHECK(RW_OK == rw_world_create(&cfg,&w));
    for (uint32_t id=1;id<=3;++id) {
        u=world_unit(id);
        rw_health_state h={.health=100,.max_health=100,.build_progress=1};
        CHECK(RW_OK == rw_world_add(w,&u));
        CHECK(RW_OK == rw_world_set_health(w,id,&h));
        CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK,1));
    }
    CHECK(RW_OK == rw_world_configure_attachments(w,1,keep,3,1));
    CHECK(RW_OK == rw_world_attach(w,1,2,0));
    CHECK(RW_OK == rw_world_attach(w,1,3,1));
    CHECK(RW_OK == rw_world_remove(w,1));
    CHECK(RW_OK == rw_world_get_object(w,1,&object) && object.lifecycle.removed && object.health.health==100);
    CHECK(RW_OK == rw_world_get_object(w,2,&object) && object.lifecycle.removed && object.health.health==0);
    CHECK(RW_OK == rw_world_get_object(w,3,&object) && !object.health.dead && object.lifecycle.listed);
    rw_world_destroy(w);
    return 0;
}

static int management_removal(void) {
    rw_world_config cfg={3,64,64,20,20,17,0};
    rw_world *w=NULL;
    CHECK(RW_OK == rw_world_create(&cfg,&w));
    for (uint32_t id=1;id<=3;++id) {
        rw_unit_state u=world_unit(id);
        u.flags|=RW_UNIT_CAN_MOVE|RW_UNIT_MOBILE|RW_UNIT_COLLIDABLE;
        u.collision_dirty=1;
        rw_health_state h={.health=100,.max_health=100,.build_progress=1};
        CHECK(RW_OK == rw_world_add(w,&u));
        CHECK(RW_OK == rw_world_set_health(w,id,&h));
        CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK,1));
    }
    CHECK(RW_OK == rw_world_collide(w,0,17,0));
    rw_object_state before,after;
    CHECK(RW_OK == rw_world_get_object(w,1,&before) && before.collision.neighbors.count>0);
    CHECK(RW_OK == rw_world_remove(w,1));
    CHECK(RW_OK == rw_world_get_object(w,1,&after));
    /* 管理移除维持旧契约：无订单时保留候选，不要求浮点运算环境。 */
    CHECK(!memcmp(&before.collision.neighbors,&after.collision.neighbors,sizeof(before.collision.neighbors)));
    CHECK(0 == fesetround(FE_DOWNWARD));
    int32_t status=rw_world_remove(w,2);
    CHECK(0 == fesetround(FE_TONEAREST));
    CHECK(RW_OK == status);
    rw_move_order order={{200,100},0};
    CHECK(RW_OK == rw_world_queue_move(w,3,&order));
    CHECK(0 == fesetround(FE_DOWNWARD));
    status=rw_world_remove(w,3);
    CHECK(0 == fesetround(FE_TONEAREST));
    CHECK(RW_FLOAT_ENV == status && 1 == rw_world_count(w));
    CHECK(RW_OK == rw_world_remove(w,3));
    rw_world_destroy(w);
    return 0;
}

static int object_removal(void) {
    rw_world_config cfg={2,64,64,20,20,17,0};
    rw_world *w=NULL;
    CHECK(RW_OK == rw_world_create(&cfg,&w));
    rw_unit_state u=world_unit(1);
    rw_health_state h={.health=100,.max_health=100,.build_progress=1};
    CHECK(RW_OK == rw_world_add(w,&u));
    CHECK(RW_OK == rw_world_set_health(w,1,&h));
    CHECK(RW_OK == rw_world_enable_lifecycle(w,1,RW_DEATH_KEEP_WRECK,1));
    CHECK(RW_OK == rw_world_collide(w,0,17,0));
    rw_object_state before,after;
    CHECK(RW_OK == rw_world_get_object(w,1,&before));
    CHECK(RW_INVALID == rw_world_remove_wreck(w,1));
    CHECK(RW_OK == rw_world_remove_object(w,1));
    CHECK(RW_OK == rw_world_get_object(w,1,&after));
    CHECK(!memcmp(&before.health,&after.health,sizeof(h)) && after.lifecycle.death_ms==0);
    CHECK(!after.lifecycle.listed && !after.lifecycle.present && after.lifecycle.removed && !after.lifecycle.team_registered);
    CHECK(before.collision.cell_x==after.collision.cell_x && before.collision.cell_y==after.collision.cell_y);
    /* 仅空间桶持有的移除对象仍必须跨回收保留；死亡时才真正摘桶。 */
    for (uint32_t id=2;id<24;++id) {
        u=world_unit(id);
        CHECK(RW_OK == rw_world_add(w,&u) && RW_OK == rw_world_remove(w,id));
    }
    CHECK(RW_OK == rw_world_step(w,0));
    CHECK(RW_OK == rw_world_get_object(w,1,&after) && !after.health.dead);
    CHECK(before.collision.cell_x==after.collision.cell_x && before.collision.cell_y==after.collision.cell_y);
    CHECK(RW_OK == rw_world_remove_object(w,1));
    CHECK(RW_OK == rw_world_kill(w,1));
    CHECK(RW_OK == rw_world_get_object(w,1,&after) && after.health.dead && after.collision.cell_x==-1);
    for (uint32_t id=24;id<48;++id) {
        u=world_unit(id);
        CHECK(RW_OK == rw_world_add(w,&u) && RW_OK == rw_world_remove(w,id));
    }
    CHECK(RW_NOT_FOUND == rw_world_get_object(w,1,&after));
    rw_world_destroy(w);
    CHECK(RW_INVALID == rw_world_remove_object(NULL,1));
    return 0;
}

static int deep_attachments(void) {
    enum { DEPTH=1024 };
    rw_world_config cfg={DEPTH,64,64,20,20,INT32_MIN,0};
    rw_world *w=NULL;
    CHECK(RW_OK == rw_world_create(&cfg,&w));
    const uint32_t keep=0;
    for (uint32_t id=1;id<=DEPTH;++id) {
        rw_unit_state u=world_unit(id);
        rw_health_state h={.health=-2,.max_health=100,.build_progress=1};
        CHECK(RW_OK == rw_world_add(w,&u));
        CHECK(RW_OK == rw_world_set_health(w,id,&h));
        CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK,0));
        CHECK(RW_OK == rw_world_configure_attachments(w,id,&keep,1,1));
        if (id>1) CHECK(RW_OK == rw_world_attach(w,id-1,id,0));
    }
    CHECK(RW_INVALID == rw_world_attach(w,DEPTH,1,0));
    CHECK(RW_OK == rw_world_kill(w,1));
    CHECK(0 == rw_world_count(w) && 1 == rw_world_object_count(w));
    for (uint32_t id=1;id<=DEPTH;++id) {
        rw_object_state object;
        CHECK(RW_OK == rw_world_get_object(w,id,&object));
        CHECK(object.health.dead && object.health.health==-2 && object.lifecycle.death_ms==INT32_MIN);
        CHECK((id==1) == (object.lifecycle.present!=0) && (id!=1) == (object.lifecycle.removed!=0));
    }
    rw_world_destroy(w);
    return 0;
}

static int building_lifecycle(void) {
    rw_world_config cfg={2,16,16,20,20,17,0};
    rw_world *w=NULL;
    CHECK(RW_OK == rw_world_create(&cfg,&w));
    rw_map_tile tiles[256]={0};
    CHECK(RW_OK == rw_world_set_map_tiles(w,tiles,256));
    rw_unit_footprint fp={.kind=RW_FOOTPRINT_BUILDING,.movement={-1,-1,1,1},.placement={-2,-2,2,2}};
    for (uint32_t id=1;id<=2;++id) {
        rw_unit_state u=world_unit(id);
        u.flags=RW_UNIT_ORDERABLE|RW_UNIT_COLLIDABLE|RW_UNIT_ACTIVE;
        u.motion.x=id==1 ? 100.f:240.f; u.motion.y=100;
        u.motion.turn_acceleration=-1;
        rw_health_state h={.health=100,.max_health=100,.build_progress=id==1 ? 1:.5f};
        CHECK(RW_OK == rw_world_add(w,&u));
        CHECK(RW_OK == rw_world_set_health(w,id,&h));
        CHECK(RW_INVALID == rw_world_enable_lifecycle(w,id,RW_DEATH_BUILDING,0));
        CHECK(RW_OK == rw_world_set_footprint(w,id,&fp));
        CHECK(RW_INVALID == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK,0));
        CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_BUILDING|RW_DEATH_KEEP_WRECK|RW_DEATH_CLEAR_COLLIDABLE,1));
    }
    rw_unit_footprint ordinary={0};
    CHECK(RW_INVALID == rw_world_set_footprint(w,1,&ordinary));
    CHECK(RW_OK == rw_world_rebuild_occupancy(w));
    rw_tile_info info;
    CHECK(RW_OK == rw_world_tile_info(w,RW_MOVE_LAND,5,5,&info) && info.blocked && info.clearance==0);
    CHECK(RW_OK == rw_world_kill(w,1));
    CHECK(RW_OK == rw_world_tile_info(w,RW_MOVE_LAND,5,5,&info) && !info.blocked && info.clearance==4);
    CHECK(RW_OK == rw_world_tile_info(w,RW_MOVE_LAND,12,5,&info) && info.blocked);
    CHECK(RW_OK == rw_world_tile_info(w,RW_MOVE_BUILDING,3,5,&info) && !info.blocked);
    rw_object_state object;
    CHECK(RW_OK == rw_world_get_object(w,1,&object) && object.lifecycle.present && !(object.unit.flags&RW_UNIT_COLLIDABLE));
    /* 重复强制死亡也通知地图；第 51 次通知留到帧末，净空等紧急请求重建。 */
    for (int i=0;i<49;++i) CHECK(RW_OK == rw_world_kill(w,1));
    rw_damage_result result;
    CHECK(RW_OK == rw_world_damage(w,2,100,NULL,1,&result) && result.death_requested);
    CHECK(RW_OK == rw_world_get_object(w,2,&object) && !object.lifecycle.present && object.lifecycle.removed);
    /* 未建成分支跳过具体类型的完成建筑回调，因此不应用其清碰撞/保留残骸策略。 */
    CHECK(object.unit.flags&RW_UNIT_COLLIDABLE);
    CHECK(RW_OK == rw_world_tile_info(w,RW_MOVE_LAND,12,5,&info) && info.blocked && info.clearance==0);
    CHECK(RW_OK == rw_world_step(w,0));
    CHECK(RW_OK == rw_world_tile_info(w,RW_MOVE_LAND,12,5,&info) && !info.blocked && info.clearance==0);
    CHECK(RW_OK == rw_world_prepare_path(w,RW_MOVE_LAND,1));
    CHECK(RW_OK == rw_world_tile_info(w,RW_MOVE_LAND,12,5,&info) && !info.blocked && info.clearance==4);
    CHECK(1 == rw_world_object_count(w));
    /* 普通移除不执行死亡回调，宿主仍负责显式刷新建筑占位。 */
    rw_unit_state u=world_unit(3);
    u.flags=RW_UNIT_ORDERABLE|RW_UNIT_ACTIVE; u.motion.x=100; u.motion.y=100;
    rw_health_state h={.health=100,.max_health=100,.build_progress=1};
    CHECK(RW_OK == rw_world_add(w,&u));
    CHECK(RW_OK == rw_world_set_footprint(w,3,&fp));
    CHECK(RW_OK == rw_world_set_health(w,3,&h));
    CHECK(RW_OK == rw_world_enable_lifecycle(w,3,RW_DEATH_BUILDING,0));
    CHECK(RW_OK == rw_world_rebuild_buildings(w));
    CHECK(RW_OK == rw_world_remove(w,3));
    CHECK(RW_OK == rw_world_step(w,0));
    CHECK(RW_OK == rw_world_tile_info(w,RW_MOVE_LAND,5,5,&info) && info.blocked);
    CHECK(RW_OK == rw_world_rebuild_buildings(w));
    CHECK(RW_OK == rw_world_tile_info(w,RW_MOVE_LAND,5,5,&info) && !info.blocked);
    rw_world_destroy(w);
    return 0;
}

static int target_references(void) {
    rw_world_config config={4,64,64,20,20,0,0};
    rw_world *w=NULL;
    CHECK(RW_OK == rw_world_create(&config,&w));
    for (uint32_t id=1;id<=3;++id) {
        rw_unit_state u=world_unit(id);
        rw_health_state h={.health=100,.max_health=100,.build_progress=1};
        CHECK(RW_OK == rw_world_add(w,&u));
        CHECK(RW_OK == rw_world_set_health(w,id,&h));
        CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK,0));
    }
    rw_target_state targets={2,2,3},state={99,99,99};
    uint32_t ids[]={2,3,2},copy[]={99,99,99};
    CHECK(12 == rw_target_state_size());
    CHECK(RW_OK == rw_world_set_targets(w,1,&targets,ids));
    CHECK(RW_CAPACITY == rw_world_get_targets(w,1,&state,copy,2));
    CHECK(state.attack_target_id==2 && state.turret_count==2 && state.stored_turret_count==3);
    CHECK(copy[0]==99 && copy[1]==99 && copy[2]==99);
    CHECK(RW_INVALID == rw_world_get_targets(w,1,&state,(uint32_t *)&state,3));
    ids[1]=999;
    CHECK(RW_NOT_FOUND == rw_world_set_targets(w,1,&targets,ids));
    CHECK(RW_OK == rw_world_get_targets(w,1,&state,copy,3));
    CHECK(copy[0]==2 && copy[1]==3 && copy[2]==2);
    CHECK(RW_OK == rw_world_remove(w,2));
    for (uint32_t id=4;id<30;++id) {
        rw_unit_state u=world_unit(id);
        CHECK(RW_OK == rw_world_add(w,&u) && RW_OK == rw_world_remove(w,id));
    }
    rw_object_state object;
    CHECK(RW_OK == rw_world_get_object(w,2,&object));
    CHECK(RW_OK == rw_world_kill(w,1));
    CHECK(RW_OK == rw_world_get_targets(w,1,&state,copy,3));
    CHECK(state.attack_target_id==0 && copy[0]==0 && copy[1]==0 && copy[2]==2);
    /* 死者的多余炮塔槽位仍可保留引用，不能随实际炮塔一起清空。 */
    for (uint32_t id=30;id<60;++id) {
        rw_unit_state u=world_unit(id);
        CHECK(RW_OK == rw_world_add(w,&u) && RW_OK == rw_world_remove(w,id));
    }
    CHECK(RW_OK == rw_world_get_object(w,2,&object));
    targets=(rw_target_state){1,1,0};
    CHECK(RW_OK == rw_world_set_targets(w,3,&targets,NULL));
    CHECK(RW_OK == rw_world_remove_wreck(w,1));
    for (uint32_t id=60;id<90;++id) {
        rw_unit_state u=world_unit(id);
        CHECK(RW_OK == rw_world_add(w,&u) && RW_OK == rw_world_remove(w,id));
    }
    CHECK(RW_OK == rw_world_get_object(w,1,&object) && RW_OK == rw_world_get_object(w,2,&object));
    CHECK(RW_OK == rw_world_get_targets(w,3,&state,NULL,0) && state.attack_target_id==1);
    targets.attack_target_id=0;
    CHECK(RW_OK == rw_world_set_targets(w,3,&targets,NULL));
    for (uint32_t id=90;id<120;++id) {
        rw_unit_state u=world_unit(id);
        CHECK(RW_OK == rw_world_add(w,&u) && RW_OK == rw_world_remove(w,id));
    }
    CHECK(RW_NOT_FOUND == rw_world_get_object(w,1,&object));
    CHECK(RW_NOT_FOUND == rw_world_get_object(w,2,&object));
    CHECK(RW_OK == rw_world_kill(w,3));
    CHECK(RW_OK == rw_world_get_targets(w,3,&state,NULL,0) && state.turret_count==1);
    rw_world_destroy(w);
    return 0;
}

static int target_validity_step(void) {
    rw_world_config config={14,64,64,20,20,0,0};
    rw_world *w=NULL;
    CHECK(RW_OK == rw_world_create(&config,&w));
    const int32_t teams[]={0,0,0,1,0,1,1,0,1,0,0,0,0,0};
    for (uint32_t id=1;id<=14;++id) {
        rw_unit_state unit=world_unit(id);
        unit.team=teams[id-1];
        if (id==1 || id==3 || id==5 || id==8 || id==12 || id==14)
            unit.flags|=RW_UNIT_AUTO_TARGET;
        CHECK(RW_OK == rw_world_add(w,&unit));
        rw_health_state health={.health=100,.max_health=100,.build_progress=1};
        CHECK(RW_OK == rw_world_set_health(w,id,&health));
        CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK,1));
    }
    uint32_t keep_alive=0,inherit=RW_ATTACHMENT_INHERIT_TARGET_IF_EMPTY,no_rules=0;
    CHECK(RW_OK == rw_world_configure_attachments(w,11,&keep_alive,1,1));
    CHECK(RW_OK == rw_world_set_attachment_targets(w,11,&inherit,1));
    CHECK(RW_OK == rw_world_configure_attachments(w,13,&keep_alive,1,1));
    CHECK(RW_OK == rw_world_set_attachment_targets(w,13,&no_rules,1));
    CHECK(RW_OK == rw_world_attach(w,11,12,0));
    CHECK(RW_OK == rw_world_attach(w,13,14,0));
    CHECK(RW_OK == rw_world_kill(w,4));
    CHECK(RW_OK == rw_world_set_transport_parent(w,6,7));

    rw_target_state target={2,0,1};
    uint32_t turret_target=2;
    CHECK(RW_OK == rw_world_set_targets(w,1,&target,&turret_target));
    target=(rw_target_state){4,0,0};
    CHECK(RW_OK == rw_world_set_targets(w,3,&target,NULL));
    target=(rw_target_state){6,0,0};
    CHECK(RW_OK == rw_world_set_targets(w,5,&target,NULL));
    target=(rw_target_state){9,0,0};
    CHECK(RW_OK == rw_world_set_targets(w,8,&target,NULL));
    target=(rw_target_state){2,0,0};
    CHECK(RW_OK == rw_world_set_targets(w,10,&target,NULL));
    CHECK(RW_OK == rw_world_set_targets(w,11,&target,NULL));
    CHECK(RW_OK == rw_world_set_targets(w,13,&target,NULL));
    CHECK(RW_OK == rw_world_set_targets(w,14,&target,NULL));
    CHECK(RW_OK == rw_world_step(w,1));

    rw_target_state observed;
    uint32_t observed_turret=0;
    CHECK(RW_OK == rw_world_get_targets(w,1,&observed,&observed_turret,1));
    CHECK(observed.attack_target_id==0 && observed_turret==2);
    CHECK(RW_OK == rw_world_get_targets(w,3,&observed,NULL,0) && observed.attack_target_id==0);
    CHECK(RW_OK == rw_world_get_targets(w,5,&observed,NULL,0) && observed.attack_target_id==0);
    CHECK(RW_OK == rw_world_get_targets(w,8,&observed,NULL,0) && observed.attack_target_id==9);
    CHECK(RW_OK == rw_world_get_targets(w,10,&observed,NULL,0) && observed.attack_target_id==2);
    CHECK(RW_OK == rw_world_get_targets(w,12,&observed,NULL,0) && observed.attack_target_id==2);
    CHECK(RW_OK == rw_world_get_targets(w,14,&observed,NULL,0) && observed.attack_target_id==0);

    target.attack_target_id=2;
    CHECK(RW_OK == rw_world_set_targets(w,1,&target,&turret_target));
    rw_event_listener listener={RW_EVENT_NEW_MESSAGE,RW_EVENT_ADD_ENERGY,1,RW_MESSAGE_NONE,FLT_MAX};
    rw_event_state event={1,FLT_MAX,1};
    CHECK(RW_OK == rw_world_set_events(w,14,&event,&listener));
    CHECK(RW_OK == rw_world_emit_event(w,14,RW_EVENT_NEW_MESSAGE,0));
    CHECK(RW_INVALID == rw_world_step(w,0));
    CHECK(RW_OK == rw_world_get_targets(w,1,&observed,&observed_turret,1));
    CHECK(observed.attack_target_id==2 && observed_turret==2);
    rw_world_destroy(w);
    return 0;
}

static int target_profile_step(void) {
    rw_world_config config={3,64,64,20,20,0,0};
    rw_world *world=NULL;
    CHECK(RW_OK == rw_world_create(&config,&world));
    const int32_t teams[]={0,4,2};
    const float x[]={100,120,80};
    for (uint32_t id=1;id<=3;++id) {
        rw_unit_state unit=world_unit(id);
        unit.team=teams[id-1];
        unit.motion.x=x[id-1]; unit.motion.y=100;
        if (id==1) unit.flags|=RW_UNIT_AUTO_TARGET;
        CHECK(RW_OK == rw_world_add(world,&unit));
    }
    rw_target_profile attacker={.attack_classes=1,.hostile_teams=(1u<<2)|(1u<<4),
        .flags=RW_TARGET_ATTACK_ENABLED|RW_TARGET_SEARCH_ENABLED|RW_TARGET_RANGE_LIMITED|RW_TARGET_TEAM_MASK,
        .attack_range=100};
    rw_target_profile target={.target_classes=1};
    CHECK(sizeof(rw_target_profile) == rw_target_profile_size());
    CHECK(RW_OK == rw_world_set_target_profile(world,1,&attacker));
    CHECK(RW_OK == rw_world_set_target_profile(world,2,&target));
    CHECK(RW_OK == rw_world_set_target_profile(world,3,&target));
    rw_target_profile observed={0};
    CHECK(RW_OK == rw_world_get_target_profile(world,1,&observed) && !memcmp(&attacker,&observed,sizeof(attacker)));
    CHECK(RW_OK == rw_world_step(world,0));
    rw_target_state state={0};
    CHECK(RW_OK == rw_world_get_targets(world,1,&state,NULL,0) && state.attack_target_id==3);
    float timer=0;
    CHECK(RW_OK == rw_world_get_target_timer(world,1,&timer) && timer==20);
    CHECK(RW_OK == rw_world_get_attack_timer(world,1,&timer) && timer==20);

    attacker.hostile_teams=1u<<4;
    CHECK(RW_OK == rw_world_set_target_profile(world,1,&attacker));
    CHECK(RW_OK == rw_world_step(world,20));
    CHECK(RW_OK == rw_world_get_targets(world,1,&state,NULL,0) && state.attack_target_id==2);

    attacker.attack_range=10;
    CHECK(RW_OK == rw_world_set_target_profile(world,1,&attacker));
    CHECK(RW_OK == rw_world_step(world,20));
    CHECK(RW_OK == rw_world_get_targets(world,1,&state,NULL,0) && state.attack_target_id==0);

    /* 搜索回调使用半径平方加一，缓存检查使用严格小于，边界目标只保留到下一帧。 */
    attacker.attack_range=20;
    CHECK(RW_OK == rw_world_set_target_profile(world,1,&attacker));
    CHECK(RW_OK == rw_world_step(world,20));
    CHECK(RW_OK == rw_world_get_targets(world,1,&state,NULL,0) && state.attack_target_id==2);
    CHECK(RW_OK == rw_world_step(world,1));
    CHECK(RW_OK == rw_world_get_targets(world,1,&state,NULL,0) && state.attack_target_id==0);
    CHECK(RW_OK == rw_world_get_target_timer(world,1,&timer) && timer==19);

    attacker.attack_range=10;
    attacker.attack_mode=RW_ATTACK_GUARD_AREA;
    CHECK(RW_OK == rw_world_set_target_profile(world,1,&attacker));
    CHECK(RW_OK == rw_world_step(world,19));
    CHECK(RW_OK == rw_world_get_targets(world,1,&state,NULL,0) && state.attack_target_id==2);
    attacker.attack_mode=RW_ATTACK_HOLD_FIRE;
    CHECK(RW_OK == rw_world_set_target_profile(world,1,&attacker));
    CHECK(RW_OK == rw_world_step(world,20));
    CHECK(RW_OK == rw_world_get_targets(world,1,&state,NULL,0) && state.attack_target_id==0);

    /* 可还击目标在武器射程内优先，禁用该类型后回退到另一队。 */
    attacker.attack_range=100;
    attacker.attack_mode=RW_ATTACK_ONLY_IN_RANGE;
    attacker.target_classes=2;
    attacker.hostile_teams|=1u<<2;
    target.attack_classes=2;
    target.flags=RW_TARGET_ATTACK_ENABLED;
    CHECK(RW_OK == rw_world_set_target_profile(world,1,&attacker));
    CHECK(RW_OK == rw_world_set_target_profile(world,2,&target));
    CHECK(RW_OK == rw_world_step(world,20));
    CHECK(RW_OK == rw_world_get_targets(world,1,&state,NULL,0) && state.attack_target_id==2);
    target.target_classes=4;
    CHECK(RW_OK == rw_world_set_target_profile(world,2,&target));
    CHECK(RW_OK == rw_world_step(world,20));
    CHECK(RW_OK == rw_world_get_targets(world,1,&state,NULL,0) && state.attack_target_id==3);
    target.flags=RW_TARGET_UNTARGETABLE;
    target.target_classes=1;
    CHECK(RW_OK == rw_world_set_target_profile(world,3,&target));
    CHECK(RW_OK == rw_world_step(world,20));
    CHECK(RW_OK == rw_world_get_targets(world,1,&state,NULL,0) && state.attack_target_id==0);

    rw_target_profile invalid=attacker;
    invalid.flags=UINT32_MAX;
    CHECK(RW_INVALID == rw_world_set_target_profile(world,1,&invalid));
    invalid=attacker;
    invalid.attack_range=NAN;
    CHECK(RW_INVALID == rw_world_set_target_profile(world,1,&invalid));
    invalid.attack_range=-1;
    CHECK(RW_INVALID == rw_world_set_target_profile(world,1,&invalid));
    invalid=attacker;
    invalid.attack_mode=UINT32_MAX;
    CHECK(RW_INVALID == rw_world_set_target_profile(world,1,&invalid));
    CHECK(RW_INVALID == rw_world_set_target_profile(world,1,NULL));
    CHECK(RW_INVALID == rw_world_get_target_profile(world,1,NULL));
    CHECK(RW_NOT_FOUND == rw_world_set_target_profile(world,4,&attacker));
    CHECK(RW_NOT_FOUND == rw_world_get_target_profile(world,4,&observed));
    CHECK(RW_OK == rw_world_get_target_profile(world,1,&observed) && !memcmp(&attacker,&observed,sizeof(attacker)));
    rw_world_destroy(world);
    return 0;
}

static int turret_tick(void) {
    rw_world_config config={2,64,64,20,20,0,0};
    rw_world *w=NULL;
    CHECK(RW_OK == rw_world_create(&config,&w));
    rw_unit_state first=world_unit(1), second=world_unit(2);
    first.flags|=RW_UNIT_AUTO_TARGET;
    second.team=1;
    second.motion.x=100;
    CHECK(RW_OK == rw_world_add(w,&first));
    CHECK(RW_OK == rw_world_add(w,&second));
    rw_target_profile profile={.flags=RW_TARGET_ATTACK_ENABLED|RW_TARGET_RANGE_LIMITED,.attack_range=200};
    CHECK(RW_OK == rw_world_set_target_profile(w,1,&profile));
    rw_target_state targets={2,2,3};
    uint32_t ids[3]={0,0,1};
    rw_turret_state states[2]={{{30,0,5,0,0},0,0},{{80,0,1,0,0},0,0}};
    rw_turret_runtime runtime[2]={{.lock_timer=-2,.reload_timer=20,.aim_tolerance=5,.linked_turret=-1,
        .flags=RW_TURRET_RETURN_TO_IDLE},{.reload_timer=10,.linked_turret=0}};
    CHECK(sizeof(rw_turret_runtime) == rw_turret_runtime_size());
    CHECK(RW_INVALID == rw_world_set_turret_runtime(w,1,runtime,2));
    CHECK(RW_OK == rw_world_set_targets(w,1,&targets,ids));
    CHECK(RW_OK == rw_world_set_turrets(w,1,states,2));
    CHECK(RW_OK == rw_world_set_turret_runtime(w,1,runtime,2));
    CHECK(RW_INVALID == rw_world_set_turrets(w,1,NULL,0));
    CHECK(RW_INVALID == rw_world_set_targets(w,1,&(rw_target_state){2,2,0},NULL));
    uint32_t count=99;
    runtime[0].linked_turret=1;
    CHECK(RW_INVALID == rw_world_set_turret_runtime(w,1,runtime,2));
    CHECK(RW_CAPACITY == rw_world_get_turret_runtime(w,1,runtime,1,&count));
    CHECK(count==2 && runtime[0].linked_turret==1);
    CHECK(RW_INVALID == rw_world_get_turret_runtime(w,1,runtime,2,&runtime[0].flags));
    CHECK(RW_OK == rw_world_step(w,1));
    CHECK(RW_OK == rw_world_get_targets(w,1,&targets,ids,3));
    CHECK(ids[0]==2 && ids[1]==2 && ids[2]==1);
    CHECK(RW_OK == rw_world_get_turret_runtime(w,1,runtime,2,&count));
    CHECK(runtime[0].previous_angle==30 && runtime[0].lock_timer==-1 && runtime[0].reload_timer==19);
    CHECK(runtime[0].flags==RW_TURRET_RETURN_TO_IDLE && runtime[1].reload_timer==9);
    CHECK(RW_OK == rw_world_step(w,1));
    CHECK(RW_OK == rw_world_get_turrets(w,1,states,2,&count));
    CHECK(states[0].motion.angle==25 && states[1].motion.angle==80);
    CHECK(RW_OK == rw_world_step(w,4));
    CHECK(RW_OK == rw_world_get_turret_runtime(w,1,runtime,2,&count));
    CHECK(runtime[0].lock_timer==70 && !(runtime[0].flags&RW_TURRET_ALIGNED));
    CHECK(RW_OK == rw_world_step(w,1));
    CHECK(RW_OK == rw_world_get_turret_runtime(w,1,runtime,2,&count));
    CHECK(runtime[0].previous_angle==5 && (runtime[0].flags&RW_TURRET_ALIGNED));
    CHECK(RW_OK == rw_world_get_turrets(w,1,states,2,&count));
    CHECK(states[0].motion.angle==0 && states[1].motion.angle==0);

    /* 非目标阶段也执行回正，到达半度内时清角速度并保持 20。 */
    first.flags&=~(uint32_t)RW_UNIT_AUTO_TARGET;
    CHECK(RW_OK == rw_world_set(w,&first));
    states[0].motion.angle=.25f;
    states[0].motion.angular_velocity=4;
    runtime[0].lock_timer=0;
    runtime[0].reload_timer=-1;
    CHECK(RW_OK == rw_world_set_turrets(w,1,states,2));
    CHECK(RW_OK == rw_world_set_turret_runtime(w,1,runtime,2));
    CHECK(RW_OK == rw_world_step(w,1));
    CHECK(RW_OK == rw_world_get_turrets(w,1,states,2,&count));
    CHECK(RW_OK == rw_world_get_turret_runtime(w,1,runtime,2,&count));
    CHECK(states[0].motion.angle==.25f && states[0].motion.angular_velocity==0);
    CHECK(runtime[0].lock_timer==20 && runtime[0].reload_timer==0);
    runtime[0].idle_offset=-30;
    runtime[0].lock_timer=0;
    CHECK(RW_OK == rw_world_set_turret_runtime(w,1,runtime,2));
    CHECK(RW_OK == rw_world_step(w,1));
    CHECK(RW_OK == rw_world_get_turrets(w,1,states,2,&count) && states[0].motion.angle==-4.75f);
    first.flags|=RW_UNIT_AUTO_TARGET;
    first.motion.heading=90;
    CHECK(RW_OK == rw_world_set(w,&first));
    runtime[0].flags=0;
    states[0].mount_x=30;
    states[0].motion.turn_speed=360;
    CHECK(RW_OK == rw_world_set_turrets(w,1,states,2));
    CHECK(RW_OK == rw_world_set_turret_runtime(w,1,runtime,2));
    CHECK(RW_OK == rw_world_step(w,1));
    CHECK(RW_OK == rw_world_get_turrets(w,1,states,2,&count));
    CHECK(states[0].motion.angle < -16 && states[0].motion.angle > -17);
    runtime[0].flags=UINT32_MAX;
    CHECK(RW_INVALID == rw_world_set_turret_runtime(w,1,runtime,2));
    runtime[0].flags=0;
    runtime[0].aim_x=NAN;
    CHECK(RW_INVALID == rw_world_set_turret_runtime(w,1,runtime,2));
    runtime[0].aim_x=0;
    runtime[0].recoil_distance=-2;
    CHECK(RW_INVALID == rw_world_set_turret_runtime(w,1,runtime,2));
    CHECK(RW_OK == rw_world_set_turret_runtime(w,1,NULL,0));
    CHECK(RW_OK == rw_world_get_turret_runtime(w,1,NULL,0,&count) && count==0);
    CHECK(RW_OK == rw_world_set_turrets(w,1,NULL,0));
    rw_world_destroy(w);
    return 0;
}

static int weapon_tick(void) {
    CHECK(sizeof(rw_weapon_state)==rw_weapon_state_size());
    CHECK(sizeof(rw_combat_stats)==rw_combat_stats_size());
    CHECK(sizeof(rw_projectile_state)==rw_projectile_state_size());
    rw_world *w=NULL;
    rw_world_config config={2,64,64,20,20,0,0};
    CHECK(RW_OK==rw_world_create(&config,&w));
    rw_unit_state shooter=world_unit(1),victim=world_unit(2);
    shooter.flags|=RW_UNIT_AUTO_TARGET;
    victim.team=1;
    victim.motion.x=40;
    CHECK(RW_OK==rw_world_add(w,&shooter));
    CHECK(RW_OK==rw_world_add(w,&victim));
    rw_health_state health={.health=65,.max_health=100,.build_progress=1};
    CHECK(RW_OK==rw_world_set_health(w,2,&health));
    CHECK(RW_OK==rw_world_enable_lifecycle(w,2,RW_DEATH_KEEP_WRECK,1));
    rw_target_profile profile={.flags=RW_TARGET_ATTACK_ENABLED|RW_TARGET_SEARCH_ENABLED|RW_TARGET_RANGE_LIMITED,
        .attack_range=160};
    CHECK(RW_OK==rw_world_set_target_profile(w,1,&profile));
    CHECK(RW_OK==rw_world_set_targets(w,1,&(rw_target_state){0,1,1},(uint32_t[]){0}));
    rw_turret_state turret={.motion={.turn_speed=5}};
    rw_turret_runtime runtime={.linked_turret=-1,.aim_tolerance=5,.reload_delay=10};
    rw_weapon_state weapon={.warmup_delay=2,.warmup_decay=1,.barrel_length=10,.projectile_speed=10,
        .projectile_lifetime=60,.damage=40,.flags=RW_WEAPON_ENABLED};
    CHECK(RW_INVALID==rw_world_set_weapons(w,1,&weapon,1));
    CHECK(RW_OK==rw_world_set_turrets(w,1,&turret,1));
    CHECK(RW_OK==rw_world_set_turret_runtime(w,1,&runtime,1));
    CHECK(RW_OK==rw_world_set_weapons(w,1,&weapon,1));
    CHECK(RW_INVALID==rw_world_set_turret_runtime(w,1,NULL,0));
    uint32_t count=0;
    CHECK(RW_CAPACITY==rw_world_get_weapons(w,1,NULL,0,&count) && count==1);
    CHECK(RW_OK==rw_world_set_random_seed(w,-100));
    int32_t seed=0;
    CHECK(RW_OK==rw_world_get_random_seed(w,&seed) && seed==-100);
    CHECK(RW_OK==rw_world_set_combat_stats(w,1,&(rw_combat_stats){.random_counter=7}));
    CHECK(RW_OK==rw_world_step(w,2));
    CHECK(!rw_world_projectile_count(w));
    CHECK(RW_OK==rw_world_get_weapons(w,1,&weapon,1,&count) && weapon.warmup==2);
    CHECK(RW_OK==rw_world_step(w,1) && rw_world_projectile_count(w)==1);
    rw_projectile_state shot;
    CHECK(RW_OK==rw_world_projectile_at(w,0,&shot));
    CHECK(shot.source_id==1 && shot.target_id==2 && shot.turret_index==0 && shot.age==1 && shot.lifetime==59);
    rw_vec2 ground={1,2};
    CHECK(RW_NOT_FOUND==rw_world_projectile_ground_at(w,0,&ground) && ground.x==1 && ground.y==2);
    CHECK(shot.x>19.9f && shot.x<=20 && shot.damage==40);
    CHECK(RW_OK==rw_world_get_turret_runtime(w,1,&runtime,1,&count) && runtime.reload_timer==9);
    CHECK(RW_OK==rw_world_get_weapons(w,1,&weapon,1,&count));
    CHECK(weapon.warmup==0 && (weapon.flags&RW_WEAPON_ALTERNATE));
    CHECK(RW_OK==rw_world_step(w,3) && rw_world_projectile_count(w)==0);
    CHECK(RW_NOT_FOUND==rw_world_projectile_at(w,0,&shot) && shot.damage==40);
    CHECK(RW_OK==rw_world_get_health(w,2,&health) && health.health==25 && health.last_attacker_id==1);
    rw_combat_stats stats;
    CHECK(RW_OK==rw_world_get_combat_stats(w,1,&stats) && stats.damage_dealt==40 && stats.kills==0);
    CHECK(RW_OK==rw_world_step(w,6) && !rw_world_projectile_count(w));
    CHECK(RW_OK==rw_world_step(w,2) && !rw_world_projectile_count(w));
    CHECK(RW_OK==rw_world_step(w,4) && !rw_world_projectile_count(w));
    rw_object_state wreck;
    CHECK(RW_OK==rw_world_get_object(w,2,&wreck) && wreck.health.dead && wreck.health.health==0);
    CHECK(RW_OK==rw_world_get_combat_stats(w,1,&stats) && stats.damage_dealt==80 && stats.kills==1);
    CHECK(stats.random_counter==7 && rw_world_count(w)==1);
    weapon.projectile_lifetime=-1;
    CHECK(RW_INVALID==rw_world_set_weapons(w,1,&weapon,1));
    CHECK(RW_OK==rw_world_set_weapons(w,1,NULL,0));
    CHECK(RW_OK==rw_world_set_turret_runtime(w,1,NULL,0));
    rw_world_destroy(w);
    return 0;
}

static int projectile_references(void) {
    rw_world *w=NULL;
    rw_world_config config={2,64,64,20,20,0,0};
    CHECK(RW_OK==rw_world_create(&config,&w));
    rw_unit_state shooter=world_unit(1),victim=world_unit(2);
    shooter.flags|=RW_UNIT_AUTO_TARGET;
    victim.motion.x=30;
    victim.team=1;
    CHECK(RW_OK==rw_world_add(w,&shooter));
    CHECK(RW_OK==rw_world_add(w,&victim));
    rw_target_profile profile={.flags=RW_TARGET_ATTACK_ENABLED,.attack_range=100};
    CHECK(RW_OK==rw_world_set_target_profile(w,1,&profile));
    CHECK(RW_OK==rw_world_set_targets(w,1,&(rw_target_state){2,1,1},(uint32_t[]){2}));
    rw_turret_state turret={.motion={.turn_speed=5}};
    rw_turret_runtime runtime={.linked_turret=-1,.aim_tolerance=5,.reload_delay=20};
    rw_weapon_state weapon={.projectile_speed=10,.projectile_lifetime=4,.damage=50,.flags=RW_WEAPON_ENABLED};
    CHECK(RW_OK==rw_world_set_turrets(w,1,&turret,1));
    CHECK(RW_OK==rw_world_set_turret_runtime(w,1,&runtime,1));
    CHECK(RW_OK==rw_world_set_weapons(w,1,&weapon,1));
    CHECK(RW_OK==rw_world_step(w,1) && rw_world_projectile_count(w)==1);
    rw_projectile_state before,after;
    CHECK(RW_OK==rw_world_projectile_at(w,0,&before));
    CHECK(RW_NOT_FOUND==rw_world_step(w,3));
    CHECK(RW_OK==rw_world_projectile_at(w,0,&after) && !memcmp(&before,&after,sizeof(before)));
    rw_health_state health={.health=60,.max_health=60,.build_progress=1};
    CHECK(RW_OK==rw_world_set_health(w,2,&health));
    CHECK(RW_OK==rw_world_enable_lifecycle(w,2,0,1));
    /* 强制回收已退出活列表的发射者，弹体单独保留其身份直到命中。 */
    CHECK(RW_OK==rw_world_remove(w,1));
    rw_unit_state other=world_unit(3);
    CHECK(RW_OK==rw_world_add(w,&other));
    rw_object_state source;
    CHECK(RW_OK==rw_world_get_object(w,1,&source) && source.lifecycle.removed);
    CHECK(RW_OK==rw_world_step(w,3) && rw_world_projectile_count(w)==0);
    CHECK(RW_OK==rw_world_get_health(w,2,&health) && health.health==10 && health.last_attacker_id==1);
    rw_combat_stats stats;
    CHECK(RW_OK==rw_world_get_combat_stats(w,1,&stats) && stats.damage_dealt==50);
    rw_world_destroy(w);
    return 0;
}

static int fabricator_chain(void) {
    rw_world *w=NULL;
    rw_world_config config={5,64,64,20,20,100,0};
    CHECK(RW_OK==rw_world_create(&config,&w));
    rw_unit_footprint fp={.kind=RW_FOOTPRINT_BUILDING,.anchor_x=10,.anchor_y=10,
        .movement={-1,-1,1,1},.placement={-1,-1,1,1}};
    for (uint32_t id=1;id<=5;++id) {
        rw_unit_state u=world_unit(id);
        u.motion.x=150.0f+60.0f*(float)id;
        u.motion.y=130;
        u.motion.heading=-90;
        u.team=(int32_t)(id%2);
        rw_health_state h={.health=100,.max_health=500,.build_progress=id==5 ? .5f : 1.0f};
        CHECK(RW_OK==rw_world_add(w,&u));
        CHECK(RW_OK==rw_world_set_health(w,id,&h));
        if (id==4) {
            CHECK(RW_OK==rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK,1));
            continue;
        }
        rw_income_state income={RW_INCOME_FABRICATOR_115,id==5 ? 1u : id,0};
        CHECK(RW_OK==rw_world_set_footprint(w,id,&fp));
        if (id!=2) CHECK(RW_OK==rw_world_set_income(w,id,&income));
        CHECK(RW_OK==rw_world_enable_lifecycle(w,id,RW_DEATH_BUILDING|RW_DEATH_KEEP_WRECK,1));
        if (id==2) CHECK(RW_OK==rw_world_set_income(w,id,&income));
    }
    CHECK(RW_OK==rw_world_kill(w,5) && !rw_world_projectile_count(w));
    rw_damage_result damage;
    CHECK(RW_OK==rw_world_damage(w,1,500,NULL,4,&damage) && damage.death_requested);
    CHECK(rw_world_projectile_count(w)==1);
    rw_projectile_state shot;
    rw_projectile_area area;
    rw_vec2 ground;
    CHECK(RW_OK==rw_world_projectile_at(w,0,&shot) && shot.source_id==1 && !shot.target_id);
    CHECK(shot.x==211 && shot.age==0 && shot.heading==0 && shot.lifetime==99);
    CHECK(RW_OK==rw_world_projectile_ground_at(w,0,&ground) && ground.x==210 && ground.y==130);
    CHECK(RW_OK==rw_world_projectile_area_at(w,0,&area,NULL,0) && area.definition.damage==350 && !area.exploded);
    CHECK(RW_OK==rw_world_remove_wreck(w,1));
    CHECK(RW_OK==rw_world_step(w,36));
    /* 第一轮引爆 1，新增轮引爆 2。第三级弹在新增轮内产生，下一帧才开始计时。 */
    CHECK(rw_world_projectile_count(w)==1 && rw_world_count(w)==1);
    CHECK(RW_OK==rw_world_projectile_at(w,0,&shot) && shot.source_id==3 && shot.age==0 && shot.heading==-90);
    CHECK(RW_OK==rw_world_projectile_area_at(w,0,&area,NULL,0) && area.definition.damage==850 && area.remaining==35);
    CHECK(RW_OK==rw_world_projectile_ground_at(w,0,&ground) && ground.x==330 && ground.y==130);
    rw_health_state health;
    CHECK(RW_OK==rw_world_get_health(w,4,&health) && health.health==100);
    CHECK(RW_OK==rw_world_step(w,24));
    uint32_t hit=0;
    CHECK(RW_OK==rw_world_projectile_area_at(w,0,&area,&hit,1));
    CHECK(area.exploded && area.x==330 && area.y==130 && area.hit_count==1 && hit==4);
    rw_object_state victim;
    CHECK(RW_OK==rw_world_get_object(w,4,&victim) && victim.health.dead && victim.health.last_attacker_id==3);
    for (uint32_t id=1;id<=3;++id) {
        rw_combat_stats stats;
        CHECK(RW_OK==rw_world_get_combat_stats(w,id,&stats));
        CHECK(stats.kills==1 && stats.random_counter==(int32_t)id+2);
    }
    CHECK(RW_OK==rw_world_step(w,11) && !rw_world_projectile_count(w));
    CHECK(RW_NOT_FOUND==rw_world_projectile_ground_at(w,0,&ground) && ground.x==330);
    rw_world_destroy(w);
    return 0;
}

static int area_damage(void) {
    CHECK(sizeof(rw_weapon_area)==rw_weapon_area_size() && sizeof(rw_projectile_area)==rw_projectile_area_size());
    rw_world *w=NULL;
    rw_world_config config={8,64,64,20,20,0,0};
    CHECK(RW_OK==rw_world_create(&config,&w));
    float positions[]={0,100,108,109,140,180,106,107};
    rw_health_state health={.max_health=100,.build_progress=1};
    for (uint32_t id=1;id<=8;++id) {
        rw_unit_state unit=world_unit(id);
        unit.motion.x=positions[id-1];
        unit.team=id==1 ? 0 : id==8 ? 2 : 1;
        if (id==1) unit.flags|=RW_UNIT_AUTO_TARGET;
        if (id==7) unit.flags|=RW_UNIT_AIRBORNE;
        CHECK(RW_OK==rw_world_add(w,&unit));
        health.health=id==3 ? 30.0f : 100.0f;
        CHECK(RW_OK==rw_world_set_health(w,id,&health));
        if (id!=5) CHECK(RW_OK==rw_world_enable_lifecycle(w,id,0,1));
    }
    rw_target_profile profile={.flags=RW_TARGET_ATTACK_ENABLED|RW_TARGET_TEAM_MASK,.hostile_teams=2,.attack_range=200};
    CHECK(RW_OK==rw_world_set_target_profile(w,1,&profile));
    CHECK(RW_OK==rw_world_set_targets(w,1,&(rw_target_state){2,1,1},(uint32_t[]){2}));
    rw_turret_state turret={.motion={.turn_speed=5}};
    rw_turret_runtime runtime={.linked_turret=-1,.aim_tolerance=5,.reload_delay=4};
    rw_weapon_state weapon={.projectile_speed=1,.projectile_lifetime=1,.damage=10,.flags=RW_WEAPON_ENABLED};
    rw_weapon_area area={40,80,0,4,RW_AREA_INSTANT};
    CHECK(RW_INVALID==rw_world_set_weapon_area(w,1,&area,1));
    CHECK(RW_OK==rw_world_set_turrets(w,1,&turret,1));
    CHECK(RW_OK==rw_world_set_turret_runtime(w,1,&runtime,1));
    CHECK(RW_OK==rw_world_set_weapons(w,1,&weapon,1));
    CHECK(RW_OK==rw_world_set_weapon_area(w,1,&area,1));
    rw_weapon_area bad=area;
    bad.radius=NAN;
    CHECK(RW_INVALID==rw_world_set_weapon_area(w,1,&bad,1));
    bad=area;
    bad.flags=RW_AREA_AIR_AND_GROUND|RW_AREA_GROUND_ONLY;
    CHECK(RW_INVALID==rw_world_set_weapon_area(w,1,&bad,1));
    bad.flags=RW_AREA_FRIENDLY_FIRE|RW_AREA_NON_HOSTILE_ONLY;
    CHECK(RW_INVALID==rw_world_set_weapon_area(w,1,&bad,1));
    uint32_t count=0,ids[8]={99};
    CHECK(RW_CAPACITY==rw_world_get_weapon_area(w,1,NULL,0,&count) && count==1);
    CHECK(RW_OK==rw_world_get_weapon_area(w,1,&bad,1,&count) && !memcmp(&bad,&area,sizeof(area)));
    rw_event_listener kill={RW_EVENT_KILLED_UNIT,RW_EVENT_ADD_ENERGY,1,RW_MESSAGE_EVENT_SOURCE,1};
    rw_event_listener message={RW_EVENT_NEW_MESSAGE,RW_EVENT_ADD_ENERGY,1,RW_MESSAGE_NONE,5};
    CHECK(RW_OK==rw_world_set_events(w,1,&(rw_event_state){1,0,1},&kill));
    CHECK(RW_OK==rw_world_set_events(w,3,&(rw_event_state){3,0,1},&message));
    CHECK(RW_OK==rw_world_step(w,1) && rw_world_projectile_count(w)==1);
    rw_projectile_area state,before;
    CHECK(RW_CAPACITY==rw_world_projectile_area_at(w,0,&state,ids,1) && state.hit_count==3 && ids[0]==99);
    CHECK(RW_INVALID==rw_world_projectile_area_at(w,0,&state,&state.hit_count,1));
    CHECK(RW_OK==rw_world_projectile_area_at(w,0,&state,ids,8));
    CHECK(state.exploded && state.x==100 && state.remaining==3 && ids[0]==2 && ids[1]==3 && ids[2]==4);
    CHECK(RW_OK==rw_world_get_health(w,2,&health) && health.health==50);
    rw_object_state removed;
    CHECK(RW_OK==rw_world_get_object(w,3,&removed) && removed.health.dead && removed.lifecycle.removed);
    rw_event_state events;
    CHECK(RW_OK==rw_world_get_events(w,3,&events,&message,1) && events.energy==5);
    rw_unit_state newcomer=world_unit(9);
    CHECK(RW_OK==rw_world_add(w,&newcomer));
    CHECK(RW_OK==rw_world_get_object(w,3,&removed) && removed.health.dead);
    CHECK(RW_OK==rw_world_get_health(w,4,&health) && health.health==60.5f);
    CHECK(RW_OK==rw_world_set_weapons(w,1,NULL,0));
    CHECK(RW_OK==rw_world_get_weapon_area(w,1,NULL,0,&count) && !count);
    /* 目标移走后爆心固定。波前遇到未启用生命周期的对象时，整帧连同去重列表回滚。 */
    rw_unit_state moved=world_unit(2);
    moved.team=1;
    moved.motion.x=160;
    CHECK(RW_OK==rw_world_set(w,&moved));
    before=state;
    CHECK(RW_NOT_FOUND==rw_world_step(w,1));
    CHECK(RW_OK==rw_world_projectile_area_at(w,0,&state,ids,8) && !memcmp(&state,&before,sizeof(state)));
    CHECK(RW_OK==rw_world_enable_lifecycle(w,5,0,1));
    CHECK(RW_OK==rw_world_step(w,1));
    CHECK(RW_OK==rw_world_projectile_area_at(w,0,&state,ids,8));
    CHECK(state.x==100 && state.remaining==2 && state.hit_count==4 && ids[3]==5);
    CHECK(RW_OK==rw_world_get_health(w,5,&health) && health.health==76);
    CHECK(RW_OK==rw_world_step(w,2) && !rw_world_projectile_count(w));
    CHECK(RW_NOT_FOUND==rw_world_projectile_area_at(w,0,&state,NULL,0));
    CHECK(RW_OK==rw_world_get_health(w,2,&health) && health.health==50);
    CHECK(RW_OK==rw_world_get_health(w,6,&health) && health.health==96);
    CHECK(RW_OK==rw_world_get_health(w,7,&health) && health.health==100);
    CHECK(RW_OK==rw_world_get_health(w,8,&health) && health.health==100);
    rw_combat_stats stats;
    CHECK(RW_OK==rw_world_get_combat_stats(w,1,&stats) && stats.damage_dealt==157.5f && stats.kills==1);
    rw_world_destroy(w);
    return 0;
}

static int missile_flight(void) {
    CHECK(sizeof(rw_projectile_flight)==rw_projectile_flight_size());
    CHECK(sizeof(rw_weapon_ammo)==rw_weapon_ammo_size());
    rw_world *w=NULL;
    rw_world_config config={4,64,64,20,20,0,0};
    CHECK(RW_OK==rw_world_create(&config,&w));
    for (uint32_t id=1;id<=4;++id) {
        rw_unit_state unit=world_unit(id);
        unit.team=id==1 ? 0 : 1;
        unit.motion.x=id==1 ? 100.0f : id==2 ? 180.0f : 170.0f;
        if (id==1) unit.flags|=RW_UNIT_AUTO_TARGET;
        if (id==2) unit.flags|=RW_UNIT_AIRBORNE;
        CHECK(RW_OK==rw_world_add(w,&unit));
        rw_health_state health={.health=100,.max_health=100,.build_progress=1};
        CHECK(RW_OK==rw_world_set_health(w,id,&health));
        CHECK(RW_OK==rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK,1));
        rw_target_profile profile={.target_classes=id==2 ? 2u:1u};
        if (id==1) {
            profile.flags=RW_TARGET_ATTACK_ENABLED;
            profile.attack_range=160;
            profile.attack_classes=3;
        }
        CHECK(RW_OK==rw_world_set_target_profile(w,id,&profile));
    }
    CHECK(RW_OK==rw_world_set_height(w,2,16));
    CHECK(RW_OK==rw_world_set_targets(w,1,&(rw_target_state){2,1,1},(uint32_t[]){2}));
    rw_turret_state turret={.motion={.turn_speed=5}};
    rw_turret_runtime runtime={.linked_turret=-1,.aim_tolerance=5,.reload_delay=70,.aim_x=1};
    rw_weapon_state weapon={.barrel_length=21,.projectile_speed=4,.projectile_lifetime=60,.damage=30,.flags=RW_WEAPON_ENABLED};
    rw_weapon_ammo missile={.target_classes=2,.flags=RW_AMMO_ENABLED|RW_AMMO_FROM_CENTER|RW_AMMO_NO_AIM_OFFSET,
        .speed=.5f,.lifetime=190,.damage=50,.flight={5,.1f,10,15,2,120,15,RW_FLIGHT_BALLISTIC|RW_FLIGHT_RETARGET}};
    CHECK(RW_INVALID==rw_world_set_ammo(w,1,&missile,1));
    CHECK(RW_OK==rw_world_set_turrets(w,1,&turret,1));
    CHECK(RW_OK==rw_world_set_turret_runtime(w,1,&runtime,1));
    CHECK(RW_OK==rw_world_set_weapons(w,1,&weapon,1));
    CHECK(RW_OK==rw_world_set_ammo(w,1,&missile,1));
    missile.flight.flags|=RW_FLIGHT_AT_PEAK;
    CHECK(RW_INVALID==rw_world_set_ammo(w,1,&missile,1));
    uint32_t count=0;
    CHECK(RW_CAPACITY==rw_world_get_ammo(w,1,NULL,0,&count) && count==1);
    CHECK(RW_OK==rw_world_get_ammo(w,1,&missile,1,&count) && !(missile.flight.flags&RW_FLIGHT_AT_PEAK));
    CHECK(RW_OK==rw_world_step(w,5));
    rw_projectile_state shot;
    rw_projectile_flight flight;
    CHECK(RW_OK==rw_world_projectile_at(w,0,&shot));
    CHECK(shot.x==100 && shot.aim_x==0 && shot.height==10 && shot.speed==.5f && shot.lifetime==185);
    CHECK(RW_OK==rw_world_step(w,1));
    CHECK(RW_OK==rw_world_projectile_at(w,0,&shot));
    CHECK(shot.height==12 && shot.x==100 && shot.speed==.5f);
    CHECK(RW_OK==rw_world_set_weapons(w,1,NULL,0));
    CHECK(RW_OK==rw_world_get_ammo(w,1,NULL,0,&count) && count==0);
    CHECK(RW_OK==rw_world_kill(w,2));
    CHECK(RW_OK==rw_world_step(w,2));
    CHECK(RW_OK==rw_world_projectile_at(w,0,&shot) && shot.target_id==4 && shot.x>100 && shot.height==15);
    CHECK(shot.speed==.7f && shot.damage==50);
    CHECK(RW_OK==rw_world_projectile_flight_at(w,0,&flight) && (flight.flags&RW_FLIGHT_AT_PEAK));
    CHECK(RW_OK==rw_world_step(w,100));
    CHECK(RW_OK==rw_world_projectile_at(w,0,&shot) && shot.height==0 && shot.speed==5);
    CHECK(RW_OK==rw_world_step(w,1) && rw_world_projectile_count(w)==0);
    CHECK(RW_NOT_FOUND==rw_world_projectile_flight_at(w,0,&flight) && (flight.flags&RW_FLIGHT_AT_PEAK));
    rw_health_state health;
    CHECK(RW_OK==rw_world_get_health(w,4,&health) && health.health==50);
    rw_world_destroy(w);
    return 0;
}

static int death_fall(void) {
    CHECK(24 == rw_death_fall_state_size());
    for (unsigned liquid=0; liquid<2; ++liquid) for (unsigned keep=0; keep<2; ++keep) {
        rw_world *w=NULL;
        rw_world_config cfg={2,2,2,100,100,100,0};
        CHECK(RW_OK == rw_world_create(&cfg,&w));
        rw_map_tile tiles[4]={0};
        for (unsigned i=0; i<4; ++i) tiles[i].ground.flags=RW_TILE_PRESENT|(liquid ? RW_TILE_WATER:0);
        CHECK(RW_OK == rw_world_set_map_tiles(w,tiles,4));
        for (uint32_t id=1; id<=2; ++id) {
            rw_unit_state u=world_unit(id);
            u.motion.x=100; u.motion.y=100;
            u.motion.throttle=0; u.motion.vx=0; u.motion.vy=0;
            u.flags &= ~(uint32_t)RW_UNIT_COLLIDABLE;
            rw_health_state h={.health=100,.max_health=100,.build_progress=1};
            CHECK(RW_OK == rw_world_add(w,&u));
            CHECK(RW_OK == rw_world_set_health(w,id,&h));
            CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK|RW_DEATH_CLEAR_CARGO|
                RW_DEATH_KILL_CARGO|RW_DEATH_DEFER_CARGO,1));
        }
        rw_death_fall_state fall={.acceleration=.06f,.keep_wreck=keep}, observed;
        CHECK(RW_NOT_FOUND == rw_world_get_death_fall(w,1,&observed));
        CHECK(RW_OK == rw_world_set_death_fall(w,1,&fall));
        CHECK(RW_OK == rw_world_set_height(w,1,.01f));
        CHECK(RW_OK == rw_world_set_cargo(w,1,(uint32_t[]){2},1));
        CHECK(RW_OK == rw_world_set_transport_parent(w,2,1));
        CHECK(RW_OK == rw_world_kill(w,1));
        CHECK(RW_OK == rw_world_step(w,1));
        float height;
        CHECK(RW_OK == rw_world_get_height(w,1,&height) && height<0);
        CHECK(RW_OK == rw_world_get_death_fall(w,1,&observed) && !observed.landed);
        uint32_t count, parent;
        CHECK(RW_CAPACITY == rw_world_get_cargo(w,1,&count,NULL,0) && count==1);
        /* 零步长仍执行落地分支，但不会把沉没合并到同一帧。 */
        CHECK(RW_OK == rw_world_step(w,0));
        CHECK(RW_OK == rw_world_get_death_fall(w,1,&observed) && observed.landed && !observed.finished);
        CHECK(0 == rw_float_bits(observed.velocity));
        CHECK(RW_OK == rw_world_get_cargo(w,1,&count,NULL,0) && !count);
        CHECK(RW_OK == rw_world_get_transport_parent(w,2,&parent) && !parent);
        rw_object_state object;
        CHECK(RW_OK == rw_world_get_object(w,2,&object) && object.health.health==-1 && object.health.dead);
        CHECK(116 == object.lifecycle.death_ms);
        CHECK(RW_OK == rw_world_get_object(w,1,&object) && object.lifecycle.present==keep);
        CHECK(object.lifecycle.death_ms==(keep ? 100:116));
        if (keep) {
            CHECK(RW_OK == rw_world_step(w,1));
            CHECK(RW_OK == rw_world_get_height(w,1,&height));
            CHECK(RW_OK == rw_world_get_death_fall(w,1,&observed));
            CHECK(liquid ? height<0 && !observed.finished:height==0 && observed.finished);
            if (liquid) {
                CHECK(RW_OK == rw_world_set_height(w,1,-9.99f));
                observed.velocity=1;
                CHECK(RW_OK == rw_world_set_death_fall(w,1,&observed));
                CHECK(RW_OK == rw_world_step(w,1));
                CHECK(RW_OK == rw_world_get_height(w,1,&height) && height < -10);
                CHECK(RW_OK == rw_world_get_death_fall(w,1,&observed) && !observed.finished);
                CHECK(RW_OK == rw_world_step(w,1));
                float after;
                CHECK(RW_OK == rw_world_get_height(w,1,&after) && rw_float_bits(height)==rw_float_bits(after));
                CHECK(RW_OK == rw_world_get_death_fall(w,1,&observed) && observed.finished);
            }
        }
        rw_world_destroy(w);
    }
    return 0;
}

static int death_fall_errors(void) {
    rw_world *w=NULL;
    rw_world_config cfg={3,2,2,100,100,100,0};
    CHECK(RW_OK == rw_world_create(&cfg,&w));
    for (uint32_t id=1; id<=3; ++id) {
        rw_unit_state u=world_unit(id);
        u.motion.x=u.motion.y=100;
        u.motion.throttle=u.motion.vx=u.motion.vy=0;
        u.flags &= ~(uint32_t)RW_UNIT_COLLIDABLE;
        CHECK(RW_OK == rw_world_add(w,&u));
        if (id==3) continue;
        rw_health_state health={.health=100,.max_health=100,.build_progress=1};
        CHECK(RW_OK == rw_world_set_health(w,id,&health));
        CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK|RW_DEATH_CLEAR_CARGO|
            RW_DEATH_KILL_CARGO|RW_DEATH_DEFER_CARGO,1));
        rw_death_fall_state fall={.acceleration=.06f,.keep_wreck=0,.landed=id==2};
        CHECK(RW_OK == rw_world_set_death_fall(w,id,&fall));
        CHECK(RW_OK == rw_world_kill(w,id));
    }
    rw_death_fall_state before,after;
    CHECK(RW_OK == rw_world_get_death_fall(w,1,&before));
    for (unsigned field=0; field<6; ++field) {
        after=before;
        if (field==0) after.velocity=NAN;
        if (field==1) after.acceleration=INFINITY;
        if (field==2) after.movement_lock=1000001;
        if (field==3) after.keep_wreck=2;
        if (field==4) after.landed=2;
        if (field==5) after.finished=2;
        CHECK(RW_INVALID == rw_world_set_death_fall(w,1,&after));
        CHECK(RW_OK == rw_world_get_death_fall(w,1,&after) && !memcmp(&before,&after,sizeof(before)));
    }
    /* 清舱到第二项才失败：先前货物和 landed 也必须恢复。 */
    CHECK(RW_OK == rw_world_set_cargo(w,1,(uint32_t[]){2,3},2));
    rw_object_state old[3],actual;
    for (unsigned i=0;i<3;++i) CHECK(RW_OK == rw_world_get_object(w,i+1,&old[i]));
    CHECK(RW_NOT_FOUND == rw_world_step(w,1));
    for (unsigned i=0;i<3;++i) {
        CHECK(RW_OK == rw_world_get_object(w,i+1,&actual));
        CHECK(!memcmp(&old[i],&actual,sizeof(actual)));
    }
    CHECK(RW_OK == rw_world_get_death_fall(w,1,&after) && !memcmp(&before,&after,sizeof(before)));
    CHECK(RW_OK == rw_world_set_cargo(w,1,NULL,0));
    rw_tile_cost cells[4]={{0}};
    CHECK(RW_OK == rw_world_set_cost_layer(w,RW_MOVE_LAND,cells,4));
    /* 首个残骸已移除后，后序残骸缺地面元数据仍要回滚整帧。 */
    CHECK(RW_NOT_FOUND == rw_world_step(w,1));
    CHECK(RW_OK == rw_world_get_object(w,1,&actual) && actual.lifecycle.present);
    CHECK(RW_OK == rw_world_get_death_fall(w,1,&after) && !memcmp(&before,&after,sizeof(before)));
    int32_t ms,tick;
    CHECK(RW_OK == rw_world_clock(w,&ms,&tick) && ms==100 && tick==0);
    rw_map_tile tiles[4]={0};
    CHECK(RW_OK == rw_world_set_map_tiles(w,tiles,4));
    CHECK(RW_OK == rw_world_step(w,1));
    CHECK(RW_OK == rw_world_get_object(w,1,&actual) && !actual.lifecycle.present);
    CHECK(RW_OK == rw_world_get_death_fall(w,2,&after) && after.finished);
    rw_world_destroy(w);
    return 0;
}

static int death_fall_auto_remove(void) {
    rw_world *w=NULL;
    rw_world_config cfg={1,2,2,100,100,100,0};
    CHECK(RW_OK == rw_world_create(&cfg,&w));
    rw_unit_state unit=world_unit(1);
    CHECK(RW_OK == rw_world_add(w,&unit));
    rw_health_state health={.health=0,.max_health=100,.build_progress=1};
    CHECK(RW_OK == rw_world_set_health(w,1,&health));
    CHECK(RW_OK == rw_world_enable_lifecycle(w,1,0,1));
    rw_death_fall_state fall={.acceleration=.06f,.keep_wreck=0};
    CHECK(RW_OK == rw_world_set_death_fall(w,1,&fall));
    CHECK(RW_OK == rw_world_step(w,1));
    rw_object_state object;
    CHECK(RW_OK == rw_world_get_object(w,1,&object) && !object.lifecycle.present && object.lifecycle.removed);
    CHECK(RW_OK == rw_world_get_death_fall(w,1,&fall) && !fall.landed && !fall.finished);
    rw_world_destroy(w);
    return 0;
}

int main(void) {
    CHECK(sizeof(rw_health_state)==44 && sizeof(rw_damage_factors)==12 && sizeof(rw_damage_result)==8);
    CHECK(44 == rw_health_state_size() && 12 == rw_damage_factors_size() && 8 == rw_damage_result_size());
    CHECK(sizeof(rw_lifecycle_state)==24 && sizeof(rw_object_state)==416);
    CHECK(24 == rw_lifecycle_state_size() && 416 == rw_object_state_size());
    CHECK(!damage() && !repair() && !turret_turn() && !world_health() && !lifecycle() && !target_references() && !building_lifecycle());
    CHECK(!attachment_lifecycle() && !management_removal() && !object_removal() && !deep_attachments() && !events());
    CHECK(!attachment_transforms() && !attachment_transform_boundaries() && !attachment_build());
    CHECK(!attachment_targets() && !target_timer_step() && !target_validity_step() && !target_profile_step() && !turret_tick() &&
          !weapon_tick() && !projectile_references() && !missile_flight() && !area_damage() && !fabricator_chain() &&
          !attachment_transport());
    CHECK(!cargo_transfer() && !cargo_load() && !cargo_team() && !cargo_unload() && !cargo_unload_timing());
    CHECK(!attachment_cargo() && !cargo_lifecycle() && !dynamic_cargo_condition());
    CHECK(!health_death_policy() && !death_fall() && !death_fall_errors() && !death_fall_auto_remove());
    rw_health_state s={.health=100,.max_health=100,.build_progress=1},before=s;
    rw_damage_result r={.remaining=99,.death_requested=7},old=r;
    rw_damage_factors factors={1,1,NAN};
    CHECK(RW_INVALID == rw_health_damage(&s,1,&factors,0,0,&r));
    CHECK(!memcmp(&before,&s,sizeof(s)) && !memcmp(&old,&r,sizeof(r)));
    CHECK(RW_INVALID == rw_health_damage(&s,INFINITY,NULL,0,0,&r));
    CHECK(RW_INVALID == rw_health_damage(&s,1,NULL,0,0,(rw_damage_result *)&s));
    CHECK(RW_INVALID == rw_health_repair(&s,-1,NULL));
    CHECK(RW_INVALID == rw_health_repair(&s,1000001,NULL));
    CHECK(RW_INVALID == rw_health_repair(&s,1,(const rw_damage_factors *)&s));
    CHECK(!memcmp(&before,&s,sizeof(s)));
    factors=(rw_damage_factors){-1000000,1,1};
    s.shield=1; before=s;
    CHECK(RW_INVALID == rw_health_damage(&s,1000000,&factors,0,0,&r));
    CHECK(!memcmp(&before,&s,sizeof(s)) && !memcmp(&old,&r,sizeof(r)));
    CHECK(RW_INVALID == rw_health_damage(NULL,1,NULL,0,0,&r));
    CHECK(RW_INVALID == rw_health_damage(&s,1,NULL,0,0,NULL));
    CHECK(RW_INVALID == rw_health_repair(NULL,1,NULL));
    CHECK(0 == fesetround(FE_DOWNWARD));
    CHECK(RW_FLOAT_ENV == rw_health_damage(&s,1,NULL,0,0,&r));
    CHECK(RW_FLOAT_ENV == rw_health_repair(&s,1,NULL));
    CHECK(0 == fesetround(FE_TONEAREST));
    CHECK(!memcmp(&before,&s,sizeof(s)) && !memcmp(&old,&r,sizeof(r)));
    puts("C combat contract checks passed");
    return 0;
}
