"""离线世界回放记录的格式与差异定位测试。"""
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import replay_world


def state_checks(count=1):
    return [{"input_line": index, "substep": 0, "hash": "1234567890abcdef"}
            for index in range(1, count + 1)]


class ReplayWorldTest(unittest.TestCase):
    def _record(self, directory):
        library = Path(directory) / "rw_engine.dll"
        library.write_bytes(b"test-library")
        with mock.patch.object(replay_world, "library_abi_version", return_value=replay_world.ABI_VERSION):
            return replay_world.build_record(
                ["dump"], ["00000000"], [{"input_line": 1, "step": 1}], library,
                state_checks=state_checks())

    def test_compare_snapshots_reports_command_origin(self):
        mismatches = replay_world.compare_snapshots(
            ["00000000 00000001"],
            ["00000000 00000002"],
            ["new 00000001", "dump"],
            [{"input_line": 2, "step": 1}],
        )
        self.assertEqual([1], mismatches[0]["differing_words"])
        self.assertEqual("dump", mismatches[0]["input"])

    def test_load_record_rejects_inconsistent_counts(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "record.json"
            record = self._record(directory)
            record["command_count"] = 2
            path.write_text(json.dumps(record), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "数量元数据"):
                replay_world.load_record(path)

    def test_record_round_trip_preserves_commands_and_snapshots(self):
        with tempfile.TemporaryDirectory() as directory:
            library = Path(directory) / "rw_engine.dll"
            library.write_bytes(b"test-library")
            output = Path(directory) / "record.json"
            with mock.patch.object(replay_world, "library_abi_version", return_value=replay_world.ABI_VERSION):
                original = replay_world.build_record(
                    ["dump"], ["00000000"], [{"input_line": 1, "step": 1}], library,
                    state_checks=state_checks())
            output.write_text(json.dumps(original), encoding="utf-8")
            loaded = replay_world.load_record(output)
            self.assertEqual(original["commands"], loaded["commands"])
            self.assertEqual(original["snapshots"], loaded["snapshots"])
            self.assertEqual(original["state_checks"], loaded["state_checks"])

    def test_load_record_rejects_tampered_integrity_fields(self):
        cases = (("command_sha256", "命令摘要"), ("snapshot_sha256", "快照摘要"),
                 ("origin_sha256", "来源摘要"),
                 ("state_check_sha256", "状态哈希摘要"),
                 ("state_words", "状态字数量"))
        with tempfile.TemporaryDirectory() as directory:
            for field, message in cases:
                record = self._record(directory)
                record[field] = "0" * 64 if field.endswith("sha256") else 2
                path = Path(directory) / f"{field}.json"
                path.write_text(json.dumps(record), encoding="utf-8")
                with self.subTest(field=field), self.assertRaisesRegex(ValueError, message):
                    replay_world.load_record(path)

    def test_replay_rejects_changed_content_before_loading(self):
        cases = (("commands", ["changed", "dump"], "命令摘要"),
                 ("snapshots", ["00000001"], "快照摘要"),
                 ("origins", [{"input_line": 2, "step": 1}], "来源摘要"))
        with tempfile.TemporaryDirectory() as directory:
            library = Path(directory) / "rw_engine.dll"
            library.write_bytes(b"test-library")
            path = Path(directory) / "record.json"
            for field, value, message in cases:
                with mock.patch.object(replay_world, "library_abi_version", return_value=replay_world.ABI_VERSION):
                    record = replay_world.build_record(
                        ["dump", "dump"], ["00000000"], [{"input_line": 1, "step": 1}], library,
                        state_checks=state_checks(2))
                record[field] = value
                path.write_text(json.dumps(record), encoding="utf-8")
                with self.subTest(field=field), mock.patch.object(replay_world, "load_terrain") as load:
                    with self.assertRaisesRegex(ValueError, message):
                        replay_world.replay_record(path, library)
                    load.assert_not_called()

    def test_load_record_rejects_invalid_tokens_origins_and_abi(self):
        cases = (("snapshots", ["0000000G"], "非法状态字"),
                 ("snapshots", [" \t"], "非法状态字"),
                 ("origins", [{"input_line": 1, "step": 2}], "origins"),
                 ("abi_version", 99, "ABI 版本"), ("abi_version", True, "ABI 版本"),
                 ("state_hash_version", 1, "状态哈希版本"),
                 ("state_hash_version", 2, "状态哈希版本"),
                 ("state_hash_version", 3, "状态哈希版本"),
                 ("state_hash_version", 4, "状态哈希版本"),
                 ("state_hash_version", 5, "状态哈希版本"),
                 ("state_hash_version", 6, "状态哈希版本"),
                 ("state_hash_version", 7, "状态哈希版本"),
                 ("state_hash_version", 8, "状态哈希版本"),
                 ("state_hash_version", 9, "状态哈希版本"),
                 ("state_hash_version", 10, "状态哈希版本"),
                 ("state_hash_version", 11, "状态哈希版本"),
                 ("state_hash_version", 12, "状态哈希版本"),
                 ("state_hash_version", 13, "状态哈希版本"),
                 ("state_hash_version", 14, "状态哈希版本"),
                 ("state_hash_version", 15, "状态哈希版本"),
                 ("state_hash_version", 16, "状态哈希版本"),
                 ("state_hash_version", 17, "状态哈希版本"),
                 ("state_hash_version", 18, "状态哈希版本"),
                 ("state_hash_version", 99, "状态哈希版本"),
                 ("state_checks", [], "state_checks"),
                 ("state_checks", [{"input_line": 1, "substep": 1, "hash": "0" * 16}], "未覆盖"),
                 ("state_checks", [{"input_line": 2, "substep": 0, "hash": "0" * 16}], "顺序"),
                 ("state_checks", [{"input_line": 1, "substep": 0, "hash": "G" * 16}], "内容"))
        with tempfile.TemporaryDirectory() as directory:
            for field, value, message in cases:
                record = self._record(directory)
                record[field] = value
                path = Path(directory) / f"{field}.json"
                path.write_text(json.dumps(record), encoding="utf-8")
                with self.subTest(field=field), self.assertRaisesRegex(ValueError, message):
                    replay_world.load_record(path)

    def test_replay_rejects_different_library_before_loading(self):
        with tempfile.TemporaryDirectory() as directory:
            record_path = Path(directory) / "record.json"
            recorded_library = Path(directory) / "recorded.dll"
            library = Path(directory) / "current.dll"
            recorded_library.write_bytes(b"recorded-library")
            library.write_bytes(b"current-library")
            with mock.patch.object(replay_world, "library_abi_version", return_value=replay_world.ABI_VERSION):
                record = replay_world.build_record(
                    ["dump"], ["00000000"], [{"input_line": 1, "step": 1}], recorded_library,
                    state_checks=state_checks())
            record_path.write_text(json.dumps(record), encoding="utf-8")
            with mock.patch.object(replay_world, "run_c") as run_c:
                with self.assertRaisesRegex(ValueError, "SHA-256"):
                    replay_world.replay_record(record_path, library)
                run_c.assert_not_called()

    def test_replay_reports_hidden_state_difference_with_matching_snapshot(self):
        with tempfile.TemporaryDirectory() as directory:
            record = self._record(directory)
            path = Path(directory) / "record.json"
            path.write_text(json.dumps(record), encoding="utf-8")
            changed = [{"input_line": 1, "substep": 0, "hash": "0" * 16}]
            with mock.patch.object(replay_world, "library_abi_version", return_value=1), \
                    mock.patch.object(replay_world, "load_terrain"), \
                    mock.patch.object(replay_world, "execute_commands",
                                      return_value=(record["snapshots"], record["origins"], changed)):
                _, _, mismatches = replay_world.replay_record(path, Path(directory) / "rw_engine.dll")
            self.assertEqual(1, len(mismatches))
            self.assertEqual("world_state_hash", mismatches[0]["kind"])
            self.assertEqual(1, mismatches[0]["input_line"])

    def _library(self):
        library = replay_world.library_path(replay_world.ROOT / "build-fresh")
        if not library.is_file():
            self.skipTest("先运行 tools/build.py --test --build-dir build-fresh")
        return library

    def test_empty_world_preserves_zero_word_snapshots(self):
        from rw_world import WorldConfig
        from compare_world import hexwords, words
        library = self._library()
        lines = ["new " + hexwords(words(WorldConfig(1, 2, 2, 20, 20))),
                 "inspect", "travel 3f800000", "orders 3f800000", "march 3f800000"]
        with tempfile.TemporaryDirectory() as directory:
            commands = Path(directory) / "commands.txt"
            output = Path(directory) / "record.json"
            commands.write_text("\n".join(lines), encoding="utf-8")
            replay_world.record_commands(commands, output, library)
            record, actual, mismatches = replay_world.replay_record(output, library)
        self.assertEqual([""] * 4, actual)
        self.assertEqual(0, record["state_words"])
        self.assertEqual([2, 3, 4, 5], [item["input_line"] for item in record["origins"]])
        self.assertEqual(5, len(record["state_checks"]))
        self.assertEqual([], mismatches)

    def test_lifecycle_round_trip_tracks_every_command_and_scene(self):
        from compare_lifecycle import (build_cases, cargo_load_cases, cargo_team_cases,
                                       cargo_transfer_cases, event_cases, run_c, target_auto_search_cases,
                                       turret_step_cases, weapon_step_cases, area_step_cases, economy_step_cases, upgrade_step_cases,
                                       production_step_cases, repair_step_cases, placement_step_cases, reclaim_step_cases)
        library = self._library()
        transfer = cargo_transfer_cases(115, 1)
        lines = build_cases(115, 2) + event_cases(115, 1) + transfer + cargo_load_cases(115, 2)
        lines += cargo_team_cases(115, 2) + target_auto_search_cases(115, 16) + turret_step_cases(115, 12)
        lines += weapon_step_cases(115, 16) + weapon_step_cases(115, 16, flight=True)
        lines += area_step_cases(115, 24)
        lines += economy_step_cases(115, 7) + upgrade_step_cases(115, 8) + production_step_cases(115, 5)
        lines += repair_step_cases(115, 12) + placement_step_cases(115, 12) + reclaim_step_cases(115, 12) + transfer
        with tempfile.TemporaryDirectory() as directory:
            commands = Path(directory) / "commands.txt"
            output = Path(directory) / "record.json"
            commands.write_text("\n".join(lines), encoding="utf-8")
            replay_world.record_commands(commands, output, library, lifecycle=True)
            record, actual, mismatches = replay_world.replay_record(output, library)
        self.assertEqual("rw-lifecycle-replay", record["format"])
        self.assertEqual(run_c(library, lines), actual)
        # teamState 只影响当前场，下一场应与单独运行时的快照逐字相同。
        self.assertEqual(run_c(library, transfer), actual[-transfer.count("dump"):])
        self.assertEqual([], mismatches)
        self.assertEqual([i for i, line in enumerate(lines, 1) if line == "dump"],
                         [origin["input_line"] for origin in record["origins"]])
        checks = record["state_checks"]
        self.assertEqual([(i, 0) for i in range(1, len(lines) + 1)],
                         [(c["input_line"], c["substep"]) for c in checks])
        index = lines.index("attachCreated 1 3 2 0 3")
        self.assertNotEqual(checks[index-1]["hash"], checks[index]["hash"])
        index = lines.index("tryLoadCargo 1 2 0")
        self.assertEqual(checks[index-1]["hash"], checks[index]["hash"])
        index = lines.index("tryLoadCargo 1 3 1")
        self.assertNotEqual(checks[index-1]["hash"], checks[index]["hash"])
        index = lines.index("attachmentKeepTeam 1 3 0 1 0")
        self.assertNotEqual(checks[index-1]["hash"], checks[index]["hash"])
        for command in ("turretRuntime", "randomSeed", "combatStats", "weapons", "ammo", "area", "teamEconomy", "income",
                        "credit", "upgrade", "unitLimit", "produceBuilder", "rally", "clearRally", "repair", "clearOrders", "build", "reclaim"):
            index = next(i for i, line in enumerate(lines) if line.startswith(command + " "))
            self.assertNotEqual(checks[index-1]["hash"], checks[index]["hash"])
        index = lines.index("buildCost 2 1200")
        self.assertNotEqual(checks[index-1]["hash"], checks[index]["hash"])

    def test_death_shot_keeps_ground_target_after_wreck_removal(self):
        from compare_reference import bits, hexwords, words
        from rw_combat import HealthState, ProjectileArea, WeaponArea, AREA_FRIENDLY_FIRE, AREA_INSTANT
        from rw_engine import Motion
        from rw_world import WorldConfig, UnitState, UnitFlags, IncomeState, INCOME_FABRICATOR_115
        library = self._library()
        unit = UnitState(id=1, radius=20, mass=9000, flags=UnitFlags.ORDERABLE | UnitFlags.ACTIVE,
                         motion=Motion(x=110, y=130, heading=-90, y_scale=1))
        health = HealthState(health=500, max_health=500, build_progress=1)
        lines = ["new " + hexwords(words(WorldConfig(1, 16, 16, 20, 20, 100, 0))),
                 "add " + hexwords(words(unit) + words(health)) + " 7 1",
                 "footprint 1 41200000 41200000 -1 -1 1 1 -1 -1 1 1",
                 "income 1 " + hexwords(words(IncomeState(INCOME_FABRICATOR_115, 1))),
                 "kill 1 100", "erase 1 100", "dump", "step 3f800000", "dump", "step 42080000", "dump"]
        with tempfile.TemporaryDirectory() as directory:
            commands = Path(directory) / "commands.txt"
            output = Path(directory) / "record.json"
            commands.write_text("\n".join(lines), encoding="utf-8")
            replay_world.record_commands(commands, output, library, lifecycle=True)
            record, actual, mismatches = replay_world.replay_record(output, library)
        self.assertEqual([], mismatches)
        self.assertEqual(len(lines), len(record["state_checks"]))
        area = WeaponArea(350, 90, 0, 35, AREA_FRIENDLY_FIRE | AREA_INSTANT)
        for frame, wave in enumerate([ProjectileArea(area, 35), ProjectileArea(area, 34, 1, 110, 130)]):
            expected = hexwords([bits(110), bits(130)] + words(wave))
            self.assertEqual(expected, " ".join(actual[frame].split()[-13:]))

    def test_lifecycle_timestamp_preserves_firing_tick(self):
        import ctypes as C
        from compare_lifecycle import load, load_terrain, run_commands, weapon_step_cases
        library = self._library()
        lib = load(library)
        lines = weapon_step_cases(115, 1, flight=True)
        # 在首枚导弹发射后执行指定毫秒的命令。时钟改变，散布所用的 tick 只能由 step 推进。
        lines = lines[:lines.index("dump") + 1] + ["step 3f800000", "damage 2 1 3f800000 777", "check 2 778"]
        clocks = []

        def capture(world, line, substep):
            ms, tick = C.c_int32(), C.c_int32()
            self.assertEqual(0, lib.rw_world_clock(world, C.byref(ms), C.byref(tick)))
            clocks.append((ms.value, tick.value))

        run_commands(lib, load_terrain(library), lines, on_state=capture)
        self.assertEqual([(777, clocks[-3][1]), (778, clocks[-3][1])], clocks[-2:])

    def test_lifecycle_hash_reports_transient_paid_change_without_dump(self):
        from compare_lifecycle import build_cases
        library = self._library()
        lines = build_cases(115, 1)
        lines = lines[:lines.index("dump")] + ["paidBuild 4 80000000", "paidBuild 4 3f800000"]
        with tempfile.TemporaryDirectory() as directory:
            commands = Path(directory) / "commands.txt"
            output = Path(directory) / "record.json"
            commands.write_text("\n".join(lines), encoding="utf-8")
            record = replay_world.record_commands(commands, output, library, lifecycle=True)
            checks = record["state_checks"]
            self.assertEqual(checks[-3]["hash"], checks[-1]["hash"])
            self.assertNotEqual(checks[-2]["hash"], checks[-1]["hash"])
            checks[-2]["hash"] = checks[-1]["hash"]
            record["state_check_sha256"] = replay_world._digest(checks)
            output.write_text(json.dumps(record), encoding="utf-8")
            _, actual, mismatches = replay_world.replay_record(output, library)
        self.assertEqual([], actual)
        self.assertEqual(1, len(mismatches))
        self.assertEqual("paidBuild 4 80000000", mismatches[0]["input"])
        self.assertEqual(len(lines)-1, mismatches[0]["input_line"])

    def test_record_rejects_switched_command_format(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "record.json"
            record = self._record(directory)
            record["format"] = "rw-lifecycle-replay"
            path.write_text(json.dumps(record), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "命令摘要"):
                replay_world.load_record(path)

    def test_lifecycle_rejects_malformed_commands_before_recording(self):
        from compare_lifecycle import build_cases
        library = self._library()
        lines = build_cases(115, 1)
        with tempfile.TemporaryDirectory() as directory:
            commands = Path(directory) / "commands.txt"
            output = Path(directory) / "record.json"
            for invalid in ("form 0 2 1", "paidBuild 1 3f800000 00000000", "kill 1",
                            "emit 1 3", "dump extra", "transforms 1 2 00000000", "tiles 1 0",
                            "events", "tiles", "attachmentBuild 1", "targets 1 2 3", "layers -1",
                            "teamState 1", "turretRuntime 1 1 0", "turretRuntime 4294967297 0",
                            "randomSeed 100000000", "combatStats 1 0 0 0", "combatStats 4294967297 0 0 0 0",
                            "weapons 1 1 0", "weapons 4294967297 0", "weapons 1 -1",
                            "ammo 1 1 0", "ammo 4294967297 0", "ammo 1 -1",
                            "area 1 1 0", "area 4294967297 0", "area 1 -1",
                            "income 4294967297 1 1 0", "producer 1 2", "teamEconomy 0 0 0 0 0 0",
                            "upgrade 1 2", "upgrade 4294967297 2 0", "upgrade 1 4294967298 0", "upgrade 1 2 -1",
                            "convertExtractor 1 6", "convertExtractor 4294967297 6 0", "convertExtractor 1 4294967302 0",
                            "convertExtractor 1 6 -1",
                            "unitLimit 4294967297 5", "unitLimit 0 -1", "produceBuilder 1", "produceBuilder 4294967297 0",
                            "repair 1 2", "repair 4294967297 2 0", "repair 1 4294967298 0", "repair 1 2 4294967296",
                            "reclaim 1 2", "reclaim 4294967297 2 0", "reclaim 1 4294967298 0", "reclaim 1 2 4294967296",
                            "buildCost 1 -1", "buildCost 1 4294967296", "clearOrders 4294967297",
                            "build 1 2 0 0", "build 4294967297 1 0 0 0", "build 1 4294967298 0 0 0",
                            "build 1 1 100000000 0 0", "build 1 1 0 0 4294967296", "placedProducer 1",
                            "rally 1 100000000 0", "rally 1 0", "clearRally -1",
                            "credit 4294967297 0", "spend 1 0 100000000", "incomeMultiplier 100000000",
                            "targetProfile 1 0 0", "targetProfile 4294967297 0 0 0 0 0 0",
                            "targetProfile 1 100000000 0 0 0 0 0", "attachmentKeepTeam 1 2 1", "attachmentKeepTeam 1 1 4294967297",
                            "transportRules 1 1 1 0 0 1 1 a", "transportRules 1 1 1 0 0 -1 1",
                            "transportRules 1 1 1 0 0 1 0 100000000", "transportRules 1 1 -1 0 0 0 0",
                            "tryLoadCargo 1 2", "canLoadCargo 1 2 1 0", "cargoSlots",
                            "transportRules 4294967297 1 1 0 0 0 0", "movement 1 4294967297",
                            "canLoadCargo 1 1 4294967296", "tryLoadCargo 1 -4294967295 0",
                            "cargoSlots 4294967297", "loadCargo 1 4294967297", "removeCargo 4294967297 1",
                            "transport 1 4294967296", "clearCargo 1 4294967297", "cargo 1 1 4294967297"):
                with self.subTest(invalid=invalid):
                    commands.write_text("\n".join(lines[:3] + [invalid]), encoding="utf-8")
                    with self.assertRaisesRegex(ValueError, "input 4"):
                        replay_world.record_commands(commands, output, library, lifecycle=True)
                    self.assertFalse(output.exists())

    def test_observer_detects_map_state_omitted_by_public_snapshot(self):
        # 真实 DLL 的最小端到端检查：空世界的公开 dump 不展示地图内容。
        from rw_world import WorldConfig
        from compare_world import hexwords, words
        library = self._library()
        lib = replay_world.load_terrain(library)
        lines = ["new " + hexwords(words(WorldConfig(1,2,2,20,20))), "dump",
                 "layer 1 4 000000ff 00000000 00000000 00000000", "dump",
                 "schedule 1 1 0 1 1 0 00000000 0 0 0 1 1 2 3f800000 3f800000"]
        snapshots, _, checks = replay_world.execute_commands(lib, lines)
        self.assertEqual(snapshots[0], snapshots[1])
        self.assertNotEqual(checks[1]["hash"], checks[3]["hash"])
        self.assertEqual([(1,0),(2,0),(3,0),(4,0),(5,1),(5,2),(5,0)],
                         [(item["input_line"], item["substep"]) for item in checks])
        again, _, again_checks = replay_world.execute_commands(lib, lines)
        self.assertEqual(snapshots, again)
        self.assertEqual(checks, again_checks)


if __name__ == "__main__":
    unittest.main()
