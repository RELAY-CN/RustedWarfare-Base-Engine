//! 基础受击/修复 ABI；状态由调用方持有，死亡请求由世界生命周期处理。
#![allow(dead_code)]
use std::ffi::{c_int, c_void};

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct HealthState {
    pub health: f32, pub max_health: f32, pub shield: f32, pub max_shield: f32,
    pub shield_hit: f32, pub shield_disabled: f32, pub health_delta: f32, pub build_progress: f32,
    pub last_damage_ms: i32, pub last_attacker_id: u32, pub dead: u32,
}

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct DamageFactors {
    pub shield: f32, pub shield_absorption: f32, pub health: f32,
}

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct DamageResult {
    pub remaining: f32, pub death_requested: u32,
}

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct TargetState {
    pub attack_target_id: u32, pub turret_count: u32, pub stored_turret_count: u32,
}

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct TargetProfile {
    pub attack_classes: u32, pub target_classes: u32, pub hostile_teams: u32, pub flags: u32,
    pub attack_range: f32, pub attack_mode: u32,
}

pub const TARGET_ATTACK_ENABLED: u32 = 1;
pub const TARGET_SEARCH_ENABLED: u32 = 2;
pub const TARGET_RANGE_LIMITED: u32 = 4;
pub const TARGET_UNTARGETABLE: u32 = 8;
pub const TARGET_TEAM_MASK: u32 = 16;
pub const ATTACK_ONLY_IN_RANGE: u32 = 0;
pub const ATTACK_OUT_OF_RANGE: u32 = 1;
pub const ATTACK_RETURN_FIRE: u32 = 2;
pub const ATTACK_HOLD_FIRE: u32 = 3;
pub const ATTACK_GUARD_AREA: u32 = 4;
pub const ATTACK_AGGRESSIVE: u32 = 5;

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct TurretMotion {
    pub angle: f32, pub angular_velocity: f32, pub turn_speed: f32,
    pub turn_acceleration: f32, pub turn_deceleration: f32,
}

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct TurretState {
    pub motion: TurretMotion,
    pub mount_x: f32,
    pub mount_y: f32,
}

/// 逐帧转向和装填计时。独立炮塔的 linked_turret 为 -1。
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct TurretRuntime {
    pub previous_angle: f32, pub lock_timer: f32, pub reload_timer: f32,
    pub idle_offset: f32, pub aim_x: f32, pub aim_y: f32, pub aim_tolerance: f32,
    pub reload_delay: f32, pub recoil_distance: f32, pub recoil_out: f32, pub recoil_return: f32,
    pub linked_turret: i32, pub flags: u32,
}

pub const TURRET_RETURN_TO_IDLE: u32 = 1;
pub const TURRET_ALIGNED: u32 = 2;

/// 普通地面直射武器。预热和交替发射位随模拟推进。
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct WeaponState {
    pub warmup: f32, pub warmup_delay: f32, pub warmup_decay: f32, pub reload_extra: f32,
    pub barrel_length: f32, pub spread: f32, pub projectile_speed: f32, pub projectile_lifetime: f32,
    pub damage: f32, pub flags: u32,
}

pub const WEAPON_ENABLED: u32 = 1;
pub const WEAPON_CONTINUOUS_WARMUP: u32 = 2;
pub const WEAPON_ALTERNATE: u32 = 4;

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct CombatStats {
    pub random_counter: i32, pub damage_dealt: f32, pub kills: i32, pub health_delta_age: f32,
}

/// 按发射顺序枚举的已提交弹体。
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct ProjectileState {
    pub source_id: u32, pub target_id: u32, pub turret_index: u32,
    pub x: f32, pub y: f32, pub height: f32, pub heading: f32, pub aim_x: f32, pub aim_y: f32,
    pub speed: f32, pub lifetime: f32, pub age: f32, pub damage: f32,
}

/// 弹体独立持有的变速、升降与重选状态。
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct ProjectileFlight {
    pub target_speed: f32, pub acceleration: f32, pub move_height: f32, pub peak_height: f32,
    pub vertical_speed: f32, pub retarget_radius: f32, pub retarget_lead: f32, pub flags: u32,
}

pub const FLIGHT_BALLISTIC: u32 = 1;
pub const FLIGHT_RETARGET: u32 = 2;
pub const FLIGHT_AT_PEAK: u32 = 4;

/// 按目标类别选取的可选弹种。
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct WeaponAmmo {
    pub target_classes: u32, pub flags: u32, pub speed: f32, pub lifetime: f32, pub damage: f32,
    pub flight: ProjectileFlight,
}

pub const AMMO_ENABLED: u32 = 1;
pub const AMMO_FROM_CENTER: u32 = 2;
pub const AMMO_NO_AIM_OFFSET: u32 = 4;

/// 逐槽范围效果，正持续时间默认表示向外扩展，负伤害表示修复。
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct WeaponArea {
    pub damage: f32, pub radius: f32, pub minimum_radius: f32, pub duration: f32, pub flags: u32,
}

pub const AREA_FRIENDLY_FIRE: u32 = 1;
pub const AREA_NON_HOSTILE_ONLY: u32 = 2;
pub const AREA_UNDERWATER: u32 = 4;
pub const AREA_AIR_AND_GROUND: u32 = 8;
pub const AREA_EDGE_DISTANCE: u32 = 16;
pub const AREA_NO_FALLOFF: u32 = 32;
pub const AREA_DELAYED: u32 = 64;
pub const AREA_ON_EXPIRY: u32 = 128;
pub const AREA_GROUND_ONLY: u32 = 256;
pub const AREA_INSTANT: u32 = 512;

/// 独立于弹体位置的固定爆心，hit_count 为已命中 ID 的数量。
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct ProjectileArea {
    pub definition: WeaponArea, pub remaining: f32, pub exploded: u32,
    pub x: f32, pub y: f32, pub height: f32, pub hit_count: u32,
}

#[link(name = "rw_engine")]
unsafe extern "C" {
    pub fn rw_health_state_size() -> u32;
    pub fn rw_damage_factors_size() -> u32;
    pub fn rw_damage_result_size() -> u32;
    pub fn rw_target_state_size() -> u32;
    pub fn rw_target_profile_size() -> u32;
    pub fn rw_turret_motion_size() -> u32;
    pub fn rw_turret_state_size() -> u32;
    pub fn rw_turret_runtime_size() -> u32;
    pub fn rw_weapon_state_size() -> u32;
    pub fn rw_combat_stats_size() -> u32;
    pub fn rw_projectile_state_size() -> u32;
    pub fn rw_projectile_flight_size() -> u32;
    pub fn rw_weapon_ammo_size() -> u32;
    pub fn rw_weapon_area_size() -> u32;
    pub fn rw_projectile_area_size() -> u32;
    pub fn rw_turret_turn(state: *mut TurretMotion, target: f32, delta: f32,
                          remaining_angle: *mut f32) -> c_int;
    pub fn rw_health_damage(state: *mut HealthState, amount: f32, factors: *const DamageFactors,
                            attacker_id: u32, time_ms: i32, result: *mut DamageResult) -> c_int;
    pub fn rw_health_repair(state: *mut HealthState, amount: f32, factors: *const DamageFactors) -> c_int;
    pub fn rw_world_set_health(world: *mut c_void, id: u32, state: *const HealthState) -> c_int;
    pub fn rw_world_get_health(world: *const c_void, id: u32, state: *mut HealthState) -> c_int;
    pub fn rw_world_health_damage(world: *mut c_void, id: u32, amount: f32,
                                   factors: *const DamageFactors, attacker_id: u32,
                                   result: *mut DamageResult) -> c_int;
    pub fn rw_world_health_repair(world: *mut c_void, id: u32, amount: f32,
                                   factors: *const DamageFactors) -> c_int;
    pub fn rw_world_set_targets(world: *mut c_void, id: u32, state: *const TargetState,
                                turret_target_ids: *const u32) -> c_int;
    pub fn rw_world_get_targets(world: *const c_void, id: u32, state: *mut TargetState,
                                turret_target_ids: *mut u32, capacity: u32) -> c_int;
    pub fn rw_world_set_target_profile(world: *mut c_void, id: u32, profile: *const TargetProfile) -> c_int;
    pub fn rw_world_get_target_profile(world: *const c_void, id: u32, profile: *mut TargetProfile) -> c_int;
    pub fn rw_world_set_target_timer(world: *mut c_void, id: u32, timer: f32) -> c_int;
    pub fn rw_world_get_target_timer(world: *const c_void, id: u32, timer: *mut f32) -> c_int;
    pub fn rw_world_set_attack_timer(world: *mut c_void, id: u32, timer: f32) -> c_int;
    pub fn rw_world_get_attack_timer(world: *const c_void, id: u32, timer: *mut f32) -> c_int;
    pub fn rw_world_set_turrets(world: *mut c_void, id: u32, turrets: *const TurretState,
                                count: u32) -> c_int;
    pub fn rw_world_get_turrets(world: *const c_void, id: u32, turrets: *mut TurretState,
                                capacity: u32, count: *mut u32) -> c_int;
    pub fn rw_world_set_turret_runtime(world: *mut c_void, id: u32, runtime: *const TurretRuntime, count: u32) -> c_int;
    pub fn rw_world_get_turret_runtime(world: *const c_void, id: u32, runtime: *mut TurretRuntime,
                                       capacity: u32, count: *mut u32) -> c_int;
    pub fn rw_world_set_weapons(world: *mut c_void, id: u32, weapons: *const WeaponState, count: u32) -> c_int;
    pub fn rw_world_get_weapons(world: *const c_void, id: u32, weapons: *mut WeaponState,
                                capacity: u32, count: *mut u32) -> c_int;
    pub fn rw_world_set_random_seed(world: *mut c_void, seed: i32) -> c_int;
    pub fn rw_world_get_random_seed(world: *const c_void, seed: *mut i32) -> c_int;
    pub fn rw_world_set_combat_stats(world: *mut c_void, id: u32, stats: *const CombatStats) -> c_int;
    pub fn rw_world_get_combat_stats(world: *const c_void, id: u32, stats: *mut CombatStats) -> c_int;
    pub fn rw_world_projectile_count(world: *const c_void) -> u32;
    pub fn rw_world_projectile_at(world: *const c_void, ordinal: u32, shot: *mut ProjectileState) -> c_int;
    pub fn rw_world_projectile_flight_at(world: *const c_void, ordinal: u32, flight: *mut ProjectileFlight) -> c_int;
    pub fn rw_world_set_ammo(world: *mut c_void, id: u32, ammo: *const WeaponAmmo, count: u32) -> c_int;
    pub fn rw_world_get_ammo(world: *const c_void, id: u32, ammo: *mut WeaponAmmo,
                             capacity: u32, count: *mut u32) -> c_int;
    pub fn rw_world_set_weapon_area(world: *mut c_void, id: u32, area: *const WeaponArea, count: u32) -> c_int;
    pub fn rw_world_get_weapon_area(world: *const c_void, id: u32, area: *mut WeaponArea,
                                    capacity: u32, count: *mut u32) -> c_int;
    pub fn rw_world_projectile_area_at(world: *const c_void, ordinal: u32, area: *mut ProjectileArea,
                                       hit_ids: *mut u32, capacity: u32) -> c_int;
}
