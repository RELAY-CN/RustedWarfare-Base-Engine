#ifndef RW_LIFECYCLE_H
#define RW_LIFECYCLE_H
#include "rw_combat.h"
#include "rw_terrain.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 单位定义的死亡回调策略；基础生命周期不猜测具体单位的残骸行为。 */
enum rw_death_policy {
    RW_DEATH_KEEP_WRECK = 1u << 0,
    RW_DEATH_CLEAR_COLLIDABLE = 1u << 1,
    /* 原版基础建筑回调：刷新阻挡/净空；未建成时跳过完成回调且不留残骸。 */
    RW_DEATH_BUILDING = 1u << 2
};

typedef struct rw_lifecycle_state {
    int64_t death_ms; /* 原版将世界 int 毫秒符号扩展到 long。 */
    uint32_t listed, present, removed, team_registered;
} rw_lifecycle_state;

/* 只读快照也可查看残骸和仍被引用的移除对象，不将其重新加入活动列表。 */
typedef struct rw_object_state {
    rw_unit_state unit;
    rw_collision_state collision;
    rw_health_state health;
    rw_lifecycle_state lifecycle;
    rw_formation_state formation;
    rw_move_status move;
    rw_unit_path_state path;
} rw_object_state;

typedef struct rw_team_unit_counts {
    int32_t total, completed, incomplete;
} rw_team_unit_counts;

/* 真实挂载关系独立于运输者；解绑保留最近挂载时间，空槽不缩短父列表。 */
typedef struct rw_attachment_state {
    uint32_t parent_id;
    int32_t slot, attached_ms;
    uint32_t slot_count, stored_slot_count;
    float parent_heading;
    uint32_t collidable_on_detach;
} rw_attachment_state;

typedef struct rw_attachment_slot {
    uint32_t unit_id, keep_alive_when_parent_dies;
} rw_attachment_slot;

RW_API uint32_t rw_attachment_state_size(void);
/* 装入类型的槽定义和解绑碰撞能力；首次挂载之后不能替换槽定义。 */
RW_API int32_t rw_world_configure_attachments(rw_world *world, uint32_t id,
    const uint32_t *keep_alive_when_parent_dies, uint32_t slot_count, uint32_t collidable_on_detach);
/* 双方须已启用生命周期且存活；拒绝占槽、重复挂载与循环关系。 */
RW_API int32_t rw_world_attach(rw_world *world, uint32_t parent_id, uint32_t child_id, uint32_t slot);
/* 解绑并按类型能力和当前死亡状态重算碰撞，不恢复挂载前的标志。 */
RW_API int32_t rw_world_detach(rw_world *world, uint32_t child_id);
/* 返回全部定义槽。容量不足只写 state，不修改 slots。 */
RW_API int32_t rw_world_get_attachments(const rw_world *world, uint32_t id,
    rw_attachment_state *state, rw_attachment_slot *slots, uint32_t capacity);

RW_API uint32_t rw_lifecycle_state_size(void);
RW_API uint32_t rw_object_state_size(void);
/* 为存活且已有生命值的单位装入类型死亡策略及初始队伍登记状态。 */
RW_API int32_t rw_world_enable_lifecycle(rw_world *world, uint32_t id, uint32_t policy,
                                       uint32_t team_registered);
RW_API int32_t rw_world_get_object(const rw_world *world, uint32_t id, rw_object_state *state);
RW_API uint32_t rw_world_object_count(const rw_world *world);
RW_API int32_t rw_world_object_id_at(const rw_world *world, uint32_t ordinal, uint32_t *id);
RW_API int32_t rw_world_team_unit_counts(const rw_world *world, int32_t team, rw_team_unit_counts *counts);
/* 执行强制死亡；直接重复调用仍按原版更新死亡时间。 */
RW_API int32_t rw_world_kill(rw_world *world, uint32_t id);
/* 仅在尚未死亡且生命值不大于零时执行死亡入口。 */
RW_API int32_t rw_world_check_death(rw_world *world, uint32_t id);
/* 受击与致死清理在一个事务中提交；保留基础方法对已死亡对象的语义。 */
RW_API int32_t rw_world_damage(rw_world *world, uint32_t id, float amount,
                             const rw_damage_factors *factors, uint32_t attacker_id,
                             rw_damage_result *result);
/* 将已死亡残骸从全对象列表移除；其他对象的引用继续有效。 */
RW_API int32_t rw_world_remove_wreck(rw_world *world, uint32_t id);
/* 原版普通移除：退出活列表/全对象列表并清理挂载和订单，保留生命及空间桶引用。 */
RW_API int32_t rw_world_remove_object(rw_world *world, uint32_t id);

#ifdef __cplusplus
}
#endif
#endif
