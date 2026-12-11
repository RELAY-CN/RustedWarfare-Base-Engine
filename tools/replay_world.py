"""记录并重放世界命令流，比较 C 世界的确定性原始位状态。"""
import argparse
import hashlib
import json
from pathlib import Path
import sys

from build import ROOT, library_path
from compare_world import run_c
from rw_terrain import load as load_terrain


FORMAT = "rw-world-replay"
VERSION = 1


def library_sha256(path):
    """返回动态库的 SHA-256，便于定位记录使用的构建产物。"""
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def read_commands(path):
    """读取非空命令行，保留顺序和原始文本以便重放定位。"""
    lines = path.read_text(encoding="utf-8").splitlines()
    if not lines or any(not line.strip() for line in lines):
        raise ValueError(f"命令流含空行或为空：{path}")
    return lines


def build_record(lines, snapshots, origins, library):
    """组装版本化记录，拒绝快照和来源数量不一致。"""
    if len(snapshots) != len(origins):
        raise ValueError("快照与来源数量不一致")
    return {
        "format": FORMAT,
        "version": VERSION,
        "library_sha256": library_sha256(library),
        "command_count": len(lines),
        "snapshot_count": len(snapshots),
        "state_words": sum(len(snapshot.split()) for snapshot in snapshots),
        "commands": lines,
        "snapshots": snapshots,
        "origins": origins,
    }


def load_record(path):
    """读取并校验记录结构，避免把任意 JSON 当作回放输入。"""
    try:
        record = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise ValueError(f"无法读取回放记录：{path}") from error
    if not isinstance(record, dict) or record.get("format") != FORMAT or record.get("version") != VERSION:
        raise ValueError(f"不支持的回放格式：{path}")
    commands = record.get("commands")
    snapshots = record.get("snapshots")
    origins = record.get("origins")
    if (not isinstance(commands, list) or not commands or
            any(not isinstance(line, str) or not line.strip() for line in commands)):
        raise ValueError("回放记录的 commands 无效")
    if (not isinstance(snapshots, list) or not all(isinstance(value, str) for value in snapshots) or
            not isinstance(origins, list) or len(snapshots) != len(origins)):
        raise ValueError("回放记录的 snapshots/origins 无效")
    if record.get("command_count") != len(commands) or record.get("snapshot_count") != len(snapshots):
        raise ValueError("回放记录的数量元数据不一致")
    return record


def compare_snapshots(expected, actual, commands, origins):
    """比较逐次原始位快照，返回首批可复现差异。"""
    if len(expected) != len(actual):
        raise RuntimeError(f"回放快照数量不一致：记录 {len(expected)}，实际 {len(actual)}")
    mismatches = []
    for index, (expected_line, actual_line) in enumerate(zip(expected, actual)):
        expected_words, actual_words = expected_line.split(), actual_line.split()
        if expected_words == actual_words:
            continue
        differing = [word for word in range(max(len(expected_words), len(actual_words)))
                     if word >= len(expected_words) or word >= len(actual_words) or
                     expected_words[word] != actual_words[word]]
        origin = origins[index] if index < len(origins) else {"step": index + 1}
        input_line = origin.get("input_line", 0) if isinstance(origin, dict) else 0
        mismatches.append({
            "snapshot": index + 1,
            "input_line": input_line,
            "step": origin.get("step", index + 1) if isinstance(origin, dict) else index + 1,
            "input": commands[input_line - 1] if 0 < input_line <= len(commands) else None,
            "differing_words": differing,
            "recorded": expected_line,
            "actual": actual_line,
        })
        if len(mismatches) == 10:
            break
    return mismatches


def record_commands(command_file, output, library):
    """执行命令流并写出可重放的版本化记录。"""
    lines = read_commands(command_file)
    lib = load_terrain(library)
    snapshots, origins = run_c(lib, lines)
    record = build_record(lines, snapshots, origins, library)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(record, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    return record


def replay_record(record_file, library):
    """重新驱动动态库并返回记录快照与实际快照的差异。"""
    record = load_record(record_file)
    lib = load_terrain(library)
    actual, _ = run_c(lib, record["commands"])
    return record, actual, compare_snapshots(record["snapshots"], actual,
                                             record["commands"], record["origins"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("record", "replay"))
    parser.add_argument("--library", type=Path, default=library_path(ROOT / "build"))
    parser.add_argument("--input", type=Path, required=True,
                        help="record 时为文本命令流，replay 时为 JSON 记录")
    parser.add_argument("--output", type=Path,
                        help="record 时的 JSON 输出路径；replay 时可选差异报告路径")
    args = parser.parse_args()
    library = args.library.resolve()
    if not library.is_file():
        parser.error(f"动态库不存在：{library}")
    if args.command == "record":
        if not args.output:
            parser.error("record 需要 --output")
        record = record_commands(args.input.resolve(), args.output.resolve(), library)
        print(f"Recorded {record['snapshot_count']} snapshots ({record['state_words']} words) to {args.output}")
        return
    record, actual, mismatches = replay_record(args.input.resolve(), library)
    report = {
        "format": FORMAT,
        "version": VERSION,
        "recorded_library_sha256": record["library_sha256"],
        "replay_library_sha256": library_sha256(library),
        "commands": record["command_count"],
        "snapshots": len(actual),
        "mismatches": len(mismatches),
        "first_mismatches": mismatches,
    }
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, ensure_ascii=False))
    if mismatches:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
