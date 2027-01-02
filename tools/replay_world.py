"""记录并重放世界命令流，比较 C 世界的确定性原始位状态。"""
import argparse
import ctypes as C
import hashlib
import json
from pathlib import Path
import re

from build import ROOT, library_path
from compare_lifecycle import run_commands as run_lifecycle
from compare_world import run_c
from rw_lifecycle import load as load_lifecycle
from rw_terrain import load as load_terrain


FORMAT = "rw-world-replay"
LIFECYCLE_FORMAT = "rw-lifecycle-replay"
VERSION = 3
ABI_VERSION = 1
STATE_HASH_VERSION = 15
_SHA256 = re.compile(r"[0-9a-f]{64}\Z")
_WORD = re.compile(r"[0-9a-f]{8}\Z")
_HASH = re.compile(r"[0-9a-f]{16}\Z")


def library_sha256(path):
    """返回动态库的 SHA-256，便于定位记录使用的构建产物。"""
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def library_abi_version(path):
    """读取动态库导出的 ABI 版本，避免记录声明与实际库脱节。"""
    lib = C.CDLL(str(path.resolve()))
    function = lib.rw_abi_version
    function.argtypes = []
    function.restype = C.c_uint32
    return function()


def _digest(values):
    """规范化序列和字典后计算摘要，保留元素边界且不依赖 JSON 排版。"""
    content = json.dumps(values, ensure_ascii=False, sort_keys=True, separators=(",", ":"))
    return hashlib.sha256(content.encode("utf-8")).hexdigest()


def _command_digest(lines, record_format):
    # 既有世界 v3 保持原摘要。生命周期有同名异义命令，摘要必须区分解释方式。
    return _digest(lines if record_format == FORMAT else {"format": record_format, "commands": lines})


def _positive_int(value):
    return isinstance(value, int) and not isinstance(value, bool) and value > 0


def _nonnegative_int(value):
    return isinstance(value, int) and not isinstance(value, bool) and value >= 0


def _validate_snapshot_tokens(snapshots):
    for index, snapshot in enumerate(snapshots, 1):
        # 空世界的逐单位快照是空串，仍须保留这一帧的来源和哈希。
        if snapshot.isspace() or any(not _WORD.fullmatch(token) for token in snapshot.split()):
            raise ValueError(f"回放记录的 snapshots[{index}] 含非法状态字")


def _validate_state_checks(checks, command_count):
    if not isinstance(checks, list) or not checks:
        raise ValueError("回放记录的 state_checks 无效")
    expected_line, expected_substep = 1, 1
    for check in checks:
        if (not isinstance(check, dict) or set(check) != {"input_line", "substep", "hash"} or
                not _positive_int(check["input_line"]) or
                not _nonnegative_int(check["substep"]) or
                not isinstance(check["hash"], str) or not _HASH.fullmatch(check["hash"]) or
                check["input_line"] != expected_line or expected_line > command_count):
            raise ValueError("回放记录的 state_checks 内容或顺序无效")
        if check["substep"] == 0:
            expected_line += 1
            expected_substep = 1
        elif check["substep"] == expected_substep:
            expected_substep += 1
        else:
            raise ValueError("回放记录的 state_checks 内部帧序号无效")
    if expected_line != command_count + 1:
        raise ValueError("回放记录的 state_checks 未覆盖全部命令")


def execute_commands(lib, lines, *, lifecycle_lib=None):
    """复用命令执行器，并在命令边界及内部帧记录完整世界哈希。"""
    if lib.rw_world_state_hash_version() != STATE_HASH_VERSION:
        raise ValueError("动态库状态哈希版本不受支持")
    checks = []

    def capture(world, input_line, substep):
        low, high = C.c_uint32(), C.c_uint32()
        status = lib.rw_world_state_hash(world, C.byref(low), C.byref(high))
        if status != 0:
            raise RuntimeError(f"读取世界状态哈希失败：命令 {input_line}，内部帧 {substep}，状态 {status}")
        checks.append({"input_line": input_line, "substep": substep,
                       "hash": f"{high.value:08x}{low.value:08x}"})

    if lifecycle_lib is None:
        snapshots, origins = run_c(lib, lines, on_state=capture)
    else:
        snapshots, origins = run_lifecycle(lifecycle_lib, lib, lines, on_state=capture)
    return snapshots, origins, checks


def read_commands(path):
    """读取非空命令行，保留顺序和原始文本以便重放定位。"""
    lines = path.read_text(encoding="utf-8").splitlines()
    if not lines or any(not line.strip() for line in lines):
        raise ValueError(f"命令流含空行或为空：{path}")
    return lines


def build_record(lines, snapshots, origins, library, *, state_checks, lifecycle=False):
    """组装版本化记录，拒绝快照和来源数量不一致。"""
    if len(snapshots) != len(origins):
        raise ValueError("快照与来源数量不一致")
    _validate_snapshot_tokens(snapshots)
    _validate_state_checks(state_checks, len(lines))
    if library_abi_version(library) != ABI_VERSION:
        raise ValueError("动态库 ABI 版本不受支持")
    record_format = LIFECYCLE_FORMAT if lifecycle else FORMAT
    return {
        "format": record_format,
        "version": VERSION,
        "abi_version": ABI_VERSION,
        "state_hash_version": STATE_HASH_VERSION,
        "library_sha256": library_sha256(library),
        "command_sha256": _command_digest(lines, record_format),
        "snapshot_sha256": _digest(snapshots),
        "origin_sha256": _digest(origins),
        "state_check_sha256": _digest(state_checks),
        "command_count": len(lines),
        "snapshot_count": len(snapshots),
        "state_words": sum(len(snapshot.split()) for snapshot in snapshots),
        "commands": lines,
        "snapshots": snapshots,
        "origins": origins,
        "state_checks": state_checks,
    }


def load_record(path):
    """读取并校验记录结构，避免把任意 JSON 当作回放输入。"""
    try:
        record = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise ValueError(f"无法读取回放记录：{path}") from error
    if (not isinstance(record, dict) or record.get("format") not in (FORMAT, LIFECYCLE_FORMAT)
            or record.get("version") != VERSION):
        raise ValueError(f"不支持的回放格式：{path}")
    if not _positive_int(record.get("abi_version")) or record["abi_version"] != ABI_VERSION:
        raise ValueError("回放记录的 ABI 版本无效")
    if (not _positive_int(record.get("state_hash_version")) or
            record["state_hash_version"] != STATE_HASH_VERSION):
        raise ValueError("回放记录的状态哈希版本无效")
    for name in ("library_sha256", "command_sha256", "snapshot_sha256", "origin_sha256", "state_check_sha256"):
        value = record.get(name)
        if not isinstance(value, str) or not _SHA256.fullmatch(value):
            raise ValueError(f"回放记录的 {name} 无效")
    commands = record.get("commands")
    snapshots = record.get("snapshots")
    origins = record.get("origins")
    if (not isinstance(commands, list) or not commands or
            any(not isinstance(line, str) or not line.strip() or len(line.splitlines()) != 1
                for line in commands)):
        raise ValueError("回放记录的 commands 无效")
    if (not isinstance(snapshots, list) or not all(isinstance(value, str) for value in snapshots) or
            not isinstance(origins, list) or len(snapshots) != len(origins)):
        raise ValueError("回放记录的 snapshots/origins 无效")
    if (not _nonnegative_int(record.get("command_count")) or
            not _nonnegative_int(record.get("snapshot_count")) or
            record["command_count"] != len(commands) or
            record["snapshot_count"] != len(snapshots)):
        raise ValueError("回放记录的数量元数据不一致")
    _validate_snapshot_tokens(snapshots)
    expected_words = sum(len(snapshot.split()) for snapshot in snapshots)
    if (not isinstance(record.get("state_words"), int) or isinstance(record["state_words"], bool) or
            record["state_words"] != expected_words):
        raise ValueError("回放记录的状态字数量元数据不一致")
    if record["command_sha256"] != _command_digest(commands, record["format"]):
        raise ValueError("回放记录的命令摘要不一致")
    if record["snapshot_sha256"] != _digest(snapshots):
        raise ValueError("回放记录的快照摘要不一致")
    for index, origin in enumerate(origins, 1):
        if (not isinstance(origin, dict) or
                not _positive_int(origin.get("input_line")) or
                not _positive_int(origin.get("step")) or
                origin["input_line"] > len(commands) or
                origin["step"] != index):
            raise ValueError(f"回放记录的 origins[{index}] 无效")
    if record["origin_sha256"] != _digest(origins):
        raise ValueError("回放记录的来源摘要不一致")
    _validate_state_checks(record.get("state_checks"), len(commands))
    if record["state_check_sha256"] != _digest(record["state_checks"]):
        raise ValueError("回放记录的状态哈希摘要不一致")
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


def record_commands(command_file, output, library, *, lifecycle=False):
    """执行命令流并写出可重放的版本化记录。"""
    lines = read_commands(command_file)
    lib = load_terrain(library)
    snapshots, origins, checks = execute_commands(lib, lines, lifecycle_lib=load_lifecycle(library) if lifecycle else None)
    record = build_record(lines, snapshots, origins, library, state_checks=checks, lifecycle=lifecycle)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(record, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    return record


def replay_record(record_file, library):
    """重新驱动动态库并返回记录快照与实际快照的差异。"""
    record = load_record(record_file)
    current_hash = library_sha256(library)
    if current_hash != record["library_sha256"]:
        raise ValueError("回放记录与当前动态库 SHA-256 不一致")
    if library_abi_version(library) != record["abi_version"]:
        raise ValueError("回放记录与当前动态库 ABI 版本不一致")
    lib = load_terrain(library)
    lifecycle_lib = load_lifecycle(library) if record["format"] == LIFECYCLE_FORMAT else None
    actual, origins, checks = execute_commands(lib, record["commands"], lifecycle_lib=lifecycle_lib)
    if origins != record["origins"]:
        raise RuntimeError("回放快照来源与实际执行不一致")
    mismatches = compare_snapshots(record["snapshots"], actual, record["commands"], record["origins"])
    expected = record["state_checks"]
    if len(expected) != len(checks):
        raise RuntimeError(f"回放状态哈希数量不一致：记录 {len(expected)}，实际 {len(checks)}")
    for index, (before, after) in enumerate(zip(expected, checks), 1):
        if (before["input_line"], before["substep"]) != (after["input_line"], after["substep"]):
            raise RuntimeError(f"回放状态哈希来源不一致：检查点 {index}")
        if before["hash"] != after["hash"] and len(mismatches) < 10:
            mismatches.append({"kind": "world_state_hash", "checkpoint": index,
                               "input_line": before["input_line"], "substep": before["substep"],
                               "input": record["commands"][before["input_line"] - 1],
                               "recorded": before["hash"], "actual": after["hash"]})
    return record, actual, mismatches


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("record", "replay"))
    parser.add_argument("--lifecycle", action="store_true", help="录制 compare_lifecycle 的命令流，重放时自动识别")
    parser.add_argument("--library", type=Path, default=library_path(ROOT / "build"))
    parser.add_argument("--input", type=Path, required=True,
                        help="record 时为文本命令流，replay 时为 JSON 记录")
    parser.add_argument("--output", type=Path,
                        help="record 时的 JSON 输出路径；replay 时可选差异报告路径")
    args = parser.parse_args()
    if args.lifecycle and args.command != "record":
        parser.error("--lifecycle 仅用于 record，replay 按记录格式执行")
    library = args.library.resolve()
    if not library.is_file():
        parser.error(f"动态库不存在：{library}")
    if args.command == "record":
        if not args.output:
            parser.error("record 需要 --output")
        record = record_commands(args.input.resolve(), args.output.resolve(), library, lifecycle=args.lifecycle)
        print(f"Recorded {record['snapshot_count']} snapshots ({record['state_words']} words) to {args.output}")
        return
    record, actual, mismatches = replay_record(args.input.resolve(), library)
    report = {
        "format": record["format"],
        "version": VERSION,
        "abi_version": record["abi_version"],
        "state_hash_version": record["state_hash_version"],
        "state_checks": len(record["state_checks"]),
        "state_check_sha256": record["state_check_sha256"],
        "recorded_library_sha256": record["library_sha256"],
        "replay_library_sha256": library_sha256(library),
        "command_sha256": record["command_sha256"],
        "snapshot_sha256": record["snapshot_sha256"],
        "origin_sha256": record["origin_sha256"],
        "commands": record["command_count"],
        "snapshots": len(actual),
        "state_words": record["state_words"],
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
