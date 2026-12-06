"""HUD vs the ORIGINAL client in the zone (O1 capture RE\\oracle\\oracle_sanctuary_enter.png).

The capture has the 3D zone behind the HUD and ours has the clear colour, so whole regions only
match where the HUD is opaque. Two checks:
  1. opaque regions (MENU / Quest, F1 / F2, Friend): pixel exact;
  2. the player box's texts (FlCGameInMyChaInfo: map name, grade, grade exp, level; drawn
     in 0xFFFF8040): the set of text pixels must be identical. This pins the centring of texts
     that end with "\\n" (the LF's GDI advance counts, A-HUD-12).

Usage: hud_oracle_check.py --got hud.png --oracle <RE>/oracle/oracle_sanctuary_enter.png
Exit 0 pass, 1 fail, 77 when the oracle capture does not exist (CTest SKIP_RETURN_CODE).
"""
import argparse
import sys
from pathlib import Path

import numpy as np
from PIL import Image

OPAQUE = [(10, 722, 180, 40), (214, 724, 76, 38), (322, 696, 84, 31)]
TEXT_BOXES = {"map": (15, 14, 165, 12), "grade": (17, 33, 41, 12), "grade_exp": (73, 32, 110, 14),
              "level": (16, 52, 46, 12)}
TEXT_RGB = np.array([255, 128, 64])


def text_mask(img, x, y, w, h):
    r = img[y - 2:y + h + 2, x - 5:x + w + 5]
    return np.abs(r - TEXT_RGB).sum(axis=2) < 60


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--got", type=Path, required=True)
    ap.add_argument("--oracle", type=Path, required=True)
    a = ap.parse_args()
    if not a.oracle.is_file():
        print(f"hud_oracle_check: SKIPPED (no oracle capture at {a.oracle})")
        return 77
    got = np.asarray(Image.open(a.got).convert("RGB"), dtype=np.int16)
    ref = np.asarray(Image.open(a.oracle).convert("RGB"), dtype=np.int16)
    fails = []
    for x, y, w, h in OPAQUE:
        d = np.abs(got[y:y + h, x:x + w] - ref[y:y + h, x:x + w])
        print(f"opaque ({x},{y},{w},{h}): max_diff={int(d.max())}")
        if d.max() != 0:
            fails.append(f"opaque region ({x},{y},{w},{h}) differs")
    for name, (x, y, w, h) in TEXT_BOXES.items():
        mg, mr = text_mask(got, x, y, w, h), text_mask(ref, x, y, w, h)
        print(f"text {name}: {int(mg.sum())} px (oracle {int(mr.sum())}), differing {int((mg != mr).sum())}")
        if mr.sum() == 0 or (mg != mr).any():
            fails.append(f"text '{name}' differs from the original")
    if fails:
        print("hud_oracle_check: FAIL " + "; ".join(fails))
        return 1
    print("hud_oracle_check: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
