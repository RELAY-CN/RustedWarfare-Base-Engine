//! 世界生命周期 ABI；调用前先装入生命值和死亡策略。
#![allow(dead_code)]
use super::rw_combat::{DamageFactors, DamageResult, HealthState};
use super::rw_world::{CollisionState, FormationState, MoveStatus, UnitPathState, UnitState};
use std::ffi::c_void;

pub const KEEP_WRECK: u32 = 1;
pub const CLEAR_COLLIDABLE: u32 = 2;
pub const BUILDING: u32 = 4;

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

#[link(name = "rw_engine")]
unsafe extern "C" {
    pub fn rw_lifecycle_state_size() -> u32;
    pub fn rw_object_state_size() -> u32;
    pub fn rw_attachment_state_size() -> u32;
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
