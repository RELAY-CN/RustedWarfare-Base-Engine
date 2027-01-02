# 基础生命值、护盾与死亡生命周期

`rw_combat.h` 提供受击、修复、普通单位索敌、炮塔调度、直射武器与投射物状态。`rw_lifecycle.h` 在世界中接入基础死亡、残骸、编队清理、挂载与货舱补槽和有限延迟事件动作。Rust、Java、Python 绑定直接调用同一 C ABI。

## 状态与 ABI

`rw_health_state` 按顺序保存以下字段，大小为 44 字节、对齐为 4 字节。调用方拥有状态；并发访问同一对象需要宿主同步。

| 字段 | 类型 | 含义 |
| --- | --- | --- |
| `health`、`max_health` | float | 当前生命与上限 |
| `shield`、`max_shield` | float | 当前护盾与上限 |
| `shield_hit`、`shield_disabled` | float | 护盾受击累计值、禁用值 |
| `health_delta`、`build_progress` | float | 受击生命变化记录、建造进度 |
| `last_damage_ms` | int32_t | 最近一次基础受击的世界毫秒时间 |
| `last_attacker_id` | uint32_t | 最近一次攻击者 ID，0 表示空引用 |
| `dead` | uint32_t | 调用前死亡标志，必须为 0 或 1 |

`rw_damage_factors` 为三个 float，依次是 `shield`、`shield_absorption`、`health`，共 12 字节。`rw_damage_result` 为 float `remaining` 与 uint32_t `death_requested`，共 8 字节。三个 `*_size()` 函数可验证宿主布局。

## 受击与修复

`rw_health_damage(state, amount, factors, attacker_id, time_ms, result)` 先执行建造中增伤，再按护盾、生命的顺序更新；写入攻击者和受击时间。`factors == NULL` 时三个倍率均为 1。基础入口允许有符号伤害，不包含上层弹道入口的负伤害转修复分派。结果的 `remaining` 也可能为负，不能解释为已经扣除的总伤害。

`death_requested` 仅在 `dead == 0 && health <= 0` 时为 1。此函数不会设置 `dead` 或移除单位。启用世界基础生命周期后，`rw_world_damage` 可在同次事务中执行致死清理。基础方法没有已死亡目标过滤，调用方不能将它直接等同于完整弹道命中。

以下运算顺序来自真实方法的比较，不能按通常的伤害公式简化：

- `build_progress < 1` 时伤害乘 1.75，然后才消耗护盾。
- 护盾不足时按旧护盾乘吸收倍率扣剩余伤害；足够时按伤害本身乘吸收倍率扣除。
- 生命不足时先置零，再把当前生命加到 `health_delta`；恰好清零走另一分支。
- 修复护盾即使超过护盾缺口，仍从剩余修复量扣除完整的倍率修复量乘吸收倍率。

`rw_health_repair(state, amount, factors)` 要求 `amount >= 0`，先修护盾，再修生命；倍率可以为负。不会更新受击时间、来源、`health_delta` 或死亡标志，也不触发死亡请求。这里没有加入原版基础方法不具备的“复活”规则。

## 错误与支持域

状态、输入伤害/修复量和倍率必须为有限值且绝对值不超过 1,000,000。输出状态仍须位于这一支持域；返回的剩余伤害只要求有限。此范围是 C 接口的支持边界，不代表所有原版 Mod 都满足该限制。

必需指针为空、输入非法、状态和输出或倍率发生内存重叠，返回 `RW_INVALID`；不支持的浮点环境返回 `RW_FLOAT_ENV`。指针必须指向有效、正确对齐、相应可读/可写的对象。失败时状态与结果全部保持原状；成功后一次提交局部计算结果。函数没有堆分配。

## 世界持有的状态

`rw_world_set_health(world,id,state)` 为现有单位装入生命值，`rw_world_get_health` 读取副本。`rw_world_add` 仍保留原来的移动接口，不猜测单位类型的默认生命值；尚未装入生命值、已移除或不存在的目标返回 `RW_NOT_FOUND`。单位定义加载器后续会负责初始化这些状态。

世界只保存一份可改变的生命值状态；`dead` 和 `build_progress >= 1` 分别投影到单位的 `RW_UNIT_DEAD`、`RW_UNIT_ACTIVE` 标志。装入后，通过 `rw_world_set` 尝试改变这两项标志会被拒绝，必须通过生命值状态进行一致的载入。设置状态仅是装入操作，不会执行死亡或建造事件；空间索引仍按既有帧阶段更新。

`rw_world_health_damage(world,id,amount,factors,attacker_id,result)` 使用世界当前毫秒时间调用同一基础算法，`rw_world_health_repair` 在世界状态上修复。它们仍只处理基础变换，致死受击不会自动移除单位；需要致死清理时使用下述 `rw_world_damage`。每次受击/修复及后续帧更新失败都不会部分提交生命值。

非零攻击者 ID 必须能在世界保留的对象中找到。攻击者即使已从活列表移除，也会被最近受击来源引用保留；这条引用参与与候选、接触、领队相同的可达性回收，不能把相同 ID 重新绑定到新对象。源引用被改写后，无其他引用的旧对象可在后续添加时回收。

比较脚本加 `--world` 后，C 状态由世界保存，每步使用世界时钟并经过状态银行切换；参考端仍调用同一真实基础方法。该模式验证世界存储与调用整合，不额外宣称已实现生命恢复、护盾衰减或死亡后的逐帧行为。

## 攻击目标与炮塔引用

`rw_target_state` 依次保存三个 `uint32_t`：`attack_target_id`、`turret_count`（实际炮塔数）、`stored_turret_count`（已分配槽位数），大小 12 字节、对齐 4 字节；`rw_target_state_size()` 可校验布局。目标 ID 数组由世界复制持有，通过独立接口访问，不改变 `rw_object_state` 的布局。

`rw_world_set_targets(world,id,state,ids)` 为现有保留对象装入引用，可操作残骸或尚未回收的移除对象。0 表示空引用，所有非零 ID 必须存在；非 ORDERABLE 单位不能装入非零主攻击目标。两个数量均不能超过 `INT32_MAX`。已分配数量非零时，数组须可读且实际数量不能大于已分配数量；已分配数量为零表示原版空数组，允许实际数量非零。未知对象返回 `RW_NOT_FOUND`，非法输入返回 `RW_INVALID`，分配失败返回 `RW_ALLOCATION`；失败不替换旧状态或数组。

`rw_world_get_targets(world,id,state,ids,capacity)` 读取全部已分配槽位。空数组和容量 0 可查询所需长度；容量不足时写出 `state`、保持数组不变并返回 `RW_CAPACITY`。容量非零要求有效输出数组，两个输出区域不能重叠；其余错误不写输出。

死亡入口清空死者的主攻击目标及 `[0,turret_count)` 范围内的炮塔目标，保留超出实际数量的尾槽。其他单位指向死者的引用仍保留；普通残骸移除不会执行这次目标清理。主目标与全部已分配槽位均参与可达性回收，包括自引用、循环引用及尾槽。移除对象只有在不再从全对象列表和空间桶可达时才可回收。

## 普通单位自动索敌

`rw_world_set_target_profile` 复制单位配置，`rw_world_get_target_profile` 读取保留对象的已提交配置。结构为 24 字节、对齐 4 字节，`rw_target_profile_size()` 用于检查绑定。空指针、未知标志或模式、非有限或超出 `[0, 1000000]` 的射程返回 `RW_INVALID`，未知对象返回 `RW_NOT_FOUND`。失败保留原状态与输出。

| 字段 | 语义 |
| --- | --- |
| `attack_classes`、`target_classes` | 攻击方的可攻击类别与目标自身的类别按位相交。两者均为零时通配。宿主统一映射各类别 |
| `hostile_teams` | `RW_TARGET_TEAM_MASK` 启用后，位 0 至 31 分别允许对应队伍成为目标。配置攻击能力时排除同队与中立队 `-1` |
| `flags` | `RW_TARGET_ATTACK_ENABLED` 表示单位具备攻击能力，`RW_TARGET_SEARCH_ENABLED` 允许自动扫描，`RW_TARGET_RANGE_LIMITED` 限制缓存范围，`RW_TARGET_UNTARGETABLE` 使自身免受选择 |
| `attack_range` | 基础武器射程，单位为世界坐标 |
| `attack_mode` | `RW_ATTACK_ONLY_IN_RANGE` 为默认模式。`OUT_OF_RANGE`、`GUARD_AREA`、`AGGRESSIVE` 分别给搜索半径增加 250、150、180。`HOLD_FIRE` 与 `RETURN_FIRE` 禁止普通目标选择 |

单位需带 `RW_UNIT_AUTO_TARGET` 且活跃、可接单、未运输。全零配置沿用基础失效清理和计时。普通检查排除缺失、同队、死亡、运输或声明不可选的目标。挂载子单位按 `RW_ATTACHMENT_INHERIT_TARGET_IF_EMPTY` 继承父单位相同目标时跳过清理和超距重选。启用缓存范围限制时，距离平方必须严格小于搜索半径平方。

两项计时均先向零推进。当目标为空或超出武器射程、`S` 为零且允许搜索时，扫描以单位为中心的闭合方框，在其中只接受距离平方小于搜索半径平方加一的候选。优先选择武器射程内具备反击类别的可接单单位，其次选择最近的普通候选。同级等距时依次按队号、桶 X、桶 Y 和入桶顺序取首个。恰好落在边界的单位可被扫描选中，下一帧仍要重新通过缓存检查。

扫描将 `S` 重置为 `20 + x % 5 + y % 5`，命中后当帧将 `T` 清零。有目标且 `T` 归零时用同一公式开始新周期。两项计时都基于位移前的坐标。特殊订单加成、单位专属范围和动态攻击条件仍需单独接入。

## 独立炮塔转向

`rw_turret_motion` 依次保存角度、角速度、转向速度、转向加速度和转向减速度，大小为 20 字节、对齐为 4 字节。`rw_turret_motion_size()` 用于绑定端校验布局。`rw_turret_turn(state,target,delta,&remaining)` 执行一次原版转向计算并返回更新后的剩余角差。角度直接累加，零角差保留当前角速度；非正转向加速度使用恒速模式，加速度模式根据方向和制动距离调整角速度，越过目标时清零角速度并夹至目标。转向速度须非负，`delta` 须非负，减速度保留原版可有符号输入语义。

错误输入、非最近舍入模式或计算结果超出状态支持域时，状态和输出均保持原样。Rust、Java 与 Python 绑定直接调用该 C ABI。宿主可持有单个炮塔状态。世界更新也复用这一转向入口。

`rw_world_set_target_timer` / `rw_world_get_target_timer` 与 `rw_world_set_attack_timer` / `rw_world_get_attack_timer` 分别访问世界持有的索敌计时 `S` 和攻击计时 `T`，初始均为零，支持残骸或仍被引用保留的对象。输入须有限且绝对值不超过 1,000,000。错误不改状态或输出。挂载强制继承只将索敌计时置为 5。

`rw_turret_state` 在 `rw_turret_motion` 后保存局部挂点 `mount_x/mount_y`，大小为 28 字节。`rw_world_set_turrets` 深复制单位的炮塔数组，`rw_world_get_turrets` 按容量读取并在容量不足时只写出所需数量。炮塔状态、目标配置和两项目标阶段计时均参与世界哈希。Rust、Java 和 Python 绑定均暴露尺寸校验及世界接口。

## 世界炮塔调度

先用 `rw_world_set_targets` 装入实际槽数和已分配的目标槽，再用 `rw_world_set_turrets` 设置对应的运动状态，最后调用 `rw_world_set_turret_runtime`。配置数量必须等于实际槽数和运动状态数，可小于目标数组的已分配长度。使用零数量关闭调度后可更改槽数。关闭时保留已提交的角度与目标，额外尾槽始终保留。`rw_world_get_turret_runtime` 在容量不足时仅写所需数量，返回 `RW_CAPACITY`。

`rw_turret_runtime` 为 52 字节，对齐 4 字节。`rw_turret_runtime_size()` 返回实际大小。浮点输入须有限且绝对值不超过 1,000,000。

| 字段 | 含义 |
| --- | --- |
| `previous_angle`、`lock_timer`、`reload_timer` | 上一次追踪前的角度、回正或瞄准锁定时间、剩余装填时间 |
| `idle_offset`、`aim_x`、`aim_y`、`aim_tolerance` | 相对车体的回正角、目标的世界坐标偏移和非负瞄准角容差 |
| `reload_delay`、`recoil_distance`、`recoil_out`、`recoil_return` | 基础装填时间、沿炮塔朝向的有符号后坐距离及两段行程时间。时间非负，后坐距离非零时两段行程时间须为正 |
| `linked_turret` | `-1` 表示独立炮塔，其余值指向从零开始的独立主槽。自引用、环和多级链会被拒绝 |
| `flags` | `RW_TURRET_RETURN_TO_IDLE` 允许空闲回正，`RW_TURRET_ALIGNED` 记录本槽瞄准结果 |

活跃、存活且未运输的可接单单位在目标阶段前处理回正。非零锁定先趋零，归零当帧跳过回正。角差非零且小于半度时清角速度并锁定 20。单位启用攻击且目标阶段有效时，`T` 到期将主目标分给普通炮塔。目标在射程内或按挂载规则继承时，各独立槽按局部挂点和后坐偏移计算瞄准起点。正锁定至少延长到 70，负锁定阻止追踪。剩余角差绝对值严格小于容差才算瞄准。关联槽在主槽瞄准后跟随其角度。装填计时在追踪之后、单位位移之前趋零。

## 直射武器与投射物

启用炮塔调度后，调用 `rw_world_set_weapons(world,id,weapons,count)`，逐槽提供 `rw_weapon_state`。数量须与实际炮塔数相等。`rw_world_get_weapons` 在容量不足时返回 `RW_CAPACITY` 并写出所需数量。传零数量卸除武器后可关闭炮塔调度，已经发射的弹体仍独立推进。活目标命中前须装入生命值并启用生命周期，否则命中帧返回 `RW_NOT_FOUND`，可补齐配置后重试该帧。

| 布局 | 字节 | 字段与单位 |
| --- | ---: | --- |
| `rw_weapon_state` | 40 | `warmup` 当前预热，`warmup_delay` 阈值，`warmup_decay` 每步消退量，`reload_extra` 额外装填时间，`barrel_length` 炮管长，`spread` 主目标半径倍数，`projectile_speed` 弹速，`projectile_lifetime` 寿命，`damage` 标称伤害，`flags` 标志 |
| `rw_combat_stats` | 16 | `random_counter` 单位随机计数，`damage_dealt` 累计伤害，`kills` 击杀数，`health_delta_age` 生命变化量衰减计时 |
| `rw_projectile_state` | 52 | 发射者和目标 ID、零起始炮塔索引、世界坐标 `x/y`、高度、航向、瞄准偏移 `aim_x/y`、速度、剩余寿命、弹龄、伤害 |

武器字段遵循炮塔的浮点支持域。预热、阈值、消退量、散布、弹速和寿命非负。单位级的 `rw_world_set_combat_stats` / `rw_world_get_combat_stats` 读写统计，世界级的 `rw_world_set_random_seed` / `rw_world_get_random_seed` 读写有符号 32 位种子。默认值均为零。宿主可用 `rw_world_projectile_count` 和从零开始的 `rw_world_projectile_at` 按发射顺序读取当前在途弹体。

1. 先处理所有炮塔的瞄准，再按槽序检查目标和主槽朝向。任一有目标、已瞄准且装填完毕的槽都会保持全单位预热。其余帧逐槽按消退率趋零。
2. `RW_WEAPON_ENABLED` 允许发射。普通槽在预热不足时累加 `delta`，下次更新再判定，发射时清零。`RW_WEAPON_CONTINUOUS_WARMUP` 允许装填期间预热，发射时保留预热值。发射先写入 `reload_delay + reload_extra`，再按此时的后坐位置和炮管长取炮口。
3. 普通地面直射弹从零高度起飞，沿用本次瞄准偏移。对局种子、发射者 ID、坐标、单位随机计数、当前 tick 和槽索引决定下一发偏移。普通地面发射工厂保留单位随机计数。每次发射翻转 `RW_WEAPON_ALTERNATE`，当帧即扣装填计时。
4. 弹体在发射帧推进一次。命中使用移动前的水平距离平方，步长严格超过目标距离时收步并将判定距离置零。默认半径 6，建筑取 `max(6, radius * 0.8)`，护盾大于 `10 + damage` 时改取 `radius * 1.1`。更新后的高度差绝对值须小于 3。到期帧先判断命中。
5. 命中已死亡目标时跳过直接伤害，继续处理已配置的范围效果。负伤害分派为修复，普通非负伤害复用世界受击、死亡清理和建筑占位刷新。来源累计标称伤害，击杀时递增计数并派发 `RW_EVENT_KILLED_UNIT`（9），事件源为被击杀的单位。启用生命周期的存活对象在基础更新中按最大生命值和 `health_delta_age` 衰减 `health_delta`。

## 按目标类别切换弹种

`rw_world_set_ammo` 为每个已装武器槽复制一份 52 字节 `rw_weapon_ammo`。`RW_AMMO_ENABLED` 开启该槽弹种，`target_classes` 为零时适用全部目标，否则需与该槽目标的类别掩码相交。匹配后使用弹种的 `speed`、`lifetime`、`damage` 和 `flight`。`RW_AMMO_FROM_CENTER` 选择单位中心作为发射点，`RW_AMMO_NO_AIM_OFFSET` 使弹体直接追踪目标中心。其他情况沿用武器的炮口和当前瞄准偏移。`rw_world_get_ammo` 按容量返回配置。传入零槽或卸除武器可清空弹种。

`rw_world_projectile_flight_at` 使用与 `rw_world_projectile_at` 相同的序号。返回的 `rw_projectile_flight` 为 32 字节，普通直射弹返回零值。发射时复制飞行参数，之后的配置变更只影响新弹。

- `target_speed` 为正时，每次水平推进后以 `acceleration * delta` 向目标速度靠近。`RW_FLIGHT_BALLISTIC` 启用抛射，升降速度 `vertical_speed` 为负时使用当前弹速，此时原地爬升也可加速。
- 帧首高度严格超过 `move_height` 或已到顶点才允许水平移动。升至 `peak_height` 后引擎设置 `RW_FLIGHT_AT_PEAK`，该位只可读取。后续水平判定距离小于 20 时才向目标高度靠近。抛射命中读取本次升降前的高度差。
- `RW_FLIGHT_RETARGET` 在目标死亡后从当前航向前探 `retarget_lead`，反向遍历空间查询结果，在 `retarget_radius` 严格内圈按发射者的目标资格重选。同距保留先遇到者。发射者当前主目标可覆盖已有候选，后面更近的候选仍可取代它。没有合格候选时保留旧引用，下帧仍可重选。

## 弹体范围伤害与修复

`rw_world_set_weapon_area` 按槽装入 20 字节的 `rw_weapon_area`，每槽的全部弹种共用该配置。`rw_world_get_weapon_area` 读取已装入的槽。数量须与武器一致，传零槽或卸除武器可清空。发射时复制参数，后续换装只影响新弹。半径、最小半径和持续时间均为非负有限值，浮点支持域与武器一致。范围伤害为负时修复，伤害或半径为零时跳过范围查询。

`rw_world_projectile_area_at(world, ordinal, &area, hit_ids, capacity)` 读取同一弹体的 44 字节 `rw_projectile_area`。`hit_count` 是扩展期间已受影响的单位数，按首次范围命中排序。容量不足时返回 `RW_CAPACITY` 并写出范围状态。每个 ID 保留对应对象的引用直到这次扩展结束。

- 普通弹命中时固定爆心，先处理直击，再处理范围。主目标存活且符合条件时可再受一次范围效果。`RW_AREA_INSTANT` 在发射帧命中，以目标加瞄准偏移为爆心。`RW_AREA_ON_EXPIRY` 允许未直接命中的弹体在寿命耗尽时原地引爆。
- `duration` 为零时立即结算。正值从命中帧开始递减，当前波前半径为 `radius * (1 - remaining / duration)`。同一颗弹的范围效果对每个对象只结算一次。`RW_AREA_DELAYED` 改为等待计时归零后一次结算。期间弹体仍更新飞行状态，爆心固定，寿命归零后也会完成结算。
- 默认只影响敌方。`RW_AREA_FRIENDLY_FIRE` 额外允许本队和中立对象，`RW_AREA_NON_HOSTILE_ONLY` 只允许这两类，两者互斥。敌对关系由发射者当前队伍和 `RW_TARGET_TEAM_MASK` 决定。不同队的同盟、死亡与运输中对象排除。
- 默认按爆心高度是否至少为 5 匹配 `RW_UNIT_AIRBORNE`。`RW_AREA_AIR_AND_GROUND` 对两层生效，`RW_AREA_GROUND_ONLY` 只作用于地面，两者互斥。爆心高度至少为 -2 时，目标高度低于 -5 须有 `RW_AREA_UNDERWATER` 才可命中。
- `RW_AREA_EDGE_DISTANCE` 从圆心距离中扣除目标半径，最低为零。最小半径和波前边界均可命中。伤害系数为 `min(1, (1 - distance / radius) + 0.1)`，分母始终是完整半径。加 `0.1` 时升为双精度后转回单精度。`RW_AREA_NO_FALLOFF` 使用全额。

可用 `tools/compare_lifecycle.py --area-step` 对照原版弹体更新。自定义标签倍率、额外击退和持续射线仍待接入。

## 资源制造仪的死亡弹

`RW_INCOME_FABRICATOR_115` 与 `RW_DEATH_BUILDING` 同时生效时，建成的制造仪在正常死亡回调中向建筑中心发射瞬时地面弹。一级、二级、三级分别造成 350、450、850 点基础伤害，半径 90，扩展时间 35，允许友伤。未建成时跳过发射。回收及挂载级联中的强制移除绕过类型死亡回调。

建造者开工时会初始化制造仪的被动炮塔。宿主直接装入类型和建筑生命周期时，若尚未提供炮塔运动状态及目标槽，也会建立一个被动槽。槽位从角度 0 开始，以每单位时间 8 度向建筑朝向回正。预装炮塔使用首槽角度，仅装入目标槽或主动清空炮塔时使用建筑朝向。炮口沿当前角度前伸 1，随机计数按 Java `int` 累加发射者 ID 和 2。

`rw_projectile_state.target_id` 为零时，`rw_world_projectile_ground_at` 返回发射时的地面坐标。移除发射者残骸后仍可读取。对单位目标或无效序号返回 `RW_NOT_FOUND`。地面目标、炮口位置和引爆后固定的爆心可分别观察。

## 世界基础生命周期

先为活列表中的单位装入生命值，再调用 `rw_world_enable_lifecycle(world,id,policy,team_registered)`。`RW_DEATH_KEEP_WRECK` 决定是否保留在全对象列表，`RW_DEATH_CLEAR_COLLIDABLE` 清除碰撞标志，`RW_DEATH_BUILDING` 选择基础建筑死亡与地图通知，`RW_DEATH_IGNORE_HEALTH` 抑制生命耗尽触发的死亡；载具清舱的三个策略位见下节。宿主需要从单位定义提供这些能力，它们不代表任意具体类型的完整死亡回调。初始队伍登记值必须为 0 或 1。

启用操作拒绝重复启用、已死亡和带裸 ATTACHED 标志的单位。建筑必须先装入 `RW_FOOTPRINT_BUILDING` 足迹，同时选择 `RW_DEATH_BUILDING`，并属于 ORDERABLE、非 MOBILE 类别；足迹与策略不匹配返回 `RW_INVALID`。启用后不能通过装入生命值改写 `dead`，也不能改变建筑类别；ATTACHED 由下述双向挂载关系维护。

| 接口 | 行为 |
| --- | --- |
| `rw_world_damage` | 基础受击、类型生命检查与必要的死亡清理一起提交，使用世界时间；`death_requested` 报告类型策略处理后的实际请求 |
| `rw_world_kill` | 强制执行死亡入口；重复调用仍更新死亡时间，保留原版语义 |
| `rw_world_check_death` | 按类型检查生命；IGNORE_HEALTH 收敛负生命并跳过死亡，其余类型仅在未死亡且生命不大于零时调用死亡入口 |
| `rw_world_remove_object` | 执行原版普通移除，退出活列表和全对象列表，清订单与挂载，保留生命、死亡时间、目标及已有空间桶引用 |
| `rw_world_remove_wreck` | 移除已死亡对象的全对象登记，不改变原死亡时间；允许对仍被保留的移除对象重复调用 |
| `rw_world_get_object` | 读取活对象、残骸或尚未回收的移除对象的组合快照 |
| `rw_world_object_count` / `rw_world_object_id_at` | 按创建顺序枚举当前全对象列表，包括残骸 |
| `rw_world_team_unit_counts` | 读取已登记活单位的总数、建成数和未建成数 |

`RW_DEATH_IGNORE_HEALTH` 对应自定义类型 `bs`：生命检查时若 `health <= -1`，将其收敛到 -1，然后直接返回；正数、正负零及 (-1,0) 保留。类型分支先于死亡标志检查，因此已死亡对象也会收敛。零伤害同样调用类型检查；被抑制时不产生死亡事件、不退出活列表。显式 `rw_world_kill` 和挂载级联强制移除不受此策略影响。基础 `rw_health_damage` / `rw_world_health_damage` 仍只执行基础数值变换并报告原始死亡请求，不应用类型策略。

死亡先注销队伍、退出活列表，置 DEAD 并记录符号扩展后的 64 位世界毫秒时间。只有正生命值归零；负值及负零保留。随后移出空间桶，按策略保留残骸或从全对象列表移除，再清理已接入的订单、路径、候选和编队。退出活列表发生在重编队之前，保留其余单位的原遍历顺序。

可接单单位清除已交付航点和候选引用，保留待交付请求；对象离开活列表后不再接收路径。全对象列表中的残骸是引用回收的根，仍会保留最近攻击者等引用。移除残骸只取消列表登记；无引用时可在后续添加单位触发的回收中释放。`get_object` 不为调用者持有引用，后续回收后同一 ID 返回 `RW_NOT_FOUND`。

致死操作在已有双缓冲中修改状态，重编队分配失败时生命值、列表、空间桶、组号和输出全部保持原状；已交付路线只在成功提交后释放。强制死亡、检查和移除同样验证浮点环境。未启用生命周期或未知 ID 返回 `RW_NOT_FOUND`。同一世界由宿主串行访问。

`rw_lifecycle_state` 依次保存 `int64_t death_ms` 和四个 `uint32_t`：`listed`（活列表）、`present`（全对象列表）、`removed`（已执行对象移除）、`team_registered`。在已验证的 x64 ABI 上为 24 字节、8 字节对齐。`rw_object_state` 顺序包含单位、碰撞、生命值、生命周期、编队、移动订单和路径状态，大小 416 字节、对齐 8 字节；生命周期字段偏移为 296。两个大小查询函数供 FFI 校验；这些布局不是存档格式。

队伍三项计数从登记状态与建造进度投影，不包含收入、资源、标签、自定义单位统计或其他原版队伍缓存。自定义事件目前仅支持 `rw_lifecycle.h` 定义的能量增量和无载荷自身/事件源消息；类型专属模拟副作用、完整目标资格和死亡后逐帧行为仍未实现；显式卸载的通用寻位与驶离流程已接入。

`rw_world_remove_object` 要求对象已启用生命周期；存活对象被普通移除后仍可保持 `dead=0`，已有桶引用也不会被下一次常规空间刷新清除。空间桶因此同样是回收根；后续死亡入口摘桶并消除其他引用后，该对象才能被回收。`rw_world_remove_wreck` 额外要求已死亡。两者均不清主攻击目标和炮塔目标。既有管理接口 `rw_world_remove` 仍标记 DEAD、摘桶并释放移动资源，不记录死亡时间；无订单对象的候选保持原值。

### 挂载关系与级联清理

先启用双方生命周期，用 `rw_world_configure_attachments` 装入父类型槽定义，再调用 `rw_world_attach`。配置接受 0..32768 个槽，每槽保活值及 `collidable_on_detach` 只接受 0/1；对象必须存活、可接单、未挂在其他对象下且从未使用自身槽列表。世界复制配置，失败保留旧定义。挂载要求双方仍在活列表，拒绝自挂载、循环、占槽和重复挂载；允许并保留已装入的真实运输引用，只有裸 TRANSPORTED 标志的子单位返回 `RW_INVALID`。

`rw_attachment_state` 为 28 字节、4 字节对齐，`rw_attachment_slot` 为 8 字节。无父时 `parent_id=0`、`slot=-1`；首次挂载前 `attached_ms=-9999`。挂载记录当前世界毫秒时间并清除子碰撞标志。解绑清双向关系，保留挂载时间，按类型能力和当前死亡状态重算碰撞；不恢复挂载前的标志。已无父的对象再次解绑成功且不改变状态。生命周期单位的 ATTACHED 是只读投影，`rw_world_set` 不能绕过关系接口改写它。

`slot_count` 是类型定义槽数；`stored_slot_count` 是实际父列表曾增长到的长度，解绑空槽不使其缩短。父首次写入槽时保存当前方向到 `parent_heading`。`rw_world_get_attachments` 返回全部定义槽；容量不足返回 `RW_CAPACITY`，只更新状态中的所需数量，槽输出保持不变。允许先以 `slots=NULL,capacity=0` 查询，再分配数组重读。

父死亡或移除按末槽到首槽、深度优先处理子单位，先解绑，再按 `keep_alive_when_parent_dies` 决定是否强制死亡。非保活子走原版强制移除路径，绕过自身保残骸、清碰撞和建筑地图通知策略；保活子保留生命和活列表登记。父在子槽处理后解除自己的挂载。世界使用预分配栈处理深链，所有父子和目标数组变更共用一个事务，任一分配失败时整体回滚。

当前支持挂载解绑的有限事件监听及下述建造进度传播、空间更新、目标赋值和货舱补槽。按类型自动创建子单位、完整目标资格、无目标时重置转向、炮塔联动和类型核爆等仍待实现；通用卸载寻位、原位卸载和驶离订单已接入。

### 建造进度和创建阶段挂载

`rw_world_set_build_progress` 调整已启用生命周期的活单位主进度。首次达到或超过 1 时进度写为 1，已完工时再次传入大于等于 1 的值保留原值。跨越阈值的两个方向均重新登记单位并同步 ACTIVE。直接装入生命快照仍使用 `rw_world_set_health`，保留超过 1 的原始值和原有登记状态。

`rw_world_set_paid_build_progress` / `rw_world_get_paid_build_progress` 单独访问已结算进度，默认值为 1。两种进度都须有限且绝对值不超过 1,000,000。主动修改主进度不会结算资源，也不改已结算进度。

`rw_world_set_attachment_build` 在首次挂载前复制每槽的 `createIncompleteIfParentIs`，数量须等于非零定义槽数，每项为 0 或 1。默认全开，重新配置未使用的槽定义会恢复默认值。开启时，创建阶段仅在父未完工时传播，普通更新仅在子未完工时传播。两处都用父主进度调整子主进度，并把父主进度的原始值写入子已结算进度。

`rw_world_attach_created(world,parent_id,child_ids,count)` 接受宿主已经创建并启用生命周期的子单位，每个定义槽对应一个 ID，0 表示跳过。按槽逆序挂载，时间置为 -9999 以跳过平滑。有新增挂载才在整批结束后更新一次父组件。任一失败均回滚本次关系和状态变化，保留宿主传入的对象。普通 `rw_world_attach` 仍记录当前毫秒时间，等待下一次组件更新才传播。

### 挂载空间变换

`rw_attachment_transform` 大小 32 字节、对齐 4 字节，依次包含六个 float：`x`、`y`、`height`、`blend_duration_ms`、`idle_dir`、`idle_dir_reversing`，以及两个 uint32_t：`rotate_with_parent`、`lock_rotation`。`rw_attachment_transform_size()` 供 FFI 检查布局。位置偏移沿用原版槽坐标：父朝向为零时，槽 `y` 沿世界 x 方向，槽 `x` 沿世界 y 方向。

`rw_world_set_attachment_transforms(world,id,transforms,count)` 在槽定义配置后、首次使用父槽前调用，数量必须非零且等于定义槽数。世界复制配置；失败保留旧配置。两个标志只接受 0/1，混合时限须有限且非负，其余 float 须有限且绝对值不超过 1,000,000。重新配置尚未使用的槽定义会清除旧空间配置。

高度由世界持有，初始为零，通过 `rw_world_set_height` / `rw_world_get_height` 访问，残骸或仍被引用保留的对象也可访问。高度支持域同其他位置值，不改变现有 `rw_object_state` 布局。

`rw_world_update_attachments(world,parent_id)` 使用当前世界时间更新一个父单位，不推进时钟或空间桶。只配置了非空槽定义也可调用。未知 ID 或既无槽又未配置运输引用时返回 `RW_NOT_FOUND`。已死亡父单位成功返回且不改变子状态。活父先补槽，再更新已有子槽。补槽及解绑可能分配数组和事件队列，失败时槽位、货舱、事件、建造进度、队伍登记、位置、高度、方向、目标、计时、运输引用及父方向历史全部回滚。`rw_world_step` 在每个父单位移动之后自动执行同一更新，包括未建成或运输中的父单位。宿主使用 `step` 时不应再次调用单父入口。嵌套更新遵循世界创建顺序。

槽从末尾向前更新。混合窗口要求挂载时间非负，并包含起止两端；结束时间按 Java float 转 int 和有符号 32 位回绕计算。窗口内每次向目标推进 5%，不乘帧步长，零步长也更新；窗口外直接写目标。锁定旋转优先于随父旋转，并按父倒车状态选择 idle direction。建筑子单位保持原朝向，非移动的普通单位仍参与旋转。类型专属炮塔、腿状态和目标行为不在此空间接口范围内。

### 挂载目标赋值

`rw_world_set_attachment_targets(world,id,flags,count)` 在首次使用父槽前装入各槽的目标规则，数量必须非零且等于定义槽数。世界复制数组，分配失败保留旧配置；重配槽定义同时清除空间与目标规则。未知位返回 `RW_INVALID`，无需配置空间变换也可更新目标。

| 标志 | 挂载阶段行为 |
| --- | --- |
| `RW_ATTACHMENT_ONLY_PARENT_TARGET` | 无条件复制父主目标，并将子索敌计时置为 5；父目标为空时也清空子目标并置计时 |
| `RW_ATTACHMENT_INHERIT_TARGET_IF_EMPTY` | 仅子主目标为空时复制父主目标，保持原计时 |

同槽先执行强制覆盖，再执行空目标继承，均位于该槽空间更新之后。复制的目标参与现有对象引用回收；它们与空间变换及帧末事件处理共用事务。这里对应原版槽 K 和 L 的赋值部分，不执行 J 的攻击资格筛选，也不包含 L 在武器阶段的有效性和距离豁免。

### 运输父引用与挂载传播

`rw_world_set_transport_parent(world,id,parent_id)` 装入真实运输父引用，0 表示空引用，非零 ID 必须是保留对象；不存在返回 `RW_NOT_FOUND`。该操作不执行装载、卸载或货舱变更，也不限制对象关系为树。`rw_world_get_transport_parent` 读取引用，首次装入前返回 `RW_NOT_FOUND` 且不写输出。两接口不分配内存，可访问残骸及尚未回收的移除对象。

首次装入后，`RW_UNIT_TRANSPORTED` 由引用是否非空派生，`rw_world_set` 拒绝单独改变它。旧移动接口仍可使用裸标志；它无法表示真实运输父身份，因此已配置运输的挂载父遇到带裸标志且未装入引用的子单位时返回 `RW_INVALID`，整个更新回滚。引用纳入对象回收追踪，解绑和死亡不自行清空该独立关系。

父单位已装入运输引用时，每个子槽在空间更新之前传播：父运输引用非空且子为空时复制；子已有引用时保留；父为空时清除子指向其他对象的引用，但保留子直接指向挂载父的引用。传播同时更新标志并参与单父/整帧回滚。原版附带的取消前端选择不属于本引擎范围。货舱有序成员与补槽见下节；载具类型死亡副作用仍待实现。

### 有序货舱与自动补槽

`rw_world_set_cargo(world,id,ids,count)` 复制有序成员快照，`count=0` 清空。每个成员必须是世界保留对象，重复成员和自身引用按原序保留；未知 ID 返回 `RW_NOT_FOUND`。此操作不修改运输父、挂载或队伍，不派发装卸事件。`rw_world_get_cargo` 初始读取空列表；容量不足返回 `RW_CAPACITY` 且只写实际 `count`，其他错误不改输出。成员引用参与对象回收，分配失败保留旧列表。

`rw_world_set_attachment_cargo(world,id,enabled,count)` 在首次挂载前复制每槽的 `addTransportedUnits` 开关，数量必须非零且等于定义槽数，元素只接受 0/1。更新按槽正序，对每个启用的空槽从货舱头部选择可下令、尚未挂载且非自身的成员；候选须已启用生命周期，缺失返回 `RW_NOT_FOUND`，会产生挂载循环则返回 `RW_INVALID`。成功建立双向挂载后清运输父，保留货舱顺序，再进行原有逆序子更新。已死亡候选也可能先补入，再于同次逆序更新中解绑。

解绑时若货舱含该子单位，只移除首个匹配项，保持其余顺序。依次向父入队 `RW_EVENT_TRANSPORT_UNLOADED_OR_REMOVED`（源为子）、向子入队 `RW_EVENT_LEFT_TRANSPORT`（源为父），再按规则处理空舱换队。此时槽仍指向该子单位。最后清槽并向父入队 `RW_EVENT_ATTACHMENT_REMOVED`（源为父）。独立运输引用不随解绑清空。这些成员与事件变更共用生命周期或帧事务。

`rw_world_load_cargo_unchecked(world,parent_id,child_id)` 直接覆盖子的运输父并向货舱末尾追加子 ID。处理装入换队后，先向父派发 `RW_EVENT_TRANSPORTING_NEW_UNIT`（源为子），再向子派发 `RW_EVENT_ENTERED_TRANSPORT`（源为父）。调用方负责资格和容量判断。重复装入会保留重复项，切换运输父不清理旧载具的舱单。

`rw_world_remove_cargo(world,parent_id,child_id)` 比对真实运输父。不匹配时返回 `RW_OK`，状态和事件不变。匹配时移除首个对应的舱单成员、清空运输父并按父子顺序派发上述两种离舱事件。即使舱单缺少该成员，仍清引用并派发事件。挂载、位置和订单均保持原样。

两种操作都要求双方为保留对象，缺失返回 `RW_NOT_FOUND`。货舱、引用、队伍、登记和事件一起提交，分配失败时一起回滚。卸载入口已支持寻位、受阻回舱、原位卸载和驶离订单；归零帧保留载具排除，下一次有效更新清除。

`rw_world_get_unload_state` 读取卸载留下的载具引用和剩余时间。普通卸载的初始时间为 45，挂载槽原位卸载为 85。卸载返回时保留原有 `unit.excluded_id`。后续 `rw_world_step` 只在乘员具备 `ORDERABLE`、`ACTIVE`，且未死亡、未运输时递减计时并复制载具到 `excluded_id`。计时归零的这次更新仍排除载具，下次符合条件的更新才清除。未建成、再次入舱和死亡会暂停这些更新，非 `ORDERABLE` 对象仅保存待避碰状态。

`rw_world_collide` 独立执行碰撞阶段，不同步或递减卸载状态。卸载后直接调用它时，真实重叠的父子仍可能互相推开。使用 `rw_world_step` 执行整帧，会先按上述条件更新单位排除状态，再执行碰撞。

### 自定义载具的装载资格与占格

宿主把解析后的规则交给 `rw_world_set_transport_rules(world,id,&rules,tags)`。每次替换都复制完整规则和标签，卸载状态或单位标签改变时需重新传入。未配置时容量为 0、自身占 1 格，其余字段为零。显式传入的零占格会保留。`rw_transport_rules_size()` 返回 24 字节。

| 字段 | 类型 | 含义 |
| --- | --- | --- |
| `capacity` | `int32_t` | 载具总容量，0 表示不能装入，负数非法 |
| `slots_needed` | `int32_t` | 该单位作为货物时占用的格数，保留零和负值 |
| `flags` | `uint32_t` | 下表标志按位或，未定义位非法 |
| `movement_mask` | `uint32_t` | 允许的 `1u << RW_MOVE_*` 组合，0 表示不限，仅低 8 位有效 |
| `tag_count`、`accepted_tag_count` | `uint32_t` | 自身标签数和接收标签数，合计不超过 `INT32_MAX` |

`tags` 连续存放两段稳定的非零 `uint32_t` ID，先自身标签，再接收标签。总数为零可传空指针。载具接收标签非空时，候选自身标签至少命中一项。C 和 Rust 调用方须提供足长数组，Java 绑定和 Python 的 `set_transport_rules` 在进入 C 前检查长度。替换失败保留原规则。

| 标志 | 值 | 作用 |
| --- | ---: | --- |
| `RW_TRANSPORT_COUNT_UNITS` | 1 | 成员和新候选各占一格 |
| `RW_TRANSPORT_UNLOADING` | 2 | 载具正在卸载，拒绝装入 |
| `RW_TRANSPORT_ALLOW_NEUTRAL` | 4 | 队伍为 -1 的载具可接收其他队伍的候选 |
| `RW_TRANSPORT_BLOCK_AIR_WATER` | 8 | 拒绝移动类型为 AIR 或 WATER 的自定义单位 |
| `RW_TRANSPORT_BLOCK_CARRIERS` | 16 | 拒绝容量大于零的候选 |
| `RW_TRANSPORT_CANNOT_BE_LOADED` | 32 | 候选自身的特殊禁运状态，由宿主提供 |
| `RW_TRANSPORT_ADOPT_TEAM` | 64 | 中立载具装入后采用乘员队伍 |
| `RW_TRANSPORT_NEUTRAL_WHEN_EMPTY` | 128 | 离舱事件后若舱单为空，载具回到队伍 -1 |
| `RW_TRANSPORT_KEEP_CARGO_TEAM` | 256 | 载具换队时跳过货舱成员传播 |

`rw_world_cargo_slots_used(world,id,&used)` 读取有符号占格数。默认每次按舱序累加成员当前的 `slots_needed`，重复成员分别计入。累计和加入候选时都按 Java 32 位有符号整数回绕，结果不超过容量即可通过容量检查。

`rw_world_can_load_cargo(world,parent_id,child_id,allow_other_team,&allowed)` 只读检查资格。载具必须建成（ACTIVE）、容量非零、未在卸载且能容纳候选。双方须同队，除非中立载具满足上表条件或 `allow_other_team=1`。该参数只接受 0/1，仅豁免队伍检查。候选还须通过标签、移动类型和禁运检查，不能是载具自身、建筑、已在运输或已挂载的单位。移动类型取自 `rw_terrain_state`，建筑取自 `RW_FOOTPRINT_BUILDING`。不另设候选完工或存活条件。

`rw_world_try_load_cargo(world,parent_id,child_id,allow_other_team,&loaded)` 先执行同一检查，通过后用直接装入事务更新运输父、成员、队伍和事件。查询通过或装入成功返回 `RW_OK` 并写 1。资格不符返回 `RW_OK` 并写 0，世界状态和事件不变。对象缺失、参数非法或分配失败均返回相应错误并保留输出。

### 中立载具换队

跨队资格与换队策略独立。仅开启 `ALLOW_NEUTRAL` 时，载具装入后仍为中立。仅开启 `ADOPT_TEAM` 时，跨队装入仍需调用方豁免资格中的队伍检查。直接装入与通过资格检查的装入都在父子装入事件之前处理换队。显式移出或解绑产生的离舱事件之后，再检查 `NEUTRAL_WHEN_EMPTY`。单独设置运输规则、运输父、货舱快照或整舱清空均不会触发换队。

换队遇到同队对象就跳过整个分支。其余对象先改变队伍，已启用生命周期且未死亡的对象重新登记，包括普通移除后仍保留的活对象。随后按舱序传播，再按槽号从小到大传播，最后向当前对象派发无来源的 `RW_EVENT_TEAM_CHANGED`（8）。同一对象经重复成员、环或多个关系到达时只换队一次。空间桶在下次常规刷新时更新。视野刷新和完整队伍经济缓存尚未接入。

`rw_world_set_attachment_keep_team(world,id,enabled,count)` 在首次挂载前复制每槽的 `onParentTeamChangeKeepCurrentTeam`，数量必须等于非零定义槽数，每项仅接受 0 或 1。默认全关，重新配置槽定义时恢复默认值。开启时仅跳过该槽的传播。若同一子单位还在货舱，须另设 `KEEP_CARGO_TEAM` 才能同时跳过货舱传播。

### 载具清舱与死亡顺序

`rw_world_clear_cargo(world,id,kill_contents)` 按舱序清除货物运输父，并写入父朝向后方 9 单位的 XY，保持高度与朝向，最后清空舱单。重复成员逐次处理；自身引用改变父位置后，后续成员使用改变后的位置。清舱不解绑、不派发卸载事件、不推进时间或刷新空间桶。`kill_contents` 只接受 0/1；为 1 时只将每个成员生命设为 -1，不立即执行死亡。未知对象或需要生命值但尚未装入时返回 `RW_NOT_FOUND`；坐标越过支持域返回 `RW_INVALID`。任何错误均回滚整次清舱。

| 策略 | 生命周期行为 |
| --- | --- |
| `RW_DEATH_CLEAR_CARGO` | 死亡及普通移除自动清舱，未建成载具直接移除 |
| `RW_DEATH_KILL_CARGO` | 清舱时将货物生命设为 -1，要求同时启用 CLEAR_CARGO |
| `RW_DEATH_DEFER_CARGO` | 建成载具死亡时保留货舱，要求 CLEAR_CARGO 与 KEEP_WRECK |

载具策略暂不与基础 BUILDING 回调组合。普通移除先清舱，再逆序清理挂载；死亡先清理挂载，再清剩余货物，因此两条路径的卸载事件、保活子生命和位置可能不同。非保活子载具的强制移除仍清舱，忽略其 DEFER_CARGO。清舱与全部父子生命周期副作用共用事务，分配失败也整体回滚。管理移除 `rw_world_remove` 保持原有契约，不自动清根对象货舱。

`rw_world_set_cargo_condition` 可为自动清舱注册父对象条件回调。回调只在非空舱开始清舱时求值一次，返回 0/1 覆盖 `RW_DEATH_KILL_CARGO` 的静态结果，负值使整个生命周期事务回滚，大于 1 返回 `RW_INVALID`；显式 `rw_world_clear_cargo` 仍只使用其 `kill_contents` 参数。重入同一 world 的写入或懒写 API 返回 `RW_INVALID`；world 和所属路径任务的 void destroy 在回调期间不释放资源，须在回调结束后重新调用。函数和 context 为借用引用。DEFER_CARGO 只保留死亡时货舱；基础坠落会在跨帧落地时清舱，落在液体上的残骸继续下沉至完成，非液体残骸落地后完成。生命死亡抑制已支持 IGNORE_HEALTH；自定义受击的护甲、转伤、不可受伤规则、核爆及其他创建副作用仍待实现。

### 基础建筑死亡

建筑在 `build_progress < 1` 时跳过完成建筑回调，忽略 KEEP_WRECK 和 CLEAR_COLLIDABLE：从全对象列表移除，但保留原碰撞标志。完成建筑按这两项策略处理残骸。死亡事务提交后自动通知已装入的地图代价层；未装入代价层不影响死亡提交。通知按配额刷新建筑占位及陆地、悬浮、越崖、越崖涉水的局部净空，水面层保留旧净空。成功帧末补算超额建筑占位；对应层的紧急路径请求发现跳过净空更新时，也会重建该层建筑占位与全图净空，可能早于帧末。死亡成功不等于全部地图缓存立即更新，具体配额见 [世界接口](world.md#动态占位与直线查询)。

重复 `rw_world_kill` 仍通知地图；未触发死亡的 `check_death` 和受击不会通知。`rw_world_remove` 与移除残骸不执行建筑死亡通知，宿主如需刷新，应显式调用全量重建。地图更新在死亡事务成功后执行，不分配内存；死亡失败时地图内容与通知配额均不变。当前不包含原版建筑通知中的队伍/AI 回调、工厂队列或自定义事件。

## 参考与验证边界

`ReferenceHealth` 执行真实基础方法。死亡检查仍由原版执行，但夹具覆盖完整死亡入口，仅记录其被调用，因此连续轨迹可继续操作生命已归零、`dead` 仍为 0 的状态。这用于验证基础变换，不是实际单位死亡后的行为。

APK 将修复内联到弹道入口，夹具通过该真实入口执行非零修复，目标死亡标志为 0、攻击者为空；零修复边界只在桌面与 HPS 随包运行库执行。APK 字节码在 JVM 上运行，尚不覆盖 Android ART。

真实 HPS 另在宿主游戏线程中用正常构造的单位与弹道对象执行非致死轨迹，不替换伤害方法；验证单位/弹道活列表不变并恢复时钟。输入生命提高至 100,000 以避免世界死亡副作用。计数、构建哈希和执行参数见 [验证记录](validation.md)。完整战斗和整局验收仍属于最终目标。

```sh
python tools/compare_combat.py --desktop "C:/path/Rusted Warfare" --hps-zip "C:/path/RW-HPS-Private-master.zip" --asm-jar "C:/LIbs/asm.jar" --apk-jar ".local/reference/apk.jar" --samples 2000 --steps 600
```

可用 `--seed`、`--java-mode interpreted`、`--library` 指定其他种子、解释模式和编译器产物。报告与原始输出只保存在 `.local`；首次差异包含输入行、轨迹步数及原始位值。

生命周期夹具 `ReferenceLifecycle` 保留原版死亡、检查、移除、队伍注销和编队方法，类型回调只控制是否保留残骸。它比较活列表/全对象顺序、生命值、64 位死亡时间、登记状态、空间桶、订单/路径计数、候选计数与编队状态；不证明类型回调的其余副作用或整局一致。实际 HPS 另正常构造六个重型坦克，运行真实受击和残骸回调，采样后恢复宿主列表与计数。具体数量见 [验证记录](validation.md)。

```sh
python tools/compare_lifecycle.py --desktop "C:/path/Rusted Warfare" --hps-zip "C:/path/RW-HPS-Private-master.zip" --asm-jar "C:/LIbs/asm.jar" --apk-jar ".local/reference/apk.jar" --scenes 96 --seed 115
```

加 `--targets` 可比较主攻击目标、实际/已分配炮塔数量及全部目标槽位，覆盖空数组、尾槽、自引用、循环引用、死后重新装入目标再移除等状态。实际 HPS 另通过重型坦克的真实炮塔数组扩容方法设置三个槽位，保持真实实际炮塔数为一，并执行原版死亡与移除入口。

加 `--buildings` 使用真实基础建筑死亡入口，比较完成/未完成、残骸策略、重复死亡、通知配额及八层完整地图代价，可与 `--targets` 合用。实际 HPS 另正常构造六个炮塔建筑，记录真实足迹与锚点，执行真实类型回调。测试中的全量重建额外执行原版水面净空初始化，单建筑通知仍只刷新原版指定的四类净空。

加 `--attachments --targets` 使用真实自定义单位挂载、解绑及死亡方法，比较嵌套槽、保活、普通移除、已登记队伍及带订单子单位的重编队。实际 HPS 正常创建 `modularSpider` 和六个自动子单位，采样后恢复对象、事件、投射物和 ID 分配器。C 重放使用已装入的真实初始状态；参考侧核爆生成断言只证明宿主执行了类型回调，不代表 C 已实现核爆。

加 `--attachment-transforms` 调用原版挂载组件，比较位置、高度、平滑窗口、倒车方向、父角差与嵌套调用顺序。夹具明确关闭货舱、目标继承等其他组件功能，并在两侧相同阶段刷新空间索引；此项覆盖空间变换，不能替代完整挂载或整局验收。

加 `--attachment-targets` 在空间场景上配置 K/L，覆盖四种标志组合、空/非空目标、自引用、嵌套和计时原始位；J 明确关闭。真实 HPS 另在游戏线程临时配置六个真实槽的 K/L/J，完成采样后恢复原定义并断言恢复成功。受控采样不等同于默认 J 或完整武器行为。

加 `--attachment-transport` 在同一场景中装入真实运输引用，比较嵌套、保留已有引用、父退出运输及空间/目标组合更新。真实 HPS 直接装入 `cN` 后调用原版组件，这验证引用传播，不代表货舱装卸行为。

加 `--attachment-cargo` 比较货舱顺序、空槽选择、非可下令/已挂载成员跳过、重复及死亡货物、运输引用清空、解绑事件与处理顺序。真实 HPS 在正常创建的七个对象上装入货舱并控制补槽开关，调用真实组件与解绑入口，最后恢复共享配置；卸载寻位与载具死亡清舱分别验收。

加 `--cargo-transfer` 比较直接装入、重复成员、运输父切换、首项移除、父子事件和事件源消息。向错误载具请求移出时，原版会记录 `Unit is not being transported`，夹具会继续核对操作前后的状态。

加 `--cargo-load` 比较原版自定义载具的资格查询、装入尝试、实际占格和事件。生命周期命令 `transportRules` 接收十进制单位 ID、按结构顺序排列的六个十六进制字及两段标签字。`movement` 只改移动类型。`canLoadCargo`、`tryLoadCargo` 和 `cargoSlots` 的返回结果按调用顺序追加到同一场景的下一次 `dump` 末尾。

加 `--cargo-team` 比较中立装入、空舱移出、解绑和死亡时的队伍、登记计数及事件顺序。`attachmentKeepTeam` 接收单位 ID、槽数和每槽一个十进制开关。`teamState` 无参数，启用后在本场每个对象的基础状态末尾追加实际队号，便于与空间桶中的队号分别核对。

加 `--attachment-build` 用预置子实例驱动原版创建组件，再走普通挂载及逐次进度调整。比较独立已结算进度、跨阈值登记、槽时间和位置。实际 HPS 另由真实类型创建六个子单位，控制六个槽的继承开关，结束后恢复共享定义。

加 `--cargo-death` 保留非空货舱执行普通移除、死亡、致死受击、延后清舱和直接清舱，覆盖未建成、无残骸、重复/自身成员、挂载保活与待死亡检查。夹具调用桌面真实 `h(bool)` 或 APK 内联后的 `di()`；未建成场景配置原版 NONE 效果，不替换死亡/移除方法。真实 HPS 另采样十组清舱场景；其原生附属件的 `bs` 抑制生命检查，因此对待死亡附属件后续使用显式强制死亡。计数与未覆盖项见[验证记录](validation.md)。

加 `--health-death` 对照真实自定义生命检查和基础受击后的虚调用，覆盖正负零、-1 邻界、已死对象、零/致死伤害、清舱后检查和挂载强制移除。真实 HPS 使用原生启用 bs 的附属件，执行清舱后检查、零伤害和显式强制死亡；不修改 bs，也不将尚未移植的自定义受击策略纳入此次对照。
