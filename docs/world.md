# 世界状态与碰撞调度

`include/rw_world.h` 在原有 ABI v1 上增加 opaque `rw_world`。世界负责单位状态、稳定 ID 查找、创建顺序、空间桶和候选刷新计时。位置及推开偏移只保存在 `rw_unit_state.motion`，不会维护另一份可独立改变的位置。

## 生命周期与接口

`rw_world_create` 复制配置，成功后写出指针；`rw_world_destroy` 释放全部世界内存，也接受 NULL。同一世界的访问由宿主串行化，不同世界互不共享模拟状态。

`capacity` 是同时列入世界的单位数上限，范围 1..1,048,576。地图宽高、tile 宽高须为正，每个轴的像素总长在 32..1,000,000 内。原版空间桶尺寸来自像素总长整数除以 32，不能替换为浮点除法。

- `add` 复制单位到创建顺序末尾，不立即更新空间索引。ID 必须非零，且不得与仍保留的对象重名。宿主应始终分配新 ID。
- `set` 替换可见状态，保留已有候选及空间桶，下一次碰撞阶段更新索引。不能改变 MOBILE/ORDERABLE 类别。
- `get` 同时复制单位和碰撞状态；两个输出须有效且不重叠。
- `remove` 从世界与空间桶移除并标记 DEAD。其他单位的候选和接触引用仍可指向该对象，按原版行为保留内部状态。
- `count` / `id_at` 按当前世界顺序枚举；删除不重排其他单位。
- `clock` 返回毫秒计时与 tick，两个输出不得重叠。

世界在创建、单位扩容、装入地图代价层时分配内存。添加空间耗尽时，从当前世界单位出发追踪排除、领队、接触及候选引用，回收无引用对象；仍可达的旧对象继续保留。每帧使用预分配双缓冲，任何参数、浮点环境或结果错误均不提交部分帧，也不改变时钟。

新增返回值：`RW_CAPACITY=-3`（同时存在的单位已满）、`RW_NOT_FOUND=-4`、`RW_ALLOCATION=-5`。其余沿用 `RW_OK`、`RW_INVALID`、`RW_FLOAT_ENV`。访问已销毁指针不在 C 可验证范围内。

## 状态布局

| 结构 | 字节数 | 内容 |
| --- | ---: | --- |
| `rw_world_config` | 28 | 容量、地图格数、tile 像素尺寸、毫秒、tick |
| `rw_unit_state` | 152 | motion、半径质量、编队权重、身份和引用、能力、碰撞计时 |
| `rw_collision_state` | 100 | 完整邻近数组、层、桶 X/Y、桶队伍 |

所有字段对齐 4 字节；状态布局仍非存档格式。`rw_unit_state_size` 和 `rw_collision_state_size` 用于 FFI 启动检查。数值输入域同原有 motion/body；布尔值须为 0/1，flags 仅允许头文件声明的位。

MOBILE 表示原版单位类别，CAN_MOVE 表示当前能否移动，ACTIVE 表示建造进度已达到活动条件；运输中的单位即使 ACTIVE 也不会执行运动。COLLIDABLE 控制碰撞层。AIRBORNE、SUBMERGED、TRANSPORTED 影响层选择；DEAD 使单位离开空间桶。ATTACHED 允许速度/推开状态更新，但不提交位置。

## 帧语义

`rw_world_step(delta)` 按原版 binary32 表达式推进毫秒、按 Java int 语义推进 tick，依次执行空地运动、空间桶更新、层刷新、候选查询和碰撞推开。delta 是原版更新步长，不是秒。

`rw_world_collide(delta,time_ms,tick)` 使用宿主指定时钟，执行空间更新及两遍调度，不执行运动。宿主分阶段集成时可用此入口。候选查询只将 count 归零，保留旧数组槽位；第二遍可继续使用本帧未刷新的旧列表。桶内顺序、世界顺序、换队重新入桶和刷新间隔均影响结果。

世界支持按移动类型提供地形。通过 `include/rw_terrain.h` 的 `rw_world_set_cost_layer` 安装地图，格数须等于世界宽乘高；数组按列主序排列，每格依次为地形、建筑、动态单位代价和净空四个有符号字节。世界复制并持有数组。未装入任何层时维持原有的空地步进。装入地图后，单位在默认陆地或显式指定的类型上移动；缺少所需代价层时步进返回 `RW_NOT_FOUND`，回滚整帧。空中类型只检查地图边界。

`rw_world_set_terrain_state` 和 `rw_world_get_terrain_state` 读写单位移动类型、忽略阻挡倒计时、已受阻时间和连续畅通计数。世界在计算候选位置后依原版顺序处理跨格、贴边、斜角与从建筑格脱困，再更新空间索引。当前代价层由宿主提供。完整订单、编队取消命令、路径跟随、单位碰撞脚本和战斗仍待接入。

## 动态占位与直线查询

`rw_world_set_footprint` 设置建筑锚点及两个以格为单位的闭区间矩形。放置建筑的移动类型使用 placement，其他类型使用 movement。普通单位默认从世界状态取位置、半径和碰撞标志。特殊的排除类别可指定 `RW_FOOTPRINT_EXCLUDED`。

`rw_world_rebuild_buildings` 刷新建筑和净空并保留单位缓存。`rw_world_rebuild_occupancy` 按当前单位状态重建三者。`rw_world_prepare_path` 分移动类型记录单位刷新 tick。普通请求在上次记录加 50 严格小于当前 tick 时刷新，记录当前 tick 减 40。紧急请求的间隔为 30，记录当前 tick。

`rw_world_trace_tiles` 接受起止格、累计代价预算、最低净空和开头跳过代价的格数。预算为零时仅检查阻挡和净空。返回 1 时写入首个受阻格，返回 0 时整段畅通，负数表示调用错误。此查询包含起止两格。

## 验证边界

`rw_world_set_map_tiles` 从列主序图块的地面、物件和覆盖层生成八种移动类型的初始地形及净空，原子替换世界地图。默认没有建筑和单位占位。启用 CMake 选项 `RW_WITH_TMX` 后，`include/rw_tmx.h` 提供读取静态地图的入口，支持正交 TMX、内嵌及外部 TSX、Base64 层和 gzip/zlib 压缩。读取范围包括 Ground、Items/Objects 和 PathingOverride。宿主可以通过 `rw_world_get_cost_layer` 导出任一类型的底层代价数组。

`tests/oracle/ReferenceWorld.java` 装载可控单位，调用真实原版空间索引和静态全局调度；不会在 oracle 重写桶查询、候选刷新或推开公式。桌面/HPS 的运动覆盖无订单空地场景，APK 世界对照只调用空间与碰撞阶段。输出包含全部公开单位状态、候选旧槽位、层、空间桶、时钟及单位顺序。

HPS 归档里的运行库与桌面 JAR 哈希相同，二者通过不代表两个独立算法实现，也不代表已验证运行时 Mixin。测试在 JVM 执行转换后的 APK 字节码，尚未验证 Android ART。完整对局与全部模拟状态仍须后续逐 tick 验证。
