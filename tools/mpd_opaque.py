#!/usr/bin/env python3
"""Coverage of an MPD screen's composite: which pixels its drawn images cover fully (opaque).

    python -I tools/mpd_opaque.py --fc-dump build/win64/bin/Release/fc_dump.exe --mpd GameInUI.mpd \
        --out out/hud/gameinui_opaque.png [--work out/hud/png_GameInUI]

fc_dump's `mpd <file> --composite` reports every image it drew ("drawn": control, image, x, y,
w, h); `--png-dir` writes the images with their alpha. Coverage = 1 - prod(1 - alpha) over the
drawn images. The output is a greyscale PNG: 255 where the composite is fully opaque, 0 elsewhere.
Since G3 the zone is drawn under the in-game UI, so screenshot checks against the composite
compare only these pixels (tools/imgdiff.py --keep-image).
Exit codes: 0 ok, 2 usage / fc_dump error.
"""
from __future__ import annotations

import argparse
import json
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image


def sanitize(name: str) -> str:
    return "".join(c if (c.isalnum() or c in "-_.~()[]") else "_" for c in name)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--fc-dump", required=True)
    ap.add_argument("--mpd", required=True)
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--work", type=Path)
    a = ap.parse_args()
    work = a.work or Path(tempfile.mkdtemp(prefix="mpd_opaque_"))
    work.mkdir(parents=True, exist_ok=True)
    comp = work / "composite.png"
    r = subprocess.run([a.fc_dump, "mpd", a.mpd, "--composite", str(comp), "--png-dir", str(work / "png")],
                       capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        print(f"mpd_opaque: fc_dump failed: {r.stderr.strip()}", file=sys.stderr)
        return 2
    info = json.loads(r.stdout)
    w, h = Image.open(comp).size
    clear = np.ones((h, w), dtype=np.float64)
    images = sorted((work / "png").iterdir())
    for _control, name, x, y, _w, _h in info.get("drawn", []):
        want = "_" + sanitize(name) + ".png"
        hit = next((p for p in images if p.name.endswith(want) and p.name[:3].isdigit()), None)
        if hit is None:
            continue
        alpha = np.asarray(Image.open(hit).convert("RGBA"), dtype=np.float64)[..., 3] / 255.0
        x0, y0 = max(0, x), max(0, y)
        x1, y1 = min(w, x + alpha.shape[1]), min(h, y + alpha.shape[0])
        if x1 > x0 and y1 > y0:
            clear[y0:y1, x0:x1] *= 1.0 - alpha[y0 - y:y1 - y, x0 - x:x1 - x]
    out = np.where(clear <= 0.0, 255, 0).astype(np.uint8)
    a.out.parent.mkdir(parents=True, exist_ok=True)
    Image.fromarray(out, "L").save(a.out)
    print(f"mpd_opaque: {a.mpd}: {int((out == 255).sum())} opaque px of {w * h} -> {a.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
