"""连续受击、修复和致死请求；数值全部由 C 库更新。"""
import ctypes as C
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "bindings/python"))
from rw_combat import DamageFactors, DamageResult, HealthState, TurretMotion, load
from rw_world import UnitState, WorldConfig


def dump(*values):
    data=b"".join(bytes(value) for value in values)
    print(" ".join(f"{v:08x}" for v in struct.unpack("<"+"I"*(len(data)//4),data)))


lib=load(sys.argv[1])
state=HealthState(health=100,max_health=100,shield=10,max_shield=10,build_progress=1)
result=DamageResult()
factors=DamageFactors(2,.5,3)
status=lib.rw_health_damage(C.byref(state),6,C.byref(factors),7,42,C.byref(result))
if status: raise RuntimeError(status)
dump(state,result)
factors.shield_absorption=.25
status=lib.rw_health_repair(C.byref(state),10,C.byref(factors))
if status: raise RuntimeError(status)
dump(state)
status=lib.rw_health_damage(C.byref(state),150,None,0,43,C.byref(result))
if status: raise RuntimeError(status)
dump(state,result)

# 世界拥有状态；读取到的副本不参与下一次计算。
world=C.c_void_p()
config=WorldConfig(2,64,64,20,20,42,0)
if lib.rw_world_create(C.byref(config),C.byref(world)): raise RuntimeError("create")
try:
    for identity in (1,7):
        unit=UnitState(id=identity,radius=1,mass=1)
        unit.motion.y_scale=1
        if lib.rw_world_add(world,C.byref(unit)): raise RuntimeError("add")
    state=HealthState(health=100,max_health=100,shield=10,max_shield=10,build_progress=1)
    factors=DamageFactors(2,.5,3)
    if lib.rw_world_set_health(world,1,C.byref(state)): raise RuntimeError("set health")
    if lib.rw_world_health_damage(world,1,6,C.byref(factors),7,C.byref(result)): raise RuntimeError("damage")
    if lib.rw_world_get_health(world,1,C.byref(state)): raise RuntimeError("get health")
    dump(state,result)
    factors.shield_absorption=.25
    if lib.rw_world_health_repair(world,1,10,C.byref(factors)): raise RuntimeError("repair")
    if lib.rw_world_get_health(world,1,C.byref(state)): raise RuntimeError("get health")
    dump(state)
    if lib.rw_world_collide(world,0,43,1): raise RuntimeError("clock")
    if lib.rw_world_health_damage(world,1,150,None,0,C.byref(result)): raise RuntimeError("damage")
    if lib.rw_world_get_health(world,1,C.byref(state)): raise RuntimeError("get health")
    dump(state,result)
finally:
    lib.rw_world_destroy(world)

turret=TurretMotion(0,4,8,1,2)
remaining=C.c_float()
for target,delta in ((1,.25),(1,.25),(-179,1)):
    status=lib.rw_turret_turn(C.byref(turret),target,delta,C.byref(remaining))
    if status: raise RuntimeError(status)
    dump(turret,remaining)
