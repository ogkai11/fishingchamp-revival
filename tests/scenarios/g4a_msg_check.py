#!/usr/bin/env python3
"""G4a: compare the fishing message sequence of a run (its <profile>/frames.log, written by the
client session) with the ORIGINAL client's frame log of O1 run 5 (RE/oracle/runs/run5/frames*.log).

    python -I tests/scenarios/g4a_msg_check.py --ours <profile>/frames.log \
        --oracle frames2.log --start TakeChairReq --end FightingStartTrade [--oracle-dir DIR]

Both logs are cut from the first `--start` message to the first `--end` message after it. The
direction and the message names must match one to one, and the bodies byte for byte, except
ThrowCorkReq whose three floats may differ by --cast-tol (the cast point comes from the seat
matrix and the aim, both floats) and the S->C messages named by --world-body-ok (bodies our world
rules choose differently, e.g. StrikeFishReply's line HP floor 400 of A-GC-13). Prints both sequences.

Exit codes: 0 match, 1 mismatch, 2 usage, 77 the oracle logs are not there (skip).
"""
from __future__ import annotations

import argparse
import os
import re
import struct
import sys
from pathlib import Path

# fc_worldd: "<ms> C->S game  #41   0x00D1 ThrowCorkReq len=12 | B0 21 ..."
# ours:      "#41    C->S 0x00D1 ThrowCorkReq len=12 | B0 21 ..."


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


LINE = re.compile(r"(C->S|S->C)\s+(?:(?:game|login)\s+#\s*\d+\s+)?0x([0-9A-Fa-f]{4})\s+(\w+)\s+len=(\d+)\s*\|?\s*(.*)$")


def parse(path: Path) -> list[tuple[str, str, bytes]]:
    out = []
    for raw in path.read_text(encoding="utf-8", errors="replace").splitlines():
        m = LINE.search(raw)
        if not m:
            continue
        hexpart = m.group(5).split("...")[0].strip()
        body = bytes.fromhex(hexpart) if hexpart else b""
        out.append((m.group(1), m.group(3), body))
    return out


def cut(seq, start: str, end: str):
    try:
        i = next(k for k, s in enumerate(seq) if s[1] == start)
        j = next(k for k in range(i, len(seq)) if seq[k][1] == end)
    except StopIteration:
        return None
    return seq[i : j + 1]


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--ours", required=True)
    ap.add_argument("--oracle", required=True, help="file name inside --oracle-dir (frames2.log)")
    ap.add_argument("--oracle-dir", default=str(default_oracle_dir() / "runs" / "run5"))
    ap.add_argument("--start", default="TakeChairReq")
    ap.add_argument("--end", default="FightingStartTrade")
    ap.add_argument("--cast-tol", type=float, default=0.05)
    ap.add_argument("--world-body-ok", action="append", default=[],
                    help="S->C message whose body may differ (a documented world rule, e.g. StrikeFishReply: hp_floor A-GC-13)")
    a = ap.parse_args()
    oracle = Path(a.oracle_dir) / a.oracle
    if not oracle.is_file():
        print(f"g4a_msg_check: {oracle} not found (skip)")
        return 77
    ours = cut(parse(Path(a.ours)), a.start, a.end)
    orig = cut(parse(oracle), a.start, a.end)
    if ours is None or orig is None:
        print(f"g4a_msg_check: no {a.start}..{a.end} in {'ours' if ours is None else 'the oracle'}")
        return 1
    ok = len(ours) == len(orig)
    n = max(len(ours), len(orig))
    for k in range(n):
        o = ours[k] if k < len(ours) else ("", "-", b"")
        r = orig[k] if k < len(orig) else ("", "-", b"")
        same = o[0] == r[0] and o[1] == r[1]
        note = ""
        if same and o[2] != r[2]:
            if o[1] == "ThrowCorkReq" and len(o[2]) == len(r[2]) == 12:
                fo, fr = struct.unpack("<3f", o[2]), struct.unpack("<3f", r[2])
                d = max(abs(x - y) for x, y in zip(fo, fr))
                note = f"floats ours {tuple(round(x, 3) for x in fo)} orig {tuple(round(x, 3) for x in fr)} max diff {d:.4f}"
                same = d <= a.cast_tol
            elif o[0] == "S->C" and o[1] in a.world_body_ok:
                note = "world body differs (allowed: world rule)"
            else:
                same = False
                note = "body differs"
        ok &= same
        print(f"{'ok ' if same else 'BAD'} {o[0]:4} {o[1]:22} {o[2].hex(' ').upper():40} | {r[0]:4} {r[1]:22} {r[2].hex(' ').upper()} {note}")
    print(f"g4a_msg_check: {len(ours)} vs {len(orig)} messages ({a.start}..{a.end}): {'match' if ok else 'MISMATCH'}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
