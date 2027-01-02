#include "rw_lifecycle.h"
#include <fenv.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "failed line %d: %s\n", __LINE__, #condition); exit(1); \
} } while (0)

static rw_unit_state unit(uint32_t id, float x) {
    return (rw_unit_state){.motion={.x=x, .y_scale=1, .speed=1, .moved=1},
        .radius=10, .mass=3000, .id=id,
        .flags=RW_UNIT_MOBILE | RW_UNIT_ORDERABLE | RW_UNIT_CAN_MOVE | RW_UNIT_COLLIDABLE | RW_UNIT_ACTIVE};
}

static uint64_t world_hash(const rw_world *world) {
    uint32_t low=0,high=0;
    CHECK(RW_OK == rw_world_state_hash(world,&low,&high));
    return ((uint64_t)high << 32) | low;
}

static void economy_contract(void) {
    CHECK(sizeof(rw_team_economy)==rw_team_economy_size() && sizeof(rw_income_state)==rw_income_state_size());
    rw_world *world=NULL;
    rw_world_config cfg={2,64,64,20,20,0,0};
    CHECK(RW_OK==rw_world_create(&cfg,&world));
    rw_team_economy team={100.125,27.5,999,0};
    CHECK(RW_NOT_FOUND==rw_world_get_team_economy(world,0,&team) && team.credits==100.125);
    CHECK(RW_INVALID==rw_world_set_team_economy(world,100,&team));
    CHECK(RW_INVALID==rw_world_set_team_economy(world,-3,&team));
    uint64_t before=world_hash(world);
    CHECK(RW_OK==rw_world_set_team_economy(world,0,&team) && before!=world_hash(world));
    float multiplier=0;
    CHECK(RW_OK==rw_world_get_income_multiplier(world,&multiplier) && multiplier==1);
    CHECK(RW_OK==rw_world_set_income_multiplier(world,1.5f));
    rw_unit_state first=unit(1,100),second=unit(2,180);
    first.flags=second.flags=RW_UNIT_ACTIVE|RW_UNIT_ORDERABLE;
    second.team=1;
    CHECK(RW_OK==rw_world_add(world,&first) && RW_OK==rw_world_add(world,&second));
    rw_income_state mine={RW_INCOME_EXTRACTOR,2,0};
    rw_income_state factory={RW_INCOME_FABRICATOR,3,0};
    CHECK(RW_OK==rw_world_set_income(world,1,&mine));
    CHECK(RW_OK==rw_world_set_income(world,2,&factory));
    CHECK(RW_OK==rw_world_step(world,9.9f));
    CHECK(RW_OK==rw_world_get_team_economy(world,0,&team));
    CHECK(team.credits==100.125 && team.pending_ticks==1000 && team.pending_credits==27.5);
    before=world_hash(world);
    /* 第二座建筑结算时缺少账户，第一笔和两座建筑的计时均须回滚。 */
    CHECK(RW_NOT_FOUND==rw_world_step(world,.1f) && before==world_hash(world));
    CHECK(RW_OK==rw_world_set_team_economy(world,1,&(rw_team_economy){0,0,INT32_MAX,3}));
    CHECK(RW_OK==rw_world_step(world,.1f));
    CHECK(RW_OK==rw_world_get_income(world,1,&mine) && mine.timer==0);
    CHECK(RW_OK==rw_world_get_team_economy(world,0,&team));
    CHECK(team.credits==104.625 && team.pending_ticks==1001 && team.pending_credits==0);
    CHECK(RW_OK==rw_world_get_team_economy(world,1,&team));
    CHECK(team.credits==(double)(3.5f*3.7f*1.5f) && team.pending_ticks==INT32_MIN);
    CHECK(RW_OK==rw_world_step(world,35));
    CHECK(RW_OK==rw_world_get_income(world,2,&factory) && factory.timer==25);
    CHECK(RW_OK==rw_world_step(world,0));
    CHECK(RW_OK==rw_world_get_income(world,2,&factory) && factory.timer==15);
    second.flags|=RW_UNIT_TRANSPORTED;
    CHECK(RW_OK==rw_world_set(world,&second) && RW_OK==rw_world_step(world,10));
    CHECK(RW_OK==rw_world_get_income(world,2,&factory) && factory.timer==15);
    second.flags=RW_UNIT_ORDERABLE|RW_UNIT_ACTIVE;
    second.team=0;
    CHECK(RW_OK==rw_world_set(world,&second));
    CHECK(RW_OK==rw_world_set_income(world,1,&(rw_income_state){0}));
    CHECK(RW_OK==rw_world_get_team_economy(world,0,&team));
    double credits=team.credits;
    CHECK(RW_OK==rw_world_step(world,0));
    CHECK(RW_OK==rw_world_get_team_economy(world,0,&team) && team.credits==credits+5.25);
    CHECK(RW_OK==rw_world_set_team_economy(world,-1,&(rw_team_economy){-.25,10,0,0}));
    uint32_t paid=9;
    CHECK(RW_OK==rw_world_try_spend_credits(world,-1,0,&paid) && paid==1);
    CHECK(RW_OK==rw_world_try_spend_credits(world,-1,1,&paid) && paid==0);
    CHECK(RW_OK==rw_world_add_credits(world,-1,1.5f));
    CHECK(RW_OK==rw_world_try_spend_credits(world,-1,1.25,&paid) && paid==1);
    CHECK(RW_OK==rw_world_get_team_economy(world,-1,&team) && team.credits==0);
    CHECK(RW_OK==rw_world_add_credits(world,-1,1e9f));
    CHECK(RW_OK==rw_world_get_team_economy(world,-1,&team) && team.credits==999999999.0);
    before=world_hash(world);
    CHECK(RW_INVALID==rw_world_try_spend_credits(world,0,NAN,&paid) && paid==1);
    CHECK(RW_INVALID==rw_world_add_credits(world,0,INFINITY));
    CHECK(RW_INVALID==rw_world_set_income_multiplier(world,-1));
    CHECK(RW_INVALID==rw_world_set_income(world,1,&(rw_income_state){RW_INCOME_COMMAND_CENTER,2,0}));
    CHECK(RW_INVALID==rw_world_set_income(world,1,&(rw_income_state){RW_INCOME_EXTRACTOR,0,0}));
    CHECK(RW_INVALID==rw_world_set_income(world,1,&(rw_income_state){UINT32_MAX,1,0}));
    team.pending_credits=NAN;
    CHECK(RW_INVALID==rw_world_set_team_economy(world,0,&team) && before==world_hash(world));
    rw_world_destroy(world);

    /* 队伍的装入顺序不能进入哈希，余额低位须保留 binary64 精度。 */
    rw_world *other=NULL;
    CHECK(RW_OK==rw_world_create(&cfg,&world) && RW_OK==rw_world_create(&cfg,&other));
    for (int32_t id=-2;id<=99;++id) {
        CHECK(RW_OK==rw_world_set_team_economy(world,id,&(rw_team_economy){.credits=(double)id}));
        CHECK(RW_OK==rw_world_set_team_economy(other,97-id,&(rw_team_economy){.credits=(double)(97-id)}));
    }
    CHECK(world_hash(world)==world_hash(other));
    CHECK(RW_OK==rw_world_set_team_economy(world,1,&(rw_team_economy){.credits=1.0+DBL_EPSILON}));
    CHECK(world_hash(world)!=world_hash(other));
    rw_world_destroy(other);
    rw_world_destroy(world);
}

static void upgrade_contract(void) {
    CHECK(rw_upgrade_state_size()==sizeof(rw_upgrade_state));
    rw_world_config cfg={2,64,64,20,20,0,0};
    rw_world *world=NULL;
    CHECK(RW_OK==rw_world_create(&cfg,&world));
    rw_unit_state mine=unit(1,100), factory=unit(2,200);
    mine.flags=factory.flags=RW_UNIT_ACTIVE|RW_UNIT_ORDERABLE;
    factory.team=1;
    rw_health_state health={.health=640,.max_health=800,.build_progress=1};
    rw_team_economy team={.credits=1199.875,.pending_credits=10000};
    rw_income_state income={RW_INCOME_EXTRACTOR,1,0};
    rw_upgrade_state order;
    uint32_t accepted=9;
    CHECK(RW_OK==rw_world_add(world,&mine) && RW_OK==rw_world_add(world,&factory));
    CHECK(RW_OK==rw_world_set_income(world,1,&income));
    CHECK(RW_OK==rw_world_set_income(world,2,&(rw_income_state){RW_INCOME_FABRICATOR,2,0}));
    CHECK(RW_OK==rw_world_set_team_economy(world,0,&team));
    CHECK(RW_NOT_FOUND==rw_world_try_upgrade(world,1,2,0,&accepted) && accepted==9);
    CHECK(RW_OK==rw_world_set_health(world,1,&health) && RW_OK==rw_world_set_health(world,2,&health));
    CHECK(RW_OK==rw_world_enable_lifecycle(world,1,RW_DEATH_KEEP_WRECK,0));
    uint64_t before=world_hash(world);
    CHECK(RW_INVALID==rw_world_try_upgrade(world,1,1,0,&accepted));
    CHECK(RW_INVALID==rw_world_try_upgrade(world,1,2,2,&accepted));
    CHECK(RW_NOT_FOUND==rw_world_try_upgrade(world,2,3,0,&accepted) && accepted==9);
    CHECK(RW_OK==rw_world_try_upgrade(world,1,3,0,&accepted) && !accepted);
    CHECK(RW_OK==rw_world_try_upgrade(world,1,2,0,&accepted) && !accepted);
    CHECK(before==world_hash(world));
    CHECK(RW_OK==rw_world_add_credits(world,0,.125f));
    CHECK(RW_OK==rw_world_try_upgrade(world,1,2,0,&accepted) && accepted);
    CHECK(RW_OK==rw_world_get_upgrade(world,1,&order));
    CHECK(order.target_level==2 && order.progress==0 && order.item_progress==-1);
    CHECK(RW_OK==rw_world_get_team_economy(world,0,&team) && team.credits==0);
    before=world_hash(world);
    CHECK(RW_OK==rw_world_try_upgrade(world,1,2,0,&accepted) && !accepted);
    CHECK(RW_OK==rw_world_try_upgrade(world,1,3,1,&accepted) && !accepted);
    CHECK(RW_INVALID==rw_world_set_income(world,1,&(rw_income_state){RW_INCOME_EXTRACTOR,2,0}));
    CHECK(RW_INVALID==rw_world_set_income(world,1,&(rw_income_state){0}));
    CHECK(before==world_hash(world));
    CHECK(RW_OK==rw_world_step(world,5));
    CHECK(RW_OK==rw_world_try_upgrade(world,1,2,1,&accepted) && accepted);
    CHECK(RW_OK==rw_world_get_upgrade(world,1,&order));
    CHECK(!order.target_level && order.progress==.0006f*5 && order.item_progress==0);
    CHECK(RW_OK==rw_world_get_team_economy(world,0,&team) && team.credits==1200);
    CHECK(RW_OK==rw_world_try_upgrade(world,1,2,0,&accepted) && accepted);
    CHECK(RW_OK==rw_world_step(world,0));
    CHECK(RW_OK==rw_world_get_upgrade(world,1,&order) && order.progress==0 && order.item_progress==0);
    /* 后一座建筑缺账户，先前完成的升级、生命、收入和出队全部回滚。 */
    before=world_hash(world);
    CHECK(RW_NOT_FOUND==rw_world_step(world,1667) && before==world_hash(world));
    CHECK(RW_OK==rw_world_set_team_economy(world,1,&(rw_team_economy){.credits=5000.125}));
    CHECK(RW_OK==rw_world_step(world,1667));
    CHECK(RW_OK==rw_world_get_team_economy(world,0,&team) && team.credits==3);
    CHECK(RW_OK==rw_world_get_income(world,1,&income) && income.level==2 && income.timer==1662);
    CHECK(RW_OK==rw_world_get_health(world,1,&health) && health.max_health==1000 && health.health==840);
    CHECK(RW_OK==rw_world_get_upgrade(world,1,&order) && !order.target_level && order.progress==0);
    CHECK(RW_OK==rw_world_try_upgrade(world,2,3,0,&accepted) && accepted);
    CHECK(RW_OK==rw_world_get_team_economy(world,1,&team) && team.credits==1.875);
    /* 换队后退款给当时的所有者。缺少接收账户时保留对象和已付订单供重试。 */
    factory.team=2;
    CHECK(RW_OK==rw_world_set(world,&factory));
    before=world_hash(world);
    CHECK(RW_NOT_FOUND==rw_world_remove(world,2) && before==world_hash(world));
    CHECK(RW_OK==rw_world_set_team_economy(world,2,&(rw_team_economy){.credits=.125}));
    CHECK(RW_OK==rw_world_remove(world,2));
    CHECK(RW_OK==rw_world_get_team_economy(world,1,&team) && team.credits==1.875);
    CHECK(RW_OK==rw_world_get_team_economy(world,2,&team) && team.credits==5000.125);
    CHECK(RW_OK==rw_world_add_credits(world,0,2500));
    CHECK(RW_OK==rw_world_try_upgrade(world,1,3,0,&accepted) && accepted);
    CHECK(RW_OK==rw_world_add_credits(world,0,1e9f));
    CHECK(RW_OK==rw_world_kill(world,1));
    CHECK(RW_OK==rw_world_get_upgrade(world,1,&order) && !order.target_level);
    CHECK(RW_OK==rw_world_get_team_economy(world,0,&team) && team.credits==1000002499.0);
    CHECK(RW_OK==rw_world_remove_object(world,1));
    CHECK(RW_OK==rw_world_get_team_economy(world,0,&team) && team.credits==1000002499.0);
    rw_world_destroy(world);
}

static void production_contract(void) {
    CHECK(sizeof(rw_factory_state)==rw_factory_state_size() && sizeof(rw_team_population)==rw_team_population_size());
    rw_world_config cfg={3,32,32,20,20,0,0};
    rw_world *w=NULL;
    CHECK(RW_OK==rw_world_create(&cfg,&w));
    rw_unit_state center=unit(10,200);
    center.flags=RW_UNIT_ORDERABLE|RW_UNIT_ACTIVE;
    center.radius=30;
    center.motion.y=160;
    rw_health_state hp={.health=4000,.max_health=4000,.build_progress=1};
    rw_team_economy account={.credits=1500.25};
    rw_team_population population;
    rw_factory_state queue;
    rw_object_state child;
    uint32_t accepted=7,producer=0;
    CHECK(RW_OK==rw_world_add(w,&center));
    CHECK(RW_OK==rw_world_set_health(w,10,&hp));
    CHECK(RW_OK==rw_world_enable_lifecycle(w,10,0,1));
    CHECK(RW_OK==rw_world_set_income(w,10,&(rw_income_state){RW_INCOME_COMMAND_CENTER,1,0}));
    CHECK(RW_NOT_FOUND==rw_world_try_produce_builder(w,10,0,&accepted) && accepted==7);
    CHECK(RW_OK==rw_world_set_team_economy(w,0,&account));
    CHECK(RW_OK==rw_world_set_team_unit_limit(w,0,2));
    CHECK(RW_OK==rw_world_try_produce_builder(w,10,0,&accepted) && accepted);
    CHECK(RW_OK==rw_world_try_produce_builder(w,10,0,&accepted) && accepted);
    uint64_t before=world_hash(w);
    CHECK(RW_INVALID==rw_world_set_rally(w,10,&(rw_vec2){NAN,2}));
    CHECK(RW_INVALID==rw_world_try_produce_builder(w,10,2,&accepted));
    CHECK(RW_OK==rw_world_try_produce_builder(w,10,0,&accepted) && !accepted);
    CHECK(before==world_hash(w));
    CHECK(RW_OK==rw_world_get_team_population(w,0,&population));
    CHECK(population.limit==2 && population.occupied==2 && population.queued==2);
    CHECK(RW_OK==rw_world_step(w,200));
    CHECK(RW_OK==rw_world_try_produce_builder(w,10,1,&accepted) && accepted);
    CHECK(RW_OK==rw_world_get_factory(w,10,&queue));
    CHECK(queue.count==1 && queue.progress==.002f*200 && queue.item_progress==queue.progress);
    CHECK(RW_OK==rw_world_get_team_economy(w,0,&account) && account.credits==1004.75);
    CHECK(RW_OK==rw_world_try_produce_builder(w,10,0,&accepted) && accepted);
    CHECK(RW_OK==rw_world_set_rally(w,10,&(rw_vec2){430,440}));
    CHECK(RW_OK==rw_world_step(w,299) && rw_world_count(w)==1);
    CHECK(RW_OK==rw_world_step(w,1) && rw_world_count(w)==2);
    CHECK(RW_OK==rw_world_get_factory(w,10,&queue));
    CHECK(queue.count==1 && queue.progress==0 && queue.item_progress==-1 && queue.has_rally);
    CHECK(RW_OK==rw_world_get_producer_id(w,11,&producer) && producer==10);
    CHECK(RW_OK==rw_world_get_team_population(w,0,&population) && population.occupied==2 && population.queued==1);
    CHECK(RW_OK==rw_world_get_object(w,11,&child));
    CHECK(child.lifecycle.team_registered && child.health.health==170 && child.unit.motion.y>165);
    CHECK(child.move.count==2 && child.move.elapsed==1 && child.unit.motion.throttle==.04f);
    rw_move_order second;
    CHECK(RW_OK==rw_world_get_queued_move(w,11,1,&second) && second.target.x==431 && second.target.y==440);
    CHECK(RW_OK==rw_world_set_rally(w,10,NULL));
    CHECK(RW_OK==rw_world_kill(w,11));
    CHECK(RW_OK==rw_world_try_produce_builder(w,10,0,&accepted) && accepted);
    CHECK(RW_OK==rw_world_step(w,499) && RW_OK==rw_world_step(w,1));
    CHECK(RW_OK==rw_world_get_object(w,12,&child) && child.move.count==1);
    CHECK(RW_OK==rw_world_get_team_economy(w,0,&account));
    double credits=account.credits;
    CHECK(RW_OK==rw_world_remove_object(w,10));
    CHECK(RW_OK==rw_world_get_team_economy(w,0,&account) && account.credits==credits+500);
    CHECK(RW_OK==rw_world_get_producer_id(w,12,&producer) && producer==10);
    CHECK(RW_OK==rw_world_get_team_population(w,0,&population) && population.occupied==1 && population.queued==0);
    /* 新单位引用已移除的指挥中心，满存储触发回收后也不能复用其 ID。 */
    CHECK(RW_OK==rw_world_add(w,&(rw_unit_state){.id=50,.mass=1}));
    CHECK(RW_INVALID==rw_world_add(w,&center));
    rw_world_destroy(w);
}

static void repair_contract(void) {
    CHECK(sizeof(rw_builder_state)==rw_builder_state_size() && sizeof(rw_team_build_state)==rw_team_build_state_size());
    rw_world *w=NULL;
    rw_world_config cfg={3,32,32,20,20,0,0};
    CHECK(RW_OK==rw_world_create(&cfg,&w));
    rw_unit_state builder=unit(1,100),mine=unit(2,160);
    builder.flags|=RW_UNIT_BUILDER;
    builder.motion.y=mine.motion.y=100;
    mine.flags=RW_UNIT_ORDERABLE;
    rw_health_state hp={.health=98,.max_health=100,.build_progress=.9975f};
    CHECK(RW_OK==rw_world_add(w,&builder));
    CHECK(RW_OK==rw_world_add(w,&mine));
    CHECK(RW_OK==rw_world_set_health(w,2,&hp));
    CHECK(RW_OK==rw_world_enable_lifecycle(w,2,0,0));
    CHECK(RW_OK==rw_world_set_income(w,2,&(rw_income_state){RW_INCOME_EXTRACTOR,1,0}));
    CHECK(RW_OK==rw_world_set_build_cost(w,2,1200));
    CHECK(RW_OK==rw_world_set_paid_build_progress(w,2,.9975f));
    uint32_t target=9;
    CHECK(RW_OK==rw_world_get_build_cost(w,2,&target) && target==1200);
    CHECK(RW_INVALID==rw_world_command_repair(w,2,1,0));
    CHECK(RW_INVALID==rw_world_command_repair(w,1,2,2));
    CHECK(RW_NOT_FOUND==rw_world_command_repair(w,1,99,0));
    CHECK(RW_OK==rw_world_queue_move(w,1,&(rw_move_order){{150,200},0}));
    CHECK(RW_OK==rw_world_command_repair(w,1,2,1));
    CHECK(RW_OK==rw_world_get_queued_repair_target(w,1,0,&target) && !target);
    CHECK(RW_OK==rw_world_get_queued_repair_target(w,1,1,&target) && target==2);
    CHECK(RW_OK==rw_world_command_repair(w,1,2,0));
    CHECK(RW_NOT_FOUND==rw_world_get_queued_repair_target(w,1,1,&target) && target==2);
    rw_builder_state state;
    /* 首帧开始工作时仍有预热衰减，达到阈值后的下一帧才施工。 */
    CHECK(RW_OK==rw_world_step(w,1));
    CHECK(RW_OK==rw_world_get_builder(w,1,&state) && state.working && state.sustaining && !state.warmup);
    CHECK(RW_OK==rw_world_step(w,31));
    CHECK(RW_OK==rw_world_get_builder(w,1,&state) && state.warmup==31);
    uint64_t before=world_hash(w);
    CHECK(RW_NOT_FOUND==rw_world_step(w,2) && before==world_hash(w));
    rw_team_economy account={0};
    rw_team_build_state resources;
    CHECK(RW_OK==rw_world_set_team_economy(w,0,&account));
    CHECK(RW_OK==rw_world_step(w,2));
    CHECK(RW_OK==rw_world_get_builder(w,1,&state) && state.waiting_for_credits && state.warmup==30);
    CHECK(RW_OK==rw_world_add_credits(w,0,10));
    CHECK(RW_OK==rw_world_step(w,88));
    CHECK(RW_OK==rw_world_get_team_build_state(w,0,&resources) && resources.timer==90 && resources.credits_short);
    CHECK(RW_OK==rw_world_step(w,1));
    CHECK(RW_OK==rw_world_get_team_build_state(w,0,&resources) && !resources.timer && !resources.credits_short);
    CHECK(RW_OK==rw_world_get_health(w,2,&hp) && hp.build_progress==.9985f && hp.health==98);
    /* 不足一个千分点的进度可先推进，严格越过 1 时一次结清所有剩余费用。 */
    CHECK(RW_OK==rw_world_step(w,2));
    float paid=0;
    CHECK(RW_OK==rw_world_get_paid_build_progress(w,2,&paid) && paid==1);
    CHECK(RW_OK==rw_world_get_team_economy(w,0,&account) && account.credits==10-1200.0*(1-.9975f));
    rw_object_state object;
    CHECK(RW_OK==rw_world_get_object(w,2,&object) && object.lifecycle.team_registered && object.health.build_progress==1);
    CHECK(RW_OK==rw_world_step(w,10));
    CHECK(RW_OK==rw_world_get_health(w,2,&hp) && hp.health==100);
    CHECK(RW_OK==rw_world_get_queued_repair_target(w,1,0,&target) && target==2);
    CHECK(RW_OK==rw_world_step(w,1));
    CHECK(RW_NOT_FOUND==rw_world_get_queued_repair_target(w,1,0,&target));
    CHECK(RW_OK==rw_world_get_builder(w,1,&state) && !state.working && !state.sustaining && state.warmup==28.7f);
    CHECK(RW_OK==rw_world_command_repair(w,1,2,0));
    CHECK(RW_OK==rw_world_kill(w,2));
    CHECK(RW_OK==rw_world_step(w,1));
    CHECK(RW_NOT_FOUND==rw_world_get_queued_repair_target(w,1,0,&target));
    rw_world_destroy(w);
}

static void repair_queue_contract(void) {
    rw_world *w=NULL;
    rw_world_config cfg={2,32,32,20,20,0,0};
    CHECK(RW_OK==rw_world_create(&cfg,&w));
    rw_unit_state builder=unit(1,100),building=unit(2,185);
    builder.flags|=RW_UNIT_BUILDER;
    building.flags=RW_UNIT_ORDERABLE|RW_UNIT_ACTIVE;
    CHECK(RW_OK==rw_world_add(w,&builder));
    CHECK(RW_OK==rw_world_add(w,&building));
    CHECK(RW_OK==rw_world_set_health(w,2,&(rw_health_state){.health=90,.max_health=100,.build_progress=1}));
    CHECK(RW_OK==rw_world_set_footprint(w,2,&(rw_unit_footprint){.kind=RW_FOOTPRINT_BUILDING}));
    CHECK(RW_OK==rw_world_command_repair(w,1,2,0));
    /* 移动合并只比较普通移动订单，不能覆盖带目标引用的修复。 */
    rw_move_order move={{2,2},0};
    uint32_t id=1,target=0;
    CHECK(RW_OK==rw_world_command_move(w,&id,1,&move,RW_COMMAND_APPEND|RW_COMMAND_MERGE_TAIL));
    CHECK(RW_OK==rw_world_get_queued_repair_target(w,1,0,&target) && target==2);
    CHECK(RW_OK==rw_world_get_queued_repair_target(w,1,1,&target) && target==0);
    for (uint32_t i=2; i<RW_MOVE_QUEUE_CAPACITY; ++i) CHECK(RW_OK==rw_world_command_repair(w,1,2,1));
    uint64_t before=world_hash(w);
    CHECK(RW_CAPACITY==rw_world_command_repair(w,1,2,1) && before==world_hash(w));
    CHECK(RW_OK==rw_world_command_repair(w,1,2,0));
    CHECK(RW_OK==rw_world_step(w,1));
    building.motion.x=190;
    CHECK(RW_OK==rw_world_set(w,&building));
    CHECK(RW_OK==rw_world_step(w,30) && RW_OK==rw_world_step(w,5));
    rw_health_state hp;
    CHECK(RW_OK==rw_world_get_health(w,2,&hp) && hp.health==91);
    building.motion.x=190.25f;
    CHECK(RW_OK==rw_world_set(w,&building));
    /* 离开额外五单位的工作半径后请求寻路，缺地图时保留预热和队列。 */
    before=world_hash(w);
    CHECK(RW_NOT_FOUND==rw_world_step(w,1) && before==world_hash(w));
    CHECK(RW_OK==rw_world_clear_moves(w,1));
    CHECK(RW_OK==rw_world_step(w,1));
    rw_builder_state state;
    CHECK(RW_OK==rw_world_get_builder(w,1,&state) && state.warmup==28.7f && !state.working);
    rw_world_destroy(w);
}

static void placement_contract(void) {
    rw_world *w=NULL;
    rw_world_config cfg={5,16,16,20,20,100,0};
    CHECK(RW_OK==rw_world_create(&cfg,&w));
    rw_unit_state builder=unit(1,150);
    builder.motion.y=150;
    builder.motion.heading=90;
    builder.motion.turn_acceleration=.35f;
    builder.flags|=RW_UNIT_BUILDER;
    CHECK(RW_OK==rw_world_add(w,&builder));
    CHECK(RW_OK==rw_world_set_team_economy(w,0,&(rw_team_economy){.credits=699.875}));
    rw_vec2 target={159,218};
    CHECK(RW_INVALID==rw_world_command_build(w,1,RW_INCOME_COMMAND_CENTER,&target,0));
    CHECK(RW_INVALID==rw_world_command_build(w,1,UINT32_MAX,&target,0));
    CHECK(RW_INVALID==rw_world_command_build(w,1,RW_INCOME_EXTRACTOR,&(rw_vec2){NAN,0},0));
    CHECK(RW_INVALID==rw_world_command_build(w,1,RW_INCOME_EXTRACTOR,&target,2));
    CHECK(RW_OK==rw_world_command_build(w,1,RW_INCOME_EXTRACTOR,&target,0));
    uint64_t before=world_hash(w);
    CHECK(RW_NOT_FOUND==rw_world_step(w,1) && before==world_hash(w));
    rw_map_tile tiles[256]={0};
    for (unsigned i=0; i<256; ++i) tiles[i].ground.flags=RW_TILE_PRESENT;
    CHECK(RW_OK==rw_world_set_map_tiles(w,tiles,256));
    tiles[7*16+10].item.flags=RW_TILE_PRESENT|RW_TILE_RESOURCE;
    before=world_hash(w);
    CHECK(RW_OK==rw_world_set_map_tiles(w,tiles,256) && before!=world_hash(w));
    CHECK(RW_OK==rw_world_step(w,1) && rw_world_count(w)==1);
    int32_t failure;
    uint32_t kind=0,id=0;
    CHECK(RW_OK==rw_world_get_build_failure_ms(w,1,&failure) && failure==116);
    CHECK(RW_OK==rw_world_get_queued_build_kind(w,1,0,&kind) && kind==RW_INCOME_EXTRACTOR);
    CHECK(RW_OK==rw_world_add_credits(w,0,.125f));
    /* 触及 200 毫秒时仍暂停。下一帧重试，失败时创建过的临时建筑已经占用 ID 2。 */
    CHECK(RW_OK==rw_world_step(w,12) && rw_world_count(w)==1);
    CHECK(RW_OK==rw_world_step(w,1) && rw_world_count(w)==2);
    CHECK(RW_OK==rw_world_get_build_failure_ms(w,1,&failure) && failure==-9999);
    CHECK(RW_OK==rw_world_get_queued_build_kind(w,1,0,&kind) && !kind);
    CHECK(RW_OK==rw_world_get_queued_repair_target(w,1,0,&id) && id==3);
    CHECK(RW_OK==rw_world_get_producer_id(w,3,&id) && id==1);
    rw_object_state mine;
    CHECK(RW_OK==rw_world_get_object(w,3,&mine));
    CHECK(mine.unit.motion.x==150 && mine.unit.motion.y==210 && mine.unit.motion.heading==-90);
    CHECK(mine.unit.radius==18 && mine.health.health==800 && !mine.health.build_progress && mine.lifecycle.team_registered);
    CHECK((mine.unit.flags&RW_UNIT_REFRESH_POSITION) && !mine.unit.motion.moved);
    rw_team_economy account;
    CHECK(RW_OK==rw_world_get_team_economy(w,0,&account) && account.credits==0);
    rw_tile_info tile;
    CHECK(RW_OK==rw_world_tile_info(w,RW_MOVE_BUILDING,7,9,&tile) && tile.blocked);
    CHECK(RW_OK==rw_world_tile_info(w,RW_MOVE_BUILDING,7,10,&tile) && tile.blocked);
    CHECK(RW_OK==rw_world_tile_info(w,RW_MOVE_BUILDING,6,10,&tile) && !tile.blocked);
    /* 同队同种建筑占用该位置时接管施工，保留原订单计时并且不重复收费。 */
    CHECK(RW_OK==rw_world_command_build(w,1,RW_INCOME_EXTRACTOR,&target,0));
    CHECK(RW_OK==rw_world_step(w,1) && rw_world_count(w)==2);
    CHECK(RW_OK==rw_world_get_queued_repair_target(w,1,0,&id) && id==3);
    CHECK(RW_OK==rw_world_step(w,1) && RW_OK==rw_world_step(w,30) && RW_OK==rw_world_step(w,1000));
    CHECK(RW_OK==rw_world_get_object(w,3,&mine) && mine.health.build_progress==1);
    CHECK(!(mine.unit.flags&RW_UNIT_REFRESH_POSITION) && mine.unit.motion.moved);
    CHECK(RW_OK==rw_world_get_team_economy(w,0,&account) && account.credits==2);
    CHECK(RW_OK==rw_world_kill(w,3));
    CHECK(RW_OK==rw_world_tile_info(w,RW_MOVE_BUILDING,7,9,&tile) && !tile.blocked);
    CHECK(RW_OK==rw_world_add_credits(w,0,1500));
    CHECK(RW_OK==rw_world_command_build(w,1,RW_INCOME_FABRICATOR,&target,0));
    CHECK(RW_OK==rw_world_step(w,1) && rw_world_count(w)==1);
    CHECK(RW_NOT_FOUND==rw_world_get_queued_build_kind(w,1,0,&kind));
    CHECK(RW_OK==rw_world_get_team_economy(w,0,&account) && account.credits==1502);
    tiles[7*16+10].item.flags=0;
    CHECK(RW_OK==rw_world_set_map_tiles(w,tiles,256));
    CHECK(RW_OK==rw_world_command_build(w,1,RW_INCOME_FABRICATOR,&target,0));
    CHECK(RW_OK==rw_world_step(w,1) && rw_world_count(w)==2);
    CHECK(RW_OK==rw_world_get_queued_repair_target(w,1,0,&id) && id==6);
    CHECK(RW_OK==rw_world_tile_info(w,RW_MOVE_BUILDING,6,9,&tile) && tile.blocked);
    CHECK(RW_OK==rw_world_tile_info(w,RW_MOVE_LAND,8,11,&tile) && tile.blocked);
    CHECK(RW_OK==rw_world_get_team_economy(w,0,&account) && account.credits==2);
    rw_world_destroy(w);
}

static void placement_115_contract(void) {
    /* 复现 HPS 房间的两条真实动作，缩小地图并保留相对位置、订单先后和逐帧增量。 */
    rw_world *w=NULL;
    rw_world_config cfg={4,24,16,20,20,100,0};
    CHECK(RW_OK==rw_world_create(&cfg,&w));
    rw_map_tile tiles[384]={0};
    for (unsigned i=0; i<384; ++i) tiles[i].ground.flags=RW_TILE_PRESENT;
    tiles[6*16+10].item.flags=RW_TILE_PRESENT|RW_TILE_RESOURCE;
    tiles[18*16+10].ground.flags|=RW_TILE_RESOURCE;
    CHECK(RW_OK==rw_world_set_map_tiles(w,tiles,384));
    rw_team_economy account={.credits=2000.125};
    CHECK(RW_OK==rw_world_set_team_economy(w,0,&account));
    for (uint32_t i=0; i<2; ++i) {
        rw_unit_state builder=unit(i+1,i ? 370.0f : 130.0f);
        builder.flags|=RW_UNIT_BUILDER;
        builder.motion.y=150;
        builder.motion.heading=90;
        builder.motion.turn_acceleration=.35f;
        CHECK(RW_OK==rw_world_add(w,&builder));
        rw_vec2 goal={builder.motion.x+1.25f,210.25f};
        uint32_t kind=i ? RW_INCOME_FABRICATOR_115 : RW_INCOME_EXTRACTOR_115;
        CHECK(RW_OK==rw_world_command_build(w,i+1,kind,&goal,0));
    }
    rw_object_state building;
    rw_tile_info tile;
    for (int frame=1; frame<=2200; ++frame) {
        if (frame==11) CHECK(RW_OK==rw_world_add_credits(w,0,1000));
        CHECK(RW_OK==rw_world_step(w,1));
        CHECK(rw_world_count(w)==(frame<14 ? 3u : 4u));
        if (frame==1) {
            CHECK(RW_OK==rw_world_get_object(w,3,&building));
            CHECK(building.unit.mass==9000 && building.unit.radius==18 && building.health.health==800);
            CHECK(RW_OK==rw_world_tile_info(w,RW_MOVE_LAND,6,9,&tile) && !tile.blocked);
            CHECK(RW_OK==rw_world_tile_info(w,RW_MOVE_LAND,6,10,&tile) && tile.blocked);
        }
        if (frame==14) {
            CHECK(RW_OK==rw_world_get_object(w,5,&building));
            CHECK(building.unit.mass==9000 && building.unit.radius==20 && building.health.health==500);
            CHECK(RW_OK==rw_world_tile_info(w,RW_MOVE_LAND,19,11,&tile) && tile.blocked);
            CHECK(RW_OK==rw_world_get_team_economy(w,0,&account) && account.credits==100.125);
        }
        if (frame==1032 || frame==1033 || frame==2044 || frame==2045) {
            CHECK(RW_OK==rw_world_get_object(w,frame<2000 ? 3 : 5,&building));
            CHECK((building.health.build_progress==1)==(frame==1033 || frame==2045));
        }
    }
    CHECK(RW_OK==rw_world_get_team_economy(w,0,&account) && account.credits==338.125);
    rw_income_state income;
    CHECK(RW_OK==rw_world_get_income(w,3,&income) && income.kind==RW_INCOME_EXTRACTOR_115 && income.timer==8);
    CHECK(RW_OK==rw_world_get_income(w,5,&income) && income.kind==RW_INCOME_FABRICATOR_115 && income.timer==36);
    CHECK(RW_OK==rw_world_kill(w,5) && rw_world_projectile_count(w)==1);
    rw_projectile_state shot;
    CHECK(RW_OK==rw_world_projectile_at(w,0,&shot) && shot.source_id==5 && !shot.target_id && shot.heading==-90);
    rw_world_destroy(w);
}

static void upgrade_115_contract(void) {
    rw_world *w=NULL;
    rw_world_config cfg={2,16,16,20,20,0,0};
    CHECK(RW_OK==rw_world_create(&cfg,&w));
    rw_team_economy account={.credits=5799.875};
    CHECK(RW_OK==rw_world_set_team_economy(w,0,&account));
    for (uint32_t i=0; i<2; ++i) {
        rw_unit_state building=unit(i+1,100);
        building.flags=RW_UNIT_ACTIVE|RW_UNIT_ORDERABLE;
        building.team=(int32_t)i;
        rw_income_state income={i ? RW_INCOME_FABRICATOR_115 : RW_INCOME_EXTRACTOR_115,1,0};
        rw_health_state health={.max_health=i ? 500.0f : 800.0f,.build_progress=1};
        health.health=health.max_health-123.375f;
        CHECK(RW_OK==rw_world_add(w,&building));
        CHECK(RW_OK==rw_world_set_health(w,i+1,&health));
        CHECK(RW_OK==rw_world_set_income(w,i+1,&income));
        CHECK(RW_OK==rw_world_enable_lifecycle(w,i+1,0,1));
    }
    uint32_t accepted=0;
    CHECK(RW_OK==rw_world_try_upgrade(w,1,2,0,&accepted) && accepted);
    CHECK(RW_OK==rw_world_try_upgrade(w,1,2,0,&accepted) && !accepted);
    CHECK(RW_OK==rw_world_get_team_economy(w,0,&account) && account.credits==4399.875);
    CHECK(RW_OK==rw_world_set_build_cost(w,1,250));
    /* 第二座建筑结算缺账户时，前一座的换型、费用和队列都要恢复。 */
    uint64_t before=world_hash(w);
    CHECK(RW_NOT_FOUND==rw_world_step(w,1667) && before==world_hash(w));
    CHECK(RW_OK==rw_world_set_team_economy(w,1,&account));
    CHECK(RW_OK==rw_world_try_upgrade(w,2,2,0,&accepted) && !accepted);
    CHECK(RW_OK==rw_world_add_credits(w,1,.125f));
    CHECK(RW_OK==rw_world_try_upgrade(w,2,2,0,&accepted) && accepted);
    CHECK(RW_OK==rw_world_step(w,1667));
    rw_health_state health;
    rw_income_state income;
    uint32_t cost;
    CHECK(RW_OK==rw_world_get_health(w,1,&health) && health.health==845.78125f && health.max_health==1000);
    CHECK(RW_OK==rw_world_get_income(w,1,&income) && income.level==2 && income.timer==1627);
    CHECK(RW_OK==rw_world_get_build_cost(w,1,&cost) && cost==0);
    CHECK(RW_OK==rw_world_get_team_economy(w,0,&account) && account.credits==4411.875);
    CHECK(RW_OK==rw_world_try_upgrade(w,1,3,0,&accepted) && accepted);
    CHECK(RW_OK==rw_world_step(w,2269));
    /* 两次 binary32 累加在名义 3936 步时差一个可表示值，下一步才转型。 */
    rw_upgrade_state order;
    CHECK(RW_OK==rw_world_get_upgrade(w,2,&order) && order.target_level==2 && order.progress==0x1.fffffep-1f);
    CHECK(RW_OK==rw_world_step(w,1));
    CHECK(RW_OK==rw_world_get_health(w,2,&health) && health.health==753.25f && health.max_health==1000);
    CHECK(RW_OK==rw_world_get_team_economy(w,1,&account) && account.credits==11);
    CHECK(RW_OK==rw_world_add_credits(w,1,7500));
    CHECK(RW_OK==rw_world_try_upgrade(w,2,3,0,&accepted) && accepted);
    CHECK(RW_OK==rw_world_try_upgrade(w,2,3,1,&accepted) && accepted);
    CHECK(RW_OK==rw_world_get_team_economy(w,1,&account) && account.credits==7511);
    CHECK(RW_OK==rw_world_try_upgrade(w,2,3,0,&accepted) && accepted);
    CHECK(RW_OK==rw_world_step(w,5598));
    CHECK(RW_OK==rw_world_get_health(w,1,&health) && health.health==1691.5625f && health.max_health==2000);
    CHECK(RW_OK==rw_world_get_health(w,2,&health) && health.health==1657.15f && health.max_health==2200);
    CHECK(RW_OK==rw_world_get_team_economy(w,0,&account) && account.credits==455.875);
    CHECK(RW_OK==rw_world_get_team_economy(w,1,&account) && account.credits==25);
    CHECK(RW_OK==rw_world_get_income(w,2,&income) && income.level==3 && income.kind==RW_INCOME_FABRICATOR_115);
    CHECK(RW_OK==rw_world_try_upgrade(w,2,3,0,&accepted) && !accepted);
    rw_world_destroy(w);
}

static void extractor_conversion_contract(void) {
    const uint32_t regular=RW_INCOME_EXTRACTOR_115;
    const uint32_t fast=RW_INCOME_EXTRACTOR_OVERCLOCKED,fortified=RW_INCOME_EXTRACTOR_REINFORCED;
    rw_world *w=NULL;
    rw_world_config cfg={3,12,12,20,20,0,0};
    CHECK(RW_OK==rw_world_create(&cfg,&w));
    rw_unit_state mine=unit(1,100);
    mine.flags=RW_UNIT_ORDERABLE|RW_UNIT_ACTIVE;
    rw_health_state hp={.health=1000,.max_health=2000,.build_progress=1};
    rw_team_economy money={.credits=20000.125};
    CHECK(RW_OK==rw_world_add(w,&mine));
    CHECK(RW_OK==rw_world_set_health(w,1,&hp));
    CHECK(RW_OK==rw_world_enable_lifecycle(w,1,0,1));
    CHECK(RW_OK==rw_world_set_team_economy(w,0,&money));
    uint32_t accepted=7,kind=0;
    CHECK(RW_INVALID==rw_world_set_income(w,1,&(rw_income_state){fast,2,0}));
    CHECK(RW_INVALID==rw_world_try_convert_extractor(w,1,UINT32_MAX,0,&accepted) && accepted==7);
    CHECK(RW_INVALID==rw_world_try_convert_extractor(w,1,fast,2,&accepted));
    CHECK(RW_NOT_FOUND==rw_world_try_convert_extractor(w,2,fast,0,&accepted));
    CHECK(RW_OK==rw_world_set_income(w,1,&(rw_income_state){regular,2,0}));
    CHECK(RW_OK==rw_world_try_convert_extractor(w,1,fast,0,&accepted) && !accepted);
    CHECK(RW_OK==rw_world_set_income(w,1,&(rw_income_state){regular,3,0}));
    CHECK(RW_OK==rw_world_try_convert_extractor(w,1,regular,0,&accepted) && !accepted);
    CHECK(RW_OK==rw_world_try_convert_extractor(w,1,fast,0,&accepted) && accepted);
    CHECK(RW_OK==rw_world_try_convert_extractor(w,1,fast,0,&accepted) && !accepted);
    CHECK(RW_OK==rw_world_try_convert_extractor(w,1,fortified,0,&accepted) && accepted);
    CHECK(RW_OK==rw_world_get_queued_extractor_kind(w,1,1,&kind) && kind==fortified);
    CHECK(RW_NOT_FOUND==rw_world_get_queued_extractor_kind(w,1,2,&kind) && kind==fortified);
    CHECK(RW_INVALID==rw_world_set_income(w,1,&(rw_income_state){fast,3,0}));
    uint64_t before=world_hash(w);
    CHECK(RW_OK==rw_world_try_convert_extractor(w,1,fast,1,&accepted) && accepted);
    CHECK(RW_OK==rw_world_try_convert_extractor(w,1,fast,0,&accepted) && accepted);
    /* 同一余额、同一队列长度，先换哪种形态决定后续帧。 */
    CHECK(before!=world_hash(w));
    CHECK(RW_OK==rw_world_get_queued_extractor_kind(w,1,0,&kind) && kind==fortified);
    CHECK(RW_OK==rw_world_get_queued_extractor_kind(w,1,1,&kind) && kind==fast);
    CHECK(RW_OK==rw_world_get_team_economy(w,0,&money) && money.credits==9000.125);
    rw_upgrade_state upgrade;
    CHECK(RW_OK==rw_world_get_upgrade(w,1,&upgrade) && !upgrade.target_level);
    mine.team=1;
    CHECK(RW_OK==rw_world_set(w,&mine));
    before=world_hash(w);
    CHECK(RW_NOT_FOUND==rw_world_step(w,1429) && before==world_hash(w));
    mine.team=0;
    CHECK(RW_OK==rw_world_set(w,&mine));
    CHECK(RW_OK==rw_world_step(w,1429));
    rw_factory_state factory;
    CHECK(RW_OK==rw_world_get_factory(w,1,&factory) && !factory.count && factory.progress==0);
    CHECK(RW_OK==rw_world_get_team_economy(w,0,&money) && money.credits==17020.125);
    CHECK(RW_OK==rw_world_get_health(w,1,&hp) && hp.health==2350 && hp.max_health==4700);
    CHECK(hp.shield==800 && hp.max_shield==800);
    CHECK(RW_OK==rw_world_try_convert_extractor(w,1,fast,0,&accepted) && !accepted);
    CHECK(RW_OK==rw_world_try_convert_extractor(w,1,regular,0,&accepted) && accepted);
    hp.shield=100; hp.shield_hit=40;
    CHECK(RW_OK==rw_world_set_health(w,1,&hp));
    CHECK(RW_OK==rw_world_step(w,1));
    CHECK(RW_OK==rw_world_get_health(w,1,&hp));
    CHECK(hp.health==2350.1f && hp.shield==100.15f && hp.shield_hit==35.2f);
    CHECK(RW_OK==rw_world_step(w,334));
    CHECK(RW_OK==rw_world_get_health(w,1,&hp) && hp.max_health==2000 && hp.shield==0 && hp.max_shield==0);
    CHECK(RW_OK==rw_world_get_team_economy(w,0,&money) && money.credits==19060.125);
    CHECK(RW_OK==rw_world_try_convert_extractor(w,1,fast,0,&accepted) && accepted);
    CHECK(RW_OK==rw_world_step(w,5000));
    rw_income_state income;
    CHECK(RW_OK==rw_world_get_income(w,1,&income) && income.kind==fast && income.level==3);
    CHECK(RW_OK==rw_world_get_team_economy(w,0,&money) && money.credits==11090.125);
    CHECK(RW_OK==rw_world_try_convert_extractor(w,1,regular,0,&accepted) && accepted);
    CHECK(RW_OK==rw_world_step(w,3000));
    CHECK(RW_OK==rw_world_get_team_economy(w,0,&money) && money.credits==15110.125);
    CHECK(RW_OK==rw_world_try_convert_extractor(w,1,fast,0,&accepted) && accepted);
    CHECK(RW_OK==rw_world_try_convert_extractor(w,1,fortified,0,&accepted) && accepted);
    CHECK(RW_OK==rw_world_kill(w,1));
    CHECK(RW_OK==rw_world_get_team_economy(w,0,&money) && money.credits==15110.125);
    rw_world_destroy(w);
}

static void reclaim_contract(void) {
    rw_world *w=NULL;
    rw_world_config cfg={2,12,12,20,20,100,0};
    CHECK(RW_OK==rw_world_create(&cfg,&w));
    rw_unit_state builder=unit(1,100),mine=unit(2,160);
    builder.flags|=RW_UNIT_BUILDER;
    builder.motion.y=mine.motion.y=100;
    mine.flags=RW_UNIT_ORDERABLE;
    rw_health_state hp={.health=800,.max_health=800,.build_progress=.25f};
    CHECK(RW_OK==rw_world_add(w,&builder));
    CHECK(RW_OK==rw_world_add(w,&mine));
    CHECK(RW_OK==rw_world_set_income(w,2,&(rw_income_state){RW_INCOME_EXTRACTOR_115,1,0}));
    CHECK(RW_OK==rw_world_set_health(w,2,&hp));
    CHECK(RW_OK==rw_world_enable_lifecycle(w,2,RW_DEATH_KEEP_WRECK,1));
    CHECK(RW_INVALID==rw_world_command_reclaim(w,1,2,2));
    CHECK(RW_INVALID==rw_world_command_reclaim(w,2,1,0));
    CHECK(RW_NOT_FOUND==rw_world_command_reclaim(w,1,99,0));
    CHECK(RW_OK==rw_world_command_repair(w,1,2,0));
    uint64_t before=world_hash(w);
    CHECK(RW_OK==rw_world_command_reclaim(w,1,2,0) && before!=world_hash(w));
    CHECK(RW_OK==rw_world_command_repair(w,1,2,1));
    uint32_t target=0;
    CHECK(RW_OK==rw_world_get_queued_repair_target(w,1,0,&target) && target==0);
    CHECK(RW_OK==rw_world_get_queued_reclaim_target(w,1,1,&target) && target==0);
    CHECK(RW_OK==rw_world_get_queued_reclaim_target(w,1,0,&target) && target==2);
    CHECK(RW_NOT_FOUND==rw_world_get_queued_reclaim_target(w,1,2,&target) && target==2);
    CHECK(RW_OK==rw_world_step(w,1) && RW_OK==rw_world_step(w,30));
    /* 未约定分批费用且进度不足一半的建筑，订单计时满 100 才开始回收。 */
    CHECK(RW_OK==rw_world_step(w,68));
    CHECK(RW_OK==rw_world_get_health(w,2,&hp) && hp.build_progress==.25f);
    CHECK(RW_OK==rw_world_step(w,1));
    float paid;
    CHECK(RW_OK==rw_world_get_paid_build_progress(w,2,&paid) && paid==.25f-.001f*5.1f);
    before=world_hash(w);
    CHECK(RW_NOT_FOUND==rw_world_step(w,50) && before==world_hash(w));
    CHECK(RW_OK==rw_world_set_team_economy(w,0,&(rw_team_economy){.credits=.125,.ai_difficulty=3}));
    CHECK(RW_OK==rw_world_step(w,50));
    rw_team_economy account;
    CHECK(RW_OK==rw_world_get_team_economy(w,0,&account) && account.credits==.125+700.0*(double).8f);
    rw_object_state removed;
    CHECK(RW_OK==rw_world_get_object(w,2,&removed) && removed.health.dead && removed.health.build_progress==0);
    CHECK(!removed.lifecycle.present && !removed.lifecycle.listed && removed.lifecycle.removed);
    CHECK(RW_OK==rw_world_get_queued_reclaim_target(w,1,0,&target) && target==2);
    CHECK(RW_OK==rw_world_step(w,1));
    CHECK(RW_OK==rw_world_get_queued_repair_target(w,1,0,&target) && target==2);
    CHECK(RW_OK==rw_world_step(w,1));
    CHECK(RW_NOT_FOUND==rw_world_get_queued_repair_target(w,1,0,&target));
    CHECK(RW_OK==rw_world_get_team_economy(w,0,&account) && account.credits==.125+700.0*(double).8f);
    rw_world_destroy(w);
}

static void state_hash_contract(void) {
    rw_world_config cfg={4,8,8,20,20,7,9};
    rw_world *a=NULL,*b=NULL;
    CHECK(RW_OK == rw_world_create(&cfg,&a));
    CHECK(RW_OK == rw_world_create(&cfg,&b));
    /* 独立按 LE 字段拼接的 4332 字节空世界向量，锁定编码版本而非 C 内存布局。 */
    uint64_t empty_hash=world_hash(a);
    CHECK(UINT64_C(0x6ee2e30c1ed4ca71) == empty_hash);
    CHECK(RW_WORLD_STATE_HASH_VERSION == rw_world_state_hash_version());
    CHECK(world_hash(a) == world_hash(b));
    uint32_t low=123,high=456;
    CHECK(RW_INVALID == rw_world_state_hash(NULL,&low,&high));
    CHECK(RW_INVALID == rw_world_state_hash(a,NULL,&high));
    CHECK(RW_INVALID == rw_world_state_hash(a,&low,NULL));
    CHECK(RW_INVALID == rw_world_state_hash(a,&low,&low));
    CHECK(123 == low && 456 == high);
    rw_tile_cost cells[64]={{0}};
    for (unsigned i=0;i<64;++i) cells[i].clearance=4;
    for (unsigned copy=0;copy<2;++copy) {
        rw_world *w=copy ? b:a;
        CHECK(RW_OK == rw_world_set_cost_layer(w,RW_MOVE_LAND,cells,64));
        for (uint32_t id=1;id<=3;++id) {
            rw_unit_state u=unit(id,30*(float)id);
            u.motion.y=40;
            rw_health_state health={.health=100,.max_health=100,.build_progress=1};
            CHECK(RW_OK == rw_world_add(w,&u));
            CHECK(RW_OK == rw_world_set_health(w,id,&health));
            CHECK(RW_OK == rw_world_enable_lifecycle(w,id,RW_DEATH_KEEP_WRECK,1));
        }
        uint32_t keep[]={1,0};
        CHECK(RW_OK == rw_world_configure_attachments(w,1,keep,2,1));
        CHECK(RW_OK == rw_world_set_cargo(w,1,(uint32_t[]){2,3},2));
    }
    CHECK(world_hash(a) == world_hash(b));
    uint64_t before=world_hash(a);
    rw_target_profile profile={.flags=RW_TARGET_ATTACK_ENABLED,.attack_range=20};
    CHECK(RW_OK == rw_world_set_target_profile(a,1,&profile));
    CHECK(before != world_hash(a));
    CHECK(RW_OK == rw_world_set_target_profile(b,1,&profile));
    CHECK(world_hash(a) == world_hash(b));
    profile.attack_mode=RW_ATTACK_AGGRESSIVE;
    CHECK(RW_OK == rw_world_set_target_profile(a,1,&profile));
    CHECK(world_hash(a) != world_hash(b));
    CHECK(RW_OK == rw_world_set_target_profile(a,1,&(rw_target_profile){0}));
    CHECK(RW_OK == rw_world_set_target_profile(b,1,&(rw_target_profile){0}));
    CHECK(before == world_hash(a) && before == world_hash(b));
    float attack_timer=0;
    CHECK(RW_OK == rw_world_set_attack_timer(a,1,13));
    CHECK(before != world_hash(a));
    CHECK(RW_OK == rw_world_get_attack_timer(a,1,&attack_timer) && attack_timer==13);
    CHECK(RW_INVALID == rw_world_set_attack_timer(a,1,NAN));
    CHECK(RW_OK == rw_world_get_attack_timer(a,1,&attack_timer) && attack_timer==13);
    CHECK(RW_OK == rw_world_set_attack_timer(b,1,13));
    CHECK(world_hash(a) == world_hash(b));
    CHECK(RW_OK == rw_world_set_attack_timer(b,1,12));
    CHECK(world_hash(a) != world_hash(b));
    CHECK(RW_OK == rw_world_set_attack_timer(a,1,0));
    CHECK(RW_OK == rw_world_set_attack_timer(b,1,0));
    CHECK(before == world_hash(a) && before == world_hash(b));
    CHECK(RW_OK == rw_world_set_unload_rules(a,1,&(rw_unload_rules){.angle=180}));
    CHECK(before != world_hash(a));
    CHECK(RW_OK == rw_world_set_unload_rules(a,1,&(rw_unload_rules){.angle=180,.move_distance=70}));
    CHECK(before == world_hash(a));
    CHECK(RW_OK == rw_world_set_attachment_unload_position(a,1,(uint32_t[]){0,1},2));
    CHECK(before != world_hash(a));
    CHECK(RW_OK == rw_world_set_attachment_unload_position(a,1,(uint32_t[]){0,0},2));
    CHECK(before == world_hash(a));
    rw_transport_rules rules={.capacity=3,.slots_needed=1,.accepted_tag_count=1};
    CHECK(RW_OK == rw_world_set_transport_rules(a,1,&rules,(uint32_t[]){17}));
    uint64_t configured=world_hash(a);
    CHECK(configured != before);
    uint32_t loaded=99;
    CHECK(RW_OK == rw_world_try_load_cargo(a,1,2,0,&loaded) && !loaded);
    CHECK(configured == world_hash(a));
    CHECK(RW_OK == rw_world_set_transport_rules(a,1,&rules,(uint32_t[]){18}));
    CHECK(configured != world_hash(a));
    CHECK(RW_OK == rw_world_set_transport_rules(a,1,&(rw_transport_rules){.slots_needed=1},NULL));
    CHECK(before == world_hash(a));
    int16_t groups[64];
    CHECK(RW_OK == rw_world_get_groups(a,RW_MOVE_LAND,groups,64));
    CHECK(before == world_hash(a)); /* 只读预热不改变逻辑状态。 */
    CHECK(RW_OK == rw_world_set_paid_build_progress(a,2,.75f));
    CHECK(before != world_hash(a));
    CHECK(RW_OK == rw_world_set_paid_build_progress(a,2,1));
    CHECK(before == world_hash(a));
    CHECK(RW_OK == rw_world_set_attachment_build(a,1,(uint32_t[]){0,1},2));
    CHECK(before != world_hash(a));
    CHECK(RW_OK == rw_world_set_attachment_build(a,1,(uint32_t[]){1,1},2));
    CHECK(before == world_hash(a)); /* 显式全开与默认值等价。 */
    CHECK(RW_OK == rw_world_set_attachment_keep_team(a,1,(uint32_t[]){1,0},2));
    CHECK(before != world_hash(a));
    CHECK(RW_OK == rw_world_set_attachment_keep_team(a,1,(uint32_t[]){0,0},2));
    CHECK(before == world_hash(a));
    CHECK(RW_INVALID == rw_world_attach_created(a,1,(uint32_t[]){2,2},2));
    CHECK(before == world_hash(a));
    CHECK(RW_OK == rw_world_set_cargo(a,1,(uint32_t[]){3,2},2));
    CHECK(before != world_hash(a));
    CHECK(RW_OK == rw_world_set_cargo(a,1,(uint32_t[]){2,3},2));
    CHECK(before == world_hash(a));
    rw_turret_state turret={.motion={.angle=35,.angular_velocity=-2,.turn_speed=3,
        .turn_acceleration=.25f,.turn_deceleration=.5f},.mount_x=4,.mount_y=-6};
    CHECK(RW_OK == rw_world_set_turrets(a,1,&turret,1));
    CHECK(before != world_hash(a));
    turret.mount_x=99; /* setter 必须拥有副本，不保留调用方内存。 */
    rw_turret_state actual_turret={0};
    uint32_t turret_count=0;
    CHECK(RW_OK == rw_world_get_turrets(a,1,&actual_turret,1,&turret_count));
    CHECK(turret_count==1 && actual_turret.mount_x==4 && actual_turret.mount_y==-6);
    rw_turret_state sentinel_turret={.mount_x=123};
    CHECK(RW_CAPACITY == rw_world_get_turrets(a,1,&sentinel_turret,0,&turret_count));
    CHECK(turret_count==1 && sentinel_turret.mount_x==123);
    CHECK(RW_INVALID == rw_world_set_turrets(a,1,&(rw_turret_state){.mount_y=NAN},1));
    CHECK(before != world_hash(a));
    CHECK(RW_OK == rw_world_set_turrets(b,1,&(rw_turret_state){
        .motion={.angle=35,.angular_velocity=-2,.turn_speed=3,.turn_acceleration=.25f,.turn_deceleration=.5f},
        .mount_x=4,.mount_y=-6},1));
    CHECK(world_hash(a)==world_hash(b));
    CHECK(RW_OK == rw_world_set_turrets(a,1,NULL,0));
    CHECK(RW_OK == rw_world_set_turrets(b,1,NULL,0));
    CHECK(before==world_hash(a) && empty_hash!=world_hash(a));
    rw_attachment_transform transforms[2]={{0},{.height=5}};
    CHECK(RW_OK == rw_world_set_attachment_transforms(a,1,transforms,2));
    CHECK(before != world_hash(a)); /* 尚未使用的槽配置也影响后续挂载。 */
    CHECK(RW_OK == rw_world_set_attachment_transforms(b,1,transforms,2));
    CHECK(world_hash(a) == world_hash(b));
    for (unsigned copy=0;copy<2;++copy) {
        rw_world *w=copy ? b:a;
        CHECK(RW_OK == rw_world_attach(w,1,2,1));
        CHECK(RW_OK == rw_world_detach(w,2));
    }
    CHECK(world_hash(a) == world_hash(b));
    rw_event_listener listener={RW_EVENT_NEW_MESSAGE,RW_EVENT_ADD_ENERGY,0,RW_MESSAGE_NONE,3};
    rw_event_state events={1,0,1};
    CHECK(RW_OK == rw_world_set_events(a,1,&events,&listener));
    CHECK(RW_OK == rw_world_set_events(b,1,&events,&listener));
    before=world_hash(a);
    CHECK(RW_OK == rw_world_emit_event(a,1,RW_EVENT_NEW_MESSAGE,3));
    CHECK(before != world_hash(a));
    CHECK(RW_OK == rw_world_emit_event(b,1,RW_EVENT_NEW_MESSAGE,3));
    CHECK(world_hash(a) == world_hash(b));
    CHECK(RW_OK == rw_world_process_events(a));
    CHECK(world_hash(a) != world_hash(b));
    CHECK(RW_OK == rw_world_process_events(b));
    CHECK(world_hash(a) == world_hash(b));
    rw_path_request request={.start={1,1},.end={6,6},.movement_type=RW_MOVE_LAND};
    rw_path_job *job_a=NULL,*job_b=NULL;
    before=world_hash(a);
    CHECK(RW_OK == rw_world_queue_path(a,&request,RW_PATH_LOCKSTEP,&job_a));
    CHECK(before != world_hash(a));
    CHECK(RW_OK == rw_world_queue_path(b,&request,RW_PATH_LOCKSTEP,&job_b));
    CHECK(world_hash(a) == world_hash(b));
    CHECK(RW_OK == rw_world_step(a,1));
    CHECK(world_hash(a) != world_hash(b));
    CHECK(RW_OK == rw_world_step(b,1));
    CHECK(world_hash(a) == world_hash(b));
    rw_path_job_destroy(job_a); rw_path_job_destroy(job_b);
    CHECK(world_hash(a) == world_hash(b));
    /* 已移除但仍由货舱引用的对象也必须参与状态校验。 */
    CHECK(RW_OK == rw_world_remove(a,3));
    CHECK(RW_OK == rw_world_remove(b,3));
    before=world_hash(a);
    CHECK(RW_OK == rw_world_set_height(a,3,8));
    CHECK(before != world_hash(a));
    CHECK(RW_OK == rw_world_set_height(b,3,8));
    CHECK(world_hash(a) == world_hash(b));
    cells[0].terrain=-1;
    CHECK(RW_OK == rw_world_set_cost_layer(a,RW_MOVE_LAND,cells,64));
    CHECK(world_hash(a) != world_hash(b));
    rw_world_destroy(a); rw_world_destroy(b);
    CHECK(RW_OK == rw_world_create(&cfg,&a));
    CHECK(RW_OK == rw_world_create(&cfg,&b));
    rw_unit_state first=unit(1,30),second=unit(2,60);
    CHECK(RW_OK == rw_world_add(a,&first) && RW_OK == rw_world_add(a,&second));
    CHECK(RW_OK == rw_world_add(b,&second) && RW_OK == rw_world_add(b,&first));
    CHECK(world_hash(a) != world_hash(b)); /* 更新顺序属于模拟状态。 */

    /* 先搜索再位移，帧末事件失败须同时回滚新入桶、两个计时和目标。 */
    first.flags|=RW_UNIT_AUTO_TARGET;
    first.motion.heading=180;
    first.motion.throttle=1;
    second.team=31;
    CHECK(RW_OK == rw_world_set(a,&first));
    CHECK(RW_OK == rw_world_set(a,&second));
    profile=(rw_target_profile){.attack_range=30,.hostile_teams=UINT32_C(1)<<31,
        .flags=RW_TARGET_ATTACK_ENABLED|RW_TARGET_SEARCH_ENABLED|RW_TARGET_RANGE_LIMITED|RW_TARGET_TEAM_MASK};
    CHECK(RW_OK == rw_world_set_target_profile(a,1,&profile));
    CHECK(RW_OK == rw_world_set_health(a,1,&(rw_health_state){.health=100,.max_health=100,.build_progress=1}));
    CHECK(RW_OK == rw_world_enable_lifecycle(a,1,RW_DEATH_KEEP_WRECK,1));
    events.energy=listener.energy_add=FLT_MAX;
    CHECK(RW_OK == rw_world_set_events(a,1,&events,&listener));
    CHECK(RW_OK == rw_world_emit_event(a,1,RW_EVENT_NEW_MESSAGE,2));
    before=world_hash(a);
    CHECK(RW_INVALID == rw_world_step(a,1));
    CHECK(before == world_hash(a));
    events.energy=0;
    CHECK(RW_OK == rw_world_set_events(a,1,&events,&listener));
    CHECK(RW_OK == rw_world_step(a,1));
    rw_target_state selected;
    CHECK(RW_OK == rw_world_get_targets(a,1,&selected,NULL,0) && selected.attack_target_id==2);
    CHECK(RW_OK == rw_world_get_attack_timer(a,1,&attack_timer) && attack_timer==20);
    CHECK(RW_OK == rw_world_step(a,1));
    CHECK(RW_OK == rw_world_get_targets(a,1,&selected,NULL,0) && selected.attack_target_id==0);
    rw_world_destroy(a); rw_world_destroy(b);
}

int main(void) {
    state_hash_contract();
    economy_contract();
    upgrade_contract();
    production_contract();
    repair_contract();
    repair_queue_contract();
    placement_contract();
    placement_115_contract();
    upgrade_115_contract();
    extractor_conversion_contract();
    reclaim_contract();
    rw_world_config cfg = {.capacity=2, .map_width=128, .map_height=128, .tile_width=20,
                           .tile_height=20, .tick=INT32_MAX};
    rw_world *world = NULL;
    CHECK(rw_world_create(NULL, &world) == RW_INVALID && world == NULL);
    CHECK(rw_world_create(&cfg, &world) == RW_OK);
    CHECK(rw_unit_state_size() == sizeof(rw_unit_state));
    CHECK(rw_collision_state_size() == sizeof(rw_collision_state));
    rw_unit_state a=unit(1,0), b=unit(2,12), read_a, read_b;
    rw_collision_state collision_a, collision_b;
    uint32_t hash_lo_before, hash_hi_before, hash_lo_after, hash_hi_after;
    CHECK(rw_world_add(world,&a) == RW_OK && rw_world_add(world,&b) == RW_OK);
    CHECK(rw_world_add(world,&a) == RW_INVALID);
    rw_unit_state extra=unit(3,24);
    CHECK(rw_world_add(world,&extra) == RW_CAPACITY);
    CHECK(rw_world_collide(world,1,0,17) == RW_OK);
    CHECK(rw_world_get(world,1,&read_a,&collision_a) == RW_OK);
    CHECK(rw_world_get(world,2,&read_b,&collision_b) == RW_OK);
    CHECK(rw_float_bits(read_a.motion.push_x) == 0xc013fb9eu);
    CHECK(rw_float_bits(read_b.motion.push_x) == 0x4013fb9eu);
    CHECK(collision_a.neighbors.count == 1 && collision_a.neighbors.ids[0] == 2);
    CHECK(collision_b.neighbors.count == 0 && read_b.last_contact == 1);
    CHECK(read_a.next_query_ms == 250 && read_b.next_query_ms == 251);
    CHECK(read_a.collision_dirty == 1 && read_b.collision_dirty == 0);
    CHECK(rw_world_remove(world,2) == RW_OK);
    CHECK(rw_world_get(world,2,&read_b,&collision_b) == RW_NOT_FOUND);
    CHECK(rw_world_count(world) == 1);
    CHECK(rw_world_add(world,&extra) == RW_OK); /* 旧对象仍被候选引用，必须扩存而不能覆盖。 */
    CHECK(rw_world_collide(world,1,1,18) == RW_OK);
    CHECK(rw_world_get(world,1,&read_a,&collision_a) == RW_OK);
    CHECK(read_a.last_contact == 2 && read_a.last_contact_tick == 18);
    CHECK(collision_a.neighbors.ids[0] == 2);
    CHECK(rw_world_remove(world,1) == RW_OK && rw_world_remove(world,3) == RW_OK);
    for (uint32_t id=100;id<1100;++id) {
        a=unit(id,0);
        CHECK(rw_world_add(world,&a) == RW_OK);
        CHECK(rw_world_remove(world,id) == RW_OK);
    }
    a=unit(2000,0); b=unit(2001,1000000);
    a.motion.throttle=1; b.motion.throttle=1;
    CHECK(rw_world_add(world,&a) == RW_OK && rw_world_add(world,&b) == RW_OK);
    CHECK(rw_world_get(world,a.id,&read_a,&collision_a) == RW_OK);
    rw_unit_state before=read_a;
    rw_collision_state collision_before=collision_a;
    CHECK(rw_world_state_hash(world,&hash_lo_before,&hash_hi_before) == RW_OK);
    CHECK(rw_world_step(world,1) == RW_INVALID); /* 后面的单位失败，也不能提交前面的移动。 */
    CHECK(rw_world_state_hash(world,&hash_lo_after,&hash_hi_after) == RW_OK &&
          hash_lo_before == hash_lo_after && hash_hi_before == hash_hi_after);
    CHECK(rw_world_get(world,a.id,&read_a,&collision_a) == RW_OK);
    CHECK(memcmp(&before,&read_a,sizeof(before)) == 0);
    CHECK(memcmp(&collision_before,&collision_a,sizeof(collision_a)) == 0);
    int32_t time=0,tick=0;
    CHECK(rw_world_clock(world,&time,&tick) == RW_OK && time == 1 && tick == 18);
    CHECK(rw_world_step(world,NAN) == RW_INVALID);
    CHECK(fesetround(FE_DOWNWARD) == 0);
    CHECK(rw_world_step(world,1) == RW_FLOAT_ENV);
    CHECK(fesetround(FE_TONEAREST) == 0);
    a.flags ^= RW_UNIT_MOBILE;
    CHECK(rw_world_set(world,&a) == RW_INVALID);
    CHECK(rw_world_remove(world,b.id) == RW_OK);
    CHECK(rw_world_collide(world,0,INT32_MAX-10,INT32_MAX) == RW_OK);
    CHECK(rw_world_step(world,1) == RW_OK);
    CHECK(rw_world_clock(world,&time,&tick) == RW_OK && time == INT32_MAX && tick == INT32_MIN);
    rw_world_destroy(world);
    cfg.capacity=1;
    CHECK(rw_world_create(&cfg,&world) == RW_OK);
    CHECK(rw_world_state_hash_version() == RW_WORLD_STATE_HASH_VERSION);
    CHECK(rw_world_state_hash(world,&hash_lo_before,&hash_hi_before) == RW_OK &&
          rw_world_state_hash(world,&hash_lo_after,&hash_hi_after) == RW_OK &&
          hash_lo_before == hash_lo_after && hash_hi_before == hash_hi_after);
    CHECK(rw_world_state_hash(world,&hash_lo_before,&hash_lo_before) == RW_INVALID);
    a=unit(1,1000000); a.motion.throttle=1; a.flags|=RW_UNIT_ATTACHED;
    CHECK(rw_world_add(world,&a) == RW_OK);
    CHECK(rw_world_state_hash(world,&hash_lo_before,&hash_hi_before) == RW_OK);
    a.motion.push_x = -0.0f;
    CHECK(rw_world_set(world,&a) == RW_OK);
    CHECK(rw_world_state_hash(world,&hash_lo_after,&hash_hi_after) == RW_OK &&
          (hash_lo_before != hash_lo_after || hash_hi_before != hash_hi_after));
    a.motion.push_x = 0.0f;
    CHECK(rw_world_set(world,&a) == RW_OK);
    CHECK(rw_world_state_hash(world,&hash_lo_after,&hash_hi_after) == RW_OK &&
          hash_lo_before == hash_lo_after && hash_hi_before == hash_hi_after);
    CHECK(rw_world_step(world,1) == RW_OK);
    CHECK(rw_world_get(world,1,&read_a,&collision_a) == RW_OK && read_a.motion.x == 1000000);
    CHECK(rw_world_remove(world,1) == RW_OK);
    b=unit(2,0); b.last_contact=1;
    CHECK(rw_world_add(world,&b) == RW_OK);
    CHECK(rw_world_remove(world,2) == RW_OK);
    CHECK(rw_world_add(world,&a) == RW_INVALID); /* 新增单位的引用也必须参与上次回收。 */
    rw_world_destroy(world);
    rw_world_destroy(NULL);
    puts("C world contract checks passed");
    return 0;
}
