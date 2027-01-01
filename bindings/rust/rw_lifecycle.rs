//! 世界生命周期 ABI；调用前先装入生命值和死亡策略。
#![allow(dead_code)]
use super::rw_combat::{DamageFactors, DamageResult, HealthState};
use super::rw_world::{CollisionState, FormationState, MoveStatus, UnitPathState, UnitState};
use std::ffi::c_void;

pub const KEEP_WRECK: u32 = 1;
pub const CLEAR_COLLIDABLE: u32 = 2;
pub const BUILDING: u32 = 4;
pub const CLEAR_CARGO: u32 = 8;
pub const KILL_CARGO: u32 = 16;
pub const DEFER_CARGO: u32 = 32;
pub const IGNORE_HEALTH: u32 = 64;
pub const DESTROYED: u32 = 1;
pub const ATTACHMENT_REMOVED: u32 = 2;
pub const NEW_MESSAGE: u32 = 3;
pub const TRANSPORT_UNLOADED_OR_REMOVED: u32 = 4;
pub const LEFT_TRANSPORT: u32 = 5;
pub const TRANSPORTING_NEW_UNIT: u32 = 6;
pub const ENTERED_TRANSPORT: u32 = 7;
pub const TEAM_CHANGED: u32 = 8;
pub const KILLED_UNIT: u32 = 9;
pub const TRANSPORT_COUNT_UNITS: u32 = 1;
pub const TRANSPORT_UNLOADING: u32 = 2;
pub const TRANSPORT_ALLOW_NEUTRAL: u32 = 4;
pub const TRANSPORT_BLOCK_AIR_WATER: u32 = 8;
pub const TRANSPORT_BLOCK_CARRIERS: u32 = 16;
pub const TRANSPORT_CANNOT_BE_LOADED: u32 = 32;
pub const TRANSPORT_ADOPT_TEAM: u32 = 64;
pub const TRANSPORT_NEUTRAL_WHEN_EMPTY: u32 = 128;
pub const TRANSPORT_KEEP_CARGO_TEAM: u32 = 256;
pub const ADD_ENERGY: u32 = 1;
pub const MESSAGE_NONE: u32 = 0;
pub const MESSAGE_SELF: u32 = 1;
pub const MESSAGE_EVENT_SOURCE: u32 = 2;

/// 自动清舱前按父对象求值；回调返回 0/1 或负的世界错误码。
pub type CargoCondition = unsafe extern "C" fn(context: *mut c_void, parent: *const ObjectState) -> i32;

#[repr(C)]
#[derive(Default)]
pub struct LifecycleState {
    pub death_ms: i64,
    pub listed: u32, pub present: u32, pub removed: u32, pub team_registered: u32,
}

#[repr(C)]
#[derive(Default)]
pub struct ObjectState {
    pub unit: UnitState, pub collision: CollisionState, pub health: HealthState,
    pub lifecycle: LifecycleState, pub formation: FormationState,
    pub movement: MoveStatus, pub path: UnitPathState,
}

#[repr(C)]
#[derive(Default)]
pub struct TeamUnitCounts { pub total: i32, pub completed: i32, pub incomplete: i32 }

#[repr(C)]
#[derive(Default)]
pub struct AttachmentState {
    pub parent_id: u32, pub slot: i32, pub attached_ms: i32,
    pub slot_count: u32, pub stored_slot_count: u32,
    pub parent_heading: f32, pub collidable_on_detach: u32,
}

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct AttachmentSlot { pub unit_id: u32, pub keep_alive_when_parent_dies: u32 }

/// 挂载槽的空间偏移、混合时限与朝向策略。
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct AttachmentTransform {
    pub x: f32, pub y: f32, pub height: f32, pub blend_duration_ms: f32,
    pub idle_dir: f32, pub idle_dir_reversing: f32,
    pub rotate_with_parent: u32, pub lock_rotation: u32,
}

pub const ONLY_PARENT_TARGET: u32 = 1;
pub const INHERIT_TARGET_IF_EMPTY: u32 = 2;

/// 死亡坠落快照；高度独立存储，跨帧标志由 C 世界推进。
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct DeathFallState {
    pub velocity: f32, pub acceleration: f32, pub movement_lock: f32,
    pub keep_wreck: u32, pub landed: u32, pub finished: u32,
}

/// 已解析的运输规则，标签缓冲区依次存放自身和接收标签。
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct TransportRules {
    pub capacity: i32, pub slots_needed: i32, pub flags: u32, pub movement_mask: u32,
    pub tag_count: u32, pub accepted_tag_count: u32,
}

/// 显式卸载规则。零距离不驶离，未调用 setter 时世界默认角度 180、距离 70。
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct UnloadRules {
    pub offset_x: f32, pub offset_y: f32, pub angle: f32, pub height_offset: f32,
    pub keep_height: u32, pub move_distance: f32, pub keep_orders: u32,
}

/// 待避碰的载具和剩余时间。当前排除对象见 UnitState.excluded_id。
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct UnloadState { pub carrier_id: u32, pub remaining: f32 }

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct EventListener {
    pub event: u32, pub action_flags: u32, pub recursion_limit: u32,
    pub message_target: u32, pub energy_add: f32,
}

#[repr(C)]
#[derive(Default)]
pub struct EventState { pub type_id: u32, pub energy: f32, pub listener_count: u32 }

#[repr(C)]
#[derive(Default)]
pub struct QueuedEvent {
    pub receiver_id: u32, pub source_id: u32, pub type_id: u32,
    pub listener_index: u32, pub listener: EventListener,
}

#[link(name = "rw_engine")]
unsafe extern "C" {
    pub fn rw_event_state_size() -> u32;
    pub fn rw_event_listener_size() -> u32;
    pub fn rw_queued_event_size() -> u32;
    /// 复制类型监听器；排队事件持有旧定义，类型身份改变后跳过旧动作。
    pub fn rw_world_set_events(world: *mut c_void, id: u32, state: *const EventState,
                               listeners: *const EventListener) -> i32;
    pub fn rw_world_get_events(world: *const c_void, id: u32, state: *mut EventState,
                               listeners: *mut EventListener, capacity: u32) -> i32;
    pub fn rw_world_event_count(world: *const c_void) -> u32;
    pub fn rw_world_event_at(world: *const c_void, ordinal: u32, event: *mut QueuedEvent) -> i32;
    pub fn rw_world_emit_event(world: *mut c_void, id: u32, event: u32, source_id: u32) -> i32;
    pub fn rw_world_process_events(world: *mut c_void) -> i32;
    pub fn rw_lifecycle_state_size() -> u32;
    pub fn rw_object_state_size() -> u32;
    pub fn rw_attachment_state_size() -> u32;
    pub fn rw_attachment_transform_size() -> u32;
    pub fn rw_death_fall_state_size() -> u32;
    /// 装入快照后由 world_step 更新死亡且仍存在的对象；失败不改状态。
    pub fn rw_world_set_death_fall(world: *mut c_void, id: u32, state: *const DeathFallState) -> i32;
    pub fn rw_world_get_death_fall(world: *const c_void, id: u32, state: *mut DeathFallState) -> i32;
    pub fn rw_world_set_attachment_transforms(world: *mut c_void, id: u32,
        transforms: *const AttachmentTransform, count: u32) -> i32;
    pub fn rw_world_set_attachment_targets(world: *mut c_void, id: u32,
        flags: *const u32, count: u32) -> i32;
    pub fn rw_world_update_attachments(world: *mut c_void, id: u32) -> i32;
    pub fn rw_world_set_height(world: *mut c_void, id: u32, height: f32) -> i32;
    pub fn rw_world_get_height(world: *const c_void, id: u32, height: *mut f32) -> i32;
    pub fn rw_world_set_transport_parent(world: *mut c_void, id: u32, parent_id: u32) -> i32;
    pub fn rw_world_get_transport_parent(world: *const c_void, id: u32, parent_id: *mut u32) -> i32;
    /// 复制有序货舱快照；不改变运输引用，不执行装卸动作。
    pub fn rw_world_set_cargo(world: *mut c_void, id: u32, ids: *const u32, count: u32) -> i32;
    pub fn rw_world_get_cargo(world: *const c_void, id: u32, count: *mut u32, ids: *mut u32, capacity: u32) -> i32;
    pub fn rw_transport_rules_size() -> u32;
    pub fn rw_world_set_transport_rules(world: *mut c_void, id: u32, rules: *const TransportRules,
        tags: *const u32) -> i32;
    pub fn rw_world_cargo_slots_used(world: *const c_void, id: u32, used: *mut i32) -> i32;
    /// 查询与尝试均以输出 0 表示资格不符，错误时保留输出。
    pub fn rw_world_can_load_cargo(world: *const c_void, parent_id: u32, child_id: u32,
        allow_other_team: u32, allowed: *mut u32) -> i32;
    pub fn rw_world_try_load_cargo(world: *mut c_void, parent_id: u32, child_id: u32,
        allow_other_team: u32, loaded: *mut u32) -> i32;
    /// 跳过容量和资格判断，装入后按规则换队并通知双方。
    pub fn rw_world_load_cargo_unchecked(world: *mut c_void, parent_id: u32, child_id: u32) -> i32;
    /// 运输父匹配时移出并通知双方，保持原位置和订单。
    pub fn rw_world_remove_cargo(world: *mut c_void, parent_id: u32, child_id: u32) -> i32;
    pub fn rw_unload_rules_size() -> u32;
    pub fn rw_unload_state_size() -> u32;
    pub fn rw_world_set_unload_rules(world: *mut c_void, id: u32, rules: *const UnloadRules) -> i32;
    pub fn rw_world_get_unload_state(world: *const c_void, id: u32, state: *mut UnloadState) -> i32;
    /// 受阻时将指定对象追加至舱尾并输出 0，错误回滚且不写输出。
    pub fn rw_world_unload_cargo(world: *mut c_void, parent_id: u32, child_id: u32,
        force: u32, negative_side: u32, unloaded: *mut u32) -> i32;
    pub fn rw_world_unload_last_cargo(world: *mut c_void, parent_id: u32, force: u32, unloaded: *mut u32) -> i32;
    /// 按舱序清运输引用及重定位；kill_contents 为 1 时只置生命 -1，失败整体回滚。
    pub fn rw_world_clear_cargo(world: *mut c_void, id: u32, kill_contents: u32) -> i32;
    /// 设置自动清舱动态 KILL 条件；传 None 和空 context 恢复静态策略。
    pub fn rw_world_set_cargo_condition(world: *mut c_void, id: u32,
        condition: Option<CargoCondition>, context: *mut c_void) -> i32;
    pub fn rw_world_set_attachment_cargo(world: *mut c_void, id: u32, enabled: *const u32, count: u32) -> i32;
    /// 首次挂载前设置每槽是否继承父建造进度，默认全开。
    pub fn rw_world_set_attachment_build(world: *mut c_void, id: u32, enabled: *const u32, count: u32) -> i32;
    /// 首次挂载前设置各槽是否保留子单位队伍，每槽一个 0 或 1，默认全关。
    pub fn rw_world_set_attachment_keep_team(world: *mut c_void, id: u32, enabled: *const u32, count: u32) -> i32;
    pub fn rw_world_set_attachment_unload_position(world: *mut c_void, id: u32, enabled: *const u32, count: u32) -> i32;
    /// 按槽传入新建子单位 ID，0 跳过，整批挂载后只更新一次父组件。
    pub fn rw_world_attach_created(world: *mut c_void, parent_id: u32, child_ids: *const u32, count: u32) -> i32;
    /// 调整活单位主进度，跨越完工阈值时重新登记，保留已结算进度。
    pub fn rw_world_set_build_progress(world: *mut c_void, id: u32, progress: f32) -> i32;
    /// 装入独立的已结算建造进度。
    pub fn rw_world_set_paid_build_progress(world: *mut c_void, id: u32, progress: f32) -> i32;
    /// 读取已结算建造进度，失败不写输出。
    pub fn rw_world_get_paid_build_progress(world: *const c_void, id: u32, progress: *mut f32) -> i32;
    pub fn rw_world_configure_attachments(world: *mut c_void, id: u32, keep_alive: *const u32,
                                          count: u32, collidable: u32) -> i32;
    pub fn rw_world_attach(world: *mut c_void, parent_id: u32, child_id: u32, slot: u32) -> i32;
    pub fn rw_world_detach(world: *mut c_void, child_id: u32) -> i32;
    pub fn rw_world_get_attachments(world: *const c_void, id: u32, state: *mut AttachmentState,
                                     slots: *mut AttachmentSlot, capacity: u32) -> i32;
    pub fn rw_world_enable_lifecycle(world: *mut c_void, id: u32, policy: u32, registered: u32) -> i32;
    pub fn rw_world_get_object(world: *const c_void, id: u32, state: *mut ObjectState) -> i32;
    pub fn rw_world_object_count(world: *const c_void) -> u32;
    pub fn rw_world_object_id_at(world: *const c_void, ordinal: u32, id: *mut u32) -> i32;
    pub fn rw_world_team_unit_counts(world: *const c_void, team: i32, counts: *mut TeamUnitCounts) -> i32;
    pub fn rw_world_kill(world: *mut c_void, id: u32) -> i32;
    pub fn rw_world_check_death(world: *mut c_void, id: u32) -> i32;
    pub fn rw_world_damage(world: *mut c_void, id: u32, amount: f32, factors: *const DamageFactors,
                           attacker_id: u32, result: *mut DamageResult) -> i32;
    pub fn rw_world_remove_wreck(world: *mut c_void, id: u32) -> i32;
    pub fn rw_world_remove_object(world: *mut c_void, id: u32) -> i32;
}
