"""A6 parity: fc_dump ptc|i2e|aqu|ref against an independent offset-table decoder.

The C++ readers port the original fread order. This script decodes the same files from fixed
OFFSETS instead: PTC through the in-memory layout of FLParticleData's 0xB0 record (file field ->
record offset), I2E through the 100-byte frame struct, REF through
the 0x10C records, AQU sequentially. Every file of every kind is
compared field by field.

Usage: python -I tests/assets/effects_parity.py --fc-dump build/.../fc_dump.exe [--game-dir D]
Exit 0 = all equal, 1 = a difference, 2 = setup problem.
"""
import argparse
import json
import os
import struct
import subprocess
import sys
import tempfile

DEFAULT_GAME = r"C:\Program Files (x86)\Gamescampus\FishingChamp"


def run(fc_dump, game, *args):
    cmd = [fc_dump, "--game-dir", game, *args]
    out = subprocess.run(cmd, capture_output=True, check=False)
    if out.returncode != 0:
        raise RuntimeError(f"{' '.join(args)}: exit {out.returncode}: {out.stderr.decode(errors='replace')}")
    return out.stdout.decode("utf-8")


def cstr(b):
    return b.split(b"\0", 1)[0].decode("cp949", "replace")


def f32(d, o):
    return struct.unpack_from("<f", d, o)[0]


def i32(d, o):
    return struct.unpack_from("<i", d, o)[0]


def u32(d, o):
    return struct.unpack_from("<I", d, o)[0]


# PTC: file offset of each field for the exe layout, written as FLParticleData record offsets
# (record = LeParticleSys - 4). The reader fills the record in this file order:
#   type, bounds(6f), count, spread .. duration,
#   unused_48, base velocity, wobble .. spread_z,
#   colour count, colours, loop, then char[256].
PTC_EXE = {  # name: (file offset, kind)
    "type": (0x00, "u"), "count": (0x1C, "i"), "spread_deg": (0x20, "i"), "gravity": (0x24, "f"),
    "life_min": (0x28, "f"), "life_range": (0x2C, "f"), "speed_min": (0x30, "f"),
    "speed_range": (0x34, "f"), "point_size": (0x38, "f"), "duration": (0x3C, "f"),
    "unused_48": (0x40, "f"), "wobble": (0x50, "i"), "wobble_freq_min": (0x54, "i"),
    "wobble_freq_range": (0x58, "i"), "wobble_amp_min": (0x5C, "f"), "wobble_amp_range": (0x60, "f"),
    "fade_min": (0x64, "f"), "fade_range": (0x68, "f"), "spread_x": (0x6C, "f"),
    "spread_z": (0x70, "f"), "color_count": (0x74, "i"),
}


def decode_ptc(d):
    legacy = False
    n = i32(d, 0x74) if len(d) >= 0x78 else -1
    if not (0 <= n <= 5 and len(d) == 124 + 3 * n + 256):
        legacy = True
        n = i32(d, 0x5C)
        assert len(d) == 100 + 3 * n + 256, "PTC size fits no layout"
    shift = 0x18 if legacy else 0
    get = {"u": lambda o: u32(d, o), "i": lambda o: i32(d, o), "f": lambda o: f32(d, o)}
    out = {}
    for k, (o, t) in PTC_EXE.items():
        if k == "type":
            out[k] = u32(d, 0)
            continue
        out[k] = get[t](o - shift)
    base = 0x44 - shift
    out["base_velocity"] = list(struct.unpack_from("<3f", d, base))
    out["bounds_min"] = [0.0] * 3 if legacy else list(struct.unpack_from("<3f", d, 0x04))
    out["bounds_max"] = [0.0] * 3 if legacy else list(struct.unpack_from("<3f", d, 0x10))
    c0 = 0x78 - shift
    out["colors"] = [list(d[c0 + 3 * i:c0 + 3 * i + 3]) for i in range(n)]
    out["loop"] = i32(d, c0 + 3 * n)
    out["texture"] = cstr(d[c0 + 3 * n + 4:c0 + 3 * n + 4 + 256])
    out["layout"] = "legacy" if legacy else "exe"
    return out


def compare_ptc(doc, ref):
    got = {
        "type": doc["type"], "count": doc["count"], "spread_deg": doc["spread_deg"],
        "gravity": doc["gravity"], "life_min": doc["life"][0], "life_range": doc["life"][1],
        "speed_min": doc["speed"][0], "speed_range": doc["speed"][1],
        "point_size": doc["point_size"], "duration": doc["duration"], "unused_48": doc["unused_48"],
        "wobble": doc["wobble"], "wobble_freq_min": doc["wobble_freq"][0],
        "wobble_freq_range": doc["wobble_freq"][1], "wobble_amp_min": doc["wobble_amp"][0],
        "wobble_amp_range": doc["wobble_amp"][1], "fade_min": doc["fade"][0],
        "fade_range": doc["fade"][1], "spread_x": doc["spread_xz"][0],
        "spread_z": doc["spread_xz"][1], "color_count": doc["color_count"],
        "base_velocity": doc["base_velocity"], "bounds_min": doc["bounds_min"],
        "bounds_max": doc["bounds_max"], "colors": doc["colors"], "loop": doc["loop"],
        "texture": doc["texture"], "layout": doc["layout"],
    }
    return [k for k in ref if ref[k] != got[k]]


def decode_i2e(d):
    assert u32(d, 0) == 0x22230001
    hdr = struct.unpack_from("<7i", d, 0x104)
    frames = []
    for i in range(hdr[4]):
        o = 0x120 + 100 * i
        frames.append({
            "corners": [list(struct.unpack_from("<3f", d, o + 12 * c)) for c in range(4)],
            "duration_ms": i32(d, o + 0x30), "unused_34": f32(d, o + 0x34),
            "unused_38": f32(d, o + 0x38), "u": list(struct.unpack_from("<4f", d, o + 0x3C)),
            "v": list(struct.unpack_from("<4f", d, o + 0x4C)), "unused_5c": i32(d, o + 0x5C),
            "alpha": i32(d, o + 0x60)})
    t = 0x120 + 100 * hdr[4]
    assert t + 8 == len(d), "I2E size"
    return {"texture": cstr(d[4:260]), "frame_size": [hdr[0], hdr[1]],
            "texture_size": [hdr[2], hdr[3]], "frame_count": hdr[4], "grid": [hdr[5], hdr[6]],
            "screen_space": i32(d, t), "loop": i32(d, t + 4), "frames": frames}


def decode_ref(d):
    assert len(d) == 1348 and u32(d, 0) == 2 and u32(d, 0x21C) == 3
    pts = [{"submesh": u32(d, 4 + 0x10C * i), "vertex": u32(d, 8 + 0x10C * i),
            "node": cstr(d[12 + 0x10C * i:4 + 0x10C * (i + 1)])} for i in range(2)]
    clips = [{"frame_start": u32(d, 0x220 + 0x10C * i), "frame_end": u32(d, 0x224 + 0x10C * i),
              "clip": cstr(d[0x228 + 0x10C * i:0x220 + 0x10C * (i + 1)])} for i in range(3)]
    return {"points": pts, "clips": clips}


def decode_aqu(d):
    o = 0

    def take(fmt):
        nonlocal o
        v = struct.unpack_from(fmt, d, o)
        o += struct.calcsize(fmt)
        return v

    def name():
        nonlocal o
        s = cstr(d[o:o + 256])
        o += 256
        return s

    n, = take("<I")
    views = [[list(take("<3f")) for _ in range(3)] for _ in range(n)]
    sx, sy, sz, f80, water, walls, mode = take("<5f2i")
    take("<6f")
    wt, _ = name(), take("<I")
    rt, _ = name(), take("<I")
    wall_tex = [name() for _ in range(walls + 1)]
    no, = take("<I")
    objects = []
    for _ in range(no):
        m = name()
        tr = list(take("<16f"))
        tag, flags = take("<2I")
        objects.append({"model": m, "transform": tr, "matrix_tag": tag, "flags": flags})
    pc, _, _ = take("<3I")
    pairs = [list(take("<2I")) for _ in range(pc)]
    npt, = take("<I")
    parts = [{"ptc": name(), "position": list(take("<3f"))} for _ in range(npt)]
    ns, = take("<I")
    sprites = []
    for _ in range(ns):
        p = list(take("<3f"))
        sb, = take("<I")
        sprites.append({"position": p, "size_bits": sb,
                        "size_as_float": struct.unpack("<f", struct.pack("<I", sb))[0],
                        "texture": name()})
    assert o == len(d), f"AQU leftover {len(d) - o}"
    return {"views": views, "room_size": [sx, sy, sz], "form_80": f80, "water_height": water,
            "wall_count": walls, "wall_mode": mode, "water_texture": wt, "reflect_texture": rt,
            "wall_textures": wall_tex, "objects": objects, "pairs": pairs, "particles": parts,
            "sprites": sprites}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--fc-dump", required=True)
    ap.add_argument("--game-dir", default=os.environ.get("FC_GAME_DIR", DEFAULT_GAME))
    a = ap.parse_args()
    if not os.path.isdir(a.game_dir):
        print(f"game folder missing: {a.game_dir}")
        return 2
    bad = 0
    total = 0
    with tempfile.TemporaryDirectory() as tmp:
        for kind in ("ptc", "i2e", "aqu", "ref"):
            lines = [json.loads(l) for l in run(a.fc_dump, a.game_dir, kind, "scan").splitlines()]
            files = [l["file"] for l in lines if "file" in l]
            for f in files:
                total += 1
                doc = json.loads(run(a.fc_dump, a.game_dir, kind, f))
                if kind == "ref":
                    data = open(os.path.join(a.game_dir, f), "rb").read()
                else:
                    arch, name = f.split(".IGD/")
                    out = os.path.join(tmp, name)
                    run(a.fc_dump, a.game_dir, "igd", "extract", arch, name, out)
                    data = open(out, "rb").read()
                if doc["bytes_consumed"] != len(data):
                    print(f"FAIL {f}: consumed {doc['bytes_consumed']} of {len(data)}")
                    bad += 1
                    continue
                if kind == "ptc":
                    diff = compare_ptc(doc, decode_ptc(data))
                else:
                    ref = {"i2e": decode_i2e, "ref": decode_ref, "aqu": decode_aqu}[kind](data)
                    diff = [k for k in ref if ref[k] != doc[k]]
                if diff:
                    print(f"FAIL {f}: fields differ: {diff}")
                    bad += 1
            print(f"{kind}: {len(files)} files compared")
    print(f"effects parity: {total - bad}/{total} files equal")
    return 0 if bad == 0 and total == 26 + 61 + 12 + 52 else 1


if __name__ == "__main__":
    sys.exit(main())
