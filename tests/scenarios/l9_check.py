"""L9: checks on the options run's outputs (tests/scenarios/l9_options.fcs).

--shots DIR: at least --min-shots PNGs, each 1024x768 and not blank (pixel spread > 8).
--log Log.txt: no error lines ("ERROR", "FAILED", "Fail!", "failed").
--options options.json: each --expect KEY=VALUE holds (JSON values, e.g. bUsePoll=1).
Exit 0 ok, 1 a check failed, 2 usage.
"""
import argparse
import json
import re
import sys
from pathlib import Path

try:
    import numpy as np
    from PIL import Image
except ImportError as exc:  # pragma: no cover
    print(f"l9_check: needs Pillow + numpy ({exc})")
    sys.exit(2)

ERROR_LINE = re.compile(r"ERROR|FAILED|Fail!|failed")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--shots", type=Path, required=True)
    ap.add_argument("--log", type=Path, required=True)
    ap.add_argument("--options", type=Path, required=True)
    ap.add_argument("--min-shots", type=int, default=7)
    ap.add_argument("--expect", action="append", default=[], help="KEY=JSON value in options.json")
    a = ap.parse_args()
    bad = 0
    shots = sorted(a.shots.glob("*.png"))
    print(f"l9_check: {len(shots)} screenshots in {a.shots}")
    if len(shots) < a.min_shots:
        print(f"l9_check: fewer than {a.min_shots} screenshots")
        bad += 1
    for s in shots:
        im = np.asarray(Image.open(s).convert("RGB"), dtype=np.float32)
        if im.shape[:2] != (768, 1024):
            print(f"l9_check: {s.name} is {im.shape[1]}x{im.shape[0]}")
            bad += 1
        elif float(im.std()) <= 8.0:
            print(f"l9_check: {s.name} looks blank (spread {im.std():.2f})")
            bad += 1
    if not a.log.exists() or not a.options.exists():
        print("l9_check: missing log or options.json")
        return 1
    for line in a.log.read_text(encoding="utf-8", errors="replace").splitlines():
        if ERROR_LINE.search(line):
            print(f"l9_check: error line: {line}")
            bad += 1
    opts = json.loads(a.options.read_text(encoding="utf-8"))
    for e in a.expect:
        key, _, value = e.partition("=")
        want = json.loads(value)
        if opts.get(key) != want:
            print(f"l9_check: options.json {key} = {opts.get(key)!r}, expected {want!r}")
            bad += 1
    print(f"l9_check: options.json {opts}")
    print("l9_check: OK" if bad == 0 else f"l9_check: {bad} problem(s)")
    return 0 if bad == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
