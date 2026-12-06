#!/usr/bin/env python3
"""I3D parity: our C++ loader (fc_dump i3d) vs the reference parsers SH/tools/i3d.py + i3d_bulk.py.

    python -I tests/assets/i3d_parity.py [--fc-dump PATH] [--game-dir DIR] [--sh-dir DIR]
                                         [--deep-every N]

1. Runs `i3d_bulk.py <game>/Models` and checks its totals (ok 1276, anims 757, verts 385066,
   tris 521279) against the totals line of `fc_dump i3d scan <game>/Models`.
2. Per file (all 1276): node count, mesh nodes, groups, vertices, triangles, embedded textures,
   clips and position/rotation/scale key totals from i3d.py vs fc_dump's scan line.
3. Deep check on every N-th file plus named ones: `fc_dump i3d <file> --verts --keys` vs i3d.py
   for every position, normal, UV, index, skin record, node record and per-track key count,
   compared exactly as float32 values.
Any difference is printed; exit code 1. A missing reference parser is a skip (exit 77); any other
missing input is a failure.
Exit codes: 0 no differences, 1 differences or a failed run, 2 usage/missing input, 77 skipped.
"""
from __future__ import annotations

import argparse
import ast
import json
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_GAME = Path(r"C:\Program Files (x86)\Gamescampus\FishingChamp")
EXPECTED_BULK = {"ok": 1276, "anims": 757, "verts": 385066, "tris": 521279}
NAMED = ("Fishes/F000100_H.i3d", "Character/C01/C01_0001.i3d", "Item/FishingRod/C04_FB000.i3d",
         "Map/MapObj/Artifact/E_airb.i3d", "Fishes/F003600_H.i3d")


def default_sh() -> Path:
    env = os.environ.get("FC_SH_DIR")
    if env:
        return Path(env)
    return Path(os.environ.get("LOCALAPPDATA", "")) / "Temp" / "fishingchamp_rewrite"


def run(cmd: list[str], ok_codes=(0,)) -> str:
    proc = subprocess.run(cmd, capture_output=True)
    if proc.returncode not in ok_codes:
        raise RuntimeError(f"{' '.join(cmd)} exited {proc.returncode}: "
                           f"{proc.stderr.decode('utf-8', 'replace').strip()[:500]}")
    return proc.stdout.decode("utf-8")


def ref_summary(m) -> dict:
    groups = verts = tris = 0
    for n in m.nodes:
        for g in n["groups"]:
            groups += 1
            verts += g.get("n_verts", 0)
            tris += g.get("n_faces", 0)
    return dict(nodes=len(m.node_table or []), meshes=len(m.nodes), groups=groups, vertices=verts,
                triangles=tris, textures=len(m.textures), clips=len(m.anims),
                pos_keys=sum(a.get("pos_keys", 0) for a in m.anims),
                rot_keys=sum(a.get("rot_keys", 0) for a in m.anims),
                scale_keys=sum(a.get("scale_keys", 0) for a in m.anims))


def deep_compare(rel: str, ref, got: dict, diffs: list[str]) -> None:
    def d(msg):
        diffs.append(f"{rel}: {msg}")

    if len(ref.node_table or []) != len(got["nodes"]):
        return d("node count")
    for i, (a, b) in enumerate(zip(ref.node_table, got["nodes"])):
        if (a["id"], a["parent"]) != (b["id"], b["parent"]) or list(a["pos"]) != b["pos"] \
                or list(a["quat"]) != b["quat"]:
            d(f"node {i} differs")
    if len(ref.nodes) != len(got["meshes"]):
        return d("mesh node count")
    for a, b in zip(ref.nodes, got["meshes"]):
        if a["kind"] != b["kind"] or a["id"] != b["node_id"] or a["name"] != b["name"]:
            d(f"mesh node {a['name']} header differs")
        if len(a["groups"]) != len(b["groups"]):
            d(f"mesh node {a['name']} group count")
            continue
        for ga, gb in zip(a["groups"], b["groups"]):
            tag = f"{a['name']}/group {ga['id']}"
            if ga["id"] != gb["id"]:
                d(f"{tag} id")
            mat = gb.get("material", {})
            if (ga["mat_name"], ga["mat_flag"], ga["tex0"], ga["tex1"]) != \
                    (mat.get("name"), mat.get("flags"), mat.get("texture0"), mat.get("texture1")):
                d(f"{tag} material")
            su, sv = ga["uv_scale"]
            uv_ref = [ga["uv"][i] * (su if i % 2 == 0 else sv) for i in range(len(ga["uv"]))]
            for key, rv in (("positions", list(ga["pos"])), ("normals", list(ga["nrm"])),
                            ("uvs", uv_ref), ("indices", list(ga["faces"]))):
                if rv != gb[key]:
                    d(f"{tag} {key} differ")
            if "skin" in ga:
                sk = [dict(bone=list(s[:4]), weight=list(s[4:])) for s in ga["skin"]]
                if sk != gb.get("skin_weights"):
                    d(f"{tag} skin differs")
            elif gb.get("skin_weights"):
                d(f"{tag} unexpected skin")
    if len(ref.anims) != len(got["clips"]):
        return d("clip count")
    for i, (a, b) in enumerate(zip(ref.anims, got["clips"])):
        if (a["near"], a["far"], a["bones"]) != (b["start_frame"], b["end_frame"], b["tracks"]):
            d(f"clip {i} header")
        if (a["pos_keys"], a["rot_keys"], a["scale_keys"]) != \
                (b["pos_keys"], b["rot_keys"], b["scale_keys"]):
            d(f"clip {i} key totals")
        pos_counts = [len(t["pos"]) for t in b["track_keys"] if t["has_pos"]]
        rot_counts = [len(t["rot"]) for t in b["track_keys"] if t["has_rot"]]
        if list(a["per_bone_pos"]) != pos_counts or list(a["per_bone_rot"]) != rot_counts:
            d(f"clip {i} per-track key counts")
        if not b["path"].lower().endswith(b["name"].lower() + ".isa") or a["name"] != b["path"]:
            d(f"clip {i} name/path")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--fc-dump", default=os.environ.get("FC_DUMP",
                    str(ROOT / "build/win64/bin/Release/fc_dump.exe")))
    ap.add_argument("--game-dir", default=os.environ.get("FC_GAME_DIR", str(DEFAULT_GAME)))
    ap.add_argument("--sh-dir", default=str(default_sh()))
    ap.add_argument("--deep-every", type=int, default=20)
    args = ap.parse_args()

    models = Path(args.game_dir) / "Models"
    tools = Path(args.sh_dir) / "tools"
    for p in (tools / "i3d.py", tools / "i3d_bulk.py"):
        if not p.exists():
            print(f"i3d_parity: SKIPPED: reference parser not found: {p} (private reference data, not in the repo; set FC_SH_DIR)")
            return 77
    for p in (Path(args.fc_dump), models):
        if not p.exists():
            print(f"i3d_parity: missing input {p}", file=sys.stderr)
            return 2
    sys.path.insert(0, str(tools))
    import i3d  # noqa: E402  (the reference parser, SH/tools/i3d.py)

    diffs: list[str] = []
    # 1. bulk totals
    bulk = run([sys.executable, "-I", "-X", "utf8", str(tools / "i3d_bulk.py"), str(models)])
    m = re.match(r"^(\{.*\}) verts (\d+) tris (\d+)", bulk.strip())
    if not m:
        print(f"i3d_parity: cannot parse i3d_bulk output: {bulk[:200]!r}", file=sys.stderr)
        return 1
    stats = ast.literal_eval(m[1])
    bulk_tot = dict(ok=stats.get("ok", 0), anims=stats.get("anims", 0), verts=int(m[2]),
                    tris=int(m[3]), fail=stats.get("fail", 0))
    print(f"i3d_bulk.py: {bulk.strip().splitlines()[0]}")
    for k, v in EXPECTED_BULK.items():
        if bulk_tot[k] != v:
            diffs.append(f"i3d_bulk {k} = {bulk_tot[k]}, expected {v}")

    scan = run([args.fc_dump, "i3d", "scan", str(models)]).splitlines()
    lines = [json.loads(s) for s in scan]
    totals = lines[-1]["totals"]
    print(f"fc_dump i3d scan: {json.dumps(totals)}")
    for ours, theirs in (("ok", "ok"), ("clips", "anims"), ("vertices", "verts"),
                         ("triangles", "tris")):
        if totals[ours] != bulk_tot[theirs]:
            diffs.append(f"totals {ours}: fc_dump {totals[ours]} vs i3d_bulk {bulk_tot[theirs]}")
    if totals["failed"] or totals["bad_geometry"] or totals["textures_failed"]:
        diffs.append(f"fc_dump scan reports failures: {totals}")

    # 2. per file
    per_file = {d["file"]: d for d in lines[:-1]}
    ref_files = sorted(p.relative_to(models).as_posix() for p in models.rglob("*")
                       if p.suffix.lower() == ".i3d")
    if sorted(per_file) != ref_files:
        diffs.append("file lists differ")
    deep: list[str] = []
    for i, rel in enumerate(ref_files):
        ref = i3d.parse((models / rel).read_bytes())
        got = per_file.get(rel)
        if got is None or not got.get("ok"):
            diffs.append(f"{rel}: fc_dump failed ({got})")
            continue
        want = ref_summary(ref)
        for k, v in want.items():
            if got[k] != v:
                diffs.append(f"{rel}: {k} fc_dump {got[k]} vs i3d.py {v}")
        if i % args.deep_every == 0 or rel in NAMED:
            deep.append(rel)
            full = json.loads(run([args.fc_dump, "i3d", str(models / rel), "--verts", "--keys"]))
            deep_compare(rel, ref, full, diffs)

    print(f"compared {len(ref_files)} files (counts), {len(deep)} files in depth")
    for d in diffs[:50]:
        print("DIFF", d)
    if diffs:
        print(f"i3d_parity: {len(diffs)} differences")
        return 1
    print("i3d_parity: no differences")
    return 0


if __name__ == "__main__":
    sys.exit(main())
