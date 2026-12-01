"""Load static terrain from a TMX byte stream and a local tileset resource root."""
import ctypes as C
from pathlib import Path

Reader = C.CFUNCTYPE(C.c_int32, C.c_void_p, C.c_char_p, C.POINTER(C.c_void_p), C.POINTER(C.c_size_t))


def from_tmx(lib, xml, tilesets, capacity):
    root = Path(tilesets).resolve()
    buffer = None
    errors = []

    @Reader
    def read(context, name, data, size):
        nonlocal buffer
        try:
            path = (root / name.decode("utf8")).resolve()
            if not path.is_relative_to(root): return -1
            raw = path.read_bytes()
            buffer = C.create_string_buffer(raw)
            data[0], size[0] = C.addressof(buffer), len(raw)
            return 0
        except FileNotFoundError:
            return -4
        except Exception as exc:
            errors.append(exc)
            return -1

    fn = lib.rw_world_from_tmx
    fn.argtypes = [C.c_void_p, C.c_size_t, Reader, C.c_void_p, C.c_uint32, C.POINTER(C.c_void_p)]
    fn.restype = C.c_int32
    world = C.c_void_p()
    status = fn(xml, len(xml), read, None, capacity, C.byref(world))
    if errors: raise errors[0]
    if status: raise ValueError(f"rw_world_from_tmx returned {status}")
    return world
