"""地图代价与单位受阻状态的 C ABI。"""
import ctypes as C

from rw_world import load as load_world


class TileCost(C.Structure):
    _fields_ = [(field, C.c_int8) for field in ("terrain", "building", "object", "clearance")]


class TileInfo(C.Structure):
    _fields_ = [(field, C.c_int32) for field in ("blocked", "blocked_ignoring_buildings", "cost", "clearance")]


class TileProperties(C.Structure):
    _fields_ = [("flags", C.c_uint8), ("cost", C.c_int8)]


class MapTile(C.Structure):
    _fields_ = [(field, TileProperties) for field in ("ground", "item", "override_tile")]


class TerrainState(C.Structure):
    _fields_ = [("movement_type", C.c_int32), ("ignore_time", C.c_float),
                ("blocked_time", C.c_float), ("clear_steps", C.c_int32)]


def load(path):
    lib = load_world(path)
    for name, args in {
        "set_map_tiles": [C.POINTER(MapTile), C.c_uint32],
        "get_cost_layer": [C.c_int32, C.POINTER(TileCost), C.c_uint32],
        "set_cost_layer": [C.c_int32, C.POINTER(TileCost), C.c_uint32],
        "tile_info": [C.c_int32, C.c_int32, C.c_int32, C.POINTER(TileInfo)],
        "set_terrain_state": [C.c_uint32, C.POINTER(TerrainState)],
        "get_terrain_state": [C.c_uint32, C.POINTER(TerrainState)],
    }.items():
        fn = getattr(lib, "rw_world_" + name)
        fn.argtypes = [C.c_void_p, *args]
        fn.restype = C.c_int32
    return lib
