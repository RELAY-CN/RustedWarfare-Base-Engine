# RustedWarfare Base Engine

以 **C17** 编写的可嵌入 Rusted Warfare 数值内核，通过同一 C ABI 提供 Rust、Java、Python 调用示例。

![C ABI 调用与状态所有权：宿主数值状态和 rw_world 持久世界](docs/images/engine.svg)

项目最终的“引擎”是**完整的无界面游戏运行时**：没有用户交互前端，但保留碰撞、地图、寻路、命令执行、战斗、经济、AI、规则、网络同步和存档等逻辑。宿主通过 API 提交命令、读取状态。当前实现了数学、地形移动、转向、单位推开、持久世界、空间索引、寻路、普通移动命令与编队跟随、基础生命值和死亡清理。**还不能运行完整对局，也不能宣称整个引擎与原版完全一致。**

## 当前能力

- 保留原版查表三角函数、角差、距离、插值、Java 浮点到整数转换与线段相交语义。
- 空地运动：直接速度与惯性模式、漂移衰减、侧移、碰撞偏移消费。
- 转向：角速度/角加速度、转向锁、倒车切换。
- 碰撞：层过滤、排除单位、质量分配、编队权重、静态目标、接触记录、最多 10 个邻近候选。
- 世界：保持单位创建顺序、32×32 空间桶、候选刷新时间与两遍碰撞；支持增删、状态读取和整帧错误回滚。
- 地图：启用 `RW_WITH_TMX=ON` 时读取 TMX/TSX 静态地形，为八种移动类型生成代价层；默认构建可由宿主直接提供代价层。移动支持跨格阻挡、贴边滑动和从建筑格脱困。
- 宿主可以设置建筑足迹、按更新阶段刷新建筑和单位占位，并查询直线经过的第一个受阻格。
- 寻路：按移动类型生成静态连通区，同步求解逐格路径，支持目标半径、不可达目标替代、朝向、倒车和净空偏好。
- 命令与编队：批量替换或追加普通移动目标、近目标队尾合并、领队与槽位分配、路径跟随、取消领队后的重编队；错误时整批回滚。
- 基础生命值与护盾：世界持有生命值、护盾及受击来源；支持受击、修复、建造中增伤、倍率与吸收、受击计时。
- 基础死亡生命周期：致死受击、强制死亡、活列表与残骸列表、死亡时间、基础队伍计数、空间移除和编队清理；分配失败整体回滚。支持自定义类型抑制生命耗尽死亡，强制死亡仍有效。基础建筑死亡自动通知地图，未建成建筑直接移除。
- 挂载支持双向槽位、解绑碰撞恢复、保活子单位、逆序嵌套死亡清理、位置和旋转更新、强制或空目标继承。宿主创建的子单位可按槽逆序批量挂载，按槽继承建造进度并更新队伍登记。原版普通移除保留生命及空间桶引用。已接入延迟事件队列、能量增量和无载荷消息。类型自动创建、完整目标资格与具体类型模拟副作用仍待接入。
- 普通单位可按敌对队伍、攻击模式、目标类别、免疫与射程校验主目标并自动重选。世界按创建顺序在各单位位移前更新目标和两项计时，挂载子单位可继承父目标。死亡清除死者的主目标和实际炮塔目标。装入 `rw_turret_runtime` 后，世界按槽执行回正、目标分配、瞄准、后坐偏移和装填计时。
- `rw_world_set_weapons` 为炮塔配置普通地面直射武器。世界推进预热、发射、确定性散布和在途弹体，按原版顺序结算修复、护盾、生命、死亡和击杀通知。三种语言的 `Lifecycle` 示例都验证了卸除武器后先前发射的弹体仍能命中。
- `rw_world_set_ammo` 可按目标类别切换弹种，支持从车体中心发射、变速、爬升、俯冲和原目标死亡后的重选。`rw_world_projectile_flight_at` 读取在途弹体的飞行状态。
- `rw_world_set_weapon_area` 为武器槽配置范围伤害或修复，支持立即结算、延时引爆和扩展波。`rw_world_projectile_area_at` 读取固定爆心、剩余时间和有序命中 ID。
- 1.15 随包资源制造仪建成后被摧毁时会引发范围爆炸，支持连锁摧毁。`rw_world_projectile_ground_at` 可读取死亡弹的地面目标。
- `rw_world_set_team_economy` 装入队伍资金，`rw_world_set_income` 为矿机、资源制造仪和指挥中心配置周期收入。支持 AI 难度、对局倍率、双精度余额、直接调整和余额不足时拒绝支付。`rw_world_try_upgrade` 可购买或取消矿机、资源制造仪的二三级升级。原生类型按固定值增加生命，1.15 随包类型保留当前生命比例。完工帧按新等级结算收入。
- `rw_world_try_produce_builder` 让指挥中心生产建造者。队伍名额包含排队中的单位，取消队尾订单退还造价。出厂时读取当前集结点，建造者在同一帧开始驶离，按所在地形更新速度和转向。
- `rw_world_try_convert_extractor` 让 1.15 随包三级矿机超频、强化或退回普通形态。两种分支可同时排队，完成一种时取消并退还另一种的费用。强化形态会恢复生命与护盾。
- `rw_world_command_repair` 让建造者靠近、转向并修复已有建筑。矿机、资源制造仪和指挥中心未完工时先推进施工，可按进度分批支付，欠费时同队共用短缺状态。修复与移动共用订单队列。
- `rw_world_command_build` 让建造者在物件层资源点建矿机，或在可用的 3×3 区域建资源制造仪。1.15 默认动作表使用 `RW_INCOME_EXTRACTOR_115` 和 `RW_INCOME_FABRICATOR_115`。开工后队首自动转为施工命令。
- `rw_world_command_reclaim` 让建造者回收同队矿机、资源制造仪或指挥中心。拆除时按施工进度或剩余生命推进，完成后退还费用并释放占地。
- 运输与货舱可独立保存运输父和有序成员。自定义载具能按容量、占格、队伍、标签和移动类型等条件检查装载资格，通过后装入并通知父子双方。中立载具可在装入时采用乘员队伍、移出最后一名乘员时回中立，按货舱和挂载槽规则传播换队。另支持直接装入、移出、按序补槽和解绑。死亡或普通移除时按原版顺序清舱并重定位货物，支持动态清舱条件、跨帧坠落、液体沉没和落地后的残骸保留或移除。显式卸载支持寻位、受阻回舱、原位卸载、驶离订单和避碰排除计时；具体类型效果仍待实现。
- 数值接口无堆分配。世界管理单位和路径的生命周期；普通航点跟随使用预分配缓冲，触发寻路时按需分配。

建筑变更通知、局部净空和帧末延期刷新已接入世界。路径请求可在提交时刷新代价并同步求解，按原版锁步或回放时限交付。`rw_world_state_hash` 对当前已提交的世界状态计算版本化 64 位哈希，包括保留对象、目标阶段计时、炮塔状态、空间桶、地图、订单、事件和路径任务；动态回调的逻辑和外部状态仍需宿主另行校验。

`tools/replay_world.py` 将 ABI、动态库 SHA-256、命令/快照/来源摘要、状态字数量及每条命令和内部帧的世界哈希记录为 v3 JSON。重放会拒绝库或记录摘要不一致，再定位首批状态差异。摘要用于检测意外改动，不认证来源。**世界哈希版本为 19**，包含弹体的地面目标、爆心、进度和有序命中列表。旧 v1/v2 记录及使用哈希版本 1 到 18 的 v3 记录需用原命令流重新录制。

默认录制 `compare_world.py` 的移动、碰撞、地图、寻路和编队命令。录制 `compare_lifecycle.py` 生成的 `input.txt` 时加 `--lifecycle`，覆盖挂载、建造进度、受击、事件、装载资格与占格、装入移出、清舱和死亡等操作。两种命令各自录制，重放自动识别。完整存档和联网锁步仍待接入。

```sh
python tools/replay_world.py record --library build/rw_engine.dll --input .local/world-commands.txt --output .local/world-replay.json
python tools/replay_world.py replay --library build/rw_engine.dll --input .local/world-replay.json
python tools/replay_world.py record --lifecycle --library build/rw_engine.dll --input .local/attachment-build-final/input.txt --output .local/lifecycle-replay.json
python tools/replay_world.py replay --library build/rw_engine.dll --input .local/lifecycle-replay.json
```

自动开局与完整单位生命周期、攻击/巡逻/建造等命令、武器、经济、AI、网络同步和完整存档仍待实现，见 [架构与后续边界](docs/architecture.md)。

## 构建与运行

需要支持严格浮点的 C17 编译器。Python 脚本支持 Clang/GCC 风格驱动；MSVC 请使用 CMake。构建不会自动下载依赖。

```sh
python tools/build.py --test
python tools/run_examples.py
```

第二条命令需要 Python 3.9+、JDK 22+ 和 Rust 1.85+，会实际编译 Java、Rust 示例，并运行三种语言。工具缺失或任何结果不符都会失败，不会跳过。可用 `--rustc`、`--rust-linker`、`--java`、`--javac` 指定路径。

工具优先使用显式参数及系统 PATH。Windows 上未找到 C 编译器或 Rust 时，脚本从共享目录 `C:\LIbs` 查找便携 Zig 和 Rust，也可通过 `RW_TOOLS_DIR` 指定共享位置。第三方工具和依赖集中存放在此目录，安装包和一次性解包副本用完即删；不会自动下载到仓库或 `.codex-tasks`。私有参考和验证原始输出仍只保存在 `.local`。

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

读取原版地图文件时，安装 Expat 和 zlib 的 C 开发包，配置 CMake 时加 `-DRW_WITH_TMX=ON`。宿主调用 `rw_world_from_tmx` 传入 TMX 字节及读取外部 TSX 的资源回调。依赖安装在自定义位置时，可通过 `CMAKE_PREFIX_PATH` 指定。仅使用预计算地图代价和模拟接口时可采用默认构建。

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

同一脚本也运行三个 `world` 示例，创建 C 世界、加入两个移动单位和一座二级矿机、读写炮塔状态后推进 120 步，核对收入与支付，并读取位置、推开量、候选数、计时状态和世界哈希。三种语言均输出 `hash 19 c2592370224dcde3`。随后在独立世界中验证指挥中心的队列、名额、出厂集结命令，以及建造者修复建筑、在资源点开工、矿机升至三级、超频和回收。参见 [Python](examples/python/world.py)、[Java](examples/java/World.java)、[Rust](examples/rust/world.rs) 和 [世界接口](docs/world.md)。

三个世界示例都支持 `--route`。碰撞模拟后，在同一世界添加一个阻挡格，给第一个单位提交锁步路径，并读取单位接收到的四个绕行航点。随后开启 C 航点驾驶，再推进 120 帧，输出实际坐标和剩余航点数。最后通过 `rw_world_queue_move` 连续提交两个目的地，由世界自动寻路并切换命令，输出实际坐标和剩余订单数。单独运行 Python 示例可用 `python examples/python/world.py build/rw_engine.dll --route`。

脚本还运行三个 `formation` 示例：用 `rw_world_command_move` 给三个单位下达同一目标，在第 60 帧撤销领队命令，再检查剩余单位重编队后的第 150 帧状态。参见 [Python](examples/python/formation.py)、[Java](examples/java/Formation.java) 和 [Rust](examples/rust/formation.rs)。

三个 `health` 示例分别通过独立状态与世界持有的状态连续执行受击、修复和致死请求，比较同一 C 库返回的生命值、护盾、来源、计时与剩余伤害位模式。参见 [Python](examples/python/health.py)、[Java](examples/java/Health.java)、[Rust](examples/rust/health.rs) 和 [生命值接口](docs/combat.md)。基础 health 接口只报告死亡请求。

三个 `lifecycle` 示例通过 `rw_world_damage` 执行致死受击，读取残骸、死亡时间、队伍注销状态及炮塔目标清理结果，再移除残骸。示例还检查建成单位世界帧中的索敌与攻击计时、建筑地图更新、挂载空间变换、目标配置、等距索敌、炮塔追踪和射程变化、标签与移动类型筛选、装入占格、重复装入拒绝、空舱回中立和再次装入换队、补槽保序、清舱后的运输引用和类型死亡抑制、父子强制死亡、普通移除保留生命。参见 [Python](examples/python/lifecycle.py)、[Java](examples/java/Lifecycle.java)、[Rust](examples/rust/lifecycle.rs)。脚本共执行 15 个示例。接口约束见[生命周期接口](docs/combat.md)，对应原版差分及真实 HPS 采样见[验证记录](docs/validation.md)。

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

上面的 `--samples 2000` 示例来自首版验证，首版记录为 256,749 条比较。后续扩大验证使用 `--samples 3000 --steps 600`，覆盖 Clang 与 MSVC、三组随机种子、原始浮点位边界，**每组 911,493 条比较、0 差异**；另有 Java 纯解释模式检查。各组种子、编译器与复现命令见[验证记录](docs/validation.md#扩大验证与真实修复)。多单位场景组合候选收集、两两推开与移动，最多 16 个单位。扩大验证发现并修复了 MSVC 将 `abs(-0)` 改成 `+0` 的问题。

这里的“一致”只针对记录的输入和执行环境，不能替代全输入证明。APK 移动覆盖无订单、非倒车的部分场景；完整移动调度、Android ART、C 与服务器整局状态及 Mixin 后数值行为的差分尚未验证。另已实际运行 HPS 的启动、单位数据和本机 1v1／5v5 测试，7 项测试通过；这是参考端的运行基线，不是 C 的完整对局验证，日志中的告警也保留在 [验证记录](docs/validation.md)。可用 `--math-seed`、`--unit-seed`、`--steps` 和 `--java-mode interpreted` 复现不同数值配置。

世界调度使用独立验证器，直接执行原版空间索引和全局调度方法：

```sh
python tools/compare_world.py --desktop "C:/path/Rusted Warfare" --hps-zip "C:/path/RW-HPS-Private-master.zip" --asm-jar "C:/path/asm.jar" --apk-jar "C:/path/apk-converted.jar" --scenes 36 --steps 600
```

Clang 构建下，桌面和 HPS 随包运行库各 21,758 个世界快照、APK 21,636 个快照逐位一致。APK 世界测试覆盖空间索引和碰撞调度，桌面和 HPS 随包运行库另覆盖空地运动、挂载单位和三语言示例场景。整局命令流的验证仍待完成。

普通移动批量命令用 `--commands --steps 1200` 对照，Clang 和 MSVC 在桌面、HPS 随包运行库、APK 字节码上各比较 12,026 个快照，零差异。实际 HPS 宿主另采样六单位命令流 960 帧，两种 C 构建的 316,466 个状态字均一致。此项覆盖移动与编队，完整对局验收范围见 [验证记录](docs/validation.md)。
