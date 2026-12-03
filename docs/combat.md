# 基础生命值、护盾与死亡生命周期

`rw_combat.h` 提供原版基础单位的受击、修复计算及世界持有的生命值状态。`rw_lifecycle.h` 在世界中接入基础死亡、残骸和编队清理。它们是战斗模块的基础，尚不包含武器、弹道、装甲、自定义事件或击退。Rust、Java、Python 绑定直接调用同一 C ABI。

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

## 世界基础生命周期

先为活列表中的单位装入生命值，再调用 `rw_world_enable_lifecycle(world,id,policy,team_registered)`。`policy` 为 `RW_DEATH_KEEP_WRECK` 与 `RW_DEATH_CLEAR_COLLIDABLE` 的组合：前者决定是否保留在全对象列表，后者清除碰撞标志。宿主需要从单位定义提供这两项能力，它们不代表任意具体类型的完整死亡回调。初始队伍登记值必须为 0 或 1。

启用操作拒绝重复启用、已死亡、建筑足迹和 ATTACHED 单位；启用后不能通过装入生命值改写 `dead`，也不能改成建筑足迹或 ATTACHED。这些分支需要专属回调，当前返回 `RW_INVALID`，不会静默按普通单位处理。

| 接口 | 行为 |
| --- | --- |
| `rw_world_damage` | 基础受击与必要的死亡清理一起提交，使用世界时间；输出同 `rw_damage_result` |
| `rw_world_kill` | 强制执行死亡入口；重复调用仍更新死亡时间，保留原版语义 |
| `rw_world_check_death` | 仅在未死亡且生命不大于零时调用死亡入口；重复检查不改死亡时间 |
| `rw_world_remove_wreck` | 移除已死亡对象的全对象登记，不改变原死亡时间；允许对仍被保留的移除对象重复调用 |
| `rw_world_get_object` | 读取活对象、残骸或尚未回收的移除对象的组合快照 |
| `rw_world_object_count` / `rw_world_object_id_at` | 按创建顺序枚举当前全对象列表，包括残骸 |
| `rw_world_team_unit_counts` | 读取已登记活单位的总数、建成数和未建成数 |

死亡先注销队伍、退出活列表，置 DEAD 并记录符号扩展后的 64 位世界毫秒时间。只有正生命值归零；负值及负零保留。随后移出空间桶，按策略保留残骸或从全对象列表移除，再清理已接入的订单、路径、候选和编队。退出活列表发生在重编队之前，保留其余单位的原遍历顺序。

可接单单位清除已交付航点和候选引用，保留待交付请求；对象离开活列表后不再接收路径。全对象列表中的残骸是引用回收的根，仍会保留最近攻击者等引用。移除残骸只取消列表登记；无引用时可在后续添加单位触发的回收中释放。`get_object` 不为调用者持有引用，后续回收后同一 ID 返回 `RW_NOT_FOUND`。

致死操作在已有双缓冲中修改状态，重编队分配失败时生命值、列表、空间桶、组号和输出全部保持原状；已交付路线只在成功提交后释放。强制死亡、检查和移除同样验证浮点环境。未启用生命周期或未知 ID 返回 `RW_NOT_FOUND`。同一世界由宿主串行访问。

`rw_lifecycle_state` 依次保存 `int64_t death_ms` 和四个 `uint32_t`：`listed`（活列表）、`present`（全对象列表）、`removed`（已执行对象移除）、`team_registered`。在已验证的 x64 ABI 上为 24 字节、8 字节对齐。`rw_object_state` 顺序包含单位、碰撞、生命值、生命周期、编队、移动订单和路径状态，大小 416 字节、对齐 8 字节；生命周期字段偏移为 296。两个大小查询函数供 FFI 校验；这些布局不是存档格式。

队伍三项计数从登记状态与建造进度投影，不包含收入、资源、标签、自定义单位统计或其他原版队伍缓存。建筑/挂载死亡、炮塔与攻击目标、自定义事件、类型专属模拟副作用、死亡后逐帧行为仍未实现。管理接口 `rw_world_remove` 的既有语义与此死亡入口分别保留，不能把管理移除当成原版死亡。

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
