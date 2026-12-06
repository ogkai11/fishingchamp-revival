#!/usr/bin/env python3
"""G4b: the fight scenarios against the ORIGINAL client (O1 captures and O1 run 5's frame logs).

    python -I tests/scenarios/g4b_oracle_check.py --shots <shot dir> --log <profile>/Log.txt \
        --pair fight_hud.png=oracle_pangaea_fight.png:hud:25 --pair result.png=oracle_pangaea_result.png:world:25 \
        --seq catch|lose [--oracle-dir <repo>/../oracle] [--work <dir>]

Images: for every pair the RMSE over the whole frame and over a region is printed; the region's
RMSE must stay under the limit:
  hud    the fight HUD only: FlCFightingContol (11,20)-(1014,140) and the tension dial
         (380,250)-(660,560) (FLTensionSystem)
  world  the 3D world (tests/masks/g3_world_only.json: the HUD panels removed)
  corkwin the cork mini window: FlCCorkWindowFrame at (0x2E0, 0x70) with FLCorkWindow's 3D view
         and the hint box under it (728,108)-(826,374) (the rect G4a's mask left to G4b)
  all    the whole frame
With --work a side-by-side picture (ours | original | |difference| x4) is written per pair.

Messages: the "[net] C->S / S->C <name>" lines of our Log.txt from the first BiteFishNotify on,
against the same steps of the original client in RE/oracle/runs/run5 (frames2.log: the first catch,
Perch 28.63 cm; frames4.log: the first lost fight). Differences that are rules of this world, not
client behaviour, are listed in KNOWN and reported, not failed (A-G4B-01: a lost fight answers 0 and
wears the rod; O1's world answered 2 without wear).

Also: no error lines in the log ("ERROR", "FAILED", "Fail!", "failed").
Exit codes: 0 ok, 1 over a limit / a message mismatch / error lines, 2 usage, 77 no oracle (skip).
"""
from __future__ import annotations

import argparse
import os
import json
import re
import sys
from pathlib import Path

try:
    import numpy as np
    from PIL import Image
except ImportError as exc:  # pragma: no cover
    print(f"g4b_oracle_check: missing dependency ({exc})", file=sys.stderr)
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


ROOT = Path(__file__).resolve().parents[2]
ERROR_LINE = re.compile(r"ERROR|FAILED|Fail!|failed")
HUD_RECTS = [(11, 20, 1003, 120), (380, 250, 280, 310)]
CORKWIN_RECT = (728, 108, 98, 266)
FISHING = {
    "TakeChairReq", "TakeChairReply", "FishingReadyReq", "FishingReadyNotify", "ThrowCorkReq", "ThrowCorkReply",
    "BiteFishNotify", "StrikeFishTrade", "StrikeFishReply", "FightingStartTrade", "FightingFinishReq",
    "FightingFinishReply", "UpdateGoldNotify", "UpdateExpNotify", "LevelUpNotify", "ChangeDurabilityNotify",
    "RiseChairReq", "RiseChairNotify"}
# (run5 file, first line number (1-based) of the BiteFishNotify, number of messages)
RUN5 = {"catch": ("frames2.log", 45, 11), "lose": ("frames4.log", 47, 8)}
KNOWN = {"lose": "A-G4B-01: our world answers FightingFinishReply 0 (stay seated) + ChangeDurabilityNotify "
                 "(rod wear of a lost fight); O1's world answered 2 (stand up) without wear"}


def load_rgb(path: Path) -> np.ndarray:
    return np.asarray(Image.open(path).convert("RGB"), dtype=np.float64)


def region_mask(kind: str, h: int, w: int) -> np.ndarray:
    if kind == "all":
        return np.ones((h, w), dtype=bool)
    if kind == "corkwin":
        keep = np.zeros((h, w), dtype=bool)
        x, y, rw, rh = CORKWIN_RECT
        keep[y:y + rh, x:x + rw] = True
        return keep
    if kind == "hud":
        keep = np.zeros((h, w), dtype=bool)
        for x, y, rw, rh in HUD_RECTS:
            keep[y:y + rh, x:x + rw] = True
        return keep
    keep = np.ones((h, w), dtype=bool)
    data = json.loads((ROOT / "tests/masks/g3_world_only.json").read_text(encoding="utf-8"))
    for r in data["rects"]:
        keep[max(0, r["y"]):max(0, r["y"] + r["h"]), max(0, r["x"]):max(0, r["x"] + r["w"])] = False
    return keep


def rmse(a: np.ndarray, b: np.ndarray, keep: np.ndarray) -> float:
    d = (a - b)[keep]
    return float(np.sqrt((d * d).mean())) if d.size else 0.0


def ours_sequence(log: Path) -> list[str]:
    seq = []
    for line in log.read_text(encoding="utf-8", errors="replace").splitlines():
        m = re.search(r"\[net\] (C->S|S->C) (\w+)", line)
        if m and m.group(2) in FISHING:
            seq.append(f"{m.group(1)} {m.group(2)}")
    if "S->C BiteFishNotify" not in seq:
        return []
    return seq[seq.index("S->C BiteFishNotify"):]


def run5_sequence(oracle: Path, kind: str) -> list[str]:
    name, first, count = RUN5[kind]
    lines = (oracle / "runs" / "run5" / name).read_text(encoding="utf-8", errors="replace").splitlines()
    out = []
    for line in lines[first - 1:]:
        m = re.search(r"(C->S|S->C) game\s+#\d+\s+0x[0-9A-F]+ (\w+)", line)
        if m and m.group(2) in FISHING:
            out.append(f"{m.group(1)} {m.group(2)}")
        if len(out) == count:
            break
    return out


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--shots", required=True, type=Path)
    ap.add_argument("--log", type=Path)
    ap.add_argument("--pair", action="append", default=[], help="shot.png=oracle.png:hud|world|all:limit")
    ap.add_argument("--seq", choices=sorted(RUN5))
    ap.add_argument("--oracle-dir", type=Path, default=default_oracle_dir())
    ap.add_argument("--work", type=Path)
    a = ap.parse_args()
    if not a.oracle_dir.is_dir():
        print(f"g4b_oracle_check: no oracle folder {a.oracle_dir} (skipped)")
        return 77
    bad = 0
    if a.log is not None:
        errs = [l for l in a.log.read_text(encoding="utf-8", errors="replace").splitlines() if ERROR_LINE.search(l)]
        for l in errs:
            print(f"error line: {l}")
        bad += len(errs)
    for p in a.pair:
        try:
            shot, rest = p.split("=", 1)
            ref, kind, limit = rest.split(":")
            limit_f = float(limit)
        except ValueError:
            print(f"bad --pair {p}", file=sys.stderr)
            return 2
        ours = load_rgb(a.shots / shot)
        orig = load_rgb(a.oracle_dir / ref)
        if ours.shape != orig.shape:
            print(f"{shot}: size {ours.shape} != {orig.shape}")
            bad += 1
            continue
        h, w = ours.shape[:2]
        whole = rmse(ours, orig, np.ones((h, w), dtype=bool))
        part = rmse(ours, orig, region_mask(kind, h, w))
        ok = part <= limit_f
        print(f"{shot} vs {ref}: RMSE whole {whole:.2f}, {kind} {part:.2f} (limit {limit_f:g}) {'ok' if ok else 'OVER'}")
        bad += 0 if ok else 1
        if a.work is not None:
            a.work.mkdir(parents=True, exist_ok=True)
            diff = np.clip(np.abs(ours - orig) * 4, 0, 255)
            Image.fromarray(np.concatenate([ours, orig, diff], axis=1).astype(np.uint8)).save(a.work / f"cmp_{shot}")
    if a.seq:
        if a.log is None:
            print("--seq needs --log", file=sys.stderr)
            return 2
        mine = ours_sequence(a.log)
        theirs = run5_sequence(a.oracle_dir, a.seq)
        mine = mine[:len(theirs) + 2]
        print(f"messages ({a.seq}), ours | O1 run 5 ({RUN5[a.seq][0]}):")
        for i in range(max(len(mine), len(theirs))):
            m = mine[i] if i < len(mine) else "-"
            t = theirs[i] if i < len(theirs) else "-"
            print(f"  {i:2}  {m:32} | {t}{'' if m == t else '   <-'}")
        if a.seq in KNOWN:
            print(f"  known difference: {KNOWN[a.seq]}")
            # The client's own messages must match: compare the C->S lines only.
            mc = [x for x in mine if x.startswith("C->S")]
            tc = [x for x in theirs if x.startswith("C->S")]
            if mc[:len(tc)] != tc:
                print("client message order differs from O1")
                bad += 1
        elif mine[:len(theirs)] != theirs:
            print("message order differs from O1")
            bad += 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
