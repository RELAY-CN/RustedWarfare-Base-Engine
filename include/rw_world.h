#ifndef RW_WORLD_H
#define RW_WORLD_H

#include "rw_engine.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 世界的不透明句柄，由 rw_world_create 创建并由 rw_world_destroy 释放。
 * 同一实例及其路径任务的并发访问由宿主串行协调，销毁后所有关联句柄失效。
 */
typedef struct rw_world rw_world;

/* 世界按创建顺序更新单位；空间桶保持进入顺序，不能按 ID 重排。 */
enum rw_unit_flags {
    RW_UNIT_MOBILE = 1u << 0,
    RW_UNIT_ORDERABLE = 1u << 1,
    RW_UNIT_CAN_MOVE = 1u << 2,
    RW_UNIT_COLLIDABLE = 1u << 3,
    RW_UNIT_AIRBORNE = 1u << 4,
    RW_UNIT_SUBMERGED = 1u << 5,
    RW_UNIT_TRANSPORTED = 1u << 6,
    RW_UNIT_DEAD = 1u << 7,
    RW_UNIT_MOVING = 1u << 8,
    RW_UNIT_ATTACHED = 1u << 9,
    RW_UNIT_ACTIVE = 1u << 10,
    /* 新建可下令单位首次有效更新时刷新所在格；载入旧单位按保存状态设置。 */
    RW_UNIT_REFRESH_POSITION = 1u << 11,
    /* 宿主按原版目标阶段资格设置该位。搜索和重选还需装入 rw_target_profile。 */
    RW_UNIT_AUTO_TARGET = 1u << 12,
    /* 陆地建造者，按当前地形更新速度和转速。由指挥中心生成或在 add 时指定。 */
    RW_UNIT_BUILDER = 1u << 13
};

/**
 * 世界容量、地图格尺寸与初始时钟；创建成功后世界保存该结构的副本。
 * map_width/map_height 以格为单位，tile_width/tile_height 是每格的世界坐标尺寸。
 * time_ms 是毫秒时钟，tick 是离散更新计数，两者不要求从零开始。
 */
typedef struct rw_world_config {
    uint32_t capacity; /* 同时在世界中的单位上限；已移除但被引用的对象由世界继续保留。 */
    int32_t map_width, map_height, tile_width, tile_height;
    int32_t time_ms, tick;
} rw_world_config;

/** 账户余额按原版 double 保存。预计资金只供尚未确认的指令使用，实际支付读取 credits。
 * ai_difficulty 为宿主已解析的 AI 难度，普通玩家用 0。 */
typedef struct rw_team_economy {
    double credits, pending_credits;
    int32_t pending_ticks, ai_difficulty;
} rw_team_economy;

enum rw_income_kind {
    RW_INCOME_NONE = 0,
    RW_INCOME_EXTRACTOR = 1,
    RW_INCOME_FABRICATOR = 2,
    RW_INCOME_COMMAND_CENTER = 3,
    /* 1.15 随包单位表替换了两个同名原生类型，保留原有编号供裸类型和旧输入使用。 */
    RW_INCOME_EXTRACTOR_115 = 4,
    RW_INCOME_FABRICATOR_115 = 5,
    RW_INCOME_EXTRACTOR_OVERCLOCKED = 6,
    RW_INCOME_EXTRACTOR_REINFORCED = 7
};

/** 资源建筑按自身计时，结算到当时所属的队伍。矿机和制造仪的 level 为建筑阶级 1..3，指挥中心为 1。 */
typedef struct rw_income_state {
    uint32_t kind, level;
    float timer;
} rw_income_state;

/** 矿机和资源制造仪的单项升级队列。target_level 为 0 表示空队列。
 * progress 是工厂进度，取消后在下一次有效更新归零。新订单的 item_progress 为 -1。 */
typedef struct rw_upgrade_state {
    uint32_t target_level;
    float progress, item_progress;
} rw_upgrade_state;

/** 工厂队列、队首进度和出厂集结点。空队列的 item_progress 为 0，新队首为 -1。 */
typedef struct rw_factory_state {
    uint32_t count;
    float progress, item_progress;
    uint32_t has_rally;
    rw_vec2 rally;
} rw_factory_state;

/** occupied 包括已登记的非建筑单位和等待生产的单位。升级订单不占用名额。 */
typedef struct rw_team_population {
    uint32_t limit, occupied, queued;
} rw_team_population;

/** 建造者的预热、当帧工作姿态、跨帧保持预热标志及上次施工的欠费结果。 */
typedef struct rw_builder_state {
    float warmup;
    uint32_t working, sustaining, waiting_for_credits;
} rw_builder_state;

/** 同队施工共用的资源短缺缓存。timer 严格超过 90 时清空。 */
typedef struct rw_team_build_state {
    float timer;
    uint32_t credits_short;
} rw_team_build_state;

RW_API uint32_t rw_team_economy_size(void);
RW_API uint32_t rw_income_state_size(void);
RW_API uint32_t rw_upgrade_state_size(void);
RW_API uint32_t rw_factory_state_size(void);
RW_API uint32_t rw_team_population_size(void);
RW_API uint32_t rw_builder_state_size(void);
RW_API uint32_t rw_team_build_state_size(void);
/** 装入指定队伍的账户，支持原版 -2、-1 和普通槽 0..99。 */
RW_API int32_t rw_world_set_team_economy(rw_world *world, int32_t team, const rw_team_economy *economy);
/** 读取已提交的账户，尚未装入时返回 RW_NOT_FOUND。 */
RW_API int32_t rw_world_get_team_economy(const rw_world *world, int32_t team, rw_team_economy *economy);
/** 设置对局实际生效的非负收入倍率，初始为 1。 */
RW_API int32_t rw_world_set_income_multiplier(rw_world *world, float multiplier);
RW_API int32_t rw_world_get_income_multiplier(const rw_world *world, float *multiplier);
/** 装入资源建筑类型和收入计时，全零关闭。有升级订单时只允许更改计时。
 * 同时启用建筑生命周期的 1.15 随包制造仪在建成后被摧毁时会向自身位置发射死亡弹。 */
RW_API int32_t rw_world_set_income(rw_world *world, uint32_t id, const rw_income_state *income);
RW_API int32_t rw_world_get_income(const rw_world *world, uint32_t id, rw_income_state *income);
/** 对已装入生命值的资源建筑购买或取消目标等级 2 或 3 的订单。cancel 取 0 或 1。
 * 按当前队伍实际余额扣款或全额退款。等级不符、订单重复或余额不足返回 RW_OK 和 accepted=0。
 * 1.15 随包类型完工时按原生命比例换型，并清除旧的分批费用覆盖。 */
RW_API int32_t rw_world_try_upgrade(rw_world *world, uint32_t id, uint32_t target_level,
                                    uint32_t cancel, uint32_t *accepted);
/** 读取保留对象的升级状态。 */
RW_API int32_t rw_world_get_upgrade(const rw_world *world, uint32_t id, rw_upgrade_state *state);
/** 为随包三级矿机排入或取消换型订单。target_kind 为超频、强化或退回 RW_INCOME_EXTRACTOR_115。
 * 每种动作至多一项，完成时自动退款并取消已失效的其他动作。cancel 取 0 或 1，accepted 表示队列是否改变。 */
RW_API int32_t rw_world_try_convert_extractor(rw_world *world, uint32_t id, uint32_t target_kind,
                                               uint32_t cancel, uint32_t *accepted);
/** 读取从 0 开始的换型订单目标类型。序号越界返回 RW_NOT_FOUND，其他工厂订单返回 0。 */
RW_API int32_t rw_world_get_queued_extractor_kind(const rw_world *world, uint32_t id, uint32_t index, uint32_t *kind);
/** 设置已装入账户的生产上限。默认取世界容量，调低上限保留已接受的订单。 */
RW_API int32_t rw_world_set_team_unit_limit(rw_world *world, int32_t team, uint32_t limit);
/** 读取队伍的生产上限、实际占用和排队数量。 */
RW_API int32_t rw_world_get_team_population(const rw_world *world, int32_t team, rw_team_population *population);
/** 指挥中心追加建造者订单或取消最后一项。cancel 取 0 或 1，accepted 输出订单是否生效。 */
RW_API int32_t rw_world_try_produce_builder(rw_world *world, uint32_t id, uint32_t cancel, uint32_t *accepted);
/** 设置指挥中心的集结点。传 NULL 清除，完工时读取最新设置。 */
RW_API int32_t rw_world_set_rally(rw_world *world, uint32_t id, const rw_vec2 *point);
/** 读取已提交的工厂状态。 */
RW_API int32_t rw_world_get_factory(const rw_world *world, uint32_t id, rw_factory_state *state);
/** 读取出厂单位的生产者引用，宿主直接加入的单位返回 0。 */
RW_API int32_t rw_world_get_producer_id(const rw_world *world, uint32_t id, uint32_t *producer_id);
/** 对已有建筑下达施工或修复命令，append=0 替换队列，1 追加到已有移动和修复订单后。 */
RW_API int32_t rw_world_command_repair(rw_world *world, uint32_t builder_id, uint32_t target_id, uint32_t append);
/** 按队列序号读取修复目标 ID，其他订单返回 0。 */
RW_API int32_t rw_world_get_queued_repair_target(const rw_world *world, uint32_t id, uint32_t index, uint32_t *target_id);
/** 回收同队矿机、资源制造仪或指挥中心。append=0 替换队列，1 追加。执行时检查归属。 */
RW_API int32_t rw_world_command_reclaim(rw_world *world, uint32_t builder_id, uint32_t target_id, uint32_t append);
/** 按队列序号读取回收目标 ID，其他订单返回 0。 */
RW_API int32_t rw_world_get_queued_reclaim_target(const rw_world *world, uint32_t id, uint32_t index, uint32_t *target_id);
/** 返回建造者的运行态。 */
RW_API int32_t rw_world_get_builder(const rw_world *world, uint32_t id, rw_builder_state *state);
/** 设置建筑按施工进度支付的总额。0 表示只使用已经结算的初始造价。 */
RW_API int32_t rw_world_set_build_cost(rw_world *world, uint32_t id, uint32_t credits);
RW_API int32_t rw_world_get_build_cost(const rw_world *world, uint32_t id, uint32_t *credits);
/** 读取指定账户的施工资源短缺状态。 */
RW_API int32_t rw_world_get_team_build_state(const rw_world *world, int32_t team, rw_team_build_state *state);
/** 在目标坐标新建一级矿机或资源制造仪。1.15 默认动作表用带 _115 的 rw_income_kind。
 * append 为 0 或 1。选址时需要通过 rw_world_set_map_tiles 提供物件层。 */
RW_API int32_t rw_world_command_build(rw_world *world, uint32_t builder_id, uint32_t kind,
                                      const rw_vec2 *point, uint32_t append);
/** 读取指定订单的待建类型，其他订单返回 0。原始目标坐标由 rw_world_get_queued_move 返回。 */
RW_API int32_t rw_world_get_queued_build_kind(const rw_world *world, uint32_t id, uint32_t index, uint32_t *kind);
/** 读取建造者最近一次初始扣款失败的世界时间，初始和成功开工后为 -9999。 */
RW_API int32_t rw_world_get_build_failure_ms(const rw_world *world, uint32_t id, int32_t *time_ms);
/** 直接结算有符号资金增量，跳过 AI 和收入倍率，应用原版余额上限。 */
RW_API int32_t rw_world_add_credits(rw_world *world, int32_t team, float amount);
/** 原子支付非负费用。余额不足返回 RW_OK 且 paid 为 0，零费用总能支付。 */
RW_API int32_t rw_world_try_spend_credits(rw_world *world, int32_t team, double amount, uint32_t *paid);

/**
 * 单位的运动、身份和碰撞输入快照。id 非零且在世界保留对象中唯一。
 * 修改已加入单位时，MOBILE/ORDERABLE 等结构性标志不能通过 rw_world_set 改变；
 * 已装入生命值或生命周期关系时，相关状态投影必须与其保持一致。
 */
typedef struct rw_unit_state {
    rw_motion motion;
    float radius, mass, formation_age, moving_time;
    uint32_t id;
    int32_t team;
    uint32_t excluded_id, leader_id, leader_priority;
    int32_t push_divisor;
    uint32_t handles_collision, last_contact;
    int32_t last_contact_tick;
    uint32_t flags;
    int32_t spawned_ms, next_query_ms;
    uint32_t collision_dirty;
} rw_unit_state;

/**
 * 碰撞候选和空间桶状态的只读导出；桶位置由世界更新阶段维护。
 */
typedef struct rw_collision_state {
    rw_neighbors neighbors;
    int32_t layer, cell_x, cell_y, cell_team;
} rw_collision_state;

/**
 * 世界操作的附加错误码：容量不足、目标不存在或内存分配失败。
 */
enum rw_world_status { RW_CAPACITY = -3, RW_NOT_FOUND = -4, RW_ALLOCATION = -5 };

/**
 * @return 当前库中 rw_unit_state 的字节数，供语言绑定验证 ABI 布局。
 */
RW_API uint32_t rw_unit_state_size(void);
/**
 * @return 当前库中 rw_collision_state 的字节数，供语言绑定验证 ABI 布局。
 */
RW_API uint32_t rw_collision_state_size(void);
/**
 * 创建空世界并复制配置；失败时不写 result。
 * @param config 非空配置；容量为 1..1048576，地图与格尺寸为正，尺寸乘积须处于支持范围。
 * @param result 非空可写输出，仅成功时获得需由调用方销毁的句柄。
 * @return RW_OK，或 RW_INVALID、RW_FLOAT_ENV、RW_ALLOCATION。
 */
RW_API int32_t rw_world_create(const rw_world_config *config, rw_world **result);
/**
 * 释放世界、单位资源与全部路径任务；NULL 为空操作。
 * @param world 本库创建且尚未销毁的句柄；返回后禁止再使用其路径任务或再次销毁。
 */
RW_API void rw_world_destroy(rw_world *world);
/**
 * 复制单位状态并追加到世界顺序；空间索引留待相应帧阶段更新。
 * @param world 有效世界。
 * @param unit 合法且 ID 尚未被世界保留对象占用的单位状态，调用后无需保留此输入缓冲。
 * @return RW_OK；非法或重复 ID 为 RW_INVALID，满容量为 RW_CAPACITY，另可返回浮点环境或分配错误。
 */
RW_API int32_t rw_world_add(rw_world *world, const rw_unit_state *unit);
/**
 * 替换仍在活列表中的单位状态，不直接刷新空间索引。
 * @param world 有效世界。
 * @param unit 含已有 ID 的完整状态；须保持单位类别和生命值、附着、运输关系的投影一致。
 * @return RW_OK、RW_INVALID 或 RW_NOT_FOUND；失败保留原单位状态。
 */
RW_API int32_t rw_world_set(rw_world *world, const rw_unit_state *unit);
/**
 * 复制活列表单位及其碰撞状态；失败时保留两个输出。
 * @param world 有效世界。
 * @param id 目标单位 ID。
 * @param unit 非空且可写的单位输出。
 * @param collision 非空且可写的碰撞输出，不能与 unit 缓冲重叠。
 * @return RW_OK、RW_INVALID 或 RW_NOT_FOUND。
 */
RW_API int32_t rw_world_get(const rw_world *world, uint32_t id,
                            rw_unit_state *unit, rw_collision_state *collision);
/**
 * 从世界活列表移除单位；仍被世界关系引用的对象可能继续保留。
 * @param world 有效世界。
 * @param id 要移除的活列表单位 ID。
 * @return RW_OK 或负错误码；重复移除已不在活列表中的单位返回 RW_NOT_FOUND。
 */
RW_API int32_t rw_world_remove(rw_world *world, uint32_t id);
/**
 * @param world 世界句柄，可为 NULL。
 * @return 当前活列表长度；NULL 返回 0，不包含仅因引用而保留的对象。
 */
RW_API uint32_t rw_world_count(const rw_world *world);
/**
 * 按活列表的创建顺序读取单位 ID，不按 ID 数值排序。
 * @param world 有效世界。
 * @param ordinal 从零起的活列表下标。
 * @param id 非空可写输出，失败时保持原值。
 * @return RW_OK；越界为 RW_NOT_FOUND，空指针为 RW_INVALID。
 */
RW_API int32_t rw_world_id_at(const rw_world *world, uint32_t ordinal, uint32_t *id);
/**
 * 读取当前世界时钟，不推进模拟。
 * @param world 有效世界。
 * @param time_ms 非空可写毫秒时钟输出。
 * @param tick 非空可写更新计数输出，不能与 time_ms 重叠。
 * @return RW_OK 或 RW_INVALID；失败不写输出。
 */
RW_API int32_t rw_world_clock(const rw_world *world, int32_t *time_ms, int32_t *tick);

#define RW_WORLD_STATE_HASH_VERSION 19u
/** @return 状态哈希编码版本；独立于结构布局的 ABI 版本。 */
RW_API uint32_t rw_world_state_hash_version(void);
/**
 * 计算当前已提交世界的 FNV-1a 64 位校验值；不修改世界，宿主须串行调用。
 * 标量按 little-endian 编码，binary32 保留原始位（包括 +0/-0）。覆盖全部保留对象、
 * 更新顺序、随机种子、武器、在途投射物、空间桶、事件、路径作业和地图状态。配置的容量上限属于输入。
 * 排除地址、padding、分配容量、pending 和由地形派生的惰性连通区缓存。
 * 动态清舱条件仅记录是否安装：宿主必须另行校验回调逻辑、context 和外部状态。
 * 此非密码学校验值不是存档格式或原版校验协议，相同值不能保证没有碰撞。
 * @param world 有效且没有进行中事务的世界；回调中禁止调用。
 * @param hash_lo 非空可写低 32 位输出。
 * @param hash_hi 非空可写高 32 位输出，与 hash_lo 不重叠。
 * @return RW_OK、RW_INVALID 或排序缓冲分配失败的 RW_ALLOCATION；失败不写输出。
 */
RW_API int32_t rw_world_state_hash(const rw_world *world, uint32_t *hash_lo, uint32_t *hash_hi);

/** 调度碰撞并提交宿主给定的时钟，不执行运动；供宿主明确控制原版帧阶段。
 * @param world 有效世界，同实例调用由宿主串行化。
 * @param delta 原版帧步长，不能按毫秒时钟直接替代。
 * @param time_ms 本阶段使用的宿主毫秒时间。
 * @param tick 本阶段使用的宿主更新计数。
 * @return RW_OK 或负错误码。
 */
RW_API int32_t rw_world_collide(rw_world *world, float delta, int32_t time_ms, int32_t tick);
/** 推进时钟、目标和武器、移动、投射物命中、已装入的地形阻挡、空间索引与两遍碰撞。
 * @param world 有效世界，同实例调用由宿主串行化。
 * @param delta 原版帧步长，单位与 rw_motion_step 保持一致。
 * @return RW_OK 或负错误码。
 */
RW_API int32_t rw_world_step(rw_world *world, float delta);

#ifdef __cplusplus
}
#endif
#endif
