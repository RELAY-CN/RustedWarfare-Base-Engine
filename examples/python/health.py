"""连续受击、修复和致死请求；数值全部由 C 库更新。"""
import ctypes as C
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "bindings/python"))
from rw_combat import DamageFactors, DamageResult, HealthState, load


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
