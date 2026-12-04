#[path = "../../bindings/rust/rw_engine.rs"] mod rw_engine;
#[path = "../../bindings/rust/rw_world.rs"] mod rw_world;
#[path = "../../bindings/rust/rw_combat.rs"] mod rw_combat;
#[path = "../../bindings/rust/rw_lifecycle.rs"] mod rw_lifecycle;
use rw_world::*;
use rw_combat::*;
use rw_lifecycle::*;

fn main() {
    unsafe {
        assert_eq!(size_of::<LifecycleState>(), rw_lifecycle_state_size() as usize);
        assert_eq!(size_of::<ObjectState>(), rw_object_state_size() as usize);
        let config = WorldConfig { capacity: 2, map_width: 64, map_height: 64,
            tile_width: 20, tile_height: 20, time_ms: -1, tick: 0 };
        let mut world = std::ptr::null_mut();
        assert_eq!(0, rw_world_create(&config, &mut world));
        let mut unit = UnitState { id: 1, radius: 1., mass: 1., flags: 1034, ..Default::default() };
        unit.motion.y_scale = 1.;
        let health = HealthState { health: 100., max_health: 100., build_progress: 1., ..Default::default() };
        assert_eq!(0, rw_world_add(world, &unit));
        assert_eq!(0, rw_world_set_health(world, 1, &health));
        assert_eq!(0, rw_world_enable_lifecycle(world, 1, KEEP_WRECK | CLEAR_COLLIDABLE, 1));
        assert_eq!(size_of::<TargetState>(), rw_target_state_size() as usize);
        let mut targets = TargetState { attack_target_id: 1, turret_count: 1, stored_turret_count: 2 };
        let mut refs = [1, 1];
        assert_eq!(0, rw_world_set_targets(world, 1, &targets, refs.as_ptr()));
        let mut result = DamageResult::default();
        let mut state = ObjectState::default();
        let mut counts = TeamUnitCounts::default();
        let mut id = 0;
        assert_eq!(0, rw_world_damage(world, 1, 101., std::ptr::null(), 0, &mut result));
        assert_eq!(0, rw_world_get_object(world, 1, &mut state));
        assert_eq!(0, rw_world_get_targets(world, 1, &mut targets, refs.as_mut_ptr(), 2));
        println!("{} {} {} {} {}", targets.attack_target_id, targets.turret_count,
            targets.stored_turret_count, refs[0], refs[1]);
        assert_eq!(0, rw_world_object_id_at(world, 0, &mut id));
        assert_eq!(0, rw_world_team_unit_counts(world, 0, &mut counts));
        println!("{} {} {} {} {} {} {} {} {} {}", rw_world_count(world), rw_world_object_count(world),
            id, state.lifecycle.death_ms, state.health.dead, state.lifecycle.present,
            state.lifecycle.removed, state.lifecycle.team_registered, counts.total, result.death_requested);
        assert_eq!(0, rw_world_remove_wreck(world, 1));
        assert_eq!(0, rw_world_get_object(world, 1, &mut state));
        println!("{} {} {}", rw_world_object_count(world), state.lifecycle.present, state.lifecycle.removed);
        rw_world_destroy(world);
    }
}
