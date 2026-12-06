#!/usr/bin/env python3
"""G3: compare the in-world screenshots of a scenario with the ORIGINAL client's captures (O1).

    python -I tests/scenarios/g3_oracle_check.py --shots <shot dir> --mask tests/masks/g3_world_only.json \
        --pair zone_enter.png=oracle_pangaea_enter.png:20 --pair seated.png=oracle_pangaea_seated.png:20 \
        [--oracle-dir <repo>/../oracle] [--log <profile>/Log.txt] [--work <dir>]

For every pair it prints the RMSE over the whole frame and over the world only (the mask removes
the HUD, the name tag, the guide popup and the G4a cast cursor: tests/masks/g3_world_only.json)
and fails when the world-only RMSE is above the pair's limit. With --work it also writes a
side-by-side picture (ours | original | |difference| x4) for review.

--log: the run's Log.txt must not contain an error line ("ERROR", "FAILED", "Fail!", "failed").

Exit codes: 0 ok, 1 over a limit / error lines, 2 usage, 77 the oracle captures are not there (skip).
"""
from __future__ import annotations

import argparse
import json
import os
import re
import sys
from pathlib import Path

try:
    import numpy as np
    from PIL import Image
except ImportError as exc:  # pragma: no cover
    print(f"g3_oracle_check: missing dependency ({exc})", file=sys.stderr)
    sys.exit(2)


def default_oracle_dir() -> Path:
    """$FC_ORACLE_DIR, else $FC_REF_DIR/oracle, else oracle/ in the first folder above the repo that has
    one (at most 3 levels up, so lane worktrees find it); without one, ../oracle (the check skips)."""
    if os.environ.get("FC_ORACLE_DIR"):
        return Path(os.environ["FC_ORACLE_DIR"])
    if os.environ.get("FC_REF_DIR"):
        return Path(os.environ["FC_REF_DIR"]) / "oracle"
    repo = Path(__file__).resolve().parents[2]
    for up in list(repo.parents)[:3]:
        if (up / "oracle").is_dir():
            return up / "oracle"
    return repo.parent / "oracle"


ERROR_LINE = re.compile(r"ERROR|FAILED|Fail!|failed")


def load_rgb(path: Path) -> np.ndarray:
    return np.asarray(Image.open(path).convert("RGB"), dtype=np.float64)


def mask_of(mask_file: Path | None, h: int, w: int) -> np.ndarray:
    keep = np.ones((h, w), dtype=bool)
    if mask_file is None:
        return keep
    data = json.loads(mask_file.read_text(encoding="utf-8"))
    rects = data["rects"] if isinstance(data, dict) else data
    for r in rects:
        x, y, rw, rh = (r["x"], r["y"], r["w"], r["h"]) if isinstance(r, dict) else r
        keep[max(0, y):max(0, y + rh), max(0, x):max(0, x + rw)] = False
    return keep


def rmse(a: np.ndarray, b: np.ndarray, keep: np.ndarray) -> float:
    d = (a - b)[keep]
    return float(np.sqrt((d * d).mean())) if d.size else 0.0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--shots", required=True, type=Path)
    ap.add_argument("--pair", action="append", default=[], help="shot.png=oracle.png:max_world_rmse")
    ap.add_argument("--mask", type=Path)
    ap.add_argument("--oracle-dir", type=Path,
                    default=default_oracle_dir())
    ap.add_argument("--log", type=Path)
    ap.add_argument("--work", type=Path)
    a = ap.parse_args()

    ok = True
    if a.log is not None:
        if not a.log.is_file():
            print(f"g3_oracle_check: no log {a.log}")
            return 1
        bad = [l for l in a.log.read_text(encoding="utf-8", errors="replace").splitlines() if ERROR_LINE.search(l)]
        for l in bad:
            print(f"g3_oracle_check: error line: {l}")
        print(f"g3_oracle_check: {len(bad)} error line(s) in {a.log.name}")
        ok = ok and not bad

    if a.pair and not a.oracle_dir.is_dir():
        print(f"g3_oracle_check: oracle captures not found ({a.oracle_dir}): skipped")
        return 77 if ok else 1
    for spec in a.pair:
        try:
            shot, rest = spec.split("=", 1)
            ref, limit = rest.rsplit(":", 1)
            limit_f = float(limit)
        except ValueError:
            print(f"g3_oracle_check: bad --pair {spec!r}", file=sys.stderr)
            return 2
        got_p, ref_p = a.shots / shot, a.oracle_dir / ref
        if not ref_p.is_file():
            print(f"g3_oracle_check: {ref} missing: skipped")
            continue
        if not got_p.is_file():
            print(f"g3_oracle_check: FAIL {shot} missing")
            ok = False
            continue
        got, ref_img = load_rgb(got_p), load_rgb(ref_p)
        if got.shape != ref_img.shape:
            print(f"g3_oracle_check: FAIL {shot} size {got.shape} vs {ref_img.shape}")
            ok = False
            continue
        h, w = got.shape[:2]
        full = rmse(got, ref_img, np.ones((h, w), dtype=bool))
        world = rmse(got, ref_img, mask_of(a.mask, h, w))
        verdict = "ok  " if world <= limit_f else "FAIL"
        ok = ok and world <= limit_f
        print(f"g3_oracle_check: {verdict} {shot} vs {ref}: rmse full={full:.2f} world-only={world:.2f} (limit {limit_f:g})")
        if a.work is not None:
            a.work.mkdir(parents=True, exist_ok=True)
            diff = np.clip(np.abs(got - ref_img).mean(axis=2) * 4.0, 0, 255).astype(np.uint8)
            side = Image.new("RGB", (w * 3, h))
            side.paste(Image.fromarray(got.astype(np.uint8)), (0, 0))
            side.paste(Image.fromarray(ref_img.astype(np.uint8)), (w, 0))
            side.paste(Image.fromarray(diff).convert("RGB"), (2 * w, 0))
            side.save(a.work / f"cmp_{Path(shot).stem}.png")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
