#!/usr/bin/env python3
"""Compare a screenshot with a reference image.

    python -I tools/imgdiff.py --got out/shots/p0/p0_clear.png --ref-solid "#000000" --size 1024x768
    python -I tools/imgdiff.py --ref "$FC_REF_DIR/character_select.png" --got out/shots/x/x.png \
        --mask tests/masks/x.json --max-rmse 6

Metrics are computed on RGB (alpha ignored), over every pixel that no mask rectangle covers:
  rmse      root mean square of the per-channel differences (0..255)
  max_diff  largest single-channel difference (0..255)

Mask file (JSON): {"rects": [[x, y, w, h], ...]} or {"rects": [{"x":..,"y":..,"w":..,"h":..}, ...]}
(a bare list of rectangles also works). Masked pixels are ignored. An optional "only" list of
rectangles (same forms) restricts the comparison to those regions (everything outside them is
masked too), for references that match only in some static regions.
--keep-image PNG: only the pixels where that image is 255 (greyscale, or alpha) are compared, on top
of the mask (e.g. the opaque pixels of an MPD composite, tools/mpd_opaque.py).

--skip-missing-ref: a missing --ref file is a skip (exit 77, for CTest SKIP_RETURN_CODE) instead of
an error; for references that are not in the repo (the original client's screenshots, FC_REF_DIR).

Exit codes: 0 within thresholds, 1 over a threshold or size mismatch, 2 usage/file error, 77 skipped.
Needs Pillow and numpy.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

try:
    import numpy as np
    from PIL import Image
except ImportError as exc:  # pragma: no cover
    print(f"imgdiff: missing dependency ({exc}); run: python -m pip install --user pillow numpy",
          file=sys.stderr)
    sys.exit(2)


class UsageError(Exception):
    pass


def parse_color(text: str) -> tuple[int, int, int]:
    t = text.strip()
    if "," in t:
        parts = [int(p) for p in t.split(",")]
        if len(parts) != 3 or not all(0 <= p <= 255 for p in parts):
            raise UsageError(f"bad colour '{text}' (want R,G,B)")
        return parts[0], parts[1], parts[2]
    if t.startswith("#"):
        t = t[1:]
    if len(t) != 6:
        raise UsageError(f"bad colour '{text}' (want #RRGGBB or R,G,B)")
    v = int(t, 16)
    return (v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF


def parse_size(text: str) -> tuple[int, int]:
    try:
        w, h = text.lower().split("x")
        return int(w), int(h)
    except ValueError:
        raise UsageError(f"bad size '{text}' (want WxH)") from None


def load_rgb(path: Path) -> np.ndarray:
    if not path.is_file():
        raise UsageError(f"file not found: {path}")
    with Image.open(path) as im:
        return np.asarray(im.convert("RGB"), dtype=np.int16)


def _rect_list(rects) -> list[tuple[int, int, int, int]]:
    out = []
    for r in rects:
        if isinstance(r, dict):
            out.append((int(r["x"]), int(r["y"]), int(r["w"]), int(r["h"])))
        else:
            x, y, w, h = r
            out.append((int(x), int(y), int(w), int(h)))
    return out


def load_mask_rects(path: Path) -> list[tuple[int, int, int, int]]:
    data = json.loads(path.read_text(encoding="utf-8"))
    return _rect_list(data.get("rects", []) if isinstance(data, dict) else data)


def load_mask_only(path: Path) -> list[tuple[int, int, int, int]] | None:
    data = json.loads(path.read_text(encoding="utf-8"))
    if isinstance(data, dict) and "only" in data:
        return _rect_list(data["only"])
    return None


def compare(ref: np.ndarray, got: np.ndarray, rects: list[tuple[int, int, int, int]],
            only: list[tuple[int, int, int, int]] | None = None, keep_image: np.ndarray | None = None) -> dict:
    h, w = ref.shape[:2]
    keep = np.ones((h, w), dtype=bool) if keep_image is None else keep_image.copy()
    if only is not None:
        only_keep = np.zeros((h, w), dtype=bool)
        for x, y, rw, rh in only:
            only_keep[max(0, y):max(0, y + rh), max(0, x):max(0, x + rw)] = True
        keep &= only_keep
    for x, y, rw, rh in rects:
        keep[max(0, y):max(0, y + rh), max(0, x):max(0, x + rw)] = False
    diff = np.abs(ref - got)[keep]  # (N, 3)
    n = int(keep.sum())
    if n == 0:
        return {"pixels": 0, "masked": h * w, "rmse": 0.0, "max_diff": 0, "differing_pixels": 0}
    rmse = float(np.sqrt(np.mean(diff.astype(np.float64) ** 2)))
    return {
        "pixels": n,
        "masked": h * w - n,
        "rmse": rmse,
        "max_diff": int(diff.max()),
        "differing_pixels": int(np.count_nonzero(diff.max(axis=1))),
    }


def run(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    src = ap.add_mutually_exclusive_group()
    src.add_argument("--ref", type=Path, help="reference image")
    src.add_argument("--ref-solid", help="reference is a solid colour (#RRGGBB or R,G,B), same size as --got")
    ap.add_argument("--skip-missing-ref", action="store_true",
                    help="exit 77 (skipped) when the --ref file does not exist")
    ap.add_argument("--got", type=Path, help="image under test")
    ap.add_argument("--mask", type=Path, help="JSON file of rectangles to ignore")
    ap.add_argument("--keep-image", type=Path, help="compare only where this image is 255 (grey or alpha)")
    ap.add_argument("--size", help="required size of --got, e.g. 1024x768")
    ap.add_argument("--max-rmse", type=float, default=0.0, help="max allowed RMSE (default 0)")
    ap.add_argument("--max-diff", type=int, default=None, help="max allowed single-channel difference")
    ap.add_argument("--write-diff", type=Path, help="write a difference image (PNG) here")
    ap.add_argument("--self-test", action="store_true", help="run built-in checks and exit")
    args = ap.parse_args(argv)

    if args.self_test:
        return self_test()
    if args.got is None or (args.ref is None and args.ref_solid is None):
        raise UsageError("need --got and one of --ref / --ref-solid")
    if args.skip_missing_ref and args.ref is not None and not args.ref.is_file():
        print(f"imgdiff: SKIPPED: reference image not found: {args.ref} "
              "(private reference data, not in the repo; set FC_REF_DIR)")
        return 77

    got = load_rgb(args.got)
    gh, gw = got.shape[:2]
    failures = []
    if args.size:
        want_w, want_h = parse_size(args.size)
        if (gw, gh) != (want_w, want_h):
            failures.append(f"size {gw}x{gh} != required {want_w}x{want_h}")

    if args.ref_solid is not None:
        ref = np.empty_like(got)
        ref[:, :] = parse_color(args.ref_solid)
        ref_name = f"solid {args.ref_solid}"
    else:
        ref = load_rgb(args.ref)
        ref_name = str(args.ref)
    rh, rw = ref.shape[:2]
    if (rw, rh) != (gw, gh):
        print(f"imgdiff: FAIL size mismatch: ref {rw}x{rh} vs got {gw}x{gh}")
        return 1

    rects = load_mask_rects(args.mask) if args.mask else []
    only = load_mask_only(args.mask) if args.mask else None
    keep_image = None
    if args.keep_image:
        if not args.keep_image.is_file():
            raise UsageError(f"file not found: {args.keep_image}")
        with Image.open(args.keep_image) as im:
            k = np.asarray(im.getchannel("A") if "A" in im.getbands() else im.convert("L"))
        if k.shape != (rh, rw):
            raise UsageError(f"--keep-image size {k.shape[1]}x{k.shape[0]} != {rw}x{rh}")
        keep_image = k == 255
    m = compare(ref, got, rects, only, keep_image)
    print(f"imgdiff: ref={ref_name} got={args.got} size={gw}x{gh} pixels={m['pixels']} "
          f"masked={m['masked']} rmse={m['rmse']:.4f} max_diff={m['max_diff']} "
          f"differing_pixels={m['differing_pixels']}")

    if args.write_diff:
        d = np.abs(ref - got).astype(np.uint8)
        args.write_diff.parent.mkdir(parents=True, exist_ok=True)
        Image.fromarray(d, "RGB").save(args.write_diff)

    if m["rmse"] > args.max_rmse:
        failures.append(f"rmse {m['rmse']:.4f} > {args.max_rmse}")
    if args.max_diff is not None and m["max_diff"] > args.max_diff:
        failures.append(f"max_diff {m['max_diff']} > {args.max_diff}")
    if failures:
        print("imgdiff: FAIL " + "; ".join(failures))
        return 1
    print("imgdiff: PASS")
    return 0


def self_test() -> int:
    a = np.zeros((4, 6, 3), dtype=np.int16)
    b = a.copy()
    assert compare(a, b, [])["rmse"] == 0.0
    b[1, 2] = (30, 0, 0)
    m = compare(a, b, [])
    assert m["max_diff"] == 30 and m["differing_pixels"] == 1, m
    expected = (30 * 30 / (4 * 6 * 3)) ** 0.5
    assert abs(m["rmse"] - expected) < 1e-9, m
    m = compare(a, b, [(2, 1, 1, 1)])
    assert m["rmse"] == 0.0 and m["masked"] == 1, m
    m = compare(a, b, [], only=[(0, 0, 2, 4)])
    assert m["rmse"] == 0.0 and m["pixels"] == 8, m
    k = np.ones((4, 6), dtype=bool)
    k[1, 2] = False
    m = compare(a, b, [], keep_image=k)
    assert m["rmse"] == 0.0 and m["pixels"] == 23, m
    assert parse_color("#FF8000") == (255, 128, 0)
    assert parse_color("1,2,3") == (1, 2, 3)
    assert parse_size("1024x768") == (1024, 768)
    print("imgdiff self-test: PASS")
    return 0


def main() -> int:
    try:
        return run(sys.argv[1:])
    except UsageError as exc:
        print(f"imgdiff: error: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
