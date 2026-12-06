"""FIX3: the catch display against the ORIGINAL client (RE/oracle/oracle_pangaea_result.png, O1 run 5:
the same catch, Perch 28.63 cm on Pangaea seat 0 at 12:00).

usage: python -I tests/scenarios/fix3_oracle_check.py --shot <our catch shot> [--shot ...]
           [--cell-limit 2.0] [--viewer-limit 20] [--oracle-dir DIR]

For each shot it prints the RMSE (0..255 per channel) of
  cell the Fish viewer's top entry: the fish picture FlCRecentFishPannel draws, the
          entry box (938, 598)-(998, 625) of the panel shown at (0x39A, 0x221). Checked <= cell-limit.
  viewer  the whole Fish viewer panel (922, 545)-(1016, 714) (its rounded corners show the world
          behind it). Checked <= viewer-limit.
  avatar  the avatar and chair (440, 240)-(580, 460): printed only (the lift clip's frame, the light
          and the camera differ between runs).
Exit codes: 0 ok, 1 over a limit, 2 usage, 77 no oracle capture (skip).
"""
from __future__ import annotations

import argparse
import os
import sys
from pathlib import Path

import numpy as np
from PIL import Image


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


CELL = (938, 598, 998, 625)
VIEWER = (922, 545, 1016, 714)
AVATAR = (440, 240, 580, 460)


def rgb(path: Path) -> np.ndarray:
    return np.asarray(Image.open(path).convert("RGB"), dtype=np.float64)


def rmse(a: np.ndarray, b: np.ndarray, box: tuple[int, int, int, int]) -> float:
    x0, y0, x1, y1 = box
    d = a[y0:y1, x0:x1] - b[y0:y1, x0:x1]
    return float(np.sqrt((d * d).mean()))


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--shot", action="append", type=Path, required=True)
    ap.add_argument("--oracle-dir", type=Path, default=default_oracle_dir())
    ap.add_argument("--cell-limit", type=float, default=2.0)
    ap.add_argument("--viewer-limit", type=float, default=20.0)
    a = ap.parse_args()
    ref_path = a.oracle_dir / "oracle_pangaea_result.png"
    if not ref_path.exists():
        print(f"skip: no oracle capture {ref_path}")
        return 77
    ref = rgb(ref_path)
    ok = True
    for shot in a.shot:
        if not shot.exists():
            print(f"FAIL: missing shot {shot}")
            ok = False
            continue
        img = rgb(shot)
        if img.shape != ref.shape:
            print(f"FAIL: {shot.name} is {img.shape[1]}x{img.shape[0]}, the oracle {ref.shape[1]}x{ref.shape[0]}")
            ok = False
            continue
        cell, viewer, avatar = rmse(img, ref, CELL), rmse(img, ref, VIEWER), rmse(img, ref, AVATAR)
        good = cell <= a.cell_limit and viewer <= a.viewer_limit
        ok = ok and good
        print(f"{'ok  ' if good else 'FAIL'} {shot}: Fish viewer entry RMSE {cell:.2f} (limit {a.cell_limit}), "
              f"panel {viewer:.2f} (limit {a.viewer_limit}), avatar {avatar:.2f} (info)")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
