#!/usr/bin/env python3
"""FOB parity: our C++ loaders (fc_dump fob) vs the reference parser SH/tools/fob.py, plus the
decoded FISH table SH/reports/fish_table_decoded.csv.

    python -I tests/assets/fob_parity.py [--fc-dump PATH] [--game-dir DIR] [--sh DIR]

For every FOB in NGR.IGD (CHARACTER FISH ITEM EFFECT CORK, 5 shops, 4 cash shops) the file is
extracted with `fc_dump igd extract` into a temporary folder (outside the repo, deleted after),
parsed with fob.py, and compared field by field with `fc_dump fob <table>`. FISH is also compared
row by row and column by column with the CSV (floats within 1e-4). Any difference is printed;
exit code 1. A missing reference (fob.py, the decoded FISH table) is a skip (exit 77); any other
missing input is a failure (exit 2).
"""
from __future__ import annotations

import argparse
import csv
import importlib.util
import json
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SHOPS = ("EORI", "SOMI", "KINYO", "SENA", "AQUA")
CASH = ("EORI", "SOMI", "KINYO", "SENA")


def default_sh() -> Path:
    env = os.environ.get("FC_SH_DIR")
    if env:
        return Path(env)
    return Path(os.environ.get("LOCALAPPDATA", "")) / "Temp" / "fishingchamp_rewrite"


class Parity:
    def __init__(self, fc_dump: Path, game: Path | None):
        self.fc_dump, self.game, self.diffs, self.checks = fc_dump, game, [], 0

    def run(self, *args: str) -> bytes:
        cmd = [str(self.fc_dump)] + (["--game-dir", str(self.game)] if self.game else []) + list(args)
        p = subprocess.run(cmd, capture_output=True)
        if p.returncode != 0:
            raise RuntimeError(f"{' '.join(cmd)} exited {p.returncode}: {p.stderr.decode('utf-8', 'replace')}")
        return p.stdout

    def fob(self, table: str) -> dict:
        return json.loads(self.run("fob", table).decode("utf-8"))

    def eq(self, where: str, got, want) -> None:
        self.checks += 1
        if got != want:
            self.diffs.append(f"{where}: fc_dump={got!r} fob.py={want!r}")


def s(b) -> str:
    """fob.py strings: bytes (chunked FOBs) or already decoded str (fixed records)."""
    return b.decode("cp949", "replace") if isinstance(b, bytes) else b


def f32(bits: int) -> float:
    return struct.unpack("<f", struct.pack("<I", bits))[0]


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--fc-dump", default=os.environ.get("FC_DUMP", str(ROOT / "build/win64/bin/Release/fc_dump.exe")))
    ap.add_argument("--game-dir", default=None)
    ap.add_argument("--sh", default=str(default_sh()))
    a = ap.parse_args()
    fc_dump, sh = Path(a.fc_dump), Path(a.sh)
    fob_py, fish_csv = sh / "tools" / "fob.py", sh / "reports" / "fish_table_decoded.csv"
    for p in (fob_py, fish_csv):
        if not p.is_file():
            print(f"fob_parity: SKIPPED: reference not found: {p} (private reference data, not in the repo; set FC_SH_DIR)")
            return 77
    for p in (fc_dump,):
        if not p.is_file():
            print(f"fob_parity: missing {p}", file=sys.stderr)
            return 2
    spec = importlib.util.spec_from_file_location("fob_ref", fob_py)
    ref = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(ref)
    P = Parity(fc_dump, Path(a.game_dir) if a.game_dir else None)

    with tempfile.TemporaryDirectory(prefix="fc_fob_parity_") as tmp:
        def raw(name: str) -> bytes:
            out = Path(tmp) / name
            P.run("igd", "extract", "NGR", name, str(out))
            return out.read_bytes()

        # CHARACTER
        chars, parts = ref.load_character(raw("CHARACTER.FOB"))
        got = P.fob("CHARACTER")
        P.eq("CHARACTER count", len(got["characters"]), len(chars))
        for i, (g, w) in enumerate(zip(got["characters"], chars)):
            for k, v in w.items():
                P.eq(f"CHARACTER[{i}].{k}", g[k], v if k == "id" else s(v))
        P.eq("CHARACTER parts", len(got["parts"]), len(parts))
        for i, (g, w) in enumerate(zip(got["parts"], parts)):
            P.eq(f"PART[{i}].id", g["id"], w["id"])
            P.eq(f"PART[{i}].name", g["name"], s(w["name"]))
            P.eq(f"PART[{i}].value", g["value"], w["value_f32"])
            P.eq(f"PART[{i}].image", g["image"], s(w["str2"]))

        # FISH vs fob.py
        fish = ref.load_fish(raw("FISH.FOB"))
        got = P.fob("FISH")
        rows = got["records"]
        P.eq("FISH count", len(rows), len(fish))
        rename = {"s511a": "model_code", "s511b": "image", "s511c": "mesh", "s511d": "texture"}
        for i, (g, w) in enumerate(zip(rows, fish)):
            for k, v in w.items():
                kind = ref.FISH_FIELDS[next(c for c, (_, n) in ref.FISH_FIELDS.items() if n == k)][0]
                if kind == "dw":
                    P.eq(f"FISH[{i}].{k}", g[k + "_bits"], v)
                elif kind == "str":
                    P.eq(f"FISH[{i}].{k}", g[rename.get(k, k)], s(v))
                else:
                    P.eq(f"FISH[{i}].{k}", g[k], v)
        # FISH vs the decoded CSV (ground truth of the plan)
        with open(fish_csv, newline="", encoding="utf-8") as fh:
            table = list(csv.DictReader(fh))
        P.eq("FISH csv rows", len(rows), len(table))
        for i, (g, w) in enumerate(zip(rows, table)):
            for col, val in w.items():
                P.checks += 1
                if col == "name":
                    ok = g["name"] == val
                elif col.startswith("fl"):
                    ok = abs(g[col] - float(val)) <= 1e-4
                elif col.startswith("u"):
                    ok = g["f" + col[1:]] == int(val)
                else:
                    ok = g[col] == int(val)
                if not ok:
                    P.diffs.append(f"FISH csv row {i} {col}: fc_dump={g.get(col, g.get('f' + col[1:]))!r} csv={val!r}")

        # ITEM
        items = ref.load_item(raw("ITEM.FOB"))
        got = P.fob("ITEM")["records"]
        P.eq("ITEM count", len(got), len(items))
        for i, (g, w) in enumerate(zip(got, items)):
            fl = bytes.fromhex(w["flags"])
            P.eq(f"ITEM[{i}].key", g["key"], list(fl[:3]))
            P.eq(f"ITEM[{i}].code", g["code"], struct.unpack("<I", bytes.fromhex(w["flags2"]))[0])
            P.eq(f"ITEM[{i}].name", g["name"], w["name"])
            P.eq(f"ITEM[{i}].kind", g["kind"], w["f48"] & 0xFF)
            dw = w["dw"]
            P.eq(f"ITEM[{i}].dw", [g["v4c"], g["v50"], g["v54"], g["v58"], g["v5c"] & 0xFFFFFFFF,
                                   g["w60"] | (g["w62"] << 16), g["v64"], g["b68"], g["v6c"]],
                 [dw[0], dw[1], dw[2], dw[3], dw[4], dw[5], dw[6], dw[7] & 0xFF, dw[8]])
            P.eq(f"ITEM[{i}].w60", [g["w60"], g["w62"]], list(w["w60"]))
            P.eq(f"ITEM[{i}].dw6c", [g["v6c"], g["v70"], g["v74"], g["v78"]], list(w["dw6c"]))
            for ours, theirs in (("model", "model"), ("s9c", "s9c"), ("texture", "sbc"), ("icon", "sdc"), ("desc", "desc")):
                P.eq(f"ITEM[{i}].{ours}", g[ours], w[theirs])

        # EFFECT
        eff = ref.load_effect(raw("EFFECT.FOB"))
        got = P.fob("EFFECT")["records"]
        P.eq("EFFECT count", len(got), len(eff))
        for i, (g, w) in enumerate(zip(got, eff)):
            P.eq(f"EFFECT[{i}]", [g["a"], g["group"], g["name"], g["file"], g["w"] + [g["disk_w4a"]]],
                 [w["a"], w["b"], w["name"], w["file"], list(w["w"])])

        # CORK
        recs, pairs, singles = ref.load_cork(raw("CORK.FOB"))
        got = P.fob("CORK")
        P.eq("CORK records", got["records"], [list(r) for r in recs])
        P.eq("CORK pairs", got["pairs"], [list(p) for p in pairs])
        P.eq("CORK singles", got["singles"], singles)

        # SHOPS
        for z in SHOPS:
            hdr, recs = ref.load_shop(raw(z + "SHOP.FOB"))
            got = P.fob(z + "SHOP")
            P.eq(f"{z}SHOP count", got["count"], len(recs))
            P.eq(f"{z}SHOP counts", [v for row in got["counts"] for v in row], list(hdr))
            for i, (g, w) in enumerate(zip(got["records"], recs)):
                P.eq(f"{z}SHOP[{i}]",
                     [g["category"], g["map_index"], g["slot"], bytes(g["key"]).hex(), g["name"], g["d4c"], g["item_key"], g["b54"]],
                     [w["cat"], w["level"], w["slot"], w["b"], w["s"], w["d4c"], w["d50"], w["d54"] & 0xFF])

        # CASH SHOPS (fob.py keeps raw records)
        for z in CASH:
            recs = ref.load_cashshop(raw(z + "CASHSHOP.FOB"))
            got = P.fob(z + "CASHSHOP")
            P.eq(f"{z}CASHSHOP count", got["count"], len(recs))
            for i, (g, r) in enumerate(zip(got["records"], recs)):
                u = struct.unpack_from("<3I", r, 0) + struct.unpack_from("<5I", r, 0x10)
                cs = lambda o: r[o:].split(b"\0")[0].decode("cp949", "replace")
                P.eq(f"{z}CASHSHOP[{i}]",
                     [g["tab"], g["row"], g["column"], g["key"], g["v10"], g["v14"], g["v18"], g["v1c"], g["v20"], g["b24"], g["text25"], g["disk_name28"]],
                     [u[0], u[1], u[2], list(r[0xC:0xF]), u[3], u[4], u[5], u[6], u[7], r[0x24], cs(0x25), cs(0x28)])

    for d in P.diffs[:50]:
        print(d)
    print(f"fob_parity: {P.checks} checks, {len(P.diffs)} differences")
    return 1 if P.diffs else 0


if __name__ == "__main__":
    sys.exit(main())
