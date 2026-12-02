"""Compile/run Python, Java and Rust against the same C library; compare raw bits."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys

from build import ROOT, library_path

EXPECTED = "3fb4f32d 3fb516b8 c0262c85 3eb0eb52 40262c85 beb0eb52"
WORLD_EXPECTED = ("00000780 00000078 4325a3d5 4329c4e0 00000000 00000000 00000002 0000080a "
                  "00000001 4339a412 4329c5a9 00000000 00000000 00000001 0000080b 00000000")
ROUTE_EXPECTED = ("00000000 00000000 00000004 432a0000 433e0000 433e0000 433e0000 "
                  "43520000 433e0000 43624000 4328c000\n4361b4e2 43294222 00000000\n"
                  "42f59c38 4348539c 00000000")


def required_tool(name, explicit=None):
    if explicit:
        return str(Path(explicit).resolve())
    if found := shutil.which(name):
        return found
    if name == "rustc" and os.name == "nt":
        found = sorted((ROOT / ".local/tools").glob("rustc-*/rustc/bin/rustc.exe"))
        if found:
            return str(found[-1])
    raise SystemExit(f"Missing {name}: install it or supply its explicit path. Nothing was skipped.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build")
    parser.add_argument("--rustc")
    parser.add_argument("--rust-linker")
    parser.add_argument("--java")
    parser.add_argument("--javac")
    args = parser.parse_args()
    build = args.build_dir.resolve()
    library = library_path(build)
    if not library.is_file():
        parser.error(f"Build the C library first: {library}")
    rustc = required_tool("rustc", args.rustc)
    javac = required_tool("javac", args.javac)
    java = required_tool("java", args.java)
    classes = build / "examples"
    classes.mkdir(exist_ok=True)
    subprocess.run([javac, "-encoding", "UTF-8", "-d", str(classes),
                    str(ROOT / "examples/java/Collision.java"), str(ROOT / "bindings/java/RwWorld.java"),
                    str(ROOT / "examples/java/World.java")], check=True)
    executable = build / ("rust_collision.exe" if os.name == "nt" else "rust_collision")
    command = [rustc, "--edition=2024", str(ROOT / "examples/rust/collision.rs"),
               "-L", "native=" + str(build), "-C", "panic=abort", "-o", str(executable)]
    if args.rust_linker:
        command += ["-C", "linker=" + str(Path(args.rust_linker).resolve())]
    elif os.name == "nt":
        # 官方 rust-mingw 组件可提供与 GNU Rust 匹配的自包含链接器。
        bundled = Path(rustc).resolve().parents[1] / (
            "lib/rustlib/x86_64-pc-windows-gnu/bin/self-contained/x86_64-w64-mingw32-gcc.exe")
        if bundled.is_file():
            command += ["-C", "linker=" + str(bundled), "-C", "link-self-contained=yes"]
    subprocess.run(command, check=True)
    world_executable = build / ("rust_world.exe" if os.name == "nt" else "rust_world")
    world_command = [str(ROOT / "examples/rust/world.rs") if item == str(ROOT / "examples/rust/collision.rs")
                     else str(world_executable) if item == str(executable) else item for item in command]
    subprocess.run(world_command, check=True)
    env = dict(os.environ)
    search = "PATH" if os.name == "nt" else "DYLD_LIBRARY_PATH" if sys.platform == "darwin" else "LD_LIBRARY_PATH"
    env[search] = str(build) + os.pathsep + env.get(search, "")
    commands = {
        "Python": ([sys.executable, str(ROOT / "examples/python/collision.py"), str(library)], EXPECTED),
        "Java": ([java, "--enable-native-access=ALL-UNNAMED", "-cp", str(classes), "Collision", str(library)], EXPECTED),
        "Rust": ([str(executable)], EXPECTED),
        "Python world": ([sys.executable, str(ROOT / "examples/python/world.py"), str(library), "--route"], WORLD_EXPECTED+"\n"+ROUTE_EXPECTED),
        "Java world": ([java, "--enable-native-access=ALL-UNNAMED", "-cp", str(classes), "World", str(library), "--route"], WORLD_EXPECTED+"\n"+ROUTE_EXPECTED),
        "Rust world": ([str(world_executable),"--route"], WORLD_EXPECTED+"\n"+ROUTE_EXPECTED),
    }
    for language, (command, expected) in commands.items():
        result = subprocess.run(command, check=True, capture_output=True, text=True, env=env)
        if result.stderr:
            print(result.stderr, file=sys.stderr, end="")
        actual = result.stdout.strip()
        if actual != expected:
            raise RuntimeError(f"{language}: expected {expected!r}, got {actual!r}")
        print(f"{language}: {actual}", flush=True)
    print("All three FFI examples match the raw-bit fixture.")


if __name__ == "__main__":
    main()
