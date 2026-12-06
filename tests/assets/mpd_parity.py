#!/usr/bin/env python3
"""MPD parity: our C++ loader (fc_dump mpd) vs the reference decoder SH/tools/mpd_full.py (A5).

    python -I tests/assets/mpd_parity.py [--fc-dump PATH] [--game-dir DIR] [--mpd-py PATH] [--no-pixels]

For each of the 26 Models/Menu/*.mpd files it
  1. runs `mpd_full.py <file> --json ref.json` and `fc_dump mpd <file> --json got.json` and
     compares the two trees node by node (every class, offset, size, property, DIB header and
     resource reference; any difference is printed with its JSON path);
  2. checks fc_dump's coverage report: every byte known, no unknown chunk, no gap, no overlap;
  3. (unless --no-pixels) decodes every embedded image with mpd_full.dib_rgba and compares the
     RGBA bytes with the PNGs fc_dump --png-dir wrote.
Outputs go to a temporary folder that is deleted afterwards (no game content is kept).
Exit codes: 0 no differences, 1 differences or a failed run, 2 usage/missing input, 77 skipped
(the reference decoder mpd_full.py is missing).
"""
from __future__ import annotations

import argparse
import importlib.util
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_GAME = Path(r"C:\Program Files (x86)\Gamescampus\FishingChamp")
EXPECTED_FILES = 26


def default_sh() -> Path:
    env = os.environ.get("FC_SH_DIR")
    if env:
        return Path(env)
    return Path(os.environ.get("LOCALAPPDATA", "")) / "Temp" / "fishingchamp_rewrite"


def diff(a, b, path: str, out: list[str], limit: int = 30) -> None:
    if len(out) >= limit:
        return
    if isinstance(a, dict) and isinstance(b, dict):
        for k in sorted(set(a) | set(b)):
            if k not in a:
                out.append(f"{path}/{k}: missing in reference, got {json.dumps(b[k])[:80]}")
            elif k not in b:
                out.append(f"{path}/{k}: missing in fc_dump, reference {json.dumps(a[k])[:80]}")
            else:
                diff(a[k], b[k], f"{path}/{k}", out, limit)
    elif isinstance(a, list) and isinstance(b, list):
        if len(a) != len(b):
            out.append(f"{path}: length {len(a)} (reference) vs {len(b)} (fc_dump)")
        for i, (x, y) in enumerate(zip(a, b)):
            diff(x, y, f"{path}[{i}]", out, limit)
    elif a != b:
        out.append(f"{path}: reference {a!r} vs fc_dump {b!r}")


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--fc-dump", default=os.environ.get("FC_DUMP",
                                                        str(ROOT / "build/win64/bin/Release/fc_dump.exe")))
    ap.add_argument("--game-dir", default=os.environ.get("FC_GAME_DIR", str(DEFAULT_GAME)))
    ap.add_argument("--mpd-py", default=str(default_sh() / "tools" / "mpd_full.py"))
    ap.add_argument("--no-pixels", action="store_true")
    a = ap.parse_args(argv)

    fc_dump, mpd_py = Path(a.fc_dump), Path(a.mpd_py)
    menu = Path(a.game_dir) / "Models" / "Menu"
    if not mpd_py.exists():
        print(f"mpd_parity: SKIPPED: reference decoder mpd_full.py not found: {mpd_py} (private reference data, not in the repo; set FC_SH_DIR)")
        return 77
    for p, what in ((fc_dump, "fc_dump"), (menu, "Models/Menu")):
        if not p.exists():
            print(f"mpd_parity: {what} not found: {p}", file=sys.stderr)
            return 2
    files = sorted(p for p in menu.iterdir() if p.suffix.lower() == ".mpd")
    if len(files) != EXPECTED_FILES:
        print(f"mpd_parity: expected {EXPECTED_FILES} .mpd files, found {len(files)}", file=sys.stderr)
        return 1

    ref_mod = None
    if not a.no_pixels:
        spec = importlib.util.spec_from_file_location("mpd_full", mpd_py)
        ref_mod = importlib.util.module_from_spec(spec)
        sys.path.insert(0, str(mpd_py.parent))
        spec.loader.exec_module(ref_mod)
        from PIL import Image  # noqa: F401  (only needed for the pixel check)

    failures = 0
    total_images = 0
    with tempfile.TemporaryDirectory(prefix="fc_mpd_parity_") as tmp:
        tmp = Path(tmp)
        for f in files:
            ref_json, got_json = tmp / "ref.json", tmp / "got.json"
            png_dir = tmp / ("png_" + f.stem)
            r = subprocess.run([sys.executable, "-I", "-X", "utf8", str(mpd_py), str(f), "--json", str(ref_json),
                                "--quiet"], capture_output=True)
            if r.returncode != 0:
                print(f"{f.name}: mpd_full.py failed: {r.stderr.decode('utf-8', 'replace')[-400:]}")
                failures += 1
                continue
            cmd = [str(fc_dump), "mpd", str(f), "--json", str(got_json)]
            if not a.no_pixels:
                cmd += ["--png-dir", str(png_dir)]
            g = subprocess.run(cmd, capture_output=True)
            if g.returncode != 0:
                print(f"{f.name}: fc_dump failed ({g.returncode}): {g.stderr.decode('utf-8', 'replace')[-400:]}"
                      f"{g.stdout.decode('utf-8', 'replace')[-400:]}")
                failures += 1
                continue
            info = json.loads(g.stdout.decode("utf-8"))
            problems: list[str] = []
            if not (info["fully_known"] and info["known"] == info["size"] and info["unknown_bytes"] == 0
                    and info["span_gaps"] == 0 and info["span_overlap"] == 0):
                problems.append(f"coverage: {info}")
            ref = json.loads(ref_json.read_text(encoding="utf-8"))
            got = json.loads(got_json.read_text(encoding="utf-8"))
            diff(ref, got, "", problems)
            n_img = 0
            if ref_mod is not None and not problems:
                from PIL import Image
                data, tree, dec, cov = ref_mod.decode_file(str(f))
                pngs = sorted(png_dir.iterdir())
                with_dib = [im for im in dec.images if "dib" in im]
                if len(pngs) != len(with_dib):
                    problems.append(f"images: reference {len(with_dib)}, fc_dump wrote {len(pngs)}")
                else:
                    for png, im in zip(pngs, with_dib):
                        w, h, px = ref_mod.dib_rgba(data, im["dib"])
                        mine = Image.open(png).convert("RGBA")
                        if mine.size != (w, h) or mine.tobytes() != px:
                            problems.append(f"pixels differ: {png.name}")
                            if len(problems) > 10:
                                break
                        n_img += 1
            total_images += n_img
            status = "OK" if not problems else "DIFF"
            print(f"{f.name:24s} {status}  size {info['size']:9d} known {info['known']:9d} images {info['images']:4d}"
                  f" controls {info['controls']:5d}" + (f" pixels-checked {n_img}" if ref_mod else ""))
            for p in problems[:30]:
                print("    " + p)
            failures += bool(problems)
    print(f"mpd_parity: {len(files) - failures}/{len(files)} files identical"
          + (f", {total_images} images pixel-identical" if ref_mod else ""))
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
