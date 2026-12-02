"""三个单位共用移动目标，在第 60 帧撤销领队命令并查看新队形。"""
import ctypes as C
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "bindings/python"))
from rw_world import CollisionState, Motion, UnitFlags as F, UnitState, WorldConfig
from rw_terrain import FormationState, MoveOrder, PATH_LOCKSTEP, TileCost, Vec2, load


def check(status):
    if status != 0:
        raise RuntimeError(f"World status {status}")


lib = load(sys.argv[1])
world = C.c_void_p()
config = WorldConfig(3, 32, 32, 20, 20)
check(lib.rw_world_create(C.byref(config), C.byref(world)))
try:
    cells = (TileCost * 1024)(*(TileCost(clearance=4) for _ in range(1024)))
    check(lib.rw_world_set_cost_layer(world, 1, cells, len(cells)))
    ids = (C.c_uint32 * 3)(1, 2, 3)
    order = MoveOrder(Vec2(475, 325), PATH_LOCKSTEP)
    for identity in ids:
        motion = Motion(x=100+14*identity, y=120, speed=1.5, y_scale=1,
                        turn_speed=4, acceleration=.12, deceleration=.1)
        unit = UnitState(id=identity, flags=F.ORDERABLE|F.MOBILE|F.CAN_MOVE|F.COLLIDABLE|F.ACTIVE,
                         motion=motion, mass=100, radius=8)
        check(lib.rw_world_add(world, C.byref(unit)))
    check(lib.rw_world_command_move(world, ids, len(ids), C.byref(order), 0))
    queued = MoveOrder()
    check(lib.rw_world_get_queued_move(world,1,0,C.byref(queued)))
    assert bytes(queued) == bytes(order)
    for steps in (60, 90):
        for _ in range(steps):
            check(lib.rw_world_step(world, 1))
        for identity in ids:
            unit, collision, group = UnitState(), CollisionState(), FormationState()
            check(lib.rw_world_get(world, identity, C.byref(unit), C.byref(collision)))
            check(lib.rw_world_get_formation(world, identity, C.byref(group)))
            print(f"{identity} {unit.leader_id} {group.size} "
                  f"{lib.rw_float_bits(unit.motion.x):08x} {lib.rw_float_bits(unit.motion.y):08x}")
        if steps == 60:
            check(lib.rw_world_clear_moves(world, 3))
finally:
    lib.rw_world_destroy(world)
