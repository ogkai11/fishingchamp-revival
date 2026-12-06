#!/usr/bin/env python3
"""LUI: compare the windows of tests/scenarios/lui_oracle.fcs with the ORIGINAL client's captures
of the same steps (oracle run RE/oracle/runs/lui2, docs/lui.md §3).

    python -I tests/scenarios/lui_oracle_check.py --shots <shots>/lui_oracle \
        [--oracle-dir <repo>/../oracle] [--work <dir>]

Every pair compares only the window regions listed below (RMSE over RGB, 0..255) and fails above
its limit:
  - the cash shop screens: the whole frame except the 3D shop body (not ported, A-LUI-07) and the
    ExpPower BUY radio under the cursor in the buy dialog capture (the original draws it Normal
    after the dialog opened, our hover rule draws Over);
  - the quest windows: the quest frame (FLCQuestFrame, opaque). The offered list (FLCQuestList)
    is translucent over a world the walk left at a slightly different camera, so it is not
    compared; the frame's limit covers 1-2 px text placement differences (A-U1-06).
With --work it writes ours | original | |difference| x4 per pair.

Exit codes: 0 ok, 1 over a limit, 2 usage / missing shot, 77 the oracle captures are not there (skip).
"""
from __future__ import annotations

import argparse
import os
import sys
from pathlib import Path

try:
    import numpy as np
    from PIL import Image
except ImportError as exc:  # pragma: no cover
    print(f"lui_oracle_check: missing dependency ({exc})", file=sys.stderr)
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


BODY = (30, 120, 320, 615)       # x0, y0, x1, y1: the shop's 3D body and its turn buttons' row
CURSOR_BUY = (915, 370, 965, 405)  # the ExpPower BUY radio under the oracle's cursor
FULL = (0, 0, 1024, 768)
QUEST_FRAME = (448, 357, 932, 627)

# shot, oracle capture, compared regions, masked regions, RMSE limit
PAIRS = [
    ("quest_offer.png", "quest_offer.png", [QUEST_FRAME], [], 10.0),
    ("quest_progress.png", "quest_progress.png", [QUEST_FRAME], [], 10.0),
    ("cash_shop.png", "cash_shop.png", [FULL], [BODY], 0.1),
    ("cash_consumables.png", "cash_consumables.png", [FULL], [BODY], 0.1),
    ("cash_buy_dialog.png", "cash_buy_dialog.png", [FULL], [BODY, CURSOR_BUY], 0.1),
    ("cash_clothes.png", "cash_clothes.png", [FULL], [BODY], 0.1),
    ("cash_equip.png", "cash_equip.png", [FULL], [BODY], 0.1),
]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--shots", required=True, type=Path)
    ap.add_argument("--oracle-dir", type=Path, default=default_oracle_dir())
    ap.add_argument("--work", type=Path)
    a = ap.parse_args()
    run = a.oracle_dir / "runs" / "lui2"
    if not run.is_dir():
        print(f"lui_oracle_check: {run} not found (skipped)")
        return 77
    if a.work:
        a.work.mkdir(parents=True, exist_ok=True)
    bad = 0
    for shot, ref, regions, masks, limit in PAIRS:
        got_p, ref_p = a.shots / shot, run / ref
        if not got_p.is_file() or not ref_p.is_file():
            print(f"lui_oracle_check: missing {got_p if not got_p.is_file() else ref_p}", file=sys.stderr)
            return 2
        g = np.asarray(Image.open(got_p).convert("RGB"), dtype=np.float64)
        r = np.asarray(Image.open(ref_p).convert("RGB"), dtype=np.float64)
        if g.shape != r.shape:
            print(f"{shot}: size {g.shape} != {r.shape}")
            bad += 1
            continue
        keep = np.zeros(g.shape[:2], dtype=bool)
        for x0, y0, x1, y1 in regions:
            keep[y0:y1, x0:x1] = True
        for x0, y0, x1, y1 in masks:
            keep[y0:y1, x0:x1] = False
        d = (g - r)[keep]
        rmse = float(np.sqrt((d ** 2).mean()))
        ok = rmse <= limit
        bad += 0 if ok else 1
        print(f"{shot} vs runs/lui2/{ref}: rmse {rmse:.3f} (limit {limit}) {'ok' if ok else 'OVER'}")
        if a.work:
            diff = np.minimum(np.abs(g - r).max(axis=2) * 4, 255)
            diff[~keep] = 0
            side = Image.new("RGB", (g.shape[1] * 3, g.shape[0]))
            side.paste(Image.fromarray(g.astype(np.uint8)), (0, 0))
            side.paste(Image.fromarray(r.astype(np.uint8)), (g.shape[1], 0))
            side.paste(Image.fromarray(diff.astype(np.uint8)).convert("RGB"), (g.shape[1] * 2, 0))
            side.save(a.work / f"cmp_{shot}")
    print(f"lui_oracle_check: {len(PAIRS) - bad}/{len(PAIRS)} pairs within limits")
    return 0 if bad == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
