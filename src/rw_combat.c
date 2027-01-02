#include "rw_combat.h"
#include "rw_internal.h"

_Static_assert(sizeof(rw_health_state)==44,"health ABI layout");
_Static_assert(sizeof(rw_damage_factors)==12,"damage factors ABI layout");
_Static_assert(sizeof(rw_damage_result)==8,"damage result ABI layout");
_Static_assert(sizeof(rw_target_state)==12,"target state ABI layout");
_Static_assert(sizeof(rw_target_profile)==24 && _Alignof(rw_target_profile)==4,"target profile ABI layout");
_Static_assert(sizeof(rw_turret_motion)==20 && _Alignof(rw_turret_motion)==4,"turret motion ABI layout");
_Static_assert(sizeof(rw_turret_state)==28 && _Alignof(rw_turret_state)==4,"turret state ABI layout");
_Static_assert(sizeof(rw_turret_runtime)==52 && _Alignof(rw_turret_runtime)==4,"turret runtime ABI layout");
_Static_assert(sizeof(rw_weapon_state)==40,"weapon ABI layout");
_Static_assert(sizeof(rw_combat_stats)==16,"combat stats ABI layout");
_Static_assert(sizeof(rw_projectile_state)==52,"projectile ABI layout");
_Static_assert(sizeof(rw_projectile_flight)==32,"projectile flight ABI layout");
_Static_assert(sizeof(rw_weapon_ammo)==52,"weapon ammo ABI layout");
_Static_assert(sizeof(rw_weapon_area)==20,"weapon area ABI layout");
_Static_assert(sizeof(rw_projectile_area)==44,"projectile area ABI layout");

uint32_t rw_health_state_size(void) { return (uint32_t)sizeof(rw_health_state); }
uint32_t rw_damage_factors_size(void) { return (uint32_t)sizeof(rw_damage_factors); }
uint32_t rw_damage_result_size(void) { return (uint32_t)sizeof(rw_damage_result); }
uint32_t rw_target_state_size(void) { return (uint32_t)sizeof(rw_target_state); }
uint32_t rw_target_profile_size(void) { return (uint32_t)sizeof(rw_target_profile); }
uint32_t rw_turret_motion_size(void) { return (uint32_t)sizeof(rw_turret_motion); }
uint32_t rw_turret_state_size(void) { return (uint32_t)sizeof(rw_turret_state); }
uint32_t rw_turret_runtime_size(void) { return (uint32_t)sizeof(rw_turret_runtime); }
uint32_t rw_weapon_state_size(void) { return (uint32_t)sizeof(rw_weapon_state); }
uint32_t rw_combat_stats_size(void) { return (uint32_t)sizeof(rw_combat_stats); }
uint32_t rw_projectile_state_size(void) { return (uint32_t)sizeof(rw_projectile_state); }
uint32_t rw_projectile_flight_size(void) { return (uint32_t)sizeof(rw_projectile_flight); }
uint32_t rw_weapon_ammo_size(void) { return (uint32_t)sizeof(rw_weapon_ammo); }
uint32_t rw_weapon_area_size(void) { return (uint32_t)sizeof(rw_weapon_area); }
uint32_t rw_projectile_area_size(void) { return (uint32_t)sizeof(rw_projectile_area); }

int rw_valid_weapon(const rw_weapon_state *weapon) {
    const float values[]={weapon->warmup,weapon->warmup_delay,weapon->warmup_decay,weapon->reload_extra,
        weapon->barrel_length,weapon->spread,weapon->projectile_speed,weapon->projectile_lifetime,weapon->damage};
    for (size_t i=0; i<sizeof(values)/sizeof(values[0]); ++i)
        if (!rw_finite_game_value(values[i])) return 0;
    return !(weapon->flags & ~(uint32_t)(RW_WEAPON_ENABLED|RW_WEAPON_CONTINUOUS_WARMUP|RW_WEAPON_ALTERNATE)) &&
        weapon->warmup>=0 && weapon->warmup_delay>=0 && weapon->warmup_decay>=0 && weapon->spread>=0 &&
        weapon->projectile_speed>=0 && weapon->projectile_lifetime>=0;
}

int rw_valid_ammo(const rw_weapon_ammo *ammo) {
    const rw_projectile_flight *flight=&ammo->flight;
    const float values[]={ammo->speed,ammo->lifetime,ammo->damage,flight->target_speed,flight->acceleration,
        flight->move_height,flight->peak_height,flight->vertical_speed,flight->retarget_radius,flight->retarget_lead};
    for (size_t i=0;i<sizeof(values)/sizeof(values[0]);++i)
        if (!rw_finite_game_value(values[i])) return 0;
    return !(ammo->flags&~(uint32_t)(RW_AMMO_ENABLED|RW_AMMO_FROM_CENTER|RW_AMMO_NO_AIM_OFFSET)) &&
        !(flight->flags&~(uint32_t)(RW_FLIGHT_BALLISTIC|RW_FLIGHT_RETARGET)) &&
        ammo->speed>=0 && ammo->lifetime>=0 && flight->acceleration>=0 && flight->retarget_radius>=0;
}

int rw_valid_weapon_area(const rw_weapon_area *area) {
    const uint32_t teams=RW_AREA_FRIENDLY_FIRE|RW_AREA_NON_HOSTILE_ONLY;
    const uint32_t layers=RW_AREA_AIR_AND_GROUND|RW_AREA_GROUND_ONLY;
    const uint32_t allowed=teams|layers|RW_AREA_UNDERWATER|RW_AREA_EDGE_DISTANCE|RW_AREA_NO_FALLOFF|
        RW_AREA_DELAYED|RW_AREA_ON_EXPIRY|RW_AREA_INSTANT;
    return !(area->flags&~allowed) && (area->flags&teams)!=teams && (area->flags&layers)!=layers &&
        rw_finite_game_value(area->damage) && rw_finite_game_value(area->radius) && area->radius>=0 &&
        rw_finite_game_value(area->minimum_radius) && area->minimum_radius>=0 &&
        rw_finite_game_value(area->duration) && area->duration>=0;
}

int32_t rw_projectile_move(rw_projectile_state *p, rw_projectile_flight *flight, const rw_unit_state *target,
                           float height, float shield, int building, int instant, float delta, int *hit) {
    float x=target->motion.x+p->aim_x, y=target->motion.y+p->aim_y;
    float distance=rw_distance_sq(p->x,p->y,x,y);
    float step=p->speed*delta;
    p->lifetime=rw_approach_zero(p->lifetime,delta);
    p->heading=rw_bearing(p->x,p->y,x,y);
    p->age+=delta;
    if (instant) {
        *hit=1;
        return isfinite(p->age) ? RW_OK : RW_INVALID;
    }
    int ballistic=(flight->flags&RW_FLIGHT_BALLISTIC)!=0;
    int moving=!ballistic || p->height>flight->move_height || (flight->flags&RW_FLIGHT_AT_PEAK);
    if (moving) {
        /* 命中判断读取移动前的距离，只有本步越过目标时才将距离置零。 */
        if (distance<step*step) {
            step=rw_sqrt(distance);
            distance=0.0f;
        }
        p->x+=rw_cos_deg(p->heading)*step;
        p->y+=rw_sin_deg(p->heading)*step;
    }
    float dz=height-p->height;
    if (ballistic) {
        /* 抛射弹保留升降前的高度差用于命中。到顶当帧只切换状态，近于 20 才俯冲。 */
        int use_speed=flight->vertical_speed<0.0f;
        float rise=(use_speed ? p->speed : flight->vertical_speed)*delta;
        moving|=use_speed;
        if (!(flight->flags&RW_FLIGHT_AT_PEAK)) {
            p->height=rw_approach(p->height,flight->peak_height,rise);
            if (p->height>=flight->peak_height) flight->flags|=RW_FLIGHT_AT_PEAK;
        } else if (distance<400.0f) p->height=rw_approach(p->height,height,rise);
    } else if (dz!=0.0f) {
        float limit=p->speed*delta;
        if ((double)distance>0.1) {
            float vertical=rw_abs(dz)/rw_sqrt(distance)*p->speed*delta;
            limit=rw_clamp(vertical,-limit,limit);
        }
        p->height+=rw_clamp(dz,-limit,limit);
        dz=height-p->height;
    }
    if (moving && flight->target_speed>0.0f)
        p->speed=rw_approach(p->speed,flight->target_speed,flight->acceleration*delta);
    float radius=6.0f;
    if (building && target->radius*0.8f>radius) radius=target->radius*0.8f;
    if (shield>10.0f+p->damage) radius=target->radius*1.1f;
    *hit=distance<radius*radius && rw_abs(dz)<3.0f;
    return rw_finite_game_value(p->x) && rw_finite_game_value(p->y) && rw_finite_game_value(p->height) &&
        isfinite(p->age) ? RW_OK : RW_INVALID;
}

int rw_valid_turret_motion(const rw_turret_motion *s) {
    return s && rw_finite_game_value(s->angle) && rw_finite_game_value(s->angular_velocity) &&
        rw_finite_game_value(s->turn_speed) && s->turn_speed>=0 &&
        rw_finite_game_value(s->turn_acceleration) && rw_finite_game_value(s->turn_deceleration);
}

int32_t rw_turret_turn(rw_turret_motion *state, float target, float delta, float *remaining_angle) {
    if (!rw_valid_turret_motion(state) || !remaining_angle || !rw_finite_game_value(target) ||
        !rw_finite_game_value(delta) || delta<0 ||
        rw_ranges_overlap(state,sizeof(*state),remaining_angle,sizeof(*remaining_angle))) return RW_INVALID;
    if (rw_check_float_environment()!=RW_OK) return RW_FLOAT_ENV;
    rw_turret_motion s=*state;
    float remaining=rw_angle_delta(s.angle,target,360.0f);
    if (remaining!=0) {
        float change;
        if (s.turn_acceleration<=0) {
            change=rw_angle_delta(s.angle,target,s.turn_speed*delta);
        } else {
            float direction=remaining>0 ? 1.0f : -1.0f;
            float braking=rw_abs(s.angular_velocity)/s.turn_deceleration;
            /* 逆向角速度先加速反转，不能套用车体的单一加减速规则。 */
            if (rw_abs(remaining)<braking && (remaining>0)==(s.angular_velocity>0))
                s.angular_velocity=rw_approach(s.angular_velocity,direction*s.turn_deceleration,
                                               s.turn_deceleration*delta);
            else
                s.angular_velocity=rw_approach(s.angular_velocity,direction*s.turn_speed,
                                               s.turn_acceleration*delta);
            change=s.angular_velocity*delta;
            if (rw_abs(change)>rw_abs(remaining)) {
                s.angular_velocity=0;
                change=remaining;
            }
        }
        s.angle+=change;
        remaining-=change;
    }
    if (!rw_valid_turret_motion(&s)) return RW_INVALID;
    *state=s;
    *remaining_angle=remaining;
    return RW_OK;
}

int rw_valid_health(const rw_health_state *s) {
    return s && s->dead<=1 && rw_finite_game_value(s->health) && rw_finite_game_value(s->max_health) &&
        rw_finite_game_value(s->shield) && rw_finite_game_value(s->max_shield) &&
        rw_finite_game_value(s->shield_hit) && rw_finite_game_value(s->shield_disabled) &&
        rw_finite_game_value(s->health_delta) && rw_finite_game_value(s->build_progress);
}

static int valid_factors(const rw_damage_factors *f) {
    return !f || (rw_finite_game_value(f->shield) && rw_finite_game_value(f->shield_absorption) &&
                  rw_finite_game_value(f->health));
}

int32_t rw_health_damage(rw_health_state *state, float amount, const rw_damage_factors *factors,
                          uint32_t attacker_id, int32_t time_ms, rw_damage_result *result) {
    if (!rw_valid_health(state) || !result || !rw_finite_game_value(amount) || !valid_factors(factors) ||
        rw_ranges_overlap(state,sizeof(*state),result,sizeof(*result)) ||
        (factors && (rw_ranges_overlap(state,sizeof(*state),factors,sizeof(*factors)) ||
                     rw_ranges_overlap(result,sizeof(*result),factors,sizeof(*factors))))) return RW_INVALID;
    if (rw_check_float_environment()!=RW_OK) return RW_FLOAT_ENV;
    rw_health_state s=*state;
    rw_damage_factors f=factors ? *factors : (rw_damage_factors){1,1,1};
    if (s.build_progress<1) amount*=1.75f;
    if (s.shield_disabled==0 && s.shield>0) {
        float shield_damage=amount*f.shield;
        if (s.shield<shield_damage) {
            amount-=s.shield*f.shield_absorption;
            s.shield_hit+=s.shield;
            s.shield=0;
        } else {
            s.shield-=shield_damage;
            s.shield_hit+=shield_damage;
            /* 未溢出按原始伤害扣吸收量，不按已乘护盾倍率的伤害扣除。 */
            amount-=amount*f.shield_absorption;
        }
    }
    if (amount>0) {
        float health_damage=amount*f.health;
        if (s.health<health_damage) {
            amount-=s.health;
            s.health=0;
            s.health_delta+=s.health;
        } else {
            s.health-=health_damage;
            amount-=health_damage;
            s.health_delta-=health_damage;
        }
    }
    s.last_damage_ms=time_ms;
    s.last_attacker_id=attacker_id;
    if (!rw_valid_health(&s) || !isfinite(amount)) return RW_INVALID;
    *result=(rw_damage_result){amount,!s.dead && s.health<=0};
    *state=s;
    return RW_OK;
}

int32_t rw_health_repair(rw_health_state *state, float amount, const rw_damage_factors *factors) {
    if (!rw_valid_health(state) || !rw_finite_game_value(amount) || amount<0 || !valid_factors(factors) ||
        (factors && rw_ranges_overlap(state,sizeof(*state),factors,sizeof(*factors)))) return RW_INVALID;
    if (rw_check_float_environment()!=RW_OK) return RW_FLOAT_ENV;
    rw_health_state s=*state;
    rw_damage_factors f=factors ? *factors : (rw_damage_factors){1,1,1};
    if (s.shield<s.max_shield) {
        float missing=s.max_shield-s.shield, shield_repair=amount*f.shield;
        if (missing>shield_repair) s.shield+=shield_repair;
        else s.shield=s.max_shield;
        /* 即使护盾已达上限，原版仍扣完整倍率值。 */
        amount-=shield_repair*f.shield_absorption;
    }
    if (amount>0 && s.health<s.max_health) {
        float missing=s.max_health-s.health, health_repair=amount*f.health;
        if (missing>health_repair) s.health+=health_repair;
        else s.health=s.max_health;
    }
    if (!rw_valid_health(&s)) return RW_INVALID;
    *state=s;
    return RW_OK;
}
