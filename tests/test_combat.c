#include "rw_combat.h"
#include <fenv.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr,"%d: %s\n",__LINE__,#expr); return 1; } } while (0)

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

int main(void) {
    CHECK(sizeof(rw_health_state)==44 && sizeof(rw_damage_factors)==12 && sizeof(rw_damage_result)==8);
    CHECK(44 == rw_health_state_size() && 12 == rw_damage_factors_size() && 8 == rw_damage_result_size());
    CHECK(!damage() && !repair());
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
