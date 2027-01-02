"""地图代价与单位受阻状态的 C ABI。"""
import ctypes as C

from rw_world import load as load_world
from rw_engine import Vec2


class TileCost(C.Structure):
    _fields_ = [(field, C.c_int8) for field in ("terrain", "building", "object", "clearance")]


class TileInfo(C.Structure):
    _fields_ = [(field, C.c_int32) for field in ("blocked", "blocked_ignoring_buildings", "cost", "clearance")]


class TileProperties(C.Structure):
    _fields_ = [("flags", C.c_uint8), ("cost", C.c_int8)]


class MapTile(C.Structure):
    _fields_ = [(field, TileProperties) for field in ("ground", "item", "override_tile")]


class TileRect(C.Structure):
    _fields_ = [(field, C.c_int16) for field in ("left", "top", "right", "bottom")]


class Footprint(C.Structure):
    _fields_ = [("kind", C.c_int32), ("anchor_x", C.c_float), ("anchor_y", C.c_float),
                ("movement", TileRect), ("placement", TileRect)]


class GridPoint(C.Structure):
    _fields_ = [("x", C.c_int32), ("y", C.c_int32)]


class PathRequest(C.Structure):
    _fields_ = [("start", GridPoint), ("end", GridPoint), ("movement_type", C.c_int32),
                ("goal_radius", C.c_int32), ("clearance_threshold", C.c_int32),
                ("heading", C.c_float), ("has_heading", C.c_uint32),
                ("allow_reverse", C.c_uint32), ("prefer_clearance", C.c_uint32)]


class TerrainState(C.Structure):
    _fields_ = [("movement_type", C.c_int32), ("ignore_time", C.c_float),
                ("blocked_time", C.c_float), ("clear_steps", C.c_int32)]

MOVE_NONE, MOVE_LAND, MOVE_BUILDING, MOVE_AIR, MOVE_WATER, MOVE_HOVER, MOVE_OVER_CLIFF, MOVE_OVER_CLIFF_WATER = range(8)
TILE_PRESENT, TILE_RESOURCE = 1, 64
PATH_LOCKSTEP, PATH_LOW_PRIORITY, PATH_URGENT_REFRESH = 1, 2, 4
COMMAND_APPEND, COMMAND_MERGE_TAIL, COMMAND_LOOSE = 1, 2, 4


class PathTiming(C.Structure):
    _fields_ = [("initial", C.c_float), ("remaining", C.c_float),
                ("released", C.c_uint32), ("readable", C.c_uint32)]

class UnitPathOptions(C.Structure):
    _fields_ = [("goal_radius", C.c_int32), ("clearance_threshold", C.c_int32),
                ("allow_reverse", C.c_uint32), ("prefer_clearance", C.c_uint32), ("flags", C.c_uint32)]


class UnitPathState(C.Structure):
    _fields_ = [("target", Vec2), ("pending", C.c_uint32), ("truncated", C.c_uint32),
                ("count", C.c_uint32), ("single_node_count", C.c_int32)]


class RouteDriver(C.Structure):
    _fields_ = [("reverse_speed",C.c_float),("bearing_y_scale",C.c_float),("align_first",C.c_uint32)]

class MoveOrder(C.Structure):
    _fields_ = [("target",Vec2),("path_flags",C.c_uint32)]

class MoveStatus(C.Structure):
    _fields_ = [("target",Vec2),("count",C.c_uint32),("elapsed",C.c_float),
                ("near_time",C.c_float),("replan_delay",C.c_float)]


class FormationState(C.Structure):
    _fields_ = [("group_id", C.c_uint32), ("preferred_leader", C.c_uint32), ("slot_pending", C.c_uint32),
                ("size", C.c_int32), ("updated_ms", C.c_int32), ("offset", Vec2),
                ("direction", C.c_float), ("distance_sq", C.c_float),
                ("follow_lag", C.c_float), ("follow_idle", C.c_float), ("last_node_age", C.c_float)]


def load(path):
    lib = load_world(path)
    for name, args in {
        "prepare_path": [C.c_int32, C.c_uint32],
        "queue_path": [C.POINTER(PathRequest), C.c_uint32, C.POINTER(C.c_void_p)],
        "queue_unit_path": [C.c_uint32, Vec2, C.POINTER(UnitPathOptions)],
        "plan_unit_path": [C.c_uint32, Vec2, C.POINTER(UnitPathOptions)],
        "set_route_driver": [C.c_uint32, C.POINTER(RouteDriver)],
        "queue_move": [C.c_uint32, C.POINTER(MoveOrder)],
        "command_move": [C.POINTER(C.c_uint32), C.c_uint32, C.POINTER(MoveOrder), C.c_uint32],
        "get_queued_move": [C.c_uint32, C.c_uint32, C.POINTER(MoveOrder)],
        "clear_moves": [C.c_uint32],
        "get_move": [C.c_uint32, C.POINTER(MoveStatus)],
        "form_moves": [C.POINTER(C.c_uint32), C.c_uint32, C.c_uint32],
        "get_formation": [C.c_uint32, C.POINTER(FormationState)],
        "get_unit_path": [C.c_uint32, C.POINTER(UnitPathState), C.POINTER(Vec2), C.c_uint32],
        "find_path": [C.POINTER(PathRequest), C.POINTER(GridPoint), C.c_uint32, C.POINTER(C.c_uint32)],
        "trace_tiles": [C.c_int32, GridPoint, GridPoint, C.c_int32, C.c_int32, C.c_int32,
                        C.c_uint32, C.POINTER(GridPoint)],
        "rebuild_occupancy": [],
        "rebuild_buildings": [],
        "building_changed": [C.c_uint32],
        "set_footprint": [C.c_uint32, C.POINTER(Footprint)],
        "set_map_tiles": [C.POINTER(MapTile), C.c_uint32],
        "get_cost_layer": [C.c_int32, C.POINTER(TileCost), C.c_uint32],
        "get_groups": [C.c_int32, C.POINTER(C.c_int16), C.c_uint32],
        "set_cost_layer": [C.c_int32, C.POINTER(TileCost), C.c_uint32],
        "tile_info": [C.c_int32, C.c_int32, C.c_int32, C.POINTER(TileInfo)],
        "set_terrain_state": [C.c_uint32, C.POINTER(TerrainState)],
        "get_terrain_state": [C.c_uint32, C.POINTER(TerrainState)],
    }.items():
        fn = getattr(lib, "rw_world_" + name)
        fn.argtypes = [C.c_void_p, *args]
        fn.restype = C.c_int32
    lib.rw_path_job_read.argtypes = [C.c_void_p, C.POINTER(GridPoint), C.c_uint32, C.POINTER(C.c_uint32)]
    lib.rw_path_job_read.restype = C.c_int32
    lib.rw_path_job_timing.argtypes = [C.c_void_p, C.POINTER(PathTiming)]
    lib.rw_path_job_timing.restype = C.c_int32
    lib.rw_path_job_destroy.argtypes = [C.c_void_p]
    lib.rw_path_job_destroy.restype = None
    return lib
