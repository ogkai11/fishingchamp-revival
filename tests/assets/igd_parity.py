#!/usr/bin/env python3
"""IGD parity: our C++ reader (fc_dump igd list) vs the reference parser SH/tools/igd.py.

    python -I tests/assets/igd_parity.py [--fc-dump PATH] [--game-dir DIR] [--igd-py PATH]

For each of the 6 archives (Aquarium Effect Interface ItemIcon NGR Misc) it runs
`python -I -X utf8 igd.py list <archive>` and `fc_dump igd list <archive>`, then compares the
header (count, name, total size, timestamp, version) and every entry in directory order
(name, offset, size, timestamp, reserved words). Any difference is printed; exit code 1.

Defaults: fc_dump from $FC_DUMP or build/win64/bin/Release/fc_dump.exe; game folder from
--game-dir, $FC_GAME_DIR or the default install path; igd.py from $FC_SH_DIR/tools/igd.py
(SH defaults to %LOCALAPPDATA%/Temp/fishingchamp_rewrite). A missing reference parser is a skip
(exit 77); any other missing input is a failure.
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

ARCHIVES = ("Aquarium", "Effect", "Interface", "ItemIcon", "NGR", "Misc")
ROOT = Path(__file__).resolve().parents[2]
DEFAULT_GAME = Path(r"C:\Program Files (x86)\Gamescampus\FishingChamp")
# igd.py prints: '%-28s off=%9d size=%9d ts=%08x extra=%s'
LINE = re.compile(r"^(?P<name>.*?)\s+off=\s*(?P<off>\d+) size=\s*(?P<size>\d+) "
                  r"ts=(?P<ts>[0-9a-f]{8}) extra=(?P<extra>\(.*\))$")


def default_sh() -> Path:
    env = os.environ.get("FC_SH_DIR")
    if env:
        return Path(env)
    local = os.environ.get("LOCALAPPDATA", "")
    return Path(local) / "Temp" / "fishingchamp_rewrite"


def run(cmd: list[str]) -> str:
    proc = subprocess.run(cmd, capture_output=True)
    if proc.returncode != 0:
        raise RuntimeError(f"{' '.join(cmd)} exited {proc.returncode}: "
                           f"{proc.stderr.decode('utf-8', 'replace').strip()}")
    return proc.stdout.decode("utf-8")


def reference(igd_py: Path, archive: Path) -> tuple[dict, list[dict]]:
    out = run([sys.executable, "-I", "-X", "utf8", str(igd_py), "list", str(archive)])
    lines = out.splitlines()
    header = ast.literal_eval(lines[0])
    entries = []
    for i, line in enumerate(lines[1:]):
        m = LINE.match(line)
        if not m:
            raise RuntimeError(f"cannot parse igd.py line {i + 1}: {line!r}")
        entries.append(dict(name=m["name"], offset=int(m["off"]), size=int(m["size"]),
                            timestamp=int(m["ts"], 16),
                            reserved=list(ast.literal_eval(m["extra"]))))
    return header, entries


def ours(fc_dump: Path, archive: Path) -> tuple[dict, list[dict]]:
    doc = json.loads(run([str(fc_dump), "igd", "list", str(archive)]))
    return doc["header"], doc["entries"]


def compare(name: str, ref_h: dict, ref_e: list[dict], our_h: dict, our_e: list[dict]) -> list[str]:
    diffs = []
    pairs = (("count", "count"), ("name", "name"), ("total", "total_size"), ("ts", "timestamp"),
             ("ver", "version"))
    for rk, ok in pairs:
        if ref_h[rk] != our_h[ok]:
            diffs.append(f"{name}: header {ok}: igd.py={ref_h[rk]!r} fc_dump={our_h[ok]!r}")
    if len(ref_e) != len(our_e):
        diffs.append(f"{name}: entry count igd.py={len(ref_e)} fc_dump={len(our_e)}")
    for i, (r, o) in enumerate(zip(ref_e, our_e)):
        if o.get("index") != i:
            diffs.append(f"{name}[{i}]: fc_dump index {o.get('index')}")
        for k in ("name", "offset", "size", "timestamp", "reserved"):
            if r[k] != o[k]:
                diffs.append(f"{name}[{i}] {r['name']}: {k}: igd.py={r[k]!r} fc_dump={o[k]!r}")
    return diffs


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--fc-dump", type=Path,
                    default=Path(os.environ.get("FC_DUMP", ROOT / "build/win64/bin/Release/fc_dump.exe")))
    ap.add_argument("--game-dir", type=Path,
                    default=Path(os.environ.get("FC_GAME_DIR") or DEFAULT_GAME))
    ap.add_argument("--igd-py", type=Path, default=default_sh() / "tools" / "igd.py")
    args = ap.parse_args()

    if not args.igd_py.exists():
        print(f"igd_parity: SKIPPED: reference parser igd.py not found: {args.igd_py} (private reference data, not in the repo; set FC_SH_DIR)")
        return 77
    for what, p in (("fc_dump", args.fc_dump), ("game folder", args.game_dir / "Models")):
        if not p.exists():
            print(f"igd_parity: {what} not found: {p}", file=sys.stderr)
            return 2

    all_diffs: list[str] = []
    for name in ARCHIVES:
        archive = args.game_dir / "Models" / f"{name}.IGD"
        try:
            ref_h, ref_e = reference(args.igd_py, archive)
            our_h, our_e = ours(args.fc_dump, archive)
        except Exception as e:  # noqa: BLE001 - report and fail
            all_diffs.append(f"{name}: {e}")
            continue
        diffs = compare(name, ref_h, ref_e, our_h, our_e)
        all_diffs += diffs
        print(f"{name:<10} entries {len(our_e):>5}  total {our_h['total_size']:>9}  "
              f"{'OK' if not diffs else f'{len(diffs)} DIFFERENCES'}")

    for d in all_diffs[:200]:
        print("  " + d)
    if all_diffs:
        print(f"igd_parity: FAILED ({len(all_diffs)} differences)")
        return 1
    print("igd_parity: no differences in names, sizes, offsets, timestamps and headers (6 archives)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
