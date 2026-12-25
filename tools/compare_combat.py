"""Compare health or turret turning against local original bytecode."""
import argparse
import ctypes as C
from datetime import datetime, timezone
import os
from pathlib import Path
import random
import struct
import subprocess
import zipfile

from compare_reference import ROOT, bits, compare, hexwords, sha, words, write_report
from build import library_path
from rw_combat import DamageFactors, DamageResult, HealthState, TurretMotion, load
from rw_world import UnitState, WorldConfig


def cases(seed, samples, apk, steps=600):
    rng = random.Random(seed)
    lines, groups = [], []

    def emit(mode, state, factors, amount, index):
        values = words(state) + words(factors) + [bits(amount), index % 4, (index*17-9999)&0xffffffff, index % 5 != 0]
        lines.append(mode + " " + hexwords(values))
        groups.append(mode)

    for mode in ("damage", "repair"):
        for i in range(samples):
            s = HealthState(health=rng.uniform(-1,300), max_health=300, shield=rng.uniform(-1,100), max_shield=100,
                            shield_hit=rng.uniform(-20,20), shield_disabled=rng.choice([0,-0.0,1]),
                            health_delta=rng.uniform(-20,20), build_progress=rng.choice([0,.5,.99999994,1,1.1]),
                            last_damage_ms=-9999, last_attacker_id=7, dead=0 if mode == "repair" else i%2)
            f = DamageFactors(*(rng.choice([-1,0,.5,1,1.75,3]) for _ in range(3)))
            amount = rng.uniform(.0001,400)
            if i<128:
                amount=(0,1,10,10.000000953674316,50,100,100.00000762939453,1000)[i%8]
                s.health=(0,10,100,1000)[i//8%4]
                s.shield=(0,10,100,1000)[i//32%4]
                s.max_health=s.max_shield=1000
                s.shield_disabled=0
                s.build_progress=1
                f=DamageFactors(1,1,1)
            if mode=="repair" and apk and amount==0: continue
            emit(mode,s,f,amount,i)
    # 每条轨迹只初始化一次；后续输入不回写状态，以检查累计误差和引用变化。
    for scene in range(24):
        state=HealthState(health=300, max_health=300, shield=50, max_shield=100,
                          build_progress=(.5,1,1.1)[scene%3], shield_disabled=scene%2)
        for step in range(steps):
            mode="damage" if step%5<3 else "repair"
            factors=DamageFactors(*(rng.choice([-.25,0,.5,1,1.75]) for _ in range(3)))
            amount=rng.uniform(.0001,35)
            emit(mode if step==0 else "next_"+mode,state,factors,amount,step+scene*steps)
    # 显式覆盖 C 允许的有符号基础受击输入；不经过上层负伤修复分派。
    for i,amount in enumerate((-0.0,-1.0,-10.0)):
        emit("damage",HealthState(health=100,max_health=100,shield=10,max_shield=10,build_progress=1),
             DamageFactors(1,1,1),amount,i)
    return lines,groups


def run_c(lib, lines, world=False):
    handle=C.c_void_p()
    if world:
        config=WorldConfig(5,64,64,20,20,0,0)
        if lib.rw_world_create(C.byref(config),C.byref(handle))!=0:
            raise RuntimeError("Cannot create health world")
    try:
        if world:
            for identity in (1,2,3,7,0xfffffffe):
                unit=UnitState(id=identity,radius=1,mass=1)
                unit.motion.y_scale=1
                if lib.rw_world_add(handle,C.byref(unit))!=0:
                    raise RuntimeError("Cannot add health world unit")
        return run_c_operations(lib,lines,handle)
    finally:
        if handle: lib.rw_world_destroy(handle)


def run_c_operations(lib, lines, world):
    expected=[]
    state=None
    target=0xfffffffe
    for index,line in enumerate(lines):
        mode,*tokens=line.split()
        following=mode.startswith("next_")
        mode=mode.removeprefix("next_")
        if mode not in ("damage","repair") or (following and state is None):
            raise ValueError(f"Invalid health operation at input {index+1}: {line}")
        v=[int(t,16) for t in tokens]
        raw=struct.pack("<18I",*v)
        if not following:
            state=HealthState.from_buffer_copy(raw[:44])
            if world and lib.rw_world_set_health(world,target,C.byref(state))!=0:
                raise RuntimeError(f"Cannot set health at input {index+1}")
        factors=DamageFactors.from_buffer_copy(raw[44:56])
        amount=struct.unpack("<f",raw[56:60])[0]
        fp=C.byref(factors) if v[17] else None
        result=DamageResult()
        if world:
            if lib.rw_world_collide(world,0,C.c_int32(v[16]),index)!=0:
                raise RuntimeError(f"Cannot set world clock at input {index+1}")
            status=(lib.rw_world_health_damage(world,target,amount,fp,v[15],C.byref(result))
                    if mode=="damage" else lib.rw_world_health_repair(world,target,amount,fp))
        else:
            status=(lib.rw_health_damage(C.byref(state),amount,fp,v[15],C.c_int32(v[16]),C.byref(result))
                    if mode=="damage" else lib.rw_health_repair(C.byref(state),amount,fp))
        if status!=0: raise RuntimeError(f"C status {status} at input {index+1}: {line}")
        if world and lib.rw_world_get_health(world,target,C.byref(state))!=0:
            raise RuntimeError(f"Cannot read health at input {index+1}")
        expected.append(hexwords(words(state)+(words(result) if mode=="damage" else [])))
    return expected


def origins(lines):
    result=[]
    step=0
    for index,line in enumerate(lines):
        step=step+1 if line.startswith("next_") else 0
        result.append({"input_line":index+1,"step":step})
    return result


def turret_cases(seed, samples, steps):
    rng=random.Random(seed)
    lines=[]

    def emit(mode, state, target, delta):
        lines.append(mode+" "+hexwords(words(state)+[bits(target),bits(delta)]))

    # 零角差、半圈、制动方向、零减速度及恰好转到目标均走真实方法。
    angles=(-0.0,0,179,-179,180,-180,360,-360,720,359.9999694824219)
    for i in range(samples):
        state=TurretMotion(rng.uniform(-36000,36000),rng.uniform(-20,20),rng.uniform(0,20),
                           rng.choice([-1,0,.01,.5,2]),rng.choice([-2,-0.0,0,.01,.5,2]))
        target=rng.uniform(-36000,36000)
        delta=rng.choice([0,.016,.25,1,3,60])
        if i<128:
            state.angle=angles[i%len(angles)]
            state.angular_velocity=(-4,-0.0,0,4)[i//4%4]
            state.turn_speed=(0,.5,2,8)[i%4]
            state.turn_acceleration=(-1,-0.0,0,1)[i//8%4]
            state.turn_deceleration=(-2,-0.0,0,2)[i//16%4]
            target=(state.angle,state.angle+180,state.angle-180,1)[i%4]
            delta=(0,.25,1,2)[i//4%4]
        emit("turn",state,target,delta)
    for velocity in (-4,-0.0,0,4):
        for acceleration in (-1,0,.5,2):
            for deceleration in (-2,-0.0,0,.5,2):
                for target in (-2,0,2):
                    emit("turn",TurretMotion(0,velocity,2,acceleration,deceleration),target,1)
    for scene in range(24):
        state=TurretMotion(rng.uniform(-180,180),rng.uniform(-5,5),2,
                           (-1,.1,.5,2)[scene%4],(-1,0,.1,.5,2)[scene%5])
        for step in range(steps):
            target=(-179,179,0,90,-90)[step//60%5]
            delta=(.016,.25,1,2)[step//7%4]
            emit("turn" if step==0 else "next_turn",state,target,delta)
    return lines,[line.split()[0] for line in lines]


def run_c_turrets(lib, lines):
    expected=[]
    state=None
    for index,line in enumerate(lines):
        mode,*tokens=line.split()
        if mode not in ("turn","next_turn") or (mode=="next_turn" and state is None):
            raise ValueError(f"Invalid turret operation at input {index+1}: {line}")
        raw=struct.pack("<7I",*(int(token,16) for token in tokens))
        loaded=TurretMotion.from_buffer_copy(raw[:20])
        if mode=="turn":
            state=loaded
        else:
            state.turn_speed=loaded.turn_speed
            state.turn_acceleration=loaded.turn_acceleration
            state.turn_deceleration=loaded.turn_deceleration
        target,delta=struct.unpack("<2f",raw[20:])
        remaining=C.c_float()
        status=lib.rw_turret_turn(C.byref(state),target,delta,C.byref(remaining))
        if status!=0: raise RuntimeError(f"C status {status} at input {index+1}: {line}")
        expected.append(hexwords(words(state)+[bits(remaining.value)]))
    return expected


def run(args, output, report):
    desktop=args.desktop.resolve()/"game-lib.jar"
    with zipfile.ZipFile(args.hps_zip) as archive:
        names=[n for n in archive.namelist() if n.endswith("/Server-Core/libs/game-lib.jar")]
        if len(names)!=1: raise ValueError("Exactly one HPS game-lib.jar required")
        hps=output/"hps-game-lib.jar"
        hps.write_bytes(archive.read(names[0]))
    classes=output/"classes"; classes.mkdir(exist_ok=True)
    oracle="ReferenceTurret" if args.turret_turn else "ReferenceHealth"
    subprocess.run(["javac","-J-Duser.language=en","-encoding","UTF-8","-cp",str(args.asm_jar.resolve()),"-d",str(classes),
                    *[str(ROOT/"tests/oracle"/n) for n in ("ReferenceMath.java","ReferenceUnits.java",oracle+".java")]],check=True)
    report["library_sha256"]=sha(args.library)
    lib=load(args.library)
    references=[("desktop",desktop),("hps",hps)]+([("apk",args.apk_jar.resolve())] if args.apk_jar else [])
    for name,jar in references:
        report["stage"]=name; write_report(output,report)
        lines,groups=(turret_cases(args.seed,args.samples,args.steps) if args.turret_turn else
                      cases(args.seed,args.samples,name=="apk",args.steps))
        operation="turret-turn" if args.turret_turn else "health"
        inputs=output/f"{name}-{operation}.txt"; inputs.write_text("\n".join(lines)+"\n",encoding="utf-8")
        expected=run_c_turrets(lib,lines) if args.turret_turn else run_c(lib,lines,args.world)
        (output/f"{name}-expected.out").write_text("\n".join(expected)+"\n",encoding="utf-8")
        entries=list(map(str,[classes,args.asm_jar.resolve(),jar,desktop,args.desktop.resolve()/"libs/*"]))
        if name=="apk":
            android=output/"android"; android.mkdir(exist_ok=True)
            subprocess.run(["javac","-encoding","UTF-8","-cp",os.pathsep.join(entries),"-d",str(android),
                            *[str(p) for p in (ROOT/"tests/oracle/android/graphics").glob("*.java")]],check=True)
            entries.insert(0,str(android))
        actual=output/f"{name}.out"
        subprocess.run(["java",*(["-Xint"] if args.java_mode=="interpreted" else []),"-cp",os.pathsep.join(entries),
                        oracle,str(inputs),str(actual),str(jar),name],check=True)
        result=compare(actual,expected,groups,lines,origins(lines))
        report["references"][name]={"sha256":sha(jar),**result,"compared_state_words":sum(len(s.split()) for s in expected)}
        write_report(output,report)
        print(name,operation,"snapshots",result["comparisons"],"mismatches",result["mismatches"],flush=True)
    return all(r["mismatches"]==0 for r in report["references"].values())


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--desktop",type=Path,required=True)
    parser.add_argument("--hps-zip",type=Path,required=True)
    parser.add_argument("--asm-jar",type=Path,required=True)
    parser.add_argument("--apk-jar",type=Path)
    parser.add_argument("--library",type=Path,default=library_path(ROOT/"build"))
    parser.add_argument("--output",type=Path,default=ROOT/".local/health-comparison")
    parser.add_argument("--seed",type=int,default=115)
    parser.add_argument("--samples",type=int,default=2000)
    parser.add_argument("--steps",type=int,default=600)
    parser.add_argument("--java-mode",choices=("mixed","interpreted"),default="mixed")
    mode=parser.add_mutually_exclusive_group()
    mode.add_argument("--world",action="store_true",help="Keep C health in the persistent world and use its clock")
    mode.add_argument("--turret-turn",action="store_true",help="Compare the original turret turning method")
    args=parser.parse_args()
    if args.samples<128: parser.error("--samples must be at least 128 to include boundary inputs")
    if args.steps<1: parser.error("--steps must be positive")
    output=args.output.resolve()
    if output.is_relative_to(ROOT) and not output.is_relative_to(ROOT/".local"):
        parser.error("Within the repository, --output must be under .local/")
    output.mkdir(parents=True,exist_ok=True)
    report={"status":"running","stage":"prepare","seed":args.seed,"samples":args.samples,"steps":args.steps,
            "java_mode":args.java_mode,"world":args.world,"turret_turn":args.turret_turn,"references":{},
            "started_at":datetime.now(timezone.utc).isoformat()}
    write_report(output,report)
    try:
        passed=run(args,output,report)
        report["status"]="passed" if passed else "failed"; report["stage"]="complete"
    except BaseException as error:
        report["status"]="failed"; report["error"]=f"{type(error).__name__}: {error}"
        raise
    finally:
        report["finished_at"]=datetime.now(timezone.utc).isoformat(); write_report(output,report)
    print("Combat raw-bit comparison",report["status"],"Report:",output/"report.json")
    if not passed: raise SystemExit(1)


if __name__=="__main__":
    main()
