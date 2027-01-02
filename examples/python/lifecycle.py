"""致死受击、残骸枚举、队伍注销及残骸移除。"""
import ctypes as C
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "bindings/python"))
from rw_lifecycle import (ObjectState, TeamUnitCounts, AttachmentState, AttachmentSlot, AttachmentTransform, DeathFallState,
                          EventState, EventListener, QueuedEvent, NEW_MESSAGE, ADD_ENERGY, MESSAGE_SELF,
                          load, CargoCondition, KEEP_WRECK, CLEAR_COLLIDABLE, BUILDING, IGNORE_HEALTH,
                          CLEAR_CARGO, KILL_CARGO, TransportRules, set_transport_rules, UnloadRules, UnloadState,
                          TRANSPORT_ADOPT_TEAM, TRANSPORT_NEUTRAL_WHEN_EMPTY, TRANSPORT_ALLOW_NEUTRAL,
                          INHERIT_TARGET_IF_EMPTY)
from rw_combat import (HealthState, DamageResult, TargetState, TargetProfile, TurretState, TurretMotion,
                       TurretRuntime, WeaponState, CombatStats, ProjectileState, WEAPON_ENABLED, WEAPON_ALTERNATE,
                       WeaponAmmo, ProjectileFlight, AMMO_ENABLED, FLIGHT_BALLISTIC, FLIGHT_AT_PEAK,
                       WeaponArea, ProjectileArea, AREA_NO_FALLOFF,
                       TARGET_ATTACK_ENABLED,
                       TARGET_SEARCH_ENABLED, TARGET_RANGE_LIMITED)
from rw_engine import Vec2
from rw_world import WorldConfig, UnitFlags as F, UnitState, IncomeState, INCOME_FABRICATOR_115
from rw_terrain import Footprint, TileCost, TerrainState, MOVE_LAND, MOVE_WATER, load as load_terrain


lib = load(Path(sys.argv[1]).resolve())
world = C.c_void_p()
config = WorldConfig(2, 64, 64, 20, 20, -1, 0)
assert lib.rw_world_create(C.byref(config), C.byref(world)) == 0
try:
    unit = UnitState(id=1, radius=1, mass=1,
                     flags=F.ORDERABLE | F.COLLIDABLE | F.ACTIVE | F.AUTO_TARGET)
    unit.motion.y_scale = 1
    health = HealthState(health=100, max_health=100, build_progress=1)
    assert lib.rw_world_add(world, C.byref(unit)) == 0
    assert lib.rw_world_set_health(world, 1, C.byref(health)) == 0
    assert lib.rw_world_enable_lifecycle(world, 1, KEEP_WRECK | CLEAR_COLLIDABLE, 1) == 0
    assert lib.rw_world_set_target_timer(world, 1, 9) == 0
    assert lib.rw_world_set_attack_timer(world, 1, 13) == 0
    assert lib.rw_world_step(world, 2) == 0
    target_timer = C.c_float()
    assert lib.rw_world_get_target_timer(world, 1, C.byref(target_timer)) == 0 and target_timer.value == 7
    attack_timer = C.c_float()
    assert lib.rw_world_get_attack_timer(world, 1, C.byref(attack_timer)) == 0 and attack_timer.value == 11
    targets, refs = TargetState(1, 1, 2), (C.c_uint32 * 2)(1, 1)
    assert lib.rw_world_set_targets(world, 1, C.byref(targets), refs) == 0
    result, state, counts, identity = DamageResult(), ObjectState(), TeamUnitCounts(), C.c_uint32()
    assert lib.rw_world_damage(world, 1, 101, None, 0, C.byref(result)) == 0
    assert lib.rw_world_get_object(world, 1, C.byref(state)) == 0
    assert lib.rw_world_get_targets(world, 1, C.byref(targets), refs, 2) == 0
    print(targets.attack_target_id, targets.turret_count, targets.stored_turret_count, *refs)
    assert lib.rw_world_object_id_at(world, 0, C.byref(identity)) == 0
    assert lib.rw_world_team_unit_counts(world, 0, C.byref(counts)) == 0
    print(lib.rw_world_count(world), lib.rw_world_object_count(world), identity.value,
          state.lifecycle.death_ms, state.health.dead, state.lifecycle.present,
          state.lifecycle.removed, state.lifecycle.team_registered, counts.total, result.death_requested)
    fall = DeathFallState(acceleration=.06, keep_wreck=1)
    assert lib.rw_world_set_death_fall(world, 1, C.byref(fall)) == 0
    assert lib.rw_world_set_height(world, 1, .01) == 0
    for delta in (1, 0, 0):
        assert lib.rw_world_step(world, delta) == 0
    assert lib.rw_world_get_death_fall(world, 1, C.byref(fall)) == 0
    assert fall.landed == 1 and fall.finished == 1 and fall.velocity == 0
    assert lib.rw_world_remove_wreck(world, 1) == 0
    assert lib.rw_world_get_object(world, 1, C.byref(state)) == 0
    print(lib.rw_world_object_count(world), state.lifecycle.present, state.lifecycle.removed)
    terrain = load_terrain(Path(sys.argv[1]).resolve())
    cells = (TileCost * (64 * 64))()
    assert terrain.rw_world_set_cost_layer(world, 1, cells, len(cells)) == 0
    unit.id = 2
    unit.motion.x = unit.motion.y = 110
    health.build_progress = .5
    footprint = Footprint(kind=1, anchor_x=10, anchor_y=10)
    assert lib.rw_world_add(world, C.byref(unit)) == 0
    assert terrain.rw_world_set_footprint(world, 2, C.byref(footprint)) == 0
    assert lib.rw_world_set_health(world, 2, C.byref(health)) == 0
    assert lib.rw_world_enable_lifecycle(world, 2, BUILDING | KEEP_WRECK, 1) == 0
    assert terrain.rw_world_rebuild_buildings(world) == 0
    assert terrain.rw_world_get_cost_layer(world, 1, cells, len(cells)) == 0
    assert cells[5 * 64 + 5].building == -1
    assert lib.rw_world_damage(world, 2, 100, None, 0, C.byref(result)) == 0
    assert lib.rw_world_get_object(world, 2, C.byref(state)) == 0
    assert state.health.dead and not state.lifecycle.present
    assert terrain.rw_world_get_cost_layer(world, 1, cells, len(cells)) == 0
    assert cells[5 * 64 + 5].building == 0 and cells[5 * 64 + 5].clearance == 4
    health.build_progress = 1
    unit.id = 99
    assert lib.rw_world_add(world, C.byref(unit)) == 0
    assert terrain.rw_world_set_footprint(world, 99, C.byref(footprint)) == 0
    assert lib.rw_world_set_health(world, 99, C.byref(health)) == 0
    assert lib.rw_world_set_income(world, 99, C.byref(IncomeState(INCOME_FABRICATOR_115, 2))) == 0
    assert lib.rw_world_enable_lifecycle(world, 99, BUILDING | KEEP_WRECK, 1) == 0
    assert lib.rw_world_kill(world, 99) == 0
    ground, blast = Vec2(), ProjectileArea()
    assert lib.rw_world_projectile_ground_at(world, 0, C.byref(ground)) == 0
    assert lib.rw_world_projectile_area_at(world, 0, C.byref(blast), None, 0) == 0
    assert (ground.x, ground.y, blast.definition.damage, blast.remaining) == (110, 110, 450, 35)
    assert lib.rw_world_remove_wreck(world, 99) == 0
    assert lib.rw_world_step(world, 35) == 0 and lib.rw_world_projectile_count(world) == 0
    assert lib.rw_world_collide(world, 0, -1, 0) == 0
    for identity in (3, 4):
        unit.id = identity
        assert lib.rw_world_add(world, C.byref(unit)) == 0
        assert lib.rw_world_set_health(world, identity, C.byref(health)) == 0
        assert lib.rw_world_enable_lifecycle(world, identity, KEEP_WRECK | IGNORE_HEALTH, 1) == 0
    keep = (C.c_uint32 * 1)(0)
    assert lib.rw_world_configure_attachments(world, 3, keep, 1, 1) == 0
    transforms = (AttachmentTransform * 1)(AttachmentTransform(height=10))
    assert lib.rw_world_set_attachment_transforms(world, 3, transforms, 1) == 0
    assert lib.rw_world_set_height(world, 3, 5) == 0
    assert lib.rw_world_set_attachment_targets(world, 3, (C.c_uint32 * 1)(1), 1) == 0
    assert lib.rw_world_set_attachment_cargo(world, 3, (C.c_uint32 * 1)(1), 1) == 0
    assert lib.rw_world_set_attachment_build(world, 3, (C.c_uint32 * 1)(1), 1) == 0
    assert lib.rw_world_set_attachment_keep_team(world, 3, (C.c_uint32 * 1)(1), 1) == 0
    assert lib.rw_world_set_attachment_unload_position(world, 3, (C.c_uint32 * 1)(1), 1) == 0
    assert lib.rw_world_set_target_timer(world, 4, 9) == 0
    assert lib.rw_world_attach(world, 3, 4, 0) == 0
    assert lib.rw_world_set_transport_parent(world, 3, 0) == 0
    assert lib.rw_world_set_transport_parent(world, 4, 3) == 0
    assert lib.rw_world_update_attachments(world, 3) == 0
    carrier = C.c_uint32()
    assert lib.rw_world_get_transport_parent(world, 4, C.byref(carrier)) == 0 and carrier.value == 3
    assert lib.rw_world_set_transport_parent(world, 4, 0) == 0
    height = C.c_float()
    assert lib.rw_world_get_height(world, 4, C.byref(height)) == 0 and height.value == 15
    assert lib.rw_world_get_target_timer(world, 4, C.byref(height)) == 0 and height.value == 5
    assert lib.rw_world_get_object(world, 4, C.byref(state)) == 0
    assert (state.unit.motion.x, state.unit.motion.y) == (unit.motion.x, unit.motion.y)
    attachment, slots = AttachmentState(), (AttachmentSlot * 1)()
    assert lib.rw_world_get_attachments(world, 4, C.byref(attachment), None, 0) == 0
    assert attachment.parent_id == 3 and attachment.attached_ms == -1
    assert lib.rw_world_detach(world, 4) == 0
    cargo, cargo_count = (C.c_uint32 * 1)(4), C.c_uint32()
    assert lib.rw_world_set_build_progress(world, 3, .5) == 0
    assert lib.rw_world_set_paid_build_progress(world, 4, .25) == 0
    assert lib.rw_world_attach_created(world, 3, cargo, 1) == 0
    paid = C.c_float()
    assert lib.rw_world_get_paid_build_progress(world, 4, C.byref(paid)) == 0 and paid.value == .5
    assert lib.rw_world_get_object(world, 4, C.byref(state)) == 0 and state.health.build_progress == .5
    assert lib.rw_world_set_build_progress(world, 3, 1) == 0
    assert lib.rw_world_detach(world, 4) == 0
    assert set_transport_rules(lib, world, 3, TransportRules(2, 1, TRANSPORT_NEUTRAL_WHEN_EMPTY)) == 0
    assert lib.rw_world_load_cargo_unchecked(world, 3, 4) == 0
    assert lib.rw_world_remove_cargo(world, 3, 4) == 0
    assert lib.rw_world_get_object(world, 3, C.byref(state)) == 0 and state.unit.team == -1
    assert lib.rw_world_get_cargo(world, 3, C.byref(cargo_count), cargo, 1) == 0 and cargo_count.value == 0
    tags = (C.c_uint32 * 1)(71)
    rules = TransportRules(2, 1, TRANSPORT_ALLOW_NEUTRAL | TRANSPORT_ADOPT_TEAM, 1 << MOVE_WATER, accepted_tag_count=1)
    try:
        set_transport_rules(lib, world, 3, TransportRules(tag_count=1, accepted_tag_count=1), tags)
        raise AssertionError("Short tag buffer accepted")
    except ValueError:
        pass
    assert set_transport_rules(lib, world, 3, rules, tags) == 0
    assert set_transport_rules(lib, world, 4, TransportRules(0, 2, tag_count=1), tags) == 0
    loaded, used = C.c_uint32(), C.c_int32()
    assert lib.rw_world_can_load_cargo(world, 3, 4, 0, C.byref(loaded)) == 0 and loaded.value == 0
    terrain_state = TerrainState()
    assert terrain.rw_world_get_terrain_state(world, 4, C.byref(terrain_state)) == 0
    terrain_state.movement_type = MOVE_WATER
    assert terrain.rw_world_set_terrain_state(world, 4, C.byref(terrain_state)) == 0
    assert lib.rw_world_can_load_cargo(world, 3, 4, 0, C.byref(loaded)) == 0 and loaded.value == 1
    assert lib.rw_world_try_load_cargo(world, 3, 4, 0, C.byref(loaded)) == 0 and loaded.value == 1
    assert lib.rw_world_get_object(world, 3, C.byref(state)) == 0 and state.unit.team == unit.team
    assert lib.rw_world_cargo_slots_used(world, 3, C.byref(used)) == 0 and used.value == 2
    assert lib.rw_world_try_load_cargo(world, 3, 4, 0, C.byref(loaded)) == 0 and loaded.value == 0
    terrain_state.movement_type = MOVE_LAND
    assert terrain.rw_world_set_terrain_state(world, 4, C.byref(terrain_state)) == 0
    assert lib.rw_world_update_attachments(world, 3) == 0
    assert lib.rw_world_get_paid_build_progress(world, 4, C.byref(paid)) == 0 and paid.value == 1
    assert lib.rw_world_get_cargo(world, 3, C.byref(cargo_count), cargo, 1) == 0
    assert cargo_count.value == 1 and cargo[0] == 4
    assert lib.rw_world_get_transport_parent(world, 4, C.byref(carrier)) == 0 and carrier.value == 0
    exclusion = UnloadState()
    assert lib.rw_world_set_unload_rules(world, 3, C.byref(UnloadRules(angle=180))) == 0
    assert lib.rw_world_unload_cargo(world, 3, 4, 1, 0, C.byref(loaded)) == 0 and loaded.value == 1
    assert lib.rw_world_get_unload_state(world, 4, C.byref(exclusion)) == 0
    assert (exclusion.carrier_id, exclusion.remaining) == (3, 85)
    assert lib.rw_world_unload_last_cargo(world, 3, 1, C.byref(loaded)) == 0 and loaded.value == 0
    assert lib.rw_world_load_cargo_unchecked(world, 3, 4) == 0
    assert lib.rw_world_update_attachments(world, 3) == 0
    assert lib.rw_world_clear_cargo(world, 3, 1) == 0
    assert lib.rw_world_get_cargo(world, 3, C.byref(cargo_count), cargo, 1) == 0 and cargo_count.value == 0
    assert lib.rw_world_check_death(world, 4) == 0
    assert lib.rw_world_get_object(world, 4, C.byref(state)) == 0
    assert state.health.health == -1 and not state.health.dead and state.lifecycle.listed
    assert lib.rw_world_kill(world, 3) == 0
    assert lib.rw_world_get_attachments(world, 3, C.byref(attachment), slots, 1) == 0
    assert attachment.stored_slot_count == 1 and not slots[0].unit_id
    assert lib.rw_world_get_object(world, 4, C.byref(state)) == 0
    assert state.health.dead and state.lifecycle.removed and state.unit.flags & 8
    unit.id = 5
    assert lib.rw_world_add(world, C.byref(unit)) == 0
    assert lib.rw_world_set_health(world, 5, C.byref(health)) == 0
    assert lib.rw_world_enable_lifecycle(world, 5, KEEP_WRECK, 1) == 0
    events = EventState(1, 1, 1)
    listeners = (EventListener * 1)(EventListener(NEW_MESSAGE, ADD_ENERGY, 1, MESSAGE_SELF, 2))
    assert lib.rw_world_set_events(world, 5, C.byref(events), listeners) == 0
    assert lib.rw_world_emit_event(world, 5, NEW_MESSAGE, 3) == 0
    assert lib.rw_world_event_count(world) == 1
    queued = QueuedEvent()
    assert lib.rw_world_event_at(world, 0, C.byref(queued)) == 0
    assert (queued.receiver_id, queued.source_id, queued.listener_index) == (5, 3, 0)
    assert lib.rw_world_process_events(world) == 0
    assert lib.rw_world_get_events(world, 5, C.byref(events), listeners, 1) == 0
    assert events.energy == 5 and lib.rw_world_event_count(world) == 0
    assert lib.rw_world_remove_object(world, 5) == 0
    assert lib.rw_world_get_object(world, 5, C.byref(state)) == 0
    assert not state.health.dead and state.health.health == 100 and state.lifecycle.removed
    for identity in (6, 7):
        unit.id = identity
        assert lib.rw_world_add(world, C.byref(unit)) == 0
        assert lib.rw_world_set_health(world, identity, C.byref(health)) == 0
        assert lib.rw_world_enable_lifecycle(world, identity, KEEP_WRECK | CLEAR_CARGO | KILL_CARGO, 1) == 0
    calls = C.c_uint32()

    @CargoCondition
    def keep_cargo(context, parent):
        counter = C.cast(context, C.POINTER(C.c_uint32))
        counter[0] += 1
        return 0 if parent.contents.unit.id == 6 else -1

    # 回调和 context 保活到显式清除；动态结果覆盖静态 KILL 策略。
    assert lib.rw_world_set_cargo_condition(world, 6, keep_cargo, C.byref(calls)) == 0
    for invalid in (1, C.c_void_p(1), C.CFUNCTYPE(C.c_double)(lambda: 0.0)):
        try:
            lib.rw_world_set_cargo_condition(world, 6, invalid, None)
        except C.ArgumentError:
            pass
        else:
            raise AssertionError("Invalid callback type accepted")
    assert lib.rw_world_set_cargo(world, 6, (C.c_uint32 * 1)(7), 1) == 0
    assert lib.rw_world_kill(world, 6) == 0
    assert lib.rw_world_get_object(world, 7, C.byref(state)) == 0
    assert calls.value == 1 and state.health.health == 100
    assert lib.rw_world_set_cargo_condition(world, 6, None, None) == 0

    target_config = WorldConfig(8, 64, 64, 20, 20, 0, 0)
    target_world = C.c_void_p()
    assert lib.rw_world_create(C.byref(target_config), C.byref(target_world)) == 0
    try:
        target_unit = UnitState(radius=1, mass=1, flags=F.MOBILE | F.ORDERABLE | F.COLLIDABLE | F.ACTIVE)
        target_health = HealthState(health=100, max_health=100, build_progress=1)
        for identity in range(1, 9):
            target_unit.id = identity
            target_unit.team, target_unit.motion.x = {4: (4, 80), 8: (2, 120)}.get(identity, (0, 100))
            target_unit.flags = F.MOBILE | F.ORDERABLE | F.COLLIDABLE | F.ACTIVE
            if identity in (3, 5, 7):
                target_unit.flags |= F.AUTO_TARGET
            target_unit.motion.y_scale = 1
            assert lib.rw_world_add(target_world, C.byref(target_unit)) == 0
            assert lib.rw_world_set_health(target_world, identity, C.byref(target_health)) == 0
            assert lib.rw_world_enable_lifecycle(target_world, identity, KEEP_WRECK, 1) == 0
        assert lib.rw_world_configure_attachments(target_world, 2, (C.c_uint32 * 1)(0), 1, 1) == 0
        assert lib.rw_world_set_attachment_targets(
            target_world, 2, (C.c_uint32 * 1)(INHERIT_TARGET_IF_EMPTY), 1) == 0
        target = TargetState(1, 0, 0)
        assert lib.rw_world_set_targets(target_world, 2, C.byref(target), None) == 0
        assert lib.rw_world_attach(target_world, 2, 3, 0) == 0
        target.attack_target_id = 4
        assert lib.rw_world_set_targets(target_world, 5, C.byref(target), None) == 0
        target.attack_target_id = 1
        assert lib.rw_world_set_targets(target_world, 6, C.byref(target), None) == 0
        target.turret_count = target.stored_turret_count = 1
        refs = (C.c_uint32 * 1)(1)
        assert lib.rw_world_set_targets(target_world, 7, C.byref(target), refs) == 0
        assert lib.rw_world_step(target_world, 1) == 0
        assert lib.rw_world_get_targets(target_world, 3, C.byref(target), None, 0) == 0
        assert target.attack_target_id == 1
        assert lib.rw_world_get_targets(target_world, 5, C.byref(target), None, 0) == 0
        assert target.attack_target_id == 4
        assert lib.rw_world_get_targets(target_world, 6, C.byref(target), None, 0) == 0
        assert target.attack_target_id == 1
        assert lib.rw_world_get_targets(target_world, 7, C.byref(target), refs, 1) == 0
        assert target.attack_target_id == 0 and refs[0] == 1

        profile = TargetProfile(target_classes=1)
        for identity in (4, 8):
            assert lib.rw_world_set_target_profile(target_world, identity, C.byref(profile)) == 0
        profile.attack_classes = 1
        profile.flags = TARGET_ATTACK_ENABLED | TARGET_SEARCH_ENABLED | TARGET_RANGE_LIMITED
        profile.attack_range = 100
        assert lib.rw_world_set_target_profile(target_world, 7, C.byref(profile)) == 0
        turret = TurretState(motion=TurretMotion(angle=30, turn_speed=5))
        runtime = TurretRuntime(reload_timer=10, aim_tolerance=5, linked_turret=-1)
        assert lib.rw_world_set_turrets(target_world, 7, C.byref(turret), 1) == 0
        assert lib.rw_world_set_turret_runtime(target_world, 7, C.byref(runtime), 1) == 0
        assert lib.rw_world_step(target_world, 0) == 0
        assert lib.rw_world_get_targets(target_world, 7, C.byref(target), refs, 1) == 0
        assert target.attack_target_id == 8 and refs[0] == 8
        assert lib.rw_world_get_attack_timer(target_world, 7, C.byref(attack_timer)) == 0 and attack_timer.value == 20
        assert lib.rw_world_step(target_world, 1) == 0
        count = C.c_uint32()
        assert lib.rw_world_get_turrets(target_world, 7, C.byref(turret), 1, C.byref(count)) == 0
        assert lib.rw_world_get_turret_runtime(target_world, 7, C.byref(runtime), 1, C.byref(count)) == 0
        assert (count.value, turret.motion.angle, runtime.lock_timer, runtime.reload_timer) == (1, 25, 70, 9)
        seed = C.c_int32()
        assert lib.rw_world_set_random_seed(target_world, -115) == 0
        assert lib.rw_world_get_random_seed(target_world, C.byref(seed)) == 0 and seed.value == -115
        stats = CombatStats(random_counter=7)
        assert lib.rw_world_set_combat_stats(target_world, 7, C.byref(stats)) == 0
        weapon = WeaponState(projectile_speed=5, projectile_lifetime=20, damage=25, flags=WEAPON_ENABLED)
        assert lib.rw_world_set_weapons(target_world, 7, C.byref(weapon), 1) == 0
        assert lib.rw_world_step(target_world, 9) == 0 and lib.rw_world_projectile_count(target_world) == 0
        assert lib.rw_world_step(target_world, 1) == 0 and lib.rw_world_projectile_count(target_world) == 1
        shot = ProjectileState()
        assert lib.rw_world_projectile_at(target_world, 0, C.byref(shot)) == 0
        assert (shot.source_id, shot.target_id, shot.age, shot.lifetime) == (7, 8, 1, 19)
        assert lib.rw_world_get_weapons(target_world, 7, C.byref(weapon), 1, C.byref(count)) == 0
        assert count.value == 1 and weapon.flags & WEAPON_ALTERNATE
        assert lib.rw_world_set_weapons(target_world, 7, None, 0) == 0
        assert lib.rw_world_step(target_world, 4) == 0 and lib.rw_world_projectile_count(target_world) == 0
        assert lib.rw_world_get_health(target_world, 8, C.byref(target_health)) == 0 and target_health.health == 75
        assert lib.rw_world_get_combat_stats(target_world, 7, C.byref(stats)) == 0
        assert (stats.random_counter, stats.damage_dealt) == (7, 25)
        ammo = WeaponAmmo(1, AMMO_ENABLED, 3, 60, 15, ProjectileFlight(10, 1, 0, 4, 2, flags=FLIGHT_BALLISTIC))
        assert lib.rw_world_set_weapons(target_world, 7, C.byref(weapon), 1) == 0
        assert lib.rw_world_set_ammo(target_world, 7, C.byref(ammo), 1) == 0
        assert lib.rw_world_get_ammo(target_world, 7, C.byref(ammo), 1, C.byref(count)) == 0 and count.value == 1
        area = WeaponArea(10, 30, 0, 5, AREA_NO_FALLOFF)
        assert lib.rw_world_set_weapon_area(target_world, 7, C.byref(area), 1) == 0
        assert lib.rw_world_get_weapon_area(target_world, 7, C.byref(area), 1, C.byref(count)) == 0 and count.value == 1
        assert lib.rw_world_step(target_world, 1) == 0
        assert lib.rw_world_set_weapons(target_world, 7, None, 0) == 0
        assert lib.rw_world_step(target_world, 1) == 0
        flight = ProjectileFlight()
        assert lib.rw_world_projectile_flight_at(target_world, 0, C.byref(flight)) == 0 and flight.flags & FLIGHT_AT_PEAK
        assert lib.rw_world_projectile_at(target_world, 0, C.byref(shot)) == 0
        assert (shot.speed, shot.height, shot.damage) == (4, 4, 15)
        wave, hits = ProjectileArea(), (C.c_uint32 * 1)()
        for _ in range(10):
            assert lib.rw_world_step(target_world, 1) == 0
            assert lib.rw_world_projectile_area_at(target_world, 0, C.byref(wave), hits, 1) == 0
            if wave.hit_count:
                break
        assert (wave.definition.damage, wave.exploded, wave.hit_count, hits[0]) == (10, 1, 1, 8)
        assert lib.rw_world_get_health(target_world, 8, C.byref(target_health)) == 0 and target_health.health == 50
        profile = TargetProfile()
        assert lib.rw_world_get_target_profile(target_world, 7, C.byref(profile)) == 0 and profile.attack_range == 100
        profile.attack_range = 10
        assert lib.rw_world_set_target_profile(target_world, 7, C.byref(profile)) == 0
        assert lib.rw_world_step(target_world, 20) == 0
        assert lib.rw_world_get_targets(target_world, 7, C.byref(target), refs, 1) == 0
        assert target.attack_target_id == 0
    finally:
        lib.rw_world_destroy(target_world)
finally:
    lib.rw_world_destroy(world)
