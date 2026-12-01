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

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "bindings/python"))
from rw_engine import Body, Motion, Neighbors, Vec2, load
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
        turn_acceleration=rng.choice([0,0.1,1,3]),turn_lock=rng.choice([0,0,3]),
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


def unit_cases(lib, rng, samples, apk):
    lines, expected, groups = [], [], []
    def emit(values, group):
        expected.append(hexwords(values)); groups.append(group)
    for i in range(samples):
        s = random_motion(rng); delta = f32(rng.choice([0,0.1,0.5,1,2]))
        if apk:
            # APK 的订单处理内联于更新：仅选取不会改变宿主输入的无订单状态。
            s.reversing = 0
            if s.inertia:
                s.throttle = 0
            else:
                s.acceleration = s.deceleration = 0
        steps = 120 if i < 10 else 1
        lines.append("move " + hexwords(words(s)) + f" {bits(delta):08x} {steps}")
        for _ in range(steps):
            result = lib.rw_motion_step(C.byref(s),delta)
            if result: raise RuntimeError(f"motion status {result}")
            emit(words(s),"move_no_orders" if apk else "move")
    for i in range(samples):
        s = random_motion(rng); delta=f32(rng.choice([0,0.1,0.5,1,2]))
        target=f32(rng.uniform(-720,720)); reverse=rng.randrange(2); large=rng.randrange(2)
        steps = 120 if i < 10 else 1
        lines.append("turn " + hexwords(words(s)) + f" {bits(delta):08x} {steps} {bits(target):08x} {reverse} {large}")
        for _ in range(steps):
            remaining=C.c_float(); changed=C.c_uint32()
            result=lib.rw_motion_turn(C.byref(s),target,delta,reverse,large,C.byref(remaining),C.byref(changed))
            if result: raise RuntimeError(f"turn status {result}")
            emit(words(s)+[bits(remaining.value),changed.value],"turn")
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
        lines.append("pair " + hexwords(words(a)+words(b)) + f" {bits(delta):08x} {tick}")
        result=lib.rw_collision_pair(C.byref(a),C.byref(b),delta,tick)
        if result<0: raise RuntimeError(f"collision status {result}")
        emit([bits(a.push_x),bits(a.push_y),a.last_contact,a.last_contact_tick,
              bits(b.push_x),bits(b.push_y),b.last_contact,b.last_contact_tick],"pair")
    for i in range(max(50,samples//10)):
        a=random_body(rng,1); a.leader_id=0; a.layer=1
        neighbors=Neighbors(); bodies=[]
        for identity in range(2,32):
            b=random_body(rng,identity); b.leader_id=0; b.layer=1
            bodies.extend(words(b))
            result=lib.rw_collision_collect(C.byref(neighbors),C.byref(a),C.byref(b),None)
            if result<0: raise RuntimeError(f"collect status {result}")
        lines.append("collect 30 " + hexwords(words(a)+bodies))
        emit(words(neighbors),"collect")
    return lines, expected, groups


def compare(path, expected, labels):
    actual=path.read_text(encoding="utf-8").splitlines()
    if len(actual)!=len(expected): raise RuntimeError(f"line count {len(expected)} != {len(actual)}: {path}")
    mismatches=[]
    for i,(a,b) in enumerate(zip(expected,actual)):
        if a.split()!=b.split():
            mismatches.append({"line":i+1,"group":labels[i],"c":a,"reference":b})
    counts={g:labels.count(g) for g in sorted(set(labels))}
    return {"comparisons":len(expected),"groups":counts,"mismatches":len(mismatches),"first_mismatches":mismatches[:10]}


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--desktop",type=Path,required=True,help="Local installed game directory")
    parser.add_argument("--hps-zip",type=Path,required=True,help="Private archive: read locally only")
    parser.add_argument("--apk-jar",type=Path,help="Local dex2jar result; original APK remains unchanged")
    parser.add_argument("--asm-jar",type=Path,required=True)
    parser.add_argument("--library",type=Path,default=library_path(ROOT/"build"))
    parser.add_argument("--output",type=Path,default=ROOT/".local/comparison")
    parser.add_argument("--samples",type=int,default=2000)
    args=parser.parse_args()
    if args.samples<20: parser.error("--samples must be at least 20")
    output=args.output.resolve()
    # 私有输入只写入被忽略的输出位置；用户指定其他路径时要求其位于仓库外。
    if output.is_relative_to(ROOT) and not output.is_relative_to(ROOT/".local"):
        parser.error("Within the repository, --output must be under .local/")
    output.mkdir(parents=True,exist_ok=True)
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
    cases=math_cases(random.Random(151),args.samples)
    inputs=output/"math.txt"
    inputs.write_text("\n".join(name+" "+hexwords([bits(x) for x in values]) for name,values in cases)+"\n",encoding="utf-8")
    expected=[]
    for name,values in cases:
        arguments = [Vec2(*values[i:i+2]) for i in range(0,8,2)] if name == "segments_intersect" else values
        value=getattr(lib,"rw_"+name)(*arguments)
        expected.append(f"{(value if name in ('java_int','floor_int','segments_intersect') else bits(value)) & 0xffffffff:08x}")
    report={"math_seed":151,"unit_seed":115,"samples":args.samples,
            "library_sha256":sha(args.library),"references":{}}
    refs=[("desktop",desktop),("hps",hps)]
    if args.apk_jar: refs.append(("apk",args.apk_jar.resolve()))
    report["status"] = "running"
    report["requested_references"] = [name for name, _ in refs]
    report_path = output / "report.json"
    report_path.write_text(json.dumps(report,indent=2)+"\n",encoding="utf-8")
    for name,jar in refs:
        entries=[str(classes),str(args.asm_jar.resolve()),str(jar),str(desktop),str(args.desktop.resolve()/"libs/*")]
        if name=="apk":
            android=output/"android"; android.mkdir(exist_ok=True)
            subprocess.run(["javac","-J-Duser.language=en","-encoding","UTF-8","-cp",os.pathsep.join(entries),
                "-d",str(android),*[str(p) for p in (ROOT/"tests/oracle/android/graphics").glob("*.java")]],check=True)
            entries.insert(0,str(android))
        cp=os.pathsep.join(entries)
        mathout=output/(name+"-math.out")
        subprocess.run(["java","-cp",cp,"ReferenceMath","com.corrodinggames.rts."+
            ("zx." if name=="apk" else "")+"gameFramework.f",str(inputs),str(mathout)],check=True)
        mathresult=compare(mathout,expected,[n for n,v in cases])
        print(name,"math",mathresult["comparisons"],"mismatches",mathresult["mismatches"],flush=True)
        lines,unitexpected,groups=unit_cases(lib,random.Random(115),args.samples,name=="apk")
        unitin=output/(name+"-units.txt"); unitout=output/(name+"-units.out")
        unitin.write_text("\n".join(lines)+"\n",encoding="utf-8")
        subprocess.run(["java","-cp",cp,"ReferenceUnits",name,str(unitin),str(unitout)],check=True)
        unitresult=compare(unitout,unitexpected,groups)
        print(name,"units",unitresult["comparisons"],"mismatches",unitresult["mismatches"],flush=True)
        report["references"][name]={"sha256":sha(jar),"math":mathresult,"units":unitresult}
        report_path.write_text(json.dumps(report,indent=2)+"\n",encoding="utf-8")
        if mathresult["mismatches"] or unitresult["mismatches"]:
            report["status"] = "failed"
            report_path.write_text(json.dumps(report,indent=2)+"\n",encoding="utf-8")
            print(json.dumps({"math":mathresult["first_mismatches"],"units":unitresult["first_mismatches"]},indent=2))
            raise SystemExit(1)
    report["status"] = "passed"
    report_path.write_text(json.dumps(report,indent=2)+"\n",encoding="utf-8")
    print("Raw-bit comparisons passed. Report:",output/"report.json")


if __name__=="__main__":
    main()
