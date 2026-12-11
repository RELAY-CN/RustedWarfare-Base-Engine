"""离线世界回放记录的格式与差异定位测试。"""
import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import replay_world


class ReplayWorldTest(unittest.TestCase):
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
            path.write_text(json.dumps({
                "format": replay_world.FORMAT,
                "version": replay_world.VERSION,
                "command_count": 2,
                "snapshot_count": 1,
                "commands": ["dump"],
                "snapshots": ["00000000"],
                "origins": [{}],
            }), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "数量元数据"):
                replay_world.load_record(path)

    def test_record_round_trip_preserves_commands_and_snapshots(self):
        with tempfile.TemporaryDirectory() as directory:
            library = Path(directory) / "rw_engine.dll"
            library.write_bytes(b"test-library")
            output = Path(directory) / "record.json"
            original = replay_world.build_record(
                ["dump"], ["00000000"], [{"input_line": 1, "step": 1}], library)
            output.write_text(json.dumps(original), encoding="utf-8")
            loaded = replay_world.load_record(output)
            self.assertEqual(original["commands"], loaded["commands"])
            self.assertEqual(original["snapshots"], loaded["snapshots"])


if __name__ == "__main__":
    unittest.main()
