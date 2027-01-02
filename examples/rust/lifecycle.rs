#[path = "../../bindings/rust/rw_engine.rs"] mod rw_engine;
#[path = "../../bindings/rust/rw_world.rs"] mod rw_world;
#[path = "../../bindings/rust/rw_combat.rs"] mod rw_combat;
#[path = "../../bindings/rust/rw_lifecycle.rs"] mod rw_lifecycle;
use rw_world::*;
use rw_combat::*;
use rw_lifecycle::*;

unsafe extern "C" fn keep_cargo(context: *mut std::ffi::c_void, parent: *const ObjectState) -> i32 {
    unsafe {
        *context.cast::<u32>() += 1;
        if (*parent).unit.id == 6 { 0 } else { -1 }
    }
}

fn main() {
    unsafe {
        assert_eq!(size_of::<LifecycleState>(), rw_lifecycle_state_size() as usize);
        assert_eq!(size_of::<ObjectState>(), rw_object_state_size() as usize);
        let config = WorldConfig { capacity: 2, map_width: 64, map_height: 64,
            tile_width: 20, tile_height: 20, time_ms: -1, tick: 0 };
        let mut world = std::ptr::null_mut();
        assert_eq!(0, rw_world_create(&config, &mut world));
        let mut unit = UnitState { id: 1, radius: 1., mass: 1.,
            flags: ORDERABLE | COLLIDABLE | ACTIVE | AUTO_TARGET, ..Default::default() };
        unit.motion.y_scale = 1.;
        let mut health = HealthState { health: 100., max_health: 100., build_progress: 1., ..Default::default() };
        assert_eq!(0, rw_world_add(world, &unit));
        assert_eq!(0, rw_world_set_health(world, 1, &health));
        assert_eq!(0, rw_world_enable_lifecycle(world, 1, KEEP_WRECK | CLEAR_COLLIDABLE, 1));
        assert_eq!(0, rw_world_set_target_timer(world, 1, 9.));
        assert_eq!(0, rw_world_set_attack_timer(world, 1, 13.));
        assert_eq!(0, rw_world_step(world, 2.));
        let mut target_timer = 0.;
        assert_eq!(0, rw_world_get_target_timer(world, 1, &mut target_timer));
        assert_eq!(7., target_timer);
        let mut attack_timer = 0.;
        assert_eq!(0, rw_world_get_attack_timer(world, 1, &mut attack_timer));
        assert_eq!(11., attack_timer);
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
        assert_eq!(size_of::<DeathFallState>(), rw_death_fall_state_size() as usize);
        let mut fall = DeathFallState { acceleration: 0.06, keep_wreck: 1, ..Default::default() };
        assert_eq!(0, rw_world_set_death_fall(world, 1, &fall));
        assert_eq!(0, rw_world_set_height(world, 1, 0.01));
        for delta in [1., 0., 0.] { assert_eq!(0, rw_world_step(world, delta)); }
        assert_eq!(0, rw_world_get_death_fall(world, 1, &mut fall));
        assert_eq!(1, fall.landed); assert_eq!(1, fall.finished); assert_eq!(0., fall.velocity);
        assert_eq!(0, rw_world_remove_wreck(world, 1));
        assert_eq!(0, rw_world_get_object(world, 1, &mut state));
        println!("{} {} {}", rw_world_object_count(world), state.lifecycle.present, state.lifecycle.removed);
        let mut cells = [TileCost::default(); 64 * 64];
        assert_eq!(0, rw_world_set_cost_layer(world, MOVE_LAND, cells.as_ptr(), cells.len() as u32));
        unit.id = 2; unit.motion.x = 110.; unit.motion.y = 110.;
        health.build_progress = 0.5;
        let footprint = Footprint { kind: 1, anchor_x: 10., anchor_y: 10., ..Default::default() };
        assert_eq!(0, rw_world_add(world, &unit));
        assert_eq!(0, rw_world_set_footprint(world, 2, &footprint));
        assert_eq!(0, rw_world_set_health(world, 2, &health));
        assert_eq!(0, rw_world_enable_lifecycle(world, 2, BUILDING | KEEP_WRECK, 1));
        assert_eq!(0, rw_world_rebuild_buildings(world));
        assert_eq!(0, rw_world_get_cost_layer(world, MOVE_LAND, cells.as_mut_ptr(), cells.len() as u32));
        assert_eq!(-1, cells[5 * 64 + 5].building);
        assert_eq!(0, rw_world_damage(world, 2, 100., std::ptr::null(), 0, &mut result));
        assert_eq!(0, rw_world_get_object(world, 2, &mut state));
        assert_eq!(1, state.health.dead); assert_eq!(0, state.lifecycle.present);
        assert_eq!(0, rw_world_get_cost_layer(world, MOVE_LAND, cells.as_mut_ptr(), cells.len() as u32));
        assert_eq!(0, cells[5 * 64 + 5].building); assert_eq!(4, cells[5 * 64 + 5].clearance);
        assert_eq!(size_of::<AttachmentState>(), rw_attachment_state_size() as usize);
        health.build_progress = 1.;
        unit.id = 99;
        assert_eq!(0, rw_world_add(world, &unit));
        assert_eq!(0, rw_world_set_footprint(world, 99, &footprint));
        assert_eq!(0, rw_world_set_health(world, 99, &health));
        let income = IncomeState { kind: INCOME_FABRICATOR_115, level: 2, timer: 0. };
        assert_eq!(0, rw_world_set_income(world, 99, &income));
        assert_eq!(0, rw_world_enable_lifecycle(world, 99, BUILDING | KEEP_WRECK, 1));
        assert_eq!(0, rw_world_kill(world, 99));
        let mut ground = Vec2::default();
        let mut blast = ProjectileArea::default();
        assert_eq!(0, rw_world_projectile_ground_at(world, 0, &mut ground));
        assert_eq!(0, rw_world_projectile_area_at(world, 0, &mut blast, std::ptr::null_mut(), 0));
        assert_eq!((110., 110., 450., 35.), (ground.x, ground.y, blast.definition.damage, blast.remaining));
        assert_eq!(0, rw_world_remove_wreck(world, 99));
        assert_eq!(0, rw_world_step(world, 35.));
        assert_eq!(0, rw_world_projectile_count(world));
        assert_eq!(0, rw_world_collide(world, 0., -1, 0));
        for identity in 3..=4 {
            unit.id = identity;
            assert_eq!(0, rw_world_add(world, &unit));
            assert_eq!(0, rw_world_set_health(world, identity, &health));
            assert_eq!(0, rw_world_enable_lifecycle(world, identity, KEEP_WRECK | IGNORE_HEALTH, 1));
        }
        assert_eq!(0, rw_world_configure_attachments(world, 3, [0].as_ptr(), 1, 1));
        assert_eq!(size_of::<AttachmentTransform>(), rw_attachment_transform_size() as usize);
        let transforms = [AttachmentTransform { height: 10., ..Default::default() }];
        assert_eq!(0, rw_world_set_attachment_transforms(world, 3, transforms.as_ptr(), 1));
        assert_eq!(0, rw_world_set_height(world, 3, 5.));
        assert_eq!(0, rw_world_set_attachment_targets(world, 3, [ONLY_PARENT_TARGET].as_ptr(), 1));
        assert_eq!(0, rw_world_set_attachment_cargo(world, 3, [1].as_ptr(), 1));
        assert_eq!(0, rw_world_set_attachment_build(world, 3, [1].as_ptr(), 1));
        assert_eq!(0, rw_world_set_attachment_keep_team(world, 3, [1].as_ptr(), 1));
        assert_eq!(0, rw_world_set_attachment_unload_position(world, 3, [1].as_ptr(), 1));
        assert_eq!(0, rw_world_set_target_timer(world, 4, 9.));
        assert_eq!(0, rw_world_attach(world, 3, 4, 0));
        assert_eq!(0, rw_world_set_transport_parent(world, 3, 0));
        assert_eq!(0, rw_world_set_transport_parent(world, 4, 3));
        assert_eq!(0, rw_world_update_attachments(world, 3));
        let mut carrier = 0;
        assert_eq!(0, rw_world_get_transport_parent(world, 4, &mut carrier));
        assert_eq!(3, carrier);
        assert_eq!(0, rw_world_set_transport_parent(world, 4, 0));
        let mut height = 0.;
        assert_eq!(0, rw_world_get_height(world, 4, &mut height));
        assert_eq!(15., height);
        assert_eq!(0, rw_world_get_target_timer(world, 4, &mut height));
        assert_eq!(5., height);
        assert_eq!(0, rw_world_get_object(world, 4, &mut state));
        assert_eq!((unit.motion.x, unit.motion.y), (state.unit.motion.x, state.unit.motion.y));
        let mut attachment = AttachmentState::default();
        let mut slots = [AttachmentSlot::default(); 1];
        assert_eq!(0, rw_world_get_attachments(world, 4, &mut attachment, std::ptr::null_mut(), 0));
        assert_eq!(3, attachment.parent_id); assert_eq!(-1, attachment.attached_ms);
        assert_eq!(0, rw_world_detach(world, 4));
        let mut cargo = [4];
        let mut cargo_count = 0;
        assert_eq!(0, rw_world_set_build_progress(world, 3, 0.5));
        assert_eq!(0, rw_world_set_paid_build_progress(world, 4, 0.25));
        assert_eq!(0, rw_world_attach_created(world, 3, cargo.as_ptr(), 1));
        let mut paid = 0.;
        assert_eq!(0, rw_world_get_paid_build_progress(world, 4, &mut paid));
        assert_eq!(0, rw_world_get_object(world, 4, &mut state));
        assert_eq!((0.5, 0.5), (state.health.build_progress, paid));
        assert_eq!(0, rw_world_set_build_progress(world, 3, 1.));
        assert_eq!(0, rw_world_detach(world, 4));
        let empty = TransportRules { capacity: 2, slots_needed: 1, flags: TRANSPORT_NEUTRAL_WHEN_EMPTY,
                                     ..Default::default() };
        assert_eq!(0, rw_world_set_transport_rules(world, 3, &empty, std::ptr::null()));
        assert_eq!(0, rw_world_load_cargo_unchecked(world, 3, 4));
        assert_eq!(0, rw_world_remove_cargo(world, 3, 4));
        assert_eq!(0, rw_world_get_object(world, 3, &mut state));
        assert_eq!(-1, state.unit.team);
        assert_eq!(0, rw_world_get_cargo(world, 3, &mut cargo_count, cargo.as_mut_ptr(), 1));
        assert_eq!(0, cargo_count);
        assert_eq!(size_of::<TransportRules>(), rw_transport_rules_size() as usize);
        let parent = TransportRules { capacity: 2, slots_needed: 1, movement_mask: 1 << MOVE_WATER,
                                      flags: TRANSPORT_ALLOW_NEUTRAL | TRANSPORT_ADOPT_TEAM,
                                      accepted_tag_count: 1, ..Default::default() };
        let child = TransportRules { slots_needed: 2, tag_count: 1, ..Default::default() };
        assert_eq!(0, rw_world_set_transport_rules(world, 3, &parent, [71].as_ptr()));
        assert_eq!(0, rw_world_set_transport_rules(world, 4, &child, [71].as_ptr()));
        let (mut loaded, mut used) = (0, 0);
        assert_eq!(0, rw_world_can_load_cargo(world, 3, 4, 0, &mut loaded));
        assert_eq!(0, loaded);
        let mut terrain = TerrainState::default();
        assert_eq!(0, rw_world_get_terrain_state(world, 4, &mut terrain));
        terrain.movement_type = MOVE_WATER;
        assert_eq!(0, rw_world_set_terrain_state(world, 4, &terrain));
        assert_eq!(0, rw_world_can_load_cargo(world, 3, 4, 0, &mut loaded));
        assert_eq!(1, loaded);
        assert_eq!(0, rw_world_try_load_cargo(world, 3, 4, 0, &mut loaded));
        assert_eq!(1, loaded);
        assert_eq!(0, rw_world_get_object(world, 3, &mut state));
        assert_eq!(unit.team, state.unit.team);
        assert_eq!(0, rw_world_cargo_slots_used(world, 3, &mut used));
        assert_eq!(2, used);
        assert_eq!(0, rw_world_try_load_cargo(world, 3, 4, 0, &mut loaded));
        assert_eq!(0, loaded);
        terrain.movement_type = MOVE_LAND;
        assert_eq!(0, rw_world_set_terrain_state(world, 4, &terrain));
        assert_eq!(0, rw_world_update_attachments(world, 3));
        assert_eq!(0, rw_world_get_paid_build_progress(world, 4, &mut paid));
        assert_eq!(1., paid);
        assert_eq!(0, rw_world_get_cargo(world, 3, &mut cargo_count, cargo.as_mut_ptr(), 1));
        assert_eq!(1, cargo_count); assert_eq!([4], cargo);
        assert_eq!(0, rw_world_get_transport_parent(world, 4, &mut carrier)); assert_eq!(0, carrier);
        assert_eq!(size_of::<UnloadRules>(), rw_unload_rules_size() as usize);
        assert_eq!(size_of::<UnloadState>(), rw_unload_state_size() as usize);
        let unload = UnloadRules { angle: 180., ..Default::default() };
        let mut exclusion = UnloadState::default();
        assert_eq!(0, rw_world_set_unload_rules(world, 3, &unload));
        assert_eq!(0, rw_world_unload_cargo(world, 3, 4, 1, 0, &mut loaded));
        assert_eq!(1, loaded);
        assert_eq!(0, rw_world_get_unload_state(world, 4, &mut exclusion));
        assert_eq!((3, 85.), (exclusion.carrier_id, exclusion.remaining));
        assert_eq!(0, rw_world_unload_last_cargo(world, 3, 1, &mut loaded));
        assert_eq!(0, loaded);
        assert_eq!(0, rw_world_load_cargo_unchecked(world, 3, 4));
        assert_eq!(0, rw_world_update_attachments(world, 3));
        assert_eq!(0, rw_world_clear_cargo(world, 3, 1));
        assert_eq!(0, rw_world_get_cargo(world, 3, &mut cargo_count, cargo.as_mut_ptr(), 1));
        assert_eq!(0, cargo_count);
        assert_eq!(0, rw_world_check_death(world, 4));
        assert_eq!(0, rw_world_get_object(world, 4, &mut state));
        assert_eq!(-1., state.health.health); assert_eq!(0, state.health.dead); assert_eq!(1, state.lifecycle.listed);
        assert_eq!(0, rw_world_kill(world, 3));
        assert_eq!(0, rw_world_get_attachments(world, 3, &mut attachment, slots.as_mut_ptr(), 1));
        assert_eq!(1, attachment.stored_slot_count); assert_eq!(0, slots[0].unit_id);
        assert_eq!(0, rw_world_get_object(world, 4, &mut state));
        assert_eq!(1, state.health.dead); assert_eq!(1, state.lifecycle.removed);
        assert_ne!(0, state.unit.flags & 8);
        unit.id = 5;
        assert_eq!(0, rw_world_add(world, &unit));
        assert_eq!(0, rw_world_set_health(world, 5, &health));
        assert_eq!(0, rw_world_enable_lifecycle(world, 5, KEEP_WRECK, 1));
        assert_eq!(size_of::<EventState>(), rw_event_state_size() as usize);
        assert_eq!(size_of::<EventListener>(), rw_event_listener_size() as usize);
        assert_eq!(size_of::<QueuedEvent>(), rw_queued_event_size() as usize);
        let mut events = EventState { type_id: 1, energy: 1., listener_count: 1 };
        let mut listeners = [EventListener { event: NEW_MESSAGE, action_flags: ADD_ENERGY,
            recursion_limit: 1, message_target: MESSAGE_SELF, energy_add: 2. }];
        assert_eq!(0, rw_world_set_events(world, 5, &events, listeners.as_ptr()));
        assert_eq!(0, rw_world_emit_event(world, 5, NEW_MESSAGE, 3));
        assert_eq!(1, rw_world_event_count(world));
        let mut queued = QueuedEvent::default();
        assert_eq!(0, rw_world_event_at(world, 0, &mut queued));
        assert_eq!((5, 3, 0), (queued.receiver_id, queued.source_id, queued.listener_index));
        assert_eq!(0, rw_world_process_events(world));
        assert_eq!(0, rw_world_get_events(world, 5, &mut events, listeners.as_mut_ptr(), 1));
        assert_eq!(5., events.energy);
        assert_eq!(0, rw_world_event_count(world));
        assert_eq!(0, rw_world_remove_object(world, 5));
        assert_eq!(0, rw_world_get_object(world, 5, &mut state));
        assert_eq!(0, state.health.dead); assert_eq!(100.0, state.health.health);
        assert_eq!(1, state.lifecycle.removed);
        for identity in 6..=7 {
            unit.id = identity;
            assert_eq!(0, rw_world_add(world, &unit));
            assert_eq!(0, rw_world_set_health(world, identity, &health));
            assert_eq!(0, rw_world_enable_lifecycle(world, identity, KEEP_WRECK | CLEAR_CARGO | KILL_CARGO, 1));
        }
        let mut calls = 0u32;
        // 栈上 context 在清除借用引用之前保持有效。
        assert_eq!(0, rw_world_set_cargo_condition(world, 6, Some(keep_cargo),
            std::ptr::addr_of_mut!(calls).cast()));
        assert_eq!(0, rw_world_set_cargo(world, 6, [7].as_ptr(), 1));
        assert_eq!(0, rw_world_kill(world, 6));
        assert_eq!(0, rw_world_get_object(world, 7, &mut state));
        assert_eq!(1, calls); assert_eq!(100., state.health.health);
        assert_eq!(0, rw_world_set_cargo_condition(world, 6, None, std::ptr::null_mut()));

        let target_config = WorldConfig { capacity: 8, map_width: 64, map_height: 64,
            tile_width: 20, tile_height: 20, time_ms: 0, tick: 0 };
        let mut target_world = std::ptr::null_mut();
        assert_eq!(0, rw_world_create(&target_config, &mut target_world));
        let mut target_unit = UnitState { radius: 1., mass: 1., ..Default::default() };
        let target_health = HealthState { health: 100., max_health: 100., build_progress: 1., ..Default::default() };
        for identity in 1..=8 {
            target_unit.id = identity;
            (target_unit.team, target_unit.motion.x) = match identity {
                4 => (4, 80.), 8 => (2, 120.), _ => (0, 100.),
            };
            target_unit.flags = MOBILE | ORDERABLE | COLLIDABLE | ACTIVE |
                if matches!(identity, 3 | 5 | 7) { AUTO_TARGET } else { 0 };
            target_unit.motion.y_scale = 1.;
            assert_eq!(0, rw_world_add(target_world, &target_unit));
            assert_eq!(0, rw_world_set_health(target_world, identity, &target_health));
            assert_eq!(0, rw_world_enable_lifecycle(target_world, identity, KEEP_WRECK, 1));
        }
        assert_eq!(0, rw_world_configure_attachments(target_world, 2, [0].as_ptr(), 1, 1));
        assert_eq!(0, rw_world_set_attachment_targets(target_world, 2, [INHERIT_TARGET_IF_EMPTY].as_ptr(), 1));
        let mut target = TargetState { attack_target_id: 1, ..Default::default() };
        assert_eq!(0, rw_world_set_targets(target_world, 2, &target, std::ptr::null()));
        assert_eq!(0, rw_world_attach(target_world, 2, 3, 0));
        target.attack_target_id = 4;
        assert_eq!(0, rw_world_set_targets(target_world, 5, &target, std::ptr::null()));
        target.attack_target_id = 1;
        assert_eq!(0, rw_world_set_targets(target_world, 6, &target, std::ptr::null()));
        target.turret_count = 1;
        target.stored_turret_count = 1;
        let mut turret_refs = [1];
        assert_eq!(0, rw_world_set_targets(target_world, 7, &target, turret_refs.as_ptr()));
        assert_eq!(0, rw_world_step(target_world, 1.));
        assert_eq!(0, rw_world_get_targets(target_world, 3, &mut target, std::ptr::null_mut(), 0));
        assert_eq!(1, target.attack_target_id);
        assert_eq!(0, rw_world_get_targets(target_world, 5, &mut target, std::ptr::null_mut(), 0));
        assert_eq!(4, target.attack_target_id);
        assert_eq!(0, rw_world_get_targets(target_world, 6, &mut target, std::ptr::null_mut(), 0));
        assert_eq!(1, target.attack_target_id);
        assert_eq!(0, rw_world_get_targets(target_world, 7, &mut target, turret_refs.as_mut_ptr(), 1));
        assert_eq!(0, target.attack_target_id);
        assert_eq!(1, turret_refs[0]);

        assert_eq!(size_of::<TargetProfile>(), rw_target_profile_size() as usize);
        let mut profile = TargetProfile { target_classes: 1, ..Default::default() };
        for id in [4, 8] {
            assert_eq!(0, rw_world_set_target_profile(target_world, id, &profile));
        }
        profile.attack_classes = 1;
        profile.flags = TARGET_ATTACK_ENABLED | TARGET_SEARCH_ENABLED | TARGET_RANGE_LIMITED;
        profile.attack_range = 100.;
        assert_eq!(0, rw_world_set_target_profile(target_world, 7, &profile));
        assert_eq!(size_of::<TurretRuntime>(), rw_turret_runtime_size() as usize);
        let mut turret = TurretState { motion: TurretMotion { angle: 30., turn_speed: 5., ..Default::default() },
            ..Default::default() };
        let mut runtime = TurretRuntime { reload_timer: 10., aim_tolerance: 5., linked_turret: -1, ..Default::default() };
        assert_eq!(0, rw_world_set_turrets(target_world, 7, &turret, 1));
        assert_eq!(0, rw_world_set_turret_runtime(target_world, 7, &runtime, 1));
        assert_eq!(0, rw_world_step(target_world, 0.));
        assert_eq!(0, rw_world_get_targets(target_world, 7, &mut target, turret_refs.as_mut_ptr(), 1));
        assert_eq!(8, target.attack_target_id);
        assert_eq!(8, turret_refs[0]);
        assert_eq!(0, rw_world_get_attack_timer(target_world, 7, &mut attack_timer));
        assert_eq!(20., attack_timer);
        assert_eq!(0, rw_world_step(target_world, 1.));
        let mut count = 0;
        assert_eq!(0, rw_world_get_turrets(target_world, 7, &mut turret, 1, &mut count));
        assert_eq!(0, rw_world_get_turret_runtime(target_world, 7, &mut runtime, 1, &mut count));
        assert_eq!((1, 25., 70., 9.), (count, turret.motion.angle, runtime.lock_timer, runtime.reload_timer));
        assert_eq!(size_of::<WeaponState>(), rw_weapon_state_size() as usize);
        assert_eq!(size_of::<CombatStats>(), rw_combat_stats_size() as usize);
        assert_eq!(size_of::<ProjectileState>(), rw_projectile_state_size() as usize);
        let mut seed = 0;
        assert_eq!(0, rw_world_set_random_seed(target_world, -115));
        assert_eq!(0, rw_world_get_random_seed(target_world, &mut seed));
        assert_eq!(-115, seed);
        let mut stats = CombatStats { random_counter: 7, ..Default::default() };
        let mut weapon = WeaponState { projectile_speed: 5., projectile_lifetime: 20., damage: 25.,
            flags: WEAPON_ENABLED, ..Default::default() };
        assert_eq!(0, rw_world_set_combat_stats(target_world, 7, &stats));
        assert_eq!(0, rw_world_set_weapons(target_world, 7, &weapon, 1));
        assert_eq!(0, rw_world_step(target_world, 9.));
        assert_eq!(0, rw_world_projectile_count(target_world));
        assert_eq!(0, rw_world_step(target_world, 1.));
        assert_eq!(1, rw_world_projectile_count(target_world));
        let mut shot = ProjectileState::default();
        assert_eq!(0, rw_world_projectile_at(target_world, 0, &mut shot));
        assert_eq!((7, 8, 1., 19.), (shot.source_id, shot.target_id, shot.age, shot.lifetime));
        assert_eq!(0, rw_world_get_weapons(target_world, 7, &mut weapon, 1, &mut count));
        assert_eq!((1, WEAPON_ALTERNATE), (count, weapon.flags & WEAPON_ALTERNATE));
        assert_eq!(0, rw_world_set_weapons(target_world, 7, std::ptr::null(), 0));
        assert_eq!(0, rw_world_step(target_world, 4.));
        assert_eq!(0, rw_world_projectile_count(target_world));
        let mut victim = HealthState::default();
        assert_eq!(0, rw_world_get_health(target_world, 8, &mut victim));
        assert_eq!(75., victim.health);
        assert_eq!(0, rw_world_get_combat_stats(target_world, 7, &mut stats));
        assert_eq!((7, 25.), (stats.random_counter, stats.damage_dealt));
        assert_eq!(size_of::<ProjectileFlight>(), rw_projectile_flight_size() as usize);
        assert_eq!(size_of::<WeaponAmmo>(), rw_weapon_ammo_size() as usize);
        let mut ammo = WeaponAmmo { target_classes: 1, flags: AMMO_ENABLED, speed: 3., lifetime: 60., damage: 15.,
            flight: ProjectileFlight { target_speed: 10., acceleration: 1., peak_height: 4., vertical_speed: 2.,
                                       flags: FLIGHT_BALLISTIC, ..Default::default() } };
        assert_eq!(0, rw_world_set_weapons(target_world, 7, &weapon, 1));
        assert_eq!(0, rw_world_set_ammo(target_world, 7, &ammo, 1));
        assert_eq!(0, rw_world_get_ammo(target_world, 7, &mut ammo, 1, &mut count));
        assert_eq!(1, count);
        assert_eq!(size_of::<WeaponArea>(), rw_weapon_area_size() as usize);
        assert_eq!(size_of::<ProjectileArea>(), rw_projectile_area_size() as usize);
        let mut area = WeaponArea { damage: 10., radius: 30., duration: 5., flags: AREA_NO_FALLOFF, ..Default::default() };
        assert_eq!(0, rw_world_set_weapon_area(target_world, 7, &area, 1));
        assert_eq!(0, rw_world_get_weapon_area(target_world, 7, &mut area, 1, &mut count));
        assert_eq!(1, count);
        assert_eq!(0, rw_world_step(target_world, 1.));
        assert_eq!(0, rw_world_set_weapons(target_world, 7, std::ptr::null(), 0));
        assert_eq!(0, rw_world_step(target_world, 1.));
        let mut flight = ProjectileFlight::default();
        assert_eq!(0, rw_world_projectile_flight_at(target_world, 0, &mut flight));
        assert_ne!(0, flight.flags & FLIGHT_AT_PEAK);
        assert_eq!(0, rw_world_projectile_at(target_world, 0, &mut shot));
        assert_eq!((4., 4., 15.), (shot.speed, shot.height, shot.damage));
        let mut wave = ProjectileArea::default();
        let mut hit_id = 0;
        for _ in 0..10 {
            assert_eq!(0, rw_world_step(target_world, 1.));
            assert_eq!(0, rw_world_projectile_area_at(target_world, 0, &mut wave, &mut hit_id, 1));
            if wave.hit_count > 0 { break; }
        }
        assert_eq!((10., 1, 1, 8), (wave.definition.damage, wave.exploded, wave.hit_count, hit_id));
        assert_eq!(0, rw_world_get_health(target_world, 8, &mut victim));
        assert_eq!(50., victim.health);
        profile = TargetProfile::default();
        assert_eq!(0, rw_world_get_target_profile(target_world, 7, &mut profile));
        assert_eq!(100., profile.attack_range);
        profile.attack_range = 10.;
        assert_eq!(0, rw_world_set_target_profile(target_world, 7, &profile));
        assert_eq!(0, rw_world_step(target_world, 20.));
        assert_eq!(0, rw_world_get_targets(target_world, 7, &mut target, turret_refs.as_mut_ptr(), 1));
        assert_eq!(0, target.attack_target_id);
        rw_world_destroy(target_world);
        rw_world_destroy(world);
    }
}
