"""受击、炮塔调度、武器与在途投射物 C ABI。"""
import ctypes as C
from rw_engine import Vec2
from rw_world import load as load_world


class HealthState(C.Structure):
    _fields_ = [(name, C.c_float) for name in (
        "health", "max_health", "shield", "max_shield", "shield_hit", "shield_disabled",
        "health_delta", "build_progress")] + [
        ("last_damage_ms", C.c_int32), ("last_attacker_id", C.c_uint32), ("dead", C.c_uint32)]


class DamageFactors(C.Structure):
    _fields_ = [("shield", C.c_float), ("shield_absorption", C.c_float), ("health", C.c_float)]


class DamageResult(C.Structure):
    _fields_ = [("remaining", C.c_float), ("death_requested", C.c_uint32)]


class TargetState(C.Structure):
    _fields_ = [(name, C.c_uint32) for name in ("attack_target_id", "turret_count", "stored_turret_count")]


class TargetProfile(C.Structure):
    """普通单位目标类别、敌对掩码、武器射程和攻击模式。"""
    _fields_ = [(name, C.c_uint32) for name in ("attack_classes", "target_classes", "hostile_teams", "flags")] + [
        ("attack_range", C.c_float), ("attack_mode", C.c_uint32)]


TARGET_ATTACK_ENABLED = 1
TARGET_SEARCH_ENABLED = 2
TARGET_RANGE_LIMITED = 4
TARGET_UNTARGETABLE = 8
TARGET_TEAM_MASK = 16
ATTACK_ONLY_IN_RANGE = 0
ATTACK_OUT_OF_RANGE = 1
ATTACK_RETURN_FIRE = 2
ATTACK_HOLD_FIRE = 3
ATTACK_GUARD_AREA = 4
ATTACK_AGGRESSIVE = 5


class TurretMotion(C.Structure):
    _fields_ = [(name, C.c_float) for name in (
        "angle", "angular_velocity", "turn_speed", "turn_acceleration", "turn_deceleration")]


class TurretState(C.Structure):
    _fields_ = [("motion", TurretMotion), ("mount_x", C.c_float), ("mount_y", C.c_float)]


class TurretRuntime(C.Structure):
    """参与逐帧转向的炮塔状态。独立炮塔的 linked_turret 为 -1。"""
    _fields_ = [(name, C.c_float) for name in (
        "previous_angle", "lock_timer", "reload_timer", "idle_offset", "aim_x", "aim_y", "aim_tolerance",
        "reload_delay", "recoil_distance", "recoil_out", "recoil_return")] + [
        ("linked_turret", C.c_int32), ("flags", C.c_uint32)]


TURRET_RETURN_TO_IDLE = 1
TURRET_ALIGNED = 2


class WeaponState(C.Structure):
    """每个已调度炮塔对应一个直射武器槽。"""
    _fields_ = [(name, C.c_float) for name in (
        "warmup", "warmup_delay", "warmup_decay", "reload_extra", "barrel_length", "spread",
        "projectile_speed", "projectile_lifetime", "damage")] + [("flags", C.c_uint32)]


WEAPON_ENABLED = 1
WEAPON_CONTINUOUS_WARMUP = 2
WEAPON_ALTERNATE = 4


class CombatStats(C.Structure):
    _fields_ = [("random_counter", C.c_int32), ("damage_dealt", C.c_float), ("kills", C.c_int32),
                ("health_delta_age", C.c_float)]


class ProjectileState(C.Structure):
    """按发射顺序枚举的已提交弹体。"""
    _fields_ = [(name, C.c_uint32) for name in ("source_id", "target_id", "turret_index")] + [
        (name, C.c_float) for name in ("x", "y", "height", "heading", "aim_x", "aim_y", "speed", "lifetime", "age", "damage")]


class ProjectileFlight(C.Structure):
    """弹体独立持有的变速、升降与重选状态。"""
    _fields_ = [(name, C.c_float) for name in (
        "target_speed", "acceleration", "move_height", "peak_height", "vertical_speed", "retarget_radius",
        "retarget_lead")] + [("flags", C.c_uint32)]


FLIGHT_BALLISTIC = 1
FLIGHT_RETARGET = 2
FLIGHT_AT_PEAK = 4


class WeaponAmmo(C.Structure):
    """按目标类别选取的可选弹种。"""
    _fields_ = [("target_classes", C.c_uint32), ("flags", C.c_uint32), ("speed", C.c_float),
                ("lifetime", C.c_float), ("damage", C.c_float), ("flight", ProjectileFlight)]


AMMO_ENABLED = 1
AMMO_FROM_CENTER = 2
AMMO_NO_AIM_OFFSET = 4


class WeaponArea(C.Structure):
    _fields_ = [(name, C.c_float) for name in ("damage", "radius", "minimum_radius", "duration")] + [
        ("flags", C.c_uint32)]


AREA_FRIENDLY_FIRE = 1
AREA_NON_HOSTILE_ONLY = 2
AREA_UNDERWATER = 4
AREA_AIR_AND_GROUND = 8
AREA_EDGE_DISTANCE = 16
AREA_NO_FALLOFF = 32
AREA_DELAYED = 64
AREA_ON_EXPIRY = 128
AREA_GROUND_ONLY = 256
AREA_INSTANT = 512


class ProjectileArea(C.Structure):
    _fields_ = [("definition", WeaponArea), ("remaining", C.c_float), ("exploded", C.c_uint32),
                ("x", C.c_float), ("y", C.c_float), ("height", C.c_float), ("hit_count", C.c_uint32)]


def load(path):
    lib = load_world(path)
    for name, layout in (("rw_health_state_size", HealthState),
                         ("rw_damage_factors_size", DamageFactors),
                         ("rw_damage_result_size", DamageResult),
                         ("rw_target_state_size", TargetState),
                         ("rw_target_profile_size", TargetProfile),
                         ("rw_turret_motion_size", TurretMotion),
                         ("rw_turret_state_size", TurretState),
                         ("rw_turret_runtime_size", TurretRuntime),
                         ("rw_weapon_state_size", WeaponState),
                         ("rw_combat_stats_size", CombatStats),
                         ("rw_projectile_state_size", ProjectileState),
                         ("rw_projectile_flight_size", ProjectileFlight),
                         ("rw_weapon_ammo_size", WeaponAmmo), ("rw_weapon_area_size", WeaponArea),
                         ("rw_projectile_area_size", ProjectileArea)):
        size = getattr(lib, name)
        size.argtypes = []
        size.restype = C.c_uint32
        if size() != C.sizeof(layout):
            raise RuntimeError(f"Incompatible combat ABI: {name}")
    lib.rw_health_damage.argtypes = [C.POINTER(HealthState), C.c_float, C.POINTER(DamageFactors),
                                     C.c_uint32, C.c_int32, C.POINTER(DamageResult)]
    lib.rw_health_damage.restype = C.c_int32
    lib.rw_health_repair.argtypes = [C.POINTER(HealthState), C.c_float, C.POINTER(DamageFactors)]
    lib.rw_health_repair.restype = C.c_int32
    lib.rw_turret_turn.argtypes = [C.POINTER(TurretMotion), C.c_float, C.c_float, C.POINTER(C.c_float)]
    lib.rw_turret_turn.restype = C.c_int32
    lib.rw_world_projectile_count.argtypes = [C.c_void_p]
    lib.rw_world_projectile_count.restype = C.c_uint32
    for name, parameters in {
        "set_health": [C.c_void_p, C.c_uint32, C.POINTER(HealthState)],
        "get_health": [C.c_void_p, C.c_uint32, C.POINTER(HealthState)],
        "health_damage": [C.c_void_p, C.c_uint32, C.c_float, C.POINTER(DamageFactors),
                          C.c_uint32, C.POINTER(DamageResult)],
        "health_repair": [C.c_void_p, C.c_uint32, C.c_float, C.POINTER(DamageFactors)],
        "set_targets": [C.c_void_p, C.c_uint32, C.POINTER(TargetState), C.POINTER(C.c_uint32)],
        "get_targets": [C.c_void_p, C.c_uint32, C.POINTER(TargetState), C.POINTER(C.c_uint32), C.c_uint32],
        "set_target_profile": [C.c_void_p, C.c_uint32, C.POINTER(TargetProfile)],
        "get_target_profile": [C.c_void_p, C.c_uint32, C.POINTER(TargetProfile)],
        "set_target_timer": [C.c_void_p, C.c_uint32, C.c_float],
        "get_target_timer": [C.c_void_p, C.c_uint32, C.POINTER(C.c_float)],
        "set_attack_timer": [C.c_void_p, C.c_uint32, C.c_float],
        "get_attack_timer": [C.c_void_p, C.c_uint32, C.POINTER(C.c_float)],
        "set_turrets": [C.c_void_p, C.c_uint32, C.POINTER(TurretState), C.c_uint32],
        "get_turrets": [C.c_void_p, C.c_uint32, C.POINTER(TurretState), C.c_uint32, C.POINTER(C.c_uint32)],
        "set_turret_runtime": [C.c_void_p, C.c_uint32, C.POINTER(TurretRuntime), C.c_uint32],
        "get_turret_runtime": [C.c_void_p, C.c_uint32, C.POINTER(TurretRuntime), C.c_uint32, C.POINTER(C.c_uint32)],
        "set_weapons": [C.c_void_p, C.c_uint32, C.POINTER(WeaponState), C.c_uint32],
        "get_weapons": [C.c_void_p, C.c_uint32, C.POINTER(WeaponState), C.c_uint32, C.POINTER(C.c_uint32)],
        "set_random_seed": [C.c_void_p, C.c_int32],
        "get_random_seed": [C.c_void_p, C.POINTER(C.c_int32)],
        "set_combat_stats": [C.c_void_p, C.c_uint32, C.POINTER(CombatStats)],
        "get_combat_stats": [C.c_void_p, C.c_uint32, C.POINTER(CombatStats)],
        "projectile_at": [C.c_void_p, C.c_uint32, C.POINTER(ProjectileState)],
        "projectile_ground_at": [C.c_void_p, C.c_uint32, C.POINTER(Vec2)],
        "projectile_flight_at": [C.c_void_p, C.c_uint32, C.POINTER(ProjectileFlight)],
        "set_ammo": [C.c_void_p, C.c_uint32, C.POINTER(WeaponAmmo), C.c_uint32],
        "get_ammo": [C.c_void_p, C.c_uint32, C.POINTER(WeaponAmmo), C.c_uint32, C.POINTER(C.c_uint32)],
        "set_weapon_area": [C.c_void_p, C.c_uint32, C.POINTER(WeaponArea), C.c_uint32],
        "get_weapon_area": [C.c_void_p, C.c_uint32, C.POINTER(WeaponArea), C.c_uint32, C.POINTER(C.c_uint32)],
        "projectile_area_at": [C.c_void_p, C.c_uint32, C.POINTER(ProjectileArea), C.POINTER(C.c_uint32), C.c_uint32],
    }.items():
        function = getattr(lib, "rw_world_" + name)
        function.argtypes, function.restype = parameters, C.c_int32
    return lib
