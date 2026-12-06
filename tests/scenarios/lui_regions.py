#!/usr/bin/env python3
"""LUI: compare static regions of the lui_quest / lui_cook / lui_cash screenshots with the source
.mpd files (Quest.mpd, GameInUI.mpd, cashShop.mpd, CharCreate.mpd, GameInUIPopUp.mpd).

    python -I tests/scenarios/lui_regions.py --fc-dump build/win64/bin/Release/fc_dump.exe \
        --shots-root out/shots [--work out/lui_regions]

The comparison machinery (fc_dump composites / single images, only the fully opaque reference
pixels) is G5UI's tests/scenarios/g5ui_regions.py, loaded from its file. No capture of the
original client shows these windows (the O1 oracle was busy while LUI ran, docs/lui.md), so the
references are the original assets placed where the ported show code puts them:
  * Quest.mpd panels at their file positions (shows FLCQuestList at (0x1A1, 0x89) and
    FLCQuestFrame at (0x1B9, 0x15D), the file has the same numbers);
  * FLCTemporaryInven_Frame at (68, 149), FLCBaitCollectionFrame at (0x16F, 0x170)
    the cash shop at (0, 0) / (0x20B, 0xAE), its buy dialog at
    (0x17D, 0xCF), the Kinyo frame at (0x231, 100), the rename window centred
    (align 0: (386, 211)).
Regions avoid text, icons, gauges and the parts the game draws at runtime.
"""
from __future__ import annotations

import argparse
import importlib.util
import sys
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent

# (name, shot dir/file, (x, y, w, h) in the shot, reference, (rx, ry) in the reference, rmse, diff)
CHECKS = [
    # Quest.mpd (lui_quest)
    ("quest list title", "lui_quest/quest_offer.png", (440, 140, 180, 50), "composite:Quest.mpd", (440, 140), 0.5, 2),
    ("quest list close", "lui_quest/quest_offer.png", (815, 170, 21, 21), "composite:Quest.mpd", (815, 170), 0.5, 2),
    ("quest frame title", "lui_quest/quest_offer.png", (460, 360, 120, 22), "composite:Quest.mpd", (460, 360), 0.5, 2),
    ("quest frame rewards", "lui_quest/quest_offer.png", (600, 535, 105, 30), "composite:Quest.mpd", (600, 535), 0.5, 2),
    # (the composite draws Give up / Complete over the middle of the two: compare the outer parts)
    ("quest frame accept", "lui_quest/quest_offer.png", (762, 575, 32, 25), "composite:Quest.mpd", (762, 575), 0.5, 2),
    ("quest frame reject", "lui_quest/quest_offer.png", (892, 575, 36, 25), "composite:Quest.mpd", (892, 575), 0.5, 2),
    ("quest pelikan", "lui_quest/quest_offer.png", (40, 330, 140, 200), "composite:Quest.mpd", (40, 330), 0.5, 2),
    # GameInUI.mpd (lui_cook)
    ("temporary inventory", "lui_cook/temp_popup.png", (68, 149, 78, 20), "image:GameInUI.mpd:bonus 1 back", (0, 0), 0.5, 2),
    ("temporary inventory transfer", "lui_cook/temp_popup.png", (85, 224, 44, 17), "image:GameInUI.mpd:bring button", (0, 0), 0.5, 2),
    ("temporary inventory discard", "lui_cook/temp_popup.png", (85, 248, 44, 17), "image:GameInUI.mpd:no bring button", (0, 0), 0.5, 2),
    ("bait gauge right end", "lui_cook/collecting.png", (367 + 230, 368, 59, 31), "image:GameInUI.mpd:gage-gon", (230, 0), 0.5, 2),
    # cashShop.mpd / CharCreate.mpd / GameInUIPopUp.mpd (lui_cash)
    ("cash shop exit", "lui_cash/cash_shop.png", (935, 705, 50, 30), "composite:cashShop.mpd", (935, 705), 0.5, 2),
    ("cash shop page bar", "lui_cash/cash_shop.png", (700, 605, 250, 20), "composite:cashShop.mpd", (700, 605), 0.5, 2),
    ("cash shop tabs", "lui_cash/cash_shop.png", (760, 145, 220, 30), "composite:cashShop.mpd", (760, 145), 0.5, 2),
    ("cash buy dialog title", "lui_cash/cash_buy_dialog.png", (401, 212, 270, 25), "image:cashShop.mpd:pop2", (20, 5), 0.5, 2),
    ("kinyo frame top", "lui_cash/kinyo_frame.png", (571, 110, 290, 40), "image:CharCreate.mpd:cashbox00", (10, 10), 0.5, 2),
    ("rename window title", "lui_cash/rename_checked.png", (406, 216, 210, 30), "image:GameInUIPopUp.mpd:Chrrename2", (20, 5), 0.5, 2),
]


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--fc-dump", required=True)
    ap.add_argument("--shots-root", required=True, help="folder holding lui_quest/, lui_cook/, lui_cash/")
    ap.add_argument("--work", default="out/lui_regions")
    args = ap.parse_args()
    spec = importlib.util.spec_from_file_location("g5ui_regions", HERE / "g5ui_regions.py")
    g5 = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(g5)
    work = Path(args.work)
    work.mkdir(parents=True, exist_ok=True)
    refs = g5.Refs(str(Path(args.fc_dump).resolve()), work)
    failed = 0
    for name, shot, (x, y, w, h), ref, (rx, ry), max_rmse, max_diff in CHECKS:
        path = Path(args.shots_root) / shot
        if not path.exists():
            print(f"FAIL {name}: missing {path}")
            failed += 1
            continue
        got = np.asarray(Image.open(path).convert("RGB"), dtype=np.int16)[y:y + h, x:x + w]
        rgb, opaque = refs.get(ref)
        r, keep = rgb[ry:ry + h, rx:rx + w], opaque[ry:ry + h, rx:rx + w]
        if got.shape != r.shape or not keep.any():
            print(f"FAIL {name}: region {got.shape} vs reference {r.shape}, {int(keep.sum())} opaque px")
            failed += 1
            continue
        d = np.abs(got - r)[keep]
        rmse = float(np.sqrt(np.mean(d.astype(np.float64) ** 2)))
        mx = int(d.max())
        ok = rmse <= max_rmse and mx <= max_diff
        failed += 0 if ok else 1
        print(f"{'ok  ' if ok else 'FAIL'} {name:28s} {shot:32s} rmse {rmse:7.4f} (<= {max_rmse})  max {mx:3d} (<= {max_diff})  {int(keep.sum())} px")
    print(f"lui_regions: {len(CHECKS) - failed}/{len(CHECKS)} regions match")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
