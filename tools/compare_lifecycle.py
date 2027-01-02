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
from rw_combat import (DamageResult, HealthState, TargetProfile, TargetState, TARGET_ATTACK_ENABLED,
                       TARGET_SEARCH_ENABLED, TARGET_RANGE_LIMITED, TARGET_UNTARGETABLE, TARGET_TEAM_MASK,
                       ATTACK_ONLY_IN_RANGE, ATTACK_OUT_OF_RANGE, ATTACK_RETURN_FIRE, ATTACK_HOLD_FIRE,
                       ATTACK_GUARD_AREA, ATTACK_AGGRESSIVE, TurretMotion, TurretState, TurretRuntime,
                       TURRET_RETURN_TO_IDLE, TURRET_ALIGNED, WeaponState, CombatStats, ProjectileState,
                       WEAPON_ENABLED, WEAPON_CONTINUOUS_WARMUP, WEAPON_ALTERNATE,
                       WeaponAmmo, ProjectileFlight, AMMO_ENABLED, AMMO_FROM_CENTER, AMMO_NO_AIM_OFFSET,
                       FLIGHT_BALLISTIC, FLIGHT_RETARGET, WeaponArea, ProjectileArea, AREA_FRIENDLY_FIRE,
                       AREA_NON_HOSTILE_ONLY, AREA_UNDERWATER, AREA_AIR_AND_GROUND, AREA_EDGE_DISTANCE,
                       AREA_NO_FALLOFF, AREA_DELAYED, AREA_ON_EXPIRY, AREA_GROUND_ONLY, AREA_INSTANT)
from rw_engine import Vec2, Motion
from rw_lifecycle import AttachmentState, AttachmentSlot, AttachmentTransform, DeathFallState, EventListener, EventState, QueuedEvent, ObjectState, TeamUnitCounts, UnloadRules, UnloadState, load
from rw_lifecycle import (TransportRules, set_transport_rules, TRANSPORT_ALLOW_NEUTRAL, TRANSPORT_COUNT_UNITS,
                          TRANSPORT_BLOCK_AIR_WATER, TRANSPORT_BLOCK_CARRIERS, TRANSPORT_UNLOADING,
                          TRANSPORT_ADOPT_TEAM, TRANSPORT_NEUTRAL_WHEN_EMPTY, TRANSPORT_KEEP_CARGO_TEAM)
from rw_terrain import (Footprint, TileRect, TileCost, MapTile, MoveOrder, TerrainState, MOVE_AIR,
                        MOVE_LAND, MOVE_WATER, load as load_terrain)
from rw_world import (CollisionState, UnitFlags, UnitState, WorldConfig, TeamEconomy, IncomeState, UpgradeState,
                      FactoryState, TeamPopulation, BuilderState, TeamBuildState,
                      INCOME_EXTRACTOR, INCOME_FABRICATOR, INCOME_COMMAND_CENTER)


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


def target_timer_step_cases():
    lines = ["new " + hexwords(words(WorldConfig(6, 64, 64, 20, 20, 0, 0)))]
    timers = (7.0, -7.0, -0.0, 9.0, 9.0, 9.0)
    attack_timers = (7.0, -7.0, -0.0, 11.0, 11.0, 11.0)
    eligible = (True, True, True, False, True, True)
    for identity in range(1, 7):
        flags = UnitFlags.MOBILE | UnitFlags.ORDERABLE | UnitFlags.ACTIVE
        if eligible[identity - 1]:
            flags |= UnitFlags.AUTO_TARGET
        if identity == 6:
            flags |= UnitFlags.TRANSPORTED
        unit = UnitState(id=identity, radius=1, mass=1, flags=flags)
        unit.motion.y_scale = 1
        build_progress = 0.5 if identity == 5 else 1
        health = HealthState(health=100, max_health=100, build_progress=build_progress, last_damage_ms=-9999)
        lines.append("add " + hexwords(words(unit) + words(health)) + " 0 1")
        lines.append(f"targetEligible {identity} {int(eligible[identity - 1])}")
        lines.append(f"targetTimer {identity} {bits(timers[identity - 1]):08x}")
        lines.append(f"attackTimer {identity} {bits(attack_timers[identity - 1]):08x}")
    lines += ["dump", f"step {bits(2):08x}", "dump", f"step {bits(6):08x}", "dump"]
    return lines


def target_validity_step_cases():
    lines = ["new " + hexwords(words(WorldConfig(11, 64, 64, 20, 20, 0, 0)))]
    teams = (0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 0)
    eligible = (3, 5, 7, 9, 11)
    for identity, team in enumerate(teams, 1):
        unit = UnitState(id=identity, team=team, radius=1, mass=1,
                         flags=UnitFlags.MOBILE | UnitFlags.ORDERABLE | UnitFlags.COLLIDABLE | UnitFlags.ACTIVE)
        unit.motion.y_scale = 1
        health = HealthState(health=100, max_health=100, build_progress=1)
        kind = "custom" if identity == 2 else "add"
        lines.append(f"{kind} " + hexwords(words(unit) + words(health)) + " 1 1")
    lines += ["attachments 2 1 1 0", "attachmentTargets 2 1 2"]
    for identity in range(1, 12):
        if identity != 2:
            lines.append(f"targetEligible {identity} {int(identity in eligible)}")
    lines += ["targets 2 1 0 0", "attach 2 3 0 0", "targets 5 4 0 0", "targets 6 1 0 0",
              "targets 7 1 1 1 1", "kill 8 1", "targets 9 8 0 0",
              *[f"transport {identity} 0" for identity in range(1, 12)], "transport 10 2", "targets 11 10 0 0"]
    for identity in (3, 5, 6, 7, 9, 11):
        lines += [f"targetTimer {identity} {bits(3):08x}", f"attackTimer {identity} {bits(3):08x}"]
    lines += ["dump", f"step {bits(2):08x}", "dump"]
    return lines


def target_auto_search_cases(seed, scenes):
    """在普通单位帧比较搜索、缓存保留、出界重选和两项计时。"""
    rng = random.Random(seed)
    lines = []
    cases = (("team", -20, 20), ("bucket", 20, -20), ("insertion", 8, -8), ("armed", 35, -8),
             ("boundary", 50, 80), ("guard", 180, 320), ("aggressive", 210, 320), ("pursue", 260, 320),
             ("hold", 20, 10), ("return", 10, 20), ("disabled", 15, 5), ("allied", 10, 20),
             ("immune", 10, 20), ("submerged", 10, 20), ("cached", 20, 5), ("delayed", 40, 20))
    modes = {"guard": ATTACK_GUARD_AREA, "aggressive": ATTACK_AGGRESSIVE, "pursue": ATTACK_OUT_OF_RANGE,
             "hold": ATTACK_HOLD_FIRE, "return": ATTACK_RETURN_FIRE}
    for scene in range(scenes):
        case, first, second = cases[scene % len(cases)]
        x, y = rng.randrange(3, 20) * 40 + 19.5, rng.randrange(3, 20) * 40 + rng.randrange(20) / 4
        lines.append("new " + hexwords(words(WorldConfig(3, 64, 64, 20, 20))))
        profiles = []
        for identity, dx in enumerate((0, first, second), 1):
            team = (0, 4, 4 if case in ("bucket", "insertion") else 2)[identity - 1]
            flags = UnitFlags.MOBILE | UnitFlags.ORDERABLE | UnitFlags.ACTIVE
            profile = TargetProfile(target_classes=1)
            if identity == 1:
                flags |= UnitFlags.AUTO_TARGET
                profile.attack_classes = 3
                profile.attack_range = 50
                profile.attack_mode = modes.get(case, ATTACK_ONLY_IN_RANGE)
                profile.flags = TARGET_ATTACK_ENABLED | TARGET_RANGE_LIMITED
                if case != "disabled":
                    profile.flags |= TARGET_SEARCH_ENABLED
                if case == "allied":
                    profile.flags |= TARGET_TEAM_MASK
                    profile.hostile_teams = 1 << 2
            elif identity == 2:
                if case == "armed":
                    flags |= UnitFlags.AUTO_TARGET
                    profile.flags = TARGET_ATTACK_ENABLED | TARGET_RANGE_LIMITED
                    profile.attack_classes = 3
                    profile.attack_range = 10
                elif case == "immune":
                    profile.flags = TARGET_UNTARGETABLE
                elif case == "submerged":
                    flags |= UnitFlags.SUBMERGED
                    profile.target_classes = 4
            unit = UnitState(id=identity, team=team, radius=1, mass=1, flags=flags)
            unit.motion.x, unit.motion.y, unit.motion.y_scale = x + dx, y, 1
            health = HealthState(health=100, max_health=100, build_progress=1, last_damage_ms=-9999)
            lines.append("add " + hexwords(words(unit) + words(health)) + " 1 1")
            profiles.append(f"targetProfile {identity} " + hexwords(words(profile)))
        lines += profiles
        if case in ("hold", "return", "cached"):
            lines.append("targets 1 2 0 0")
        if case == "delayed":
            lines.append(f"targetTimer 1 {bits(1):08x}")
        lines += [f"attackTimer 1 {bits(9):08x}", "dump", f"step {bits(0):08x}", "dump",
                  f"step {bits(1):08x}", "dump", "pose 3 " + hexwords([bits(1200), bits(y), 0, 0, 0]),
                  f"step {bits(30):08x}", "dump", f"step {bits(30):08x}", "dump"]
    return lines


def turret_step_cases(seed, scenes):
    """在真实单位帧内观察回正、瞄准、锁定与装填。活动跟踪时保持武器尚未装填。"""
    rng = random.Random(seed)
    lines = []
    cases = ("idle", "near", "locked", "accelerate", "recoil", "linked", "independent", "alternate",
             "search", "stale", "aligned", "disabled")
    for scene in range(scenes):
        case = cases[scene % len(cases)]
        count = 2 if case in ("linked", "independent", "alternate") else 1
        lines.append("new " + hexwords(words(WorldConfig(3, 64, 64, 20, 20))))
        for identity, (x, y) in enumerate(((210, 200), (290, 200), (210, 260)), 1):
            flags = UnitFlags.MOBILE | UnitFlags.ORDERABLE | UnitFlags.ACTIVE
            if identity == 1:
                flags |= UnitFlags.AUTO_TARGET
            unit = UnitState(id=identity, team=0 if identity == 1 else 1, radius=1, mass=1, flags=flags,
                             motion=Motion(x=x, y=y, y_scale=1))
            health = HealthState(health=100, max_health=100, build_progress=1, last_damage_ms=-9999)
            lines.append("add " + hexwords(words(unit) + words(health)) + " 1 1")
            profile = TargetProfile(target_classes=1)
            if identity == 1:
                profile.flags = TARGET_ATTACK_ENABLED | TARGET_RANGE_LIMITED
                if case == "search":
                    profile.flags |= TARGET_SEARCH_ENABLED
                profile.attack_range, profile.attack_classes = 160, 3
            lines.append(f"targetProfile {identity} " + hexwords(words(profile)))
        primary = 0 if case in ("idle", "near", "search", "disabled") else 2
        ids = [3] * count if case == "alternate" else [0] * count
        if case == "stale":
            ids[0] = 1
        if case in ("alternate", "stale"):
            lines.append(f"attackTimer 1 {bits(7):08x}")
        lines.append(f"targets 1 {primary} {count} {count + 1} " + " ".join(map(str, ids + [1])))
        states, runtime = [], []
        for slot in range(count):
            angle = {"near": .25, "aligned": 5, "linked": 5}.get(case, rng.uniform(-180, 180))
            acceleration = .12 if case in ("accelerate", "recoil", "independent") else -1
            motion = TurretMotion(angle, rng.choice((0, .5, -1)), 3 + slot, acceleration, acceleration)
            states += words(TurretState(motion=motion))
            tick = TurretRuntime(previous_angle=45, lock_timer=-3 if case == "locked" else 0,
                                 reload_timer=70, aim_tolerance=5, reload_delay=70,
                                 linked_turret=0 if slot and case == "linked" else -1,
                                 flags=0 if case == "disabled" else TURRET_RETURN_TO_IDLE)
            if case == "recoil":
                tick.recoil_distance, tick.recoil_out, tick.recoil_return = -2, 4, 12
                tick.aim_x, tick.aim_y = 3, -4
            if case == "idle":
                tick.reload_timer = -3
            runtime += words(tick)
        lines += [f"turretRuntime 1 {count} " + hexwords(states + runtime), "dump"]
        for delta in (0, .5, 1, 2, 4, 8, 16):
            lines += [f"step {bits(delta):08x}", "dump"]
        lines += ["pose 2 " + hexwords([bits(900), bits(900), 0, 0, 0]), f"step {bits(1):08x}", "dump"]
    return lines


def area_step_cases(seed, scenes):
    """使用真实炮塔触发和弹体更新，覆盖波前、队伍、空水层及命中顺序。"""
    rng = random.Random(seed)
    lines = []
    cases = ("impact", "expand", "friendly", "nonhostile", "air", "both", "ground", "water",
             "edge", "minimum", "flat", "delayed", "expire", "instant", "salvo", "moving",
             "lethal", "shield", "repair", "underwater", "short", "miss", "change", "ballistic")
    for scene in range(scenes):
        case = cases[scene % len(cases)]
        count = 2 if case in ("salvo", "change") else 1
        lines.append("new " + hexwords(words(WorldConfig(10, 64, 64, 20, 20, 123, rng.randint(0, 1200)))))
        lines.append(f"randomSeed {rng.getrandbits(32):08x}")
        x, y = rng.randint(250, 390) + .25, rng.randint(250, 390) + .75
        # 同桶内有多个候选，首个死亡摘桶后仍须处理后续对象。阵营掩码在所有队伍就位后装入。
        offsets = (-80, 0, 12, 14, 48, 30, 64, 71, 22, 10)
        for identity, dx in enumerate(offsets, 1):
            flags = UnitFlags.ORDERABLE | UnitFlags.MOBILE | UnitFlags.ACTIVE
            if identity == 1:
                flags |= UnitFlags.AUTO_TARGET
            if identity == 4 or (identity == 2 and case in ("air", "ground", "ballistic")):
                flags |= UnitFlags.AIRBORNE
            if identity == 10:
                flags |= UnitFlags.TRANSPORTED
            team = {1: 0, 5: 0, 6: 2, 9: -1}.get(identity, 1)
            dy = rng.uniform(-18, 18) if identity in (4, 5, 6, 8, 9) else 0
            unit = UnitState(id=identity, team=team, radius=rng.uniform(8, 18), mass=100, flags=flags,
                             motion=Motion(x=x + dx, y=y + dy, y_scale=1))
            health = HealthState(health=600, max_health=600, build_progress=1, last_damage_ms=-9999)
            if case == "lethal" and identity in (2, 3, 7, 8): health.health = 10
            if case == "repair": health.health = 240
            if case == "shield": health.shield = health.max_shield = 80
            lines.append("add " + hexwords(words(unit) + words(health)) + " 1 1")
            if identity != 1:
                profile = TargetProfile(target_classes=2 if flags & UnitFlags.AIRBORNE else 1)
                lines.append(f"targetProfile {identity} " + hexwords(words(profile)))
            height = 12 if flags & UnitFlags.AIRBORNE else 0
            if (identity == 3 and case != "minimum") or (identity == 2 and case == "underwater"): height = -6
            if height:
                lines.append(f"pose {identity} " + hexwords([bits(x + dx), bits(y + dy), bits(height), 0, 0]))
        profile = TargetProfile(attack_classes=3, target_classes=1, hostile_teams=2,
                                flags=TARGET_ATTACK_ENABLED | TARGET_RANGE_LIMITED | TARGET_TEAM_MASK, attack_range=160)
        lines += ["targetProfile 1 " + hexwords(words(profile)), f"targets 1 2 {count} {count}" + " 2" * count]
        turret = TurretState(motion=TurretMotion(turn_speed=5, turn_acceleration=-1))
        runtime = TurretRuntime(aim_tolerance=5, reload_delay=7 if case in ("salvo", "change") else 90, linked_turret=-1)
        weapon = WeaponState(projectile_speed=8, projectile_lifetime=3 if case in ("expire", "miss") else 60,
                             damage=-15 if case == "repair" else 15, flags=WEAPON_ENABLED)
        options = {"friendly": AREA_FRIENDLY_FIRE, "nonhostile": AREA_NON_HOSTILE_ONLY,
                   "both": AREA_AIR_AND_GROUND, "ground": AREA_GROUND_ONLY, "water": AREA_UNDERWATER,
                   "edge": AREA_EDGE_DISTANCE, "flat": AREA_NO_FALLOFF, "delayed": AREA_DELAYED,
                   "expire": AREA_ON_EXPIRY, "instant": AREA_INSTANT, "lethal": AREA_UNDERWATER}
        flags = options.get(case, 0)
        if case in ("minimum", "edge", "ground", "underwater", "short"):
            flags |= AREA_INSTANT
        duration = 0 if case in ("impact", "flat", "repair") else 2 if case == "short" else 16
        area = WeaponArea(-60 if case == "repair" else 60, 64, 12 if case == "minimum" else 0, duration, flags)
        areas = words(area)
        if count > 1:
            areas += words(WeaponArea(25, 90, 1, 9, AREA_EDGE_DISTANCE | AREA_AIR_AND_GROUND))
        lines += [f"turretRuntime 1 {count} " + hexwords(words(turret) * count + words(runtime) * count),
                  f"weapons 1 {count} " + hexwords(words(weapon) * count), f"area 1 {count} " + hexwords(areas)]
        if case == "ballistic":
            flight = ProjectileFlight(10, 1, 4, 15, 3, 0, 0, FLIGHT_BALLISTIC)
            lines.append("ammo 1 1 " + hexwords(words(WeaponAmmo(2, AMMO_ENABLED, 4, 60, 15, flight))))
        lines.append("dump")
        for frame, delta in enumerate((0, 1, 2, 1, .5, 2, 3, 1, 2, 0, 1, 2.5, 3, 2, 2, 1, 3, 4, 6, 3)):
            if case == "moving" and frame in (8, 10, 12):
                lines.append("pose 2 " + hexwords([bits(x + (30 if frame == 8 else 0)), bits(y + 5), 0, 0, 0]))
                lines.append("pose 8 " + hexwords([bits(x + (8 if frame == 10 else 72)), bits(y), 0, 0, 0]))
            if case == "change" and frame == 4:
                lines.append("area 1 2 " + hexwords(words(WeaponArea(15, 100, 0, 7, AREA_NO_FALLOFF)) * 2))
            lines += [f"step {bits(delta):08x}", "dump"]
    return lines


def weapon_step_cases(seed, scenes, flight=False):
    """经实际单位开火回调创建普通弹体，逐帧比较预热、散布、移动与命中。"""
    rng = random.Random(seed)
    lines = []
    cases = ("direct", "warmup", "continuous", "linked", "disabled", "shield", "repair", "expire",
             "height", "lethal", "moving", "decay", "locked", "salvo", "zero", "extra")
    if flight:
        cases = ("missile", "accelerate", "decelerate", "climb", "moving", "linked", "expire", "mask",
                 "retarget", "tie", "empty", "primary", "lead", "outside", "dead", "switch")
    for scene in range(scenes):
        case = cases[scene % len(cases)]
        count = 2 if case in ("linked", "salvo", "continuous", "decay") else 1
        tick = rng.choice((0, 1203, -7, 2147483645))
        lose_target = case in ("retarget", "tie", "empty", "primary", "lead", "outside", "dead", "switch")
        units = 4 if lose_target else 2
        lines.append("new " + hexwords(words(WorldConfig(units, 64, 64, 20, 20, 123, tick))))
        lines.append(f"randomSeed {rng.getrandbits(32):08x}")
        x, y = rng.uniform(100, 200), rng.uniform(200, 300)
        distance = 20 if case == "lethal" else rng.uniform(65, 108)
        for identity in range(1, units + 1):
            shooter = identity == 1
            flags = UnitFlags.ORDERABLE | UnitFlags.MOBILE | UnitFlags.ACTIVE
            profile = TargetProfile(target_classes=1)
            if shooter:
                flags |= UnitFlags.AUTO_TARGET
                profile.flags = TARGET_ATTACK_ENABLED | TARGET_RANGE_LIMITED | TARGET_SEARCH_ENABLED
                profile.attack_classes, profile.attack_range = 3, 160
                if lose_target: profile.flags &= ~TARGET_SEARCH_ENABLED
            elif flight and identity == 2:
                flags |= UnitFlags.AIRBORNE
                profile.target_classes = 2
            dx = 0 if shooter else distance
            if identity >= 3:
                dx = 55 if identity == 3 or case == "tie" else 80
                if case == "primary": dx = 22 if identity == 3 else 18
                if case == "empty": dx = 450
                if case == "outside": dx = 180 if identity == 3 else 290
                if case == "lead": dx = 132 if identity == 3 else 150
                if case == "retarget" and identity == 3: profile.flags = TARGET_UNTARGETABLE
            unit = UnitState(id=identity, team=int(not shooter), radius=rng.uniform(8, 18), mass=100, flags=flags,
                             motion=Motion(x=x + dx, y=y, y_scale=1))
            health = HealthState(health=600, max_health=600, build_progress=1, last_damage_ms=-9999)
            if not shooter:
                if case == "shield": health.shield = health.max_shield = 80
                if case == "repair": health.health = 440
                if case == "lethal": health.health = 25
            lines.append("add " + hexwords(words(unit) + words(health)) + " 1 1")
            lines.append(f"targetProfile {identity} " + hexwords(words(profile)))
        if case == "height" or flight:
            lines.append("pose 2 " + hexwords([bits(x + distance), bits(y), bits(18 if flight else 23), 0, 0]))
        stats = CombatStats(random_counter=rng.getrandbits(32), damage_dealt=2.5, kills=1)
        primary = 2 if lose_target else 0
        lines += ["combatStats 1 " + hexwords(words(stats)), f"targets 1 {primary} {count} {count}" + " 0" * count]
        states, runtime, weapons = [], [], []
        for i in range(count):
            motion = TurretMotion(angle=20 if case == "locked" else 0, turn_speed=4, turn_acceleration=-1)
            states += words(TurretState(motion=motion))
            slot = TurretRuntime(lock_timer=-2 if case == "locked" else 0, aim_tolerance=5,
                                 reload_delay=3 if case == "salvo" else 9, recoil_distance=-2, recoil_out=4,
                                 recoil_return=12, linked_turret=0 if i and case == "linked" else -1,
                                 flags=TURRET_RETURN_TO_IDLE)
            if case == "continuous" and not i: slot.reload_timer = 3
            if case == "direct": slot.aim_x, slot.aim_y = -1.5, 2.75
            if flight:
                slot.reload_delay = 25 if case == "switch" else 70
                slot.aim_x, slot.aim_y = 1.25, -2
            runtime += words(slot)
            weapon = WeaponState(warmup_delay=3 if case in ("warmup", "continuous", "decay") else 0,
                                 warmup_decay=.25 if i else .5, reload_extra=2.5 if case == "extra" else 0,
                                 barrel_length=12 + 3*i, spread=.6, projectile_speed=0 if case == "zero" else 5 + i,
                                 projectile_lifetime=3 if case == "expire" else 60,
                                 damage=-25 if case == "repair" else 40, flags=WEAPON_ENABLED)
            if case == "disabled": weapon.flags = 0
            if case == "continuous": weapon.flags |= WEAPON_CONTINUOUS_WARMUP
            if i: weapon.flags |= WEAPON_ALTERNATE
            weapons += words(weapon)
        lines += [f"turretRuntime 1 {count} " + hexwords(states + runtime),
                  f"weapons 1 {count} " + hexwords(weapons)]
        deltas = (0, .5, 1, 2, 1.5, 3, 2, 1, 4, 1, 2, 3, 4, 1, 5, 7)
        if flight:
            trajectory = ProjectileFlight(5, .1, 10, 15, 2, 120, 15, FLIGHT_BALLISTIC | FLIGHT_RETARGET)
            ammo = WeaponAmmo(2, AMMO_ENABLED | AMMO_FROM_CENTER | AMMO_NO_AIM_OFFSET, .5, 190, 50, trajectory)
            if case in ("accelerate", "decelerate"):
                ammo.flags = AMMO_ENABLED
                ammo.flight.flags = 0
                ammo.speed, ammo.flight.target_speed = (8, 2) if case == "decelerate" else (1, 6)
                ammo.flight.acceleration = .75
            if case == "climb": ammo.flight.vertical_speed = -1
            if case == "expire": ammo.lifetime = 7
            if case == "mask": ammo.target_classes = 1
            if case == "dead": ammo.flight.flags &= ~FLIGHT_RETARGET
            if case == "lead": ammo.flight.retarget_lead = 35
            if case == "outside": ammo.flight.retarget_radius = 200
            lines.append(f"ammo 1 {count} " + hexwords(words(ammo) * count))
            deltas += (2, 2.5, 3, 2, 4, 6, 1, 1, 3)
        lines.append("dump")
        for frame, delta in enumerate(deltas):
            if lose_target and frame == 3:
                lines.append("kill 2 148")
                if case in ("primary", "switch"):
                    lines.append("targets 1 3 1 1 3")
            if case == "moving" and frame in (5, 10):
                lines.append("pose 2 " + hexwords([bits(x + distance), bits(y + 2*frame), bits(25) if flight else 0, 0, 0]))
            if case == "decay" and frame == 3:
                lines.append("pose 2 " + hexwords([bits(1100), bits(y), 0, 0, 0]))
            lines += [f"step {bits(delta):08x}", "dump"]
    return lines


def economy_step_cases(seed, scenes):
    """以原版建筑真实更新核对收入余量、双精度余额、AI 倍率与付款。"""
    rng = random.Random(seed)
    lines = []
    buildings = [(INCOME_EXTRACTOR, level) for level in (1, 2, 3)]
    buildings += [(INCOME_FABRICATOR, level) for level in (1, 2, 3)] + [(INCOME_COMMAND_CENTER, 1)]
    payments = {1: 0, 4: .0625, 6: 11.375, 9: 1e9}
    for scene in range(scenes):
        lines.append("new " + hexwords(words(WorldConfig(len(buildings), 64, 64, 20, 20, 100, scene))))
        for identity, (kind, level) in enumerate(buildings, 1):
            team = (identity - 1) % 2
            unit = UnitState(id=identity, team=team, radius=12, mass=3000, flags=UnitFlags.ORDERABLE | UnitFlags.ACTIVE,
                             motion=Motion(x=identity * 100, y=120, y_scale=1))
            health = HealthState(health=100, max_health=100, build_progress=1, last_damage_ms=-9999)
            if scene % 4 == 1 and identity == 2: health.build_progress = .5
            if scene % 4 == 2 and identity == 5: unit.flags |= UnitFlags.TRANSPORTED
            if scene % 4 == 3 and identity == 6: health.dead = 1
            timer = (9.9, 9.91, 0, -.05, 20, 1)[identity - 1] if identity < 7 else rng.uniform(-1, 10)
            income = IncomeState(kind, level, timer)
            lines.append("producer " + hexwords(words(unit) + words(health) + words(income)))
        for team in (1, 0):
            start = (4000.125, -1.5, 999999998.875, 0.0, 16777216.125, 7.375)[(scene + team) % 6]
            account = TeamEconomy(start, rng.uniform(-100, 100), (998, 0, 2147483646)[scene % 3],
                                  (0, -3, -2, -1, 1, 2, 3)[(scene + 2*team) % 7])
            lines.append(f"teamEconomy {team} " + hexwords(words(account)))
        multiplier = (1, 1.1, 0, .5, 2.5, 1.75)[scene % 6]
        lines += [f"incomeMultiplier {bits(multiplier):08x}", "dump"]
        for i, delta in enumerate((0, .1, .5, 9.9, 10, 35, 0, 1, 2.25, 8, 17, 4, 1, 1)):
            if i == 3: lines.append(f"credit 0 {bits(7.625):08x}")
            if i in payments:
                lines.append(f"spend {i % 2} " + hexwords(words(C.c_double(payments[i]))))
            if i == 7: lines.append(f"incomeMultiplier {bits(1.375):08x}")
            if i == 8: lines.append("income 1 " + hexwords(words(IncomeState(INCOME_EXTRACTOR, 3, 6.75))))
            lines += [f"step {bits(delta):08x}", "dump"]
    return lines


def upgrade_step_cases(seed, scenes):
    """用四种真实升级动作覆盖扣款、取消、换单、暂停、跨等级和同帧收入。"""
    rng = random.Random(seed)
    lines = []
    tiers = ((INCOME_EXTRACTOR, 1, 800), (INCOME_EXTRACTOR, 2, 1000),
             (INCOME_FABRICATOR, 1, 800), (INCOME_FABRICATOR, 2, 1300))
    for scene in range(scenes):
        lines.append("new " + hexwords(words(WorldConfig(4, 64, 64, 20, 20, 100, scene))))
        for identity, (kind, level, maximum) in enumerate(tiers, 1):
            unit = UnitState(id=identity, team=(identity - 1) % 2, radius=12, mass=3000,
                             flags=UnitFlags.ORDERABLE | UnitFlags.ACTIVE,
                             motion=Motion(x=identity * 100, y=120, y_scale=1))
            if scene % 8 == 5 and identity == 2:
                unit.flags |= UnitFlags.TRANSPORTED
            progress = .5 if scene % 8 == 6 and identity == 3 else 1
            health = HealthState(health=maximum - rng.uniform(0, 400), max_health=maximum,
                                 build_progress=progress, last_damage_ms=-9999)
            income = IncomeState(kind, level, rng.uniform(-1, 10))
            lines.append("producer " + hexwords(words(unit) + words(health) + words(income)))
        for team, exact in enumerate((4200, 7500)):
            start = (25000.125, exact, exact - .125, 0, 999999998.875, 30000)[scene % 6]
            account = TeamEconomy(start, rng.uniform(-500, 500), 995, (0, -2, 2, 3)[(scene + team) % 4])
            lines.append(f"teamEconomy {team} " + hexwords(words(account)))
        lines += [f"incomeMultiplier {bits((1, 1.25, 0, 2.5)[scene % 4]):08x}", "dump"]
        lines += ["upgrade 1 2 0", "upgrade 2 3 0", "upgrade 3 2 0", "upgrade 4 3 0", "dump",
                  "upgrade 1 2 0", "upgrade 3 3 0", "upgrade 4 2 1", "dump"]
        for i, delta in enumerate((0, .25, 6.75, 1, 0, 1658, 1, 1, 1666, .5, 1, 1666, 1, 1667, 1667)):
            if i == 3:
                lines += ["upgrade 1 2 1", "upgrade 1 2 1", "upgrade 4 3 1", "dump", "upgrade 1 2 0", "dump"]
            if i == 4:
                lines += ["upgrade 4 3 0", "dump"]
            if i == 8:
                lines += ["upgrade 1 3 0", "dump"]
            if i == 11:
                lines += ["upgrade 3 3 0", "upgrade 2 3 0", "dump"]
            lines += [f"step {bits(delta):08x}", "dump"]
    return lines


def production_step_cases(seed, scenes):
    """指挥中心真实生产，逐帧核对出厂顺序、人口、移动命令、地形计时和余额。"""
    rng = random.Random(seed)
    lines = []
    for scene in range(scenes):
        lines.append("new " + hexwords(words(WorldConfig(8, 8, 8, 100, 100, 100, scene))))
        # 水面出厂场景中部分单位在忽略阻挡期间越过水陆边界。
        water = scene % 5 == 4
        shore = water and scene % 2
        ground = [3 if water and (not shore or tile % 8 < 3) else 1 for tile in range(64)]
        lines.append("tiles 64" + "".join(f" {flags} 0 0 0 0 0" for flags in ground))
        for identity in (1, 2):
            motion = Motion(x=identity * 230 + rng.uniform(-20, 20), y=290 if shore else 230 + rng.uniform(-20, 20), y_scale=1)
            unit = UnitState(id=identity, team=0, radius=30, mass=3000, flags=UnitFlags.ORDERABLE | UnitFlags.ACTIVE,
                             motion=motion)
            health = HealthState(health=4000, max_health=4000, build_progress=1, last_damage_ms=-9999)
            income = IncomeState(INCOME_COMMAND_CENTER, 1, rng.uniform(-1, 10))
            lines.append("producer " + hexwords(words(unit) + words(health) + words(income)))
        start = (3500.125, 1500, 1499.875, 499.875, 9000.25)[scene % 5]
        account = TeamEconomy(start, 700.25, 989, (0, 1, -2)[scene % 3])
        lines += ["teamEconomy 0 " + hexwords(words(account)), "incomeMultiplier 3f800000",
                  f"unitLimit 0 {(4, 2, 3, 1, 5)[scene % 5]}", "dump"]
        rally = hexwords(words(Vec2(rng.uniform(150, 620), rng.uniform(510, 600))))
        lines += [f"rally 1 {rally}", "produceBuilder 1 0", "produceBuilder 2 0", "produceBuilder 1 0",
                  "produceBuilder 2 0", "dump"]
        for i, delta in enumerate((0, 1, 7, 11, 480, 1, .5, 1, 2, 6, 5, 10, 2, 5, 1, 1, 1)):
            if i == 2:
                lines += ["produceBuilder 1 1", "produceBuilder 1 0", "dump"]
            if i == 3:
                lines += ["unitLimit 0 1", "produceBuilder 1 0", "dump", "unitLimit 0 5"]
            if i == 4 and scene % 2:
                lines += ["clearRally 1", f"rally 2 {rally}"]
            if i == 7:
                lines += ["produceBuilder 2 1", "produceBuilder 2 1", "dump"]
            lines += [f"step {bits(delta):08x}", "dump"]
    return lines


def repair_step_cases(seed, scenes):
    """生产建造者后替换驶离命令，核对施工、分批结算、资源短缺和完工修复。"""
    rng = random.Random(seed)
    lines = []
    for scene in range(scenes):
        case = scene % 12
        kind = (INCOME_EXTRACTOR, INCOME_FABRICATOR, INCOME_COMMAND_CENTER)[case % 3]
        level = 1 if kind == INCOME_COMMAND_CENTER else 1 + scene // 12 % 3
        water = case == 6
        tile = 20 if case == 2 else 100
        lines.append("new " + hexwords(words(WorldConfig(8, 8, 8, tile, tile, 100, scene))))
        lines.append("tiles 64" + (" 3 0 0 0 0 0" if water else " 1 0 0 0 0 0") * 64)
        x = (80 if case == 2 else 300) + rng.uniform(-5, 5)
        offset = 47 if case == 1 else 0
        y = 548 if water else 124 if case == 2 else 460 + rng.uniform(-5, 5)
        progress = (1, .9975, .9995, .999, .95, .9999)[case % 6]
        producers = [(1, x, 24 if case == 2 else 400), (2, x + offset, y)]
        if case == 10:
            producers.append((3, x + 38, 400))
        for identity, px, py in producers:
            unit = UnitState(id=identity, team=0, radius=30, mass=3000, flags=UnitFlags.ORDERABLE | UnitFlags.ACTIVE,
                             motion=Motion(x=px, y=py, y_scale=1))
            health = HealthState(health=997 if identity == 2 else 4000, max_health=1000 if identity == 2 else 4000,
                                 build_progress=progress if identity == 2 else 1, last_damage_ms=-9999)
            income = IncomeState(kind, level) if identity == 2 else IncomeState(INCOME_COMMAND_CENTER, 1)
            lines.append("producer " + hexwords(words(unit) + words(health) + words(income)))
        account = TeamEconomy(500.125 if case == 4 else 4000.125)
        cost = 200000 if case == 4 else 1200 if case in (3, 5, 7, 10) else 0
        lines += ["teamEconomy 0 " + hexwords(words(account)), "incomeMultiplier 3f800000", "unitLimit 0 5",
                  f"paidBuild 2 {bits(progress):08x}", f"buildCost 2 {cost}", "produceBuilder 1 0"]
        builder = len(producers) + 1
        if case == 10:
            lines.append("produceBuilder 3 0")
        lines += [f"step {bits(499):08x}", f"step {bits(1):08x}", "dump", f"repair {builder} 2 0", "dump"]
        if case == 10:
            lines += ["repair 5 2 0", "dump"]
        if case == 7:
            lines += ["repair 3 2 1", "dump"]
        if case == 8:
            lines += ["transport 1 0", "transport 2 1", "transport 3 0", "dump"]
        for i, delta in enumerate((1, 1, 5, 25, 1, 1, 1, .5, 5, 10, 5, 5, 5, 2, 10, 5, 1, 8, 1, 1, 20, 20, 1, 1)):
            if i == 3 and case == 8:
                lines += ["transport 2 0", "repair 3 2 0"]
            if i == 6 and case == 4:
                lines += [f"credit 0 {bits(15000):08x}", "dump"]
            if i == 5 and case in (9, 10):
                lines += [f"clearOrders {builder}", "dump"]
            if i == 7 and case == 10:
                lines.append(f"repair {builder} 2 0")
            if i == 2 and case == 11:
                lines.append("repair 3 3 0")
            lines += [f"step {bits(delta):08x}", "dump"]
    return lines


def placement_step_cases(seed, scenes):
    """指挥中心出厂后在真实物件层选址，比较失败、重试、开工及完工收入。"""
    rng = random.Random(seed)
    lines = []
    for scene in range(scenes):
        case = scene % 12
        kind = INCOME_EXTRACTOR if case % 2 == 0 else INCOME_FABRICATOR
        lines.append("new " + hexwords(words(WorldConfig(8, 12, 12, 20, 20, 100, scene))))
        tiles = (MapTile * 144)()
        for tile in tiles:
            tile.ground.flags = 1
        if (kind == INCOME_EXTRACTOR and case != 2) or case == 3:
            tiles[5 * 12 + 8].item.flags = 65
        if case == 5:
            tiles[6 * 12 + 8].ground.flags = 3
        if case == 8:
            tiles[5 * 12 + 8].ground.flags = 3
        lines.append("tiles 144 " + " ".join(str(value) for value in bytes(tiles)))
        center = UnitState(id=1, team=0, radius=30, mass=3000, flags=UnitFlags.ORDERABLE | UnitFlags.ACTIVE,
                           motion=Motion(x=110, y=90, y_scale=1))
        health = HealthState(health=4000, max_health=4000, build_progress=1, last_damage_ms=-9999)
        income = IncomeState(INCOME_COMMAND_CENTER, 1, rng.uniform(-1, 9))
        account = TeamEconomy(1100.125 if case in (4, 7) else 5000.125)
        lines += ["placedProducer " + hexwords(words(center) + words(health) + words(income)),
                  "footprint 1 41200000 41200000 -1 -1 1 1 -1 -1 1 2", "buildings 0"]
        builder = 2
        if case == 1:
            # 新建筑和残骸同帧一进一出，单看对象总数无法识别本帧新建的单位。
            wreck = UnitState(id=2, team=0, radius=10, mass=3000, flags=UnitFlags.MOBILE | UnitFlags.ORDERABLE | UnitFlags.ACTIVE,
                              motion=Motion(x=110, y=170, y_scale=1))
            lines += ["add " + hexwords(words(wreck) + words(health)) + " 1 0", "kill 2 100"]
            builder = 3
        lines += ["teamEconomy 0 " + hexwords(words(account)), "incomeMultiplier 3f800000", "unitLimit 0 5",
                  "produceBuilder 1 0", f"step {bits(499):08x}", f"step {bits(1):08x}"]
        x, y = 110 + rng.uniform(0, 10), 170 + rng.uniform(0, 4)
        if case == 9:
            y = 135
        if case == 11:
            x, y = 155, 150
        command = f"build {builder} {kind} " + hexwords(words(Vec2(x, y)))
        lines += [command + " 0", "dump"]
        for i, delta in enumerate((1, 1, 5, 12, 1, 25, 5, 20, 30, 5, 500, 490, 10, 720, 1, 1)):
            if i == 1 and case in (6, 11):
                lines += [command + " 0", "dump"]
            if i == 2 and case == 4:
                lines += [f"credit 0 {bits(200):08x}", "dump"]
            if i == 2 and case == 10:
                lines += [command + " 1", "dump"]
            lines += [f"step {bits(delta):08x}", "dump"]
    return lines


def reclaim_step_cases(seed, scenes):
    """同队回收、错误归属、低生命保护、退款和同帧移除。"""
    rng = random.Random(seed)
    lines = []
    for scene in range(scenes):
        case = scene % 12
        if case == 11:
            # 验证新建单位被回收后仍可观察其死亡记录和生产者引用。
            lines += placement_step_cases(seed + scene, 1)
            lines += ["reclaim 2 3 0", "dump"]
        else:
            kind = (INCOME_EXTRACTOR, INCOME_FABRICATOR, INCOME_COMMAND_CENTER)[case % 3]
            level = 1 if kind == INCOME_COMMAND_CENTER else 1 + scene // 12 % 3
            progress = (.25, .8, 1, .5, 1, .125, 1, 1, 1, .225, 1)[case]
            team = int(case == 8)
            y = 210 if case == 6 else 150
            lines.append("new " + hexwords(words(WorldConfig(6, 12, 12, 20, 20, 100, scene))))
            lines.append("tiles 144" + (" 3 0 0 0 0 0" if case == 6 else " 1 0 0 0 0 0") * 144)
            for identity in (1, 2):
                unit = UnitState(id=identity, team=team if identity == 2 else 0, radius=30, mass=3000,
                                 flags=UnitFlags.ORDERABLE | UnitFlags.ACTIVE, motion=Motion(x=110, y=90, y_scale=1))
                income = IncomeState(INCOME_COMMAND_CENTER, 1, rng.uniform(-1, 9))
                health = HealthState(4000, 4000, build_progress=1, last_damage_ms=-9999)
                area = "-1 -1 1 1 -1 -1 1 2"
                if identity == 2:
                    unit.motion.x += rng.uniform(-9, 9)
                    unit.motion.y = y
                    income = IncomeState(kind, level, rng.uniform(-1, 9))
                    health = HealthState(320 if case in (3, 4) else 800, 800, build_progress=progress, last_damage_ms=-9999)
                    if kind == INCOME_EXTRACTOR:
                        area = "0 -1 0 0 0 -1 0 0"
                    elif kind == INCOME_FABRICATOR:
                        area = "-1 -1 1 1 -1 -1 1 1"
                lines.append("placedProducer " + hexwords(words(unit) + words(health) + words(income)))
                lines.append(f"footprint {identity} 41200000 41200000 {area}")
            lines.append("buildings 0")
            for owner in range(team + 1):
                lines.append(f"teamEconomy {owner} " + hexwords(words(TeamEconomy(20000.125, ai_difficulty=scene % 4))))
            lines.append("incomeMultiplier 3fa00000")
            lines += [f"unitLimit {owner} 5" for owner in range(team + 1)]
            lines += [f"paidBuild 2 {bits(progress):08x}", "produceBuilder 1 0",
                      f"step {bits(499):08x}", f"step {bits(1):08x}"]
            if case in (5, 9, 10):
                lines.append("buildCost 2 1200")
            if case == 7 and level < 3:
                lines.append(f"upgrade 2 {level + 1} 0")
            lines += ["reclaim 3 2 0", "dump"]
            if case == 1:
                lines += ["repair 3 2 1", "dump"]
        for delta in (1, 30, 1, 5, 62, 1, .5, 1, 25, 30, 100, 300, 500, 1, 1):
            lines += [f"step {bits(delta):08x}", "dump"]
    return lines


def building_cases(seed, scenes, targets=False):
    rng = random.Random(seed)
    lines = []
    for scene in range(scenes):
        cfg = WorldConfig(6, 16, 16, 20, 20, scene, 0)
        lines.append("new " + hexwords(words(cfg)))
        # 初始八种移动层直接提供给双方；只比较真实死亡引发的地图变化。
        layers = []
        for kind in range(8):
            cells = (TileCost * 256)()
            for cell in cells:
                cell.clearance = -1 if kind in (0, 2, 3) else 4
            layers += words(cells)
        lines.append("layers 256 " + hexwords(layers))
        for identity in range(1, 7):
            u = UnitState(id=identity, team=identity % 2, flags=1026, radius=10, mass=3000)
            u.motion.x = 30 + (identity % 3) * 100
            u.motion.y = 90 + (identity // 3) * 80
            u.motion.y_scale = 1
            h = HealthState(health=100, max_health=100, build_progress=1 if identity % 3 else .5)
            policy = 4 | ((identity + scene) % 2)
            lines.append("add " + hexwords(words(u) + words(h)) + f" {policy} 1")
            movement = [-1, -1, rng.randrange(2), rng.randrange(2)]
            placement = [-2, -2, 2, 2]
            lines.append(f"footprint {identity} " + hexwords([bits(10), bits(10)]) + " " +
                         " ".join(map(str, movement + placement)))
        if targets:
            for identity in range(1, 7):
                lines.append(f"targets {identity} {identity % 6 + 1} 1 2 {identity} {identity % 6 + 1}")
        lines += ["buildings 0", "dump"]
        for identity in range(1, 7):
            lines += [f"damage {identity} {identity % 6 + 1} {bits(200):08x} {scene + identity}", "dump"]
            if identity == 1:
                # 用同一已死亡对象耗尽配额，后续建筑死亡必须按原版延期更新。
                lines += [f"kill 1 {scene}" for _ in range(49)] + ["dump"]
            lines += [f"kill {identity} -1", "dump", f"erase {identity} 0", "dump"]
        lines += ["buildings 0", "dump"]
    return lines


def attachment_cases(seed, scenes, targets=False):
    rng = random.Random(seed)
    lines = []
    times = [-2147483648, -1, 0, 777, 2147483647]
    for scene in range(scenes):
        time = times[scene % len(times)]
        lines.append("new " + hexwords(words(WorldConfig(8, 64, 64, 20, 20, time, 0))))
        for identity in range(1, 9):
            custom = identity <= 3
            unit = UnitState(id=identity, team=identity % 3, flags=1035 if custom else 1039, radius=8, mass=100)
            unit.motion.x, unit.motion.y, unit.motion.y_scale = identity * 20 + 100, 100, 1
            unit.motion.heading = rng.uniform(-180, 180)
            if not custom:
                unit.motion.speed, unit.motion.turn_speed = 1.5, 1.9
            health = HealthState(health=100, max_health=100, build_progress=1, last_damage_ms=-9999)
            policy = (2 if custom else 0) | ((identity + scene) % 2)
            registered = int((identity + scene) % 3 != 0)
            lines.append(("custom " if custom else "add ") + hexwords(words(unit) + words(health)) + f" {policy} {registered}")
        lines += ["attachments 1 1 4 0 1 0 0", "attachments 2 1 3 0 1 0", "attachments 3 0 0"]
        if targets:
            for identity in range(1, 9):
                lines.append(f"targets {identity} 8 2 3 8 7 6")
        for identity in range(4, 9):
            lines.append(f"move {identity} " + hexwords([bits(200), bits(100)]))
        lines.append(f"form {scene % 2} 5 4 5 6 7 8")
        lines += ["dump", f"attach 1 4 3 {time}", "dump", f"detach 4 {time}", "dump",
                  f"attach 1 4 3 {time}", f"attach 1 2 0 {time}", f"attach 2 5 2 {time}",
                  f"attach 2 6 1 {time}", f"attach 1 3 1 {time}", "dump",
                  f"damage 4 8 {bits(200):08x} {time}", "dump", f"attach 1 7 3 {time}", "dump"]
        action = ("kill", "remove", "damage")[scene % 3]
        lines += [(f"damage 1 8 {bits(200):08x} -77" if action == "damage" else f"{action} 1 -77"), "dump",
                  "kill 1 90", "dump", "erase 1 91", "dump", "kill 3 92", "dump", "remove 6 93", "dump"]
    return lines


def transform_cases(seed, scenes, targets=False, inherit=False, transport=False):
    """对真实挂载组件采样空间状态，覆盖时间回绕、空槽及嵌套顺序。"""
    rng = random.Random(seed)
    lines = []
    for scene in range(scenes):
        start = (-2147483648, -1, 0, 777, 2147483600)[scene % 5]
        duration = (0, 500, 500.9, 2147483648)[scene % 4]
        lines.append("new " + hexwords(words(WorldConfig(4, 64, 64, 20, 20, start, 0))))
        for identity in range(1, 5):
            unit = UnitState(id=identity, team=identity % 2, flags=1035, radius=8, mass=100)
            unit.motion.x, unit.motion.y, unit.motion.y_scale = 100 + identity * 20, 100, 1
            health = HealthState(health=100, max_health=100, build_progress=1, last_damage_ms=-9999)
            lines.append("custom " + hexwords(words(unit) + words(health)) + " 3 1")
            lines.append(f"targets {identity} 0 0 0")
            lines.append(f"pose {identity} " + hexwords([bits(unit.motion.x), bits(100), bits(identity * 7), bits(rng.uniform(-180, 180)), scene % 2]))
        for identity in (1, 2):
            lines.append(f"attachments {identity} 1 3 0 1 0")
            transforms = [AttachmentTransform(rng.uniform(-50, 50), rng.uniform(-50, 50), rng.uniform(-20, 20),
                duration, rng.uniform(-180, 180), rng.uniform(-180, 180), (scene + i) % 2, int((scene + i) % 3 == 0)) for i in range(3)]
            lines.append(f"transforms {identity} 3 " + hexwords([v for t in transforms for v in words(t)]))
            if inherit:
                lines.append(f"attachmentTargets {identity} 3 " + " ".join(str((scene + identity + i) % 4) for i in range(3)))
        if inherit:
            for identity in range(1, 5):
                lines.append(f"targetTimer {identity} {bits(-0.0):08x}")
        if transport:
            lines.extend(f"transport {identity} 0" for identity in range(1, 5))
        lines += [f"attach 1 2 2 {start}", f"attach 2 3 1 {start}", f"attach 1 4 0 {start}", "dump"]
        for frame, elapsed in enumerate((0, 1, 499, 500, 501, 1000)):
            now = C.c_int32(start + elapsed).value
            heading = (179, -179, 540, -540, .01, -.01)[frame]
            lines.append("pose 1 " + hexwords([bits(100 + frame * 3), bits(120 - frame), bits(30 + frame), bits(heading), frame % 2]))
            if inherit:
                for identity in range(1, 5):
                    lines.append(f"targets {identity} {(0, 4, 1, 3)[(scene + frame + identity) % 4]} 0 0")
                    lines.append(f"targetTimer {identity} {bits((0.0, -0.0, 7.0, -3.0)[frame % 4]):08x}")
            if transport:
                # 包括父为空、子已由挂载父运输、已有其他运输父和嵌套传播。
                states = ((4, 0, 0, 0), (4, 3, 2, 1), (0, 1, 2, 1), (0, 3, 4, 2), (4, 0, 0, 0), (0, 0, 0, 0))
                for identity, parent in enumerate(states[(scene + frame) % len(states)], 1):
                    lines.append(f"transport {identity} {parent}")
            parents = (1, 2) if scene % 2 else (2, 1)
            for identity in parents:
                lines += [f"updateAttachments {identity} {now} {bits((0, .5, 1, 3)[frame % 4]):08x}", "dump"]
        lines += [f"detach 4 {now}", f"detach 2 {now}", f"updateAttachments 1 {now} 3f800000", "dump"]
    return lines


def build_cases(seed, scenes):
    """用真实创建组件和普通挂载对照建造进度、已结算进度、队伍登记及挂载时间。"""
    rng = random.Random(seed)
    lines = []
    starts = (-0.0, .375, 1 - 2**-24, 1.0, 1.25, -.25)
    for scene in range(scenes):
        now = (0, 123, 2147483600)[scene % 3]
        lines.append("new " + hexwords(words(WorldConfig(4, 64, 64, 20, 20, now, 0))))
        levels = (starts[scene % len(starts)], 1.0, .125, .5)
        for identity, progress in enumerate(levels, 1):
            unit = UnitState(id=identity, team=0, flags=1035, radius=8, mass=100)
            unit.motion.x, unit.motion.y, unit.motion.y_scale = (140 if identity == 1 else 0), 0, 1
            health = HealthState(health=100, max_health=100, build_progress=progress, last_damage_ms=-9999)
            registered = int(identity not in (1, 4) or scene % 2)
            lines.append("custom " + hexwords(words(unit) + words(health)) + f" 3 {registered}")
            if identity != 4:
                lines.append(f"paidBuild {identity} {bits(rng.random()):08x}")
        lines.append("attachments 1 1 3 1 1 1")
        transforms = [AttachmentTransform(height=i + 1, blend_duration_ms=500) for i in range(3)]
        lines.append("transforms 1 3 " + hexwords([v for t in transforms for v in words(t)]))
        # 变换夹具会关闭其他组件开关，这里显式装入三个槽各自的继承策略。
        lines.append(f"attachmentBuild 1 3 {int(scene % 4 != 1)} 1 {int(scene % 4 != 2)}")
        lines += ["dump", "attachCreated 1 3 2 0 3", "dump", f"attach 1 4 1 {now}", "dump",
                  f"updateAttachments 1 {now} 00000000", "dump"]
        for progress in (-0.0, rng.random(), 1 - 2**-24, 1.25, 1.5, .25):
            now = C.c_int32(now + 100).value
            lines += [f"buildProgress 1 {bits(progress):08x}", f"updateAttachments 1 {now} 3f800000", "dump"]
    return lines


def cargo_transfer_cases(seed, scenes):
    """直接装入、首项移出和双向事件；独立改变运输父与货舱以覆盖不一致快照。"""
    rng = random.Random(seed)
    lines = []
    for scene in range(scenes):
        lines.append("new " + hexwords(words(WorldConfig(4, 64, 64, 20, 20, scene, 0))))
        for identity in range(1, 5):
            unit = UnitState(id=identity, team=identity % 2, flags=1035, radius=8, mass=100)
            unit.motion.x, unit.motion.y, unit.motion.y_scale = 100 + identity * 20, 100, 1
            health = HealthState(health=100, max_health=100, build_progress=1, last_damage_ms=-9999)
            lines.append("custom " + hexwords(words(unit) + words(health)) + " 3 0")
            lines.append(f"transport {identity} 0")
            kinds = [6, 7, 4, 5, 3, rng.choice((4, 5, 6, 7))]
            rng.shuffle(kinds)
            listeners = [EventListener(kind, 1, 2, 2 if kind==7 else 0, rng.choice([1, 2, -3, .25]))
                         for kind in kinds]
            lines.append(f"events {identity} " + hexwords(words(EventState(identity, 0, len(listeners))) +
                         [v for listener in listeners for v in words(listener)]))
        a, b, c = rng.sample((2, 3, 4), 3)
        lines += ["cargo 1 0", "dump", f"loadCargo 1 {a}", "dump", f"loadCargo 1 {b}", "dump",
                  f"loadCargo 1 {a}", "dump", "process", "dump", f"removeCargo 1 {a}", "dump",
                  f"loadCargo {c} {b}", "dump", f"removeCargo 1 {b}", "dump", f"removeCargo {c} {b}", "dump",
                  f"transport {c} 1", f"removeCargo 1 {c}", "dump", "process", "dump"]
    return lines


def transport_rules_command(identity, capacity=0, slots=1, flags=0, mask=0, tags=(), accepted=()):
    state = TransportRules(capacity, slots, flags, mask, len(tags), len(accepted))
    return f"transportRules {identity} " + hexwords(words(state) + list(tags) + list(accepted))


def cargo_load_cases(seed, scenes):
    """用相同候选逐项切换限制，记录原版查询、尝试、占格和成对事件。"""
    rng = random.Random(seed)
    lines = []

    def attempt(child, cross=0):
        lines.extend([f"canLoadCargo 1 {child} {cross}", "cargoSlots 1", "dump",
                      f"tryLoadCargo 1 {child} {cross}", "cargoSlots 1", "dump"])

    for scene in range(scenes):
        lines.append("new " + hexwords(words(WorldConfig(5, 64, 64, 20, 20, scene, 0))))
        team = -1 if scene % 3 == 0 else 1
        for identity in range(1, 6):
            building = identity == 5
            unit = UnitState(id=identity, team=2 if identity == 3 else team,
                             flags=1034 if building else 1035, radius=8, mass=100)
            unit.motion.x, unit.motion.y, unit.motion.y_scale = 100 + identity * 20, 100, 1
            health = HealthState(health=100, max_health=100, build_progress=.5 if identity == 2 else 1,
                                 last_damage_ms=-9999)
            payload = hexwords(words(unit) + words(health))
            if building:
                lines += ["add " + payload + " 4 0", "footprint 5 00000000 00000000 0 0 0 0 0 0 0 0"]
            else:
                listeners = [EventListener(kind, 1, 0, 0, rng.choice([1, 2, -3, .25])) for kind in (6, 7, 4, 5)]
                lines += ["custom " + payload + " 3 0", f"events {identity} " +
                          hexwords(words(EventState(identity, 0, 4)) + [v for item in listeners for v in words(item)])]
            lines.append(f"transport {identity} 0")
        movement = scene % 8
        tag = rng.randrange(100, 10000)
        lines += [transport_rules_command(1), transport_rules_command(2, slots=2, tags=(3, tag)),
                  transport_rules_command(3), transport_rules_command(4, capacity=1), f"movement 2 {movement}"]
        attempt(2)
        lines.append(transport_rules_command(1, 3, flags=TRANSPORT_UNLOADING))
        attempt(2)
        lines += [transport_rules_command(1, 3), "buildProgress 1 3f7fffff"]
        attempt(2)
        lines.append("buildProgress 1 3f800000")
        attempt(1)
        attempt(5)
        attempt(3)
        lines.append(transport_rules_command(1, 3, flags=TRANSPORT_ALLOW_NEUTRAL))
        attempt(3)
        if team == -1:
            lines.append("removeCargo 1 3")
        attempt(3, 1)
        lines += ["removeCargo 1 3", transport_rules_command(1, 3, flags=TRANSPORT_BLOCK_CARRIERS)]
        attempt(4)
        lines += [transport_rules_command(1, 3), "attachments 4 1 1 1", f"attach 4 2 0 {scene}"]
        attempt(2)
        lines += [f"detach 2 {scene}", transport_rules_command(1, 3, accepted=(1, 2))]
        attempt(2)
        lines.append(transport_rules_command(1, 3, mask=1 << ((movement + 1) % 8), accepted=(tag, 4)))
        attempt(2)
        lines.append(transport_rules_command(1, 3, flags=TRANSPORT_BLOCK_AIR_WATER))
        attempt(2)
        if movement not in (MOVE_AIR, MOVE_WATER):
            lines.append("removeCargo 1 2")
        lines.append(transport_rules_command(1, 3, mask=(1 << movement) | (1 << MOVE_LAND), accepted=(4, tag)))
        attempt(2)
        lines.append(transport_rules_command(1, 5))
        attempt(2)
        lines += ["removeCargo 1 2", "cargo 1 2 3 3", transport_rules_command(1, 3)]
        attempt(2)
        lines.append(transport_rules_command(1, 3, flags=TRANSPORT_COUNT_UNITS))
        attempt(2)
        lines += ["removeCargo 1 2", transport_rules_command(1, 3),
                  transport_rules_command(3, slots=(0, -1, 2147483647)[scene % 3])]
        attempt(4)
        lines += ["process", "cargoSlots 1", "dump"]
    return lines


def cargo_team_cases(seed, scenes):
    """同时比较队伍、登记、桶、计数与事件，覆盖舱单和挂载共享同一成员。"""
    rng = random.Random(seed)
    lines = []
    for scene in range(scenes):
        lines += ["new " + hexwords(words(WorldConfig(7, 64, 64, 20, 20, scene, 0))), "teamState"]
        for identity, team in enumerate((-1, 1, 2, 2, 2, 2, 2), 1):
            unit = UnitState(id=identity, team=team, flags=1035, radius=8, mass=100)
            unit.motion.x, unit.motion.y, unit.motion.y_scale = 100 + identity * 20, 100, 1
            health = HealthState(health=100, max_health=100, build_progress=.5 if identity == 3 else 1,
                                 last_damage_ms=-9999)
            listeners = [EventListener(kind, 1, 0, 0, rng.choice([1, 2, -3, .25])) for kind in (8, 6, 7, 4, 5, 2)]
            lines += ["custom " + hexwords(words(unit) + words(health)) + f" 3 {int(identity != 3)}",
                      f"events {identity} " + hexwords(words(EventState(identity, 0, len(listeners))) +
                                                      [v for item in listeners for v in words(item)]),
                      f"transport {identity} 0"]
        flags = TRANSPORT_ADOPT_TEAM | TRANSPORT_NEUTRAL_WHEN_EMPTY
        if scene % 2:
            flags |= TRANSPORT_KEEP_CARGO_TEAM
        lines += ["attachments 1 1 3 1 1 1", "attachmentKeepTeam 1 3 0 1 0",
                  f"attach 1 4 0 {scene}", f"attach 1 5 1 {scene}", f"attach 1 6 2 {scene}",
                  "cargo 1 4 3 3 6 7", "cargo 3 2 1 3", "cargo 2 1 5",
                  transport_rules_command(1, 8, flags=flags), "tryLoadCargo 1 2 0", "dump"]
        if scene % 3 == 1:
            lines.append(f"kill 7 {scene}")
        elif scene % 3 == 2:
            lines.append(f"remove 7 {scene}")
        lines += [transport_rules_command(1, 8, flags=flags | TRANSPORT_ALLOW_NEUTRAL),
                  "canLoadCargo 1 2 0", "dump", "tryLoadCargo 1 2 0", "dump", "removeCargo 1 2", "dump",
                  "clearCargo 1 0", "dump", "cargo 1 1 4", f"detach 4 {scene}", "dump", "process", "dump",
                  "loadCargo 1 2", "dump", "cargo 1 0", "dump", "removeCargo 1 2", "dump",
                  "loadCargo 1 5", "dump", "cargo 1 1 6", f"kill 1 {scene}", "dump", "process", "dump"]
    return lines


def cargo_cases(seed, scenes):
    """执行真实货舱补槽和解绑，比较成员顺序、运输引用及事件队列。"""
    rng = random.Random(seed)
    lines = []
    for scene in range(scenes):
        start = (-1, 0, 123, 2147483600)[scene % 4]
        lines.append("new " + hexwords(words(WorldConfig(6, 64, 64, 20, 20, start, 0))))
        for identity in range(1, 7):
            unit = UnitState(id=identity, team=identity % 2, flags=1035 if identity < 6 else 1032,
                             radius=8, mass=100)
            unit.motion.x, unit.motion.y, unit.motion.y_scale = 100 + identity * 20, 100, 1
            health = HealthState(health=100, max_health=100, build_progress=1, last_damage_ms=-9999)
            lines.append(("custom " if identity < 6 else "add ") + hexwords(words(unit) + words(health)) + " 3 0")
            if identity < 6:
                listeners = [EventListener(kind, 1, 0, 0, rng.choice([1, 2, -3])) for kind in (4, 5, 2)]
                lines.append(f"events {identity} " + hexwords(words(EventState(identity, 0, 3)) +
                             [v for listener in listeners for v in words(listener)]))
        for identity, count in ((1, 3), (2, 1)):
            lines.append(f"attachments {identity} 1 {count} " + " ".join(["1"] * count))
            transforms = [AttachmentTransform(x=rng.uniform(-25, 25), y=rng.uniform(-25, 25),
                          height=i + 1, blend_duration_ms=500) for i in range(count)]
            lines.append(f"transforms {identity} {count} " + hexwords([v for t in transforms for v in words(t)]))
        rules = (0, 0, 0) if scene % 6 == 0 else (1, scene % 2, 1)
        lines.append("attachmentCargo 1 3 " + " ".join(map(str, rules)))
        lines.extend(f"transport {identity} {1 if identity in (3, 4, 5) else 0}" for identity in range(1, 7))
        lines.append(f"attach 2 5 0 {start}")
        if scene % 6 == 3:
            lines.append(f"kill 4 {start}")
        members = [] if scene % 6 == 1 else [6, 1, 5, 4, 3, 2, 4]
        lines.append(f"cargo 1 {len(members)} " + " ".join(map(str, members)))
        lines.append("dump")
        for elapsed in (0, 1, 501):
            now = C.c_int32(start + elapsed).value
            lines += [f"updateAttachments 1 {now} 3f800000", "dump"]
        lines += [f"detach 3 {now}", "dump", "process", "dump",
                  f"updateAttachments 1 {now} 00000000", "dump"]
        # 清空预置货舱后再验旧死亡路径，避免将类型专属载具清理当作基础死亡。
        lines += ["cargo 1 0", "dump", f"kill 1 {now}", "dump", "process", "dump"]
    return lines


def health_death_cases(seed, scenes):
    """对照类型生命检查、受击与绕过检查的强制死亡，包括 binary32 邻界。"""
    rng = random.Random(seed)
    lines = []
    health_bits = [bits(100), bits(0.0), bits(-0.0), bits(-.5), bits(-1), 0xbf800001, bits(-1000000)]
    for scene in range(scenes):
        now = (-1, 0, 123, 2147483647)[scene % 4]
        lines.append("new " + hexwords(words(WorldConfig(4, 64, 64, 20, 20, now, 0))))
        for identity in range(1, 5):
            unit = UnitState(id=identity, team=0, flags=1035, radius=8, mass=100)
            unit.motion.x, unit.motion.y, unit.motion.y_scale = rng.uniform(100, 300), 200, 1
            health = HealthState(health=struct.unpack('<f', struct.pack('<I', health_bits[scene % len(health_bits)]))[0],
                                 max_health=100, build_progress=1, last_damage_ms=-9999)
            policy = 3 | (64 if identity != 4 else 0) | (24 if identity == 1 else 0)
            lines.append("custom " + hexwords(words(unit) + words(health)) + f" {policy} 1")
            lines.append(f"transport {identity} 0")
            listener = EventListener(1, 1, 0, 0, 7)
            lines.append(f"events {identity} " + hexwords(words(EventState(identity, 0, 1))+words(listener)))
        # 清舱会重定位货物；两端均在空间刷新后采样，并比较坐标原始位。
        lines += ["attachments 1 1 1 0", "transforms 1 1 " + hexwords(words(AttachmentTransform())),
                  "dump", f"check 1 {now}", "dump", f"damage 2 4 00000000 {now}", "dump",
                  f"kill 3 {now}", "dump", f"check 3 {now}", "dump", f"check 4 {now}", "dump",
                  f"damage 1 4 {bits(150):08x} {now}", "dump",
                  "cargo 1 1 2", "transport 2 1", "clearCargo 1 1", "dump", f"check 2 {now}", "dump",
                  f"attach 1 2 0 {now}", f"kill 1 {now}", "dump", "process", "dump"]
    return lines


def cargo_death_cases(seed, scenes):
    """保留非空货舱执行真实死亡/移除，并区分待死亡与后续死亡检查。"""
    rng = random.Random(seed)
    lines = []
    for scene in range(scenes):
        mode, kill = scene % 9, (scene // 9) % 2
        now = (-1, 0, 123, 2147483647)[scene % 4]
        lines.append("new " + hexwords(words(WorldConfig(5, 64, 64, 20, 20, now, 0))))
        policy = (0 if mode == 7 else 1) | 2 | 8 | (16 if kill else 0) | (32 if mode in (3, 8) else 0)
        for identity in range(1, 6):
            unit = UnitState(id=identity, team=identity % 2, flags=1035, radius=8, mass=100)
            unit.motion.x, unit.motion.y = rng.uniform(100, 300), rng.uniform(100, 300)
            unit.motion.heading, unit.motion.y_scale = rng.choice([0, -0.0, 90, -135, 720, 13.25]), 1
            health = HealthState(health=100, max_health=100,
                                 build_progress=.5 if mode in (6, 8) and identity == 1 else 1,
                                 last_damage_ms=-9999)
            lines.append("custom " + hexwords(words(unit) + words(health)) + f" {policy if identity==1 else 3} 1")
            listeners = [EventListener(kind, 1, 0, 0, kind) for kind in (1, 2, 4, 5)]
            lines.append(f"events {identity} " + hexwords(words(EventState(identity, 0, 4)) +
                         [v for listener in listeners for v in words(listener)]))
            lines.append(f"transport {identity} {1 if identity>1 else 0}")
        lines += ["attachments 1 1 2 1 0", "transforms 1 2 " + hexwords(words(AttachmentTransform())*2),
                  f"attach 1 2 0 {now}", f"attach 1 5 1 {now}"]
        members = [3, 2, 4, 3, 5]
        if mode == 5: members = [3, 1, 4, 1, 3]
        lines += [f"cargo 1 {len(members)} " + " ".join(map(str, members)), "dump"]
        if mode in (4, 5):
            lines += [f"clearCargo 1 {kill}", "dump"]
        else:
            operation = "remove" if mode == 0 else "kill"
            if mode == 2:
                lines.append(f"damage 1 0 {bits(150):08x} {now}")
            else:
                lines.append(f"{operation} 1 {now}")
            lines.append("dump")
        lines += ["process", "dump"]
        if mode == 3:
            lines += [f"erase 1 {now}", "dump"]
        for identity in (3, 4):
            lines += [f"check {identity} {now}", "dump"]
        lines += ["process", "dump"]
    return lines


def event_cases(seed, scenes, targets=False):
    rng = random.Random(seed)
    lines = []
    def configure(identity, type_id, energy, limit):
        listeners = [EventListener(1, 1, 1, 2, 7),
                     EventListener(2, 1, 1, 0, 16777216), EventListener(2, 1, 1, 0, -16777216),
                     EventListener(2, 1, 1, 2, 1), EventListener(3, 1, limit, 1, 1)]
        raw = words(EventState(type_id, energy, len(listeners)))
        for listener in listeners:
            raw += words(listener)
        return f"events {identity} " + hexwords(raw)
    for scene in range(scenes):
        time = (-2147483648, -1, 0, 777, 2147483647)[scene % 5]
        limit = (0, 1, 4, 100)[scene % 4]
        lines.append("new " + hexwords(words(WorldConfig(4, 64, 64, 20, 20, time, 0))))
        for identity in range(1, 5):
            unit = UnitState(id=identity, team=identity % 3, flags=1035, radius=8, mass=100)
            unit.motion.x, unit.motion.y, unit.motion.y_scale = 100 + identity * 20, 100, 1
            health = HealthState(health=100, max_health=100, build_progress=1, last_damage_ms=-9999)
            lines.append("custom " + hexwords(words(unit) + words(health)) + f" 3 {(identity + scene) % 2}")
            lines.append(configure(identity, 1, rng.choice([-0.0, 0.0, 2.0]), limit))
        # 目标必须在所有接收对象创建后绑定，才能比较真实事件行为。
        if targets:
            for identity in range(1, 5):
                lines.append(f"targets {identity} 4 2 3 4 3 2")
        lines += ["attachments 1 1 2 0 1", "attachments 2 1 1 0", "dump",
                  "emit 2 3 3", "emit 2 2 3", "dump", "process", "dump",
                  "emit 1 3 2", configure(1, 2, 0, limit), "dump", "process", "dump",
                  f"attach 1 2 0 {time}", f"attach 2 3 0 {time}", f"attach 1 4 1 {time}", "dump",
                  f"detach 3 {time}", "dump", "process", "dump", f"attach 2 3 0 {time}"]
        if scene % 2:
            lines += [f"damage 1 4 {bits(200):08x} {time}"]
        else:
            lines += [f"kill 1 {time}"]
        lines += ["dump", "process", "dump", f"kill 1 {time}", "dump", "process", "dump",
                  f"remove 4 {time}", "dump", "process", "dump"]
    return lines


def decode(tokens, layout):
    return layout.from_buffer_copy(struct.pack("<" + "I" * len(tokens), *(int(t, 16) for t in tokens)))


def death_fall_cases(seed, scenes):
    """运行真实坠落更新，覆盖跨零、漂移锁、液体层和货物创建顺序。"""
    rng = random.Random(seed)
    lines = []
    surfaces = [(1, 0, 0), (3, 0, 0), (9, 0, 0), (7, 0, 0),
                (1, 3, 0), (1, 0, 3), (0, 0, 3), (3, 0, 1), (1, 0, 65)]
    for scene in range(scenes):
        slow, keep = scene % 2, (scene // 2) % 2
        cfg = WorldConfig(2, 4, 4, 20, 20, 100, 0)
        lines.append("new " + hexwords(words(cfg)))
        flags = surfaces[(scene // 4) % len(surfaces)]
        tiles = " ".join(str(v) for _ in range(16) for flag in flags for v in (flag, 0))
        lines.append("tiles 16 " + tiles)
        unit = UnitState(id=1, flags=1027 | (4 if scene % 7 else 0), radius=1, mass=1)
        unit.motion.x, unit.motion.y = 35, 35
        unit.motion.y_scale = .3  # 预测位移不使用生前的 y_scale。
        unit.motion.speed = rng.choice([.8, 1.5, 2])
        unit.motion.heading, unit.motion.target_heading = 30, -80
        unit.motion.throttle = rng.choice([0, -.5, 1])
        unit.motion.vx, unit.motion.vy = rng.choice([0, .3]), rng.choice([0, -.2])
        unit.motion.inertia, unit.motion.strafe = (scene // 3) % 2, (scene // 5) % 2
        health = HealthState(health=100, max_health=100, build_progress=1, last_damage_ms=-9999)
        policy = (1 if slow or keep else 0) | 8 | 16 | (32 if slow else 0)
        parent = "custom " + hexwords(words(unit) + words(health)) + f" {policy} 1"
        cargo = UnitState(id=2, flags=1027, radius=1, mass=1)
        cargo.motion.y_scale = 1
        child = "add " + hexwords(words(cargo) + words(health)) + " 0 1"
        lines += [child, parent] if scene % 3 == 0 else [parent, child]
        fall = DeathFallState(velocity=rng.choice([0, .1, -.01]), acceleration=.06,
                              movement_lock=0 if scene % 5 else 1, keep_wreck=keep)
        lines.append("fall 1 " + hexwords(words(fall) + words(unit.motion)) + f" {int(bool(unit.flags & 4))}")
        height = rng.choice([-.0, .01, .12, .2])
        lines += ["pose 1 " + hexwords([bits(35), bits(35), bits(height), bits(30), 0]),
                  "cargo 1 1 2", "transport 1 0", "transport 2 1", "dump", "kill 1 100", "dump"]
        for delta in [0, .5, 1, .25, 1, 1, 1, 1]:
            lines += [f"step {bits(delta):08x}", "dump"]
    return lines


def snapshot(lib, world, created, teams, include_targets, terrain, map_cells, include_attachments=False,
             include_events=False, include_transforms=False, include_target_timers=False,
             include_transport=False, include_cargo=False, include_fall=False, include_build=False, include_teams=False,
             include_unload=False, include_turrets=False, include_weapons=False, include_flight=False, accounts=(),
             include_upgrades=False, include_production=False, include_repairs=False, include_placement=False,
             include_reclaim=False, include_area=False):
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
        if include_teams:
            values.append(unit.team)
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
    if include_turrets:
        for identity in created:
            count = C.c_uint32()
            status = lib.rw_world_get_turret_runtime(world, identity, None, 0, C.byref(count))
            if status not in (0, -3): raise RuntimeError("Cannot read turret count")
            values.append(count.value)
            if not count.value:
                continue
            states = (TurretState * count.value)()
            runtime = (TurretRuntime * count.value)()
            if lib.rw_world_get_turrets(world, identity, states, len(states), C.byref(count)) or \
                    lib.rw_world_get_turret_runtime(world, identity, runtime, len(runtime), C.byref(count)):
                raise RuntimeError("Cannot read turret runtime")
            for state, tick in zip(states, runtime):
                values += [bits(state.motion.angle), bits(tick.previous_angle), bits(state.motion.angular_velocity),
                           bits(tick.lock_timer), bits(tick.reload_timer), int(bool(tick.flags & TURRET_ALIGNED)),
                           bits(tick.aim_x), bits(tick.aim_y)]
    shot_count = lib.rw_world_projectile_count(world)
    if include_weapons or shot_count:
        seed = C.c_int32()
        if lib.rw_world_get_random_seed(world, C.byref(seed)):
            raise RuntimeError("Cannot read random seed")
        values.append(seed.value)
        for identity in created:
            stats, count = CombatStats(), C.c_uint32()
            if lib.rw_world_get_combat_stats(world, identity, C.byref(stats)):
                raise RuntimeError("Cannot read combat stats")
            if lib.rw_world_get_weapons(world, identity, None, 0, C.byref(count)) not in (0, -3):
                raise RuntimeError("Cannot read weapon count")
            values += words(stats) + [count.value]
            if not count.value:
                continue
            weapons = (WeaponState * count.value)()
            if lib.rw_world_get_weapons(world, identity, weapons, len(weapons), C.byref(count)):
                raise RuntimeError("Cannot read weapons")
            for weapon in weapons:
                values += [bits(weapon.warmup), int(bool(weapon.flags & WEAPON_ALTERNATE))]
        values.append(shot_count)
        for ordinal in range(shot_count):
            shot = ProjectileState()
            if lib.rw_world_projectile_at(world, ordinal, C.byref(shot)):
                raise RuntimeError("Cannot read projectile")
            values += words(shot)
            if not shot.target_id:
                ground = Vec2()
                if lib.rw_world_projectile_ground_at(world, ordinal, C.byref(ground)):
                    raise RuntimeError("Cannot read projectile ground target")
                values += words(ground)
            if include_flight:
                flight = ProjectileFlight()
                if lib.rw_world_projectile_flight_at(world, ordinal, C.byref(flight)):
                    raise RuntimeError("Cannot read projectile flight")
                values += words(flight)
            if include_area or not shot.target_id:
                area, hits = ProjectileArea(), (C.c_uint32 * len(created))()
                if lib.rw_world_projectile_area_at(world, ordinal, C.byref(area), hits, len(hits)):
                    raise RuntimeError("Cannot read projectile area")
                values += words(area) + hits[:area.hit_count]
    if include_attachments:
        for identity in created:
            state = AttachmentState()
            status = lib.rw_world_get_attachments(world, identity, C.byref(state), None, 0)
            if status not in (0, -3): raise RuntimeError("Cannot read attachment state")
            slots = (AttachmentSlot * state.slot_count)()
            if lib.rw_world_get_attachments(world, identity, C.byref(state), slots, len(slots)):
                raise RuntimeError("Cannot read attachment slots")
            values += words(state) + words(slots)
    if include_transforms:
        for identity in created:
            state, height = ObjectState(), C.c_float()
            if lib.rw_world_get_object(world, identity, C.byref(state)) or lib.rw_world_get_height(world, identity, C.byref(height)):
                raise RuntimeError("Cannot read attachment transform")
            m = state.unit.motion
            values += [bits(m.x), bits(m.y), bits(height.value), bits(m.heading), m.reversing]
    if include_target_timers:
        for identity in created:
            target_timer, attack_timer = C.c_float(), C.c_float()
            if lib.rw_world_get_target_timer(world, identity, C.byref(target_timer)):
                raise RuntimeError("Cannot read target timer")
            if lib.rw_world_get_attack_timer(world, identity, C.byref(attack_timer)):
                raise RuntimeError("Cannot read attack timer")
            values.extend((bits(target_timer.value), bits(attack_timer.value)))
    if include_transport:
        for identity in created:
            parent = C.c_uint32()
            if lib.rw_world_get_transport_parent(world, identity, C.byref(parent)):
                raise RuntimeError("Cannot read transport parent")
            values.append(parent.value)
    if include_build:
        for identity in created:
            progress = C.c_float()
            if lib.rw_world_get_paid_build_progress(world, identity, C.byref(progress)):
                raise RuntimeError(f"Cannot read paid build progress for {identity}")
            values.append(bits(progress.value))
    if include_cargo:
        for identity in created:
            count = C.c_uint32()
            status = lib.rw_world_get_cargo(world, identity, C.byref(count), None, 0)
            if status not in (0, -3): raise RuntimeError("Cannot read cargo count")
            ids = (C.c_uint32 * count.value)()
            if lib.rw_world_get_cargo(world, identity, C.byref(count), ids, len(ids)):
                raise RuntimeError("Cannot read cargo members")
            values += [count.value] + list(ids)
    if include_unload:
        for identity in created:
            pending, state = UnloadState(), ObjectState()
            if lib.rw_world_get_unload_state(world, identity, C.byref(pending)) or lib.rw_world_get_object(
                    world, identity, C.byref(state)):
                raise RuntimeError("Cannot read unload state")
            values += [pending.carrier_id, bits(pending.remaining), state.unit.excluded_id]
    if include_fall:
        for identity in created:
            fall = DeathFallState()
            status = lib.rw_world_get_death_fall(world, identity, C.byref(fall))
            if status not in (0, -4): raise RuntimeError("Cannot read death fall")
            values.append(int(status == 0))
            if status == 0: values += words(fall)
    if include_events:
        for identity in created:
            state = EventState()
            status = lib.rw_world_get_events(world, identity, C.byref(state), None, 0)
            if status not in (0, -3): raise RuntimeError("Cannot read event state")
            listeners = (EventListener * state.listener_count)()
            if lib.rw_world_get_events(world, identity, C.byref(state), listeners, len(listeners)):
                raise RuntimeError("Cannot read listeners")
            values += words(state) + words(listeners)
        count = lib.rw_world_event_count(world)
        values.append(count)
        for ordinal in range(count):
            event = QueuedEvent()
            if lib.rw_world_event_at(world, ordinal, C.byref(event)):
                raise RuntimeError("Cannot read queued event")
            values += words(event)
    if map_cells:
        for kind in range(8):
            cells = (TileCost * map_cells)()
            if terrain.rw_world_get_cost_layer(world, kind, cells, map_cells):
                raise RuntimeError("Cannot read map costs")
            values += words(cells)
    if accounts:
        multiplier = C.c_float()
        if lib.rw_world_get_income_multiplier(world, C.byref(multiplier)):
            raise RuntimeError("Cannot read income multiplier")
        values += [bits(multiplier.value), len(accounts)]
        for team in sorted(accounts):
            account = TeamEconomy()
            if lib.rw_world_get_team_economy(world, team, C.byref(account)):
                raise RuntimeError("Cannot read team economy")
            values += [team] + words(account)
        for identity in created:
            income = IncomeState()
            if lib.rw_world_get_income(world, identity, C.byref(income)):
                raise RuntimeError("Cannot read income state")
            values += words(income)
    if include_upgrades:
        for identity in created:
            order = UpgradeState()
            if lib.rw_world_get_upgrade(world, identity, C.byref(order)):
                raise RuntimeError("Cannot read upgrade state")
            values += words(order)
    if include_production:
        for team in sorted(accounts):
            population = TeamPopulation()
            if lib.rw_world_get_team_population(world, team, C.byref(population)):
                raise RuntimeError("Cannot read team population")
            values += words(population)
        for identity in created:
            factory, producer = FactoryState(), C.c_uint32()
            if (lib.rw_world_get_factory(world, identity, C.byref(factory)) or
                    lib.rw_world_get_producer_id(world, identity, C.byref(producer))):
                raise RuntimeError("Cannot read factory or producer")
            values += words(factory) + [producer.value]
            for index in range(factory.count):
                kind = C.c_uint32()
                if lib.rw_world_get_queued_extractor_kind(world, identity, index, C.byref(kind)):
                    raise RuntimeError("Cannot read extractor conversion")
                if not kind.value:
                    break  # 生产或普通升级队列中没有换型订单。
                values.append(kind.value)
            if not producer.value:
                continue
            state, ground = ObjectState(), TerrainState()
            if lib.rw_world_get_object(world, identity, C.byref(state)):
                raise RuntimeError("Cannot read produced unit")
            if not state.lifecycle.listed:
                continue
            if terrain.rw_world_get_terrain_state(world, identity, C.byref(ground)):
                raise RuntimeError("Cannot read terrain for produced unit")
            unit = state.unit
            motion = words(unit.motion)
            values += motion[:10] + motion[16:18] + [motion[20], bits(unit.radius), bits(ground.ignore_time),
                                                     unit.spawned_ms, unit.next_query_ms, unit.collision_dirty]
            for i in range(state.move.count):
                move = MoveOrder()
                if terrain.rw_world_get_queued_move(world, identity, i, C.byref(move)):
                    raise RuntimeError("Cannot read factory exit waypoint")
                values += words(move.target)
    if include_repairs:
        for team in sorted(accounts):
            resources = TeamBuildState()
            if lib.rw_world_get_team_build_state(world, team, C.byref(resources)):
                raise RuntimeError("Cannot read team build state")
            values += words(resources)
        for identity in created:
            cost, state = C.c_uint32(), ObjectState()
            if (lib.rw_world_get_build_cost(world, identity, C.byref(cost)) or
                    lib.rw_world_get_object(world, identity, C.byref(state))):
                raise RuntimeError("Cannot read construction target")
            values.append(cost.value)
            if not state.unit.flags & UnitFlags.BUILDER:
                continue
            builder = BuilderState()
            if lib.rw_world_get_builder(world, identity, C.byref(builder)):
                raise RuntimeError("Cannot read builder state")
            values += words(builder) + [bits(state.move.elapsed), bits(state.move.replan_delay)]
            if include_placement:
                failure = C.c_int32()
                if lib.rw_world_get_build_failure_ms(world, identity, C.byref(failure)):
                    raise RuntimeError("Cannot read construction retry time")
                values.append(failure.value)
            for i in range(state.move.count):
                target = C.c_uint32()
                if lib.rw_world_get_queued_repair_target(world, identity, i, C.byref(target)):
                    raise RuntimeError("Cannot read repair order")
                values.append(target.value)
                if include_reclaim:
                    if lib.rw_world_get_queued_reclaim_target(world, identity, i, C.byref(target)):
                        raise RuntimeError("Cannot read reclaim order")
                    values.append(target.value)
                if include_placement:
                    kind = C.c_uint32()
                    if lib.rw_world_get_queued_build_kind(world, identity, i, C.byref(kind)):
                        raise RuntimeError("Cannot read queued building kind")
                    values.append(kind.value)
    return hexwords([value & 0xffffffff for value in values])


def run_c(library, lines):
    """本地参考采样只需状态字，保留已有的快照接口。"""
    snapshots, _ = run_commands(load(library), load_terrain(library), lines)
    return snapshots


# 固定参数必须精确匹配，防止 ctypes 忽略多余参数或把单位 ID 同时当作时间。
_ARG_COUNTS = {
    "teamEconomy": 1 + C.sizeof(TeamEconomy) // 4, "incomeMultiplier": 1, "credit": 2, "spend": 3,
    "producer": (C.sizeof(UnitState) + C.sizeof(HealthState) + C.sizeof(IncomeState)) // 4,
    "placedProducer": (C.sizeof(UnitState) + C.sizeof(HealthState) + C.sizeof(IncomeState)) // 4,
    "income": 1 + C.sizeof(IncomeState) // 4, "upgrade": 3, "convertExtractor": 3,
    "unitLimit": 2, "rally": 3, "clearRally": 1, "produceBuilder": 2,
    "repair": 3, "reclaim": 3, "buildCost": 2, "clearOrders": 1, "build": 5,
    "randomSeed": 1, "combatStats": 1 + C.sizeof(CombatStats) // 4,
    "new": 7, "add": 51, "custom": 51, "fall": 29, "step": 1, "targetTimer": 2, "attackTimer": 2,
    "targetEligible": 2, "targetProfile": 1 + C.sizeof(TargetProfile) // 4,
    "paidBuild": 2, "buildProgress": 2, "transport": 2, "clearCargo": 2,
    "loadCargo": 2, "removeCargo": 2, "teamState": 0,
    "canLoadCargo": 3, "tryLoadCargo": 3, "movement": 2, "cargoSlots": 1,
    "pose": 6, "updateAttachments": 3, "emit": 3, "process": 0, "attach": 4,
    "detach": 2, "footprint": 11, "buildings": 1, "move": 3, "kill": 2,
    "check": 2, "erase": 2, "damage": 4, "remove": 2, "dump": 0,
    "unloadState": 0, "unload": 4, "unloadLast": 2, "unloadRules": 8,
}
# 变长参数的头部以数量结尾，随后逐项读取。tiles 按字节，其余结构按 32 位字。
_ARRAY_ARGS = {
    "weapons": (2, C.sizeof(WeaponState) // 4),
    "ammo": (2, C.sizeof(WeaponAmmo) // 4),
    "area": (2, C.sizeof(WeaponArea) // 4),
    "turretRuntime": (2, (C.sizeof(TurretState) + C.sizeof(TurretRuntime)) // 4),
    "tiles": (1, C.sizeof(MapTile)), "layers": (1, 8),
    "transforms": (2, C.sizeof(AttachmentTransform) // 4), "events": (4, C.sizeof(EventListener) // 4),
    "attachmentTargets": (2, 1), "attachmentCargo": (2, 1), "attachmentBuild": (2, 1),
    "attachmentKeepTeam": (2, 1), "unloadSlots": (2, 1), "attachmentUnloadPosition": (2, 1),
    "attachCreated": (2, 1), "cargo": (2, 1), "form": (2, 1), "attachments": (3, 1), "targets": (4, 1),
}


def check_command_size(op, tokens, line_number):
    required = _ARG_COUNTS.get(op)
    if op == "transportRules" and len(tokens) >= 7:
        try:
            own, accepted = (int(value, 16) for value in tokens[5:7])
        except ValueError as error:
            raise ValueError(f"Invalid transportRules count at input {line_number}") from error
        if own >= 0 and accepted >= 0:
            required = 7 + own + accepted
    if op in _ARRAY_ARGS:
        header, width = _ARRAY_ARGS[op]
        if len(tokens) >= header:
            try:
                count = int(tokens[header - 1], 16 if op == "events" else 10)
            except ValueError as error:
                raise ValueError(f"Invalid {op} count at input {line_number}") from error
            if count >= 0:
                required = header + count * width
    if required != len(tokens):
        raise ValueError(f"Invalid command or argument count for {op} at input {line_number}")


def uint32_args(tokens, line_number):
    # ctypes 会把超范围 ID 和标志截断，可能对另一个对象执行合法装载。
    try:
        values = list(map(int, tokens))
    except ValueError as error:
        raise ValueError(f"Invalid integer at input {line_number}") from error
    if any(not 0 <= value <= 0xffffffff for value in values):
        raise ValueError(f"Argument outside uint32 at input {line_number}")
    return values


def run_commands(lib, terrain, lines, *, on_state=None):
    """差分与离线回放共用同一条命令流，按实际执行顺序标记快照来源。"""
    world = C.c_void_p()
    expected, origins, created, teams = [], [], [], set()
    accounts = set()
    include_upgrades = False
    include_production = False
    include_repairs = False
    include_placement = False
    include_reclaim = False
    command_results = []
    include_targets = False
    include_attachments = False
    include_events = False
    include_transforms = False
    include_target_timers = False
    include_turrets = False
    include_weapons = False
    include_flight = False
    include_area = False
    include_transport = False
    include_cargo = False
    include_fall = False
    include_build = False
    include_teams = False
    include_unload = False
    map_cells, pending_lifecycle = 0, {}
    try:
        for index, line in enumerate(lines):
            op, *tokens = line.split()
            check_command_size(op, tokens, index + 1)
            status = 0
            if op in ("updateAttachments", "attach", "detach", "kill", "check", "erase", "damage", "remove"):
                # 这些命令只指定毫秒时间。保留当前 tick，避免重置后续发射的散布种子。
                now = int(tokens[1] if op == "updateAttachments" else tokens[-1])
                ms, tick = C.c_int32(), C.c_int32()
                status = lib.rw_world_clock(world, C.byref(ms), C.byref(tick))
                if not status:
                    status = lib.rw_world_collide(world, 0, now, tick.value)
                if status: raise RuntimeError(f"C clock status {status} at input {index+1}")
            if op == "new":
                if world: lib.rw_world_destroy(world)
                world = C.c_void_p()
                config = decode(tokens, WorldConfig)
                status = lib.rw_world_create(C.byref(config), C.byref(world))
                created, teams = [], set()
                accounts.clear()
                include_upgrades = False
                include_production = False
                include_repairs = False
                include_placement = False
                include_reclaim = False
                command_results.clear()
                include_targets = False
                include_attachments = False
                include_events = False
                include_transforms = False
                include_target_timers = False
                include_turrets = False
                include_weapons = False
                include_flight = False
                include_area = False
                include_transport = False
                include_cargo = False
                include_fall = False
                include_build = False
                include_teams = False
                include_unload = False
                map_cells, pending_lifecycle = 0, {}
            elif op in ("upgrade", "produceBuilder", "convertExtractor"):
                arguments = uint32_args(tokens, index + 1)
                accepted = C.c_uint32()
                if op == "upgrade":
                    status = lib.rw_world_try_upgrade(world, *arguments, C.byref(accepted))
                    include_upgrades = True
                elif op == "convertExtractor":
                    status = lib.rw_world_try_convert_extractor(world, *arguments, C.byref(accepted))
                    include_production = True
                else:
                    status = lib.rw_world_try_produce_builder(world, *arguments, C.byref(accepted))
                    include_production = True
                command_results.append(accepted.value)
            elif op in ("repair", "reclaim"):
                command = lib.rw_world_command_repair if op == "repair" else lib.rw_world_command_reclaim
                status = command(world, *uint32_args(tokens, index + 1))
                if op == "reclaim":
                    include_reclaim = include_build = True
                include_repairs = True
            elif op == "build":
                identity, kind, append = uint32_args(tokens[:2] + tokens[-1:], index + 1)
                try:
                    point = decode(tokens[2:4], Vec2)
                except (ValueError, struct.error) as error:
                    raise ValueError(f"Invalid build coordinates at input {index + 1}") from error
                status = lib.rw_world_command_build(world, identity, kind, C.byref(point), append)
                include_placement = include_repairs = include_build = include_production = True
            elif op == "buildCost":
                status = lib.rw_world_set_build_cost(world, *uint32_args(tokens, index + 1))
                include_repairs = True
            elif op == "clearOrders":
                status = terrain.rw_world_clear_moves(world, *uint32_args(tokens, index + 1))
            elif op == "unitLimit":
                team = int(tokens[0])
                if not -(1 << 31) <= team < 1 << 31:
                    raise ValueError(f"Team outside int32 at input {index + 1}")
                limit, = uint32_args(tokens[1:], index + 1)
                status = lib.rw_world_set_team_unit_limit(world, team, limit)
                include_production = True
            elif op in ("rally", "clearRally"):
                identity, = uint32_args(tokens[:1], index + 1)
                try:
                    point = C.byref(decode(tokens[1:], Vec2)) if op == "rally" else None
                except (ValueError, struct.error) as error:
                    raise ValueError(f"Invalid rally at input {index + 1}") from error
                status = lib.rw_world_set_rally(world, identity, point)
                include_production = True
            elif op in ("teamEconomy", "incomeMultiplier", "credit", "spend", "income"):
                try:
                    if op == "incomeMultiplier":
                        status = lib.rw_world_set_income_multiplier(world, decode(tokens, C.c_float))
                    elif op == "income":
                        identity, = uint32_args(tokens[:1], index + 1)
                        status = lib.rw_world_set_income(world, identity, C.byref(decode(tokens[1:], IncomeState)))
                    else:
                        team = int(tokens[0])
                        if not -(1 << 31) <= team < 1 << 31: raise ValueError("Team outside int32")
                        if op == "teamEconomy":
                            account = decode(tokens[1:], TeamEconomy)
                            status = lib.rw_world_set_team_economy(world, team, C.byref(account))
                            accounts.add(team)
                        elif op == "credit":
                            status = lib.rw_world_add_credits(world, team, decode(tokens[1:], C.c_float))
                        else:
                            paid = C.c_uint32()
                            status = lib.rw_world_try_spend_credits(world, team, decode(tokens[1:], C.c_double), C.byref(paid))
                            command_results.append(paid.value)
                except (ValueError, struct.error) as error:
                    raise ValueError(f"Invalid {op} at input {index + 1}") from error
            elif op in ("add", "custom", "producer", "placedProducer"):
                producer = op in ("producer", "placedProducer")
                try:
                    unit, health = decode(tokens[:38], UnitState), decode(tokens[38:49], HealthState)
                    if producer: income = decode(tokens[49:], IncomeState)
                except (ValueError, struct.error) as error:
                    raise ValueError(f"Invalid {op} at input {index + 1}") from error
                operations = [
                    (lib.rw_world_add, (world, C.byref(unit))),
                    (lib.rw_world_set_health, (world, unit.id, C.byref(health))),
                ]
                if producer:
                    operations.append((lib.rw_world_set_income, (world, unit.id, C.byref(income))))
                    policy, registered = (4 if op == "placedProducer" else 0), 0
                else:
                    policy, registered = int(tokens[49]), int(tokens[50])
                if policy & 4: pending_lifecycle[unit.id] = policy, registered
                elif not producer or not health.dead:
                    operations.append((lib.rw_world_enable_lifecycle, (world, unit.id, policy, registered)))
                for method, parameters in operations:
                    result = method(*parameters)
                    if result: raise RuntimeError(f"C add status {result} at input {index+1}")
                created.append(unit.id)
                teams.add(unit.team)
            elif op == "fall":
                identity = int(tokens[0])
                fall = decode(tokens[1:7], DeathFallState)
                motion = decode(tokens[7:28], Motion)
                state = ObjectState()
                status = lib.rw_world_get_object(world, identity, C.byref(state))
                if status: raise RuntimeError("Cannot load fall motion")
                state.unit.motion = motion
                status = lib.rw_world_set(world, C.byref(state.unit))
                if status: raise RuntimeError("Cannot set fall motion")
                status = lib.rw_world_set_death_fall(world, identity, C.byref(fall))
                include_fall = include_transforms = True
            elif op == "step":
                delta = struct.unpack("<f", struct.pack("<I", int(tokens[0], 16)))[0]
                status = lib.rw_world_step(world, delta)
                if not status and include_production:
                    known = set(created)
                    for ordinal in range(lib.rw_world_count(world)):
                        identity = C.c_uint32()
                        if lib.rw_world_id_at(world, ordinal, C.byref(identity)):
                            raise RuntimeError("Cannot enumerate produced units")
                        if identity.value not in known:
                            created.append(identity.value)
            elif op == "tiles":
                map_cells = int(tokens[0])
                raw = bytes(int(v) & 255 for v in tokens[1:])
                tiles = (MapTile * map_cells).from_buffer_copy(raw)
                status = terrain.rw_world_set_map_tiles(world, tiles, map_cells)
            elif op == "transforms":
                identity, count = map(int, tokens[:2])
                transforms = decode(tokens[2:], AttachmentTransform * count)
                status = lib.rw_world_set_attachment_transforms(world, identity, transforms, count)
                include_transforms = True
            elif op == "attachmentTargets":
                identity, count, *flags = map(int, tokens)
                status = lib.rw_world_set_attachment_targets(world, identity, (C.c_uint32 * count)(*flags), count)
                include_target_timers = True
            elif op == "targetTimer":
                timer = struct.unpack("<f", struct.pack("<I", int(tokens[1], 16)))[0]
                status = lib.rw_world_set_target_timer(world, int(tokens[0]), timer)
                include_target_timers = True
            elif op == "attackTimer":
                timer = struct.unpack("<f", struct.pack("<I", int(tokens[1], 16)))[0]
                status = lib.rw_world_set_attack_timer(world, int(tokens[0]), timer)
                include_target_timers = True
            elif op == "targetEligible":
                unit, collision = UnitState(), CollisionState()
                identity, enabled = map(int, tokens)
                status = lib.rw_world_get(world, identity, C.byref(unit), C.byref(collision))
                if not status:
                    unit.flags = (unit.flags | UnitFlags.AUTO_TARGET) if enabled else (unit.flags & ~UnitFlags.AUTO_TARGET)
                    status = lib.rw_world_set(world, C.byref(unit))
            elif op == "targetProfile":
                identity, = uint32_args(tokens[:1], index + 1)
                try:
                    profile = decode(tokens[1:], TargetProfile)
                except (ValueError, struct.error) as error:
                    raise ValueError(f"Invalid targetProfile at input {index + 1}") from error
                status = lib.rw_world_set_target_profile(world, identity, C.byref(profile))
                include_targets = include_target_timers = True
            elif op == "teamState":
                include_teams = True
            elif op == "unloadState":
                include_unload = True
            elif op == "unloadSlots":
                identity, count, *enabled = uint32_args(tokens, index + 1)
                status = lib.rw_world_set_attachment_unload_position(
                    world, identity, (C.c_uint32 * count)(*enabled), count)
            elif op in ("attachmentCargo", "cargo", "attachmentBuild", "attachmentKeepTeam",
                        "attachmentUnloadPosition", "attachCreated"):
                identity, count, *values = uint32_args(tokens, index + 1)
                method = {"attachmentCargo": lib.rw_world_set_attachment_cargo, "cargo": lib.rw_world_set_cargo,
                          "attachmentBuild": lib.rw_world_set_attachment_build,
                          "attachmentKeepTeam": lib.rw_world_set_attachment_keep_team,
                          "attachmentUnloadPosition": lib.rw_world_set_attachment_unload_position,
                          "attachCreated": lib.rw_world_attach_created}[op]
                status = method(world, identity, (C.c_uint32 * count)(*values), count)
                if op == "cargo": include_cargo = True
                if op in ("attachmentBuild", "attachCreated"): include_build = True
            elif op == "paidBuild":
                status = lib.rw_world_set_paid_build_progress(world, int(tokens[0]), decode(tokens[1:], C.c_float))
                include_build = True
            elif op == "buildProgress":
                status = lib.rw_world_set_build_progress(world, int(tokens[0]), decode(tokens[1:], C.c_float))
            elif op == "transport":
                status = lib.rw_world_set_transport_parent(world, *uint32_args(tokens, index + 1))
                include_transport = True
            elif op == "transportRules":
                identity, = uint32_args(tokens[:1], index + 1)
                try:
                    rules = decode(tokens[1:7], TransportRules)
                    tags = decode(tokens[7:], C.c_uint32 * (len(tokens) - 7))
                except (ValueError, struct.error) as error:
                    raise ValueError(f"Invalid transportRules word at input {index + 1}") from error
                status = set_transport_rules(lib, world, identity, rules, tags)
            elif op == "unloadRules":
                identity, = uint32_args(tokens[:1], index + 1)
                rules = decode(tokens[1:], UnloadRules)
                status = lib.rw_world_set_unload_rules(world, identity, C.byref(rules))
                include_unload = True
            elif op == "movement":
                identity, movement = uint32_args(tokens, index + 1)
                state = TerrainState()
                status = terrain.rw_world_get_terrain_state(world, identity, C.byref(state))
                if not status:
                    state.movement_type = movement
                    status = terrain.rw_world_set_terrain_state(world, identity, C.byref(state))
            elif op == "cargoSlots":
                used = C.c_int32()
                status = lib.rw_world_cargo_slots_used(world, *uint32_args(tokens, index + 1), C.byref(used))
                command_results.append(used.value)
            elif op in ("canLoadCargo", "tryLoadCargo"):
                method = lib.rw_world_can_load_cargo if op == "canLoadCargo" else lib.rw_world_try_load_cargo
                result = C.c_uint32()
                status = method(world, *uint32_args(tokens, index + 1), C.byref(result))
                command_results.append(result.value)
                include_cargo = True
            elif op in ("loadCargo", "removeCargo"):
                method = lib.rw_world_load_cargo_unchecked if op == "loadCargo" else lib.rw_world_remove_cargo
                status = method(world, *uint32_args(tokens, index + 1))
                include_cargo = True
            elif op in ("unload", "unloadLast"):
                unloaded = C.c_uint32()
                args = uint32_args(tokens, index + 1)
                method = lib.rw_world_unload_cargo if op == "unload" else lib.rw_world_unload_last_cargo
                status = method(world, *args, C.byref(unloaded))
                command_results.append(unloaded.value)
                include_unload = include_cargo = True
                include_transport = include_transforms = include_target_timers = True
            elif op == "clearCargo":
                status = lib.rw_world_clear_cargo(world, *uint32_args(tokens, index + 1))
            elif op == "pose":
                identity = int(tokens[0])
                raw = [int(value, 16) for value in tokens[1:]]
                pose = struct.unpack("<4fI", struct.pack("<5I", *raw))
                state = ObjectState()
                status = lib.rw_world_get_object(world, identity, C.byref(state))
                if status: raise RuntimeError(f"C pose lookup status {status}")
                state.unit.motion.x, state.unit.motion.y, height, state.unit.motion.heading, state.unit.motion.reversing = pose
                status = lib.rw_world_set(world, C.byref(state.unit))
                if status: raise RuntimeError(f"C pose status {status}")
                status = lib.rw_world_set_height(world, identity, height)
            elif op == "updateAttachments":
                status = lib.rw_world_update_attachments(world, int(tokens[0]))
            elif op == "events":
                identity = int(tokens[0])
                state = decode(tokens[1:4], EventState)
                listeners = decode(tokens[4:], EventListener * state.listener_count)
                status = lib.rw_world_set_events(world, identity, C.byref(state), listeners)
                include_events = True
            elif op == "emit":
                status = lib.rw_world_emit_event(world, *map(int, tokens))
            elif op == "process":
                status = lib.rw_world_process_events(world)
            elif op == "attachments":
                identity, collidable, count, *keep = map(int, tokens)
                status = lib.rw_world_configure_attachments(world, identity, (C.c_uint32 * count)(*keep), count, collidable)
                include_attachments = True
            elif op in ("attach", "detach"):
                status = getattr(lib, "rw_world_" + op)(world, *map(int, tokens[:-1]))
            elif op == "layers":
                map_cells = int(tokens[0])
                for kind in range(8):
                    cells = decode(tokens[1 + kind * map_cells:1 + (kind + 1) * map_cells], TileCost * map_cells)
                    status = terrain.rw_world_set_cost_layer(world, kind, cells, map_cells)
                    if status: raise RuntimeError(f"C layer status {status}")
            elif op == "footprint":
                identity = int(tokens[0])
                anchor = decode(tokens[1:3], Vec2)
                bounds = list(map(int, tokens[3:]))
                fp = Footprint(1, anchor.x, anchor.y, TileRect(*bounds[:4]), TileRect(*bounds[4:]))
                status = terrain.rw_world_set_footprint(world, identity, C.byref(fp))
                if status: raise RuntimeError(f"C footprint status {status}")
                if identity in pending_lifecycle:
                    status = lib.rw_world_enable_lifecycle(world, identity, *pending_lifecycle.pop(identity))
            elif op == "buildings":
                identity = int(tokens[0])
                status = (terrain.rw_world_building_changed(world, identity) if identity else
                          terrain.rw_world_rebuild_buildings(world))
            elif op == "targets":
                identity, attack, active, stored, *ids = map(int, tokens)
                state = TargetState(attack, active, stored)
                status = lib.rw_world_set_targets(world, identity, C.byref(state), (C.c_uint32 * stored)(*ids))
                include_targets = True
            elif op in ("randomSeed", "combatStats", "weapons", "ammo", "area"):
                try:
                    if op == "randomSeed":
                        seed = decode(tokens, C.c_int32)
                        status = lib.rw_world_set_random_seed(world, seed)
                    elif op == "combatStats":
                        identity, = uint32_args(tokens[:1], index + 1)
                        stats = decode(tokens[1:], CombatStats)
                        status = lib.rw_world_set_combat_stats(world, identity, C.byref(stats))
                    else:
                        identity, count = uint32_args(tokens[:2], index + 1)
                        layout = {"ammo": WeaponAmmo, "weapons": WeaponState, "area": WeaponArea}[op]
                        slots = decode(tokens[2:], layout * count)
                        setter = lib.rw_world_set_weapon_area if op == "area" else getattr(lib, "rw_world_set_" + op)
                        status = setter(world, identity, slots, count)
                        include_flight |= op == "ammo"
                        include_area |= op == "area"
                except (ValueError, struct.error) as error:
                    raise ValueError(f"Invalid {op} at input {index + 1}") from error
                include_weapons = True
            elif op == "turretRuntime":
                identity, count = uint32_args(tokens[:2], index + 1)
                split = 2 + count * (C.sizeof(TurretState) // 4)
                try:
                    states = decode(tokens[2:split], TurretState * count)
                    runtime = decode(tokens[split:], TurretRuntime * count)
                except (ValueError, struct.error) as error:
                    raise ValueError(f"Invalid turretRuntime at input {index + 1}") from error
                if count:
                    status = lib.rw_world_set_turrets(world, identity, states, count)
                if not status:
                    status = lib.rw_world_set_turret_runtime(world, identity, runtime, count)
                include_turrets = True
            elif op == "move":
                order = MoveOrder(decode(tokens[1:], Vec2), 0)
                status = terrain.rw_world_queue_move(world, int(tokens[0]), C.byref(order))
            elif op == "form":
                loose, count, *ids = map(int, tokens)
                status = terrain.rw_world_form_moves(world, (C.c_uint32 * count)(*ids), count, loose)
            elif op in ("kill", "check", "erase", "damage", "remove"):
                identity = int(tokens[0])
                if op == "damage":
                    amount = struct.unpack("<f", struct.pack("<I", int(tokens[2], 16)))[0]
                    result = DamageResult()
                    status = lib.rw_world_damage(world, identity, amount, None, int(tokens[1]), C.byref(result))
                else:
                    method = {"kill": "kill", "check": "check_death", "erase": "remove_wreck", "remove": "remove_object"}[op]
                    status = getattr(lib, "rw_world_" + method)(world, identity)
            elif op == "dump":
                ms, tick = C.c_int32(), C.c_int32()
                status = lib.rw_world_clock(world, C.byref(ms), C.byref(tick))
                if status: raise RuntimeError(f"C clock status {status} at input {index+1}")
                status = lib.rw_world_collide(world, 0, ms.value, tick.value)
                if not status:
                    expected.append(snapshot(lib, world, created, teams, include_targets, terrain, map_cells,
                                             include_attachments, include_events, include_transforms, include_target_timers,
                                             include_transport, include_cargo, include_fall, include_build, include_teams,
                                             include_unload, include_turrets, include_weapons, include_flight, accounts,
                                             include_upgrades, include_production, include_repairs, include_placement,
                                             include_reclaim, include_area))
                    if command_results:
                        expected[-1] += " " + hexwords(command_results)
                        command_results.clear()
                    origins.append({"input_line": index + 1, "step": len(expected)})
            else:
                raise ValueError(f"Unknown operation: {op}")
            if status: raise RuntimeError(f"C status {status} at input {index+1}: {line}")
            if on_state is not None:
                on_state(world, index + 1, 0)
    finally:
        if world: lib.rw_world_destroy(world)
    return expected, origins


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
                    ("ReferenceMath.java", "ReferenceUnits.java", "ReferenceWorld.java", "ReferenceMap.java", "ReferenceLifecycle.java")]], check=True)
    if args.cargo_unload:
        lines = (ROOT / "tests/fixtures/cargo-unload.txt").read_text(encoding="utf-8").splitlines()
    elif args.death_fall:
        lines = death_fall_cases(args.seed, args.scenes)
    elif args.health_death:
        lines = health_death_cases(args.seed, args.scenes)
    elif args.cargo_death:
        lines = cargo_death_cases(args.seed, args.scenes)
    elif args.cargo_transfer:
        lines = cargo_transfer_cases(args.seed, args.scenes)
    elif args.cargo_load:
        lines = cargo_load_cases(args.seed, args.scenes)
    elif args.cargo_team:
        lines = cargo_team_cases(args.seed, args.scenes)
    elif args.attachment_cargo:
        lines = cargo_cases(args.seed, args.scenes)
    elif args.attachment_build:
        lines = build_cases(args.seed, args.scenes)
    elif args.target_timer_step:
        lines = target_timer_step_cases()
    elif args.target_auto_search_step:
        lines = target_auto_search_cases(args.seed, args.scenes)
    elif args.turret_step:
        lines = turret_step_cases(args.seed, args.scenes)
    elif args.economy_step:
        lines = economy_step_cases(args.seed, args.scenes)
    elif args.upgrade_step:
        lines = upgrade_step_cases(args.seed, args.scenes)
    elif args.production_step:
        lines = production_step_cases(args.seed, args.scenes)
    elif args.repair_step:
        lines = repair_step_cases(args.seed, args.scenes)
    elif args.placement_step:
        lines = placement_step_cases(args.seed, args.scenes)
    elif args.reclaim_step:
        lines = reclaim_step_cases(args.seed, args.scenes)
    elif args.area_step:
        lines = area_step_cases(args.seed, args.scenes)
    elif args.weapon_step or args.flight_step:
        lines = weapon_step_cases(args.seed, args.scenes, args.flight_step)
    elif args.target_validity_step:
        lines = target_validity_step_cases()
    elif args.attachment_targets or args.attachment_transport:
        lines = transform_cases(args.seed, args.scenes, args.targets, inherit=True, transport=args.attachment_transport)
    else:
        lines = (transform_cases if args.attachment_transforms else event_cases if args.events else attachment_cases if args.attachments else building_cases if args.buildings else cases)(args.seed, args.scenes, args.targets)
    source = output / "input.txt"
    source.write_text("\n".join(lines) + "\n", encoding="utf-8")
    expected, origins = run_commands(load(args.library), load_terrain(args.library), lines)
    (output / "expected.out").write_text("\n".join(expected) + "\n", encoding="utf-8")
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
                        "ReferenceLifecycle", str(source), str(actual), str(jar), name,
                        *(["weapons"] if args.weapon_step or args.flight_step or args.area_step else ["turrets"] if args.turret_step else [])], check=True)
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
    parser.add_argument("--buildings", action="store_true", help="Compare base building death and occupancy/clearance updates")
    parser.add_argument("--attachments", action="store_true", help="Compare real custom parent attach/detach and reverse death cascade")
    parser.add_argument("--events", action="store_true", help="Execute real queued energy/message actions and lifecycle triggers")
    parser.add_argument("--attachment-transforms", action="store_true", help="Compare real attachment position, height, blending and rotation updates")
    parser.add_argument("--attachment-targets", action="store_true", help="Compare attachment forced/empty parent targets and scan timers with spatial updates")
    parser.add_argument("--attachment-transport", action="store_true", help="Compare real transport parent propagation with attachment space and target updates")
    parser.add_argument("--attachment-cargo", action="store_true", help="Compare ordered cargo auto-attachment, detach and unload events")
    parser.add_argument("--attachment-build", action="store_true", help="Compare creation and update of attachment build progress")
    parser.add_argument("--target-timer-step", action="store_true", help="Compare eligible-unit target phase timer ticks")
    parser.add_argument("--target-validity-step", action="store_true", help="Compare cached primary-target checks during real unit updates")
    parser.add_argument("--target-auto-search-step", action="store_true", help="Compare automatic target search and range-based reselection during real unit updates")
    parser.add_argument("--turret-step", action="store_true", help="Compare turret assignment, idle turn, aim, recoil and timers")
    parser.add_argument("--weapon-step", action="store_true", help="Compare real weapon triggers, spread, projectile motion and impacts")
    parser.add_argument("--flight-step", action="store_true", help="Compare acceleration, ballistic flight, retargeting and impacts")
    parser.add_argument("--area-step", action="store_true", help="Compare impact centers, expanding areas, damage and hit order")
    parser.add_argument("--economy-step", action="store_true", help="Compare resource building income, team balances and payments")
    parser.add_argument("--upgrade-step", action="store_true", help="Compare resource building orders, refunds and upgrades")
    parser.add_argument("--production-step", action="store_true", help="Compare command centers, queues and builder spawns")
    parser.add_argument("--repair-step", action="store_true", help="Compare builder orders, construction payments and repairs")
    parser.add_argument("--placement-step", action="store_true", help="Compare building placement, retries and construction")
    parser.add_argument("--reclaim-step", action="store_true", help="Compare reclamation of buildings, refunds and footprint removal")
    parser.add_argument("--cargo-death", action="store_true", help="Compare nonempty cargo clearing, death/removal ordering and deferred passenger death")
    parser.add_argument("--cargo-transfer", action="store_true", help="Compare direct cargo entry, removal and paired transport events")
    parser.add_argument("--cargo-load", action="store_true", help="Compare eligibility, slot usage and checked transport entry")
    parser.add_argument("--cargo-team", action="store_true", help="Compare neutral carrier team changes and propagation")
    parser.add_argument("--cargo-unload", action="store_true", help="Compare real cargo unload placement, orders and exclusion timing")
    parser.add_argument("--health-death", action="store_true", help="Compare custom health death suppression, damage and forced death")
    parser.add_argument("--death-fall", action="store_true", help="Compare real custom updates, fall motion, landing cargo and liquid sinking")
    args = parser.parse_args()
    if args.scenes < 1: parser.error("--scenes must be positive")
    if sum((args.attachments, args.buildings, args.events, args.attachment_transforms, args.attachment_targets,
            args.attachment_transport, args.attachment_cargo, args.attachment_build, args.cargo_death,
            args.health_death, args.death_fall, args.cargo_transfer, args.cargo_load, args.cargo_team,
            args.cargo_unload, args.target_timer_step, args.target_validity_step, args.target_auto_search_step,
            args.turret_step, args.weapon_step, args.flight_step, args.area_step, args.economy_step, args.upgrade_step,
            args.production_step, args.repair_step, args.placement_step, args.reclaim_step)) > 1:
        parser.error("Choose one lifecycle scenario family")
    output = args.output.resolve()
    if not output.is_relative_to(ROOT / ".local"):
        parser.error("Private reference outputs must be under this repository's .local/")
    output.mkdir(parents=True, exist_ok=True)
    report = {"status": "running", "stage": "prepare", "seed": args.seed, "scenes": args.scenes,
              "java_mode": args.java_mode, "targets": args.targets, "buildings": args.buildings, "attachments": args.attachments, "events": args.events,
              "attachment_transforms": args.attachment_transforms,
              "attachment_targets": args.attachment_targets,
              "attachment_transport": args.attachment_transport,
              "attachment_cargo": args.attachment_cargo,
              "attachment_build": args.attachment_build,
              "target_timer_step": args.target_timer_step,
              "target_validity_step": args.target_validity_step,
              "target_auto_search_step": args.target_auto_search_step,
              "turret_step": args.turret_step,
              "weapon_step": args.weapon_step,
              "flight_step": args.flight_step,
              "area_step": args.area_step,
              "economy_step": args.economy_step,
              "upgrade_step": args.upgrade_step,
              "production_step": args.production_step,
              "repair_step": args.repair_step,
              "placement_step": args.placement_step,
              "reclaim_step": args.reclaim_step,
              "cargo_death": args.cargo_death,
              "cargo_transfer": args.cargo_transfer,
              "cargo_load": args.cargo_load, "cargo_team": args.cargo_team,
              "cargo_unload": args.cargo_unload,
              "health_death": args.health_death,
              "death_fall": args.death_fall,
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
