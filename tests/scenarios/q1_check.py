"""Q1: checks on the full playthrough's outputs (tests/scenarios/q1_full_loop.fcs).

--shots DIR: at least --min-shots PNGs, each 1024x768 and not blank (pixel spread > 8).
--log Log.txt: no error lines ("ERROR", "FAILED", "Fail!", "failed"); the economy of PLAN
addendum 7: every catch line credits exp, the sale pays exactly the values stored at catch time
(sum of "[world] caught fish ...: value N" before "SellAllFish" == its "+N ping").
Exit 0 ok, 1 a check failed, 2 usage.
"""
import argparse
import re
import sys
from pathlib import Path

try:
    import numpy as np
    from PIL import Image
except ImportError as exc:  # pragma: no cover
    print(f"q1_check: needs Pillow + numpy ({exc})")
    sys.exit(2)

ERROR_LINE = re.compile(r"ERROR|FAILED|Fail!|failed")
CATCH = re.compile(r"\[world\] caught fish \d+ .*: value (\d+), exp \+(\d+)")
SALE = re.compile(r"\[world\] SellAllFish: (\d+) fish, \+(\d+) ping")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--shots", type=Path, required=True)
    ap.add_argument("--log", type=Path, required=True)
    ap.add_argument("--min-shots", type=int, default=20)
    a = ap.parse_args()
    bad = 0
    shots = sorted(a.shots.glob("*.png"))
    print(f"q1_check: {len(shots)} screenshots in {a.shots}")
    if len(shots) < a.min_shots:
        print(f"q1_check: fewer than {a.min_shots} screenshots")
        bad += 1
    for s in shots:
        im = np.asarray(Image.open(s).convert("RGB"), dtype=np.float32)
        if im.shape[:2] != (768, 1024):
            print(f"q1_check: {s.name} is {im.shape[1]}x{im.shape[0]}")
            bad += 1
        elif float(im.std()) <= 8.0:
            print(f"q1_check: {s.name} looks blank (spread {im.std():.2f})")
            bad += 1
    lines = a.log.read_text(encoding="utf-8", errors="replace").splitlines()
    errors = [l for l in lines if ERROR_LINE.search(l)]
    for l in errors:
        print(f"q1_check: error line: {l}")
    bad += len(errors)
    values, sold = [], None
    for l in lines:
        if (m := CATCH.search(l)) and sold is None:
            values.append(int(m.group(1)))
            if int(m.group(2)) <= 0:
                print(f"q1_check: a catch without exp: {l}")
                bad += 1
        if (m := SALE.search(l)) and sold is None:
            sold = (int(m.group(1)), int(m.group(2)))
    if sold is None:
        print("q1_check: no SellAllFish line")
        bad += 1
    elif sold != (len(values), sum(values)):
        print(f"q1_check: sale {sold} != stored values {values} (sum {sum(values)})")
        bad += 1
    else:
        print(f"q1_check: sale of {sold[0]} fish paid {sold[1]} = stored values {values}")
    print("q1_check: OK" if bad == 0 else f"q1_check: {bad} problem(s)")
    return 0 if bad == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
