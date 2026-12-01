# RustedWarfare Base Engine

以 **C17** 编写的可嵌入 Rusted Warfare 数值内核，通过同一 C ABI 提供 Rust、Java、Python 调用示例。

项目最终的“引擎”范围是：除渲染、显示、操控之外的游戏逻辑。目前交付的是数学、空地移动、转向、单位两两推开与邻近候选收集的首版内核。**还不能运行完整对局，也不能宣称整个引擎与原版完全一致。**

## 当前能力

- 保留原版查表三角函数、角差、距离、插值、Java 浮点到整数转换与线段相交语义。
- 空地运动：直接速度与惯性模式、漂移衰减、侧移、碰撞偏移消费。
- 转向：角速度/角加速度、转向锁、倒车切换。
- 碰撞：层过滤、排除单位、质量分配、编队权重、静态目标、接触记录、最多 10 个邻近候选。
- C ABI 无堆分配、无可变全局世界，状态和生命周期由宿主持有。

完整寻路、地图阻挡、全局碰撞调度、命令、单位定义、武器、经济、AI、网络同步、存档等仍待实现，见 [架构与后续边界](docs/architecture.md)。

## 构建与运行

需要支持严格浮点的 C17 编译器。Python 脚本支持 Clang/GCC 风格驱动；MSVC 请使用 CMake。构建不会自动下载依赖。

```sh
python tools/build.py --test
python tools/run_examples.py
```

第二条命令需要 Python 3.9+、JDK 22+ 和 Rust 1.85+，会实际编译 Java、Rust 示例，并运行三种语言。工具缺失或任何结果不符都会失败，不会跳过。可用 `--rustc`、`--rust-linker`、`--java`、`--javac` 指定路径。

支持显式选择编译器，例如安装了 Zig 时：

```sh
python tools/build.py --cc "zig cc" --test
```

CMake 入口：

```sh
cmake -S . -B build-cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build-cmake --config Release
ctest --test-dir build-cmake -C Release --output-on-failure
```

Windows 的 DLL 名为 `rw_engine.dll`；Linux/macOS 分别为 `librw_engine.so`、`librw_engine.dylib`。CMake 的多配置生成器可能将产物放在 `Release/` 子目录，运行示例时传 `--build-dir build-cmake/Release`。

三个示例执行相同的移动和碰撞，输出位置及推开向量的 binary32 原始位模式：

```text
3fb4f32d 3fb516b8 c0262c85 3eb0eb52 40262c85 beb0eb52
```

独立运行 Python / Java：

```sh
python examples/python/collision.py build/rw_engine.dll
javac -encoding UTF-8 -d build/examples examples/java/Collision.java
java --enable-native-access=ALL-UNNAMED -cp build/examples Collision build/rw_engine.dll
```

Rust 示例由 `tools/run_examples.py` 调用 `rustc --edition=2024` 编译，使用 [Rust ABI 声明](bindings/rust/rw_engine.rs)。Python 用标准库 `ctypes`，Java 用标准 FFM，不需要 JNI/JNA 或第三方运行时包。

## C 调用

```c
#include "rw_engine.h"

int update(void) {
    rw_motion motion = {.speed = 2.0f, .y_scale = 1.0f,
                        .throttle = 1.0f, .heading = 45.0f};
    int32_t status = rw_motion_step(&motion, 1.0f);
    if (status != RW_OK) return status;

    rw_body a = {.x = motion.x, .y = motion.y, .radius = 10.0f,
                 .mass = 3000.0f, .id = 1, .layer = 1,
                 .mobile = 1, .orderable = 1};
    rw_body b = {.x = 12.0f, .radius = 10.0f, .mass = 3000.0f,
                 .id = 2, .layer = 1, .mobile = 1, .orderable = 1};
    return rw_collision_pair(&a, &b, 1.0f, 42);
}
```

`rw_collision_pair` 将位移累积到 `push_x/push_y`，宿主在对应移动阶段将其传入 `rw_motion_step`。调用顺序、候选顺序和帧时间会影响结果；本示例不是完整的原版帧调度器。字段、错误语义和移植要求见 [接口契约](docs/api.md) 与 [兼容性说明](docs/compatibility.md)。

## 与本地原版对比

参考程序由使用者自行提供，只在本机运行。仓库不包含 APK、游戏 JAR、私有服务器源码、资源或其解包内容。

```sh
python tools/compare_reference.py --desktop "C:/path/Rusted Warfare" --hps-zip "C:/path/RW-HPS-Private-master.zip" --asm-jar "C:/path/asm-9.9.jar" --apk-jar "C:/path/apk-converted.jar" --samples 2000
```

`--apk-jar` 是可选的 dex2jar 转换结果；`--hps-zip` 仅读取指定归档内的游戏运行库。脚本使用 JDK 与 ASM 9.9 建立可控状态夹具，直接调用参考方法；不在测试中重写数学或碰撞公式。结果写入被忽略的 `.local/comparison/`，有任意位差异即以非零状态退出。

当前验证记录为 **256,749 条比较、0 差异**，含边界、固定种子随机输入和连续 120 步运动/转向。这里的“一致”只针对记录的输入和执行环境，不能替代全输入证明。APK 移动覆盖无订单、非倒车的部分场景；完整移动调度、Android ART、服务器完整启动及 Mixin 后行为尚未验证。详见 [验证记录](docs/validation.md)。
