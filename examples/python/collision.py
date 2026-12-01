"""python examples/python/collision.py build/rw_engine.dll"""
import ctypes as C
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "bindings/python"))
from rw_engine import Body, Motion, load

lib = load(sys.argv[1])
motion = Motion(speed=2, y_scale=1, throttle=1, heading=45)
if lib.rw_motion_step(C.byref(motion), 1) != 0:
    raise RuntimeError("motion failed")
a = Body(x=motion.x, y=motion.y, radius=10, mass=3000, id=1, layer=1, mobile=1, orderable=1)
b = Body(x=12, radius=10, mass=3000, id=2, layer=1, mobile=1, orderable=1)
if lib.rw_collision_pair(C.byref(a), C.byref(b), 1, 42) != 1:
    raise RuntimeError("expected collision")
print(" ".join(f"{lib.rw_float_bits(x):08x}" for x in
               [motion.x, motion.y, a.push_x, a.push_y, b.push_x, b.push_y]))
