#include "rw_combat.h"
#include "rw_internal.h"

_Static_assert(sizeof(rw_health_state)==44,"health ABI layout");
_Static_assert(sizeof(rw_damage_factors)==12,"damage factors ABI layout");
_Static_assert(sizeof(rw_damage_result)==8,"damage result ABI layout");
_Static_assert(sizeof(rw_target_state)==12,"target state ABI layout");

uint32_t rw_health_state_size(void) { return (uint32_t)sizeof(rw_health_state); }
uint32_t rw_damage_factors_size(void) { return (uint32_t)sizeof(rw_damage_factors); }
uint32_t rw_damage_result_size(void) { return (uint32_t)sizeof(rw_damage_result); }
uint32_t rw_target_state_size(void) { return (uint32_t)sizeof(rw_target_state); }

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
