# 实际验证记录

本机验证覆盖 2026-12-01 至 2026-12-25。各阶段的库哈希对应当时产物，结果只适用于所列编译器、平台和场景。生命周期记录见[死亡目标引用](#死亡目标引用2026-12-03-至-2026-12-04)、[基础建筑死亡与地图通知](#基础建筑死亡与地图通知2026-12-04)、[挂载生命周期](#挂载生命周期2026-12-05)、[装载资格与占格](#装载资格与占格2026-12-17)、[中立载具换队](#中立载具换队2026-12-19)、[货舱卸载寻位与驶离](#货舱卸载寻位与驶离2026-12-24)和[卸载避碰时序边界](#卸载避碰时序边界2026-12-25)。

2026-12-03 本地存储整理：可复用第三方工具统一迁到 `C:/LIbs`，版本记录在该目录 README。已完成差分的大型 `.out` 文件改为同目录 `.out.gz`，压缩后逐文件解压核对 SHA-256 与长度，再删除明文副本；原始报告与失败记录保留，归档清单在 `.local/output-archive-manifest.json`。这些私有文件不进入版本库。

## 扩大验证与真实修复

首版推送后新增原始浮点位采样、subnormal、正负零、sin/cos 索引及 atan 半格阈值两侧的相邻值。单位夹具增加零速度、极小加速度、负/零纵向缩放、穿透分段阈值、极端质量比、非零接触记录、静态单位、tick 回绕，以及 2/4/8/16 个单位的连续状态组合。

MSVC 首次构建因 UTF-8 文件被按代码页 936 读取而触发 C4819，已加 `/utf-8`。随后契约测试与真实参考差分都发现 `rw_abs(-0)` 返回 `00000000`，参考返回 `80000000`。`dumpbin /disasm` 确认 `/O2 /fp:strict` 仍将条件表达式生成了清符号位的 `andps`。现改用整数位操作，保留负零与 NaN 原始位；没有忽略该差异或放宽比较条件。

修复后最终三组差分均退出 0、报告状态为 `passed`：

| C 构建 | 数学种子 / 单位种子 | 每参考数学记录 | 每参考单位记录 | 三参考合计 | 位差异 |
| --- | --- | ---: | ---: | ---: | ---: |
| MSVC 19.51.36244.0 Release | 151 / 115 | 261,070 | 42,761 | 911,493 | 0 |
| Clang 18.1.6 `-O2` | 20261201 / 8675309 | 261,070 | 42,761 | 911,493 | 0 |
| Clang 18.1.6 `-O0` | 3735928559 / 42 | 261,070 | 42,761 | 911,493 | 0 |

三份参考仍为桌面、HPS 包内原生 JAR、APK 转译 JAR。每组使用 `--samples 3000 --steps 600`。每参考的单位记录由移动 10,142、转向 20,510、单位对 9,409、候选列表 300、组合场景 2,400 构成。每个组合场景连续 600 步，检查推开偏移（在限幅消费前）、接触对象/tick、21 个运动字段和全部候选槽位。其固定调度来自测试夹具，**不验证原版全局调度器、空间索引和订单**。

边界用例在不同组重复，表中计数是比较记录数，不是互不重叠的独立输入数。三参考中桌面与 HPS 的 JAR 相同，也不应视为两套独立算法。

另以修复后的 MSVC DLL 和 Java `-Xint` 纯解释模式运行 `--samples 20 --steps 20`：每参考数学 165,710、单位 13,691，合计 **538,203 条、0 差异**。它检查 JVM 执行模式，没有替代 Android ART 验证。

复现示例：

```sh
python tools/compare_reference.py --desktop "C:/path/Rusted Warfare" --hps-zip "C:/path/RW-HPS-Private-master.zip" --apk-jar ".local/reference/apk.jar" --asm-jar "C:/LIbs/asm.jar" --samples 3000 --steps 600 --math-seed 151 --unit-seed 115 --library build-msvc/rw_engine.dll --output .local/verification-msvc
```

其他组替换上表种子与库路径；纯解释组加 `--java-mode interpreted`。MSVC 需在 x64 Developer Command Prompt 中用 CMake 构建。Clang Debug 使用 `python tools/build.py --debug --build-dir build-debug --test`。

本地最终报告为 `.local/verification-msvc/report.json`、`.local/verification-clang-final/report.json`、`.local/verification-debug-final/report.json` 和 `.local/verification-interpreted/report.json`。修复前失败保存在 `.local/verification-msvc-before/`。最终 DLL SHA-256：

```text
MSVC Release
2d1a495c29dab2b0c10243c651cfb59399946026731cd84498234228846f56e5
Clang -O2
a251e5459e02aba0d978b6c1b28b204967e0e966729517850c645bde6e381497
Clang -O0
6f42b5c14d3db04c63f4947ef68004d1ecd45dc16b49939cc57a8613c8854d16
```

MSVC CTest 1/1、Clang 两个优化级别契约测试、UBSan trap 检查均通过。Python/Java/Rust 示例分别实际调用 MSVC 与 Clang Release DLL，输出均与下文相同。

验证器现在检查参考类 `CodeSource` 确实来自指定 JAR；失败记录包含输入原文、输入行、连续步骤、差异字段和双方位值。报告在提取 JAR/编译夹具之前即写 `running`，异常时写 `failed` 并重新抛出，避免旧 `passed` 冒充新结果；成功重跑也会覆盖旧差异明细。`python tests/test_reference_runner.py` 的 5 项测试通过，检查负零差异、字段缺失、输出缺行、准备失败覆盖旧报告和成功重跑清空旧差异。

修正差异明细写入后，用最终 MSVC DLL、混合模式 JVM 重跑 `--samples 20 --steps 20`：三参考合计 538,203 条、0 差异，报告 `.local/verification-gate-final/report.json`。另故意将预期 JAR 指向 APK、实际加载桌面数学类，验证器在比较前以 `Unexpected bytecode source` 退出 1，没有生成比较输出。

## 私有 HPS 的实际运行基线

世界接口新增独立夹具，调用原版空间索引和全局碰撞方法。桌面和 HPS 随包 JAR 还执行原版单位空地运动方法；时钟与单位能力由夹具提供。下表记录修复引用回收与挂载单位位置提交后，以原始位比较的世界快照数。

| C 构建 | 场景 × 步数 | 桌面 | HPS 随包 JAR | APK | 差异 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Clang Release，种子 115 | 36 × 600 | 21,758 | 21,758 | 21,636 | 0 |
| MSVC Release，种子 20261201 | 24 × 300 | 7,346 | 7,346 | 7,224 | 0 |

桌面与 HPS 各含 120 步三语言示例，以及挂载单位位于坐标上限、连续两步向外移动的边界输入。Clang DLL SHA-256 为 `acc8c3e9380722b503e4466b67656c9d20e084158b0011adf412ee9b10e6499f`，MSVC 为 `0d2ad434bed4bce965275b8010251b73254278963a29d198ad47ef5f0d7d2681`。本机报告分别在 `.local/world-reviewed-clang/` 和 `.local/world-reviewed-msvc/`。

同一 Clang DLL 的原数值内核三端回归共 538,203 条，零差异。Clang/MSVC 各两项 C 契约、UBSan trap 与 Clang 的六个跨语言示例均通过。

### 地形移动差分

地形移动另以 `tools/compare_world.py --terrain` 在三端执行真实单位更新和阻挡查询。每个场景给两边装入相同的八种预计算代价层，含建筑、地形和动态阻挡，坐标覆盖格线两侧、地图外和跨多格移动。每八步重新设置速度、位置等输入。每一步对比公开状态、受阻时间、忽略时间和畅通计数。APK 此组仅用无订单漂移和推开。地图文件解码与代价层生成不在此组输入范围内。

| 构建 | 参数 | 桌面 / HPS 随包 / APK 各自的快照数 | 位差异 |
| --- | --- | ---: | ---: |
| Clang | `--seed 115 --scenes 48 --steps 600` | 28,800 | 0 |
| MSVC | `--seed 20261202 --scenes 24 --steps 300` | 7,200 | 0 |

两种编译器各 3 项 C 契约测试通过，Clang UBSan trap 通过。原始报告在本机 `.local/terrain-clang/report.json` 和 `.local/terrain-msvc/report.json`。

### 真实服务器基线

2026-12-02 又以本机私有副本的只读观测探针运行了真实 1v1 测试。LISTEN 宿主与两个 CLIENT 开局并推进 tick 后，从宿主的运行时类加载器读取 `Crossing Large (10p)` 八种移动类型的静态地形字节。用开启 `RW_WITH_TMX` 的 C DLL 直接加载桌面版同名地图，逐格比较全部 **423,200 字节，差异 0**。Gradle 退出 0。此探针没有比较建筑/单位占位、实时命令或整局状态。

### 地图文件与静态代价

MSVC Release、Expat 2.7.3、zlib 1.3.2。C 的输入为 84 张桌面版原始 TMX 及其外部 TSX。独立 Python 解码将图块属性装入参考地图对象，再由原版代价与净空方法生成各层。桌面、HPS 随包 JAR、APK 转译 JAR 各比较 **83,683,200 字节，差异 0**。参考夹具没有执行单位出生与对象组初始化，动态层初始为空。另见上面的真实 HPS 单图对照。

首轮检测到旧 TSX 的局部编号跨越下一图块集的 `firstgid`。修复后按图块集区间解释 GID，并保留非私有最小回归用例。`ctest` 四项通过。使用 `tools/compare_map.py --tmx`，传入与世界验证器相同的参考路径，并以 `--library` 指定启用地图读取的 DLL。报告在本机 `.local/tmx-corrected/report.json`。

### 动态占位与直线路径查询

在 84 张原版地图上以 `tools/compare_map.py --tmx --groups` 比较五种有静态分区的移动类型。C 与桌面、HPS 随包 JAR、APK 各比较 26,151,000 字节区域编号，均无差异。每格使用有符号 16 位编号，逐格按大端导出以便对照。

在实际运行的 HPS 1v1 宿主上读取 Crossing Large 的一次开局快照。将 210 个单位的位置、半径、建筑足迹和标志导入 C，对齐建筑刷新阶段，八种移动类型的现存代价与净空共 1,534,100 字节，零差异。再分别执行 C 和原版的即时单位代价重建，423,200 字节零差异。初次把缓存和即时结果直接比较产生 14 字节差异，分别采集这两个阶段后得到上述结果。此次使用宿主提取的单位，C 自行开局和全程刷新顺序仍待对照。

MSVC 构建执行 `tools/compare_world.py --trace --scenes 24 --steps 1000`，桌面与 HPS 随包 JAR 各比较 24,000 次查询的命中状态与首次阻挡坐标，零差异。该组使用两者共有的整格查询入口，APK 未运行此组。C 契约另覆盖建筑足迹裁剪、分类型独立刷新计时与间隔端点。私有探针、原始快照和运行库只在本地使用。

在同一 HPS 1v1 测试中另建立独立路径缓存，由真实地图地形和宿主单位列表开始，依次用真实建筑执行 52 次占位与局部净空通知。在第 1、50、51、52 次通知后、陆地普通和紧急请求后、原版路径帧末方法后及悬浮紧急请求后，共八次对照，每次检查 1,110,900 字节，均无差异。通知序列由探针驱动。C 契约另在第 51 次通知前改变建筑存活状态，检查延期和跨层隔离。

### 点对点寻路

Clang 构建使用 `tools/compare_world.py --path --scenes 36 --steps 400`，桌面、HPS 随包运行库和 APK 转译运行库各 14,400 条完整路径，长度及所有坐标逐项一致。MSVC 同配置与桌面和 HPS 随包运行库对照，各 14,400 条一致。包含开阔地、混合代价、交替开口的障碍、目标半径、倒车、初始朝向和净空偏好。早期出现过长度相同却从第 22 个格点走偏的路线，修正了起始节点的入队评分，并保留固定回归。

在真实运行的 HPS 1v1 宿主内，新建同步求解器，直接引用宿主当时的路径缓存。从同次开局的 TMX 和 210 个单位在 C 端恢复建筑占位，比较相同的 256 条查询，共 17,058 个返回格点，全部一致。该测试由夹具发出路径请求，尚未验证单位下达命令后的路径交付时刻或完整逐帧运动。

### 首版服务器测试条件

在被忽略的 `.local/hps-runtime/` 解包并构建用户提供的服务器，未修改其源码。归档 SHA-256 为 `f1f2a873f58fde5fd882dafdf3333b2ad2c688d9d6c8a7b442121aeb90b0ed77`。其实际运行资源 `libs.zip` 内的 `game-lib.jar` 也核对为下文的 `8a550a37...`，与本次数值差分使用的 JAR 相同。

使用经过官方 SHA-256 校验的 Gradle 9.5.1。初次构建因未安装 Vite 停在网页前端打包；选定测试明确用 `-x :Server-Core:buildConsoleFrontend` 排除此任务，没有排除游戏编译和测试。本机 `cmd` 启动配置会重置 PATH，导致 Gradle 无法启动 Git；改用 `cmd /d` 后解决。`-PdisableGraalVmAgent=true` 关闭的是 Native Image 元数据采集器，保留服务器本身的 Headless 加载和变换链路。

在私有服务器的本地解包目录执行：

```sh
gradle :Server-Core:test --tests "*HeadlessModuleStarterRuntimeTest" --tests "*GameUnitDataHeadlessRuntimeTest" --tests "*HeadlessTeamMatchE2ERuntimeTest*" -PdisableGraalVmAgent=true --no-daemon --max-workers 2 --console=plain -x :Server-Core:buildConsoleFrontend
```

真实结果：Gradle `BUILD SUCCESSFUL`，退出 0；JUnit XML 合计 **7 项、0 失败、0 错误、0 跳过**。

| 检查 | 数量 | 本次结果 |
| --- | ---: | --- |
| Headless CLIENT 模块启动与注册 | 1 | 通过 |
| 原生单位数据、对象列表及 Mod 信息 | 4 | 通过 |
| 1v1：LISTEN 与两个 CLIENT 进房开局 | 1 | `hostTick=10`，两个对立队伍 |
| 5v5：CLIENT 与九个固定 AI | 1 | `hostTick=20`，两队各五人 |

这里的 tick 是本次打印时刻的值，不是确定性状态哈希。测试使用服务器自带运行夹具和资源，覆盖真实模块、开局及早期 tick，没有运行至对局结束。日志仍有 `URL.ini` 缺失告警，以及 5v5 退出清理时 AI 任务等待主线程超时；这些没有使上述断言失败，也不能据此声称完整服务无异常。

原始日志 `.local/hps-build.log`、JUnit XML 与运行资源仅留本机。**此组测试没有接入 C 引擎，不是 C/HPS 对局差分。** 在该首版基线阶段，C 尚缺地图、命令、寻路和战斗状态；后续已加入地图、寻路、普通移动命令及基础生命值，分别见本文对应记录。完整战斗与对局仍未实现，尚不能用相同命令流进行整局逐 tick 比较。

以下保留首版验证基线，不能与扩展测试混为独立场景总数。

## 环境与输入

Windows x64；Zig 0.13.0 / Clang 18.1.6；JDK 25；Python 3.13；Rust 1.100.1 GNU 目标；CMake 3.31.6、Ninja 1.11.1。

参考文件 SHA-256：

```text
桌面 / 服务器包内 game-lib.jar
8a550a37e2d8a5430866090d4e7d5892f9010b47f52a5a09350fc66c620deec9

原始 RustedWarfare-1.15.apk
7a4d5b042e2f07529ac041e06000efa6387dd8694ec3d128ec48e0604c467dda

本机 dex2jar 2.4 转换产物
73186193321020367ccade5074d66e90e778611cb4a6a08c784957bda07025b2
```

转换 JAR 的归档元数据可能影响重建哈希；它用于识别本次实际执行文件，不是转换产物可重现性的证明。参考文件没有提交到版本库。

## 构建与契约验证

`python tools/build.py --test` 退出 0，输出 `C contract checks passed`。它以 `-O2` 和严格浮点参数构建 C17 动态库及测试程序。

CMake 的 Ninja / Release 构建退出 0；`ctest --test-dir build-cmake --output-on-failure` 输出：

```text
1/1 Test #1: engine_contract ... Passed
100% tests passed, 0 tests failed out of 1
```

同一组 C 契约测试另以 `-fsanitize=undefined -fsanitize-trap=undefined` 编译执行，退出 0。未运行 ASan，不把 UBSan 的结果当成所有内存错误的证明。

契约检查包括 ABI 尺寸、原版边界值、负零、饱和整数转换、贴合不碰撞、同 ID、自碰撞、负半径、非法输入/输出不修改状态、输出别名、非法邻近列表、舍入模式、x86 FTZ/DAZ。

`GenerateTables.java` 重新生成表后与 `src/rw_tables.inc` 文件字节完全相同。

## 跨语言调用

`python tools/run_examples.py` 退出 0，Python / Java / Rust 均实际调用同一 DLL，分别输出：

```text
Python: 3fb4f32d 3fb516b8 c0262c85 3eb0eb52 40262c85 beb0eb52
Java:   3fb4f32d 3fb516b8 c0262c85 3eb0eb52 40262c85 beb0eb52
Rust:   3fb4f32d 3fb516b8 c0262c85 3eb0eb52 40262c85 beb0eb52
```

CMake 生成的 DLL 也通过三个示例。Rust 初次采用 Zig 链接器时因 `--disable-auto-image-base` 不兼容失败；使用匹配版本的官方 rust-mingw 链接器后真实编译运行成功。没有跳过 Rust 或用预设输出替代调用。

## 原版差分

命令可按本机参考路径替换后重跑：

```sh
python tools/compare_reference.py --desktop "C:/path/Rusted Warfare" --hps-zip "C:/path/RW-HPS-Private-master.zip" --apk-jar ".local/reference/apk.jar" --asm-jar "C:/LIbs/asm.jar" --samples 2000
```

对 CMake 产物再运行同样输入，增加 `--library build-cmake/rw_engine.dll --output .local/comparison-cmake`。两个构建各自独立对比下表数据，**每个构建 256,749 条记录、0 差异**。没有把同一输入的重跑统计成更多独立场景。

| 参考 | 数学/几何记录 | 单位状态记录 | 位差异 |
| --- | ---: | ---: | ---: |
| 桌面版 | 73,003 | 12,580 | 0 |
| 服务器包内原生 JAR | 73,003 | 12,580 | 0 |
| APK 转译 JAR | 73,003 | 12,580 | 0 |

数学种子为 151，单位状态种子为 115。单位记录中含移动 3,190、转向 3,190、单位对 6,000、候选列表 200；APK 的移动组名称为 `move_no_orders`，覆盖范围比桌面组小。每个移动/转向组的前 10 个场景分别连续执行 120 步，逐步检查。

每条标量记录比较一个 binary32 位模式或整数值。移动记录比较 21 个 32 位字段，转向额外比较角差和倒车变化，碰撞记录比较双方偏移/接触字段，列表记录比较 count、ID 数组和 score 数组。候选收集每场景依次输入 30 个单位，验证容量和插入行为。

比较使用十六进制 raw bits，没有 epsilon，也不归并正负零。报告状态仅在所有请求的参考运行完成后写为 `passed`；原始输入、输出与 JSON 报告在 `.local/`，不提交私有材料。

## 参考夹具的范围

`ReferenceMath` 反射调用真实方法。`ReferenceUnits` 用 ASM 生成提供参数 getter 的测试子类，使用 Unsafe 分配无渲染、无构造器副作用的单位，通过真实转向/碰撞方法和 `MethodHandles.findSpecial` 执行更新方法。移动和碰撞公式没有在 Java 测试中重写，也没有修改 JAR 内的数值方法。

桌面移动测试跳过订单阶段；地图阻挡通过原有状态开关禁用，炮塔数量为 0。APK 移动使用真实更新方法，但只构造无订单、非倒车状态：惯性模式 throttle 为 0，直接模式加/减速参数为 0，避免订单阶段改写输入。它验证漂移、惯性减速、固定比例直接移动、侧移和偏移消费，不覆盖 APK 有动力惯性加速与订单控制。

新增线段测试曾暴露 APK 与桌面 `PointF` 字段命名不同，已用只含 Android x/y 数据的夹具解决。拓宽 APK 移动输入时观察到倒车订单将 `+0` 改为 `-0`，该订单副作用明确不属于当前 C 运动入口。后续完成命令层时需覆盖，不能依靠本报告声称完整更新一致。

JDK 在编译 oracle 时提示 `sun.misc.Unsafe` 属于内部 API；这是测试支撑依赖，并非 C 库或三个调用示例的运行时依赖。

## 路径请求交付

使用 `tools/compare_world.py --schedule` 调用原版路径提交、帧末更新和查询方法。Clang 与 MSVC 各在桌面、HPS 随包 JAR、APK 转译 JAR 比较每端 336 个请求，每个请求读取 14 次，共 170,288 个 32 位值，零差异。输入覆盖单机同步求解、联网、回放、普通与低优先级、两轴距离阈值、裁剪目标、空路径、小数减时、恰好归零及超减。桌面与 HPS 随包 JAR 的 SHA-256 相同。

真实 HPS 1v1 开局后，在宿主进程内为独立路径调度器提交 64 条请求，读取 320 组发布状态及 9,132 个可见格点（含重复读取）。C 从同一地图和宿主导出的开局单位重建占位，倒计时原始位、可见性和路径均零差异。该测试由探针提交请求和驱动调度器，单位自行接单并沿路移动仍需逐 tick 验证。

使用 `tools/compare_world.py --unit-path` 调用原版单位的逐格路径提交和接收方法。Clang 和 MSVC 各在上述三端比较每端 96 条请求的 672 个阶段快照、60,584 个 32 位值，零差异。输入覆盖奇偶格宽高、目标格内的小数坐标、越界目标、空路径、单点路径、119/120/121 点截断边界和接收前保留旧路线。C 契约另覆盖同帧中后续单位更新失败时的回滚与重试。

真实 HPS 1v1 宿主使用独立测试单位接收上述调度器的结果，C 同样从导出的开局单位状态开始。64 条请求的 320 份单位快照、3,959 个世界坐标航点均逐位一致。该次比较直接驱动接收方法，未覆盖自然对局中的自动跟随。

### 单位独立路线规划

`tools/compare_world.py --plan` 直接调用原版单位的五参数规划方法，读取目标、移动标志、待交付状态、截断标志、单点计数和航点原始位。Clang、MSVC 分别在桌面、HPS 随包 JAR 和 APK 字节码上对照，每端 168 条请求、57,764 个 32 位值，零差异。场景包含直达跳点和截断、建筑脱困、净空、代价预算、飞行越界目标及尚有旧请求时改目标。

Crossing Large 地图的 HPS 双客户端 1v1 进程中另取 32 个独立测试单位，由宿主实际路径系统处理请求。15 条立即生成航点，17 条经过队列。C 使用同图和宿主导出的开局占位复算，逐项比较 64 份路线快照和 954 个坐标点，零差异。该宿主测试检查提交和接收两个时刻；普通对局下单位接单后的实际轨迹仍待逐 tick 对照。

## 尚未验证

- C 与服务器变换后数值方法、插件行为及整局状态哈希的差分；生产服务器完整启动与对局结束。上文参考端选定测试不能替代这些验证。
- Android ART、真实设备、其他 CPU/操作系统、未列出的编译器/libm。
- 攻击、巡逻、生产等完整命令流和特殊单位能力；已覆盖的地形、寻路与普通移动编队范围见各节。
- 全部 binary32 输入的穷举或形式化证明；超出约定输入域的位级行为。

桌面 JAR 与服务器包内 JAR 相同。该结果证明本次输入下 C 内核与这份原生游戏运行库一致，**不证明与整个私有无头服务器的完整对局数据一致**。
# 航点驾驶差分

普通移动订单用 `tools/compare_world.py --orders` 复验。桌面、HPS 随包运行库和 APK 字节码每端 4,320 帧，比较订单切换、近目标时间、规划延迟、全部航点、位置、转向、油门及接触记录，共 198,734 个 32 位值，差异为零。六个场景覆盖零速、普通速度和高速，包含直线和障碍、到达半径放宽以及连续四个目标。

在本机 HPS 双客户端 1v1 的运行中宿主，构造实际单位类，在 Crossing Large 地图的空旷区域连续提交三个移动命令，单独推进并记录该单位 480 帧。C 对照首次发现构造器的首次位置刷新标志造成第 1 帧 moved 不同；接入该状态后，28 项字段共 13,440 个值逐位相同。对照使用独立单位，未运行 C 与 HPS 的整局网络同步；所有宿主材料只保存在本机。

`tools/compare_world.py --follow` 在每组路线连续运行 240 帧，覆盖不同速度、惯性、绕行以及两个单位贴近行驶。每帧读取运动字段、移动标志、推进时间、剩余节点、待交付状态、最近接触单位 ID 和 tick。Clang 与 MSVC 对桌面、HPS 随包 JAR 和 APK 字节码分别运行，每个组合 1,930 条记录、65,654 个 32 位值，差异为零。两个 JAR 的 SHA-256 相同。此组路线在普通订单进入终点完成半径前结束。

单帧驾驶差分涵盖 512 组输入，含转向锁、静止负零、编队速度、倒车、高速与低速阈值。APK 字节码缺少桌面首航点对齐的单位能力，该项按版本生成输入。Clang 使用 `--samples 2000 --steps 120` 每端数学 229,070 条、单位 28,141 条，差异为零。三语言示例在绕行后输出 `4361b4e2 43294222 00000000`。

## 批量移动与编队（2026-12-03）

`tools/compare_world.py --commands --steps 1200` 直接调用参考运行库的真实批量分派方法，覆盖整批替换、部分单位改目标、追加、每轴距离 3 的队尾合并、29 项队列饱和、松散编队、墙体、未活动/死亡单位和不同队列长度。命令后读取全部有效队列，每帧检查运动、当前订单、航点、接触记录、领队、组号和编队计时。Clang 与 MSVC 分别对桌面、HPS 随包 JAR 和 APK 字节码执行，每个组合 **12,026 个快照、4,649,904 个 32 位值，零差异**。同一输入的跨编译器重跑不计为新增独立场景。

Clang 另运行 `--formation --steps 960`，三个参考端各 **13,857 个快照、4,504,040 个 32 位值，零差异**。覆盖 1～64 单位、移动类型和速度筛选、槽位边界、领队/跟随者取消、移除领队、后续订单、短路线、墙体、倒车和全部跟随者离队。使用的公开 C 接口包括 `rw_world_command_move`、`rw_world_form_moves`、`rw_world_clear_moves` 和 `rw_world_remove`。

真实 HPS 双客户端 1v1 的运行中宿主另采样六个实际坦克：同一张地图、固定初始状态，在指定 tick 调用真实批量命令分派，执行替换、部分替换、追加、近尾合并、超阈值追加和松散编队。探针在宿主游戏线程隔离这六个单位的移动与碰撞，采样后恢复宿主状态。共 **960 个快照、316,466 个 32 位值**，Clang 与 MSVC 重放均为零差异。这是实际运行时的移动子系统验证，尚未覆盖战斗、经济、全部事件或整局联网状态。

最新库 SHA-256：

```text
Clang -O2
1518874037dfb15d39741c943e7daaea0a92457bb2fdce7fc808473707bed11a
MSVC Release
d93f8b66a5104402741a78f76d1f2248fdcf6bea0bfc594d80b1d8c97e95448e
```

报告位于本机 `.local/commands-long/`、`.local/commands-long-msvc/`、`.local/formation-command-regression/`、`.local/hps-command-build.json` 和 `.local/hps-command-build-msvc.json`。桌面和 HPS 随包 JAR 仍具有相同哈希；实际宿主采样单独计量，不把随包 JAR 结果当成运行时证据。APK 在 JVM 执行，未验证 ART。

Clang C 契约、MSVC CTest 均为 3/3，通过 UBSan trap；Python/Java/Rust 的碰撞、世界和编队共九个示例全部执行并吻合。批量接口契约检查非法/重复 ID、非法标志、合并阈值、满队跨单位处理和错误后的输出/队列保留。另在本地分配故障探针的 7 类命令场景中逐个注入 57 次失败，检查当前状态银行、完整队列、组号和存活分配数不变；成功重试后再与无失败基线逐帧比较 40 帧，全部一致。该探针及实际宿主原始材料仅保存在 `.local`。

本阶段审查检查了队列复制与释放所有权、失败回滚、组号回绕、路线生命周期、绑定布局和私有文件隔离。没有以有限样本声称完整命令集或完整引擎已完成；后续还需单位定义、攻击/巡逻/建造等订单、武器与生命周期，并最终比较全部状态、事件及序列化字节。

## 基础受击与修复（2026-12-03）

`tools/compare_combat.py` 调用真实基础受击方法，以及桌面基础修复/ APK 内联修复入口。检查全部 11 个生命值状态字段，受击另检查剩余伤害和死亡请求。输入含护盾恰好清空与溢出、生命恰零与过量、建造进度、护盾禁用、已死亡标志、零/有符号倍率、有符号基础伤害和攻击者切换。

| C 构建与 JVM 模式 | 种子 / 独立样本 / 连续轨迹 | 桌面和 HPS 随包各自快照 / 状态字 | APK 快照 / 状态字 | 差异 |
| --- | --- | ---: | ---: | ---: |
| Clang -O2，mixed | 115 / 每操作 2,000 / 24 × 600 | 18,403 / 223,719 | 18,387 / 223,543 | 0 |
| MSVC Release，mixed | 同上，同一输入重跑 | 18,403 / 223,719 | 18,387 / 223,543 | 0 |
| Clang -O2，`-Xint` | 20261203 / 每操作 256 / 24 × 120 | 3,395 / 41,319 | 3,379 / 41,143 | 0 |

默认参数为 `--samples 2000 --steps 600 --seed 115`；解释模式使用 `--samples 256 --steps 120 --seed 20261203 --java-mode interpreted`。连续轨迹仅在第一步初始化，后续 C 与参考各自保留上一步状态；发生差异时报告真实输入行和轨迹步数。

夹具保留原版死亡条件检查，只覆盖完整死亡入口并记录调用，不执行死亡副作用、不自动置 `dead`。因此连续轨迹也可能在零生命状态后继续修复/受击，不能用它证明原版死亡后的单位更新。APK 修复只覆盖正修复量、死亡标志为 0 的目标，少于另外两端的 16 条记录均为零修复边界。两份桌面 JAR 相同，APK 在 JVM 而非 ART 执行。

实际 HPS 双客户端 1v1 宿主另以正常构造的坦克和弹道对象，在运行时游戏线程执行相同类别的轨迹。使用种子 151，初始生命与上限设为 100,000，逐次断言单位未死亡；未替换伤害或修复方法。采样后恢复世界时间，并核对活单位和弹道列表不变。Gradle `BUILD SUCCESSFUL`、退出 0；Clang 与 MSVC 各对照 **18,403 个快照、223,719 个状态字，零差异**。该组是实际加载和变换后的非致死基础方法对照，尚不覆盖死亡、武器调度和完整对局。

库 SHA-256：

```text
Clang -O2
add2c84312dda5954d914694b5439e012a6761a8db257557d98a3319a4c7fd53
MSVC Release
a3b600dc8abafe217a92a5302e71e5b7aadab77414aacd6ac1488536d60694f9
```

Clang 与 MSVC 的 4 项 C 契约、4 项 UBSan trap 检查，以及三语言的 12 个调用示例均已实际通过。契约覆盖 ABI 尺寸、错误回滚、越域结果、空指针、输出别名和非法舍入环境。审查覆盖基础算法顺序、状态/输出提交、原版来源校验、Java 缓冲布局、绑定 ABI 和私有文件隔离。差异步数元数据修正另通过连续/重置序列检查。

报告在本机 `.local/health-chain/`、`.local/health-chain-msvc/`、`.local/health-interpreted/`、`.local/hps-health-build.json` 和 `.local/hps-health-build-msvc.json`；宿主探针及原始输出始终仅留 `.local`。完整死亡清理、世界战斗状态、武器弹道、队伍事件和序列化仍待后续验收。

### 世界生命值整合

同日加 `--world` 使用世界持有的状态、世界时钟和每步双缓冲切换，重跑默认输入。Clang / MSVC 各对桌面、HPS 随包运行库比较 18,403 个快照、223,719 个状态字，对 APK 比较 18,387 个快照、223,543 个状态字，均为零差异。另将已采集的真实 HPS 非致死原始输入重放到两种 C 世界，各 18,403 个快照、223,719 个状态字零差异；这次复用宿主采样，不计作新一次宿主运行。

Clang / MSVC 各 4 项契约、Clang 的 4 项 UBSan trap 通过。先加入世界测试时，链接因四个尚未实现的世界生命值符号失败；实现后通过。新增契约检查仅由攻击者引用保留的已移除对象、后续帧失败回滚、缺失状态/未知来源 ID、零来源重置、世界时钟与 DEAD/ACTIVE 投影一致性。12 个三语言示例通过，其中每个 health 示例分别执行独立状态和世界状态，两组输出一致。Rust health 示例引入完整 ABI 声明后有七项未使用声明告警，未影响编译与实际调用。

世界差分首次使用错误的归档路径，以 `FileNotFoundError` 失败；改用现有本地归档后重新执行成功。最终报告在 `.local/health-world-clang/`、`.local/health-world-msvc/`、`.local/hps-health-world-build.json` 和 `.local/hps-health-world-build-msvc.json`。本阶段库哈希：

```text
Clang -O2
209f7d4c3b0eafa13f5d6b594e41dddb62831ece2c032730871445949a322b8c
MSVC Release
338945c54ed00fe9cdc183c7f3143446ecc83b8475138afaff7315b7904b4794
```

本阶段审查检查了状态银行复制、回收可达性、错误提交边界、公开 ABI 兼容及三语言布局。未把基础死亡请求等同于真实死亡清理；后续仍须对全对象列表、尸体、队伍、建筑、编队、事件和存档逐项验证。

## 基础死亡生命周期（2026-12-03）

`tools/compare_lifecycle.py --scenes 96 --seed 115` 保留原版死亡、检查、移除、队伍注销和编队清理方法，类型回调只控制是否保留残骸。场景包含 4–12 个单位、不同建造进度和队伍登记状态，混合致死受击、检查、强制死亡、重复死亡、移除残骸与死后有符号伤害。比较活列表/全对象顺序、全部生命值字段、64 位死亡时间、登记与移除状态、碰撞标志/空间桶、订单/路径计数、候选计数及编队状态。

Clang -O2 与 MSVC Release 各对桌面、HPS 随包运行库、APK 字节码比较 **3,533 个快照、1,378,243 个 32 位值，零差异**。桌面与 HPS 随包 JAR 相同；APK 在 JVM 上执行，未验证 ART。该夹具不证明具体类型回调中的其余模拟副作用。

实际 HPS 的运行中 1v1 宿主另在房间 ClassLoader 和游戏线程正常构造六个重型坦克，调用真实受击、强制死亡和移除方法，保留真实类型残骸回调。读取六个采样单位的活列表/全对象顺序及相同字段，采样后核对活列表、全对象成员、两队基础计数恢复，并恢复时间与编队管理器。Gradle `BUILD SUCCESSFUL in 3m 54s`、退出 0；两种最终 C 构建分别对照 **19 个快照、5,111 个 32 位值，零差异**。这是运行时致死子系统采样，不是完整对局，也未比较新增表现对象的序列化。

最终构建重放已保存的普通移动批量命令和世界生命值参考输入：每编译器/参考的移动命令 **12,026 快照、4,649,904 字**，桌面及随包 HPS 生命值各 **18,403 快照、223,719 字**，APK 生命值 **18,387 快照、223,543 字**；均无差异。本次复用已记录的参考输出，不计作新的参考端运行。

Clang / MSVC 各五项 C 契约、Clang 五项 UBSan trap、两库各 15 个三语言示例通过。新增契约覆盖未知来源、结果内存重叠、错误浮点环境、负生命/重复死亡、残骸与攻击者引用回收及创建顺序。分配测试在已有编队、空间桶、已交付路径及待交付路径上，逐次注入 **12 个失败点、四种场景**，检查生命值、列表、空间桶、编队组号和输出不发生部分提交，最终无跟踪分配残留。新增测试最初因未实现符号链接失败；分配测试曾受 `assert` 在优化构建中关闭影响，改用始终执行的检查后通过。FFI 示例的 Rust 未使用声明及 oracle 的 Unsafe 告警仍保留。

审查覆盖资源所有权、双缓冲提交、全对象链表和可达性回收、旧 `remove` 兼容、空/失效 ID、布局和私有数据隔离。订单/路径快照共用读取逻辑；差分脚本添加单位时逐步检查错误。建筑/挂载死亡、炮塔与攻击目标、自定义事件、类型专属模拟副作用、完整队伍缓存、死亡后逐帧更新及存档仍待实现。

报告：`.local/lifecycle-final-clang/report.json`、`.local/lifecycle-final-msvc/report.json`、`.local/lifecycle-regression-build.json`、`.local/lifecycle-regression-build-msvc.json`。原始输出和实际宿主探针只留 `.local`。最终库 SHA-256：

```text
Clang -O2
a22d8e281821d0032f605194170e508f73d05c313a30b56df7c88cf5c364671e
MSVC Release
c1a09068546e7eb2cd2afe5c62bec0c9972858a06e75d23820b82dc13690db2a
```

## 死亡目标引用（2026-12-03 至 2026-12-04）

`tools/compare_lifecycle.py --targets --scenes 96 --seed 115` 在上述生命周期状态后追加主攻击目标、实际/已分配炮塔数及全部槽位。场景覆盖空数组与非零实际数量、额外尾槽、自引用、循环引用，以及死后重新装入目标再普通移除。Clang -O2 与 MSVC Release 对桌面、HPS 随包运行库、APK 字节码各比较 **3,934 快照、1,714,454 个 32 位值，零差异**。夹具仅提供炮塔数量 getter，保留真实死亡方法。

实际 HPS 正常构造六个重型坦克，调用真实炮塔扩容方法创建三个槽位，实际炮塔数仍为一；装入主目标与炮塔目标，运行真实死亡/重复死亡/移除回调。Gradle `BUILD SUCCESSFUL in 3m 31s`、退出 0；两库各 **19 快照、5,795 个 32 位值，零差异**。这验证死亡仅清实际炮塔范围、额外槽位和外部指向死者的引用保持不变；仍不覆盖完整索敌、武器和类型专属副作用。

Clang / MSVC 各五项契约、Clang 五项 UBSan trap、两库各 15 个三语言示例通过。分配失败测试覆盖 **16 个死亡失败点、四种场景**，另验证目标数组替换分配失败时旧数组不变；检查实际数组内容而不只比较指针，并确认销毁后无跟踪分配残留。引用回收测试验证尾槽与间接引用保留移除对象，最后一条根引用清除后对象被回收。红测先因新增符号未实现而链接失败。

最终两库重放已保存的移动命令与世界生命值参考输出，计数同上一节，均零差异；此次重放不算新参考端执行。审查覆盖数组所有权、失败回滚、GC 可达性、普通移除语义、输出容量/重叠、三语言布局和私有材料隔离。既有 416 字节对象快照布局保持兼容，目标状态通过独立接口查询。建筑/挂载死亡、事件、完整队伍缓存、武器、存档及整局验收仍待实现。

报告：`.local/lifecycle-targets-clang/report.json`、`.local/lifecycle-targets-msvc/report.json`、`.local/lifecycle-targets-regression-build.json`、`.local/lifecycle-targets-regression-build-msvc.json`。实际 HPS 原始输入/输出为 `.local/hps-targets-lifecycle-input.txt`、`.local/hps-targets-lifecycle.out`；探针与原始输出只留本地。库 SHA-256：

```text
Clang -O2
4af9582615e127ed0c235c1dc320e941b1abf9e6d39d3f78d4700f0ff2e3057a
MSVC Release
edc45b36ec58d3443cbc82de0d14352866916928e530c22210c2b8befbc6e0b3
```

## 基础建筑死亡与地图通知（2026-12-04）

`tools/compare_lifecycle.py --buildings --targets --scenes 96 --seed 115` 使用原版基础建筑死亡方法，每场六个建筑，混合建成/未建成、保留/移除残骸、致死受击、重复死亡和普通移除。重复死亡耗尽通知配额；每个快照同时比较生命周期、目标引用和八种移动类型的全部地形/建筑/单位/净空字节。Clang -O2 与 MSVC Release 各对桌面、HPS 随包运行库、APK 字节码比较 **2,016 快照、4,730,640 个 32 位值，零差异**。

初次夹具有两处失败：全量重建缺少真实 WATER 净空初始化，以及 APK 爆炸表现方法为 final。修正后，全量重建补调原版 WATER 方法；APK 使用真实零音量状态与空视口执行表现方法的早返回，保留真实死亡和地图更新。桌面夹具仅隔离纯表现调用，完成建筑回调只控制残骸策略。APK 仍是在 JVM 执行转换后字节码，未验证 ART；HPS 随包 JAR 与桌面相同。

实际 HPS 在房间 ClassLoader 与游戏线程正常构造六个炮塔建筑，保留真实类型死亡回调、真实锚点和足迹，混合完成与未完成状态。探针在采样期间隔离活列表，随后恢复宿主列表、计数、地图缓存与时钟。Gradle `BUILD SUCCESSFUL in 4m`、退出 0。两种最终 C 库重放该输入，各比较 **19 快照、8,046,591 个 32 位值，零差异**，包含八层完整宿主地图。此项不覆盖新增表现对象的序列化、队伍 AI 通知和工厂队列。

真实炮塔的转向加速度为 `-1`，原 C 校验错误拒绝。桌面与 APK 原方法均对非正加速度采用恒速转向，现已修正共用输入校验，仍拒绝非有限及越域值。新增 C 测试先复现失败后通过；扩展负值、负 subnormal 和负零差分，以 `--samples 256 --steps 120` 对两库、三参考各执行 **173,262 条数学比较和 18,311 个单位状态比较，零差异**。

Clang / MSVC 各五项 C 契约、Clang 五项 UBSan trap、两库各 15 个三语言示例均通过，示例实际断言建筑死亡后的阻挡解除和净空更新。契约覆盖第 51 次通知延期、帧末占位刷新、紧急请求净空重建、管理移除不通知，以及 kill/致死 damage 分配失败后对象、结果、地图和配额全部保持原状。既有 16 个死亡分配失败点及目标替换回滚也通过。

三参考的旧生命周期目标场景重新执行，每编译器/参考各 **3,934 快照、1,714,454 字，零差异**。另复用已保存的真实 HPS 重型坦克、移动命令和基础生命值输出进行回归，计数同前两节，均无差异。九组最终验证命令全部退出 0。审查覆盖死亡事务提交与地图通知顺序、建筑类别约束、无分配通知、三语言足迹布局、公开说明和私有数据隔离。

报告：`.local/building-{clang,msvc}/report.json`、`.local/hps-buildings-build{,-msvc}.json`、`.local/negative-turn-{clang,msvc}/report.json`、`.local/building-lifecycle-regression-{clang,msvc}/report.json` 和 `.local/building-final-checks.json`。宿主探针、输入和原始输出只留 `.local`。最终库 SHA-256：

```text
Clang -O2
f642509d4d8d53dddaba9e19764e3dc523a674f35b57f30597b9606e270fa450
MSVC Release
beb425788c6d70026e3698e474667abe394b7944f0eeb71a89ad9066d8ed245a
```

本次交付是基础建筑生命周期切片；挂载、完整类型事件、武器经济、AI、网络存档及整局逐 tick 全状态和序列化验收仍在 Epic 中继续执行。

## 挂载生命周期（2026-12-05）

`tools/compare_lifecycle.py --attachments --targets --scenes 96 --seed 115` 调用原版自定义父单位的挂载、解绑、死亡及普通移除方法。输入覆盖嵌套父子、末槽倒序、保活子、非保活子强制移除、负世界时间、混合队伍登记，以及带移动订单子单位的清理和重编队。Clang -O2 与 MSVC Release 各对桌面、HPS 随包运行库和 APK 字节码比较 **1,056 个快照、506,896 个 32 位值，零差异**。同时比较原生命周期、目标引用与全部定义槽、实际列表长度、反向父引用、挂载时间、父方向和解绑碰撞能力。桌面与 HPS 随包 JAR 相同；APK 在 JVM 执行。

普通移除使用独立 `rw_world_remove_object`，保留生命、死亡时间、攻击目标和已有空间桶引用。参考夹具在直接移除活对象后执行真实全局空间刷新和范围查询，断言该对象仍在旧桶。旧管理 `rw_world_remove` 保持标记 DEAD、摘桶和释放移动资源的契约。独立审查发现无订单管理移除误清候选、错误增加浮点环境限制；新增测试先在候选比较处失败，修复后验证无订单移除保留候选且接受 `FE_DOWNWARD`，有订单时仍返回 `RW_FLOAT_ENV` 并保持状态。

实际 HPS 1v1 宿主在游戏线程正常构造 `modularSpider`，通过真实首次更新自动生成六个挂载子单位，再执行解绑、挂回、子移除/死亡及父死亡/残骸移除。Gradle 退出 0，JUnit **1 项、0 失败、0 错误、0 跳过**；标记为 `LIVE_ATTACHMENT_SAMPLED snapshots=13 autoChildren=6 nuclear=1 restored=true`。父真实死亡回调生成核爆投射物，断言来源为父及 `Z=200,Y=4400,aH=false`。探针恢复事件队列/池、单位/投射物/全对象列表、ID 分配器、时钟、效果优先级及基础队伍计数。两种 C 库从导出的真实初始状态重放，各 **13 快照、5,235 字，零差异**。C 尚未自动创建该类型及其子单位，也未模拟核爆；上述核爆断言仅属于参考侧真实回调取证。

Clang / MSVC 各五项 C 契约、Clang 五项 UBSan trap、两库各 15 个三语言示例全部通过。契约覆盖 ABI 兼容、1,024 层嵌套、循环拒绝、负生命、`INT32_MIN` 时间、容量探测和 GC 引用；挂载分配测试逐次注入 **35 个失败点**，覆盖 kill/damage/remove/detach，确认完整回滚且无跟踪分配残留。原有 16 个生命周期失败点、目标替换和建筑回滚也通过。源码审查覆盖整个级联写集的数组/路线所有权、迭代栈边界、普通与管理移除兼容及三语言布局。

最终两库还重放已有参考输出：建筑三参考各 2,016 快照 / 4,730,640 字，目标生命周期三参考各 3,934 / 1,714,454，实际 HPS 建筑 19 / 8,046,591，实际 HPS 重型坦克目标 19 / 5,795，以及前述移动命令和世界生命值回归；全部零差异。这些重放不计为新参考端采样。最终汇总 `.local/attachment-final-checks.json` 的五项命令均退出 0，完整挂载报告为 `.local/attachments-final-{clang,msvc}/report.json`；原始输入、输出及宿主探针始终仅留 `.local`。

```sh
python tools/compare_lifecycle.py --desktop "C:/path/Rusted Warfare" --hps-zip "C:/path/RW-HPS-Private-master.zip" --asm-jar "C:/LIbs/asm.jar" --apk-jar .local/reference/apk.jar --attachments --targets --scenes 96 --seed 115 --library build/rw_engine.dll --output .local/attachments-clang
```

最终库 SHA-256：

```text
Clang -O2
c3904b3e063a444b989abd6000cf2d1914e645d8534c88196d8c271d1297826e
MSVC Release
4d890a5c0de3cd5f6054631fb9e7ae481d55840f48c2629799847f60f4b964b1
```

## 延迟事件与真实宿主（2026-12-06）

`tools/compare_lifecycle.py --events --targets --scenes 96 --seed 115` 比较事件队列、能量增量、向自身/事件源发送消息、递归上限、类型身份切换、死亡及挂载解绑触发。Clang 构建对桌面原版、HPS 随包运行库和 APK 字节码各比较 **1,344 个快照、500,544 个 32 位值，零差异**；修正了测试夹具在对象尚未创建时提前写入目标引用的顺序错误。`build-current` 的事件分配失败测试覆盖监听器替换、入队、处理和帧推进共 8 个注入点，并与挂载级联共用事务回滚。

实际 HPS 1v1 游戏线程运行 `LocalAttachmentProbe` 的事件模式，正常创建 `modularSpider` 及六个子单位，执行真实消息、解绑、子死亡和父死亡入口，采样 **19 个快照、11,643 个状态字**，Gradle/JUnit 退出 0；宿主状态、事件队列、对象和投射物均恢复。事件输出回放到当前 C DLL 后零差异（`.local/hps-events-replay.json`）。私有宿主探针和原始输出只保留在 `.local`。

自定义事件动作的支持范围目前是 ABI 暴露的能量增量和无载荷自身/事件源消息；货舱、完整类型副作用及整局验收仍待推进。

## 挂载空间变换与真实宿主（2026-12-07）

`--attachment-transforms --scenes 96 --seed 115` 调用真实挂载组件，覆盖两层嵌套、槽中空洞、正负及回绕时间、混合窗口两端、父角差、锁定旋转、倒车和父更新顺序。最新 Clang 构建在桌面、HPS 随包运行库和 APK 字节码上各比较 **1,344 个快照、348,096 个状态字，零差异**。桌面与 HPS 随包 JAR 的 SHA-256 相同，属于两个来源的同版库验证；APK 在 JVM 上执行，未覆盖 Android ART。

```sh
python tools/build.py --test --build-dir build-current
python tools/run_examples.py --build-dir build-current
python tools/compare_lifecycle.py --desktop "C:/path/Rusted Warfare" --hps-zip "C:/path/RW-HPS-Private-master.zip" --asm-jar C:/LIbs/asm.jar --apk-jar .local/reference/apk.jar --library build-current/rw_engine.dll --attachment-transforms --scenes 96 --output .local/attachment-transform-verified
```

C 契约测试覆盖零步长混合、窗口切换、普通非移动单位旋转、建筑不旋转、空间变换中途越界及帧末事件失败的完整回滚；父方向历史、子位置、高度和时钟均参与断言。新增分配测试验证替换配置失败保留旧值、更新无分配及生命周期释放定义，另通过 40 次挂载与 8 次事件分配失败注入。三语言共 15 个示例实际运行通过，新增空间接口的断言和既有 raw-bit 输出一致。

真实 HPS 1v1 游戏线程正常创建 `modularSpider` 与六个子单位，保留真实槽配置，调用原版挂载组件并刷新探针的空间索引。测试断言父货舱为空、运输父与主攻击目标为空，采样位置、高度、方向、倒车及既有生命周期状态；六次空间更新后继续执行解绑和死亡流程。Gradle/JUnit 退出 0，宿主列表、事件、投射物、队伍计数和 ID 分配器恢复。**19 个快照、8,330 个状态字**回放到 C 库后零差异，报告位于 `.local/hps-attachment-transforms-replay.json`。

参考夹具只选择空间行为，真实 HPS 槽仍启用绘制层、货舱补槽和父目标优先配置，但后两项在上述状态下没有触发。当前比较不覆盖非空货舱、非空父目标、建造进度传播、炮塔/腿状态或完整对局；参考核爆断言也不代表 C 已实现类型核爆。

本次验证库 SHA-256：

```text
9c375f859e13bf020ef2e47bf3491c81d777d08244fc6c2f96ef6a5d368f7e62
```

## 挂载目标赋值与真实宿主（2026-12-07）

`--attachment-targets --scenes 96 --seed 115` 在空间场景中调用原版 K/L 分支，比较四种规则组合、父子空/非空目标、自引用、嵌套顺序及索敌计时。最终 Clang 构建对桌面、HPS 随包运行库、APK 字节码各比较 **1,344 个快照、353,472 个状态字，零差异**，报告位于 `.local/attachment-targets-final/report.json`。桌面与随包 HPS JAR 相同；APK 仍在 JVM 执行，未覆盖 ART。

```sh
python tools/compare_lifecycle.py --desktop "C:/path/Rusted Warfare" --hps-zip "C:/path/RW-HPS-Private-master.zip" --asm-jar C:/LIbs/asm.jar --apk-jar .local/reference/apk.jar --library build-current/rw_engine.dll --attachment-targets --scenes 96 --output .local/attachment-targets-final
```

真实 HPS 1v1 游戏线程正常创建 `modularSpider` 及六个子单位，将真实槽的 K/L 标志依次设为 `0/1/2/3/0/0`，临时关闭 J，保留真实炮塔配置和类型方法。六次组件调用覆盖目标复制/清空/保留、负零与负计时，并继续执行子移除、子死亡和父死亡。**19 个快照、8,463 个状态字**回放到当前 C 库后零差异。JUnit 1 项、0 failures/errors，Gradle 退出 0；探针断言宿主状态恢复，以及六个槽的原 K/L/J 定义恢复。报告位于 `.local/hps-attachment-targets-replay.json`。

`python tools/build.py --test --build-dir build-current` 和 `python tools/run_examples.py --build-dir build-current` 退出 0。C 测试覆盖只有目标配置时的更新、K 清空目标仍置计时 5、L 保留计时、成功整帧自动继承、帧末错误回滚、替换配置分配失败和无分配更新。40 个挂载与 8 个事件分配失败点通过；15 个三语言示例实际运行一致。独立只读审查核对双缓冲、配置所有权、引用回收和绑定，补齐了成功整帧断言及公开文档契约。

当前实现只覆盖 K/L 的挂载赋值，不包括 J 的完整攻击资格、L 在武器阶段的豁免或索敌计时递减；真实 HPS 结果也限定在上述受控槽配置。完整生命周期和完整对局验收仍未完成。本次验证库 SHA-256：

```text
1de1d57e0334ac8aa7511742f6e629ff0bc881591e90ab83ab7a8d3c00bf3a5b
```

## 目标阶段攻击计时（2026-12-31）

`--target-timer-step` 将原版目标阶段的索敌计时 `S` 与攻击计时 `T` 一起送入桌面、HPS 随包 JAR 和 APK 生命周期 oracle。夹具初始 dump 后分别推进 delta 2 与 6，再比较完整状态；三端各 **3 个快照、849 个状态字，零差异**。报告位于 `.local/attack-timer-step-comparison/report.json`。桌面与 HPS JAR SHA-256 相同；APK 参考为 dex2jar 转换后的 JAR，差分在 JVM 运行，不覆盖 Android ART。

```sh
python tools/build.py --build-dir build-fresh --test
python -m pytest --import-mode=importlib -q --ignore=build-callback-candidate
python tools/run_examples.py --build-dir build-fresh
python tools/compare_lifecycle.py --target-timer-step --library build-fresh/rw_engine.dll --desktop .local/target-timer-reference-desktop --hps-zip .local/events-current-hps.zip --asm-jar C:/Libs/gradle-9.2.1/lib/asm-9.8.jar --apk-jar .local/reference/apk.jar --output .local/attack-timer-step-comparison
```

C 契约覆盖正负值、负零、两步趋零后的正零、目标资格门控、非活跃、运输、死亡、未完工、非法输入、未知对象、攻击计时参与哈希及事务失败回滚。Python、Java、Rust 生命周期示例都断言 `S=7`、`T=11`。此阶段只推进宿主映射的计时资格，不执行缓存目标有效性检查、自动搜索、炮塔调度或武器攻击。验证库 SHA-256 为 `1cfba41f1da4e0dd076a581ad2964858676f62c0d800903f8a85f431d1ec2e7b`。

## 缓存主目标失效清理（2027-01-01）

`--target-validity-step` 使用相同输入调用桌面、HPS 随包 JAR 与 APK 生命周期 oracle 的原版单位更新，再与 C 世界帧比较。场景覆盖同数值队伍、死亡和运输目标清理、敌队目标保留、挂载子单位继承父目标、没有继承规则的挂载子单位、未获目标阶段资格的单位，以及炮塔目标不受主目标清理影响。三端各 **2 个快照、1,280 个状态字，零差异**，报告位于 `.local/target-validity-step-phase6-final/report.json`。

首次比较发现合成队伍夹具只设置了队伍槽位编号，原版敌我判定读取的关系字段仍为默认值。夹具现同时设置桌面/HPS 的关系字段 `r` 与 APK 的关系字段 `s`，使不同数值队伍能按原版规则判敌。该夹具修正不扩展 C 的队伍关系模型。

```sh
python tools/build.py --build-dir build-phase6-final --test
python -m pytest --import-mode=importlib -q --ignore=build-callback-candidate
python tools/run_examples.py --build-dir build-phase6-final
python tools/compare_lifecycle.py --target-validity-step --library build-phase6-final/rw_engine.dll --desktop .local/target-timer-reference-desktop --hps-zip .local/events-current-hps.zip --asm-jar C:/Libs/gradle-9.2.1/lib/asm-9.8.jar --apk-jar .local/reference/apk.jar --output .local/target-validity-step-phase6-final
```

C 契约验证了同数值队伍、死亡、运输及挂载继承分支；Python、Java、Rust 生命周期示例验证目标清理、敌队目标保留、未获资格单位和炮塔引用保留。Python 测试为 **19 项通过**。三语言示例的 raw-bit fixture 一致。桌面与 HPS JAR SHA-256 均为 `8a550a37e2d8a5430866090d4e7d5892f9010b47f52a5a09350fc66c620deec9`，APK dex2jar JAR SHA-256 为 `73186193321020367ccade5074d66e90e778611cb4a6a08c784957bda07025b2`；APK 对照在 JVM 运行，不覆盖 Android ART。C 验证 DLL SHA-256 为 `5c1553f6f025aa6f4a2434a3e22c4e185475fffd573c827af2cfa8d679299f56`。

实现还会在目标引用无法解析时清空缓存主目标，但该防御分支没有进入差分场景：公开 `rw_world_set_targets` 会拒绝未知非零目标 ID，引用回收也把主目标作为可达根。三端差分验证的清理条件为数值队伍相等、目标死亡和目标运输。完整原版资格还包含联盟、攻击命令、单位类别、目标免疫和射程条件。`ReferenceLifecycle.targetEligible` 同时关闭搜索并把活动炮塔数置零，因此本报告不覆盖自动索敌、重选、炮塔逐帧调度或武器更新。该切片没有验证完整对局、规则与 AI、网络协议或存档。

## 普通单位战斗 tick 状态契约边界（2027-01-01）

原版 `y.a(float)` 在单位存活且 `bT()` 允许更新后，先逐炮塔调用转向/锁定方法，再执行 `k(delta)`，最后推进每炮塔 `e` 计时。目标阶段 `b(engine, delta)` 位于 `k` 内，按 `ad()` 门控依次处理主目标有效性、`S/T`、自动搜索、攻击和各炮塔的目标/开火状态。方法位置与当前世界状态缺口见 [战斗接口说明](combat.md#攻击目标与炮塔引用)。

Phase 6 的三端 oracle 用 `ReferenceLifecycle.step(float)` 执行原版单位 tick；其资格设置刻意关闭搜索和活动炮塔。对比 `rw_target_state`、计时和炮塔引用的 1,280 个状态字验证只覆盖缓存目标清理。自动索敌需要可哈希的搜索资格、有效范围、目标关系/类型规则和稳定候选顺序；炮塔与武器阶段需要各槽关联目标角、计时、预热/装填/触发状态及具体武器定义。当前没有这些输入时不报告新阶段的 oracle parity。APK 参考仍为 JVM 上的 dex2jar 转换产物，不代表 Android ART。

Phase 7 文档收尾时重新运行了上述 `--target-validity-step` 基线，报告位于 `.local/target-validity-step-phase7-baseline/report.json`。桌面、HPS 和 APK 各 **2 个快照、1,280 个状态字、零差异**。C DLL SHA-256 为 `5c1553f6f025aa6f4a2434a3e22c4e185475fffd573c827af2cfa8d679299f56`。本次复跑仍不覆盖自动索敌、炮塔更新或武器触发。

## 普通单位自动索敌与目标重选（2027-01-01）

`--target-auto-search-step` 调用真实普通单位更新和空间索引。16 类输入覆盖跨队同距、跨桶同距、桶内先后、可反击目标优先、恰好到达射程、六种攻击模式、关闭扫描、同盟、免疫、潜水、缓存保留和延迟扫描。每场记录初始状态和四次步进。原版队伍对象同时登记到队伍槽表，位置在单位更新后、碰撞调度前刷新。活动炮塔数设为零。

| C 构建与 JVM 模式 | 种子 | 每个参考端的快照 | 每个参考端的状态字 | 差异 |
| --- | ---: | ---: | ---: | ---: |
| Zig 0.13.0 / Clang，混合 | 115 | 480 | 77,520 | 0 |
| MSVC Release，纯解释 | 20270101 | 480 | 77,520 | 0 |

```sh
python tools/compare_lifecycle.py --target-auto-search-step --scenes 96 --seed 115 --library build-fresh/rw_engine.dll --desktop "C:/path/Rusted Warfare" --hps-zip "C:/path/RW-HPS-Private-master.zip" --asm-jar C:/Libs/gradle-9.2.1/lib/asm-9.8.jar --apk-jar .local/auto-search-resume-baseline/apk-from-supplied.jar --output .local/target-auto-search-115
```

桌面与 HPS 压缩包内的 JAR 逐字节相同。APK 由本机 `RustedWarfare-1.15.apk`（versionCode 180）重新转换，标准包名与旧 `zx` 前缀均经过数学、单位和索敌差分。APK 结果限于 JVM。两套 C 构建交叉复验两批参考输出和原有 `--target-validity-step`、`--target-timer-step` 输出，均零差异。混合模式命令流重放 1,752 个检查点、480 个快照，零差异。世界哈希版本 7，空世界向量 `c0a82413d4ac2e58`，三语言世界示例 `883f6e7fd6530582`。

实际 HPS 1v1 房间在游戏线程内用三辆重型坦克和临时隔离的空间索引采样 120 帧。装填计时起始为 1,000，覆盖选中、移出射程、重新进入射程和近目标出现后保留缓存。主目标按从零开始的帧号在 0、44、61 帧依次变为 2、0、3。两种 C 构建各比较 `R/S/T` 360 个状态字，均零差异。JUnit 1 项通过，原空间索引、单位与对象列表、计时和队伍计数恢复。此组只对照受控单位的目标与两项计时。

本阶段 Clang DLL SHA-256 为 `7d1c605368c937db3aa81bd645270925de30184fe7da9a5c9ea5d266db536eed`，MSVC DLL 为 `6380eb1aed2c63e5b025944e1988ca9f26b0c3c285b22f8d99402035eb783ebe`。对应报告保存在 `.local/target-auto-search-115/` 和 `.local/target-msvc-115-interpreted/`。

## 世界炮塔调度（2027-01-01）

`tools/compare_lifecycle.py --turret-step --scenes 96` 在普通单位真实更新入口执行 12 类场景。输入覆盖空闲回正、半度内停转、负锁定、加速与恒速追踪、后坐、关联槽、独立多槽、分配前的其他目标和失效引用、自动搜索、瞄准阈值及禁用回正。活动追踪期间保持装填计时大于零。C 合约另覆盖非零局部挂点、回正偏角、非法链接、尾槽、分配失败后原状态重试，以及目标稳定时逐帧零分配。

Clang 混合模式种子 115、MSVC 纯解释模式种子 20270101，每端每批 **864 个快照、149,688 个状态字，零差异**。两种 C 构建都交叉复验两批和已有索敌、主目标及双计时输出。JVM 对照包含桌面、HPS 随包库和本地原始 1.15 APK 的转换结果。桌面和 HPS 随包库相同。混合模式回放 2,608 个命令检查点、864 个快照零差异。哈希版本 8，空世界向量 `3cd030652d80e1d7`，三语言世界示例 `528221728ecb45f1`。

实际 HPS 的同一组 120 帧重坦样本扩展到 `R/S/T`、炮塔目标 `j`、角度 `a/b`、角速度 `c`、锁定 `d`、装填 `e`、瞄准 `g` 和目标偏移 `h/i`。两种 C 构建各 1,440 个状态字零差异。原始数据与探针保存在本机，报告为 `.local/live-turret-clang.json`、`.local/live-turret-msvc.json`。这组采样范围截至瞄准与装填，未触发开火。

## 普通地面直射武器（2027-01-01）

`tools/compare_lifecycle.py --weapon-step --scenes 96` 使用原版单位更新选择开火时机。夹具只提供逐槽类型参数，并实现抽象发射回调，在回调中读取真实炮口与偏移、创建原版弹体。原版 `game.f.a(float)` 执行飞行、到期、命中和受击。16 类场景覆盖普通与连续预热、关联和独立多槽、禁用、预热消退、护盾、修复、到期、高度、致死、移动目标、负锁定、零弹速和额外装填。样本还含负 tick 与 Java 整数回绕。

| C 构建与参考 JVM 模式 | 种子 | 每端快照 | 每端状态字 | 桌面 / HPS 随包库 / APK 差异 |
| --- | ---: | ---: | ---: | --- |
| Zig/Clang，混合 | 115 | 1,632 | 247,087 | 0 / 0 / 0 |
| MSVC，解释 | 20270101 | 1,632 | 247,464 | 0 / 0 / 0 |

桌面和 HPS 随包库的 JAR 内容相同。APK 使用本地提供的 1.15 原始包转换结果，在 JVM 运行。种子 115 的 v3 生命周期回放对照了 4,152 个命令检查点和 1,632 个快照，差异为零。哈希版本 9，独立拼接的 4,320 字节空世界向量为 `ad36b4a6dcc5e016`，三语言 `world` 输出为 `f0cfc62055aad711`。

实际 HPS 另在 1v1 房间游戏线程使用原生重坦的发射方法，逐帧更新两辆坦克和真实在途弹体。240 帧中第 19、75、131、210 帧开火，第 26、83、143、224 帧命中，累计伤害 200。每帧核对 25 个字段，另核对 41 次在途状态的 10 个字段。两个 C 构建各 6,410 字零差异。JUnit 1 项通过，探针核对时钟、空间索引、对象列表、延期队列、统计管理器、单位计数和 ID 分配器恢复。采样与报告仅保留在本地 `.local/live-weapon-*`。覆盖范围限于该房间里的受控战斗。

## 变速与对空弹道（2027-01-01）

`tools/compare_lifecycle.py --flight-step --scenes 96` 使用原版投射物更新与目标重选方法。覆盖加减速、固定升降速度、按弹速爬升、类目切换、关联炮塔、变高目标、到期、目标死亡、同距、免疫、前探、发射者主目标、无人可选与超出单位射程等输入。桌面、HPS 随包库、原始 APK 的 JVM 转换库在种子 115 混合模式各 2,496 个快照、508,902 字，在种子 20270101 解释模式各 2,496 个快照、509,364 字，差异均为零。两种 C 构建交叉复验两组结果，离线回放分别验证 6,312 个检查点。哈希版本 10，空世界 `0099d51593902f15`，三语言示例 `1bbfc5eed0b0ec46`。

更换主目标时，参考夹具保留已存在的炮塔槽。指定毫秒数的回放命令只更新时间，保留 tick。采用含双计时的新夹具重跑挂载目标与运输传播，三端每组 1,344 个快照，分别 358,848 和 364,224 字零差异。

实际 HPS 1v1 游戏线程运行重坦和飞机，记录 254 帧，飞机位置与高度作为 C 输入。第 19、75、131、208 帧发射，第 47、105、167、246 帧命中，累计伤害 200。两种构建各核对 254 × 25 个单位与队列状态字和 132 × 18 个在途状态字，合计 8,726 字零差异。JUnit 1 项通过并核对现场恢复，样本与探针仅存本机 `.local/`。

## 队伍资金与资源建筑（2027-01-01）

`tools/compare_lifecycle.py --economy-step --scenes 96` 在真实矿机、资源制造仪、指挥中心上调用单位帧。参考端使用真实空工厂队列、队伍入账和成本支付方法。样本包括七种建筑等级组合、未建成、运输和死亡、负与超周期计时、更新计数回绕、预计资金到期、余额上限、小数支付、余额不足和运行中改变收入配置。参考端输出预计资金过期警告的帧也核对了清零结果。

Clang 配合混合模式种子 115，MSVC 配合解释模式种子 20270101。两批在桌面、HPS 随包库和 APK 转换库各 1,440 快照、513,024 字零差异。最终两个 DLL 交叉复验两批，v3 回放各 4,512 个命令检查点零差异。世界哈希版本 11，4,328 字节空世界向量 `a3f045eac411e049`，三个 `world` 示例的哈希均为 `1e1373f3615d3449`。

实际 HPS 在 1v1 游戏线程创建七座资源建筑和两个独立队伍，运行 160 帧，期间暂停建造、进入与退出运输状态并更换一座建筑的队伍。原版读取的基础收入为 8、12、18、2、7、14、18。最终余额为 4,835.125 和 4,045.6625061035156。每帧比较两支队伍各六字和七个建筑计时，Clang、MSVC 各 3,040 字零差异。JUnit 1 项通过，恢复空间索引并核对房间队伍、对象列表和时钟。原始样本保存在本机 `.local/live-economy-tick.txt`。

## 资源建筑升级订单（2027-01-02）

`tools/compare_lifecycle.py --upgrade-step --scenes 96` 调用原版矿机和资源制造仪的四种升级动作、工厂订单入口和建筑更新方法。覆盖余额恰好够用、差 0.125、重复购买、跳级、取消、立即重下单、建造和运输期间暂停、完工与收入同帧结算。Clang 混合模式种子 115、MSVC 解释模式种子 20270101，桌面、HPS 随包 JAR 和原始 APK 转换库每端每批 2,208 个快照、501,504 字零差异。两套构建交叉复验两批通过，v3 回放各 5,856 个检查点一致。世界哈希版本 12，4,328 字节空世界向量 `2ccd49bd2c921daa`，三个 `world` 示例的哈希均为 `6b14fa28e8a31c80`。

首次 HPS 1v1 启动在客户端 tick 等待阶段超时。使用原有 Gradle 参数重试，JUnit 1 项通过，游戏线程创建四座建筑和两支独立队伍，执行 16 次购买与取消，12 次生效。第 172、344、355、535、539、865 帧分别完成升级。两套构建各对照 900 帧、36,000 个状态字和 16 个命令结果，差异均为零。探针恢复房间索引，核对队伍、对象列表和时钟。原始样本在本机 `.local/live-upgrade-tick.txt`。死亡、管理移除、换队后缺账户与回滚由 C 合约单独验证。

## 指挥中心生产建造者（2027-01-02）

`tools/compare_lifecycle.py --production-step --scenes 96` 让两座指挥中心执行真实生产动作、队尾取消、临时降额和集结点变更。核对资金、名额、队列、生产者引用、出厂位置、移动命令和首次更新，包含水面出厂后越过岸线。桌面与 HPS 随包 JAR 内容相同，APK 转换字节码在 JVM 执行。每个参考端的结果如下。

| C 构建 | JVM 模式 | 种子 | 快照 | 状态字 | 差异 |
| --- | --- | ---: | ---: | ---: | ---: |
| Clang | mixed | 115 | 2,112 | 1,502,520 | 0 |
| MSVC | interpreted | 20270101 | 2,112 | 1,504,024 | 0 |

两套构建交叉校验两批及升级、收入、战斗、挂载、事件和运输基线。v3 重录重放各 5,664 个检查点一致。世界哈希版本 13，4,332 字节空世界向量 `952cddea88bc75ab`，三个 `world` 示例均为 `b43487fe9cd68026`。C 合约覆盖两座工厂同帧出厂、容量不足、7 个分配失败点、回调读取提交前状态、ID 回绕及切换缓冲后重试。Clang UBSan trap 检查通过。

实际 HPS 1v1 游戏线程执行 9 次下单或取消，6 次生效。两名建造者于第 501 帧生成，ID 为 700003 和 700004，最终余额 3468.125。JUnit 1 项通过，探针报告 `restored=true`。两套构建各对照 520 帧、8,000 个状态字和 9 个操作结果，零差异。原始记录保存在本机 `.local/live-production-tick.txt`。该样本覆盖出厂后的前 20 帧，后续施工和完整对局另行验收。

## 建造者施工和修复已有目标（2027-01-02）

`tools/compare_lifecycle.py --repair-step --scenes 96` 让指挥中心生产建造者，再调用真实单位的修复订单入口。覆盖三种收入建筑、不同等级、出厂后转向和接近、水面矿机、两个建造者同时施工、追加与取消、目标进入运输、整批支付、欠费补款和完工后生命修复。夹具使用空视口，桌面与 HPS 随包 JAR 内容相同，APK 转换字节码在 JVM 上执行。

Clang 混合模式种子 115 和 MSVC 解释模式种子 20270101 每批每端对照 2,544 个快照、1,880,851 个状态字，零差异。两套构建交叉复验两批及 13 组既有生命周期数据。v3 录制和重放各 6,208 个检查点一致。哈希版本 14，4,332 字节空世界向量 `851849224bacaddc`，三语言 `world` 哈希均为 `03e7be4857f5b1d6`。两套构建还复验了普通批量移动、订单和编队三组原版输出，每端共 30,203 个快照，零差异。

实际 HPS 1v1 游戏线程在第 501 帧生产建造者，依次修复两座指挥中心。队伍短缺标志从第 558 帧持续到第 636 帧，中途补款 1,000。未完工目标在第 665 帧完工，至第 820 帧两座建筑均为满生命，订单已清空。JUnit 1 项成功，房间状态恢复。两套构建各对照 27,696 个状态字零差异。原始记录在本机 `.local/live-repair-tick.txt`。C 合约另覆盖订单分配失败、混合队列容量与合并、工作半径边缘、回收仍被订单引用的目标，以及完工扣款后建筑结算失败的整帧回滚。

## 建造者创建资源建筑（2027-01-02）

`tools/compare_lifecycle.py --placement-step --scenes 96` 让指挥中心生产建造者，用原生矿机和资源制造仪的真实动作核对坐标取整、资源点、放置阻挡、占地内清理残骸、欠费重试、接手施工、追加命令、完工与收入。桌面与 HPS 的参考 JAR 内容相同，APK 转换字节码通过 JVM 执行。Clang 混合模式种子 115 和 MSVC 解释模式种子 20270101 每批每端 1,664 个快照、2,247,272 个状态字，零差异。两套构建交叉复验这两批和既有 15 组生命周期输出、3 组移动编队输出。v3 回放各 4,400 个检查点一致。世界哈希 v15，4,332 字节空世界向量 `d730d51c45bbfe0d`，三语言示例均为 `36db3cf91e5aa967`。

实际 HPS 1v1 游戏线程从建造者动作表取得随包 `extractorT1` 和 `fabricatorT1`，在 230×230 地图中用两个建造者连续更新 2,200 帧。初始余额 2,000.125，第 11 帧补款 1,000。矿机和制造仪分别在第 1、14 帧开工，第 1,033、2,045 帧完工。欠费消耗的临时 ID 为 720004，最后余额 338.125。JUnit 1 项成功，房间状态恢复。两套构建各对照 131,831 个状态字，并在第 1、14、2,200 帧核对全部 8 层合计 1,269,600 条地图格记录，零差异。本机数据为 `.local/live-placement-tick.txt` 和 `.local/live-placement-map.bin`。C 合约另覆盖 14 个分配失败点及整帧回滚重试。此样本覆盖随包一级建筑的开工、施工和收入，制造仪死亡爆炸另需核对。

## 1.15 随包资源建筑升级（2027-01-02）

HPS 1v1 游戏线程从已加载的 `custom.l` 取四种建筑定义，调用实际 `upgradeT2` 和 `upgradeT3` 动作。两队各两座建筑，初始各损失 123.375 生命，一队使用 AI 难度 3。16 次命令中 12 次使队列发生变化，覆盖重复购买、无效目标、撤销重下、未完工暂停和运输暂停。6 次转换分别发生在第 172、344、415、539、592、996 帧。最终两座 `fabricatorT3` 的 `V()` 均为 2。JUnit 1 项成功，房间状态恢复。原始记录在本机 `.local/live-upgrade-115-tick.txt`。

两套构建各对照 1,100 帧、44,000 个状态字和 16 个命令结果，零差异。使用同一组步长与命令录制 v3 回放，2,231 个检查点及 253,956 个快照字在两套构建之间一致。另复验十组原生类型和相关场景的桌面、HPS 和 APK 转换字节码输出，以及实际 HPS 旧升级、选址、施工样本。随包类型直接运行的参考端为 HPS。三语言 `world` 示例均通过指挥中心生产、建造者新建随包矿机、矿机升至二级的完整路径。

## 建造者回收己方资源建筑（2027-01-02）

`tools/compare_lifecycle.py --reclaim-step --scenes 96` 对照原生矿机、资源制造仪和指挥中心，覆盖各阶建筑、同队资格、低进度和低生命保护、分批退款、水面范围、升级取消、混合命令队列、新建后回收及地图占地释放。桌面与 HPS 的参考 JAR 相同，APK 转换字节码在 JVM 上运行。Clang 混合模式种子 115 与 MSVC 解释模式种子 20270101 每批每端 1,680 个快照、2,304,462 个状态字，零差异。两套构建各重放 4,726 个检查点，交叉复验 19 组生命周期和 3 组移动编队输出。世界哈希 v16 的空世界向量为 `7f8181fcff38c41e`，三语言示例为 `8b2872aa8340ee3c`。

实际 HPS 游戏线程在开工样本的第 2,201 帧对受损的随包矿机和未完工的随包资源制造仪下达回收命令。制造仪设定分批费用 1,200，进度 0.225，第 2,276 帧移除。矿机剩 320 生命，第 2,300 帧开始扣除生命，第 2,613 帧移除，同时退还未完工升级费 1,400。最终余额 `5008.125142529607`。JUnit 1 项成功，房间状态恢复。两套构建各对照 2,700 帧、167,831 个状态字及 5 次全图八层合计 2,116,000 条地图格记录，零差异。原始记录在本机 `.local/live-reclaim-tick.txt` 和 `.local/live-reclaim-map.bin`。C 合约另核对账户缺失与八层地图分配失败的回滚和重试。盟友权限及采集资源物件另行验收。

## 随包三级矿机换型（2027-01-02）

桌面、APK 和 HPS 的普通三级、超频、强化及共用矿机 INI 逐字节一致。实际 HPS 1v1 游戏线程载入两座受损普通三级矿机、一座超频矿机和一座受损强化矿机，使用两个队伍及四种步长。30 次下单或取消中 24 次改变队列，发生 15 次换型。覆盖双订单的两种顺序、取消首尾、重复动作、退回给付、失效队尾全额退款、施工及运输暂停、生命与护盾恢复。JUnit 1 项成功，房间状态恢复。

Clang 与 MSVC 各对照 1,560 帧、112,320 个 HPS 状态字和 30 个命令结果，零差异。各自录制与重放后，跨构建对比 3,169 个检查点、1,560 个快照共 406,283 个状态字均相同。世界哈希 v17 空世界向量为 `042cc8e87d0e668f`，三语言示例为 `ece89f13546f641d`。示例中超频矿机在回收第 1,109 帧仍在场，第 1,110 帧移除。原始记录在本机 `.local/live-variants.txt`。直接运行随包动作的参考端为 HPS，另交叉复验 19 组三端既有输出。

## 弹体范围伤害与扩展（2027-01-02）

`tools/compare_lifecycle.py --area-step` 通过真实炮塔发射回调配置每颗弹的独立参数，运行原版单位、弹体、空间查询和受击更新。24 类场景覆盖即时、延时、寿命耗尽、扩展、移动进出、双槽齐射、换装、抛射、敌我和中立关系、运输、空中、水下、边缘距离、最小半径、护盾、修复和死亡。逐帧读取固定爆心、计时、命中顺序、生命和来源统计。

| 种子 | JVM 模式 | 场景 | 每个参考端快照 | 每端状态字 | 每端差异 |
| --- | --- | ---: | ---: | ---: | ---: |
| 115 | mixed | 96 | 2,016 | 1,215,134 | 0 |
| 20270101 | interpreted | 96 | 2,016 | 1,215,109 | 0 |

Clang 和 MSVC 分别复验两批桌面、HPS 随包 JAR 和 APK 转换 JAR 的原始输出。各自录制与重放一批 v3 命令流，各 6,668 个检查点一致。空世界 v18 的 4,332 字节向量为 `35166abb0cc73780`，三语言示例为 `a060c81715bce9a2`。两套构建各通过 5 项 C 测试程序和 15 个示例。UBSan trap 通过，范围回滚测试逐次注入 4 处分配失败。另复验 19 组生命周期及 3 组移动编队旧样本。

实际 HPS 房间在游戏线程上创建三辆重型坦克，发射者按原版装填、瞄准与散布发射 4 次。探针将新弹配置为范围伤害 64、半径 112、扩展时间 22、仅敌对单位，然后交给原版弹体更新。两套构建各比较 247 帧、9,730 个状态字，差异为 0。直击与扩展共在 10 帧改变累计伤害，最终值为 `547.93744`。采样结束核实对象、空间索引、时钟、统计与分配器恢复。原始记录保存在本机 `.local/live-area-tick.txt`。

## 随包制造仪连锁爆炸（2027-01-03）

实际 HPS 房间使用 1.15 随包的三种制造仪和重型坦克，共 15 个对象。通过正常死亡和致死受击触发真实类型回调。按原版的两轮更新边界推进 126 帧，另取初始状态和 3 次命令后的状态。逐帧比较单位生命、来源与统计、死亡时间、登记列表、占地格、收入计时、炮塔回正、炮口、地面目标、固定爆心和命中顺序。未完工制造仪直接移除。第 86 帧步长 36，第二轮触发的三级弹保持弹龄 0，下一帧开始扩展。

Clang、MSVC 各对照 130 个快照、48,733 个状态字，差异为 0。两套构建重放 309 个检查点、108,107 个快照字一致。原生测试另覆盖 18 座建筑连锁结算时的两次弹体扩容，注入 15 处分配失败，并验证普通和随包制造仪的施工与回收回滚。v19 空世界向量为 `6ee2e30c1ed4ca71`，三语言示例为 `c2592370224dcde3`。随包死亡回调的实际采样来自 HPS，原始记录位于本机 `.local/live-detonation-turret.txt`。

## 运输引用与挂载传播（2026-12-07）

`--attachment-transport --scenes 96 --seed 115` 调用原版组件，组合运输引用、空间和 K/L 目标更新。覆盖父引用非空时补空而保留子原引用、父退出运输后清除其他引用但保留直接父引用、嵌套和更新顺序。桌面、HPS 随包运行库、APK 字节码各 **1,344 个快照、358,848 个状态字，零差异**。最终 DLL 重新回放同组参考输出后仍零差异，报告在 `.local/attachment-transport-full/` 和 `.local/attachment-transport-final-replay.json`。

真实 HPS 1v1 游戏线程在原有七个探针对象上直接装入 `cN`，执行六次组件更新和后续死亡流程，保持货舱为空。JUnit 1 项、0 failures/errors，Gradle 增量运行 `BUILD SUCCESSFUL in 3m 21s`；宿主状态和六个共享槽规则恢复。C 回放 **19 个快照、8,596 个状态字，零差异**，见 `.local/hps-attachment-transport-replay.json`。这验证运输引用传播，不包含真实装载、卸载或货舱补槽。

C 新测试首先因缺少两个运输 API 得到链接失败，实施后构建和全部契约/分配测试通过。新增断言包含仅运输配置的整帧更新、裸标志拒绝及单父部分更新回滚、帧末错误回滚、标志投影约束和独占运输引用的回收。15 个三语言示例通过；独立只读审查未发现实现缺陷，文档已同步接口条件。桌面与随包 HPS JAR 相同，APK 在 JVM 执行；未将本组验证扩展为完整对局声明。

最终 DLL SHA-256：

```text
2cf636058d810fcedb4874282912336c382276092170516228900c1932a8a375
```

## 有序货舱、自动补槽与解绑事件（2026-12-07）

`--attachment-cargo --scenes 96 --seed 115` 调用真实组件，覆盖槽正序、货舱顺序、空列表/停用槽、自身与已挂载成员、非可下令对象、重复及死亡货物、运输引用清空和解绑事件。桌面、HPS 随包运行库及 APK 字节码各比较 **960 个快照、451,520 个状态字，零差异**。最终 DLL 回放同组输出仍零差异，报告见 `.local/cargo-full/report.json` 和 `.local/cargo-final-replay.json`。

真实 HPS 1v1 游戏线程正常创建 `modularSpider` 及六子，直接装入有序货舱和运输引用，受控修改六槽 D、K/L/J 和类型 aB，执行补槽、重复成员解绑、事件处理及旧死亡流程。Gradle `BUILD SUCCESSFUL in 3m 34s`，JUnit **1 项、0 失败、0 错误、0 跳过**；C 回放 **31 快照、22,951 状态字，零差异**。恢复断言包含六槽 D、六槽目标规则、类型 aB、原监听器、事件队列、单位/投射物列表、队伍计数、时钟和 ID。父原配置 cD=false，清空预置 B 后再执行死亡，因此本组不覆盖空舱换队或载具死亡清舱。

新 ABI 首先得到缺符号红测。独立审查发现公共挂载允许裸 TRANSPORTED 标志的回归，新增断言复现后恢复入口拒绝，同时保留真实运输引用的合法挂载。最终构建和全部 C 契约通过；测试覆盖重复成员仅删首项、事件 4→5→2 的源身份、独占货舱引用回收、补槽后帧末错误回滚，另通过 53 个挂载、5 个货舱和 8 个事件分配失败点。15 个三语言示例实际运行通过，最终只读审查未发现新的可复现问题。

桌面与 HPS 随包 JAR 同版，APK 在 JVM 执行。完整装卸入口、资格/容量、空舱换队、载具清舱、Android ART 和整局逐 tick/序列化验收仍未完成。验证库 SHA-256：

```text
63596c98f239258cd4bd7371004710753dd14615a92e780cda287a7089ec0b27
```

## 载具清舱与死亡时序（2026-12-08）

`--cargo-death --scenes 108 --seed 115` 保留非空货舱执行普通移除、死亡、致死受击、延后清舱、直接清舱及自引用，另覆盖未建成（含延后策略）和已建成无残骸。两种清舱杀死条件、挂载保活/非保活子、重复成员、事件顺序、运输父和位置原始位均参与比较。桌面原版、HPS 随包运行库、APK 字节码各 **660 快照、283,584 状态字，零差异**；报告 `.local/cargo-death-verified/report.json`。

真实 HPS 1v1 游戏线程分别运行 remove/kill/defer/clear/self × kill_contents 0/1 十组，正常创建 modularSpider 与六子，保留未挂载货物及重复成员。只控制共享 eV/fi、补槽和目标规则；仍执行原版清舱、死亡、移除和事件方法。Gradle `BUILD SUCCESSFUL in 3m 29s`，JUnit **1 项、0 失败、0 错误、0 跳过**。C 使用同一记录流回放 **348 快照、257,365 状态字，零差异**。每组均断言六个目标槽、六个货舱槽、一个补槽类型、两个死亡策略类型，以及监听器/事件、单位/投射物列表、队伍缓存、时钟和 ID 恢复。原始输出和最终 DLL 回放哈希保存在 `.local/cargo-death-final-replay.json`。

运行中核实了两个边界：原生附属件 bs 会抑制生命耗尽死亡，因此探针保留其生命 -1 的存活状态，后续使用显式强制死亡；延后清舱仍会执行父类型核爆回调，参考侧仍断言真实核爆。C 尚未实现这两种类型副作用。未建成独立夹具使用原版 NONE 效果配置，避免依赖声音和粒子初始化；不覆盖死亡或移除方法。

新增接口先得到缺符号红测。最终 C 契约、16 个基础生命周期、52 个挂载、5 个货舱、8 个事件分配失败点全部通过，另直接验证嵌套延后载具的强制清舱及先修改合法成员再遇无生命成员时整体回滚。15 个 Rust/Java/Python 示例实际运行通过。两路只读审查未发现可复现实现缺陷，提出的嵌套、部分回滚和未建成/无残骸覆盖缺口均已补证据。

桌面与 HPS 随包 JAR 相同，APK 仍在 JVM 执行。类型死亡抑制、动态清舱表达式、完整装卸、Android ART、完整对局、存档重载、完整回放及联网锁步尚未完成；离线世界命令回放已在后续阶段接入。死亡坠落、跨帧落地清舱和液体沉没已在下一阶段接入并单独回放验证。最终验证库 SHA-256：

```text
8b8d7c7d565d1c9dedc2e0b46a7f64c4113ee9985d26b5efd0983f30d93838c2
```

## 类型生命死亡抑制（2026-12-08）

`--health-death --scenes 56 --seed 115` 直接执行原版自定义类型的 bs 检查、基础受击后的虚调用和强制死亡。覆盖正生命、正负零、(-1,0)、-1、紧邻 -1 的更小 binary32 及 -1,000,000，同时比较已死对象、清舱后检查、父子强制死亡和事件。两端均在空间索引刷新后采样，包含重定位坐标原始位。桌面原版、HPS 随包运行库、APK 字节码各 **616 快照、172,840 状态字，零差异**；报告 `.local/health-death-full/report.json`。

真实 HPS 十组场景使用正常创建且原生 bs=true 的附属件，不改 bs；执行清舱、真实生命检查、零伤害和显式强制死亡。Gradle `BUILD SUCCESSFUL in 3m 47s`，JUnit **1 项、0 失败、0 错误、0 跳过**。当前 C 库回放 **388 快照、286,080 状态字，零差异**，十组宿主与共享配置恢复断言通过；最终报告 `.local/health-death-final-replay.json`。零伤害隔离了尚未移植的护甲、转伤及不可受伤规则，不代表完整自定义伤害一致。

先得到缺少策略常量的编译红测，随后 C 契约、16 个基础生命周期、52 个挂载、5 个货舱和 8 个事件分配失败点通过。新增断言区分基础与生命周期受击结果，验证已死对象检查、异常浮点环境不改状态、清舱与强制移除绕过策略。15 个三语言示例通过。独立只读审查未发现阻断缺陷，文档及基础接口断言缺口已补齐。

桌面与 HPS 随包 JAR 相同，APK 在 JVM 执行。完整原版动态表达式系统、完整装卸和自定义受击、Android ART、完整对局及存档重载/完整回放/网络验收仍未完成；C ABI 的动态清舱回调已接入并通过定向契约测试；死亡坠落、跨帧落地清舱、液体沉没和落地后的残骸策略已通过四组 HPS 回放。离线世界命令回放已在本节后续单独验证。验证库 SHA-256：

```text
a24d2e3d29b9b9f99c68506181862c4dad214562c0d0e2cb7b692e7e24eba67c
```

## 死亡坠落补丁收口（2026-12-11）

历史交接后的最新 `build-fresh` 产物重新回放四组 HPS 死亡坠落输入（非液体/液体 × 落地保留/移除）。每组 **42 个快照**，分别比较 **31,066、31,071、31,066、31,071 个状态字，零差异**；回放使用的 DLL SHA-256 为：

```text
a24d2e3d29b9b9f99c68506181862c4dad214562c0d0e2cb7b692e7e24eba67c
```

本轮同时完成 `python tools/build.py --test --build-dir build-fresh`（C contract/world/terrain/combat、9 个帧路线/死亡回滚、16 个生命周期分配失败、52 个挂载、5 个货舱、8 个事件、4 个坠落/帧死亡回滚全部通过），`python tools/run_examples.py --build-dir build-fresh`（Python/Java/Rust 原始位输出一致），以及失效货舱 ID 回归（返回 `RW_NOT_FOUND` 且不部分提交）。

坠落接口当前仍只覆盖基础运动、落地清舱、液体沉没和落地后的残骸策略；完整原版动态表达式系统、完整装卸资格、具体类型副作用、Android ART、完整对局、存档重载、完整回放及联网锁步不在本轮范围。

## 动态清舱条件（2026-12-12）

新增 `rw_world_set_cargo_condition`，保持 `rw_object_state` 和 `rw_lifecycle_state` 的 ABI 布局不变，在 C 私有世界条目中保存借用的回调和 context。死亡、普通移除和延后坠落落地三条自动清舱入口都复用同一求值逻辑：空舱不调用回调，同一父对象的一次清舱只调用一次，返回值对全部货物生效；负错误码沿现有双缓冲事务回滚。显式 `rw_world_clear_cargo` 不调用回调，继续使用调用方传入的 `kill_contents`。

`tests/test_combat.c` 新增动态结果覆盖、父对象快照字段、空舱跳过、显式清舱隔离、非法回调返回、参数校验、错误回滚、致死受击和三条自动入口调用次数断言。回调重入同一 world 的写入或惰性写入返回 `RW_INVALID`；world 及所属路径任务的 void destroy 在回调期间不释放资源，须在回调结束后重试。审查发现路径任务释放原先遗漏此限制，现已补齐 owner 检查；等待及已交付任务在回调尝试销毁、外层错误回滚后仍可读取，回调结束后可以正常销毁。跨帧落地回调失败另验证父子状态、货舱和时钟整体回滚。

本轮从提交基线导出 `build-callback-candidate/`，只加入本批改动，用于排除工作区另一项未提交状态哈希功能的影响。以下命令均退出 0：

```sh
python build-callback-candidate/tools/build.py --test --build-dir build-callback-candidate/build
python build-callback-candidate/tools/run_examples.py --build-dir build-callback-candidate/build
python -m unittest discover -s build-callback-candidate/tests -p 'test_*.py'
```

C contract/world/terrain/combat 通过；路线/死亡、基础生命周期、挂载、货舱、事件和坠落/帧死亡分别通过 9、16、52、5、8、4 个分配失败点，未保留分配或部分状态。Python/Java/Rust 共 15 个示例实际运行，三个 lifecycle 示例均注册真实回调，以返回 0 覆盖静态 KILL，并断言只调用一次、货物生命仍为 100，随后注销条件。Java 实际使用 FFM upcall stub，Rust 使用 extern C 回调；Python 另验证整数、裸指针、错误签名的 CFUNCTYPE 被拒绝。Python 单元测试 12 项全部通过。Rust 保留既有未使用声明告警；回调和 context 的保活仍由宿主负责。

最终审查另发现 Java `close()` 在 C 拒绝回调内销毁后仍清空句柄，真实 upcall 回归先复现 `World closed`。绑定现对可能触发回调的生命周期入口记录调用深度，在回调中关闭时抛出 `IllegalStateException` 并保留资源；正常及异常返回都恢复深度，结束后可再次关闭。新增示例在回调内捕获关闭错误，随后继续读取货物并正常释放世界。修复后再次运行上述 `run_examples.py`，15 个示例全部通过；C 源码与库产物未改变。

同一候选 DLL 重放已保存的四组真实 HPS 死亡坠落输入，每组 42 快照，分别比较 31,066、31,071、31,066、31,071 个状态字，全部零差异。输入和参考文件 SHA-256 与历史记录一致；沿用历史探针状态口径，未比较宿主其他单位占位。报告为 `.local/death-fall-callback-candidate-replay.json`。本轮没有重新启动 HPS，也没有运行 Android ART；动态回调是 C/宿主契约验证，不代表完整原版动态表达式系统完成。

## 世界命令离线记录与重放（历史 v2，2026-12-12）

`tools/replay_world.py` 复用 `tools/compare_world.py` 的 C ABI 驱动路径，将 ABI 版本、动态库 SHA-256、命令/快照/来源 SHA-256、状态字数量、命令原文、快照来源行号和逐次状态原始位保存为 v2 `rw-world-replay` JSON。摘要使用键排序、紧凑分隔符的 JSON 编码，保留列表元素和来源字典的边界。加载时严格检查摘要、状态字格式、数量、来源序号和 ABI；重放在执行 C ABI 前先拒绝动态库 SHA-256 或 ABI 不匹配，再逐快照比较，最多报告 10 个首批差异及其输入行。单元测试实际改动命令、快照和仍合法的来源行号，确认在加载引擎执行前拒绝摘要不一致的记录。

使用 `compare_world.command_scenarios(seed=115, steps=12)` 生成的真实命令流，v2 记录 **340 条命令、133 个快照、49,698 个状态字**；记录和重放均使用上述隔离候选的 `build-callback-candidate/build/rw_engine.dll`，SHA-256 为 `977a7eca604a3b3a9497519e21a98e03a2dcecc67b80d675ad2ecd3416820c06`，重放结果为 **0 个差异**。报告为 `.local/replay-smoke/replay-candidate-report.json`。无密钥摘要只检测与记录摘要不一致的改动，不认证来源，也不能防止内容与摘要被一起改写。该命令流验证已实现世界子系统的离线确定性，仍不代表完整对局存档、跨版本兼容或联网锁步。

复现命令：

```sh
python build-callback-candidate/tools/replay_world.py record --library build-callback-candidate/build/rw_engine.dll --input .local/replay-smoke/commands.txt --output .local/replay-smoke/world-replay-candidate.json
python build-callback-candidate/tools/replay_world.py replay --library build-callback-candidate/build/rw_engine.dll --input .local/replay-smoke/world-replay-candidate.json --output .local/replay-smoke/replay-candidate-report.json
```

## 世界状态哈希与 v3 回放（2026-12-12）

新增 ABI 函数 `rw_world_state_hash_version` 和 `rw_world_state_hash`，既有结构布局不变。C 契约验证了独立空世界向量 `ba84347a5ff6e89e`、重复读取、不同分配地址、+0/-0、单位更新顺序、货舱顺序、未使用附件槽、事件队列、路径任务、保留的移除对象、地图变化、只读连通区预热及整帧失败回滚。排序缓冲分配失败保持输出哨兵；52 个附件事务分配失败点的前后世界哈希完全一致。

Clang（Zig 0.13 驱动）和 MSVC Release 各通过 5 项 C 契约、各 15 个三语言示例；5 项 UBSan trap 检查通过。Python/Java/Rust 的 world 示例均得到 `hash 1 0d8caac785c7af00`。本轮同时修复 Windows 构建不刷新导入库的问题：旧 `.lib` 会令 Rust 找不到新 DLL 中已存在的导出符号，现在构建 DLL 时同步生成导入库，复测通过。

v3 在每条命令后记录哈希，并在 route/plan/schedule 内部每帧额外记录。9 项 Python 测试通过，其中真实 DLL 测试确认空世界的公开 dump 不变时，地图变化仍能被哈希检出，复合 schedule 的内部帧也被记录。340 条真实命令产生 133 快照、49,698 状态字、340 哈希检查点；同一 DLL 记录重放零差异，Clang/MSVC 的快照、来源和哈希逐项比较零差异。报告为 `.local/replay-smoke/replay-v3-report.json` 和 `cross-compiler-v3.json`。对应库 SHA-256：

- Clang：`00fb500c657030ccb6284689dbf50d0076c1531b4c839ddc5f4b20ae700e66f0`
- MSVC：`4ce8ab5bb89b6c0c74e446e0295c5a780fcee8a6fa2766733cf6b8cfb9f9bfee`

2026-12-13 补测空世界。依次执行 `new`、`inspect`、`travel`、`orders`、`march`，v3 录制和重放均保留 4 个空字符串快照、0 个状态字和 5 个哈希检查点。纯空白或非法十六进制状态字仍被拒绝。旧 v2 记录需用原始命令重新录制。

当前回放命令只覆盖移动、碰撞、地图、寻路和编队，未接入战斗和生命周期命令；C 哈希本身覆盖已装入的这些状态。FNV-1a 不是原版 checksum 或密码学认证，宿主回调的逻辑与 context 不在编码内。本轮未执行新 HPS/Android 采样、32 位构建或大型地图性能测试，不代表完整对局、存档加载和网络锁步验收。

## 挂载建造进度与哈希版本 2（2026-12-15）

创建测试向原版类型工厂提供预置子实例，保留创建组件、队伍处理、挂载和更新逻辑。覆盖空槽、普通挂载、逐槽关闭继承、负零、最接近 1 的较小 binary32、超过 1 和时间回绕。把未登记的父单位从未完工调到 1.25 时，直接装入生命快照导致三个参考端各 60 个快照中有 20 个差异。改用与挂载继承共用的主进度调整入口后，完成以下比较。

```sh
python tools/compare_lifecycle.py --desktop "C:/path/Rusted Warfare" --hps-zip "C:/path/RW-HPS-Private-master.zip" --asm-jar C:/LIbs/android/sdk/cmdline-tools/latest/lib/external/org/ow2/asm/asm/9.11.1/asm-9.11.1.jar --apk-jar .local/reference/apk.jar --library build-current/rw_engine.dll --attachment-build --scenes 192 --seed 115 --output .local/attachment-build-final
```

桌面、HPS 随包库、APK 字节码各 **1,920 快照、462,720 个状态字，零差异**。另跑 96 个场景的 `--attachment-cargo` 和 `--attachment-transport`，每端各 960 和 1,344 个快照，均零差异。桌面和 HPS 随包库的 JAR 摘要相同。APK 在 JVM 执行，未验证 Android ART。

实际 HPS 1v1 游戏线程创建 `modularSpider` 与六个自动子单位，父主进度 0.375、已结算进度 0.125，六槽交替启用继承。探针覆盖首次挂载、拆装、负零、完工和死亡，断言宿主及六个槽定义已恢复。JUnit 1 项通过，无失败、错误或跳过。最终 C 库重放 **20 快照、8,910 个状态字，零差异**，报告在 `.local/hps-attachment-build-replay.json`。C 端仍由宿主提供子对象，未验收按类型创建和资源结算。

C 契约检查了成环、重复 ID、全空批次、分配失败和部分写入后的单父及整帧回滚。5 个 C 测试程序、15 项 Python 测试和 15 个三语言示例通过。状态哈希版本 2 的空世界向量为 `9445d06b116d79dd`，三个 world 示例均为 `hash 2 6aed8e3f0320c393`。ABI 仍为 1，离线回放格式仍为 v3，加载时拒绝旧哈希版本。重新录制并重放 340 条世界命令，133 个快照、49,698 个状态字和 340 个哈希检查点零差异。该命令流与上面的生命周期差分独立。DLL SHA-256 为 `f051fe9e79b21c69195c728a3dd6243abbe9d9521f30e151d455e3b13d8ef308`。

## 生命周期命令离线回放

`tools/replay_world.py record --lifecycle` 复用生命周期差分执行器。每条成功命令都记录世界哈希，包括未输出快照的中间状态。`dump` 同时记录快照、命令行号和序号。两种命令流的 `add` 和 `dump` 含义不同，因此新格式 `rw-lifecycle-replay` 将格式名纳入命令摘要。默认 `rw-world-replay` 的 v3 摘要保持不变。

使用上述 DLL 重新录制并重放已保存的 34 组实际 HPS 输入。C 端 **8,022 个命令检查点、1,101 个快照、30,805,744 个状态字**全部一致。逐组与实际 HPS 输出比较，共 **8,799,344 个采样状态字，零差异**。其中四组坠落探针只导出了探针对象状态，地图装入后的 13 个快照各缺少 230 × 230 × 8 个地图字。这些地图字只在 C 录制与重放之间核对。报告位于 `.local/replay-smoke/lifecycle/report.json`。本批使用已有宿主采样，未重新启动 HPS。

19 项 Python 测试通过，覆盖无快照时定位已结算进度变化、跨场景命令来源、格式误改和输入长度错误。最终解析器复查 34 组输入的 8,022 条命令并重跑挂载创建差分，桌面、HPS 随包库和 APK 各 1,920 个快照零差异。原有世界记录的 340 个检查点和 133 个快照重放一致。两种格式仍使用项目自定义命令流，原版存档字节、联网锁步和整局回放另行验收。

## 直接装入、移出与运输事件（2026-12-16）

以 `--scenes 108 --seed 115` 分别运行三组差分。桌面、HPS 随包运行库和 APK 字节码在每组中的比较数相同，均为零差异。桌面与随包库的 JAR 摘要相同，APK 在 JVM 上运行。

| 场景 | 每个参考端快照数 | 每个参考端状态字数 |
| --- | ---: | ---: |
| `--cargo-transfer` | 1,188 | 436,356 |
| `--attachment-cargo` | 1,080 | 507,960 |
| `--cargo-death` | 660 | 283,584 |

实际 HPS 1v1 游戏线程调用原版直接装入和移出方法。覆盖重复成员、首项移除、成员缺失但运输父匹配、事件源消息、挂载和死亡。JUnit 1 项通过，宿主与共享配置恢复。C 重放 **41 个快照、33,402 个状态字，零差异**。另将该组和既有 34 组一起重录重放，8,312 条命令、1,142 个快照、30,839,146 个 C 状态字一致。按上节坠落地图采样范围对照 HPS 的 8,832,746 个状态字，零差异。

两个构建目录的 C 契约和回滚测试通过，货舱分配故障覆盖 11 个失败点，包含父事件已入队时子事件扩容失败。19 项 Python 测试和 15 个三语言示例通过。验证库 SHA-256 为 `6b8423c544ddf32d97b50e9305f48584ddc590b2e2a5451f8fdeb9255a793fc9`。本组未覆盖资格检查、卸载寻位和中立换队。

## 装载资格与占格（2026-12-17）

`tools/compare_lifecycle.py --cargo-load` 对照原版自定义载具的资格查询、尝试装入和占格结果，同时比较运输关系、舱单和父子事件。首次运行 8 场时，三个参考端各有 74/296 个快照出现差异，集中在状态字 224、225。夹具复用了中立队伍单例，导致上一场登记计数留到下一场。改为每场首次使用中立队伍时重建其计数缓存，再以 `--scenes 108 --seed 115` 分别运行以下六组，三个参考端均零差异。

| 场景 | 每个参考端快照数 | 每个参考端状态字数 |
| --- | ---: | ---: |
| `--cargo-load` | 3,996 | 1,613,151 |
| `--cargo-transfer` | 1,188 | 436,356 |
| `--attachment-cargo` | 1,080 | 507,960 |
| `--cargo-death` | 660 | 283,584 |
| `--attachment-build` | 1,080 | 260,280 |
| `--death-fall` | 1,080 | 262,148 |

桌面与 HPS 随包库的 JAR 摘要相同。APK 字节码在 JVM 上执行，未验证 Android ART。差分覆盖容量与占格、按人数计数、整数回绕、标签、八种移动类型、队伍、建造进度、卸载状态及既有父关系。特殊禁运状态由宿主传入，C 测试覆盖该标志，尚未逐类验证原版特殊判定。

实际 HPS 1v1 游戏线程用 `modularSpider` 和六个自动创建的子对象执行受控装载，结束后恢复共享定义。JUnit 1 项通过，无跳过、失败或错误。C 重放该组 367 条命令，**61 个快照、49,605 个采样状态字零差异**。连同既有样本重录并重放共 36 组，8,679 条命令、1,203 个快照、30,888,751 个 C 状态字一致。与 HPS 共有的 8,882,351 个采样状态字零差异。四组坠落场景未采集的地图层仅在 C 录制与重放间比较。

5 个 C 测试程序、19 项 Python 测试和 15 个三语言示例通过。货舱分配故障覆盖 15 个失败点，包括替换标签和装入时的事件回滚。差分、示例和回放使用的 DLL SHA-256 为 `f89ba1144daae27e6e70c9b4a4132cab4ea23fdf0d3ed38b715513b1a2ac649a`。

世界哈希版本 3 纳入运输规则和标签，空世界向量为 `3e0c9143d9838b9c`。ABI 仍为 1，回放格式仍为 v3。使用哈希版本 1 或 2 的记录须用原命令流重录。重录后，装载资格命令流的 16,857 个检查点、3,996 个快照和 1,613,151 个状态字一致。普通世界命令流的 340 个检查点、133 个快照和 49,698 个状态字一致。中立自动换队、按类型自动创建和完整对局仍待验收。

## 货舱卸载寻位与驶离（2026-12-24）

`tools/compare_lifecycle.py --cargo-unload` 使用固定货舱卸载夹具，覆盖受阻回舱、强制卸载、原位卸载、驶离订单、离舱事件、初始避碰状态和卸载后再次装入。桌面、HPS 随包库和 APK 字节码各比较 **16 个快照，0 个位差异**。APK 在 JVM 上执行，未验证 Android ART。该组使用本机现有参考 JAR，HPS ZIP 为验证时按 `Server-Core/libs/game-lib.jar` 目录结构封装的副本。原夹具未推进卸载计时，逐帧边界由下一节补充。

本轮实际验证命令：

```sh
python tools/compare_lifecycle.py --cargo-unload --desktop "C:/Users/Administrator/Downloads/Rusted Warfare" --hps-zip .local/cargo-unload-current-reference/hps-reference.zip --apk-jar .local/reference/apk.jar --asm-jar D:/Libs/android/sdk/cmdline-tools/latest/lib/external/org/ow2/asm/asm/9.11.1/asm-9.11.1.jar --output .local/cargo-unload-current
python tools/build.py --test
python -m pytest --import-mode=importlib -q --ignore=build-callback-candidate
python tools/run_examples.py
```

四项命令分别得到卸载差分三端零差异、C 合约与分配失败回滚通过、19 项 Python 测试和 52 个子测试通过、Python/Java/Rust 共 15 个示例输出一致。示例报告世界哈希版本 4，值为 `628aacefd2488d15`。本轮没有重新启动 HPS，也没有验证 Android ART、完整对局、存档重载或网络锁步。

## 卸载避碰时序边界（2026-12-25）

核对原版 `custom.j` 卸载方法、`y.a(float)`、`am.bT()` 和 `y.k(float)` 后，保留卸载先写待排除载具、下次有效更新才同步当前排除对象的顺序。非 `ORDERABLE`、未建成、运输中及死亡对象暂停这一更新。归零帧仍排除载具，下一次有效更新才清除。独立 `rw_world_collide` 不推进计时，卸载后立即调用仍可能推开重叠对象。C 生产代码仅删除 `step_units` 内重复的 `ORDERABLE` 判断，ABI、绑定和世界哈希版本均未改变。

`tests/test_combat.c` 新增真实重叠的可移动碰撞体，分别验证立即碰撞会产生接触和推力，以及先 `step(0)` 再碰撞时排除已生效且双方推力不再增加。另检查非 `ORDERABLE`、未建成、重新入舱、恢复更新、归零后暂停清除和死亡暂停。`step(0)` 仍会消费已有推力，因此碰撞前后以更新后的推力为比较基准。

保留原夹具的 16 个快照，另加两个自定义单位的隔离场景，覆盖普通卸载的 45 时间、挂载槽原位卸载的 85 时间、零步长、半步长、未建成与运输暂停、恢复和归零清除。这个场景关闭碰撞并使用零驶离距离，碰撞、死亡暂停和非 `ORDERABLE` 行为由 C 单测单独验证。参考夹具通过真实构造器初始化被 `Unsafe.allocateInstance` 跳过的动画状态对象，避免活单位更新时空引用，仍调用原版更新方法。

本轮四组报告均为 `passed`，下表数量适用于每个参考端。桌面与 HPS 随包 JAR 的摘要相同，APK 字节码在 JVM 执行。

| 场景 | JVM 模式 | 快照数 | 状态字数 | 位差异 |
| --- | --- | ---: | ---: | ---: |
| `--cargo-unload` | mixed | 31 | 15,622 | 0 |
| `--cargo-unload` | interpreted | 31 | 15,622 | 0 |
| `--cargo-transfer --scenes 12` | mixed | 132 | 48,414 | 0 |
| `--cargo-death --scenes 12` | mixed | 73 | 31,313 | 0 |

`python tools/build.py --test` 的 5 个 C 测试程序通过，包括 27 个货舱分配故障注入点及相关事务回滚。`python -m pytest --import-mode=importlib -q --ignore=build-callback-candidate` 得到 19 passed、52 subtests passed。`python tools/run_examples.py` 的 15 个 Python／Java／Rust 示例输出一致，世界哈希仍为版本 4、`628aacefd2488d15`。保留既有 pytest-asyncio 弃用告警和 Rust 未使用声明告警。

同一卸载命令流以 v3 生命周期格式录制并重放，175 条命令、175 个哈希检查点、31 个快照和 15,622 个状态字全部一致。复现命令如下，`C:/LIbs` 在本机解析至 `D:/Libs`。

```sh
python tools/compare_lifecycle.py --cargo-unload --desktop "C:/Users/Administrator/Downloads/Rusted Warfare" --hps-zip .local/cargo-unload-current-reference/hps-reference.zip --apk-jar .local/reference/apk.jar --asm-jar C:/LIbs/android/sdk/cmdline-tools/latest/lib/external/org/ow2/asm/asm/9.11.1/asm-9.11.1.jar --output .local/cargo-unload-hardening
python tools/compare_lifecycle.py --cargo-unload --java-mode interpreted --desktop "C:/Users/Administrator/Downloads/Rusted Warfare" --hps-zip .local/cargo-unload-current-reference/hps-reference.zip --apk-jar .local/reference/apk.jar --asm-jar C:/LIbs/android/sdk/cmdline-tools/latest/lib/external/org/ow2/asm/asm/9.11.1/asm-9.11.1.jar --output .local/cargo-unload-hardening-interpreted
python tools/replay_world.py record --lifecycle --library build/rw_engine.dll --input .local/cargo-unload-hardening/input.txt --output .local/cargo-unload-hardening/replay.json
python tools/replay_world.py replay --library build/rw_engine.dll --input .local/cargo-unload-hardening/replay.json --output .local/cargo-unload-hardening/replay-report.json
```

移交与死亡回归使用相同参考参数，分别替换为 `--cargo-transfer --scenes 12` 和 `--cargo-death --scenes 12`，报告在 `.local/cargo-transfer-hardening/report.json` 和 `.local/cargo-death-hardening/report.json`。卸载报告位于上述两个输出目录的 `report.json`。这批验证使用的 DLL SHA-256 为

```text
6a160a8a11d0c6e2dfa94d05f4e7b2187966fe7d12aa1ac08619d44a7204abae
```

本轮未重新运行实际 HPS 宿主、Android ART、完整自定义单位逐帧行为或完整对局。隔离夹具和离线回放的结果仅覆盖上述边界，不能推广到完整存档或联网锁步。

## 中立载具换队（2026-12-19）

`tools/compare_lifecycle.py --cargo-team` 分别比较实际队号、空间桶队号、队伍登记与计数、舱单、挂载和事件顺序。场景覆盖装入时采用乘员队伍、空舱回中立、货舱与挂载槽独立保队、同队分支、重复成员、循环引用、解绑及死亡。首次 8 场的 104 个快照中，三个参考端各有 11 个快照出现差异。普通移除后仍被货舱引用的活对象会在换队时重新登记，原先只遍历活列表会漏计。改为统计全部保留对象的登记状态，并将队伍登记作为回收根。C 测试还验证了去掉舱单和事件引用后跨扩容保留登记，后续死亡时注销。

以 `--scenes 108 --seed 115` 分别运行七组差分。桌面、HPS 随包库和 APK 字节码每端合计 **10,920 个快照、4,598,859 个状态字，零差异**。桌面与 HPS 随包库的 JAR 摘要相同。APK 字节码在 JVM 上执行，未验证 Android ART。

| 场景 | 每个参考端快照数 | 每个参考端状态字数 |
| --- | ---: | ---: |
| `--cargo-team` | 1,404 | 970,704 |
| `--cargo-load` | 3,996 | 1,613,151 |
| `--cargo-transfer` | 1,188 | 436,356 |
| `--attachment-cargo` | 1,080 | 507,960 |
| `--cargo-death` | 660 | 283,584 |
| `--attachment-build` | 1,080 | 260,280 |
| `--events` | 1,512 | 526,824 |

实际 HPS 1v1 游戏线程用 `modularSpider` 和六个自动创建的子对象验证换队。首次探针误将中立队当作玩家，触发前置断言。改为从非负队号中选择两名玩家，单独取得中立队。重跑 JUnit 1 项通过，无跳过、失败或错误，宿主与六个槽的配置均恢复。C 重放本组 105 条命令，**13 个快照、11,320 个采样状态字零差异**。

连同既有样本重录并重放共 37 组，8,784 条命令、1,216 个快照、30,900,071 个 C 状态字一致。与 HPS 共有的 8,893,671 个采样状态字零差异。四组坠落场景未采集的地图层仅在 C 录制与重放间比较。5 个 C 测试程序、19 项 Python 测试和 15 个三语言示例通过。货舱分配故障覆盖 21 个失败点，包含换队栈、槽开关和事件分配失败的事务回滚。验证库 SHA-256 为 `5f04736805abc6aae00cb92d188be62078a7691deb44062aa2389e88e6f28580`。

ABI 仍为 1，世界哈希和回放格式仍为版本 4。换队策略使用原运输标志和槽开关字的空闲位。原有 36 组 HPS 样本、装载资格流和普通世界流的检查点摘要在新旧库间一致。换队流的 6,660 个检查点、1,404 个快照和 970,704 个状态字重放一致。新绑定需要提供 `rw_world_set_attachment_keep_team` 的动态库。回放工具校验库摘要，换库后须用原命令流重录。视野刷新、完整队伍经济缓存、按类型自动创建和完整对局仍待验收。

## 独立炮塔转向（2026-12-26）

新增 `rw_turret_motion` 五浮点 ABI 与 `rw_turret_turn`，按原版 `y.a(float,float,int)` / APK `bp.a(float,float,int)` 更新单个调用方持有的炮塔角度和角速度，并返回剩余角差。契约测试覆盖非正加速度、零和负减速度、有符号零、逆向角速度、恰好抵达、越过目标、错误参数、非最近舍入模式及失败时状态和输出不变。Rust、Java 和 Python 示例调用同一 C 函数。

当前 `build-current` 运行结果如下：

| 检查 | 实际结果 |
| --- | --- |
| `python tools/build.py --build-dir build-current --test` | C 合约与事务回滚测试通过 |
| `python tools/run_examples.py --build-dir build-current` | Python、Java、Rust 共 15 个示例输出一致 |
| `python tools/compare_combat.py --turret-turn --samples 3000 --steps 600` | 桌面、HPS 随包库、APK 各 17,640 次调用，各 105,840 个状态字，零差异 |
| 同差分命令加 `--java-mode interpreted` | 三参考端同配置零差异 |

两种 Java 模式比较的是同一 `build-current/rw_engine.dll`，本轮最终构建 SHA-256 为 `61845790af20cfa13a207fb9a4f3ab410fc264ae8eb4acc76b4222c677579897`。每种模式下桌面、HPS 随包库和 APK 分别为 17,640 次调用及 105,840 个状态字，零差异。参考文件中桌面与 HPS 随包库 JAR 摘要相同；APK 字节码在 JVM 执行，未验证 Android ART。此接口只覆盖独立数值转向，没有加入世界炮塔状态、目标资格和逐帧调度，也不覆盖瞄准、预热、装填、散布、发射、弹道或整局战斗。

## 世界炮塔状态存储与哈希（2026-12-26）

`rw_world_set_turrets` 与 `rw_world_get_turrets` 让世界对象持有炮塔运动状态及局部挂点。C 契约检查写入、读取、清空和无效输入，分配失败注入验证替换配置保留原状态，并以独立构造的 4,304 字节空世界向量锁定哈希 `b27bf1fa731fc55a`。世界状态哈希版本升至 5，纳入炮塔数量、运动参数和挂点。旧哈希版本 4 的回放会被拒绝，须从原命令流重新录制。

Python、Java 和 Rust 的 `world` 示例都写入、读取并清空一个炮塔状态，三者输出同一世界哈希 `91934a8e8bc14b30`。Java 示例还验证 1 字节的部分状态缓冲区会被拒绝，且先前写入的炮塔状态仍可读取。验证命令及结果如下：

| 检查 | 结果 |
| --- | --- |
| `python tools/build.py --build-dir build-fresh --test` | C 合约与事务回滚检查通过 |
| `python -m pytest --import-mode=importlib -q --ignore=build-callback-candidate` | 19 passed，54 subtests passed |
| `python tools/run_examples.py --build-dir build-current` | Python、Java、Rust 共 15 个示例输出一致 |

该阶段验证世界炮塔状态的保存、读取、清空和哈希，不验证自动索敌、炮塔调度、装填、射击或弹道。pytest 输出了现有的 `pytest-asyncio` fixture loop scope 弃用警告；Rust 示例输出已有的未使用声明警告。
