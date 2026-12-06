"""L11: compare the character info window and the fish album of tests/scenarios/l11_charinfo_album.fcs
with the ORIGINAL client's captures of the same steps (oracle run RE/oracle/runs/l11_album, the same
profile tests/scenarios/l11_album_profile.json, docs/hud.md "L11").

    python -I tests/scenarios/l11_oracle_check.py --shots <shots>/l11_charinfo_album \
        [--oracle-dir <repo>/../oracle] [--work <dir>]

Each window is compared inside its own rectangle (screen coordinates). The rectangles stop a few
pixels inside the panels' translucent rims, where the 3D zone behind shows through: the zone is not
the same in the two runs (our avatar has walked, fished and stood up; the original stood at the
spawn), so those pixels legitimately differ. Nothing inside the windows is masked: the texts, bars,
fish pictures and the Fish Data panel are compared as they are. With --work the side-by-side
images and the difference maps are written there.

Exit codes: 0 ok, 1 over a limit, 2 usage / missing shot, 77 the oracle captures are not there (skip).
"""
import argparse
import os
import sys
from pathlib import Path

try:
    import numpy as np
    from PIL import Image
except ImportError as exc:  # pragma: no cover
    print(f"l11_oracle_check: missing dependency ({exc})", file=sys.stderr)
    sys.exit(2)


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


CHARINFO = (230, 320, 449, 619)  # FlCCharacterInfo_Pannel at (0xDE, 0x138), 235 x 315, minus its rim
ALBUM = (222, 165, 836, 530)     # FLCFishAlbumFrame at (0xCB, 0x7C), 652 x 425, minus its rim
# shot, oracle capture, region, RMSE limit, differing-pixel limit (|d| summed over RGB > 0.15)
PAIRS = [
    ("l11_charinfo", "oracle_charinfo", CHARINFO, 0.02, 60),
    ("l11_charinfo_balloon", "oracle_charinfo_balloon", CHARINFO, 0.02, 60),
    ("l11_album_p1", "oracle_album_p1", ALBUM, 0.02, 120),
    ("l11_album_p2", "oracle_album_p2", ALBUM, 0.02, 120),
    ("l11_album_p3", "oracle_album_p3", ALBUM, 0.02, 120),
    ("l11_album_p11", "oracle_album_p11", ALBUM, 0.02, 120),
    ("l11_album_hover_caught", "oracle_album_hover_caught", ALBUM, 0.02, 120),
    ("l11_album_hover_uncaught", "oracle_album_hover_uncaught", ALBUM, 0.02, 120),
    ("l11_album_hover_lower", "oracle_album_hover_lower", ALBUM, 0.02, 120),
]


def load(p: Path) -> np.ndarray:
    return np.asarray(Image.open(p).convert("RGB"), dtype=np.float64) / 255.0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--shots", type=Path, required=True)
    ap.add_argument("--oracle-dir", type=Path, default=default_oracle_dir())
    ap.add_argument("--work", type=Path)
    a = ap.parse_args()
    if not all((a.oracle_dir / f"{o}.png").exists() for _, o, _, _, _ in PAIRS):
        print(f"l11_oracle_check: oracle captures missing in {a.oracle_dir} (skip)")
        return 77
    if a.work:
        a.work.mkdir(parents=True, exist_ok=True)
    bad = 0
    for shot, ref, (x0, y0, x1, y1), limit, px_limit in PAIRS:
        sp = a.shots / f"{shot}.png"
        if not sp.exists():
            print(f"l11_oracle_check: missing shot {sp}")
            return 2
        got = load(sp)[y0:y1, x0:x1]
        want = load(a.oracle_dir / f"{ref}.png")[y0:y1, x0:x1]
        rmse = float(np.sqrt(((got - want) ** 2).mean()))
        diff = np.abs(got - want).sum(axis=2) > 0.15
        n = int(diff.sum())
        ok = rmse <= limit and n <= px_limit
        print(f"l11_oracle_check: {shot:26s} vs {ref:28s} RMSE {rmse:.4f} (limit {limit}), "
              f"{n} px differ (limit {px_limit}) {'ok' if ok else 'OVER'}")
        bad += 0 if ok else 1
        if a.work:
            side = np.concatenate([got, want], axis=1)
            Image.fromarray((side * 255).astype(np.uint8)).save(a.work / f"{shot}_side.png")
            Image.fromarray((diff * 255).astype(np.uint8)).save(a.work / f"{shot}_diff.png")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
