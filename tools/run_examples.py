"""Compile/run Python, Java and Rust against the same C library; compare raw bits."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys

from build import ROOT, library_path, shared_tools_dir

EXPECTED = "3fb4f32d 3fb516b8 c0262c85 3eb0eb52 40262c85 beb0eb52"
WORLD_EXPECTED = ("00000780 00000078 4325a3d5 4329c4e0 00000000 00000000 00000002 0000080a "
                  "00000001 4339a412 4329c5a9 00000000 00000000 00000001 0000080b 00000000\n"
                  "hash 15 36db3cf91e5aa967")
ROUTE_EXPECTED = ("00000000 00000000 00000004 432a0000 433e0000 433e0000 433e0000 "
                  "43520000 433e0000 43624000 4328c000\n4361b4e2 43294222 00000000\n"
                  "42f59c38 4348539c 00000000")
FORMATION_EXPECTED = ("1 3 3 433613a7 432a7958\n2 3 3 43524775 430f6b19\n3 0 3 435661b1 43247989\n"
                      "1 0 2 4352bd67 4339897b\n2 0 2 436d31ff 432159c4\n3 0 3 435bf64a 43282db7")
HEALTH_EXPECTED = (
    "42c20000 42c80000 00000000 41200000 41200000 00000000 c0400000 3f800000 0000002a 00000007 00000000 c0000000 00000000\n"
    "42c80000 42c80000 41200000 41200000 41200000 00000000 c0400000 3f800000 0000002a 00000007 00000000\n"
    "00000000 42c80000 00000000 41200000 41a00000 00000000 c0400000 3f800000 0000002b 00000000 00000000 42200000 00000001")
HEALTH_EXPECTED = HEALTH_EXPECTED + "\n" + HEALTH_EXPECTED
HEALTH_EXPECTED += (
    "\n3f600000 40600000 41000000 3f800000 40000000 3e000000"
    "\n3f800000 00000000 41000000 3f800000 40000000 00000000"
    "\n00000000 bf800000 41000000 3f800000 40000000 c3330000")
LIFECYCLE_EXPECTED = "0 1 2 0 1\n0 1 1 32 1 1 0 0 0 1\n0 0 1"


def required_tool(name, explicit=None):
    if explicit:
        return str(Path(explicit).resolve())
    if found := shutil.which(name):
        return found
    if name == "rustc" and os.name == "nt":
        found = sorted(shared_tools_dir().glob("rustc-*/rustc/bin/rustc.exe"))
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
                    str(ROOT / "examples/java/World.java"), str(ROOT / "examples/java/Formation.java"),
                    str(ROOT / "bindings/java/RwCombat.java"), str(ROOT / "examples/java/Health.java"),
                    str(ROOT / "examples/java/Lifecycle.java")], check=True)
    command = [rustc, "--edition=2024", "-L", "native=" + str(build), "-C", "panic=abort"]
    if args.rust_linker:
        command += ["-C", "linker=" + str(Path(args.rust_linker).resolve())]
    elif os.name == "nt":
        # 官方 rust-mingw 组件可提供与 GNU Rust 匹配的自包含链接器。
        bundled = Path(rustc).resolve().parents[1] / (
            "lib/rustlib/x86_64-pc-windows-gnu/bin/self-contained/x86_64-w64-mingw32-gcc.exe")
        if bundled.is_file():
            command += ["-C", "linker=" + str(bundled), "-C", "link-self-contained=yes"]
    executables = {}
    for name in ("collision", "world", "formation", "health", "lifecycle"):
        exe = build / ("rust_" + name + (".exe" if os.name == "nt" else ""))
        subprocess.run([*command, str(ROOT / "examples/rust" / (name + ".rs")), "-o", str(exe)], check=True)
        executables[name] = str(exe)
    env = dict(os.environ)
    search = "PATH" if os.name == "nt" else "DYLD_LIBRARY_PATH" if sys.platform == "darwin" else "LD_LIBRARY_PATH"
    env[search] = str(build) + os.pathsep + env.get(search, "")
    commands = {
        "Python": ([sys.executable, str(ROOT / "examples/python/collision.py"), str(library)], EXPECTED),
        "Java": ([java, "--enable-native-access=ALL-UNNAMED", "-cp", str(classes), "Collision", str(library)], EXPECTED),
        "Rust": ([executables["collision"]], EXPECTED),
        "Python world": ([sys.executable, str(ROOT / "examples/python/world.py"), str(library), "--route"], WORLD_EXPECTED+"\n"+ROUTE_EXPECTED),
        "Java world": ([java, "--enable-native-access=ALL-UNNAMED", "-cp", str(classes), "World", str(library), "--route"], WORLD_EXPECTED+"\n"+ROUTE_EXPECTED),
        "Rust world": ([executables["world"],"--route"], WORLD_EXPECTED+"\n"+ROUTE_EXPECTED),
        "Python formation": ([sys.executable, str(ROOT / "examples/python/formation.py"), str(library)], FORMATION_EXPECTED),
        "Java formation": ([java, "--enable-native-access=ALL-UNNAMED", "-cp", str(classes), "Formation", str(library)], FORMATION_EXPECTED),
        "Rust formation": ([executables["formation"]], FORMATION_EXPECTED),
        "Python health": ([sys.executable, str(ROOT / "examples/python/health.py"), str(library)], HEALTH_EXPECTED),
        "Java health": ([java, "--enable-native-access=ALL-UNNAMED", "-cp", str(classes), "Health", str(library)], HEALTH_EXPECTED),
        "Rust health": ([executables["health"]], HEALTH_EXPECTED),
        "Python lifecycle": ([sys.executable, str(ROOT / "examples/python/lifecycle.py"), str(library)], LIFECYCLE_EXPECTED),
        "Java lifecycle": ([java, "--enable-native-access=ALL-UNNAMED", "-cp", str(classes), "Lifecycle", str(library)], LIFECYCLE_EXPECTED),
        "Rust lifecycle": ([executables["lifecycle"]], LIFECYCLE_EXPECTED),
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
