"""FIX7: the decorative fish of fix7_pool_fish.fcs move between the shots.

The fish (FLM object 757 of The Sanctuary, seen from seat 0) covers the screen box BOX. The water
texture and the terrain do not change by more than THRESH between two shots 50 frames apart at
noon (the earlier runs: only the fish, the avatar, the line and the cursor did), so changed pixels
inside BOX are the fish's own animation (IA001).
"""
import argparse
import sys
from pathlib import Path

from PIL import Image, ImageChops

BOX = (590, 370, 750, 490)  # x0, y0, x1, y1 on the 1024x768 shot
THRESH = 12                 # per-channel max difference that counts as a change
MIN_CHANGED = 150           # changed pixels inside BOX between two shots


def changed(a: Image.Image, b: Image.Image) -> int:
    d = ImageChops.difference(a.crop(BOX), b.crop(BOX)).convert("RGB")
    return sum(1 for px in d.getdata() if max(px) > THRESH)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--shots", required=True)
    args = ap.parse_args()
    names = ["fish_0", "fish_25", "fish_50", "fish_75"]
    shots = {}
    for n in names:
        p = Path(args.shots) / f"{n}.png"
        if not p.exists():
            print(f"FAILED: missing {p}")
            return 1
        shots[n] = Image.open(p).convert("RGB")
    ok = True
    for a, b in zip(names, names[1:]):
        c = changed(shots[a], shots[b])
        print(f"{a} -> {b}: {c} changed pixels in the fish box (need >= {MIN_CHANGED})")
        ok &= c >= MIN_CHANGED
    print("OK" if ok else "FAILED: the fish did not move")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
