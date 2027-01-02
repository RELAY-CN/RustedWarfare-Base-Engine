#[allow(dead_code)]
#[path = "../../bindings/rust/rw_engine.rs"]
mod rw_engine;
#[path = "../../bindings/rust/rw_world.rs"]
mod rw_world;
#[path = "../../bindings/rust/rw_combat.rs"]
mod rw_combat;
#[path = "../../bindings/rust/rw_lifecycle.rs"]
mod rw_lifecycle;
use rw_engine::Motion;
use rw_world::*;
use rw_combat::{TurretMotion, TurretState};
use std::mem::size_of;

struct OwnedWorld(*mut std::ffi::c_void);
impl Drop for OwnedWorld {
    fn drop(&mut self) { unsafe { rw_world_destroy(self.0); } }
}

fn main() {
    unsafe {
        assert_eq!(size_of::<UnitState>() as u32, rw_unit_state_size());
        assert_eq!(size_of::<CollisionState>() as u32, rw_collision_state_size());
        assert_eq!(size_of::<TurretState>() as u32, rw_combat::rw_turret_state_size());
        let config=WorldConfig { capacity: 8, map_width: 128, map_height: 128,
            tile_width: 20, tile_height: 20, ..Default::default() };
        let mut pointer=std::ptr::null_mut();
        assert_eq!(0,rw_world_create(&config,&mut pointer));
        let world=OwnedWorld(pointer);
        for id in 1..=2 {
            let unit=UnitState { id, radius: 10.0, mass: 3000.0,
                flags: MOBILE | ORDERABLE | CAN_MOVE | COLLIDABLE | ACTIVE,
                motion: Motion { x: (id - 1) as f32 * 12.0, speed: 2.0, y_scale: 1.0,
                    throttle: 1.0, heading: 45.0, turn_speed: 6.0, acceleration: 0.1,
                    deceleration: 0.25, ..Default::default() }, ..Default::default() };
            assert_eq!(0,rw_world_add(world.0,&unit));
        }
        let turrets = [TurretState {
            motion: TurretMotion { angle: 35.0, angular_velocity: -2.0, turn_speed: 3.0,
                turn_acceleration: 0.25, turn_deceleration: 0.5 },
            mount_x: 4.0, mount_y: -6.0,
        }];
        assert_eq!(0,rw_combat::rw_world_set_turrets(world.0,1,turrets.as_ptr(),1));
        let mut actual_turrets = [TurretState::default()];
        let mut turret_count = 0;
        assert_eq!(0,rw_combat::rw_world_get_turrets(world.0,1,actual_turrets.as_mut_ptr(),1,&mut turret_count));
        assert_eq!(1,turret_count);
        assert_eq!(35.0,actual_turrets[0].motion.angle);
        assert_eq!(4.0,actual_turrets[0].mount_x);
        assert_eq!(-6.0,actual_turrets[0].mount_y);
        assert_eq!(0,rw_combat::rw_world_set_turrets(world.0,1,std::ptr::null(),0));
        assert_eq!(0,rw_combat::rw_world_get_turrets(world.0,1,std::ptr::null_mut(),0,&mut turret_count));
        assert_eq!(0,turret_count);
        assert_eq!(size_of::<TeamEconomy>() as u32, rw_team_economy_size());
        assert_eq!(size_of::<IncomeState>() as u32, rw_income_state_size());
        assert_eq!(size_of::<UpgradeState>() as u32, rw_upgrade_state_size());
        let mine = UnitState { id: 3, radius: 10., mass: 3000., flags: ORDERABLE | ACTIVE,
            motion: Motion { x: 1900., y_scale: 1., ..Default::default() }, ..Default::default() };
        let mut economy = TeamEconomy { credits: 3500.125, ..Default::default() };
        let mut income = IncomeState { kind: INCOME_EXTRACTOR, level: 2, timer: 0. };
        assert_eq!(0, rw_world_add(world.0, &mine));
        let health = rw_combat::HealthState {
            health: 900., max_health: 1000., build_progress: 1., ..Default::default()
        };
        assert_eq!(0, rw_combat::rw_world_set_health(world.0, 3, &health));
        assert_eq!(0, rw_world_set_team_economy(world.0, 0, &economy));
        assert_eq!(0, rw_world_set_income_multiplier(world.0, 1.5));
        assert_eq!(0, rw_world_set_income(world.0, 3, &income));
        let (mut accepted, mut upgrade) = (0, UpgradeState::default());
        assert_eq!(0, rw_world_try_upgrade(world.0, 3, 3, 0, &mut accepted));
        for _ in 0..120 { assert_eq!(0,rw_world_step(world.0,1.0)); }
        assert_eq!(0, rw_world_get_upgrade(world.0, 3, &mut upgrade));
        assert_eq!((1, 3), (accepted, upgrade.target_level));
        assert!(upgrade.progress > 0. && upgrade.progress < 1.);
        assert_eq!(upgrade.progress, upgrade.item_progress);
        let (mut paid, mut multiplier) = (0, 0.);
        assert_eq!(0, rw_world_add_credits(world.0, 0, 1.));
        assert_eq!(0, rw_world_try_spend_credits(world.0, 0, 1.25, &mut paid));
        assert_eq!(0, rw_world_get_team_economy(world.0, 0, &mut economy));
        assert_eq!(0, rw_world_get_income_multiplier(world.0, &mut multiplier));
        assert_eq!(0, rw_world_get_income(world.0, 3, &mut income));
        assert_eq!((1, 1053.875, 120, 1.5, 0.), (paid, economy.credits, economy.pending_ticks, multiplier, income.timer));
        assert_eq!(0, rw_world_try_upgrade(world.0, 3, 3, 1, &mut accepted));
        assert_eq!(0, rw_world_get_team_economy(world.0, 0, &mut economy));
        assert_eq!((1, 3553.875), (accepted, economy.credits));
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
        let (mut low,mut high)=(0,0);
        assert_eq!(0,rw_world_state_hash(world.0,&mut low,&mut high));
        println!("hash {} {high:08x}{low:08x}",rw_world_state_hash_version());
        if std::env::args().any(|arg| arg == "--route") {
            let mut cells = vec![TileCost::default(); 128*128];
            cells[9*128+8].terrain = -1;
            assert_eq!(0,rw_world_set_cost_layer(world.0,MOVE_LAND,cells.as_ptr(),cells.len() as u32));
            let options = UnitPathOptions { flags: PATH_LOCKSTEP, ..Default::default() };
            let target = Vec2 { x: 226.25, y: 168.75 };
            assert_eq!(0,rw_world_plan_unit_path(world.0,1,target,&options));
            for _ in 0..14 { assert_eq!(0,rw_world_step(world.0,1.0)); }
            let mut state = UnitPathState::default();
            let mut points = [Vec2::default(); UNIT_PATH_CAPACITY];
            assert_eq!(0,rw_world_get_unit_path(world.0,1,&mut state,points.as_mut_ptr(),points.len() as u32));
            print!("{:08x} {:08x} {:08x}",state.pending,state.truncated,state.count);
            for p in &points[..state.count as usize] { print!(" {:08x} {:08x}",p.x.to_bits(),p.y.to_bits()); }
            println!();
            let driver = RouteDriver { bearing_y_scale: 1.0, ..Default::default() };
            assert_eq!(0,rw_world_set_route_driver(world.0,1,&driver));
            for _ in 0..120 { assert_eq!(0,rw_world_step(world.0,1.0)); }
            let mut unit = UnitState::default();
            let mut collision = CollisionState::default();
            assert_eq!(0,rw_world_get(world.0,1,&mut unit,&mut collision));
            assert_eq!(0,rw_world_get_unit_path(world.0,1,&mut state,points.as_mut_ptr(),points.len() as u32));
            println!("{:08x} {:08x} {:08x}",unit.motion.x.to_bits(),unit.motion.y.to_bits(),state.count);
            for (x,y) in [(180.0,210.0),(120.0,200.0)] {
                let order = MoveOrder { target: Vec2 { x,y }, path_flags: PATH_LOCKSTEP };
                assert_eq!(0,rw_world_queue_move(world.0,1,&order));
            }
            for _ in 0..240 { assert_eq!(0,rw_world_step(world.0,1.0)); }
            let mut status = MoveStatus::default();
            assert_eq!(0,rw_world_get_move(world.0,1,&mut status));
            assert_eq!(0,rw_world_get(world.0,1,&mut unit,&mut collision));
            println!("{:08x} {:08x} {:08x}",unit.motion.x.to_bits(),unit.motion.y.to_bits(),status.count);
        }
        drop(world);
        assert_eq!(size_of::<TeamPopulation>() as u32, rw_team_population_size());
        assert_eq!(size_of::<FactoryState>() as u32, rw_factory_state_size());
        assert_eq!(0, rw_world_create(&config, &mut pointer));
        let world = OwnedWorld(pointer);
        let center = UnitState { id: 1, radius: 30., mass: 3000., flags: ORDERABLE | ACTIVE,
            motion: Motion { x: 200., y: 200., y_scale: 1., ..Default::default() }, ..Default::default() };
        let health = rw_combat::HealthState {
            health: 4000., max_health: 4000., build_progress: 1., ..Default::default()
        };
        let income = IncomeState { kind: INCOME_COMMAND_CENTER, level: 1, timer: 0. };
        let account = TeamEconomy { credits: 500., ..Default::default() };
        assert_eq!(0, rw_world_add(world.0, &center));
        assert_eq!(0, rw_combat::rw_world_set_health(world.0, 1, &health));
        assert_eq!(0, rw_world_set_income(world.0, 1, &income));
        assert_eq!(0, rw_world_set_team_economy(world.0, 0, &account));
        assert_eq!(0, rw_world_set_team_unit_limit(world.0, 0, 1));
        assert_eq!(0, rw_world_set_rally(world.0, 1, &Vec2 { x: 300., y: 420. }));
        assert_eq!(0, rw_world_try_produce_builder(world.0, 1, 0, &mut accepted));
        assert_eq!(0, rw_world_step(world.0, 499.));
        let (mut factory, mut population) = (FactoryState::default(), TeamPopulation::default());
        assert_eq!(0, rw_world_get_factory(world.0, 1, &mut factory));
        assert_eq!(0, rw_world_get_team_population(world.0, 0, &mut population));
        assert_eq!((1, 1, 1, 1), (accepted, factory.count, population.queued, population.occupied));
        assert_eq!(0, rw_world_step(world.0, 1.));
        let (mut producer, mut order) = (0, MoveOrder::default());
        assert_eq!(0, rw_world_get_producer_id(world.0, 2, &mut producer));
        assert_eq!(0, rw_world_get_queued_move(world.0, 2, 1, &mut order));
        assert_eq!((1, 301., 420.), (producer, order.target.x, order.target.y));
        assert_eq!(size_of::<BuilderState>() as u32, rw_builder_state_size());
        assert_eq!(size_of::<TeamBuildState>() as u32, rw_team_build_state_size());
        let mut target_health = rw_combat::HealthState { health: 3999., build_progress: 0.99975, ..health };
        assert_eq!(0, rw_combat::rw_world_set_health(world.0, 1, &target_health));
        assert_eq!(0, rw_lifecycle::rw_world_set_paid_build_progress(world.0, 1, target_health.build_progress));
        assert_eq!(0, rw_world_set_build_cost(world.0, 1, 1200));
        assert_eq!(0, rw_world_command_repair(world.0, 2, 1, 0));
        for _ in 0..80 {
            assert_eq!(0, rw_world_step(world.0, 1.));
        }
        let (mut builder, mut resources) = (BuilderState::default(), TeamBuildState::default());
        let (mut target, mut cost) = (0, 0);
        assert_eq!(0, rw_world_get_builder(world.0, 2, &mut builder));
        assert_eq!(0, rw_world_get_team_build_state(world.0, 0, &mut resources));
        assert_eq!(0, rw_world_get_build_cost(world.0, 1, &mut cost));
        assert_eq!(0, rw_world_get_queued_repair_target(world.0, 2, 0, &mut target));
        assert_eq!(0, rw_combat::rw_world_get_health(world.0, 1, &mut target_health));
        assert_eq!((1, 1200, 30., 81., 1.), (target, cost, builder.warmup, resources.timer, target_health.build_progress));
        assert!(target_health.health > 3999. && target_health.health < 4000.);
        let mut tiles = vec![MapTile::default(); (config.map_width * config.map_height) as usize];
        tiles[10 * config.map_height as usize + 7].item.flags = TILE_PRESENT | TILE_RESOURCE;
        assert_eq!(0, rw_world_set_map_tiles(world.0, tiles.as_ptr(), tiles.len() as u32));
        assert_eq!(0, rw_world_add_credits(world.0, 0, 700.));
        assert_eq!(0, rw_world_command_build(world.0, 2, INCOME_EXTRACTOR_115, &Vec2 { x: 210., y: 150. }, 0));
        let (mut kind, mut failure) = (0, 0);
        assert_eq!(0, rw_world_get_queued_build_kind(world.0, 2, 0, &mut kind));
        assert_eq!(0, rw_world_step(world.0, 1.));
        assert_eq!(0, rw_world_get_build_failure_ms(world.0, 2, &mut failure));
        assert_eq!(0, rw_world_get_queued_repair_target(world.0, 2, 0, &mut target));
        assert_eq!(0, rw_world_get_producer_id(world.0, target, &mut producer));
        assert_eq!((INCOME_EXTRACTOR_115, -9999, 3, 2), (kind, failure, target, producer));
        for _ in 0..1050 {
            assert_eq!(0, rw_world_step(world.0, 1.));
        }
        assert_eq!(0, rw_world_add_credits(world.0, 0, 1400.));
        assert_eq!(0, rw_world_try_upgrade(world.0, 3, 2, 0, &mut accepted));
        assert_eq!(0, rw_world_step(world.0, 1667.));
        let mut extractor = IncomeState::default();
        assert_eq!(0, rw_world_get_income(world.0, 3, &mut extractor));
        assert_eq!(0, rw_combat::rw_world_get_health(world.0, 3, &mut target_health));
        assert_eq!((1, 2, 1000.), (accepted, extractor.level, target_health.max_health));
        assert_eq!(0, rw_world_add_credits(world.0, 0, 12000.));
        assert_eq!(0, rw_world_try_upgrade(world.0, 3, 3, 0, &mut accepted));
        assert_eq!(0, rw_world_step(world.0, 3334.));
        assert_eq!(0, rw_world_try_convert_extractor(world.0, 3, INCOME_EXTRACTOR_OVERCLOCKED, 0, &mut accepted));
        assert_eq!(0, rw_world_get_queued_extractor_kind(world.0, 3, 0, &mut kind));
        assert_eq!(0, rw_world_step(world.0, 5000.));
        assert_eq!(0, rw_world_get_income(world.0, 3, &mut extractor));
        assert_eq!((1, INCOME_EXTRACTOR_OVERCLOCKED, INCOME_EXTRACTOR_OVERCLOCKED), (accepted, kind, extractor.kind));
        assert_eq!(0, rw_world_command_reclaim(world.0, 2, 3, 0));
        assert_eq!(0, rw_world_get_queued_reclaim_target(world.0, 2, 0, &mut target));
        for _ in 0..1109 {
            assert_eq!(0, rw_world_step(world.0, 1.));
        }
        assert_eq!(3, rw_world_count(world.0));
        assert_eq!(0, rw_world_step(world.0, 1.));
        assert_eq!((3, 2), (target, rw_world_count(world.0)));
    }
}
