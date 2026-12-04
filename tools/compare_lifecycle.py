"""Compare base death, wrecks and formation cleanup against local original bytecode."""
import argparse
import ctypes as C
from datetime import datetime, timezone
import os
from pathlib import Path
import random
import struct
import subprocess
import zipfile

from build import library_path
from compare_reference import ROOT, bits, compare, hexwords, sha, words, write_report
from rw_combat import DamageResult, HealthState, TargetState
from rw_engine import Vec2
from rw_lifecycle import ObjectState, TeamUnitCounts, load
from rw_terrain import MoveOrder, load as load_terrain
from rw_world import UnitState, WorldConfig


def cases(seed, scenes, targets=False):
    rng = random.Random(seed)
    lines = []
    times = [-2147483648, -1, 0, 777, 2147483647]
    for scene in range(scenes):
        count = 4 + scene % 9
        lines.append("new " + hexwords(words(WorldConfig(count, 64, 64, 20, 20, times[scene % 5], 0))))
        for identity in range(1, count + 1):
            unit = UnitState(id=identity, team=identity % 3, flags=1039, radius=rng.uniform(6, 20), mass=3000)
            unit.motion.x = rng.uniform(100, 350)
            unit.motion.y = rng.uniform(100, 350)
            unit.motion.y_scale = 1
            unit.motion.speed = rng.choice([.8, 1.5, 2])
            unit.motion.turn_speed = 1.9
            health = HealthState(health=rng.choice([-2, -0.0, 1, 100]), max_health=100,
                                 shield=rng.choice([0, 10]), max_shield=10,
                                 build_progress=rng.choice([.5, 1]), last_damage_ms=-9999)
            keep, registered = (identity + scene) % 2, int((identity + scene) % 5 != 0)
            lines.append("add " + hexwords(words(unit) + words(health)) + f" {keep} {registered}")
        if targets:
            for identity in range(1, count + 1):
                active = (identity + scene) % 5
                stored = 0 if identity % 4 == 0 else active + identity % 3
                refs = [rng.randrange(count+1) for _ in range(stored)]
                lines.append(f"targets {identity} {rng.randrange(count+1)} {active} {stored} " + " ".join(map(str, refs)))
        for identity in range(1, count + 1):
            lines.append(f"move {identity} " + hexwords([bits(800), bits(900)]))
        lines.append(f"form {scene % 2} {count} " + " ".join(map(str, range(1, count + 1))))
        lines.append("dump")
        identities = list(range(1, count + 1))
        rng.shuffle(identities)
        for index, identity in enumerate(identities):
            time = times[(index + scene) % len(times)]
            if index % 3 == 0:
                lines.append(f"damage {identity} {identities[(index+1) % count]} {bits(200):08x} {time}")
            elif index % 3 == 1:
                lines.append(f"check {identity} {time}")
            else:
                lines.append(f"kill {identity} {time}")
            lines.append("dump")
            lines += [f"kill {identity} {-index}", "dump", f"check {identity} {time}", "dump"]
            if index % 2 == 0:
                if targets:
                    # 对死对象重新装入引用，再执行普通移除；不应误用死亡目标清理。
                    lines += [f"targets {identity} {identity} 1 2 {identity} {identities[0]}", "dump"]
                lines += [f"erase {identity} {time}", "dump"]
            # 已死亡对象的基础受击仍可更新生命/来源，但不得再次触发死亡时间。
            lines += [f"damage {identity} 0 {bits(-1):08x} {time}", "dump"]
    return lines


def decode(tokens, layout):
    return layout.from_buffer_copy(struct.pack("<" + "I" * len(tokens), *(int(t, 16) for t in tokens)))


def snapshot(lib, world, created, teams, include_targets):
    ms, tick = C.c_int32(), C.c_int32()
    if lib.rw_world_clock(world, C.byref(ms), C.byref(tick)) != 0:
        raise RuntimeError("Cannot read clock")
    values = [ms.value]
    for prefix in ("", "object_"):
        count = getattr(lib, "rw_world_" + prefix + "count")(world)
        values.append(count)
        for ordinal in range(count):
            identity = C.c_uint32()
            if getattr(lib, "rw_world_" + prefix + "id_at")(world, ordinal, C.byref(identity)) != 0:
                raise RuntimeError("Cannot enumerate world")
            values.append(identity.value)
    for identity in created:
        state = ObjectState()
        if lib.rw_world_get_object(world, identity, C.byref(state)) != 0:
            raise RuntimeError(f"Cannot read object {identity}")
        life, unit, collision = state.lifecycle, state.unit, state.collision
        values += [identity] + words(state.health) + [life.death_ms & 0xffffffff, (life.death_ms >> 32) & 0xffffffff]
        values += [life.listed, life.present, life.removed, life.team_registered, int(bool(unit.flags & 8)),
                   collision.cell_x, collision.cell_y, collision.cell_team, state.move.count,
                   unit.leader_id, unit.leader_priority, bits(unit.moving_time)]
        values += words(state.formation)
        values += [bits(unit.formation_age), state.path.count, state.path.pending, collision.neighbors.count]
    for team in sorted(teams):
        counts = TeamUnitCounts()
        if lib.rw_world_team_unit_counts(world, team, C.byref(counts)) != 0:
            raise RuntimeError("Cannot read team counts")
        values += [team] + words(counts)
    if include_targets:
        for identity in created:
            state = TargetState()
            status = lib.rw_world_get_targets(world, identity, C.byref(state), None, 0)
            if status not in (0, -3): raise RuntimeError("Cannot read targets")
            ids = (C.c_uint32 * state.stored_turret_count)()
            if lib.rw_world_get_targets(world, identity, C.byref(state), ids, len(ids)):
                raise RuntimeError("Cannot read turret targets")
            values += words(state) + list(ids)
    return hexwords([value & 0xffffffff for value in values])


def run_c(library, lines):
    lib, terrain = load(library), load_terrain(library)
    world = C.c_void_p()
    expected, created, teams = [], [], set()
    include_targets = False
    try:
        for index, line in enumerate(lines):
            op, *tokens = line.split()
            status = 0
            if op == "new":
                if world: lib.rw_world_destroy(world)
                world = C.c_void_p()
                config = decode(tokens, WorldConfig)
                status = lib.rw_world_create(C.byref(config), C.byref(world))
                created, teams = [], set()
                include_targets = False
            elif op == "add":
                unit, health = decode(tokens[:38], UnitState), decode(tokens[38:49], HealthState)
                for method, parameters in (
                    (lib.rw_world_add, (world, C.byref(unit))),
                    (lib.rw_world_set_health, (world, unit.id, C.byref(health))),
                    (lib.rw_world_enable_lifecycle, (world, unit.id, int(tokens[49]), int(tokens[50]))),
                ):
                    result = method(*parameters)
                    if result: raise RuntimeError(f"C add status {result} at input {index+1}")
                created.append(unit.id)
                teams.add(unit.team)
            elif op == "targets":
                identity, attack, active, stored, *ids = map(int, tokens)
                if stored != len(ids): raise ValueError("Target count does not match input")
                state = TargetState(attack, active, stored)
                status = lib.rw_world_set_targets(world, identity, C.byref(state), (C.c_uint32 * stored)(*ids))
                include_targets = True
            elif op == "move":
                order = MoveOrder(decode(tokens[1:], Vec2), 0)
                status = terrain.rw_world_queue_move(world, int(tokens[0]), C.byref(order))
            elif op == "form":
                loose, count, *ids = map(int, tokens)
                status = terrain.rw_world_form_moves(world, (C.c_uint32 * count)(*ids), count, loose)
            elif op in ("kill", "check", "erase", "damage"):
                status = lib.rw_world_collide(world, 0, int(tokens[-1]), 0)
                if status: raise RuntimeError(f"C clock status {status} at input {index+1}")
                identity = int(tokens[0])
                if op == "damage":
                    amount = struct.unpack("<f", struct.pack("<I", int(tokens[2], 16)))[0]
                    result = DamageResult()
                    status = lib.rw_world_damage(world, identity, amount, None, int(tokens[1]), C.byref(result))
                else:
                    method = {"kill": "kill", "check": "check_death", "erase": "remove_wreck"}[op]
                    status = getattr(lib, "rw_world_" + method)(world, identity)
            elif op == "dump":
                ms, tick = C.c_int32(), C.c_int32()
                status = lib.rw_world_clock(world, C.byref(ms), C.byref(tick))
                if status: raise RuntimeError(f"C clock status {status} at input {index+1}")
                status = lib.rw_world_collide(world, 0, ms.value, tick.value)
                if not status: expected.append(snapshot(lib, world, created, teams, include_targets))
            else:
                raise ValueError(f"Unknown operation: {op}")
            if status: raise RuntimeError(f"C status {status} at input {index+1}: {line}")
    finally:
        if world: lib.rw_world_destroy(world)
    return expected


def run(args, output, report):
    desktop = args.desktop.resolve() / "game-lib.jar"
    with zipfile.ZipFile(args.hps_zip) as archive:
        names = [n for n in archive.namelist() if n.endswith("/Server-Core/libs/game-lib.jar")]
        if len(names) != 1: raise ValueError("Exactly one HPS game-lib.jar required")
        hps = output / "hps-game-lib.jar"
        hps.write_bytes(archive.read(names[0]))
    classes = output / "classes"
    classes.mkdir(exist_ok=True)
    subprocess.run(["javac", "-J-Duser.language=en", "-encoding", "UTF-8", "-cp", str(args.asm_jar.resolve()),
                    "-d", str(classes), *[str(ROOT / "tests/oracle" / n) for n in
                    ("ReferenceMath.java", "ReferenceUnits.java", "ReferenceWorld.java", "ReferenceLifecycle.java")]], check=True)
    lines = cases(args.seed, args.scenes, args.targets)
    source = output / "input.txt"
    source.write_text("\n".join(lines) + "\n", encoding="utf-8")
    expected = run_c(args.library, lines)
    (output / "expected.out").write_text("\n".join(expected) + "\n", encoding="utf-8")
    origins = [{"input_line": i+1} for i, line in enumerate(lines) if line == "dump"]
    groups = ["lifecycle"] * len(expected)
    report["library_sha256"] = sha(args.library)
    for name, jar in [("desktop", desktop), ("hps", hps)] + ([("apk", args.apk_jar.resolve())] if args.apk_jar else []):
        report["stage"] = name
        write_report(output, report)
        entries = list(map(str, [classes, args.asm_jar.resolve(), jar, desktop, args.desktop.resolve() / "libs/*"]))
        if name == "apk":
            android = output / "android"
            android.mkdir(exist_ok=True)
            subprocess.run(["javac", "-encoding", "UTF-8", "-cp", os.pathsep.join(entries), "-d", str(android),
                            *[str(p) for p in (ROOT / "tests/oracle/android/graphics").glob("*.java")]], check=True)
            entries.insert(0, str(android))
        actual = output / f"{name}.out"
        subprocess.run(["java", *(["-Xint"] if args.java_mode == "interpreted" else []), "-cp", os.pathsep.join(entries),
                        "ReferenceLifecycle", str(source), str(actual), str(jar), name], check=True)
        result = compare(actual, expected, groups, lines, origins)
        report["references"][name] = {"sha256": sha(jar), **result,
                                      "compared_state_words": sum(len(s.split()) for s in expected)}
        write_report(output, report)
        print(name, "lifecycle snapshots", result["comparisons"], "mismatches", result["mismatches"], flush=True)
    return all(r["mismatches"] == 0 for r in report["references"].values())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--desktop", type=Path, required=True)
    parser.add_argument("--hps-zip", type=Path, required=True)
    parser.add_argument("--asm-jar", type=Path, required=True)
    parser.add_argument("--apk-jar", type=Path)
    parser.add_argument("--library", type=Path, default=library_path(ROOT / "build"))
    parser.add_argument("--output", type=Path, default=ROOT / ".local/lifecycle-comparison")
    parser.add_argument("--seed", type=int, default=115)
    parser.add_argument("--scenes", type=int, default=96)
    parser.add_argument("--java-mode", choices=("mixed", "interpreted"), default="mixed")
    parser.add_argument("--targets", action="store_true", help="Compare attack and turret references, including unused slots")
    args = parser.parse_args()
    if args.scenes < 1: parser.error("--scenes must be positive")
    output = args.output.resolve()
    if not output.is_relative_to(ROOT / ".local"):
        parser.error("Private reference outputs must be under this repository's .local/")
    output.mkdir(parents=True, exist_ok=True)
    report = {"status": "running", "stage": "prepare", "seed": args.seed, "scenes": args.scenes,
              "java_mode": args.java_mode, "targets": args.targets,
              "references": {}, "started_at": datetime.now(timezone.utc).isoformat()}
    write_report(output, report)
    try:
        passed = run(args, output, report)
        report["status"] = "passed" if passed else "failed"
        report["stage"] = "complete"
    except BaseException as error:
        report["status"] = "failed"
        report["error"] = f"{type(error).__name__}: {error}"
        raise
    finally:
        report["finished_at"] = datetime.now(timezone.utc).isoformat()
        write_report(output, report)
    print("Lifecycle comparison", report["status"], "Report:", output / "report.json")
    if not passed: raise SystemExit(1)


if __name__ == "__main__":
    main()
