#ifndef RW_COMBAT_H
#define RW_COMBAT_H
#include "rw_engine.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 基础单位受击方法的状态视图；死亡清理仍由所属世界执行。 */
typedef struct rw_health_state {
    float health, max_health, shield, max_shield;
    float shield_hit, shield_disabled, health_delta, build_progress;
    int32_t last_damage_ms;
    uint32_t last_attacker_id, dead;
} rw_health_state;

typedef struct rw_damage_factors {
    float shield, shield_absorption, health;
} rw_damage_factors;

typedef struct rw_damage_result {
    float remaining;
    uint32_t death_requested;
} rw_damage_result;

RW_API uint32_t rw_health_state_size(void);
RW_API uint32_t rw_damage_factors_size(void);
RW_API uint32_t rw_damage_result_size(void);

/* 执行基础受击计算并报告原版死亡回调是否应触发，不执行队伍/脚本/世界清理。
 * factors 为 NULL 时三个倍率均为 1；错误时所有输入/输出保持原状。 */
RW_API int32_t rw_health_damage(rw_health_state *state, float amount, const rw_damage_factors *factors,
                                uint32_t attacker_id, int32_t time_ms, rw_damage_result *result);
/* 执行基础修复计算；amount 非负，倍率可有符号；不触发受击计时或死亡回调。 */
RW_API int32_t rw_health_repair(rw_health_state *state, float amount, const rw_damage_factors *factors);

#ifdef __cplusplus
}
#endif
#endif
