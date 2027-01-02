//! World ABI. Destroy every successful create; serialize access to the same world.
#![allow(dead_code)]
use super::rw_engine::Motion;
use std::ffi::c_void;

pub const MOBILE: u32 = 1 << 0;
pub const ORDERABLE: u32 = 1 << 1;
pub const CAN_MOVE: u32 = 1 << 2;
pub const COLLIDABLE: u32 = 1 << 3;
pub const AIRBORNE: u32 = 1 << 4;
pub const SUBMERGED: u32 = 1 << 5;
pub const TRANSPORTED: u32 = 1 << 6;
pub const DEAD: u32 = 1 << 7;
pub const MOVING: u32 = 1 << 8;
pub const ATTACHED: u32 = 1 << 9;
pub const ACTIVE: u32 = 1 << 10;
pub const REFRESH_POSITION: u32 = 1 << 11;
pub const AUTO_TARGET: u32 = 1 << 12;
pub const BUILDER: u32 = 1 << 13;
pub const MOVE_NONE: i32 = 0;
pub const MOVE_LAND: i32 = 1;
pub const MOVE_BUILDING: i32 = 2;
pub const MOVE_AIR: i32 = 3;
pub const MOVE_WATER: i32 = 4;
pub const MOVE_HOVER: i32 = 5;
pub const MOVE_OVER_CLIFF: i32 = 6;
pub const MOVE_OVER_CLIFF_WATER: i32 = 7;
pub const PATH_LOCKSTEP: u32 = 1;
pub const COMMAND_APPEND: u32 = 1;
pub const COMMAND_MERGE_TAIL: u32 = 2;
pub const COMMAND_LOOSE: u32 = 4;
pub const UNIT_PATH_CAPACITY: usize = 120;

/// 账户余额和预计余额使用 double，普通玩家的收入难度为零。
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct TeamEconomy {
    pub credits: f64, pub pending_credits: f64, pub pending_ticks: i32, pub ai_difficulty: i32,
}

pub const INCOME_NONE: u32 = 0;
pub const INCOME_EXTRACTOR: u32 = 1;
pub const INCOME_FABRICATOR: u32 = 2;
pub const INCOME_COMMAND_CENTER: u32 = 3;
pub const INCOME_EXTRACTOR_115: u32 = 4;
pub const INCOME_FABRICATOR_115: u32 = 5;
pub const INCOME_EXTRACTOR_OVERCLOCKED: u32 = 6;
pub const INCOME_EXTRACTOR_REINFORCED: u32 = 7;

/// 资源建筑种类、等级和当前周期累计时间。
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct IncomeState { pub kind: u32, pub level: u32, pub timer: f32 }

/// 目标等级为零时队列为空，取消后工厂进度在下一次有效更新归零。
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct UpgradeState { pub target_level: u32, pub progress: f32, pub item_progress: f32 }

/// 工厂队列与集结点，未设置集结点时 has_rally 为零。
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct FactoryState {
    pub count: u32, pub progress: f32, pub item_progress: f32, pub has_rally: u32, pub rally: Vec2,
}

/// 队伍已占用名额包含排队中的单位。
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct TeamPopulation { pub limit: u32, pub occupied: u32, pub queued: u32 }

/// 预热、工作姿态、持续工作位与上次施工的欠费结果。
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct BuilderState { pub warmup: f32, pub working: u32, pub sustaining: u32, pub waiting_for_credits: u32 }

/// 同队共享的资源短缺缓存和清理计时。
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct TeamBuildState { pub timer: f32, pub credits_short: u32 }

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct Vec2 { pub x: f32, pub y: f32 }

#[repr(C)]
#[derive(Default)]
pub struct RouteDriver {
    pub reverse_speed: f32, pub bearing_y_scale: f32, pub align_first: u32,
}

#[repr(C)]
#[derive(Default)]
pub struct MoveOrder { pub target: Vec2, pub path_flags: u32 }

#[repr(C)]
#[derive(Default)]
pub struct FormationState {
    pub group_id: u32, pub preferred_leader: u32, pub slot_pending: u32,
    pub size: i32, pub updated_ms: i32, pub offset: Vec2, pub direction: f32, pub distance_sq: f32,
    pub follow_lag: f32, pub follow_idle: f32, pub last_node_age: f32,
}

#[repr(C)]
#[derive(Default)]
pub struct MoveStatus {
    pub target: Vec2, pub count: u32, pub elapsed: f32, pub near_time: f32, pub replan_delay: f32,
}

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct TileCost { pub terrain: i8, pub building: i8, pub object: i8, pub clearance: i8 }

pub const TILE_PRESENT: u8 = 1;
pub const TILE_RESOURCE: u8 = 64;

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct TileProperties { pub flags: u8, pub cost: i8 }

/// 列主序地图中的一个地表格、物件格和覆盖格。
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct MapTile { pub ground: TileProperties, pub item: TileProperties, pub override_tile: TileProperties }

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct TerrainState {
    pub movement_type: i32, pub ignore_time: f32, pub blocked_time: f32, pub clear_steps: i32,
}

/// 建筑的世界坐标锚点，以及移动与放置使用的相对格点范围。
#[repr(C)]
#[derive(Default)]
pub struct Footprint {
    pub kind: i32, pub anchor_x: f32, pub anchor_y: f32,
    pub movement: [i16; 4], pub placement: [i16; 4],
}

#[repr(C)]
#[derive(Default)]
pub struct UnitPathOptions {
    pub goal_radius: i32, pub clearance_threshold: i32,
    pub allow_reverse: u32, pub prefer_clearance: u32, pub flags: u32,
}

#[repr(C)]
#[derive(Default)]
pub struct UnitPathState {
    pub target: Vec2, pub pending: u32, pub truncated: u32, pub count: u32, pub single_node_count: i32,
}

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct WorldConfig {
    pub capacity: u32, pub map_width: i32, pub map_height: i32,
    pub tile_width: i32, pub tile_height: i32, pub time_ms: i32, pub tick: i32,
}

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct UnitState {
    pub motion: Motion,
    pub radius: f32, pub mass: f32, pub formation_age: f32, pub moving_time: f32,
    pub id: u32, pub team: i32, pub excluded_id: u32, pub leader_id: u32,
    pub leader_priority: u32, pub push_divisor: i32, pub handles_collision: u32,
    pub last_contact: u32, pub last_contact_tick: i32, pub flags: u32,
    pub spawned_ms: i32, pub next_query_ms: i32, pub collision_dirty: u32,
}

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct CollisionState {
    pub count: u32, pub ids: [u32; 10], pub scores: [f32; 10],
    pub layer: i32, pub cell_x: i32, pub cell_y: i32, pub cell_team: i32,
}

#[link(name = "rw_engine")]
unsafe extern "C" {
    pub fn rw_unit_state_size() -> u32;
    pub fn rw_collision_state_size() -> u32;
    pub fn rw_team_economy_size() -> u32;
    pub fn rw_income_state_size() -> u32;
    pub fn rw_upgrade_state_size() -> u32;
    pub fn rw_factory_state_size() -> u32;
    pub fn rw_team_population_size() -> u32;
    pub fn rw_builder_state_size() -> u32;
    pub fn rw_team_build_state_size() -> u32;
    pub fn rw_world_set_team_economy(world: *mut c_void, team: i32, state: *const TeamEconomy) -> i32;
    pub fn rw_world_get_team_economy(world: *const c_void, team: i32, state: *mut TeamEconomy) -> i32;
    pub fn rw_world_set_income_multiplier(world: *mut c_void, multiplier: f32) -> i32;
    pub fn rw_world_get_income_multiplier(world: *const c_void, multiplier: *mut f32) -> i32;
    pub fn rw_world_set_income(world: *mut c_void, id: u32, income: *const IncomeState) -> i32;
    pub fn rw_world_get_income(world: *const c_void, id: u32, income: *mut IncomeState) -> i32;
    pub fn rw_world_try_upgrade(world: *mut c_void, id: u32, target_level: u32, cancel: u32, accepted: *mut u32) -> i32;
    pub fn rw_world_get_upgrade(world: *const c_void, id: u32, state: *mut UpgradeState) -> i32;
    pub fn rw_world_try_convert_extractor(world: *mut c_void, id: u32, target_kind: u32, cancel: u32, accepted: *mut u32) -> i32;
    pub fn rw_world_get_queued_extractor_kind(world: *const c_void, id: u32, index: u32, kind: *mut u32) -> i32;
    pub fn rw_world_set_team_unit_limit(world: *mut c_void, team: i32, limit: u32) -> i32;
    pub fn rw_world_get_team_population(world: *const c_void, team: i32, state: *mut TeamPopulation) -> i32;
    pub fn rw_world_try_produce_builder(world: *mut c_void, id: u32, cancel: u32, accepted: *mut u32) -> i32;
    pub fn rw_world_set_rally(world: *mut c_void, id: u32, point: *const Vec2) -> i32;
    pub fn rw_world_get_factory(world: *const c_void, id: u32, state: *mut FactoryState) -> i32;
    pub fn rw_world_get_producer_id(world: *const c_void, id: u32, producer_id: *mut u32) -> i32;
    pub fn rw_world_command_repair(world: *mut c_void, id: u32, target_id: u32, append: u32) -> i32;
    pub fn rw_world_get_queued_repair_target(world: *const c_void, id: u32, index: u32, target_id: *mut u32) -> i32;
    pub fn rw_world_command_reclaim(world: *mut c_void, id: u32, target_id: u32, append: u32) -> i32;
    pub fn rw_world_get_queued_reclaim_target(world: *const c_void, id: u32, index: u32, target_id: *mut u32) -> i32;
    pub fn rw_world_get_builder(world: *const c_void, id: u32, state: *mut BuilderState) -> i32;
    pub fn rw_world_set_build_cost(world: *mut c_void, id: u32, credits: u32) -> i32;
    pub fn rw_world_get_build_cost(world: *const c_void, id: u32, credits: *mut u32) -> i32;
    pub fn rw_world_get_team_build_state(world: *const c_void, team: i32, state: *mut TeamBuildState) -> i32;
    pub fn rw_world_command_build(world: *mut c_void, id: u32, kind: u32, point: *const Vec2, append: u32) -> i32;
    pub fn rw_world_get_queued_build_kind(world: *const c_void, id: u32, index: u32, kind: *mut u32) -> i32;
    pub fn rw_world_get_build_failure_ms(world: *const c_void, id: u32, time_ms: *mut i32) -> i32;
    pub fn rw_world_add_credits(world: *mut c_void, team: i32, amount: f32) -> i32;
    pub fn rw_world_try_spend_credits(world: *mut c_void, team: i32, amount: f64, paid: *mut u32) -> i32;
    pub fn rw_world_create(config: *const WorldConfig, world: *mut *mut c_void) -> i32;
    pub fn rw_world_destroy(world: *mut c_void);
    pub fn rw_world_add(world: *mut c_void, unit: *const UnitState) -> i32;
    pub fn rw_world_set(world: *mut c_void, unit: *const UnitState) -> i32;
    pub fn rw_world_get(world: *const c_void, id: u32, unit: *mut UnitState, collision: *mut CollisionState) -> i32;
    pub fn rw_world_remove(world: *mut c_void, id: u32) -> i32;
    pub fn rw_world_count(world: *const c_void) -> u32;
    pub fn rw_world_id_at(world: *const c_void, ordinal: u32, id: *mut u32) -> i32;
    /// 读取目标 ID 为零的弹体在发射时确定的地面坐标。
    pub fn rw_world_projectile_ground_at(world: *const c_void, ordinal: u32, ground: *mut Vec2) -> i32;
    pub fn rw_world_clock(world: *const c_void, time_ms: *mut i32, tick: *mut i32) -> i32;
    pub fn rw_world_state_hash_version() -> u32;
    pub fn rw_world_state_hash(world: *const c_void, hash_lo: *mut u32, hash_hi: *mut u32) -> i32;
    pub fn rw_world_collide(world: *mut c_void, delta: f32, time_ms: i32, tick: i32) -> i32;
    pub fn rw_world_step(world: *mut c_void, delta: f32) -> i32;
    pub fn rw_world_set_cost_layer(world: *mut c_void, kind: i32, cells: *const TileCost, count: u32) -> i32;
    pub fn rw_world_set_map_tiles(world: *mut c_void, tiles: *const MapTile, count: u32) -> i32;
    pub fn rw_world_get_cost_layer(world: *const c_void, kind: i32, cells: *mut TileCost, count: u32) -> i32;
    pub fn rw_world_set_terrain_state(world: *mut c_void, id: u32, state: *const TerrainState) -> i32;
    pub fn rw_world_get_terrain_state(world: *const c_void, id: u32, state: *mut TerrainState) -> i32;
    pub fn rw_world_set_footprint(world: *mut c_void, id: u32, footprint: *const Footprint) -> i32;
    pub fn rw_world_rebuild_buildings(world: *mut c_void) -> i32;
    pub fn rw_world_queue_unit_path(world: *mut c_void, id: u32, target: Vec2, options: *const UnitPathOptions) -> i32;
    pub fn rw_world_plan_unit_path(world: *mut c_void, id: u32, target: Vec2, options: *const UnitPathOptions) -> i32;
    pub fn rw_world_set_route_driver(world: *mut c_void, id: u32, driver: *const RouteDriver) -> i32;
    pub fn rw_world_queue_move(world: *mut c_void, id: u32, order: *const MoveOrder) -> i32;
    pub fn rw_world_command_move(world: *mut c_void, ids: *const u32, count: u32, order: *const MoveOrder, flags: u32) -> i32;
    pub fn rw_world_get_queued_move(world: *const c_void, id: u32, index: u32, order: *mut MoveOrder) -> i32;
    pub fn rw_world_clear_moves(world: *mut c_void, id: u32) -> i32;
    pub fn rw_world_get_move(world: *const c_void, id: u32, status: *mut MoveStatus) -> i32;
    pub fn rw_world_form_moves(world: *mut c_void, ids: *const u32, count: u32, loose: u32) -> i32;
    pub fn rw_world_get_formation(world: *const c_void, id: u32, state: *mut FormationState) -> i32;
    pub fn rw_world_get_unit_path(world: *const c_void, id: u32, state: *mut UnitPathState, points: *mut Vec2, capacity: u32) -> i32;
}
