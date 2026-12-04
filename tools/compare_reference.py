"""Run local reference bytecode and compare raw binary32 state with the C ABI."""
import argparse
import ctypes as C
import hashlib
import json
import os
from pathlib import Path
import random
import struct
import subprocess
import sys
import zipfile
from collections import Counter
from datetime import datetime, timezone

from reference_cases import math_boundaries, motion_boundaries, collision_boundaries

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "bindings/python"))
from rw_engine import Body, DriveInput, Motion, Neighbors, Vec2, load
from build import library_path


def f32(value):
    return struct.unpack("<f", struct.pack("<f", value))[0]


def bits(value):
    return struct.unpack("<I", struct.pack("<f", value))[0]


def words(state):
    return list(struct.unpack("=" + "I" * (C.sizeof(state) // 4), bytes(state)))


def hexwords(values):
    return " ".join(f"{v & 0xffffffff:08x}" for v in values)


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def math_cases(rng, samples):
    cases = []
    edge = [0.0, -0.0, 1, -1, 180, -180, 360, -360, 0.01, -0.01,
            1e-30, -1e-30, 1e6, -1e6]
    # 枚举整个角度表与 atan 比例，额外检查索引边界附近的取整。
    angles = [f32(i * 360 / 8192) for i in range(-8192,8193)]
    for name in ("sin_deg", "cos_deg"):
        for value in edge + angles + [rng.uniform(-1e6,1e6) for _ in range(samples)]:
            cases.append((name, [f32(value)]))
    for name, count in [("sqrt",1),("abs",1),("atan2",2),("approach_zero",2),
                        ("approach",3),("clamp",3),("angle_delta",3),
                        ("distance_sq",4),("distance",4),("bearing",4),("lerp",3),
                        ("java_int",1),("floor_int",1)]:
        for i in range(samples):
            values = [f32(rng.uniform(-10000,10000)) for _ in range(count)]
            if i < len(edge): values = [f32(edge[i])] * count
            if name == "sqrt": values[0] = abs(values[0])
            if name in ("approach_zero", "approach", "angle_delta"): values[-1] = abs(values[-1])
            if name == "clamp": values[1:] = sorted(values[1:])
            if name == "lerp": values[2] = f32(rng.uniform(-1,2))
            cases.append((name, values))
    for i in range(1025):
        for xsign,ysign in [(1,1),(1,-1),(-1,1),(-1,-1)]:
            cases.append(("atan2",[f32(ysign * i / 1024), float(xsign)]))
            cases.append(("atan2",[float(ysign),f32(xsign * i / 1024)]))
    segments = [[0,0,2,2,0,2,2,0], [0,0,2,2,0,0,2,2],
                [0,0,1,0,1,0,2,1], [0,0,0,0,0,0,1,1],
                [0,0,1,0,0,1,1,1]]
    for _ in range(samples):
        segments.append([f32(rng.uniform(-1e4,1e4)) for _ in range(8)])
    cases.extend(("segments_intersect", values) for values in segments)
    return cases


def random_motion(rng):
    return Motion(x=rng.uniform(-1000,1000),y=rng.uniform(-1000,1000),
        vx=rng.uniform(-10,10),vy=rng.uniform(-10,10),
        push_x=rng.uniform(-20,20),push_y=rng.uniform(-20,20),
        heading=rng.uniform(-180,180),target_heading=rng.uniform(-180,180),
        angular_velocity=rng.uniform(-5,5),throttle=rng.choice([0,0,1,-1,0.3]),
        speed=rng.uniform(0.1,10),acceleration=rng.uniform(0,3),deceleration=rng.uniform(0,3),
        y_scale=rng.choice([1,0.5,1.5]),turn_speed=rng.uniform(0,10),
        turn_acceleration=rng.choice([-2.5,-1,0,0.1,1,3]),turn_lock=rng.choice([0,0,3]),
        reversing=rng.randrange(2),inertia=rng.randrange(2),strafe=rng.randrange(2))


def random_body(rng, identity):
    return Body(x=rng.uniform(-30,30),y=rng.uniform(-30,30),
        push_x=rng.uniform(-3,3),push_y=rng.uniform(-3,3),
        radius=rng.choice([-5,0,1,5,10,20,50]),mass=rng.uniform(1,10000),
        formation_age=rng.choice([0,199,200,201,300]),moving_time=rng.choice([0,1]),
        id=identity,layer=rng.choice([1,1,1,2,-1]),team=rng.randrange(2),
        leader_id=rng.choice([0,0,1,2,99]),leader_priority=rng.randrange(2),
        mobile=1,orderable=1,push_divisor=rng.choice([0,0,1,2,5,50]),
        handles_collision=int(rng.random()<0.05))


def unit_cases(lib, rng, samples, apk, trajectory_steps):
    lines, expected, groups, origins = [], [], [], []
    def emit(values, group, step=0):
        expected.append(hexwords(values)); groups.append(group)
        origins.append({"input_line": len(lines), "step": step})
    def require(result, step=0):
        if result < 0:
            raise RuntimeError(json.dumps({"c_status": result, "input": lines[-1], "step": step}))
    def restrict_orders(s):
        if apk:
            # APK 的订单处理内联于更新：仅选取不会改变宿主输入的无订单状态。
            s.reversing = 0
            if s.inertia:
                s.throttle = 0
            else:
                s.acceleration = s.deceleration = 0
    moves = [(random_motion(rng), f32(rng.choice([0,0.1,0.5,1,2])),
              trajectory_steps if i < 10 else 1) for i in range(samples)]
    moves += [(s, d, 4) for s, d in motion_boundaries(Motion)]
    for s, delta, steps in moves:
        restrict_orders(s)
        lines.append("move " + hexwords(words(s)) + f" {bits(delta):08x} {steps}")
        for step in range(steps):
            result = lib.rw_motion_step(C.byref(s),delta)
            require(result, step)
            emit(words(s),"move_no_orders" if apk else "move", step)
    turns = [(random_motion(rng), f32(rng.choice([0,0.1,0.5,1,2])),
              f32(rng.uniform(-720,720)), rng.randrange(2), rng.randrange(2),
              trajectory_steps if i < 10 else 1) for i in range(samples)]
    turns += [(Motion.from_buffer_copy(s), d, target, reverse, 1, 4) for s, d in motion_boundaries(Motion)
              for target in [0., 0.01, 100., 180., -180.] for reverse in [0, 1]]
    for s, delta, target, reverse, large, steps in turns:
        lines.append("turn " + hexwords(words(s)) + f" {bits(delta):08x} {steps} {bits(target):08x} {reverse} {large}")
        for step in range(steps):
            remaining=C.c_float(); changed=C.c_uint32()
            result=lib.rw_motion_turn(C.byref(s),target,delta,reverse,large,C.byref(remaining),C.byref(changed))
            require(result, step)
            emit(words(s)+[bits(remaining.value),changed.value],"turn", step)
    pairs = []
    for i in range(samples*3):
        a=random_body(rng,1); b=random_body(rng,2)
        if i % 4 == 0: b.mobile=0
        if i % 8 == 0: b.orderable=0; a.leader_id=0
        if not b.orderable: b.leader_id=0
        a.excluded_id = 2 if i % 19 == 0 else 0
        b.excluded_id = 1 if i % 23 == 0 else 0
        if i % 11 == 0: a.x=b.x=0; a.y=b.y=0; a.push_x=b.push_x=a.push_y=b.push_y=0
        if i % 13 == 0:
            a.x=a.y=a.push_x=a.push_y=b.y=b.push_x=b.push_y=0
            a.radius=b.radius=10; b.x=20
        delta=f32(rng.choice([0,0.1,0.5,1,2])); tick=17
        a.last_contact, a.last_contact_tick = 99, -17
        if b.orderable:
            b.last_contact, b.last_contact_tick = 77, 2147483647
        pairs.append((a, b, delta, tick))
    pairs += collision_boundaries(Body)
    for a, b, delta, tick in pairs:
        lines.append("pair " + hexwords(words(a)+words(b)) + f" {bits(delta):08x} {tick}")
        result=lib.rw_collision_pair(C.byref(a),C.byref(b),delta,tick)
        require(result)
        emit([bits(a.push_x),bits(a.push_y),a.last_contact,a.last_contact_tick,
              bits(b.push_x),bits(b.push_y),b.last_contact,b.last_contact_tick],"pair")
    for i in range(max(50,samples//10)):
        a=random_body(rng,1); a.leader_id=0; a.layer=1
        neighbors=Neighbors(); bodies=[]
        for identity in range(2,32):
            b=random_body(rng,identity); b.leader_id=0; b.layer=1
            bodies.extend(words(b))
            result=lib.rw_collision_collect(C.byref(neighbors),C.byref(a),C.byref(b),None)
            if result<0: raise RuntimeError(f"collect status {result}; a={words(a)}; b={words(b)}")
        lines.append("collect 30 " + hexwords(words(a)+bodies))
        emit(words(neighbors),"collect")
    for count in (2, 4, 8, 16):
        bodies, motions = [], []
        for i in range(count):
            b, m = random_body(rng,i+1), random_motion(rng)
            b.layer=1; b.excluded_id = i if i % 4 == 0 else 0
            b.radius=10; b.last_contact=99; b.last_contact_tick=-17
            m.x, m.y, m.push_x, m.push_y = b.x, b.y, b.push_x, b.push_y
            m.speed=1
            restrict_orders(m)
            bodies.append(b); motions.append(m)
        lists = [Neighbors() for _ in bodies]
        delta, tick = f32(0.5), 2147483640
        initial = [value for b, m in zip(bodies,motions) for value in words(b)+words(m)]
        lines.append(f"scene {count} {trajectory_steps} {bits(delta):08x} {tick} " + hexwords(initial))
        by_id = {b.id: b for b in bodies}
        for step in range(trajectory_steps):
            for neighbors in lists: neighbors.count = 0
            for i, a in enumerate(bodies):
                for j, b in enumerate(bodies):
                    if i != j:
                        require(lib.rw_collision_collect(C.byref(lists[i]),C.byref(a),C.byref(b),C.byref(lists[j])),step)
            for a, neighbors in zip(bodies,lists):
                for j in range(neighbors.count):
                    b = by_id[neighbors.ids[j]]
                    require(lib.rw_collision_pair(C.byref(a),C.byref(b),delta,C.c_int32(tick+step).value),step)
            state = []
            for b, m, neighbors in zip(bodies,motions,lists):
                # 在限幅消费之前记录偏移，避免两种错误值都被 clamp 成同一位置。
                state += [bits(b.push_x),bits(b.push_y),b.last_contact,b.last_contact_tick]
                m.x, m.y, m.push_x, m.push_y = b.x, b.y, b.push_x, b.push_y
                require(lib.rw_motion_step(C.byref(m),delta),step)
                b.x, b.y, b.push_x, b.push_y = m.x, m.y, m.push_x, m.push_y
                state += words(m) + words(neighbors)
            emit(state,"scene",step)
    # 单独的随机流使新增驾驶用例不改变既有数学、碰撞或连续帧夹具。
    drive_rng = random.Random(rng.getrandbits(64))
    distances = (0,3,4,7,9,13,15,16,18,19,20,30,50,60,80,130,200,500)
    for i in range(max(samples,512)):
        s = random_motion(drive_rng)
        dx = drive_rng.choice(distances) * drive_rng.choice((-1,1))
        dy = drive_rng.choice((0.,0.,-0.03125,1.25))
        flags = i % 128
        if apk: flags &= ~16
        s.heading = drive_rng.choice((0,90,180,s.heading))
        s.speed = drive_rng.choice((0.9,1,1.1,5,6))
        s.turn_speed = drive_rng.choice((1.1,1.4,2,3))
        s.deceleration = drive_rng.choice((0.125,0.13,0.15,0.5))
        drive = DriveInput(Vec2(s.x+dx,s.y+dy),drive_rng.choice((0.4,0.6,0.7,0.87,0.95,1)),
                           drive_rng.choice((1,0.5,2)),drive_rng.choice((0,1,2,4,9,10)),
                           drive_rng.choice((0,1,2)),flags)
        delta = drive_rng.choice((0.,0.25,1.,2.))
        lines.append("drive " + hexwords(words(s)+words(drive)+[bits(delta)]))
        reached = C.c_uint32()
        require(lib.rw_motion_drive(C.byref(s),C.byref(drive),delta,C.byref(reached)))
        emit(words(s)+[reached.value],"drive")
    return lines, expected, groups, origins


def compare(path, expected, labels, inputs, origins):
    actual=path.read_text(encoding="utf-8").splitlines()
    if len(actual)!=len(expected): raise RuntimeError(f"line count {len(expected)} != {len(actual)}: {path}")
    mismatches=[]
    for i,(a,b) in enumerate(zip(expected,actual)):
        if a.split()!=b.split():
            origin = origins[i]
            a_words, b_words = a.split(), b.split()
            differing = [j for j in range(max(len(a_words),len(b_words)))
                         if j >= len(a_words) or j >= len(b_words) or a_words[j] != b_words[j]]
            mismatches.append({"line":i+1,"group":labels[i],**origin,
                "input": inputs[origin['input_line']-1], "differing_words": differing,
                "c":a,"reference":b})
    counts=dict(sorted(Counter(labels).items()))
    # 成功重跑也覆盖旧差异，避免明细文件与本次报告矛盾。
    path.with_suffix('.failures.json').write_text(json.dumps(mismatches,indent=2)+"\n",encoding="utf-8")
    return {"comparisons":len(expected),"groups":counts,"mismatches":len(mismatches),"first_mismatches":mismatches[:10]}


def write_report(output, report):
    temporary = output / 'report.json.tmp'
    temporary.write_text(json.dumps(report,indent=2)+"\n",encoding="utf-8")
    temporary.replace(output / 'report.json')


def run_comparison(args, output, report):
    with zipfile.ZipFile(args.hps_zip) as archive:
        names=[n for n in archive.namelist() if n.endswith('/Server-Core/libs/game-lib.jar')]
        if len(names)!=1: raise RuntimeError("Exactly one HPS game-lib.jar required")
        hps=output/"hps-game-lib.jar"; hps.write_bytes(archive.read(names[0]))
    desktop=args.desktop.resolve()/"game-lib.jar"
    lib=load(args.library)
    classes=output/"classes"; classes.mkdir(exist_ok=True)
    subprocess.run(["javac","-J-Duser.language=en","-encoding","UTF-8","-cp",str(args.asm_jar.resolve()),
        "-d",str(classes),str(ROOT/"tests/oracle/ReferenceMath.java"),
        str(ROOT/"tests/oracle/ReferenceUnits.java")],check=True)
    rng = random.Random(args.math_seed)
    cases=math_cases(rng,args.samples) + math_boundaries(rng,args.samples)
    inputs=output/"math.txt"
    mathlines=[name+" "+hexwords([bits(x) for x in values]) for name,values in cases]
    inputs.write_text("\n".join(mathlines)+"\n",encoding="utf-8")
    expected=[]
    for name,values in cases:
        arguments = [Vec2(*values[i:i+2]) for i in range(0,8,2)] if name == "segments_intersect" else values
        value=getattr(lib,"rw_"+name)(*arguments)
        expected.append(f"{(value if name in ('java_int','floor_int','segments_intersect') else bits(value)) & 0xffffffff:08x}")
    (output/'math-expected.out').write_text('\n'.join(expected)+'\n',encoding='utf-8')
    report['library_sha256'] = sha(args.library)
    refs=[("desktop",desktop),("hps",hps)]
    if args.apk_jar: refs.append(("apk",args.apk_jar.resolve()))
    java = ['java'] + (['-Xint'] if args.java_mode == 'interpreted' else [])
    for name,jar in refs:
        report['stage'] = name
        report['references'][name] = {'sha256': sha(jar)}
        write_report(output, report)
        entries=[str(classes),str(args.asm_jar.resolve()),str(jar),str(desktop),str(args.desktop.resolve()/"libs/*")]
        if name=="apk":
            android=output/"android"; android.mkdir(exist_ok=True)
            subprocess.run(["javac","-J-Duser.language=en","-encoding","UTF-8","-cp",os.pathsep.join(entries),
                "-d",str(android),*[str(p) for p in (ROOT/"tests/oracle/android/graphics").glob("*.java")]],check=True)
            entries.insert(0,str(android))
        cp=os.pathsep.join(entries)
        mathout=output/(name+"-math.out")
        subprocess.run(java+["-cp",cp,"ReferenceMath","com.corrodinggames.rts."+
            ("zx." if name=="apk" else "")+"gameFramework.f",str(inputs),str(mathout),str(jar)],check=True)
        mathresult=compare(mathout,expected,[n for n,v in cases],mathlines,
                           [{'input_line': i+1, 'step': 0} for i in range(len(cases))])
        report['references'][name]['math'] = mathresult
        write_report(output, report)
        print(name,"math",mathresult["comparisons"],"mismatches",mathresult["mismatches"],flush=True)
        lines,unitexpected,groups,origins=unit_cases(lib,random.Random(args.unit_seed),args.samples,name=="apk",args.steps)
        unitin=output/(name+"-units.txt"); unitout=output/(name+"-units.out")
        unitin.write_text("\n".join(lines)+"\n",encoding="utf-8")
        (output/(name+'-units-expected.out')).write_text('\n'.join(unitexpected)+'\n',encoding='utf-8')
        subprocess.run(java+["-cp",cp,"ReferenceUnits",name,str(unitin),str(unitout),str(jar)],check=True)
        unitresult=compare(unitout,unitexpected,groups,lines,origins)
        print(name,"units",unitresult["comparisons"],"mismatches",unitresult["mismatches"],flush=True)
        report["references"][name]['units'] = unitresult
        write_report(output, report)
    return not any(r[g]['mismatches'] for r in report['references'].values() for g in ('math','units'))


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--desktop",type=Path,required=True,help="Local installed game directory")
    parser.add_argument("--hps-zip",type=Path,required=True,help="Private archive: read locally only")
    parser.add_argument("--apk-jar",type=Path,help="Local dex2jar result; original APK remains unchanged")
    parser.add_argument("--asm-jar",type=Path,required=True)
    parser.add_argument("--library",type=Path,default=library_path(ROOT/"build"))
    parser.add_argument("--output",type=Path,default=ROOT/".local/comparison")
    parser.add_argument("--samples",type=int,default=2000)
    parser.add_argument('--math-seed',type=int,default=151)
    parser.add_argument('--unit-seed',type=int,default=115)
    parser.add_argument('--steps',type=int,default=120,help='Steps in long movement and collision scenes')
    parser.add_argument('--java-mode',choices=['mixed','interpreted'],default='mixed')
    args=parser.parse_args()
    if args.samples<20: parser.error("--samples must be at least 20")
    if args.steps<1: parser.error('--steps must be positive')
    output=args.output.resolve()
    # 私有输入只写入被忽略的输出位置；用户指定其他路径时要求其位于仓库外。
    if output.is_relative_to(ROOT) and not output.is_relative_to(ROOT/".local"):
        parser.error("Within the repository, --output must be under .local/")
    output.mkdir(parents=True,exist_ok=True)
    report={'status':'running','stage':'prepare','started_at':datetime.now(timezone.utc).isoformat(),
            'math_seed':args.math_seed,'unit_seed':args.unit_seed,'samples':args.samples,
            'steps':args.steps,'java_mode':args.java_mode,'references':{},
            'requested_references':['desktop','hps']+(['apk'] if args.apk_jar else [])}
    # 提取/编译/载入失败也必须覆盖旧 passed，禁止遗留伪成功报告。
    write_report(output,report)
    try:
        passed = run_comparison(args,output,report)
        report['status'] = 'passed' if passed else 'failed'
        report['stage'] = 'complete'
    except BaseException as error:
        report['status'] = 'failed'
        report['error'] = f'{type(error).__name__}: {error}'
        raise
    finally:
        report['finished_at'] = datetime.now(timezone.utc).isoformat()
        write_report(output,report)
    print('Raw-bit comparison',report['status'],'Report:',output/'report.json')
    if not passed:
        raise SystemExit(1)


if __name__=="__main__":
    main()
