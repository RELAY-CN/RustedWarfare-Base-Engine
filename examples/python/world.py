"""A persistent C world updates movement, spatial buckets and collision scheduling."""
import ctypes as C
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "bindings/python"))
from rw_engine import Motion
from rw_combat import HealthState, TurretMotion, TurretState
from rw_lifecycle import load as load_lifecycle
from rw_world import (CollisionState, UnitFlags as F, UnitState, WorldConfig, TeamEconomy, IncomeState,
                      UpgradeState, FactoryState, TeamPopulation, BuilderState, TeamBuildState,
                      INCOME_EXTRACTOR, INCOME_EXTRACTOR_115, INCOME_EXTRACTOR_OVERCLOCKED, INCOME_COMMAND_CENTER)
from rw_terrain import (PATH_LOCKSTEP, TILE_PRESENT, TILE_RESOURCE, MapTile, MoveOrder, MoveStatus,
                        RouteDriver, TileCost, UnitPathOptions, UnitPathState, Vec2, load)

lib = load(sys.argv[1])
combat = load_lifecycle(sys.argv[1])
world = C.c_void_p()
def checked(status):
    if status != 0: raise RuntimeError(f"World status {status}")

config = WorldConfig(8, 128, 128, 20, 20)
checked(lib.rw_world_create(C.byref(config), C.byref(world)))
try:
    for identity in (1, 2):
        unit = UnitState(id=identity, radius=10, mass=3000,
            flags=F.MOBILE | F.ORDERABLE | F.CAN_MOVE | F.COLLIDABLE | F.ACTIVE,
            motion=Motion(x=(identity - 1) * 12, speed=2, y_scale=1, throttle=1, heading=45,
                          turn_speed=6, acceleration=0.1, deceleration=0.25))
        checked(lib.rw_world_add(world, C.byref(unit)))
    turrets = (TurretState * 1)(TurretState(
        motion=TurretMotion(35, -2, 3, 0.25, 0.5), mount_x=4, mount_y=-6))
    checked(combat.rw_world_set_turrets(world, 1, turrets, 1))
    actual_turrets = (TurretState * 1)()
    turret_count = C.c_uint32()
    checked(combat.rw_world_get_turrets(world, 1, actual_turrets, 1, C.byref(turret_count)))
    if (turret_count.value != 1 or actual_turrets[0].motion.angle != 35 or
            actual_turrets[0].mount_x != 4 or actual_turrets[0].mount_y != -6):
        raise RuntimeError("Turret state round trip failed")
    checked(combat.rw_world_set_turrets(world, 1, None, 0))
    checked(combat.rw_world_get_turrets(world, 1, None, 0, C.byref(turret_count)))
    if turret_count.value != 0:
        raise RuntimeError("Turret state clear failed")
    mine = UnitState(id=3, radius=10, mass=3000, flags=F.ORDERABLE | F.ACTIVE, motion=Motion(x=1900, y_scale=1))
    checked(lib.rw_world_add(world, C.byref(mine)))
    health = HealthState(health=900, max_health=1000, build_progress=1)
    checked(combat.rw_world_set_health(world, 3, C.byref(health)))
    economy, income = TeamEconomy(3500.125), IncomeState(INCOME_EXTRACTOR, 2)
    checked(lib.rw_world_set_team_economy(world, 0, C.byref(economy)))
    checked(lib.rw_world_set_income_multiplier(world, 1.5))
    checked(lib.rw_world_set_income(world, 3, C.byref(income)))
    accepted, upgrade = C.c_uint32(), UpgradeState()
    checked(lib.rw_world_try_upgrade(world, 3, 3, 0, C.byref(accepted)))
    for _ in range(120): checked(lib.rw_world_step(world, 1))
    checked(lib.rw_world_get_upgrade(world, 3, C.byref(upgrade)))
    if (accepted.value, upgrade.target_level) != (1, 3) or not 0 < upgrade.progress == upgrade.item_progress < 1:
        raise RuntimeError("Upgrade did not start")
    paid, multiplier = C.c_uint32(), C.c_float()
    checked(lib.rw_world_add_credits(world, 0, 1))
    checked(lib.rw_world_try_spend_credits(world, 0, 1.25, C.byref(paid)))
    checked(lib.rw_world_get_team_economy(world, 0, C.byref(economy)))
    checked(lib.rw_world_get_income_multiplier(world, C.byref(multiplier)))
    checked(lib.rw_world_get_income(world, 3, C.byref(income)))
    if (paid.value, economy.credits, economy.pending_ticks, multiplier.value, income.timer) != (1, 1053.875, 120, 1.5, 0):
        raise RuntimeError("Income or payment mismatch")
    checked(lib.rw_world_try_upgrade(world, 3, 3, 1, C.byref(accepted)))
    checked(lib.rw_world_get_team_economy(world, 0, C.byref(economy)))
    if (accepted.value, economy.credits) != (1, 3553.875):
        raise RuntimeError("Upgrade refund mismatch")
    time, tick = C.c_int32(), C.c_int32()
    checked(lib.rw_world_clock(world, C.byref(time), C.byref(tick)))
    output = [time.value, tick.value]
    for identity in (1, 2):
        unit, collision = UnitState(), CollisionState()
        checked(lib.rw_world_get(world, identity, C.byref(unit), C.byref(collision)))
        output += [lib.rw_float_bits(v) for v in
                   (unit.motion.x, unit.motion.y, unit.motion.push_x, unit.motion.push_y)]
        output += [unit.last_contact, unit.next_query_ms, collision.neighbors.count]
    print(" ".join(f"{value & 0xffffffff:08x}" for value in output))
    low, high = C.c_uint32(), C.c_uint32()
    checked(lib.rw_world_state_hash(world, C.byref(low), C.byref(high)))
    print(f"hash {lib.rw_world_state_hash_version()} {high.value:08x}{low.value:08x}")
    if "--route" in sys.argv[2:]:
        cells = (TileCost * (128*128))()
        cells[9*128+8].terrain = -1
        checked(lib.rw_world_set_cost_layer(world,1,cells,len(cells)))
        options = UnitPathOptions(flags=PATH_LOCKSTEP)
        checked(lib.rw_world_plan_unit_path(world,1,Vec2(226.25,168.75),C.byref(options)))
        for _ in range(14): checked(lib.rw_world_step(world,1))
        state, points = UnitPathState(), (Vec2*120)()
        checked(lib.rw_world_get_unit_path(world,1,C.byref(state),points,len(points)))
        route = [state.pending,state.truncated,state.count]
        route.extend(lib.rw_float_bits(v) for p in points[:state.count] for v in (p.x,p.y))
        print(" ".join(f"{word:08x}" for word in route))
        driver = RouteDriver(bearing_y_scale=1)
        checked(lib.rw_world_set_route_driver(world,1,C.byref(driver)))
        for _ in range(120): checked(lib.rw_world_step(world,1))
        checked(lib.rw_world_get(world,1,C.byref(unit),C.byref(collision)))
        checked(lib.rw_world_get_unit_path(world,1,C.byref(state),points,len(points)))
        print(f"{lib.rw_float_bits(unit.motion.x):08x} {lib.rw_float_bits(unit.motion.y):08x} {state.count:08x}")
        for x,y in ((180,210),(120,200)):
            checked(lib.rw_world_queue_move(world,1,C.byref(MoveOrder(Vec2(x,y),PATH_LOCKSTEP))))
        for _ in range(240): checked(lib.rw_world_step(world,1))
        order = MoveStatus()
        checked(lib.rw_world_get_move(world,1,C.byref(order)))
        checked(lib.rw_world_get(world,1,C.byref(unit),C.byref(collision)))
        print(f"{lib.rw_float_bits(unit.motion.x):08x} {lib.rw_float_bits(unit.motion.y):08x} {order.count:08x}")
finally:
    lib.rw_world_destroy(world)

# 在空世界观察出厂当帧，集结点会成为第二个移动目标。
checked(lib.rw_world_create(C.byref(config), C.byref(world)))
try:
    center = UnitState(id=1, radius=30, mass=3000, flags=F.ORDERABLE | F.ACTIVE, motion=Motion(x=200, y=200, y_scale=1))
    checked(lib.rw_world_add(world, C.byref(center)))
    checked(combat.rw_world_set_health(world, 1, C.byref(HealthState(4000, 4000, build_progress=1))))
    checked(lib.rw_world_set_income(world, 1, C.byref(IncomeState(INCOME_COMMAND_CENTER, 1))))
    checked(lib.rw_world_set_team_economy(world, 0, C.byref(TeamEconomy(500))))
    checked(lib.rw_world_set_team_unit_limit(world, 0, 1))
    checked(lib.rw_world_set_rally(world, 1, C.byref(Vec2(300, 420))))
    checked(lib.rw_world_try_produce_builder(world, 1, 0, C.byref(accepted)))
    checked(lib.rw_world_step(world, 499))
    factory, population = FactoryState(), TeamPopulation()
    checked(lib.rw_world_get_factory(world, 1, C.byref(factory)))
    checked(lib.rw_world_get_team_population(world, 0, C.byref(population)))
    if (accepted.value, factory.count, population.queued, population.occupied) != (1, 1, 1, 1):
        raise RuntimeError("Builder order mismatch")
    checked(lib.rw_world_step(world, 1))
    producer, move = C.c_uint32(), MoveOrder()
    checked(lib.rw_world_get_producer_id(world, 2, C.byref(producer)))
    checked(lib.rw_world_get_queued_move(world, 2, 1, C.byref(move)))
    if (producer.value, move.target.x, move.target.y) != (1, 301, 420):
        raise RuntimeError("Builder exit order mismatch")
    # 用现有建筑的未完工快照替换目标状态，验证转身、施工结算及后续修复。
    health = HealthState(3999, 4000, build_progress=.99975)
    checked(combat.rw_world_set_health(world, 1, C.byref(health)))
    checked(combat.rw_world_set_paid_build_progress(world, 1, health.build_progress))
    checked(lib.rw_world_set_build_cost(world, 1, 1200))
    checked(lib.rw_world_command_repair(world, 2, 1, 0))
    for _ in range(80):
        checked(lib.rw_world_step(world, 1))
    builder, resources = BuilderState(), TeamBuildState()
    target, cost = C.c_uint32(), C.c_uint32()
    checked(lib.rw_world_get_builder(world, 2, C.byref(builder)))
    checked(lib.rw_world_get_team_build_state(world, 0, C.byref(resources)))
    checked(lib.rw_world_get_build_cost(world, 1, C.byref(cost)))
    checked(lib.rw_world_get_queued_repair_target(world, 2, 0, C.byref(target)))
    checked(combat.rw_world_get_health(world, 1, C.byref(health)))
    if ((target.value, cost.value, builder.warmup, resources.timer, health.build_progress) != (1, 1200, 30, 81, 1)
            or not 3999 < health.health < 4000):
        raise RuntimeError("Builder repair mismatch")
    tiles = (MapTile * (config.map_width * config.map_height))()
    tiles[10 * config.map_height + 7].item.flags = TILE_PRESENT | TILE_RESOURCE
    checked(lib.rw_world_set_map_tiles(world, tiles, len(tiles)))
    checked(lib.rw_world_add_credits(world, 0, 700))
    checked(lib.rw_world_command_build(world, 2, INCOME_EXTRACTOR_115, C.byref(Vec2(210, 150)), 0))
    kind, failure = C.c_uint32(), C.c_int32()
    checked(lib.rw_world_get_queued_build_kind(world, 2, 0, C.byref(kind)))
    checked(lib.rw_world_step(world, 1))
    checked(lib.rw_world_get_build_failure_ms(world, 2, C.byref(failure)))
    checked(lib.rw_world_get_queued_repair_target(world, 2, 0, C.byref(target)))
    checked(lib.rw_world_get_producer_id(world, target.value, C.byref(producer)))
    if (kind.value, failure.value, target.value, producer.value) != (INCOME_EXTRACTOR_115, -9999, 3, 2):
        raise RuntimeError("Extractor placement mismatch")
    for _ in range(1050):
        checked(lib.rw_world_step(world, 1))
    checked(lib.rw_world_add_credits(world, 0, 1400))
    checked(lib.rw_world_try_upgrade(world, 3, 2, 0, C.byref(accepted)))
    checked(lib.rw_world_step(world, 1667))
    checked(lib.rw_world_get_income(world, 3, C.byref(income)))
    checked(combat.rw_world_get_health(world, 3, C.byref(health)))
    if (accepted.value, income.level, health.max_health) != (1, 2, 1000):
        raise RuntimeError("Extractor upgrade mismatch")
    checked(lib.rw_world_add_credits(world, 0, 12000))
    checked(lib.rw_world_try_upgrade(world, 3, 3, 0, C.byref(accepted)))
    checked(lib.rw_world_step(world, 3334))
    checked(lib.rw_world_try_convert_extractor(world, 3, INCOME_EXTRACTOR_OVERCLOCKED, 0, C.byref(accepted)))
    checked(lib.rw_world_get_queued_extractor_kind(world, 3, 0, C.byref(kind)))
    checked(lib.rw_world_step(world, 5000))
    checked(lib.rw_world_get_income(world, 3, C.byref(income)))
    if (accepted.value, kind.value, income.kind) != (1, INCOME_EXTRACTOR_OVERCLOCKED, INCOME_EXTRACTOR_OVERCLOCKED):
        raise RuntimeError("Extractor conversion mismatch")
    checked(lib.rw_world_command_reclaim(world, 2, 3, 0))
    checked(lib.rw_world_get_queued_reclaim_target(world, 2, 0, C.byref(target)))
    # 超频矿机有 1100 生命，预热后每帧回收 1.02，最后一帧才释放名额。
    for _ in range(1109):
        checked(lib.rw_world_step(world, 1))
    if lib.rw_world_count(world) != 3:
        raise RuntimeError("Extractor reclaimed too early")
    checked(lib.rw_world_step(world, 1))
    if (target.value, lib.rw_world_count(world)) != (3, 2):
        raise RuntimeError("Extractor reclaim mismatch")
finally:
    lib.rw_world_destroy(world)
