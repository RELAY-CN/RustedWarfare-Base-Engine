"""Deterministic boundary inputs for the local bytecode differential runner."""
import itertools
import struct


def from_bits(value):
    return struct.unpack('<f', struct.pack('<I', value))[0]


def adjacent(value):
    raw = struct.unpack('<I', struct.pack('<f', value))[0]
    if value == 0:
        return [from_bits(0x80000001), -0.0, 0.0, from_bits(1)]
    return [from_bits(raw - 1), from_bits(raw), from_bits(raw + 1)]


def raw_float(rng):
    # 以位模式覆盖指数区间；均匀实数采样几乎永远遇不到 subnormal。
    return from_bits(rng.randrange(0x49742401) | (rng.randrange(2) << 31))


def math_boundaries(rng, samples):
    cases = []
    edges = [from_bits(v | sign) for v in
             (0, 1, 2, 0x007fffff, 0x00800000, 0x00800001, 0x33000000,
              0x3f7fffff, 0x3f800000, 0x3f800001, 0x49742400)
             for sign in (0, 0x80000000)]
    raw = edges + [raw_float(rng) for _ in range(samples)]
    for value in raw:
        for name in ('sin_deg', 'cos_deg', 'abs', 'java_int', 'floor_int'):
            cases.append((name, [value]))
        cases.append(('sqrt', [abs(value)]))
    for i in range(-8192, 8193):
        for value in adjacent(i / (8192 / 360)):
            for name in ('sin_deg', 'cos_deg'):
                cases.append((name, [value]))
    for i in range(1024):
        for ratio in adjacent((i + 0.5) / 1024):
            for xsign, ysign in itertools.product((1, -1), repeat=2):
                cases.append(('atan2', [ysign * ratio, float(xsign)]))
                cases.append(('atan2', [float(ysign), xsign * ratio]))
    for x, y in itertools.product(edges, repeat=2):
        cases.append(('atan2', [y, x]))
        cases.append(('bearing', [0., 0., x, y]))
    for _ in range(samples):
        x, y, step, limit = [raw_float(rng) for _ in range(4)]
        cases.extend([
            ('atan2', [x, y]), ('approach_zero', [x, abs(step)]),
            ('approach', [x, y, abs(step)]),
            ('clamp', [x, min(y, step), max(y, step)]),
            ('angle_delta', [x, y, abs(limit)]),
            ('distance_sq', [x, y, step, limit]),
            ('distance', [x, y, step, limit]),
            ('bearing', [x, y, step, limit]), ('lerp', [x, y, step]),
            ('segments_intersect', [raw_float(rng) for _ in range(8)])])
    for value in [0., 0.01, 90., 100., 180., 360., 720., 1000000.]:
        for x, y in itertools.product(adjacent(value), repeat=2):
            cases.append(('angle_delta', [x, y, 360.]))
    return cases


def motion_boundaries(Motion):
    result = []
    tiny, normal = from_bits(1), from_bits(0x00800000)
    for inertia, strafe in itertools.product((0, 1), repeat=2):
        base = Motion(speed=2, throttle=1, acceleration=0.1, deceleration=0.1,
                      y_scale=1, heading=45, target_heading=-45, inertia=inertia,
                      strafe=strafe, turn_speed=5, turn_acceleration=0.1,
                      vx=0.3, vy=-0.7)
        variations = {
            'speed': [0., -0., tiny, normal, 0.1],
            'throttle': [0., -0., tiny, -tiny, 1., -1.],
            'acceleration': [0., tiny, normal],
            'deceleration': [0., tiny, normal],
            'y_scale': [0., -0., tiny, -tiny, -1., 1.5],
            'vx': [0., -0., tiny, -tiny], 'vy': [0., -0., tiny, -tiny],
            'push_x': adjacent(9.) + adjacent(-9.),
            'push_y': adjacent(9.) + adjacent(-9.),
            'heading': adjacent(180.) + adjacent(-180.) + adjacent(0.01),
            'turn_lock': [0., -0., tiny, -1., 1.],
            'turn_speed': [0., tiny], 'turn_acceleration': [-1., -tiny, -0., 0., tiny]}
        for field, values in variations.items():
            for value in values:
                state = Motion.from_buffer_copy(base)
                setattr(state, field, value)
                result.append((state, 1.))
        for delta in [0., -0., tiny, normal, *adjacent(1.)]:
            result.append((Motion.from_buffer_copy(base), delta))
    # 无速度但保留各类符号零，可暴露条件分支与加法的符号位差异。
    for sx, sy, throttle, push in itertools.product((0., -0.), repeat=4):
        result.append((Motion(x=sx, y=sy, throttle=throttle, push_x=push,
                              y_scale=1), 1.))
    return result


def collision_boundaries(Body):
    result = []
    def pair(x=0., y=0.):
        a = Body(radius=10, mass=3000, id=1, layer=1, mobile=1, orderable=1,
                 last_contact=99, last_contact_tick=-17)
        b = Body(x=x, y=y, radius=10, mass=3000, id=2, layer=1, mobile=1,
                 orderable=1, last_contact=77, last_contact_tick=2147483647)
        return a, b
    # 包括恰好贴合及穿透衰减各段阈值的邻接 binary32。
    for depth in [0., 1 / 0.95, 3 / (0.95 * 0.7),
                  (3 + 3 / 0.7) / (0.95 * 0.7),
                  (3 + (3 + 4 / 0.7) / 0.7) / (0.95 * 0.7)]:
        for x in adjacent(20 - depth + 0.001 if depth else 20.):
            for divisor, delta in itertools.product((0, 1, 2, 2147483647), (0., 0.1, 1., 2.)):
                a, b = pair(x)
                a.push_divisor = divisor
                result.append((a, b, delta, -2147483648))
    masses = [from_bits(1), from_bits(2), from_bits(0x007fffff),
              from_bits(0x00800000), 1e-20, 1., 1e6]
    for ma, mb in itertools.product(masses, repeat=2):
        for age in adjacent(200.):
            a, b = pair(12.)
            a.mass, b.mass, a.formation_age = ma, mb, age
            a.leader_id = b.id
            result.append((a, b, 1., 17))
    for x, y in itertools.product([0., -0., from_bits(1), -from_bits(1)], repeat=2):
        a, b = pair(x, y)
        result.append((a, b, 1., 17))
    for mobile, orderable in ((1, 1), (0, 1), (0, 0)):
        for excluded in (0, 1):
            a, b = pair(12.)
            a.mobile = 0
            b.mobile, b.orderable, b.excluded_id = mobile, orderable, excluded
            if not orderable:
                b.last_contact = b.last_contact_tick = 0
            result.append((a, b, 1., 17))
    return result
