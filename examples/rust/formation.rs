#[allow(dead_code)]
#[path = "../../bindings/rust/rw_engine.rs"]
mod rw_engine;
#[path = "../../bindings/rust/rw_world.rs"]
mod rw_world;
use rw_engine::Motion;
use rw_world::*;

struct World(*mut std::ffi::c_void);
impl Drop for World {
    fn drop(&mut self) { unsafe { rw_world_destroy(self.0) } }
}

fn main() {
    let config = WorldConfig { capacity: 3, map_width: 32, map_height: 32,
        tile_width: 20, tile_height: 20, ..Default::default() };
    unsafe {
        let mut ptr = std::ptr::null_mut();
        assert_eq!(0, rw_world_create(&config, &mut ptr));
        let world = World(ptr);
        let cells = vec![TileCost { clearance: 4, ..Default::default() }; 1024];
        assert_eq!(0, rw_world_set_cost_layer(ptr, MOVE_LAND, cells.as_ptr(), cells.len() as u32));
        let ids = [1, 2, 3];
        let order = MoveOrder { target: Vec2 { x: 475.0, y: 325.0 }, path_flags: PATH_LOCKSTEP };
        for id in ids {
            let motion = Motion { x: (100+14*id) as f32, y: 120.0, speed: 1.5, y_scale: 1.0,
                turn_speed: 4.0, acceleration: 0.12, deceleration: 0.1, ..Default::default() };
            let unit = UnitState { id, flags: ORDERABLE|MOBILE|CAN_MOVE|COLLIDABLE|ACTIVE,
                motion, mass: 100.0, radius: 8.0, ..Default::default() };
            assert_eq!(0, rw_world_add(world.0, &unit));
        }
        assert_eq!(0, rw_world_command_move(world.0, ids.as_ptr(), ids.len() as u32, &order, 0));
        let mut queued = MoveOrder::default();
        assert_eq!(0, rw_world_get_queued_move(world.0, 1, 0, &mut queued));
        assert_eq!(order.target.x.to_bits(), queued.target.x.to_bits());
        assert_eq!(order.target.y.to_bits(), queued.target.y.to_bits());
        assert_eq!(order.path_flags, queued.path_flags);
        for steps in [60, 90] {
            for _ in 0..steps { assert_eq!(0, rw_world_step(world.0, 1.0)); }
            for id in ids {
                let mut unit = UnitState::default();
                let mut collision = CollisionState::default();
                let mut group = FormationState::default();
                assert_eq!(0, rw_world_get(world.0, id, &mut unit, &mut collision));
                assert_eq!(0, rw_world_get_formation(world.0, id, &mut group));
                println!("{id} {} {} {:08x} {:08x}", unit.leader_id, group.size,
                         unit.motion.x.to_bits(), unit.motion.y.to_bits());
            }
            if steps == 60 { assert_eq!(0, rw_world_clear_moves(world.0, 3)); }
        }
    }
}
