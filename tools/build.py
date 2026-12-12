"""Build the standalone C17 library without external runtime dependencies."""
import argparse
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]


def shared_tools_dir():
    """Locate opt-in portable tools; never download into the project tree."""
    configured = os.environ.get("RW_TOOLS_DIR")
    if configured:
        return Path(configured).expanduser().resolve()
    return Path("C:/LIbs") if os.name == "nt" else None


def compiler(explicit=None):
    selected = explicit or os.environ.get("CC")
    if selected:
        if Path(selected).is_file():
            return [selected]
        parts = shlex.split(selected, posix=os.name != "nt")
        return [part[1:-1] if os.name == "nt" and len(part) >= 2 and
                part[0] == part[-1] and part[0] in "\"'" else part for part in parts]
    for name in ("clang", "gcc", "cc"):
        if path := shutil.which(name):
            return [path]
    shared = shared_tools_dir()
    local = sorted(shared.glob("zig-*/zig.exe")) if shared else []
    if local:
        return [str(local[0]), "cc"]
    raise SystemExit("No C compiler: install Clang/GCC or set CC. No automatic downloads.")


def library_path(build):
    return build / ("rw_engine.dll" if os.name == "nt" else
                    "librw_engine.dylib" if sys.platform == "darwin" else "librw_engine.so")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc")
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build")
    parser.add_argument("--test", action="store_true")
    parser.add_argument("--debug", action="store_true")
    args = parser.parse_args()
    build = args.build_dir.resolve()
    build.mkdir(parents=True, exist_ok=True)
    cc = compiler(args.cc)
    flags = ["-std=c17", "-O0" if args.debug else "-O2", "-Wall", "-Wextra", "-Werror",
             "-Wpedantic", "-fno-fast-math", "-ffp-contract=off", "-fexcess-precision=standard",
             "-fvisibility=hidden", "-I", str(ROOT / "include")]
    sources = [str(ROOT / "src" / name) for name in
               ("rw_math.c", "rw_motion.c", "rw_collision.c", "rw_world.c", "rw_terrain.c", "rw_path.c", "rw_formation.c", "rw_combat.c")]
    shared = ["-shared", "-DRW_BUILD_SHARED"]
    if os.name == "nt":
        # 与 DLL 同次刷新导入库，避免 Rust 链接到上次构建残留的导出符号。
        target = subprocess.check_output(cc + ["-dumpmachine"], text=True).strip()
        import_library = str(build / "rw_engine.lib")
        shared += (["-Xlinker", "/IMPLIB:" + import_library] if "msvc" in target else
                   ["-Xlinker", "--out-implib", "-Xlinker", import_library])
    else:
        shared += ["-fPIC"]
    command = cc + flags + shared + sources + ["-o", str(library_path(build)), "-lm"]
    subprocess.run(command, check=True, cwd=ROOT)
    print("Built", library_path(build), flush=True)
    if args.test:
        for name in ("test_engine", "test_world", "test_terrain", "test_combat", "test_lifecycle_alloc"):
            executable = build / (name + (".exe" if os.name == "nt" else ""))
            test_sources = ([s for s in sources if Path(s).name not in ("rw_world.c", "rw_formation.c")]
                            if name == "test_lifecycle_alloc" else sources)
            subprocess.run(cc + flags + test_sources + [str(ROOT / "tests" / (name + ".c")),
                           "-o", str(executable), "-lm"], check=True, cwd=ROOT)
            subprocess.run([str(executable)], check=True)


if __name__ == "__main__":
    main()
