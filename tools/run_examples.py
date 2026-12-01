"""Compile/run Python, Java and Rust against the same C library; compare raw bits."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys

from build import ROOT, library_path

EXPECTED = "3fb4f32d 3fb516b8 c0262c85 3eb0eb52 40262c85 beb0eb52"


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
                    str(ROOT / "examples/java/Collision.java")], check=True)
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
    env = dict(os.environ)
    search = "PATH" if os.name == "nt" else "DYLD_LIBRARY_PATH" if sys.platform == "darwin" else "LD_LIBRARY_PATH"
    env[search] = str(build) + os.pathsep + env.get(search, "")
    commands = {
        "Python": [sys.executable, str(ROOT / "examples/python/collision.py"), str(library)],
        "Java": [java, "--enable-native-access=ALL-UNNAMED", "-cp", str(classes), "Collision", str(library)],
        "Rust": [str(executable)],
    }
    for language, command in commands.items():
        result = subprocess.run(command, check=True, capture_output=True, text=True, env=env)
        if result.stderr:
            print(result.stderr, file=sys.stderr, end="")
        actual = result.stdout.strip()
        if actual != EXPECTED:
            raise RuntimeError(f"{language}: expected {EXPECTED!r}, got {actual!r}")
        print(f"{language}: {actual}", flush=True)
    print("All three FFI examples match the raw-bit fixture.")


if __name__ == "__main__":
    main()
