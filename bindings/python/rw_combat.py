"""基础受击/修复 C ABI；不在绑定中实现伤害计算。"""
import ctypes as C
from rw_engine import load as load_engine


class HealthState(C.Structure):
    _fields_ = [(name, C.c_float) for name in (
        "health", "max_health", "shield", "max_shield", "shield_hit", "shield_disabled",
        "health_delta", "build_progress")] + [
        ("last_damage_ms", C.c_int32), ("last_attacker_id", C.c_uint32), ("dead", C.c_uint32)]


class DamageFactors(C.Structure):
    _fields_ = [("shield", C.c_float), ("shield_absorption", C.c_float), ("health", C.c_float)]


class DamageResult(C.Structure):
    _fields_ = [("remaining", C.c_float), ("death_requested", C.c_uint32)]


def load(path):
    lib = load_engine(path)
    for name, layout in (("rw_health_state_size", HealthState),
                         ("rw_damage_factors_size", DamageFactors),
                         ("rw_damage_result_size", DamageResult)):
        size = getattr(lib, name)
        size.argtypes = []
        size.restype = C.c_uint32
        if size() != C.sizeof(layout):
            raise RuntimeError(f"Incompatible health ABI: {name}")
    lib.rw_health_damage.argtypes = [C.POINTER(HealthState), C.c_float, C.POINTER(DamageFactors),
                                     C.c_uint32, C.c_int32, C.POINTER(DamageResult)]
    lib.rw_health_damage.restype = C.c_int32
    lib.rw_health_repair.argtypes = [C.POINTER(HealthState), C.c_float, C.POINTER(DamageFactors)]
    lib.rw_health_repair.restype = C.c_int32
    return lib
