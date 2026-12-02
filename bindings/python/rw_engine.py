"""Thin ctypes binding: all game calculations remain inside the C library."""
import ctypes as C
from pathlib import Path


class Motion(C.Structure):
    _fields_ = [(name, C.c_float) for name in (
        "x y vx vy push_x push_y heading target_heading angular_velocity throttle "
        "speed acceleration deceleration y_scale turn_speed turn_acceleration turn_lock"
    ).split()] + [(name, C.c_uint32) for name in "reversing inertia strafe moved".split()]


class Body(C.Structure):
    _fields_ = [(name, C.c_float) for name in
                "x y push_x push_y radius mass formation_age moving_time".split()] + [
        ("id", C.c_uint32), ("layer", C.c_int32), ("team", C.c_int32),
        ("excluded_id", C.c_uint32), ("leader_id", C.c_uint32),
        ("leader_priority", C.c_uint32), ("mobile", C.c_uint32),
        ("orderable", C.c_uint32), ("push_divisor", C.c_int32),
        ("handles_collision", C.c_uint32), ("last_contact", C.c_uint32),
        ("last_contact_tick", C.c_int32)]


class Neighbors(C.Structure):
    _fields_ = [("count", C.c_uint32), ("ids", C.c_uint32 * 10), ("scores", C.c_float * 10)]


class Vec2(C.Structure):
    _fields_ = [("x", C.c_float), ("y", C.c_float)]


class DriveInput(C.Structure):
    _fields_ = [("target", Vec2), ("reverse_speed", C.c_float), ("bearing_y_scale", C.c_float),
                ("remaining_nodes", C.c_uint32), ("formation_size", C.c_uint32), ("flags", C.c_uint32)]


def load(path):
    lib = C.CDLL(str(Path(path).resolve()))
    for name in ("rw_abi_version", "rw_motion_size", "rw_body_size"):
        getattr(lib, name).argtypes = []
        getattr(lib, name).restype = C.c_uint32
    if (lib.rw_abi_version(), lib.rw_motion_size(), lib.rw_body_size()) != (1, C.sizeof(Motion), C.sizeof(Body)):
        raise RuntimeError("Incompatible rw_engine ABI")
    for name in ("sin_deg", "cos_deg", "sqrt", "abs"):
        getattr(lib, "rw_" + name).argtypes = [C.c_float]
        getattr(lib, "rw_" + name).restype = C.c_float
    for count, names in [(2, "atan2 approach_zero"), (3, "approach clamp angle_delta lerp"),
                         (4, "distance_sq distance bearing")]:
        for name in names.split():
            getattr(lib, "rw_" + name).argtypes = [C.c_float] * count
            getattr(lib, "rw_" + name).restype = C.c_float
    for name in ("java_int", "floor_int"):
        getattr(lib, "rw_" + name).argtypes = [C.c_float]
        getattr(lib, "rw_" + name).restype = C.c_int32
    lib.rw_float_bits.argtypes, lib.rw_float_bits.restype = [C.c_float], C.c_uint32
    lib.rw_float_from_bits.argtypes, lib.rw_float_from_bits.restype = [C.c_uint32], C.c_float
    lib.rw_check_float_environment.argtypes = []
    lib.rw_check_float_environment.restype = C.c_int32
    lib.rw_motion_step.argtypes = [C.POINTER(Motion), C.c_float]
    lib.rw_motion_step.restype = C.c_int32
    lib.rw_motion_turn.argtypes = [C.POINTER(Motion), C.c_float, C.c_float, C.c_uint32,
                                 C.c_uint32, C.POINTER(C.c_float), C.POINTER(C.c_uint32)]
    lib.rw_motion_turn.restype = C.c_int32
    lib.rw_motion_drive.argtypes = [C.POINTER(Motion), C.POINTER(DriveInput), C.c_float, C.POINTER(C.c_uint32)]
    lib.rw_motion_drive.restype = C.c_int32
    lib.rw_collision_pair.argtypes = [C.POINTER(Body), C.POINTER(Body), C.c_float, C.c_int32]
    lib.rw_collision_pair.restype = C.c_int32
    lib.rw_collision_collect.argtypes = [C.POINTER(Neighbors), C.POINTER(Body),
                                       C.POINTER(Body), C.POINTER(Neighbors)]
    lib.rw_collision_collect.restype = C.c_int32
    lib.rw_segments_intersect.argtypes = [Vec2] * 4
    lib.rw_segments_intersect.restype = C.c_int32
    if lib.rw_check_float_environment() != 0:
        raise RuntimeError("Round-to-nearest with gradual underflow required")
    return lib
