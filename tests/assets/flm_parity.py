#!/usr/bin/env python3
"""FLM parity: our C++ loader (fc_dump flm) vs the reference decoder SH/tools/flm_full.py.

    python -I tests/assets/flm_parity.py [--fc-dump PATH] [--game-dir DIR] [--flm-py PATH]

For each of the 11 maps it runs `python -I -X utf8 flm_full.py <map> --json <tmp>` and
`fc_dump flm <map>`, then compares:
  - bytes consumed / trailing, terrain scalars (scale, map id, grid, tileset, quadtree node count
    and root), water (texture, vertex count, bbox), tile-layer groups, start range;
  - counts of objects, chairs, NPC-list entries, height meshes, lights, fish groups, fish paths;
  - EVERY object: model name, sub-folder, flags, matrix (16 floats), chair number, NPC kind;
  - EVERY chair: seat number, position (vs the reference matrix translation) and facing (the
    reference matrix's +Z row, normalised) within 1e-5; look/avatar yaw within 1e-3 degrees
    (the reference rounds yaw to 3 decimals);
  - height meshes (object index, quad count, outline/quads/planes), lights (enabled, positions,
    matrix, 25 cells), fish path points.
The reference JSON rounds matrices to 5 decimals (error <= 5e-6) and positions to 4 decimals,
so float comparisons use 1e-5 against the 5-decimal fields and 1e-4 against the 4-decimal ones.
Exit codes: 0 no differences, 1 differences, 2 usage/missing input, 77 skipped (the reference
parser flm_full.py is missing).
"""
from __future__ import annotations

import argparse
import json
import math
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_GAME = Path(r"C:\Program Files (x86)\Gamescampus\FishingChamp")
MAPS = ["PiramiZone.flm", "Paradise.flm", "PsALand.flm", "BDriver.flm", "pangaia.flm",
        "Aquafarm.flm", "Forest.flm", "Paradise2.flm", "BDriver2.flm", "Pangaia2.flm",
        "Tournament.flm"]


def default_sh() -> Path:
    env = os.environ.get("FC_SH_DIR")
    if env:
        return Path(env)
    return Path(os.environ.get("LOCALAPPDATA", "")) / "Temp" / "fishingchamp_rewrite"


def run(cmd: list[str]) -> str:
    p = subprocess.run(cmd, capture_output=True)
    if p.returncode != 0:
        raise RuntimeError(f"{' '.join(cmd)} exited {p.returncode}: "
                           f"{p.stderr.decode('utf-8', 'replace').strip()[:400]}")
    return p.stdout.decode("utf-8")


class Cmp:
    def __init__(self, name: str):
        self.name = name
        self.diffs: list[str] = []
        self.checked = 0

    def eq(self, what, ref, ours):
        self.checked += 1
        if ref != ours:
            self.diffs.append(f"{self.name}: {what}: ref={ref!r} ours={ours!r}")

    def near(self, what, ref, ours, tol):
        self.checked += 1
        if ref is None or ours is None or abs(float(ref) - float(ours)) > tol:
            self.diffs.append(f"{self.name}: {what}: ref={ref!r} ours={ours!r} (tol {tol})")

    def vec(self, what, ref, ours, tol):
        self.eq(f"{what} length", len(ref), len(ours))
        for i, (a, b) in enumerate(zip(ref, ours)):
            self.near(f"{what}[{i}]", a, b, tol)


def compare(name: str, ref: dict, ours: dict) -> Cmp:
    c = Cmp(name)
    c.eq("ok", True, ours["ok"])
    c.eq("bytes_consumed", ref["bytes_consumed"], ours["bytes_consumed"])
    c.eq("trailing", ref["trailing_bytes"], ours["trailing_bytes"])
    c.eq("unknown chunks", [], ours["warnings"])
    rt, ot = ref["terrain"], ours["terrain"]
    c.near("scale", rt["scale"], ot["scale"], 0)
    c.eq("dd31 id", rt.get("dd31_id"), ot["editor_map_id"])
    c.eq("grid_x", rt["grid_x"], ot["grid_x"])
    c.eq("grid_z", rt["grid_z"], ot["grid_z"])
    c.eq("tileset", rt["tileset"], ot["tileset"])
    c.eq("tiles", rt["tiles"], ot["tiles"])
    c.eq("quadtree nodes", rt["quadtree_nodes"], ot["quadtree"]["nodes"])
    c.eq("quadtree root obj_count", rt["quadtree_root"]["obj_count"],
         ot["quadtree"]["root"]["object_count"])
    c.near("quadtree root y_min", rt["quadtree_root"]["f1"], ot["quadtree"]["root"]["y_min"], 1e-4)
    c.near("quadtree root y_max", rt["quadtree_root"]["f2"], ot["quadtree"]["root"]["y_max"], 1e-4)
    c.near("quadtree root radius", rt["quadtree_root"]["f3"], ot["quadtree"]["root"]["radius"], 1e-4)
    c.vec("quadtree root centre", rt["quadtree_root"]["vec"], ot["quadtree"]["root"]["centre"], 1e-4)
    c.eq("quadtree total refs", rt["quadtree_total_obj_refs"], ot["quadtree"]["total_object_refs"])
    c.eq("tile layer groups",
         [(g["entries"], g["non_default_entries"]) for g in rt["tile_layer_groups"]],
         [(g["entries"], g["non_default_entries"]) for g in ot["tile_layer_groups"]])
    c.eq("water bodies", len(ref["water"]), len(ours["water"]))
    for i, (rw, ow) in enumerate(zip(ref["water"], ours["water"])):
        c.eq(f"water[{i}] texture", rw.get("texture"), ow["texture"])
        c.eq(f"water[{i}] vertex_count", rw.get("vertex_count"), ow["vertex_count"])
        c.eq(f"water[{i}] dd80", rw.get("dd80_u32"), ow["anim"])
        c.vec(f"water[{i}] dd79", rw.get("dd79_4f", []), ow["params"], 1e-4)
        c.vec(f"water[{i}] bbox_min", rw.get("bbox_min", []), ow.get("bbox_min", []), 1e-4)
        c.vec(f"water[{i}] bbox_max", rw.get("bbox_max", []), ow.get("bbox_max", []), 1e-4)
    c.vec("start_min", ref["start_min"], ours["start_min"], 1e-4)
    c.vec("start_max", ref["start_max"], ours["start_max"], 1e-4)
    c.eq("fish groups", len(ref["fish_groups"]), len(ours["fish_groups"]))
    c.eq("npc list", len(ref["npcs"]), len(ours["npc_list"]))

    # objects
    c.eq("objects", len(ref["objects"]), len(ours["objects"]))
    ref_chairs = []
    for ro, oo in zip(ref["objects"], ours["objects"]):
        w = f"object[{ro['index']}]"
        c.eq(f"{w} index", ro["index"], oo["index"])
        c.eq(f"{w} model", ro["model"], oo["model"])
        c.eq(f"{w} subdir", ro["subdir"], oo["subdir"])
        c.eq(f"{w} path", ro["path"], oo["path"])
        c.eq(f"{w} flags", int(ro["flags"], 16), oo["flags"])
        c.eq(f"{w} u100", ro["u100"], oo["u100"])
        c.eq(f"{w} matrix_flag", ro["matrix_flag"], oo["matrix_flag"])
        c.vec(f"{w} matrix", ro["matrix"], oo["matrix"], 1e-5)
        c.eq(f"{w} bytes", (ro["b14c_to_574830"], ro["b14d_to_574820_and_572910"], ro["b14e_to_5743A0"],
                            ro["pad"]), (oo["b14c"], oo["b14d"], oo["b14e"], oo["pad"]))
        c.eq(f"{w} bait name", ro["is_bait_spot"], oo["bait_name"])
        c.eq(f"{w} chair number", ro.get("chair_number", -1), oo["chair_number"])
        c.eq(f"{w} npc kind", ro.get("npc_kind", 0), oo["npc_kind"])
        role = {"cook_tile", "bait_spot", "anim_npc", "cooker"} & set(ro["kinds"])
        c.eq(f"{w} role", next(iter(role), ""), oo["role"])
        c.eq(f"{w} is npc", "npc" in ro["kinds"], oo["is_npc"])
        if "chair_number" in ro:
            ref_chairs.append(ro)

    # chairs: seat, position and facing within 1e-5
    c.eq("chairs", len(ref_chairs), len(ours["chairs"]))
    for ro, ch in zip(ref_chairs, ours["chairs"]):
        w = f"chair[{ro['chair_number']}]"
        c.eq(f"{w} seat", ro["chair_number"], ch["seat"])
        c.eq(f"{w} object", ro["index"], ch["object_index"])
        m = ro["matrix"]
        c.vec(f"{w} position", m[12:15], ch["position"], 1e-5)
        n = math.sqrt(m[8] ** 2 + m[9] ** 2 + m[10] ** 2)
        c.vec(f"{w} facing", [m[8] / n, m[9] / n, m[10] / n], ch["look"], 1e-5)
        c.near(f"{w} look yaw", ro["look_yaw_deg"], ch["look_yaw_deg"], 1e-3)
        d = (ro["avatar_yaw_deg"] - ch["avatar_yaw_deg"] + 180.0) % 360.0 - 180.0
        c.near(f"{w} avatar yaw", 0.0, d, 1e-3)

    # height meshes
    c.eq("height meshes", len(ref["height_meshes"]), len(ours["height_meshes"]))
    for i, (rh, oh) in enumerate(zip(ref["height_meshes"], ours["height_meshes"])):
        w = f"height_mesh[{i}]"
        c.eq(f"{w} object", rh["object_index"], oh["object_index"])
        c.eq(f"{w} quads", rh["quad_count"], oh["quad_count"])
        c.eq(f"{w} unused zero", rh["unused_quads_zero"], oh["unused_quads_zero"])
        c.vec(f"{w} outline", sum(rh["outline"], []), sum(oh["outline"], []), 1e-4)
        c.vec(f"{w} quad points", [x for q in rh["quads"] for p in q for x in p],
              [x for q in oh["quads"] for p in q for x in p], 1e-4)
        c.vec(f"{w} planes", sum(rh["planes"], []), sum(oh["planes"], []), 1e-4)

    # lights
    c.eq("lights", len(ref["lights"]), len(ours["lights"]))
    for i, (rl, ol) in enumerate(zip(ref["lights"], ours["lights"])):
        w = f"light[{i}]"
        c.eq(f"{w} enabled", rl["enabled_i32"], ol["enabled"])
        c.vec(f"{w} pos", rl["pos"], ol["position"], 1e-4)
        c.vec(f"{w} pos2", rl["pos2"], ol["position2"], 1e-4)
        c.vec(f"{w} matrix", rl["matrix"], ol["matrix"], 1e-5)
        c.eq(f"{w} cell tiles", [cell[0] for cell in rl["cells_25"]], [cell[0] for cell in ol["cells"]])
        c.vec(f"{w} cell uv", [x for cell in rl["cells_25"] for uv in cell[1:] for x in uv],
              [x for cell in ol["cells"] for x in cell[1:]], 1e-4)

    # fish paths
    c.eq("fish paths", [p["points_xz"] for p in ref["fish_paths"]],
         [p["points_xz"] for p in ours["fish_paths"]])
    return c


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--fc-dump", type=Path,
                    default=Path(os.environ.get("FC_DUMP", ROOT / "build/win64/bin/Release/fc_dump.exe")))
    ap.add_argument("--game-dir", type=Path, default=Path(os.environ.get("FC_GAME_DIR") or DEFAULT_GAME))
    ap.add_argument("--flm-py", type=Path, default=default_sh() / "tools" / "flm_full.py")
    args = ap.parse_args()
    map_dir = args.game_dir / "Models" / "Map"
    if not args.flm_py.exists():
        print(f"flm_parity: SKIPPED: reference parser flm_full.py not found: {args.flm_py} (private reference data, not in the repo; set FC_SH_DIR)")
        return 77
    for what, p in (("fc_dump", args.fc_dump), ("map folder", map_dir)):
        if not p.exists():
            print(f"flm_parity: {what} not found: {p}", file=sys.stderr)
            return 2

    all_diffs: list[str] = []
    total_checks = 0
    with tempfile.TemporaryDirectory(prefix="fc_flm_parity_") as tmp:
        for name in MAPS:
            path = map_dir / name
            out = Path(tmp) / (name + ".json")
            try:
                run([sys.executable, "-I", "-X", "utf8", str(args.flm_py), str(path), "--json", str(out),
                     "--quiet"])
                ref = json.loads(out.read_text(encoding="utf-8"))
                ours = json.loads(run([str(args.fc_dump), "flm", str(path)]))
            except Exception as e:  # noqa: BLE001 - report and fail
                all_diffs.append(f"{name}: {e}")
                continue
            c = compare(name, ref, ours)
            all_diffs += c.diffs
            total_checks += c.checked
            print(f"{name:<15} objects {len(ours['objects']):>4}  chairs {len(ours['chairs']):>3}  "
                  f"height meshes {len(ours['height_meshes']):>3}  lights {len(ours['lights']):>2}  "
                  f"checks {c.checked:>6}  {'OK' if not c.diffs else f'{len(c.diffs)} DIFFERENCES'}")
    for d in all_diffs[:200]:
        print("  " + d)
    if all_diffs:
        print(f"flm_parity: FAILED ({len(all_diffs)} differences)")
        return 1
    print(f"flm_parity: 11 maps identical to flm_full.py ({total_checks} checks)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
