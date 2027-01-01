# 数值兼容性边界

这里的兼容目标是原版方法在相同输入、相同运算顺序下的 binary32 位模式。不是误差容忍比较，也不是把原版算法改写成一般物理公式。

## C17 与浮点设置

选用 C17 是为了稳定的 C ABI、广泛的编译器支持、固定宽度整数、十六进制浮点常量及编译期断言。当前实现没有依赖 C23 的特性，也没有因语言版本选择引入额外运行库。

构建必须禁用 fast-math、FMA 收缩和超额精度。Clang/GCC 使用：

```text
-std=c17 -fno-fast-math -ffp-contract=off -fexcess-precision=standard
```

MSVC 的 CMake 分支使用 `/fp:strict /utf-8`，已运行 MSVC 19.51.36244.0 的 Release 验证。构建配置不能用全局优化参数重新覆盖这些要求。`__FAST_MATH__` 与不支持的 `FLT_EVAL_METHOD` 会触发编译错误。

运行线程必须为 round-to-nearest，不能启用 FTZ/DAZ。`rw_check_float_environment()` 用实际的 subnormal 运算检查它们；不会偷偷更改宿主线程状态。核心契约测试实际切换舍入模式和 x86 FTZ/DAZ，确认会拒绝不兼容环境。

## 逐位兼容必须保留的细节

- `float` 表达式的加减乘除顺序与参考一致。不能用 `fma`、向量重排、并行归约或代数化简替换。
- 漂移衰减中的 `0.05` 是 binary64 运算，然后转回 float；改成 `0.05f` 会改变结果。
- sin/cos 使用 8192 项半格采样表；所以 `sin(0)` 的位模式为 `39c90fdb`，不是数学上的零。
- atan 使用 1025 项表与原版八分区变换。索引先进行 float 运算，再以 double 加 0.5，按 Java 截断规则取整。
- Java 向 int 的转换对 NaN 返回 0，对越界值饱和。负值 floor 辅助函数保留原版异常语义，`floor(-1)` 为 -2。
- `rw_abs(-0.0f)` 保留负零；浮点测试使用 raw bits，不会把两个零归并。
- 碰撞恰好贴合时不推开；负半径先平方判断再处理穿透深度。
- 邻近候选插入仅移动 ID，不平移已有 score。修复这个原版行为会破坏兼容。
- 共线线段返回 false，包括完全重合线段。

三角表来自 `tools/GenerateTables.java` 的 `StrictMath` 公式，输出为精确十六进制常量。生成器不读取游戏或私有服务器文件。表已重新生成并按文件字节核对。

MSVC 19.51 实测会将 `value < 0 ? -value : value` 优化为 `andps` 清除符号位，即使指定 `/fp:strict`。因此 `rw_abs` 用整数位操作明确保留负零及 NaN 原始位。不能仅凭严格浮点参数推断编译器结果一致；应实际运行契约测试和原版差分。

## 输入域

状态型接口的全部 float 输入须有限且在 [-1e6, 1e6] 内，其他条件见 [接口契约](api.md)。输入或输出结构超出此域会返回错误；这类拒绝是宿主边界约束，不应理解成原版非法状态行为。

标量接口没有错误返回。当前差分覆盖的游戏域是有限输入、通常在 [-1e6, 1e6] 内，sqrt 输入非负、step/limit 非负，clamp 上下界有序；distance 等函数的中间结果可大于 1e6。下溢须采用渐进下溢。

NaN/Infinity 的完整 payload、信号 NaN 异常与所有超大数输入不属于逐位承诺。`rw_java_int` 明确定义 NaN 和 Infinity 的转换。`rw_atan2` 的超域索引会进入 C libm 的 double atan2 分支，该分支**不保证跨平台逐位一致**；有效游戏坐标域不依赖此分支。不能把此分支当成模拟错误状态的通用恢复机制。

## 证据范围

当前实测环境为 Windows x64、Zig 0.13.0 所带 Clang 18.1.6、MSVC 19.51.36244.0、JDK 25（混合执行与纯解释）、Python 3.13、Rust 1.100.1。其他 CPU、操作系统、编译器版本、libm 和 Android ART 必须重新跑差分验证，不能由语言标准直接推定已验证。

桌面版与私有服务器归档内的 `game-lib.jar` SHA-256 相同。因此服务器包内原生游戏方法与桌面方法得到相同结果，这不是两个独立算法的相互印证。

APK 使用 dex2jar 2.4 转换到 JVM 运行。Android 图形类夹具提供初始化、点和空间查询矩形操作，搜索、转向和碰撞仍执行参考类的方法。APK 的移动测试限于无订单、非倒车场景，惯性模式 throttle 为 0，直接速度模式加减速参数为 0，地形阻挡由原有状态开关禁用。尚未在 Android ART 运行。

探索更宽输入时确认：APK 内联订单处理会在部分倒车惯性状态中将 throttle 从 `+0` 改为 `-0`。C 的运动入口接收订单处理后的 throttle 并原样保留它；它不实现该订单副作用。此差异没有通过 epsilon、零归并或修改参考方法隐藏。后续整合命令层时必须纳入逐位验收。

上述 C 数值差分使用服务器本地包内的原生游戏 JAR。另已运行服务器自带的真实 Headless 启动、单位数据和本机 1v1／5v5 测试，经过其模块加载和变换链路；7 项测试通过，覆盖开局及早期 tick 推进。该组测试没有接入 C，也没有逐 tick 比较双方状态；不能宣称 C 与变换后方法或服务器完整对局数据一致。实际告警与复现条件见 [验证记录](validation.md)。

## 原版符号映射

| 能力 | 桌面版参考 | APK 转译参考 |
| --- | --- | --- |
| 数学类 | `gameFramework.f` | `gameFramework.f` |
| sin / cos | `j(float)` / `k(float)` | 同左 |
| atan2 | `i(float,float)` | 私有 `j(float,float)` |
| 运动更新 | `game.units.y.a(float)` | `game.units.bp.a(float)`，仅上述受限场景 |
| 转向 | `y.a(float,float,boolean,boolean)` | `bp.a(float,float,boolean,boolean)` |
| 碰撞/收集 | 私有 `y.a(am,float,boolean)` | 私有 `bp.a(ce,float,boolean)` |

桌面包名前缀为 `com.corrodinggames.rts.`。APK 夹具从指定 JAR 的 `game/units/ce.class` 识别标准前缀或 `com.corrodinggames.rts.zx.`。缺失或同时存在两种包名均会拒绝。加载后还会检查参考类的实际来源。其他版本若方法或字段变化，应显式更新测试适配器。
