#ifndef RW_COMBAT_H
#define RW_COMBAT_H
#include "rw_engine.h"
#include "rw_world.h"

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

/* 保留实际炮塔数与已分配槽位数的区别：死亡只清实际炮塔范围内的引用。 */
typedef struct rw_target_state {
    uint32_t attack_target_id, turret_count, stored_turret_count;
} rw_target_state;

/** 宿主映射单位类别和敌对关系。类别按位相交，双方均为零时通配。
 * hostile_teams 的位号为队伍 ID 0..31，仅在 RW_TARGET_TEAM_MASK 下生效。
 * attack_range 是基础武器射程，搜索范围另计攻击模式加成。 */
typedef struct rw_target_profile {
    uint32_t attack_classes, target_classes, hostile_teams, flags;
    float attack_range;
    uint32_t attack_mode;
} rw_target_profile;

enum rw_target_profile_flags {
    RW_TARGET_ATTACK_ENABLED = 1u,
    RW_TARGET_SEARCH_ENABLED = 2u,
    RW_TARGET_RANGE_LIMITED = 4u,
    RW_TARGET_UNTARGETABLE = 8u,
    RW_TARGET_TEAM_MASK = 16u
};

/** 普通单位攻击模式。零值与原版默认 onlyInRange 对应。 */
enum rw_attack_mode {
    RW_ATTACK_ONLY_IN_RANGE = 0,
    RW_ATTACK_OUT_OF_RANGE = 1,
    RW_ATTACK_RETURN_FIRE = 2,
    RW_ATTACK_HOLD_FIRE = 3,
    RW_ATTACK_GUARD_AREA = 4,
    RW_ATTACK_AGGRESSIVE = 5
};

/* 炮塔角度直接累加；加速度非正时选择原版恒速转向。 */
typedef struct rw_turret_motion {
    float angle, angular_velocity, turn_speed, turn_acceleration, turn_deceleration;
} rw_turret_motion;

/* 挂点使用单位局部 XY；角度与 rw_turret_motion.angle 均为世界角度。 */
typedef struct rw_turret_state {
    rw_turret_motion motion;
    float mount_x, mount_y;
} rw_turret_state;

/** 逐槽状态与普通炮塔的类型参数。负锁定计时阻止瞄准，正值只延迟回正。
 * idle_offset 相对车体角，aim_x/y 是目标的世界坐标偏移。linked_turret 为从零开始的
 * 独立主槽索引，-1 表示自身独立。后坐距离为零时忽略两段行程时间。 */
typedef struct rw_turret_runtime {
    float previous_angle, lock_timer, reload_timer;
    float idle_offset, aim_x, aim_y, aim_tolerance;
    float reload_delay, recoil_distance, recoil_out, recoil_return;
    int32_t linked_turret;
    uint32_t flags;
} rw_turret_runtime;

enum rw_turret_flags {
    RW_TURRET_RETURN_TO_IDLE = 1u,
    RW_TURRET_ALIGNED = 2u
};

RW_API uint32_t rw_health_state_size(void);
RW_API uint32_t rw_damage_factors_size(void);
RW_API uint32_t rw_damage_result_size(void);
RW_API uint32_t rw_target_state_size(void);
RW_API uint32_t rw_target_profile_size(void);
RW_API uint32_t rw_turret_motion_size(void);
RW_API uint32_t rw_turret_state_size(void);
RW_API uint32_t rw_turret_runtime_size(void);

/* 执行一次炮塔转向并返回更新后的剩余角差，不推进锁定、装填或目标资格。
 * turn_speed、delta 非负；减速度可有符号。错误时状态和输出保持原状。 */
RW_API int32_t rw_turret_turn(rw_turret_motion *state, float target, float delta,
                             float *remaining_angle);

/* 执行基础受击计算并报告原版死亡回调是否应触发，不执行队伍/脚本/世界清理。
 * factors 为 NULL 时三个倍率均为 1；错误时所有输入/输出保持原状。 */
RW_API int32_t rw_health_damage(rw_health_state *state, float amount, const rw_damage_factors *factors,
                                uint32_t attacker_id, int32_t time_ms, rw_damage_result *result);
/* 执行基础修复计算；amount 非负，倍率可有符号；不触发受击计时或死亡回调。 */
RW_API int32_t rw_health_repair(rw_health_state *state, float amount, const rw_damage_factors *factors);

/* 装入/读取世界持有的生命值。装入时同步 DEAD/ACTIVE 视图，不执行死亡或建造事件。
 * 非零攻击者 ID 必须对应世界保留的对象；未装入生命值的单位返回 RW_NOT_FOUND。 */
RW_API int32_t rw_world_set_health(rw_world *world, uint32_t id, const rw_health_state *state);
RW_API int32_t rw_world_get_health(const rw_world *world, uint32_t id, rw_health_state *state);
/* 使用世界时钟执行基础方法，仍只报告死亡请求；完整命中/生命周期入口另行处理。 */
RW_API int32_t rw_world_health_damage(rw_world *world, uint32_t id, float amount,
                                     const rw_damage_factors *factors, uint32_t attacker_id,
                                     rw_damage_result *result);
RW_API int32_t rw_world_health_repair(rw_world *world, uint32_t id, float amount,
                                     const rw_damage_factors *factors);
/* 装入保留对象的目标引用，非零 ID 须存在；不执行索敌或有效目标筛选。
 * 数量均不超过 INT32_MAX；stored 非零时须提供数组且 turret_count <= stored。
 * stored 为零表示原版空数组，允许 turret_count 非零；失败保留原状态。 */
RW_API int32_t rw_world_set_targets(rw_world *world, uint32_t id, const rw_target_state *state,
                                    const uint32_t *turret_target_ids);
/* 容量不足只写出 state，返回 RW_CAPACITY；成功时复制全部已存储槽位。 */
RW_API int32_t rw_world_get_targets(const rw_world *world, uint32_t id, rw_target_state *state,
                                    uint32_t *turret_target_ids, uint32_t capacity);
/** 复制目标配置。全零配置恢复基础缓存校验和计时，单位阶段由 RW_UNIT_AUTO_TARGET 门控。 */
RW_API int32_t rw_world_set_target_profile(rw_world *world, uint32_t id, const rw_target_profile *profile);
/** 读取保留对象的目标配置。失败时保留调用方缓冲。 */
RW_API int32_t rw_world_get_target_profile(const rw_world *world, uint32_t id, rw_target_profile *profile);
/* 原版目标阶段的索敌与攻击计时由世界持有，初始为零；世界帧只按已解析资格推进计时。 */
RW_API int32_t rw_world_set_target_timer(rw_world *world, uint32_t id, float timer);
RW_API int32_t rw_world_get_target_timer(const rw_world *world, uint32_t id, float *timer);
RW_API int32_t rw_world_set_attack_timer(rw_world *world, uint32_t id, float timer);
RW_API int32_t rw_world_get_attack_timer(const rw_world *world, uint32_t id, float *timer);
/* 配置世界持有的炮塔转向状态和单位局部挂点。单独装入时只保存状态。 */
RW_API int32_t rw_world_set_turrets(rw_world *world, uint32_t id,
                                    const rw_turret_state *turrets, uint32_t count);
/* 容量不足时写出 count 并返回 RW_CAPACITY，炮塔数组保持不变。 */
RW_API int32_t rw_world_get_turrets(const rw_world *world, uint32_t id,
                                    rw_turret_state *turrets, uint32_t capacity, uint32_t *count);
/** 启用世界逐帧转向。数量须与运动状态和实际炮塔数相同，且目标槽已分配。
 * count 为零时关闭逐帧转向，保留运动与目标。修改槽数前先关闭调度。 */
RW_API int32_t rw_world_set_turret_runtime(rw_world *world, uint32_t id,
                                          const rw_turret_runtime *runtime, uint32_t count);
/** 读取已提交的逐槽状态。容量不足时仅写出所需数量并返回 RW_CAPACITY。 */
RW_API int32_t rw_world_get_turret_runtime(const rw_world *world, uint32_t id,
                                          rw_turret_runtime *runtime, uint32_t capacity, uint32_t *count);

#ifdef __cplusplus
}
#endif
#endif
