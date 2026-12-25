#[path = "../../bindings/rust/rw_combat.rs"]
mod rw_combat;
#[path = "../../bindings/rust/rw_engine.rs"]
mod rw_engine;
#[path = "../../bindings/rust/rw_world.rs"]
mod rw_world;
use rw_combat::*;
use rw_world::*;

fn dump(s: &HealthState, result: Option<&DamageResult>) {
    let mut words = vec![s.health.to_bits(), s.max_health.to_bits(), s.shield.to_bits(),
        s.max_shield.to_bits(), s.shield_hit.to_bits(), s.shield_disabled.to_bits(),
        s.health_delta.to_bits(), s.build_progress.to_bits(), s.last_damage_ms as u32,
        s.last_attacker_id, s.dead];
    if let Some(r) = result { words.extend([r.remaining.to_bits(), r.death_requested]); }
    println!("{}", words.iter().map(|v| format!("{v:08x}")).collect::<Vec<_>>().join(" "));
}

fn main() {
    unsafe {
        assert_eq!(size_of::<HealthState>(), rw_health_state_size() as usize);
        assert_eq!(size_of::<DamageFactors>(), rw_damage_factors_size() as usize);
        assert_eq!(size_of::<DamageResult>(), rw_damage_result_size() as usize);
        let mut state = HealthState { health: 100., max_health: 100., shield: 10., max_shield: 10.,
            build_progress: 1., ..Default::default() };
        let mut result = DamageResult::default();
        let mut factors = DamageFactors { shield: 2., shield_absorption: 0.5, health: 3. };
        assert_eq!(0, rw_health_damage(&mut state, 6., &factors, 7, 42, &mut result));
        dump(&state, Some(&result));
        factors.shield_absorption = 0.25;
        assert_eq!(0, rw_health_repair(&mut state, 10., &factors));
        dump(&state, None);
        assert_eq!(0, rw_health_damage(&mut state, 150., std::ptr::null(), 0, 43, &mut result));
        dump(&state, Some(&result));
        let config = WorldConfig { capacity: 2, map_width: 64, map_height: 64,
            tile_width: 20, tile_height: 20, time_ms: 42, tick: 0 };
        let mut world = std::ptr::null_mut();
        assert_eq!(0, rw_world_create(&config, &mut world));
        for id in [1,7] {
            let mut unit = UnitState { id, radius: 1., mass: 1., ..Default::default() };
            unit.motion.y_scale = 1.;
            assert_eq!(0, rw_world_add(world, &unit));
        }
        state = HealthState { health: 100., max_health: 100., shield: 10., max_shield: 10.,
            build_progress: 1., ..Default::default() };
        factors.shield_absorption = 0.5;
        assert_eq!(0, rw_world_set_health(world, 1, &state));
        assert_eq!(0, rw_world_health_damage(world, 1, 6., &factors, 7, &mut result));
        assert_eq!(0, rw_world_get_health(world, 1, &mut state));
        dump(&state, Some(&result));
        factors.shield_absorption = 0.25;
        assert_eq!(0, rw_world_health_repair(world, 1, 10., &factors));
        assert_eq!(0, rw_world_get_health(world, 1, &mut state));
        dump(&state, None);
        assert_eq!(0, rw_world_collide(world, 0., 43, 1));
        assert_eq!(0, rw_world_health_damage(world, 1, 150., std::ptr::null(), 0, &mut result));
        assert_eq!(0, rw_world_get_health(world, 1, &mut state));
        dump(&state, Some(&result));
        rw_world_destroy(world);
        assert_eq!(size_of::<TurretMotion>(), rw_turret_motion_size() as usize);
        let mut turret = TurretMotion { angle: 0., angular_velocity: 4., turn_speed: 8.,
            turn_acceleration: 1., turn_deceleration: 2. };
        let mut remaining = 0.;
        for (target, delta) in [(1.,0.25),(1.,0.25),(-179.,1.)] {
            assert_eq!(0, rw_turret_turn(&mut turret, target, delta, &mut remaining));
            let words = [turret.angle, turret.angular_velocity, turret.turn_speed,
                turret.turn_acceleration, turret.turn_deceleration, remaining];
            println!("{}", words.iter().map(|v| format!("{:08x}", v.to_bits())).collect::<Vec<_>>().join(" "));
        }
    }
}
