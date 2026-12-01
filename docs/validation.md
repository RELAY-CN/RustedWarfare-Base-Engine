# 实际验证记录

验证日期：2026-12-01。以下是本机运行结果，不代表其他编译器、操作系统或完整对局已获验证。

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
python tools/compare_reference.py --desktop "C:/path/Rusted Warfare" --hps-zip "C:/path/RW-HPS-Private-master.zip" --apk-jar ".local/reference/apk.jar" --asm-jar ".local/tools/asm.jar" --samples 2000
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

## 尚未验证

- 完整服务器启动、网络对局、ASM/Mixin 变换、插件行为和整局状态哈希。
- Android ART、真实设备、其他 CPU/编译器/libm；MSVC 配置存在但未执行。
- 地形阻挡、寻路、全局碰撞调度、编队取消命令等外部状态副作用。
- 全部 binary32 输入的穷举或形式化证明；超出约定输入域的位级行为。

桌面 JAR 与服务器包内 JAR 相同。该结果证明本次输入下 C 内核与这份原生游戏运行库一致，**不证明与整个私有无头服务器的完整对局数据一致**。
