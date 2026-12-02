"""Compare C world state against the original spatial index and collision dispatcher."""
import argparse
import ctypes as C
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import random
import struct
import subprocess
import sys
import zipfile

from compare_reference import ROOT, bits, compare, hexwords, random_motion, sha, words, write_report
from build import library_path
from rw_world import CollisionState, Motion, UnitFlags as F, UnitState, WorldConfig, load
from rw_terrain import (GridPoint, MoveOrder, MoveStatus, PathRequest, PathTiming, RouteDriver, TerrainState, TileCost, UnitPathOptions,
                        UnitPathState, Vec2, load as load_terrain)


def state_words(values, cls):
    return cls.from_buffer_copy(struct.pack("=" + "I" * len(values), *values))


def scenarios(seed, count, steps, dispatch_only=False):
    rng = random.Random(seed)
    lines, groups = [], []
    for scene in range(count):
        n = (1, 2, 4, 16, 48, 64)[scene % 6]
        cfg = WorldConfig(n + 1, rng.choice([65, 128, 257]), rng.choice([63, 96, 128]),
                          rng.choice([16, 20, 30]), rng.choice([16, 20, 30]),
                          [0, 500, 2147483520, -2147483600][scene % 4],
                          [0, 2147483640, -2147483648][scene % 3])
        lines.append("new " + hexwords(words(cfg)))
        initial = []
        for j in range(n):
            motion = random_motion(rng)
            motion.x = rng.choice([0., 40., 80., 640., -16.]) + rng.uniform(-25, 25)
            motion.y = rng.choice([0., 40., 80.]) + rng.uniform(-25, 25)
            if scene % 3 == 0:
                motion.x, motion.y = 64 + j % 8, 64 + j // 8
            motion.moved = int(j % 4 != 0)
            flags = int(F.MOBILE | F.ORDERABLE | F.CAN_MOVE | F.COLLIDABLE | F.ACTIVE)
            if j % 11 == 7: flags &= ~int(F.MOBILE | F.ORDERABLE | F.CAN_MOVE)
            elif j % 7 == 5: flags &= ~int(F.MOBILE)
            if j % 17 == 8: flags &= ~int(F.CAN_MOVE)
            if j % 13 == 10: flags &= ~int(F.ACTIVE)
            if j % 5 == 0: flags |= F.MOVING
            if scene % 3 != 0:
                flags |= rng.choice([0, 0, 0, F.AIRBORNE, F.SUBMERGED, F.TRANSPORTED, F.DEAD, F.ATTACHED])
            unit = UnitState(motion=motion, radius=rng.choice([0, 5, 10, 15, 50, 80]),
                mass=rng.uniform(1, 10000), formation_age=rng.choice([0, 200, 201]),
                moving_time=rng.choice([0, 1]), id=j + 1, team=rng.choice([-1, 0, 1, 2]),
                excluded_id=j if j % 9 == 0 else 0,
                leader_id=j if j > 0 and j % 3 == 0 and initial[-1].flags & F.ORDERABLE else 0,
                leader_priority=j % 2, push_divisor=rng.choice([0, 1, 2, 5]),
                handles_collision=int(j % 23 == 6), flags=flags,
                spawned_ms=cfg.time_ms, next_query_ms=cfg.time_ms,
                collision_dirty=int(j % 5 != 0))
            initial.append(unit)
        lines.append(f"add {n} " + hexwords([v for u in initial for v in words(u)]))
        lines.append("dump"); groups.append("initial")
        newest = n
        for step in range(steps):
            if step in (3, 9, 17, 33, 61) and n > 1:
                changed = UnitState.from_buffer_copy(initial[0])
                changed.team = (step // 3) % 4 - 1
                changed.motion.x = 64 if step % 2 else 640
                changed.motion.y = 65
                changed.motion.moved = 1
                changed.next_query_ms = -2147483648
                if step == 17: changed.flags |= F.DEAD
                if step == 33: changed.flags |= F.AIRBORNE
                lines.append("set " + hexwords(words(changed)))
            if step == 13 and n > 1:
                lines.append(f"remove {n:08x}")
            if step >= 19 and (step - 19) % 23 == 0:
                if newest > n: lines.append(f"remove {newest:08x}")
                newest += 1
                added = UnitState.from_buffer_copy(initial[0]); added.id = newest
                added.excluded_id = added.leader_id = added.last_contact = 0
                added.motion.x = added.motion.y = 64
                lines.append("add 1 " + hexwords(words(added)))
            delta = rng.choice([0., 0.1, 0.5, 1., 2.])
            if scene % 2 and not dispatch_only:
                lines.append("step " + hexwords([bits(delta)])); groups.append("movement_and_dispatch")
            else:
                time = C.c_int32(cfg.time_ms + step * 17).value
                tick = C.c_int32(cfg.tick + step).value
                lines.append("collide " + hexwords([bits(delta), time, tick])); groups.append("dispatch")
    if not dispatch_only:
        config = WorldConfig(8, 128, 128, 20, 20)
        units = [UnitState(id=identity, radius=10, mass=3000,
            flags=F.MOBILE | F.ORDERABLE | F.CAN_MOVE | F.COLLIDABLE | F.ACTIVE,
            motion=Motion(x=(identity - 1) * 12, speed=2, y_scale=1, throttle=1, heading=45))
            for identity in (1, 2)]
        lines += ["new " + hexwords(words(config)), "add 2 " + hexwords([v for u in units for v in words(u)])]
        lines += ["step 3f800000"] * 120
        groups += ["ffi_example"] * 120
        attached = UnitState.from_buffer_copy(units[0])
        attached.flags |= F.ATTACHED
        attached.motion.x = 1000000
        attached.motion.heading = 0
        attached.motion.push_x = 9
        lines += ["new " + hexwords(words(config)), "add 1 " + hexwords(words(attached)),
                  "step 3f800000", "step 3f800000"]
        groups += ["attached_boundary"] * 2
    return lines, groups


def run_c(lib, lines):
    world = C.c_void_p()
    terrain_enabled = False
    expected, origins = [], []
    def checked(result):
        if result != 0:
            raise RuntimeError(f"C world status {result} at input {line_number}: {line}")
    def snapshot():
        time, tick = C.c_int32(), C.c_int32()
        checked(lib.rw_world_clock(world, C.byref(time), C.byref(tick)))
        count = lib.rw_world_count(world)
        values = [time.value, tick.value, count]
        for ordinal in range(count):
            identity, unit, collision = C.c_uint32(), UnitState(), CollisionState()
            checked(lib.rw_world_id_at(world, ordinal, C.byref(identity)))
            checked(lib.rw_world_get(world, identity, C.byref(unit), C.byref(collision)))
            values += words(unit) + words(collision)
            if terrain_enabled:
                terrain = TerrainState()
                checked(lib.rw_world_get_terrain_state(world, identity, C.byref(terrain)))
                values += words(terrain)
        expected.append(hexwords(values)); origins.append({"input_line": line_number, "step": len(expected)})
    try:
        for line_number, line in enumerate(lines, 1):
            operation, *tokens = line.split()
            if operation == "new":
                terrain_enabled = False
                lib.rw_world_destroy(world); world = C.c_void_p()
                config = state_words([int(t, 16) for t in tokens], WorldConfig)
                checked(lib.rw_world_create(C.byref(config), C.byref(world)))
            elif operation == "add":
                count = int(tokens[0]); values = [int(t, 16) for t in tokens[1:]]
                if len(values) != count * 38: raise ValueError("Invalid add command")
                for i in range(count):
                    unit = state_words(values[i * 38:(i + 1) * 38], UnitState)
                    checked(lib.rw_world_add(world, C.byref(unit)))
            elif operation == "set":
                unit = state_words([int(t, 16) for t in tokens], UnitState)
                checked(lib.rw_world_set(world, C.byref(unit)))
            elif operation == "layer":
                kind, count = map(int, tokens[:2])
                data = b"".join(int(t, 16).to_bytes(4, "little") for t in tokens[2:])
                if len(data) != count * 4: raise ValueError("Invalid layer length")
                cells = (TileCost * count).from_buffer_copy(data)
                checked(lib.rw_world_set_cost_layer(world, kind, cells, count))
                terrain_enabled = True
            elif operation == "terrain":
                v = [int(t, 16) for t in tokens]
                checked(lib.rw_world_set_terrain_state(world, v[0], C.byref(state_words(v[1:], TerrainState))))
            elif operation in ("route", "plan"):
                identity = int(tokens[0])
                target = state_words([int(v,16) for v in tokens[1:3]],Vec2)
                flags,radius = map(int,tokens[3:5])
                plan = operation == "plan"
                options = UnitPathOptions(goal_radius=radius,flags=flags,prefer_clearance=int(tokens[5]) if plan else 0)
                submit = lib.rw_world_plan_unit_path if plan else lib.rw_world_queue_unit_path
                checked(submit(world,identity,target,C.byref(options)))
                values = []
                length, *deltas = tokens[6 if plan else 5:]
                if len(deltas) != int(length): raise ValueError("Invalid route frame count")
                for delta in [None,*deltas]:
                    if delta is not None:
                        checked(lib.rw_world_step(world,struct.unpack(">f",bytes.fromhex(delta))[0]))
                    state, points = UnitPathState(), (Vec2*120)()
                    checked(lib.rw_world_get_unit_path(world,identity,C.byref(state),points,len(points)))
                    values.extend(words(state))
                    if plan:
                        unit, collision = UnitState(), CollisionState()
                        checked(lib.rw_world_get(world,identity,C.byref(unit),C.byref(collision)))
                        values.append(int(bool(unit.flags & F.MOVING)))
                    for p in points[:state.count]: values.extend(words(p))
                expected.append(hexwords(values))
                origins.append({"input_line":line_number,"step":len(expected)})
            elif operation == "follow":
                checked(lib.rw_world_set_route_driver(world,int(tokens[0]),C.byref(RouteDriver(0.6,1,0))))
            elif operation == "move":
                target = state_words([int(v,16) for v in tokens[1:3]],Vec2)
                checked(lib.rw_world_queue_move(world,int(tokens[0]),C.byref(MoveOrder(target,int(tokens[3])))))
            elif operation in ("travel","orders"):
                checked(lib.rw_world_step(world,struct.unpack(">f",bytes.fromhex(tokens[0]))[0]))
                u,c,path,points = UnitState(),CollisionState(),UnitPathState(),(Vec2*120)()
                values = []
                for ordinal in range(lib.rw_world_count(world)):
                    identity = C.c_uint32()
                    checked(lib.rw_world_id_at(world,ordinal,C.byref(identity)))
                    checked(lib.rw_world_get(world,identity,C.byref(u),C.byref(c)))
                    checked(lib.rw_world_get_unit_path(world,identity,C.byref(path),points,len(points)))
                    values.extend(words(u.motion)+[int(bool(u.flags & F.MOVING)),bits(u.formation_age),
                                                   path.count,path.pending,u.last_contact,u.last_contact_tick])
                    if operation == "orders":
                        order = MoveStatus()
                        checked(lib.rw_world_get_move(world,identity,C.byref(order)))
                        values.extend(words(order))
                        values.extend(words(path))
                        for p in points[:path.count]: values.extend(words(p))
                expected.append(hexwords(values))
                origins.append({"input_line":line_number,"step":len(expected)})
            elif operation in ("path", "schedule"):
                kind,x,y,tx,ty,radius = map(int,tokens[:6])
                heading, = struct.unpack(">f",bytes.fromhex(tokens[6]))
                reverse,wide,threshold = map(int,tokens[7:10])
                request = PathRequest(GridPoint(x,y),GridPoint(tx,ty),kind,radius,threshold,
                                      heading,heading == heading,reverse,wide)
                capacity = 2 * config.map_width * config.map_height
                path = (GridPoint * capacity)()
                length = C.c_uint32()
                values = []
                if operation == "schedule":
                    flags,mode,checks = map(int,tokens[10:13])
                    job = C.c_void_p()
                    checked(lib.rw_world_queue_path(world,C.byref(request),flags | int(mode != 0),C.byref(job)))
                    if len(tokens[13:]) != checks: raise ValueError("Invalid frame count")
                    for delta in [None, *tokens[13:]]:
                        if delta is not None:
                            checked(lib.rw_world_step(world,struct.unpack(">f",bytes.fromhex(delta))[0]))
                        timing = PathTiming()
                        checked(lib.rw_path_job_timing(job,C.byref(timing)))
                        values.extend(words(timing))
                        visible = lib.rw_path_job_read(job,path,capacity,C.byref(length))
                        if visible != timing.readable: raise ValueError("Inconsistent C job visibility")
                        if visible:
                            values.extend([length.value, *(v for p in path[:length.value] for v in (p.x,p.y))])
                    lib.rw_path_job_destroy(job)
                else:
                    checked(lib.rw_world_find_path(world,C.byref(request),path,capacity,C.byref(length)))
                    values = [length.value, *(v for p in path[:length.value] for v in (p.x,p.y))]
                expected.append(hexwords(values))
                origins.append({"input_line":line_number,"step":len(expected)})
            elif operation == "trace":
                kind, x, y, tx, ty, budget, clearance, skip = map(int, tokens)
                hit = GridPoint()
                result = lib.rw_world_trace_tiles(world,kind,GridPoint(x,y),GridPoint(tx,ty),
                                                  budget,clearance,skip,0,C.byref(hit))
                if result < 0: checked(result)
                expected.append(hexwords([result,hit.x,hit.y]))
                origins.append({"input_line":line_number,"step":len(expected)})
            elif operation == "remove":
                checked(lib.rw_world_remove(world, int(tokens[0], 16)))
            elif operation in ("step", "collide"):
                values = [int(t, 16) for t in tokens]
                delta = struct.unpack("=f", struct.pack("=I", values[0]))[0]
                if operation == "step": checked(lib.rw_world_step(world, delta))
                else: checked(lib.rw_world_collide(world, delta, C.c_int32(values[1]), C.c_int32(values[2])))
                snapshot()
            elif operation == "dump": snapshot()
            else: raise ValueError(operation)
    finally:
        lib.rw_world_destroy(world)
    return expected, origins


def terrain_scenarios(seed, count, steps):
    rng = random.Random(seed)
    lines, groups = [], []
    for scene in range(count):
        w, h = rng.randrange(6, 21), rng.randrange(5, 16)
        tw, th = rng.choice((10, 16, 20, 30)), rng.choice((10, 16, 20, 30))
        cfg = WorldConfig(1, w, h, tw, th)
        lines.append("new " + hexwords(words(cfg)))
        for kind in range(8):
            cells = [rng.choice((0, 0, 0, 0, 0x000000ff, 0x0000ff00, 0x00ff0000,
                                 0x03020105, 0x04000000)) for _ in range(w*h)]
            lines.append(f"layer {kind} {w*h} " + hexwords(cells))
        unit = UnitState(id=1, mass=100, radius=5, flags=F.MOBILE | F.ORDERABLE | F.CAN_MOVE | F.ACTIVE)
        for step in range(steps):
            if step % 8 == 0:
                # 紧贴格线与地图边界，覆盖斜向、负坐标和越过多个格子的候选位置。
                x, y = rng.randrange(-1,w+1)*tw, rng.randrange(-1,h+1)*th
                unit.motion = Motion(x=x+rng.choice((-0.01,0,0.01,1)), y=y+rng.choice((-0.01,0,0.01,1)),
                                     vx=rng.uniform(-2*tw,2*tw), vy=rng.uniform(-2*th,2*th),
                                     push_x=rng.uniform(-12,12), push_y=rng.uniform(-12,12), y_scale=1)
                command = "add 1 " if step == 0 else "set "
                lines.append(command + hexwords(words(unit)))
                state = TerrainState((scene + step//8) % 8, rng.choice((0,0,0,1.5)), rng.choice((0,2.5)), 0)
                lines.append("terrain " + hexwords([1, *words(state)]))
            lines.append("step " + hexwords([bits(rng.choice((0,0.5,1,2)))]))
            groups.append("terrain_step")
    return lines, groups


def trace_scenarios(seed, count, steps):
    rng = random.Random(seed)
    lines, groups = [], []
    for _ in range(count):
        w, h = rng.randint(5,50), rng.randint(5,50)
        lines.append("new " + hexwords(words(WorldConfig(1,w,h,20,20))))
        for kind in range(8):
            cells = [rng.choice((0,0,0x04000000,0x02010002,0x03000000,0x0000ff00,255)) for _ in range(w*h)]
            lines.append(f"layer {kind} {w*h} " + hexwords(cells))
        for _ in range(steps):
            values = [rng.randrange(8),rng.randrange(-1,w+1),rng.randrange(-1,h+1),
                      rng.randrange(-1,w+1),rng.randrange(-1,h+1),rng.choice((0,0,1,40,80,300)),
                      rng.choice((0,0,1,2,3,4)),rng.randrange(5)]
            lines.append("trace " + " ".join(map(str,values)))
            groups.append("trace")
    return lines, groups


def path_scenarios(seed, count, steps):
    rng = random.Random(seed)
    lines, groups = [], []
    for scene in range(count):
        w,h = rng.randint(8,85),rng.randint(8,70)
        lines.append("new " + hexwords(words(WorldConfig(1,w,h,20,20))))
        for kind in range(8):
            cells = []
            for x in range(w):
                for y in range(h):
                    value = 0x04000000
                    if scene % 3 == 1:
                        value = rng.choice([value]*12 + [0,0x02000028,0x01010000,0xff,0xff00])
                    elif scene % 3 == 2 and x % 6 == 2 and y != (h-2 if x % 12 == 2 else 1):
                        value = 0xff00
                    cells.append(value)
            lines.append(f"layer {kind} {len(cells)} " + hexwords(cells))
        for step in range(steps):
            kind = step % 8
            x,y = rng.randrange(-1,w+1),rng.randrange(-1,h+1)
            tx,ty = (x,y) if step % 23 == 0 else (rng.randrange(w),rng.randrange(h))
            angle = rng.choice([float("nan"),-180,-45,0,45,180,360,719])
            lines.append(f"path {kind} {x} {y} {tx} {ty} {rng.randrange(3)} {bits(angle):08x} "
                         f"{rng.randrange(2)} {rng.randrange(2)} {rng.randrange(4)}")
            groups.append("path")
    return lines, groups


def schedule_scenarios():
    lines, groups = [], []
    for w,h in ((2002,2),(2,2002)):
        lines.append("new " + hexwords(words(WorldConfig(1,w,h,20,20))))
        for kind in range(8):
            lines.append(f"layer {kind} {w*h} " + hexwords([0x04000000]*(w*h)))
        for distance in (0,14,15,49,50,199,200,399,400,999,1000,1999,2000,2100):
            x,y = (distance,1) if w > h else (1,distance)
            for mode in range(3):
                for flags in (0,2,4,6):
                    deltas = [0.25,11.75,0,4,8,26,50,80,20,100,60,500,0]
                    # 长距离用空路径也要区分“未发布”和“已发布零个格点”。
                    kind = int(distance < 200)
                    command = f"schedule {kind} -2 -2 {x} {y} 0 7fc00000 0 0 0 {flags} {mode} {len(deltas)}"
                    lines.append(command + " " + hexwords([bits(d) for d in deltas]))
                    groups.append(("offline","lockstep","replay")[mode])
    return lines, groups


def unit_path_scenarios():
    lines, groups = [], []
    w,h = 166,4
    for tw,th in ((20,20),(17,23)):
        for kind in (0,1,3,5):
            lines.append("new " + hexwords(words(WorldConfig(1,w,h,tw,th))))
            for layer in range(8):
                lines.append(f"layer {layer} {w*h} " + hexwords([0x04000000]*(w*h)))
            u = UnitState(id=1,mass=1,flags=F.MOBILE|F.ORDERABLE|F.ACTIVE|F.CAN_MOVE,
                          motion=Motion(x=1,y=th+1,heading=-30))
            lines += ["add 1 " + hexwords(words(u)), "terrain " + hexwords([1,*words(TerrainState(kind))])]
            for i,dx in enumerate((0,1,0,0,118,119,120,121,150,-3,40000,0)):
                x, y = dx*tw+0.125,th+0.75
                flags = (i % 8)
                radius = int(i % 4 == 1 and dx < 118)
                deltas = [0,1,1000,0,0,1]
                lines.append("route 1 " + hexwords([bits(x),bits(y)]) + f" {flags} {radius} {len(deltas)} " +
                             hexwords([bits(d) for d in deltas]))
                groups.append("unit_route")
    return lines, groups


def plan_scenarios():
    lines, groups = [], []
    w,h = 172,6
    for tw,th in ((20,20),(17,23)):
        for mode in ("open","wall","cost","object_refresh","clearance","building","air"):
            kind = 3 if mode == "air" else 1
            lines.append("new " + hexwords(words(WorldConfig(1,w,h,tw,th))))
            for layer in range(8):
                cells = [0x04000000]*(w*h)
                if mode == "wall": cells[5*h+2] |= 0xff
                if mode == "cost": cells[5*h+2] |= 80
                if mode == "object_refresh": cells[5*h+2] |= 8 << 16
                if mode == "clearance": cells[5*h+2] = 0x02000000
                if mode == "building": cells[2] |= 0xff00
                lines.append(f"layer {layer} {w*h} " + hexwords(cells))
            flags = F.ORDERABLE|F.MOBILE|F.ACTIVE|F.CAN_MOVE
            if mode == "air": flags |= F.AIRBORNE
            sy = 2*th+1
            u = UnitState(id=1,mass=1,flags=flags,motion=Motion(x=1,y=sy,heading=-30))
            lines += ["add 1 " + hexwords(words(u)), "terrain " + hexwords([1,*words(TerrainState(kind))])]
            for i,(x,y,wide) in enumerate(((1,sy,0),(61,sy,0),(100.99,sy,0),(101,sy,0),
                    (2400.75,sy,0),(2421,sy,0),(2461,sy,0),(8*tw+2,sy,1),
                    (8*tw+3.25,sy+1,0),(w*tw+100,sy,1),(-60,-10,0),(40,3*th+0.5,0))):
                # 连续提交，第八条在障碍/净空场景留下未交付请求。
                deltas = [] if i == 7 else [0,500,0,1]
                lines.append("plan 1 " + hexwords([bits(x),bits(y)]) +
                             f" {1 | ((i%2)*2)} 0 {wide} {len(deltas)} " + hexwords([bits(d) for d in deltas]))
                groups.append(mode)
    return lines, groups


def follow_scenarios():
    lines, groups = [], []
    w,h = 140,8
    for wall in (False,True):
        for speed in (1.5,6):
            for inertia in (0,1):
                lines.append("new " + hexwords(words(WorldConfig(2,w,h,20,20))))
                for layer in range(8):
                    cells = [0x04000000]*(w*h)
                    if wall: cells[5*h+2] |= 0xff
                    lines.append(f"layer {layer} {w*h} " + hexwords(cells))
                u = UnitState(id=1,mass=1,radius=7,flags=F.ORDERABLE|F.ACTIVE|F.CAN_MOVE|F.MOBILE|F.COLLIDABLE,
                              motion=Motion(x=11,y=41,speed=speed,turn_speed=3,turn_acceleration=0.5,
                                            y_scale=1,heading=130,push_x=0.375,push_y=-0.5,
                                            acceleration=0.12,deceleration=0.15,inertia=inertia))
                pair = wall and speed == 1.5
                units = words(u)
                if pair:
                    u.id = 2
                    u.motion.x += 10
                    units += words(u)
                lines.append(f"add {1+pair} "+hexwords(units))
                for identity in range(1,2+pair):
                    lines += ["terrain "+hexwords([identity,*words(TerrainState(1))]),
                              f"plan {identity} "+hexwords([bits(2001.25),bits(49.5)])+" 1 0 0 0",
                              f"follow {identity}"]
                    groups.append("initial_route")
                for i in range(240):
                    lines.append("travel "+hexwords([bits((0.5,1,1.25)[i%3])]))
                    groups.append("follow")
    return lines,groups


def order_scenarios():
    lines, groups = [], []
    for wall in (False, True):
        for speed in (0, 1.5, 6):
            w,h = 24,8
            lines.append("new "+hexwords(words(WorldConfig(1,w,h,20,20))))
            for layer in range(8):
                cells = [0x04000000]*(w*h)
                if wall: cells[5*h+2] |= 0xff
                lines.append(f"layer {layer} {w*h} "+hexwords(cells))
            u = UnitState(id=1,mass=1,radius=7,flags=F.ORDERABLE|F.ACTIVE|F.CAN_MOVE|F.MOBILE|F.COLLIDABLE,
                          motion=Motion(x=11,y=41,speed=speed,turn_speed=4,y_scale=1,acceleration=.12,deceleration=.1))
            lines.extend(["add 1 "+hexwords(words(u)),"terrain "+hexwords([1,*words(TerrainState(1))])])
            for x,y in ((17.5,41),(25,41),(248.25,49.5),(32,70)):
                lines.append("move 1 "+hexwords([bits(x),bits(y)])+f" {int(wall)}")
            for i in range(720):
                lines.append("orders "+hexwords([bits((1,0.5,1.25)[i%3])]))
                groups.append("move_wall" if wall else "move_open")
    return lines,groups


def run(args, output, report):
    desktop = args.desktop.resolve() / "game-lib.jar"
    with zipfile.ZipFile(args.hps_zip) as archive:
        matches = [n for n in archive.namelist() if n.endswith("/Server-Core/libs/game-lib.jar")]
        if len(matches) != 1: raise ValueError("Exactly one HPS game-lib.jar required")
        hps = output / "hps-game-lib.jar"; hps.write_bytes(archive.read(matches[0]))
    classes = output / "classes"; classes.mkdir(exist_ok=True)
    subprocess.run(["javac", "-J-Duser.language=en", "-encoding", "UTF-8", "-cp", str(args.asm_jar.resolve()),
        "-d", str(classes), *[str(ROOT / "tests/oracle" / name) for name in
                             ("ReferenceMath.java", "ReferenceUnits.java", "ReferenceWorld.java")]], check=True)
    lib = (load_terrain if args.terrain or args.trace or args.path or args.schedule or args.unit_path or args.plan or args.follow or args.orders else load)(args.library)
    report["library_sha256"] = sha(args.library)
    java = ["java"] + (["-Xint"] if args.java_mode == "interpreted" else [])
    refs = [("desktop", desktop), ("hps", hps)] + ([("apk", args.apk_jar.resolve())] if args.apk_jar else [])
    for name, jar in refs:
        if args.orders:
            lines, groups = order_scenarios()
        elif args.follow:
            lines, groups = follow_scenarios()
        elif args.plan:
            lines, groups = plan_scenarios()
        elif args.unit_path:
            lines, groups = unit_path_scenarios()
        elif args.schedule:
            lines, groups = schedule_scenarios()
        elif args.path:
            lines, groups = path_scenarios(args.seed,args.scenes,args.steps)
        elif args.trace:
            lines, groups = trace_scenarios(args.seed, args.scenes, args.steps)
        elif args.terrain:
            lines, groups = terrain_scenarios(args.seed, args.scenes, args.steps)
        else:
            lines, groups = scenarios(args.seed, args.scenes, args.steps, name == "apk")
        inputs = output / f"{name}-world.txt"; inputs.write_text("\n".join(lines) + "\n", encoding="utf-8")
        expected, origins = run_c(lib, lines)
        (output / f"{name}-expected.out").write_text("\n".join(expected) + "\n", encoding="utf-8")
        report["stage"] = name; write_report(output, report)
        entries = list(map(str, [classes, args.asm_jar.resolve(), jar, desktop, args.desktop.resolve() / "libs/*"]))
        if name == "apk":
            android = output / "android"; android.mkdir(exist_ok=True)
            subprocess.run(["javac", "-J-Duser.language=en", "-encoding", "UTF-8", "-cp", os.pathsep.join(entries),
                "-d", str(android), *[str(p) for p in (ROOT / "tests/oracle/android/graphics").glob("*.java")]], check=True)
            entries.insert(0, str(android))
        cp = os.pathsep.join(entries)
        actual = output / f"{name}.out"
        subprocess.run(java + ["-cp", cp, "ReferenceWorld", str(inputs), str(actual), str(jar), name], check=True)
        result = compare(actual, expected, groups, lines, origins)
        report["references"][name] = {"sha256": sha(jar), **result,
            "compared_state_words": sum(len(line.split()) for line in expected)}
        write_report(output, report)
        print(name, "world snapshots", result["comparisons"], "mismatches", result["mismatches"], flush=True)
    return all(r["mismatches"] == 0 for r in report["references"].values())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--desktop", type=Path, required=True)
    parser.add_argument("--hps-zip", type=Path, required=True)
    parser.add_argument("--asm-jar", type=Path, required=True)
    parser.add_argument("--apk-jar", type=Path, help="APK bytecode: spatial index and dispatcher only; no full order update")
    parser.add_argument("--library", type=Path, default=library_path(ROOT / "build"))
    parser.add_argument("--output", type=Path, default=ROOT / ".local/world-comparison")
    parser.add_argument("--seed", type=int, default=115)
    parser.add_argument("--scenes", type=int, default=24)
    parser.add_argument("--steps", type=int, default=300)
    parser.add_argument("--terrain", action="store_true", help="Compare movement on supplied terrain cost layers")
    parser.add_argument("--trace", action="store_true", help="Compare the desktop/HPS first blocking tile on a line")
    parser.add_argument("--path", action="store_true", help="Compare complete synchronous point-to-point paths")
    parser.add_argument("--schedule", action="store_true", help="Compare path visibility and countdown bits at distance boundaries")
    parser.add_argument("--unit-path", action="store_true", help="Compare the unit's grid path request and waypoint reception")
    parser.add_argument("--plan", action="store_true", help="Compare independent route selection, replanning and waypoint reception")
    parser.add_argument("--follow", action="store_true", help="Compare per-tick driving along preplanned move routes")
    parser.add_argument("--orders", action="store_true", help="Compare queued ordinary move commands from submission through completion")
    parser.add_argument("--java-mode", choices=["mixed", "interpreted"], default="mixed")
    args = parser.parse_args()
    if sum((args.path,args.trace,args.terrain,args.schedule,args.unit_path,args.plan,args.follow,args.orders)) > 1:
        parser.error("choose a single comparison mode")
    if args.trace and (args.apk_jar or args.terrain):
        parser.error("--trace uses the desktop/HPS integer-coordinate method; omit --apk-jar and --terrain")
    if args.scenes < 1 or args.steps < 1: parser.error("Scene and step counts must be positive")
    output = args.output.resolve()
    if output.is_relative_to(ROOT) and not output.is_relative_to(ROOT / ".local"):
        parser.error("Within the repository, --output must be under .local/")
    output.mkdir(parents=True, exist_ok=True)
    report = {"status": "running", "stage": "prepare", "seed": args.seed, "scenes": args.scenes,
              "steps": args.steps, "java_mode": args.java_mode, "terrain": args.terrain, "trace": args.trace,
              "path":args.path, "schedule":args.schedule, "unit_path":args.unit_path, "plan":args.plan,
              "follow":args.follow, "orders":args.orders, "references": {},
              "started_at": datetime.now(timezone.utc).isoformat()}
    write_report(output, report)
    try:
        passed = run(args, output, report)
        report["status"] = "passed" if passed else "failed"; report["stage"] = "complete"
    except BaseException as error:
        report["status"] = "failed"; report["error"] = f"{type(error).__name__}: {error}"
        raise
    finally:
        report["finished_at"] = datetime.now(timezone.utc).isoformat(); write_report(output, report)
    print("World raw-bit comparison", report["status"], "Report:", output / "report.json")
    if not passed: raise SystemExit(1)


if __name__ == "__main__":
    main()
