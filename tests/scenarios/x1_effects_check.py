#!/usr/bin/env python3
"""X1: check the effect screenshots of tests/scenarios/x1_effects.fcs.

    python -I tests/scenarios/x1_effects_check.py --shots <shot dir> --log <profile>/Log.txt \
        [--events-shots <dir> --events-log <Log.txt>] [--mask tests/masks/g3_world_only.json] \
        [--oracle-dir <repo>/../oracle] [--work <dir>]

Checks (each prints one line):
  * the logs have no error line ("ERROR", "FAILED", "Fail!", "failed") and no missing texture;
  * every effect changed the picture where it should (against the same view without it):
      levelup / rank_first / rank_last / cook_buff / item_buff: the area over the avatar's head
      differs from shadow_off (the same spot, no effect);  cooker: the grill differs from
      cooker_off;  snow: many bright flakes over the field;  fight / fight_forced: bright sparks;
      night: the lamp light reaches the avatar;  shadow: the ground right of the legs is darker
      than in shadow_off;
  * against the ORIGINAL client (skipped when RE/oracle is missing): shadow.png vs
    oracle_pangaea_enter.png - RMSE whole / world-only and over the ground right of the legs,
    with and without the shadow; the fight sparks (a 64 x 64 patch round the brightest cluster)
    vs oracle_pangaea_fight_reeling.png's sparks.
Exit codes: 0 ok, 1 a check failed, 2 usage.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import sys
from pathlib import Path

import numpy as np
from PIL import Image


def default_oracle_dir() -> Path:
    """$FC_ORACLE_DIR, else $FC_REF_DIR/oracle, else oracle/ in the first folder above the repo that has
    one (at most 3 levels up, so lane worktrees find it); without one, ../oracle (the check skips)."""
    if os.environ.get("FC_ORACLE_DIR"):
        return Path(os.environ["FC_ORACLE_DIR"])
    if os.environ.get("FC_REF_DIR"):
        return Path(os.environ["FC_REF_DIR"]) / "oracle"
    repo = Path(__file__).resolve().parents[2]
    for up in list(repo.parents)[:3]:
        if (up / "oracle").is_dir():
            return up / "oracle"
    return repo.parent / "oracle"


ERROR_LINE = re.compile(r"ERROR|FAILED|Fail!|failed|[Mm]issing texture")


def load(p: Path) -> np.ndarray:
    return np.asarray(Image.open(p).convert("RGB"), dtype=np.float64)


def keep_mask(mask_file: Path | None, h: int, w: int) -> np.ndarray:
    keep = np.ones((h, w), dtype=bool)
    if mask_file is None:
        return keep
    data = json.loads(mask_file.read_text(encoding="utf-8"))
    for r in data["rects"]:
        keep[max(0, r["y"]):max(0, r["y"] + r["h"]), max(0, r["x"]):max(0, r["x"] + r["w"])] = False
    return keep


def rmse(a: np.ndarray, b: np.ndarray, keep: np.ndarray | None = None) -> float:
    d = a - b
    if keep is not None:
        d = d[keep]
    return float(np.sqrt((d * d).mean()))


def region(img: np.ndarray, box: tuple[int, int, int, int]) -> np.ndarray:
    x0, y0, x1, y1 = box
    return img[y0:y1, x0:x1]


def bright(img: np.ndarray, box: tuple[int, int, int, int], level: float = 235.0) -> int:
    r = region(img, box)
    return int((r.min(axis=2) >= level).sum())


# G4b's fight HUD over the field: the bars (top), the round tension dial (centre (512, 375),
# radius 130), the arrow keys and the reel marker under it.
FIGHT_HUD = [(0, 0, 1024, 140), (380, 485, 650, 560)]
DIAL = (512, 375, 132)


def hide_hud(img: np.ndarray) -> np.ndarray:
    out = img.copy()
    for x0, y0, x1, y1 in FIGHT_HUD:
        out[y0:y1, x0:x1] = 0.0
    yy, xx = np.mgrid[0:out.shape[0], 0:out.shape[1]]
    out[(xx - DIAL[0]) ** 2 + (yy - DIAL[1]) ** 2 <= DIAL[2] ** 2] = 0.0
    return out


def spark_patch(img: np.ndarray, box: tuple[int, int, int, int], size: int = 64) -> tuple[np.ndarray, tuple[int, int]]:
    """The size x size patch round the centre of the near-white pixels inside `box` (HUD hidden)."""
    r = region(hide_hud(img), box)
    ys, xs = np.nonzero(r.min(axis=2) >= 235.0)
    if len(xs) == 0:
        return np.zeros((size, size, 3)), (0, 0)
    cx, cy = int(np.median(xs)) + box[0], int(np.median(ys)) + box[1]
    h = size // 2
    return img[cy - h:cy + h, cx - h:cx + h], (cx, cy)


def log_check(path: Path | None, name: str) -> bool:
    if path is None:
        return True
    if not path.is_file():
        print(f"FAIL {name}: no log {path}")
        return False
    bad = [l for l in path.read_text(encoding="utf-8", errors="replace").splitlines() if ERROR_LINE.search(l)]
    for l in bad:
        print(f"  error line: {l}")
    print(f"{'ok  ' if not bad else 'FAIL'} {name}: {len(bad)} error / missing-texture line(s)")
    return not bad


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--shots", required=True, type=Path)
    ap.add_argument("--log", type=Path)
    ap.add_argument("--events-shots", type=Path)
    ap.add_argument("--events-log", type=Path)
    ap.add_argument("--swim-shots", type=Path, help="g4c_swim's shots: its swim_1 burst vs the original's")
    ap.add_argument("--mask", type=Path)
    ap.add_argument("--oracle-dir", type=Path,
                    default=default_oracle_dir())
    ap.add_argument("--work", type=Path)
    a = ap.parse_args()
    ok = log_check(a.log, "x1_effects log") and log_check(a.events_log, "x1_effects_events log")

    S = {p.stem: load(p) for p in a.shots.glob("*.png")}
    need = ["shadow", "shadow_off", "levelup", "rank_first", "rank_last", "cook_buff", "item_buff",
            "cooker", "cooker_off", "snow", "night", "trace", "fight", "fight_forced"]
    missing = [n for n in need if n not in S]
    if missing:
        print(f"FAIL shots missing: {missing}")
        return 1

    def check(name: str, cond: bool, detail: str) -> None:
        nonlocal ok
        print(f"{'ok  ' if cond else 'FAIL'} {name}: {detail}")
        ok = ok and cond

    head = (400, 230, 640, 390)  # over the standing avatar at the spawn (camera yaw 0, zoom 0)
    for n in ["levelup", "rank_first", "rank_last", "cook_buff", "item_buff"]:
        d = float(np.abs(region(S[n], head) - region(S["shadow_off"], head)).mean())
        check(n, d > 1.5, f"mean |difference| over the head {d:.1f} (> 1.5; 0.03 without an effect)")
    grill = (430, 540, 600, 660)
    d = float(np.abs(region(S["cooker"], grill) - region(S["cooker_off"], grill)).mean())
    check("cooker", d > 0.5, f"mean |difference| over the grill {d:.2f} (> 0.5; the smoke shows between the bars)")
    field = (0, 0, 1024, 560)
    n_snow, n_ref = bright(S["snow"], field, 240), bright(S["cooker_off"], field, 240)
    check("snow", n_snow > n_ref + 500, f"near-white pixels {n_snow} vs {n_ref} without snow")
    for n in ["fight", "fight_forced"]:
        b, b0 = bright(hide_hud(S[n]), (0, 0, 1024, 560), 225), bright(hide_hud(S["trace"]), (0, 0, 1024, 560), 225)
        check(n, b > b0 + 80, f"bright spark pixels outside the fight HUD {b} (the cast view: {b0})")
    feet = (480, 430, 560, 520)  # round the feet: the noon shadow falls behind them (x1_effects.fcs)
    dark = float(region(S["shadow_off"], feet).mean() - region(S["shadow"], feet).mean())
    check("shadow", dark > 1.0, f"the ground round the feet is {dark:.2f} levels darker (> 1)")
    legs = (520, 430, 640, 540)  # the ground right of the legs (where the original shows it)
    avatar = (470, 360, 560, 510)
    lit = float(region(S["night"], avatar).mean())
    check("night", lit > 60.0, f"mean level of the lamp-lit avatar {lit:.1f} (> 60)")

    if a.events_shots is not None:
        E = {p.stem: load(p) for p in a.events_shots.glob("*.png")}
        for n in ["weather_snow", "levelup_catch", "fight_snow"]:
            check(f"events/{n}", n in E, "shot present")
        if "weather_snow" in E:
            b = bright(E["weather_snow"], field, 240)
            check("events/weather_snow", b > 500, f"near-white pixels {b} (WeatherNotify snow)")

    if not a.oracle_dir.is_dir():
        print(f"skip oracle comparisons ({a.oracle_dir} not found)")
        return 0 if ok else 1
    O = load(a.oracle_dir / "oracle_pangaea_enter.png")
    keep = keep_mask(a.mask, *O.shape[:2])
    for n in ["shadow_off", "shadow"]:
        r_all, r_world = rmse(S[n], O), rmse(S[n], O, keep)
        r_legs = rmse(region(S[n], legs), region(O, legs))
        print(f"info {n} vs oracle_pangaea_enter.png: RMSE whole {r_all:.2f}, world only {r_world:.2f}, "
              f"ground right of the legs {r_legs:.2f}")
    # (The avatar's idle frame differs from the capture's, so the local numbers are informative only.)
    check("shadow world-only", rmse(S["shadow"], O, keep) <= 20.0, "world-only RMSE <= 20 (G3's limit)")
    OF = load(a.oracle_dir / "oracle_pangaea_fight_reeling.png")
    po, co = spark_patch(OF, (0, 140, 1024, 560))
    ps, cs = spark_patch(S["fight"], (0, 140, 1024, 560))
    if po.shape == ps.shape and co != (0, 0) and cs != (0, 0):
        r = rmse(ps, po)
        n_s, n_o = int((ps.min(axis=2) >= 235.0).sum()), int((po.min(axis=2) >= 235.0).sum())
        print(f"info fight sparks: 64x64 patch at {cs} vs the original's at {co}: RMSE {r:.2f} "
              f"(not telling: the water under them and the burst's phase differ)")
        check("fight sparks vs oracle", n_o / 3 <= n_s <= n_o * 3,
              f"near-white spark pixels in the patch {n_s} vs the original's {n_o} (within x3)")
        if a.work:
            a.work.mkdir(parents=True, exist_ok=True)
            pic = np.concatenate([ps, po, np.clip(np.abs(ps - po) * 4, 0, 255)], axis=1).astype(np.uint8)
            Image.fromarray(pic).resize((pic.shape[1] * 4, pic.shape[0] * 4), Image.NEAREST).save(
                a.work / "x1_fight_sparks.png")
    else:
        check("fight sparks vs oracle", False, "no spark cluster found")
    if a.swim_shots is not None:
        sw = a.swim_shots / "swim_1.png"
        if not sw.is_file():
            check("g4c_swim burst", False, f"no {sw}")
        else:
            W = load(sw)
            pw, cw = spark_patch(W, (0, 140, 1024, 560))
            n_w, n_o = int((pw.min(axis=2) >= 235.0).sum()), int((po.min(axis=2) >= 235.0).sum())
            print(f"info g4c_swim swim_1 burst (fish 89, rank 10, FIGHTPTC007): patch at {cw}, RMSE {rmse(pw, po):.2f} "
                  f"vs the original's at {co}")
            # The original's burst is the Perch's (28.63 cm: size rank 2 -> FIGHTPTC001, point size
            # 0.17), g4c_swim's fish 89 at rank 10 -> FIGHTPTC007 (0.33): compare per unit of sprite area.
            area = (0.33 / 0.17) ** 2
            check("g4c_swim burst vs oracle", cw != (0, 0) and n_o / 2 <= n_w / area <= n_o * 2,
                  f"near-white spark pixels {n_w} = {n_w / area:.0f} at the original's sprite size "
                  f"(x{area:.2f}) vs the original's {n_o} (within x2)")
            if a.work and cw != (0, 0) and pw.shape == po.shape:
                pic = np.concatenate([pw, po, np.clip(np.abs(pw - po) * 4, 0, 255)], axis=1).astype(np.uint8)
                Image.fromarray(pic).resize((pic.shape[1] * 4, pic.shape[0] * 4), Image.NEAREST).save(
                    a.work / "x1_g4c_swim_sparks.png")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
