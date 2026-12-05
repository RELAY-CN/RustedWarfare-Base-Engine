# ABI v1 与宿主调用契约

本页描述 `include/rw_engine.h` 数值接口。C17 实现只使用 `float`、`uint32_t`、`int32_t` 构成公开状态，不使用跨语言 `bool`、C++ 类型或内存释放回调。数值状态由调用者分配，函数返回后不保留指针。新增的 `include/rw_world.h` 使用由 C 管理的 opaque 世界对象，见 [世界接口](world.md)。

## 布局

所有公开结构按本机 C ABI 排列，字段为 4 字节、对齐 4 字节。绑定必须使用 C 布局，不可自定义 packing。浮点必须是 IEEE-754 binary32；以下尺寸由 C 编译期断言及绑定启动检查约束。

| 结构 | 内容 | 字节数 |
| --- | --- | ---: |
| `rw_motion` | 17 个 float + 4 个 uint32 | 84 |
| `rw_body` | 8 个 float + 12 个 int32/uint32 | 80 |
| `rw_neighbors` | count + 10 个 ID + 10 个 score | 84 |
| `rw_vec2` | x、y | 8 |

`rw_abi_version()` 返回 1。`rw_motion_size()` / `rw_body_size()` 可用于宿主运行时核对。结构内存不是持久化或网络格式；若跨大小端或跨进程传输，必须按字段定义字节序。

生命周期扩展保持原有单位与对象布局，通过独立的 `rw_attachment_state`（28 字节）和 `rw_attachment_slot`（8 字节）暴露挂载关系；字段、容量查询和所有权见 [生命周期接口](combat.md#挂载关系与级联清理)。

## Motion 字段

| 字段 | 含义 |
| --- | --- |
| `x, y` | 位置 |
| `vx, vy` | 惯性速度或附加漂移速度 |
| `push_x, push_y` | 累积碰撞偏移；移动时各限幅到 [-9, 9] 后消费 |
| `heading` | 当前方向，单位为度 |
| `target_heading` | 侧移方向；转向调用会更新 |
| `angular_velocity` | 当前角速度 |
| `throttle` | 已由宿主算好的速度比例，可为负 |
| `speed` | 基础速度，非负 |
| `acceleration, deceleration` | 惯性模式的加速/减速参数，非负 |
| `y_scale` | Y 轴移动缩放，通常为 1 |
| `turn_speed` | 转向速度上限，非负 |
| `turn_acceleration` | 转向加速度；非正值采用恒速转向，原版基础类型默认值为 -1 |
| `turn_lock` | 大于 0 时阻止转向，移动阶段递减 |
| `reversing` | 当前倒车标记 |
| `inertia, strafe` | 惯性/侧移模式开关 |
| `moved` | 本次移动入口是否执行了位移分支，不等同于坐标一定改变 |

四个 uint32 标记只允许 0 或 1。所有 float 输入须有限且在 [-1,000,000, 1,000,000] 内。计算后的结构也须在此域内，否则返回 `RW_INVALID`，保留原结构。

`rw_motion_step(state, delta)` 接受原版更新步长 `delta`，**不自动把秒换算为帧**。`delta` 限于 [0, 1,000,000]。它不会查询地图、寻路、生成目标或根据 `reversing` 自动改变 `throttle`；这些由宿主提供。即使 `delta == 0`，已累积的碰撞偏移也会被消费，这是参考行为。

`rw_motion_turn(state, target, delta, allow_reverse, reverse_if_large, remaining_angle, reverse_changed)` 计算转向；两个选项只接受 0/1。`remaining_angle` 返回本次转向前、按倒车策略处理后的角差，并非旋转完成后重算的残差。倒车状态变化时 `reverse_changed` 为 1，宿主可据此处理炮塔等附属状态。

三个可写对象必须有效、对齐且互不重叠；重叠会返回 `RW_INVALID`。失败时 state 和两个输出值都保持不变。

## Body 与碰撞

| 字段 | 含义 |
| --- | --- |
| `x, y, push_x, push_y` | 计算碰撞使用位置加累积偏移 |
| `radius, mass` | 碰撞半径及质量；mass 必须大于 0 |
| `formation_age` | 编队权重状态，大于 200 时权重从 1.7 变为 5 |
| `moving_time` | 参考移动状态计时值；权重逻辑区分零/非零 |
| `id` | 宿主分配的非零唯一 ID |
| `layer` | 仅同层碰撞，-1 表示不参与 |
| `team` | 相等表示同队，用于质量权重 |
| `excluded_id` | 排除的另一单位 ID，0 表示无 |
| `leader_id, leader_priority` | 领队关联和优先标记 |
| `mobile` | 是否属于参考的可移动单位类别，不代表当前速度非零 |
| `orderable` | 是否属于参考的可接受指令单位类别 |
| `push_divisor` | 非负整数，0 表示本次推开不使用步长缩放 |
| `handles_collision` | 宿主自定义处理已接管碰撞；为 1 时不执行默认推开 |
| `last_contact, last_contact_tick` | 最近接触对象 ID 与传入的逻辑 tick |

float 的有效域同 Motion；负半径被保留以兼容原版的比较顺序，不作几何意义上的纠正。布尔标记限于 0/1，`mobile == 1` 必须同时 `orderable == 1`。`a` 必须为 orderable，`b` 可以为静态对象或非 orderable 对象。

`rw_collision_pair(a, b, delta, tick)` 返回 1 表示进入推开分支并更新接触记录，0 表示未进入。返回 1 不保证偏移非零，例如带除数且 `delta == 0`。同一指针或同 ID 视作同一对象而跳过；不同对象 ID 必须唯一。两个不同的可写对象不得部分重叠。

推开不会直接改变位置，而是累积偏移。调用顺序改变会影响后续距离与结果，不能无条件并行处理同一组单位。`handles_collision` 只是宿主提供的处理结果，C 内核不执行自定义碰撞回调及其副作用。

## 邻近候选

`rw_collision_collect(list, a, b, other)` 将候选 b 加入 a 的列表；`other` 是 b 的候选列表，可为 NULL。若 b 为 orderable 且其列表已含 a，则跳过，保留原版防重复策略。

- 列表必须从全零初始化，`count <= 10`。
- 所有 score 均须初始化、有限且非负；有效区间的 ID 必须非零。
- `list` 不得与任何输入内存重叠；共享同一个列表应在宿主层拆开。
- 原版插入时仅移动 ID，不平移已有 score。这里保留此行为，不能自行“修正”为标准排序。
- 超过容量且没有合适插入位置时返回 0；插入返回 1。
- 不执行空间索引查询；候选枚举次序、列表清空时机由宿主负责。

## 返回值与线程

| 返回值 | 含义 |
| --- | --- |
| `RW_OK` (0) | 移动/转向成功 |
| 0 / 1 | 碰撞/收集的成功分支结果 |
| `RW_INVALID` (-1) | 参数、状态或结果超出有效域 |
| `RW_FLOAT_ENV` (-2) | 舍入模式、FTZ 或 DAZ 不符合要求 |

状态型接口失败时不产生部分修改。空指针会被拒绝，但 C 库无法验证任意非空地址的存活性；指针有效性由宿主保证。

数值表为只读。互不共享状态的调用可以并行；同一状态的并发写入必须由宿主同步。线程必须采用 round-to-nearest、渐进下溢，库会检查但不修改宿主的浮点环境。标量接口不返回状态，调用方应先用 `rw_check_float_environment()` 检查当前线程。
## 航点驾驶

`rw_motion_drive` 执行一帧的朝向、倒车和油门调整，返回航点到达标志。调用时使用本帧已更新的转向锁时间。传入 `rw_drive_input` 指定世界坐标、剩余航点数、倒车速度比例、纵向角度修正及编队状态。清除 `RW_DRIVE_TARGET` 会按原版空目标规则减速，惯性倒车可产生负零油门。该函数只修改运动控制字段，位置积分、航点出队和订单完成由后续阶段处理。
