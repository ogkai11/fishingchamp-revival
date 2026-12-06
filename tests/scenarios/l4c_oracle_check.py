#!/usr/bin/env python3
"""L4c: the tournament windows of our client against the ORIGINAL client's captures.

    python -I tests/scenarios/l4c_oracle_check.py --fc-dump build/.../fc_dump.exe \
        --shots out/shots/l4c_tournament_ui --ref-dir $FC_REF_DIR --work out/l4c_oracle [--max-rmse 0.1 --max-diff 1]

Each window is compared where its frame picture (the MPD back image of the panel, drawn at the
runtime position) is fully opaque: the 3D scene behind the windows differs between the
runs (camera, avatars), the windows do not. Inside a window, only the boxes whose CONTENT
legitimately differs are masked (by their ControlIDs, from GameInUI.mpd): the clock and the
ranking rows (other fish, other lengths), the result rows and the result list. Everything else -
frames, labels, buttons, the room list row, the review block, the room and participant data -
must match. Prints RMSE / max difference per window and writes a side-by-side crop per window
(ours | original) and the difference image into --work.
Exit codes: 0 every window within --max-rmse, 1 otherwise, 2 usage / file error, 77 skipped (the
original client's captures under --ref-dir are missing: private reference data, not in the repo).
"""
from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path

import numpy as np
from PIL import Image

# window: (our shot, the original's capture, panel class, runtime position, masked ControlIDs)
CHECKS = [
    ("list", "l4c_01_list.png", "oracle/oracle_tournament_list.png", "FlCTournamentFrame", (0, 0xF0), []),
    ("review", "l4c_02_review.png", "oracle/oracle_tournament_review.png", "FlCTournamentRoomInfoFrame", (0x140, 0xF0), []),
    # box 5 (Rank, the centred "All" + LF): the original itself centres its "%s" + LF texts 5 px
    # apart between its captures (the HUD's "Larvae" at x 17 in oracle_sanctuary_enter.png, x 22
    # in the tournament run: the advance of the LF), A-L4C-04
    ("room", "l4c_03_room.png", "oracle/oracle_tournament_room.png", "FlCTournamentUserFrame", (0, 0xF0), [5]),
    ("participants", "l4c_03_room.png", "oracle/oracle_tournament_room.png", "FlCTournamentJoinUserFrame", (0xC3, 0xF0), []),
    # the clock (statics 1..4) and every text box: the original's run had other catches
    ("ranking", "l4c_05_ranking.png", "oracle/oracle_tournament_ranking.png", "FlCTournament_Ranking_Frame", (0, 0xF0),
     [1, 2, 3, 4, 6, 7, 8, 9, 16, 17, 18, 19, 20, 21, 22, 23, 24]),
    ("result", "l4c_07_result.png", "oracle/oracle_tournament_result.png", "FlCTournament_Final_Frame", (0x13A, 0xF0),
     [2, 3, 4, 5, 6, 7, 8, 9, 16, 17, 18, 20]),
    ("result list", "l4c_07_result.png", "oracle/oracle_tournament_result.png", "FlCTournament_Total_Rank_Frame", (0x2D0, 0xF0),
     ["FlCTournament_Total_List"]),
]


def sanitize(name: str) -> str:
    return "".join(c if (c.isalnum() or c in "-_.") else "_" for c in name)  # fc_dump --png-dir names


def find_node(n, cls):
    if isinstance(n, dict):
        if n.get("class") == cls:
            return n
        for v in n.values():
            r = find_node(v, cls)
            if r is not None:
                return r
    elif isinstance(n, list):
        for v in n:
            r = find_node(v, cls)
            if r is not None:
                return r
    return None


def back_image(node) -> str:
    for c in node.get("children", []):
        if c.get("class") == "MResource2DInfo":
            return c["name"]
    raise KeyError(f"{node.get('class')}: no picture")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--fc-dump", required=True)
    ap.add_argument("--shots", required=True, type=Path)
    ap.add_argument("--ref-dir", required=True, type=Path)
    ap.add_argument("--work", required=True, type=Path)
    ap.add_argument("--max-rmse", type=float, default=0.1)
    ap.add_argument("--max-diff", type=int, default=1)
    a = ap.parse_args()
    missing = [a.ref_dir / ref for _, _, ref, _, _, _ in CHECKS if not (a.ref_dir / ref).exists()]
    if missing:
        print(f"l4c_oracle_check: SKIPPED: {len(missing)} original-client capture(s) not found, e.g. {missing[0]} "
              "(private reference data, not in the repo; set FC_REF_DIR)")
        return 77
    fc_dump = a.fc_dump  # a Git Bash path (/c/...) as Windows sees it
    if len(fc_dump) > 2 and fc_dump[0] == "/" and fc_dump[2] == "/" and fc_dump[1].isalpha():
        fc_dump = fc_dump[1].upper() + ":" + fc_dump[2:]
    a.work.mkdir(parents=True, exist_ok=True)
    tree_file, png_dir = a.work / "gameinui.json", a.work / "png"
    if not tree_file.exists() or not png_dir.exists():
        r = subprocess.run([fc_dump, "mpd", "GameInUI.mpd", "--json", str(tree_file), "--png-dir", str(png_dir)],
                           capture_output=True, text=True, encoding="utf-8", errors="replace")
        if r.returncode != 0:
            print(f"l4c_oracle_check: fc_dump failed: {r.stderr.strip()}", file=sys.stderr)
            return 2
    tree = json.loads(tree_file.read_text(encoding="utf-8"))
    pngs = sorted(png_dir.iterdir())
    worst, failed = 0.0, False
    for name, shot, ref, cls, (px, py), masked in CHECKS:
        node = find_node(tree, cls)
        if node is None:
            print(f"{name}: {cls} not in GameInUI.mpd", file=sys.stderr)
            return 2
        want = "_" + sanitize(back_image(node)) + ".png"
        pic = next((p for p in pngs if p.name.endswith(want) and p.name[:3].isdigit()), None)
        got_p, ref_p = a.shots / shot, a.ref_dir / ref
        if pic is None or not got_p.exists() or not ref_p.exists():
            print(f"{name}: missing {pic or want} / {got_p} / {ref_p}", file=sys.stderr)
            return 2
        alpha = np.asarray(Image.open(pic).convert("RGBA"))[..., 3]
        h, w = alpha.shape
        got = np.asarray(Image.open(got_p).convert("RGB"), dtype=np.float64)[py:py + h, px:px + w]
        exp = np.asarray(Image.open(ref_p).convert("RGB"), dtype=np.float64)[py:py + h, px:px + w]
        # The opaque frame, plus every pixel in the texts' colour (0xFFFFFF80, the edit boxes and the
        # list cells) in EITHER image: the texts sit on the translucent parts, so this is what checks
        # their glyphs and placement.
        text = (np.all(got == (255, 255, 128), axis=2) | np.all(exp == (255, 255, 128), axis=2))
        keep = (alpha == 255) | text
        for m in masked:  # the boxes whose content differs: their rectangles (+1 px) are not compared
            for c in node.get("children", []):
                if (isinstance(m, int) and c.get("control_id") == m and "pos" in c) or (isinstance(m, str) and c.get("class") == m):
                    x, y = c["pos"]
                    r = c["rect"]
                    keep[max(0, y - 1):min(h, y + r[3] + 1), max(0, x - 1):min(w, x + r[2] + 1)] = False
        d = np.abs(got - exp)[keep]
        rmse = float(np.sqrt((d ** 2).mean())) if d.size else 0.0
        mx = int(d.max()) if d.size else 0
        worst = max(worst, rmse)
        ok = rmse <= a.max_rmse and mx <= a.max_diff
        failed |= not ok
        print(f"{name:13s} {cls:32s} at ({px},{py}) {w}x{h}: {int(keep.sum())} px compared, "
              f"({int((text & keep).sum())} text px), rmse {rmse:.4f}, max {mx}  {'OK' if ok else 'FAIL'}")
        side = np.concatenate([got, exp, np.abs(got - exp) * 4], axis=1).clip(0, 255).astype(np.uint8)
        Image.fromarray(side).save(a.work / f"{sanitize(name)}.png")
    print(f"l4c_oracle_check: worst rmse {worst:.4f} (limits: rmse {a.max_rmse}, max {a.max_diff})")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
