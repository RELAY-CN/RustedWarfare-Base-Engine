# 基础生命值与护盾

`rw_combat.h` 提供原版基础单位的受击、修复计算。它是战斗模块的基础，尚未接入世界死亡生命周期，也不包含武器、弹道、装甲、自定义事件或击退。Rust、Java、Python 绑定直接调用同一 C ABI。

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

`death_requested` 仅在 `dead == 0 && health <= 0` 时为 1。此函数不会设置 `dead` 或移除单位。原版完整死亡入口还会处理活列表、空间索引、炮塔目标、尸体、队伍、编队等副作用；这些需要由后续世界生命周期完成。基础方法没有已死亡目标过滤，调用方不能将它直接等同于完整弹道命中。

以下运算顺序来自真实方法的比较，不能按通常的伤害公式简化：

- `build_progress < 1` 时伤害乘 1.75，然后才消耗护盾。
- 护盾不足时按旧护盾乘吸收倍率扣剩余伤害；足够时按伤害本身乘吸收倍率扣除。
- 生命不足时先置零，再把当前生命加到 `health_delta`；恰好清零走另一分支。
- 修复护盾即使超过护盾缺口，仍从剩余修复量扣除完整的倍率修复量乘吸收倍率。

`rw_health_repair(state, amount, factors)` 要求 `amount >= 0`，先修护盾，再修生命；倍率可以为负。不会更新受击时间、来源、`health_delta` 或死亡标志，也不触发死亡请求。这里没有加入原版基础方法不具备的“复活”规则。

## 错误与支持域

状态、输入伤害/修复量和倍率必须为有限值且绝对值不超过 1,000,000。输出状态仍须位于这一支持域；返回的剩余伤害只要求有限。此范围是 C 接口的支持边界，不代表所有原版 Mod 都满足该限制。

必需指针为空、输入非法、状态和输出或倍率发生内存重叠，返回 `RW_INVALID`；不支持的浮点环境返回 `RW_FLOAT_ENV`。指针必须指向有效、正确对齐、相应可读/可写的对象。失败时状态与结果全部保持原状；成功后一次提交局部计算结果。函数没有堆分配。

## 参考与验证边界

`ReferenceHealth` 执行真实基础方法。死亡检查仍由原版执行，但夹具覆盖完整死亡入口，仅记录其被调用，因此连续轨迹可继续操作生命已归零、`dead` 仍为 0 的状态。这用于验证基础变换，不是实际单位死亡后的行为。

APK 将修复内联到弹道入口，夹具通过该真实入口执行非零修复，目标死亡标志为 0、攻击者为空；零修复边界只在桌面与 HPS 随包运行库执行。APK 字节码在 JVM 上运行，尚不覆盖 Android ART。

真实 HPS 另在宿主游戏线程中用正常构造的单位与弹道对象执行非致死轨迹，不替换伤害方法；验证单位/弹道活列表不变并恢复时钟。输入生命提高至 100,000 以避免世界死亡副作用。计数、构建哈希和执行参数见 [验证记录](validation.md)。完整战斗和整局验收仍属于最终目标。

```sh
python tools/compare_combat.py --desktop "C:/path/Rusted Warfare" --hps-zip "C:/path/RW-HPS-Private-master.zip" --asm-jar "C:/LIbs/asm.jar" --apk-jar ".local/reference/apk.jar" --samples 2000 --steps 600
```

可用 `--seed`、`--java-mode interpreted`、`--library` 指定其他种子、解释模式和编译器产物。报告与原始输出只保存在 `.local`；首次差异包含输入行、轨迹步数及原始位值。
