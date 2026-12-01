"""Compare static path costs from local TMX tile metadata against original Java code."""
import argparse
import array
import base64
import ctypes as C
import gzip
import os
from pathlib import Path
import struct
import subprocess
import sys
import xml.etree.ElementTree as ET
import zipfile
import zlib

from compare_reference import ROOT, sha, write_report
from build import library_path
from rw_terrain import MapTile, TileCost, load
from rw_world import WorldConfig
from rw_tmx import from_tmx


def properties(tile):
    names = {p.get("name") for p in tile.findall("properties/property")}
    if names & {"unit", "customUnit", "showFog"}:
        return b"\0\0"
    flags = 1
    for bit, keys in [(2, {"water"}), (4, {"water-bridge"}), (8, {"lava", "lava-cliff"}),
                      (16, {"lava-cliff", "cliff", "cliff-soft"}), (32, {"trees", "large-cliff"}),
                      (64, {"res_pool"})]:
        if names & keys:
            flags |= bit
    cost = 255 if names & {"large-rock", "block-land"} else 40 if "small-rock" in names else 0
    return bytes((flags, cost))


def map_input(path, tilesets):
    doc = ET.parse(path).getroot()
    width, height = int(doc.get("width")), int(doc.get("height"))
    lookup = {0: bytes(2)}
    sets = doc.findall("tileset")
    for index, tileset in enumerate(sets):
        start = int(tileset.get("firstgid"))
        end = int(sets[index+1].get("firstgid")) if index+1 < len(sets) else 1 << 29
        if source := tileset.get("source"):
            parts = source.replace("\\", "/").split("/")
            possible = [tilesets / source, *(tilesets.joinpath(*parts[-k:]) for k in (3, 2, 1))]
            filename = next((path for path in possible if path.is_file()), None)
            if filename is None: raise FileNotFoundError(source)
            tileset = ET.parse(filename).getroot()
        for tile in tileset.findall("tile"):
            gid = start + int(tile.get("id"))
            if gid < end: lookup[gid] = properties(tile)
    result = bytearray(width * height * 6)
    for layer in doc.findall("layer"):
        name = layer.get("name").lower()
        if name not in {"ground", "items", "objects", "pathingoverride"}:
            continue
        offset = 0 if name == "ground" else 4 if name == "pathingoverride" else 2
        data = layer.find("data")
        if data.get("encoding") != "base64": raise ValueError("unsupported layer encoding")
        values = base64.b64decode("".join(data.text.split()), validate=True)
        if data.get("compression") == "gzip": values = gzip.decompress(values)
        elif data.get("compression") == "zlib": values = zlib.decompress(values)
        elif data.get("compression"): raise ValueError("unsupported compression")
        if len(values) != width * height * 4: raise ValueError("invalid layer length")
        for index, (value,) in enumerate(struct.iter_unpack("<I", values)):
            pos = 6 * (index % width * height + index // width) + offset
            result[pos:pos+2] = lookup.get(value & 0x1fffffff, b"\x01\0")
    return width, height, result


def prepare(lib, paths, assets, out, tmx, groups):
    lengths = []
    with (out/"maps.bin").open("wb") as inputs, (out/"c.bin").open("wb") as expected:
        inputs.write(struct.pack(">I", len(paths)))
        for path in paths:
            w, h, data = map_input(path, assets/"tilesets")
            inputs.write(struct.pack(">II",w,h))
            inputs.write(data)
            world = C.c_void_p()
            cfg = WorldConfig(1,w,h,20,20)
            try:
                if tmx:
                    world = from_tmx(lib,path.read_bytes(),assets/"tilesets",1)
                else:
                    if lib.rw_world_create(C.byref(cfg),C.byref(world)): raise RuntimeError("create failed")
                    tiles = (MapTile * (w*h)).from_buffer(data)
                    if lib.rw_world_set_map_tiles(world,tiles,w*h): raise RuntimeError("map init failed")
                costs = (TileCost * (w*h))()
                ids = (C.c_int16 * (w*h))() if groups else None
                for kind in range(8):
                    if groups:
                        if kind in (0,2,3): continue
                        if lib.rw_world_get_groups(world,kind,ids,w*h): raise RuntimeError("group read failed")
                        data_be = array.array("h")
                        data_be.frombytes(bytes(ids))
                        if sys.byteorder == "little": data_be.byteswap()
                        expected.write(data_be.tobytes())
                        continue
                    if lib.rw_world_get_cost_layer(world,kind,costs,w*h): raise RuntimeError("layer read failed")
                    expected.write(bytes(costs))
            finally:
                lib.rw_world_destroy(world)
            lengths.append((w,h))
    return lengths


def compare_files(expected, actual, paths, sizes, groups):
    differences, first = 0, None
    stride = 2 if groups else 4
    with expected.open("rb") as c, actual.open("rb") as ref:
        for path,(w,h) in zip(paths,sizes):
            for kind in range(8):
                if groups and kind in (0,2,3): continue
                a,b = c.read(stride*w*h),ref.read(stride*w*h)
                if len(a) != stride*w*h or len(a) != len(b): raise ValueError("short layer")
                if a == b: continue
                for pos,(cv,rv) in enumerate(zip(a,b)):
                    if cv == rv: continue
                    differences += 1
                    if first is None:
                        first = dict(map=path.name,kind=kind,x=pos//stride//h,y=pos//stride%h,field=pos%stride,c=cv,reference=rv)
        if ref.read(1) or c.read(1): raise ValueError("extra cost data")
    return dict(maps=len(paths),bytes=actual.stat().st_size,mismatches=differences,first=first)


def run(args,out,report):
    assets = args.desktop.resolve()/"assets"
    paths = sorted((assets/"maps").rglob("*.tmx"))
    if args.limit: paths = paths[:args.limit]
    if not paths: raise ValueError("no TMX maps found")
    sizes = prepare(load(args.library),paths,assets,out,args.tmx,args.groups)
    classes = out/"classes"
    classes.mkdir(exist_ok=True)
    sources = ROOT/"tests/oracle"
    subprocess.run(["javac","-encoding","UTF-8","-cp",str(args.asm_jar),"-d",str(classes),
                    *[str(sources/n) for n in ("ReferenceMath.java","ReferenceUnits.java","ReferenceMap.java")]],check=True)
    desktop = args.desktop.resolve()/"game-lib.jar"
    with zipfile.ZipFile(args.hps_zip) as archive:
        jars = [n for n in archive.namelist() if n.endswith("/Server-Core/libs/game-lib.jar")]
        if len(jars) != 1: raise ValueError("expected exactly one HPS game jar")
        hps = out/"hps-game-lib.jar"
        hps.write_bytes(archive.read(jars[0]))
    refs = [("desktop",desktop),("hps",hps)]
    if args.apk_jar: refs.append(("apk",args.apk_jar.resolve()))
    for name,jar in refs:
        cp = [classes,args.asm_jar.resolve(),jar,desktop,args.desktop.resolve()/"libs/*"]
        if name == "apk":
            android = out/"android"
            android.mkdir(exist_ok=True)
            subprocess.run(["javac","-cp",os.pathsep.join(map(str,cp)),"-d",str(android),
                            *[str(p) for p in (sources/"android/graphics").glob("*.java")]],check=True)
            cp.insert(0,android)
        actual = out/(name+".bin")
        subprocess.run(["java","-cp",os.pathsep.join(map(str,cp)),"ReferenceMap",str(out/"maps.bin"),
                        str(actual),str(jar),name,"groups" if args.groups else "costs"],check=True)
        result = compare_files(out/"c.bin",actual,paths,sizes,args.groups)
        report["references"][name] = dict(sha256=sha(jar),**result)
        write_report(out,report)
        print(name,result,flush=True)
    return all(v["mismatches"] == 0 for v in report["references"].values())


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for key in ("desktop","hps-zip","asm-jar"): p.add_argument("--"+key,type=Path,required=True)
    p.add_argument("--apk-jar",type=Path)
    p.add_argument("--library",type=Path,default=library_path(ROOT/"build"))
    p.add_argument("--output",type=Path,default=ROOT/".local/map-comparison")
    p.add_argument("--limit",type=int)
    p.add_argument("--groups",action="store_true",help="Compare static connected-component IDs for five movement types")
    p.add_argument("--tmx",action="store_true",help="Pass original TMX and TSX bytes to the C library")
    args = p.parse_args()
    out = args.output.resolve()
    if out.is_relative_to(ROOT) and not out.is_relative_to(ROOT/".local"): p.error("use .local for private data")
    out.mkdir(parents=True,exist_ok=True)
    report = {"status":"running","tmx":args.tmx,"groups":args.groups,"library_sha256":sha(args.library),"references":{}}
    write_report(out,report)
    try:
        passed = run(args,out,report)
        report["status"] = "passed" if passed else "failed"
    except BaseException as exc:
        report.update(status="failed",error=repr(exc))
        raise
    finally: write_report(out,report)
    if not passed: raise SystemExit(1)


if __name__ == "__main__":
    main()
