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
    RW_DEATH_BUILDING = 1u << 2,
    /* 自定义载具：死亡及普通移除清舱；KILL 仅将货物生命设为 -1。 */
    RW_DEATH_CLEAR_CARGO = 1u << 3,
    RW_DEATH_KILL_CARGO = 1u << 4,
    /* 对应坠落死亡：建成载具死亡时保留货舱，普通/强制移除仍清舱。 */
    RW_DEATH_DEFER_CARGO = 1u << 5,
    /* 自定义类型 bs：生命检查不触发死亡，低于 -1 时收敛到 -1；强制死亡不受影响。 */
    RW_DEATH_IGNORE_HEALTH = 1u << 6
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

/* 自动清舱前按父对象求值；返回 0/1 决定本次整舱是否将货物生命置为 -1，负值回滚事务。
 * context 由宿主持有；回调只在同步清舱期间调用。重入同一 world 的写入/懒写 API
 * 返回 RW_INVALID；world 和所属路径任务的 void destroy 在回调期间不释放资源。 */
typedef int32_t (*rw_cargo_condition)(void *context, const rw_object_state *parent);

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

/* 类型槽的空间变换；平滑时限使用 Java float 到 int 语义。 */
typedef struct rw_attachment_transform {
    float x, y, height, blend_duration_ms, idle_dir, idle_dir_reversing;
    uint32_t rotate_with_parent, lock_rotation;
} rw_attachment_transform;

RW_API uint32_t rw_attachment_transform_size(void);
/* 为全部已定义槽装入空间变换；首次挂载前调用，count 必须等于槽数。 */
RW_API int32_t rw_world_set_attachment_transforms(rw_world *world, uint32_t id,
    const rw_attachment_transform *transforms, uint32_t count);
/* 只描述挂载阶段的赋值规则，不替代武器阶段的目标资格与射程判断。 */
enum rw_attachment_target_flags {
    RW_ATTACHMENT_ONLY_PARENT_TARGET = 1u << 0,
    RW_ATTACHMENT_INHERIT_TARGET_IF_EMPTY = 1u << 1
};
/* 首次挂载前复制全部槽的目标规则；数量必须非零且等于定义槽数。 */
RW_API int32_t rw_world_set_attachment_targets(rw_world *world, uint32_t id,
    const uint32_t *flags, uint32_t count);
/* 高度由世界唯一持有；初始为零，残骸也可读取。 */
RW_API int32_t rw_world_set_height(rw_world *world, uint32_t id, float height);
RW_API int32_t rw_world_get_height(const rw_world *world, uint32_t id, float *height);
/* 自定义单位死亡后的坠落快照；高度仍由世界唯一持有，DEFER_CARGO 对应 slowDeathFall。
 * movement_lock 是预测位移的锁值，与转向锁独立；keep_wreck 仅在 DEFER_CARGO
 * 的落地清舱分支控制落地后移除；初次死亡是否保留由 RW_DEATH_KEEP_WRECK 决定。
 * landed/finished 是跨帧标志，不能根据当前高度推导。 */
typedef struct rw_death_fall_state {
    float velocity, acceleration, movement_lock;
    uint32_t keep_wreck, landed, finished;
} rw_death_fall_state;
RW_API uint32_t rw_death_fall_state_size(void);
/* 装入后 step 自动更新死亡且仍在全对象列表的对象；需非建筑、可下令生命周期。
 * 标志仅接受 0/1，浮点须有限且绝对值不超过 1000000；失败不改状态。
 * 沉没需要 set_map_tiles/from_tmx 的原始地面信息；仅代价层不足时整帧返回 RW_NOT_FOUND。 */
RW_API int32_t rw_world_set_death_fall(rw_world *world, uint32_t id, const rw_death_fall_state *state);
/* 未装入或对象不存在返回 RW_NOT_FOUND；失败不写输出，可读取保留的移除对象。 */
RW_API int32_t rw_world_get_death_fall(const rw_world *world, uint32_t id, rw_death_fall_state *state);
/* 装入真实运输父引用（0 为空），不修改货舱或挂载关系；此后 TRANSPORTED 是引用的只读投影。
 * 首次装入之前 get 返回 RW_NOT_FOUND；挂载传播要求已有非空运输标志的子单位先装入真实引用。 */
RW_API int32_t rw_world_set_transport_parent(rw_world *world, uint32_t id, uint32_t parent_id);
RW_API int32_t rw_world_get_transport_parent(const rw_world *world, uint32_t id, uint32_t *parent_id);
/* 复制有序货舱快照，不修改运输/挂载引用、不派发装卸事件；成员须为保留对象。
 * get 容量不足只写 count；未装入时为空列表。重复成员按输入原序保留。 */
RW_API int32_t rw_world_set_cargo(rw_world *world, uint32_t id, const uint32_t *ids, uint32_t count);
RW_API int32_t rw_world_get_cargo(const rw_world *world, uint32_t id, uint32_t *count,
    uint32_t *ids, uint32_t capacity);
/* 宿主传入已解析的自定义运输规则；卸载状态改变时重新装入。 */
enum rw_transport_flags {
    RW_TRANSPORT_COUNT_UNITS = 1u << 0, /* 每个成员固定一格。 */
    RW_TRANSPORT_UNLOADING = 1u << 1,
    RW_TRANSPORT_ALLOW_NEUTRAL = 1u << 2, /* 仅中立载具（team=-1）可跨队。 */
    RW_TRANSPORT_BLOCK_AIR_WATER = 1u << 3,
    RW_TRANSPORT_BLOCK_CARRIERS = 1u << 4,
    RW_TRANSPORT_CANNOT_BE_LOADED = 1u << 5, /* 候选自身的特殊禁运状态。 */
    RW_TRANSPORT_ADOPT_TEAM = 1u << 6, /* 中立载具装入后采用乘员队伍，不放宽资格。 */
    RW_TRANSPORT_NEUTRAL_WHEN_EMPTY = 1u << 7, /* 离舱事件后空舱时回中立。 */
    RW_TRANSPORT_KEEP_CARGO_TEAM = 1u << 8 /* 换队时跳过货舱，挂载槽仍按各自规则传播。 */
};
typedef struct rw_transport_rules {
    int32_t capacity, slots_needed;
    uint32_t flags, movement_mask; /* 1u << RW_MOVE_*；0 表示不限。 */
    uint32_t tag_count, accepted_tag_count;
} rw_transport_rules;
RW_API uint32_t rw_transport_rules_size(void);
/** 复制规则及连续的非零标签 ID，先自身标签，再接收标签（非空时须至少命中一个）。
 * 容量不得为负。未设置时容量为 0、自身占 1 格，其余为零。 */
RW_API int32_t rw_world_set_transport_rules(rw_world *world, uint32_t id,
    const rw_transport_rules *rules, const uint32_t *tags);
/** 按舱序计算占用，保留重复成员和 Java int 加法回绕。失败不写输出。 */
RW_API int32_t rw_world_cargo_slots_used(const rw_world *world, uint32_t id, int32_t *used);
/** 只读资格检查。allow_other_team 仅取 0/1；业务拒绝返回 RW_OK 和 0，错误不写输出。 */
RW_API int32_t rw_world_can_load_cargo(const rw_world *world, uint32_t parent_id,
    uint32_t child_id, uint32_t allow_other_team, uint32_t *allowed);
/** 资格通过才执行直接装入事务。拒绝返回 RW_OK 和 0，错误不写输出。 */
RW_API int32_t rw_world_try_load_cargo(rw_world *world, uint32_t parent_id,
    uint32_t child_id, uint32_t allow_other_team, uint32_t *loaded);
/* 直接装入两个保留对象：覆盖子运输父、按序追加成员、按规则换队、依次派发父子事件。
 * 不检查资格和容量，不去重或清理旧载具。 */
RW_API int32_t rw_world_load_cargo_unchecked(rw_world *world, uint32_t parent_id, uint32_t child_id);
/* 仅当真实运输父匹配时移除首个匹配成员、清引用并派发离舱事件。
 * 事件后按规则空舱回中立。关系不匹配返回 RW_OK 且不改状态。不会寻位、解绑或改动订单。 */
RW_API int32_t rw_world_remove_cargo(rw_world *world, uint32_t parent_id, uint32_t child_id);
/** 单次卸载的局部偏移、相对朝向（度）、高度增量和驶离距离。
 * 未设置时 angle=180、move_distance=70，其余为零。显式传入零距离表示不驶离。 */
typedef struct rw_unload_rules {
    float offset_x, offset_y, angle, height_offset;
    uint32_t keep_height; /**< 在乘员自身高度上叠加增量。 */
    float move_distance;
    uint32_t keep_orders; /**< 宿主求值的保留订单条件，开启时只清航点。 */
} rw_unload_rules;
typedef struct rw_unload_state {
    uint32_t carrier_id;
    float remaining;
} rw_unload_state;
RW_API uint32_t rw_unload_rules_size(void);
RW_API uint32_t rw_unload_state_size(void);
/** 复制载具规则。开关只接受 0/1，浮点须有限且绝对值不超过 1000000。 */
RW_API int32_t rw_world_set_unload_rules(rw_world *world, uint32_t id, const rw_unload_rules *rules);
/** 读取乘员待避碰的载具和剩余时间。卸载不立即改 unit.excluded_id。
 * 后续 rw_world_step 仅为存活、ACTIVE、ORDERABLE 且未运输的乘员递减计时并同步排除对象。
 * 归零帧仍排除载具，下一次符合这些条件的更新才清除。rw_world_collide 不推进此状态。 */
RW_API int32_t rw_world_get_unload_state(const rw_world *world, uint32_t id, rw_unload_state *state);
/** 取出首个匹配成员后尝试卸载，缺少成员也执行。force 跳过寻位，negative_side 选择负侧，均只取 0/1。
 * 受阻将该对象追加到舱尾，返回 RW_OK 和 0。成功返回 RW_OK 和 1。错误回滚且不写输出。 */
RW_API int32_t rw_world_unload_cargo(rw_world *world, uint32_t parent_id, uint32_t child_id,
    uint32_t force, uint32_t negative_side, uint32_t *unloaded);
/** 按舱尾卸载，移出前偶数个成员选负侧。空舱返回 RW_OK 和 0，其余约定同指定卸载。 */
RW_API int32_t rw_world_unload_last_cargo(rw_world *world, uint32_t parent_id, uint32_t force,
    uint32_t *unloaded);
/* 原版 h(bool)：按舱序清运输引用并移到父朝向后 9 单位，随后清舱；不解绑或派发卸载事件。
 * kill_contents 只接受 0/1；为 1 时货物须已有生命值，仅设为 -1，等待独立死亡检查。
 * 失败整体回滚，不刷新空间桶或推进时钟；可用于宿主已判定的延后清舱阶段。 */
RW_API int32_t rw_world_clear_cargo(rw_world *world, uint32_t id, uint32_t kill_contents);
/* 设置自动清舱的动态 KILL 条件；NULL 清除条件并恢复 RW_DEATH_KILL_CARGO 静态策略。
 * 回调及 context 为借用引用，须保持有效直到清除或销毁 world；不影响显式 clear_cargo 的参数。 */
RW_API int32_t rw_world_set_cargo_condition(rw_world *world, uint32_t id,
                                             rw_cargo_condition condition, void *context);
/* 首次挂载前装入各槽 addTransportedUnits（0/1），数量须等于定义槽数。 */
RW_API int32_t rw_world_set_attachment_cargo(rw_world *world, uint32_t id,
    const uint32_t *enabled, uint32_t count);
/* 首次挂载前复制各槽 createIncompleteIfParentIs（0/1），默认全开，数量须等于非零定义槽数。 */
RW_API int32_t rw_world_set_attachment_build(rw_world *world, uint32_t id,
    const uint32_t *enabled, uint32_t count);
/** 首次挂载前复制各槽 onParentTeamChangeKeepCurrentTeam（0/1），默认全关。
 * 数量须等于非零定义槽数。开启的槽跳过父单位换队传播，不影响独立的货舱传播。 */
RW_API int32_t rw_world_set_attachment_keep_team(rw_world *world, uint32_t id,
    const uint32_t *enabled, uint32_t count);
/** 首次挂载前按定义槽数复制原位卸载开关（0/1），默认全关。原位保留姿态、高度与速度，仍检查落点。 */
RW_API int32_t rw_world_set_attachment_unload_position(rw_world *world, uint32_t id,
    const uint32_t *enabled, uint32_t count);
/* 调整已启用生命周期的活单位主进度，跨越完工阈值时重新登记。已完工再传入 >=1 保留原值。
 * 不改变已结算进度。装入原始快照请用 rw_world_set_health。 */
RW_API int32_t rw_world_set_build_progress(rw_world *world, uint32_t id, float progress);
/* 已结算建造进度初始为 1，独立于生命值快照。值须有限且绝对值不超过 1000000。 */
RW_API int32_t rw_world_set_paid_build_progress(rw_world *world, uint32_t id, float progress);
RW_API int32_t rw_world_get_paid_build_progress(const rw_world *world, uint32_t id, float *progress);
/* 按当前世界时间执行货舱补槽及空间、建造、目标和运输传播，失败整批回滚，不推进时钟或空间桶。
 * step 在每个父单位的移动阶段之后自动调用；宿主使用 step 时不要再次调用。 */
RW_API int32_t rw_world_update_attachments(rw_world *world, uint32_t parent_id);

RW_API uint32_t rw_attachment_state_size(void);
/* 装入类型的槽定义和解绑碰撞能力；首次挂载之后不能替换槽定义。 */
RW_API int32_t rw_world_configure_attachments(rw_world *world, uint32_t id,
    const uint32_t *keep_alive_when_parent_dies, uint32_t slot_count, uint32_t collidable_on_detach);
/* 双方须已启用生命周期且存活；拒绝占槽、重复挂载与循环关系。
 * 允许并保留真实运输引用，只有裸 TRANSPORTED 标志的子单位须先装入引用。 */
RW_API int32_t rw_world_attach(rw_world *world, uint32_t parent_id, uint32_t child_id, uint32_t slot);
/* 创建阶段按定义槽逆序挂载宿主新建的子单位，0 跳过，count 必须等于非零槽数。
 * 有挂载时仅在整批结束后更新一次父组件。任一失败回滚整批，宿主传入的对象仍保留。 */
RW_API int32_t rw_world_attach_created(rw_world *world, uint32_t parent_id,
    const uint32_t *child_ids, uint32_t count);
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
/* 按类型检查生命；IGNORE_HEALTH 收敛负生命，其余类型仅在未死且生命不大于零时死亡。 */
RW_API int32_t rw_world_check_death(rw_world *world, uint32_t id);
/* 受击、类型生命检查及致死清理一起提交；death_requested 报告类型策略后的实际请求。 */
RW_API int32_t rw_world_damage(rw_world *world, uint32_t id, float amount,
                             const rw_damage_factors *factors, uint32_t attacker_id,
                             rw_damage_result *result);
/* 将已死亡残骸从全对象列表移除；其他对象的引用继续有效。 */
RW_API int32_t rw_world_remove_wreck(rw_world *world, uint32_t id);
/* 原版普通移除：退出活列表/全对象列表并清理挂载和订单，保留生命及空间桶引用。 */
RW_API int32_t rw_world_remove_object(rw_world *world, uint32_t id);

/* 当前接入的延迟事件；created 的同步动作不经过此队列。 */
enum rw_unit_event {
    RW_EVENT_DESTROYED = 1,
    RW_EVENT_ATTACHMENT_REMOVED = 2,
    RW_EVENT_NEW_MESSAGE = 3,
    RW_EVENT_TRANSPORT_UNLOADED_OR_REMOVED = 4,
    RW_EVENT_LEFT_TRANSPORT = 5,
    RW_EVENT_TRANSPORTING_NEW_UNIT = 6,
    RW_EVENT_ENTERED_TRANSPORT = 7,
    RW_EVENT_TEAM_CHANGED = 8, /* 无来源，货舱和挂载子单位先于父单位。 */
    RW_EVENT_KILLED_UNIT = 9 /* 由发射者接收，来源是被击杀的单位。 */
};
enum rw_event_action_flags { RW_EVENT_ADD_ENERGY = 1u << 0 };
enum rw_message_target { RW_MESSAGE_NONE = 0, RW_MESSAGE_SELF = 1, RW_MESSAGE_EVENT_SOURCE = 2 };

typedef struct rw_event_listener {
    uint32_t event, action_flags, recursion_limit, message_target;
    float energy_add;
} rw_event_listener;
typedef struct rw_event_state {
    uint32_t type_id; /* 宿主提供不可变类型定义的身份；换类型后旧事件会被跳过。 */
    float energy;
    uint32_t listener_count;
} rw_event_state;
typedef struct rw_queued_event {
    uint32_t receiver_id, source_id, type_id, listener_index;
    rw_event_listener listener;
} rw_queued_event;

RW_API uint32_t rw_event_state_size(void);
RW_API uint32_t rw_event_listener_size(void);
RW_API uint32_t rw_queued_event_size(void);
/* 复制类型监听器及能量。只支持无标签的能量增量和向自身/事件源发送无载荷消息。 */
RW_API int32_t rw_world_set_events(rw_world *world, uint32_t id,
    const rw_event_state *state, const rw_event_listener *listeners);
/* 容量不足只写 state；其他错误不写输出。 */
RW_API int32_t rw_world_get_events(const rw_world *world, uint32_t id,
    rw_event_state *state, rw_event_listener *listeners, uint32_t capacity);
RW_API uint32_t rw_world_event_count(const rw_world *world);
RW_API int32_t rw_world_event_at(const rw_world *world, uint32_t ordinal, rw_queued_event *event);
RW_API int32_t rw_world_emit_event(rw_world *world, uint32_t id, uint32_t event, uint32_t source_id);
/* 逆序逐轮执行；整批失败回滚。完整 step 在碰撞后自动调用同一处理器。 */
RW_API int32_t rw_world_process_events(rw_world *world);

#ifdef __cplusplus
}
#endif
#endif
