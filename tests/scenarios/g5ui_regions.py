#!/usr/bin/env python3
"""G5UI: compare static regions of the g5ui_panels screenshots with the source .mpd files.

    python -I tests/scenarios/g5ui_regions.py --fc-dump build/win64/bin/Release/fc_dump.exe \
        --shots out/shots/g5ui_panels [--work out/g5ui]

The references come from fc_dump (the A5 decoder, CPU only, no renderer):
  * `fc_dump mpd X.mpd --composite`: the screen with every control at its file position
    (ShopBG, Shop, GameInUI);
  * `fc_dump mpd X.mpd --png-dir`: single images, for panels the composite cannot show because the
    file keeps them outside the 1024x768 canvas (the inventory pages and the keep-net are stored
    at x >= 1043 and moved on screen by FLGameInControl).

Each check names a region of a screenshot, the reference image and the place in it (the shop
frames are shown 4 px left of their file position: shows FlCBuyShop_Frame at
(0x207, 0xAE), the file has (523, 174)). Regions avoid text, icons and the parts the game draws
at runtime. Exit code 0 when every region is within its limits.

Since G3 the zone is drawn under the in-game UI (in the shop the zone is not drawn), so
only the reference pixels that are fully opaque are compared: the image's own alpha, or for a
composite the coverage of the images fc_dump reports as drawn ("drawn": control, image, x, y).
"""
from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path

import numpy as np
from PIL import Image

# (name, shot, (x, y, w, h) in the shot, reference, (rx, ry) in the reference, max rmse, max diff)
#   reference "composite:<File.mpd>" or "image:<File.mpd>:<image name>"
CHECKS = [
    # ShopBG.mpd background behind the shop (no control drawn there)
    ("shop background", "shop.png", (0, 60, 400, 540), "composite:ShopBG.mpd", (0, 60), 0.5, 2),
    # FlCShopMenu_Pannel at (0, 0): buy / sell shop buttons, exit (opaque interiors)
    ("shop menu buy button", "shop.png", (778, 40, 76, 60), "composite:Shop.mpd", (778, 40), 0.5, 2),
    ("shop menu sell button", "shop.png", (888, 40, 76, 60), "composite:Shop.mpd", (888, 40), 0.5, 2),
    ("shop menu exit", "shop.png", (935, 705, 50, 30), "composite:Shop.mpd", (935, 705), 0.5, 2),
    # FlCBuyShop_Frame: the page bar (Before / Next) and a BUY button, 4 px left of the file
    ("buy shop page bar", "shop.png", (541, 605, 420, 20), "composite:Shop.mpd", (545, 605), 0.5, 2),
    ("buy shop BUY button", "shop.png", (916, 289, 38, 16), "composite:Shop.mpd", (920, 289), 0.5, 2),
    # FlCBuyList_Frame (shown at its file position 0x172, 0x95): Buy All / Restore buttons
    ("buy list Buy All", "shop.png", (425, 490, 90, 55), "composite:Shop.mpd", (425, 490), 0.5, 2),
    ("buy list Restore", "shop.png", (425, 578, 90, 55), "composite:Shop.mpd", (425, 578), 0.5, 2),
    # FlCMainPannelBottom (0, 0x2CF = file position): the ping / cash shop buttons and the bar
    # (the inventory button keeps the Over state of its click: U1 hover rule, not compared)
    ("main panel shop buttons", "inventory.png", (676, 710, 160, 58), "composite:GameInUI.mpd", (676, 710), 0.5, 2),
    # below y=715: the fish viewer FlCRecentFishPannel (0x2082102, shown at 922,545 down to y=714 by
    # TakeChairReply through the HUD's port) overlaps the top of the button
    ("main panel net button", "inventory.png", (912, 715, 112, 53), "composite:GameInUI.mpd", (912, 715), 0.5, 2),
    # FlCInventory background, title area (shown at 0xEA, 0x106; image "inven cloth back")
    ("inventory title", "inventory.png", (234, 262, 170, 25), "image:GameInUI.mpd:inven cloth back", (0, 0), 0.5, 2),
    ("inventory left frame", "inventory.png", (234, 287, 8, 200), "image:GameInUI.mpd:inven cloth back", (0, 25), 0.5, 2),
    # FlCInventory_Prepare_Page background, title (same place)
    ("tackle page title", "inventory_tackle.png", (234, 262, 170, 25), "image:GameInUI.mpd:inven equip back", (0, 0), 0.5, 2),
    # FlCInvenFishNetPannel at (0x270, 0xCC): the "Net" title (image "net list")
    ("keep-net title", "keepnet.png", (624, 204, 60, 30), "image:GameInUI.mpd:net list", (0, 0), 0.5, 2),
    # the cash shop (LUI's port replaced the stub): menu (0, 0) and frame (0x20B, 0xAE; file 523,
    # 174). The menu's radio 4 is disabled (its Disable image is empty), so the menu is
    # compared at its exit button.
    ("cash shop menu", "cashshop.png", (935, 705, 50, 30), "composite:cashShop.mpd", (935, 705), 0.5, 2),
    ("cash shop frame bar", "cashshop.png", (700, 605, 250, 20), "composite:cashShop.mpd", (700, 605), 0.5, 2),
]


def sanitize(name: str) -> str:
    return "".join(c if (c.isalnum() or c in "-_.~()[]") else "_" for c in name)


class Refs:
    def __init__(self, fc_dump: str, work: Path):
        self.fc_dump = fc_dump
        self.work = work
        self.cache: dict[str, np.ndarray] = {}

    def _run(self, *args: str) -> None:
        r = subprocess.run([self.fc_dump, *args], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
        if r.returncode != 0:
            raise RuntimeError(f"fc_dump {' '.join(args)} failed: {r.stderr.strip()}")

    def image(self, mpd: str, name: str) -> Image.Image:
        d = self.work / f"png_{Path(mpd).stem}"
        if not d.exists():
            self._run("mpd", mpd, "--png-dir", str(d))
        want = "_" + sanitize(name) + ".png"
        hits = sorted(p for p in d.iterdir() if p.name.endswith(want) and p.name[:3].isdigit())
        if not hits:
            raise RuntimeError(f"{mpd}: no image named '{name}' in {d}")
        return Image.open(hits[0]).convert("RGBA")

    def get(self, ref: str) -> tuple[np.ndarray, np.ndarray]:
        """(RGB, opaque mask) of a reference."""
        if ref in self.cache:
            return self.cache[ref]
        kind, _, rest = ref.partition(":")
        if kind == "composite":
            out = self.work / f"composite_{Path(rest).stem}.png"
            r = subprocess.run([self.fc_dump, "mpd", rest, "--composite", str(out)], capture_output=True, text=True, encoding="utf-8", errors="replace")
            if r.returncode != 0:
                raise RuntimeError(f"fc_dump mpd {rest} --composite failed: {r.stderr.strip()}")
            img = Image.open(out).convert("RGB")
            # coverage of the drawn images: 1 - prod(1 - alpha)
            clear = np.ones((img.height, img.width), dtype=np.float64)
            for _control, name, x, y, _w, _h in json.loads(r.stdout).get("drawn", []):
                try:
                    a = np.asarray(self.image(rest, name), dtype=np.float64)[..., 3] / 255.0
                except RuntimeError:
                    continue
                x0, y0 = max(0, x), max(0, y)
                x1, y1 = min(img.width, x + a.shape[1]), min(img.height, y + a.shape[0])
                if x1 > x0 and y1 > y0:
                    clear[y0:y1, x0:x1] *= 1.0 - a[y0 - y:y1 - y, x0 - x:x1 - x]
            opaque = clear <= 0.0
        elif kind == "image":
            mpd, _, name = rest.partition(":")
            rgba = self.image(mpd, name)
            opaque = np.asarray(rgba, dtype=np.uint8)[..., 3] == 255
            img = rgba.convert("RGB")
        else:
            raise RuntimeError(f"bad reference '{ref}'")
        res = (np.asarray(img, dtype=np.int16), opaque)
        self.cache[ref] = res
        return res


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--fc-dump", required=True)
    ap.add_argument("--shots", required=True)
    ap.add_argument("--work", default="out/g5ui")
    args = ap.parse_args()
    work = Path(args.work)
    work.mkdir(parents=True, exist_ok=True)
    refs = Refs(str(Path(args.fc_dump).resolve()), work)
    failed = 0
    for name, shot, (x, y, w, h), ref, (rx, ry), max_rmse, max_diff in CHECKS:
        got = np.asarray(Image.open(Path(args.shots) / shot).convert("RGB"), dtype=np.int16)[y:y + h, x:x + w]
        rgb, opaque = refs.get(ref)
        r, keep = rgb[ry:ry + h, rx:rx + w], opaque[ry:ry + h, rx:rx + w]
        if got.shape != r.shape or not keep.any():
            print(f"FAIL {name}: region {got.shape} vs reference {r.shape}, {int(keep.sum())} opaque px")
            failed += 1
            continue
        d = np.abs(got - r)[keep]
        rmse = float(np.sqrt(np.mean(d.astype(np.float64) ** 2)))
        mx = int(d.max())
        ok = rmse <= max_rmse and mx <= max_diff
        failed += 0 if ok else 1
        print(f"{'ok  ' if ok else 'FAIL'} {name:28s} {shot:22s} rmse {rmse:7.4f} (<= {max_rmse})  max {mx:3d} (<= {max_diff})")
    print(f"g5ui_regions: {len(CHECKS) - failed}/{len(CHECKS)} regions match")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
