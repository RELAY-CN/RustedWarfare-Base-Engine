#[allow(dead_code)]
#[path = "../../bindings/rust/rw_engine.rs"]
mod rw_engine;
#[path = "../../bindings/rust/rw_world.rs"]
mod rw_world;
use rw_engine::Motion;
use rw_world::*;
use std::mem::size_of;

struct OwnedWorld(*mut std::ffi::c_void);
impl Drop for OwnedWorld {
    fn drop(&mut self) { unsafe { rw_world_destroy(self.0); } }
}

fn main() {
    unsafe {
        assert_eq!(size_of::<UnitState>() as u32, rw_unit_state_size());
        assert_eq!(size_of::<CollisionState>() as u32, rw_collision_state_size());
        let config=WorldConfig { capacity: 8, map_width: 128, map_height: 128,
            tile_width: 20, tile_height: 20, ..Default::default() };
        let mut pointer=std::ptr::null_mut();
        assert_eq!(0,rw_world_create(&config,&mut pointer));
        let world=OwnedWorld(pointer);
        for id in 1..=2 {
            let unit=UnitState { id, radius: 10.0, mass: 3000.0,
                flags: MOBILE | ORDERABLE | CAN_MOVE | COLLIDABLE | ACTIVE,
                motion: Motion { x: (id - 1) as f32 * 12.0, speed: 2.0, y_scale: 1.0,
                    throttle: 1.0, heading: 45.0, ..Default::default() }, ..Default::default() };
            assert_eq!(0,rw_world_add(world.0,&unit));
        }
        for _ in 0..120 { assert_eq!(0,rw_world_step(world.0,1.0)); }
        let (mut time,mut tick)=(0,0);
        assert_eq!(0,rw_world_clock(world.0,&mut time,&mut tick));
        print!("{:08x} {:08x}",time,tick);
        for id in 1..=2 {
            let mut unit=UnitState::default(); let mut collision=CollisionState::default();
            assert_eq!(0,rw_world_get(world.0,id,&mut unit,&mut collision));
            for value in [unit.motion.x.to_bits(), unit.motion.y.to_bits(), unit.motion.push_x.to_bits(),
                unit.motion.push_y.to_bits(), unit.last_contact, unit.next_query_ms as u32, collision.count] {
                print!(" {value:08x}");
            }
        }
        println!();
    }
}
