"""World ABI; ordering, spatial indexing and simulation run in C."""
import ctypes as C
from enum import IntFlag

from rw_engine import Motion, Neighbors, Vec2, load as load_engine


class UnitFlags(IntFlag):
    MOBILE = 1 << 0
    ORDERABLE = 1 << 1
    CAN_MOVE = 1 << 2
    COLLIDABLE = 1 << 3
    AIRBORNE = 1 << 4
    SUBMERGED = 1 << 5
    TRANSPORTED = 1 << 6
    DEAD = 1 << 7
    MOVING = 1 << 8
    ATTACHED = 1 << 9
    ACTIVE = 1 << 10
    REFRESH_POSITION = 1 << 11
    AUTO_TARGET = 1 << 12
    BUILDER = 1 << 13


class WorldConfig(C.Structure):
    _fields_ = [("capacity", C.c_uint32)] + [
        (name, C.c_int32) for name in
        "map_width map_height tile_width tile_height time_ms tick".split()]


class TeamEconomy(C.Structure):
    """实际与预计余额保留双精度，普通玩家的收入难度为零。"""
    _fields_ = [("credits", C.c_double), ("pending_credits", C.c_double),
                ("pending_ticks", C.c_int32), ("ai_difficulty", C.c_int32)]


class IncomeState(C.Structure):
    _fields_ = [("kind", C.c_uint32), ("level", C.c_uint32), ("timer", C.c_float)]


class UpgradeState(C.Structure):
    """目标等级、工厂进度和队首进度，目标等级为零表示空队列。"""
    _fields_ = [("target_level", C.c_uint32), ("progress", C.c_float), ("item_progress", C.c_float)]


class FactoryState(C.Structure):
    """生产队列、当前进度与出厂集结点。"""
    _fields_ = [("count", C.c_uint32), ("progress", C.c_float), ("item_progress", C.c_float),
                ("has_rally", C.c_uint32), ("rally", Vec2)]


class TeamPopulation(C.Structure):
    """生产上限与占用名额，排队中的单位计入 occupied。"""
    _fields_ = [("limit", C.c_uint32), ("occupied", C.c_uint32), ("queued", C.c_uint32)]


class BuilderState(C.Structure):
    """预热、工作姿态、持续工作位与上次施工的欠费结果。"""
    _fields_ = [("warmup", C.c_float), ("working", C.c_uint32), ("sustaining", C.c_uint32),
                ("waiting_for_credits", C.c_uint32)]


class TeamBuildState(C.Structure):
    """同队共享的资源短缺缓存和清理计时。"""
    _fields_ = [("timer", C.c_float), ("credits_short", C.c_uint32)]


INCOME_NONE, INCOME_EXTRACTOR, INCOME_FABRICATOR, INCOME_COMMAND_CENTER = range(4)
INCOME_EXTRACTOR_115, INCOME_FABRICATOR_115 = 4, 5
INCOME_EXTRACTOR_OVERCLOCKED, INCOME_EXTRACTOR_REINFORCED = 6, 7


class UnitState(C.Structure):
    _fields_ = [("motion", Motion)] + [(name, C.c_float) for name in
        "radius mass formation_age moving_time".split()] + [
        ("id", C.c_uint32), ("team", C.c_int32), ("excluded_id", C.c_uint32),
        ("leader_id", C.c_uint32), ("leader_priority", C.c_uint32),
        ("push_divisor", C.c_int32), ("handles_collision", C.c_uint32),
        ("last_contact", C.c_uint32), ("last_contact_tick", C.c_int32),
        ("flags", C.c_uint32), ("spawned_ms", C.c_int32),
        ("next_query_ms", C.c_int32), ("collision_dirty", C.c_uint32)]


class CollisionState(C.Structure):
    _fields_ = [("neighbors", Neighbors)] + [
        (name, C.c_int32) for name in "layer cell_x cell_y cell_team".split()]


def load(path):
    lib = load_engine(path)
    for name, state in [("rw_unit_state_size", UnitState),
                        ("rw_team_economy_size", TeamEconomy), ("rw_income_state_size", IncomeState),
                        ("rw_upgrade_state_size", UpgradeState),
                        ("rw_factory_state_size", FactoryState), ("rw_team_population_size", TeamPopulation),
                        ("rw_builder_state_size", BuilderState), ("rw_team_build_state_size", TeamBuildState),
                        ("rw_collision_state_size", CollisionState)]:
        function = getattr(lib, name)
        function.argtypes, function.restype = [], C.c_uint32
        if function() != C.sizeof(state):
            raise RuntimeError(f"Incompatible {state.__name__} ABI")
    signatures = {
        "create": [C.POINTER(WorldConfig), C.POINTER(C.c_void_p)],
        "destroy": [C.c_void_p],
        "add": [C.c_void_p, C.POINTER(UnitState)],
        "set": [C.c_void_p, C.POINTER(UnitState)],
        "get": [C.c_void_p, C.c_uint32, C.POINTER(UnitState), C.POINTER(CollisionState)],
        "remove": [C.c_void_p, C.c_uint32], "count": [C.c_void_p],
        "id_at": [C.c_void_p, C.c_uint32, C.POINTER(C.c_uint32)],
        "clock": [C.c_void_p, C.POINTER(C.c_int32), C.POINTER(C.c_int32)],
        "set_team_economy": [C.c_void_p, C.c_int32, C.POINTER(TeamEconomy)],
        "get_team_economy": [C.c_void_p, C.c_int32, C.POINTER(TeamEconomy)],
        "set_income_multiplier": [C.c_void_p, C.c_float],
        "get_income_multiplier": [C.c_void_p, C.POINTER(C.c_float)],
        "set_income": [C.c_void_p, C.c_uint32, C.POINTER(IncomeState)],
        "get_income": [C.c_void_p, C.c_uint32, C.POINTER(IncomeState)],
        "try_upgrade": [C.c_void_p, C.c_uint32, C.c_uint32, C.c_uint32, C.POINTER(C.c_uint32)],
        "get_upgrade": [C.c_void_p, C.c_uint32, C.POINTER(UpgradeState)],
        "try_convert_extractor": [C.c_void_p, C.c_uint32, C.c_uint32, C.c_uint32, C.POINTER(C.c_uint32)],
        "get_queued_extractor_kind": [C.c_void_p, C.c_uint32, C.c_uint32, C.POINTER(C.c_uint32)],
        "set_team_unit_limit": [C.c_void_p, C.c_int32, C.c_uint32],
        "get_team_population": [C.c_void_p, C.c_int32, C.POINTER(TeamPopulation)],
        "try_produce_builder": [C.c_void_p, C.c_uint32, C.c_uint32, C.POINTER(C.c_uint32)],
        "set_rally": [C.c_void_p, C.c_uint32, C.POINTER(Vec2)],
        "get_factory": [C.c_void_p, C.c_uint32, C.POINTER(FactoryState)],
        "get_producer_id": [C.c_void_p, C.c_uint32, C.POINTER(C.c_uint32)],
        "command_repair": [C.c_void_p, C.c_uint32, C.c_uint32, C.c_uint32],
        "get_queued_repair_target": [C.c_void_p, C.c_uint32, C.c_uint32, C.POINTER(C.c_uint32)],
        "command_reclaim": [C.c_void_p, C.c_uint32, C.c_uint32, C.c_uint32],
        "get_queued_reclaim_target": [C.c_void_p, C.c_uint32, C.c_uint32, C.POINTER(C.c_uint32)],
        "get_builder": [C.c_void_p, C.c_uint32, C.POINTER(BuilderState)],
        "set_build_cost": [C.c_void_p, C.c_uint32, C.c_uint32],
        "get_build_cost": [C.c_void_p, C.c_uint32, C.POINTER(C.c_uint32)],
        "get_team_build_state": [C.c_void_p, C.c_int32, C.POINTER(TeamBuildState)],
        "command_build": [C.c_void_p, C.c_uint32, C.c_uint32, C.POINTER(Vec2), C.c_uint32],
        "get_queued_build_kind": [C.c_void_p, C.c_uint32, C.c_uint32, C.POINTER(C.c_uint32)],
        "get_build_failure_ms": [C.c_void_p, C.c_uint32, C.POINTER(C.c_int32)],
        "add_credits": [C.c_void_p, C.c_int32, C.c_float],
        "try_spend_credits": [C.c_void_p, C.c_int32, C.c_double, C.POINTER(C.c_uint32)],
        "collide": [C.c_void_p, C.c_float, C.c_int32, C.c_int32],
        "step": [C.c_void_p, C.c_float],
    }
    for name, parameters in signatures.items():
        function = getattr(lib, "rw_world_" + name)
        function.argtypes = parameters
        function.restype = None if name == "destroy" else C.c_uint32 if name == "count" else C.c_int32
    lib.rw_world_state_hash_version.argtypes = []
    lib.rw_world_state_hash_version.restype = C.c_uint32
    lib.rw_world_state_hash.argtypes = [C.c_void_p, C.POINTER(C.c_uint32), C.POINTER(C.c_uint32)]
    lib.rw_world_state_hash.restype = C.c_int32
    return lib
