#!/usr/bin/env python3
"""Image parity: our TGA/BMP decoder (fc_dump igd images) vs Pillow, pixel for pixel.

    python -I tests/assets/image_parity.py [--fc-dump PATH] [--game-dir DIR] [archive ...]

For every .tga/.bmp entry of the given archives (default: Interface ItemIcon Misc Effect Aquarium)
it decodes the bytes with Pillow, converts to BGRA (top row first, alpha 255 where the file has
none) and compares the SHA-256 of those bytes and the size with what fc_dump reports. The
archive bytes are read directly from the .IGD file using fc_dump's own offsets, so this checks
the decoder, not the directory. Nothing is written to disk.
Exit codes: 0 all equal, 1 differences or decode failures, 2 usage/missing input.
"""
from __future__ import annotations

import argparse
import hashlib
import io
import json
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_GAME = Path(r"C:\Program Files (x86)\Gamescampus\FishingChamp")
DEFAULT_ARCHIVES = ("Interface", "ItemIcon", "Misc", "Effect", "Aquarium")


def pil_bgra(data: bytes) -> tuple[int, int, bytes]:
    from PIL import Image  # imported late so --help works without Pillow
    import numpy as np

    with Image.open(io.BytesIO(data)) as im:
        im.load()
        rgba = np.asarray(im.convert("RGBA"), dtype=np.uint8)
    bgra = rgba[:, :, [2, 1, 0, 3]].copy()
    return rgba.shape[1], rgba.shape[0], bgra.tobytes()


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("archives", nargs="*", default=list(DEFAULT_ARCHIVES))
    ap.add_argument("--fc-dump", type=Path,
                    default=Path(os.environ.get("FC_DUMP", ROOT / "build/win64/bin/Release/fc_dump.exe")))
    ap.add_argument("--game-dir", type=Path,
                    default=Path(os.environ.get("FC_GAME_DIR") or DEFAULT_GAME))
    args = ap.parse_args()
    if not args.fc_dump.exists() or not (args.game_dir / "Models").is_dir():
        print(f"image_parity: missing fc_dump ({args.fc_dump}) or game folder ({args.game_dir})",
              file=sys.stderr)
        return 2

    failures: list[str] = []
    total = 0
    for name in args.archives:
        archive = args.game_dir / "Models" / f"{name}.IGD"
        listing = json.loads(subprocess.run([str(args.fc_dump), "igd", "list", str(archive)],
                                            capture_output=True, check=True).stdout)
        proc = subprocess.run([str(args.fc_dump), "igd", "images", str(archive)], capture_output=True)
        images = json.loads(proc.stdout)
        entries = {e["index"]: e for e in listing["entries"]}
        blob = archive.read_bytes()
        same = 0
        for img in images["images"]:
            e = entries[img["index"]]
            if not img["ok"]:
                failures.append(f"{name}/{img['name']}: fc_dump failed: {img.get('error')}")
                continue
            w, h, bgra = pil_bgra(blob[e["offset"]:e["offset"] + e["size"]])
            ours = (img["width"], img["height"], img["bgra_sha256"])
            theirs = (w, h, hashlib.sha256(bgra).hexdigest())
            if ours != theirs:
                failures.append(f"{name}/{img['name']}: fc_dump {ours[:2]} {ours[2][:16]} != "
                                f"Pillow {theirs[:2]} {theirs[2][:16]}")
            else:
                same += 1
        total += len(images["images"])
        print(f"{name:<10} images {len(images['images']):>5}  identical to Pillow {same:>5}")

    for f in failures[:100]:
        print("  " + f)
    if failures:
        print(f"image_parity: FAILED ({len(failures)} of {total} images differ or fail)")
        return 1
    print(f"image_parity: all {total} images decode identically to Pillow")
    return 0


if __name__ == "__main__":
    sys.exit(main())
