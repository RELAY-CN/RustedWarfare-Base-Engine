//! Minimal ABI v1 binding. The application owns all state; C retains no pointers.
use std::ffi::c_int;

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct Motion {
    pub x: f32, pub y: f32, pub vx: f32, pub vy: f32,
    pub push_x: f32, pub push_y: f32,
    pub heading: f32, pub target_heading: f32, pub angular_velocity: f32, pub throttle: f32,
    pub speed: f32, pub acceleration: f32, pub deceleration: f32, pub y_scale: f32,
    pub turn_speed: f32, pub turn_acceleration: f32, pub turn_lock: f32,
    pub reversing: u32, pub inertia: u32, pub strafe: u32, pub moved: u32,
}

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct Body {
    pub x: f32, pub y: f32, pub push_x: f32, pub push_y: f32,
    pub radius: f32, pub mass: f32, pub formation_age: f32, pub moving_time: f32,
    pub id: u32, pub layer: i32, pub team: i32, pub excluded_id: u32,
    pub leader_id: u32, pub leader_priority: u32, pub mobile: u32, pub orderable: u32,
    pub push_divisor: i32, pub handles_collision: u32, pub last_contact: u32,
    pub last_contact_tick: i32,
}

#[link(name = "rw_engine")]
unsafe extern "C" {
    pub fn rw_abi_version() -> u32;
    pub fn rw_motion_size() -> u32;
    pub fn rw_body_size() -> u32;
    pub fn rw_check_float_environment() -> c_int;
    pub fn rw_motion_step(state: *mut Motion, delta: f32) -> c_int;
    pub fn rw_collision_pair(a: *mut Body, b: *mut Body, delta: f32, tick: i32) -> c_int;
}
