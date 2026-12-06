"""FIX4 hardware run: a level-1 character fights with the DEFAULT keyboard reel, driven by REAL OS
input (SendInput), at the frame rate play.bat gives (no --vsync, no --fixed-dt: vsync 1 on the
real GPU). Measures the fight length from the client's and the world's log lines (A-FIX4-04).

usage: python -I tests/scenarios/fix4_hw_fight.py <repo root> <out dir> [fights]
(not in ctest: it takes the real mouse and keyboard; nothing else may use them while it runs)

The player is like a person: it watches the blinking key hint over the arrow key that hits the
fish's side (FlCFightingContol lights 0x21 / 0x22, shown below level 31) on the screen
and holds that key; it strikes with Space inside the cork's strike window (the bite clip named in
the log, the window table). Rules: the shipped ones, clock pinned to 12:00
(out/fix4_hw/rules_noon.json, the cork is hidden at night).
"""
import ctypes
import re
import subprocess
import sys
import time
from pathlib import Path

WT = Path(sys.argv[1])
OUT = Path(sys.argv[2])
FIGHTS = int(sys.argv[3]) if len(sys.argv) > 3 else 3
sys.path.insert(0, str(WT / "tools" / "fc_worldd"))
import oracle_client as oc  # noqa: E402  (input + capture helpers)
from PIL import Image, ImageChops, ImageGrab, ImageStat  # noqa: E402

EXE = WT / "build" / "win64" / "bin" / "Release" / "FishingChamp.exe"
PROFILE = OUT / "profile"
LOG = PROFILE / "Log.txt"
SHOTS = OUT / "shots"
RULES = OUT / "rules_noon.json"
user32 = ctypes.WinDLL("user32", use_last_error=True)

# fl_objects/fishing/fishing_tables.h kStrikeWindow, index (a * 3 + b) * 7 + c, frames.
WINDOWS = [
    (1128792064, 1112539136), (1117782016, 1123287040), (1123287040, 1112014848), (1, 2), (3, 4),
    (5, 6), (7, 8), (3, 9), (-1, -1), (-1, -1), (-1, -1), (-1, -1), (-1, -1), (-1, -1), (-1, -1),
    (-1, -1), (-1, -1), (-1, -1), (-1, -1), (-1, -1), (-1, -1), (-1, -1), (-1, -1), (-1, -1),
    (-1, -1), (-1, -1), (-1, -1), (-1, -1), (-1, -1), (15, 29), (27, 57), (38, 82), (45, 105),
    (31, 75), (35, 65), (45, 59), (35, 60), (-1, -1), (-1, -1), (-1, -1), (-1, -1), (-1, -1),
    (-1, -1), (16, 46), (-1, -1), (-1, -1), (-1, -1), (-1, -1), (-1, -1), (-1, -1), (10, 24),
    (14, 44), (19, 63), (19, 79), (17, 61), (15, 45), (13, 27), (30, 55), (-1, -1), (-1, -1),
    (-1, -1), (-1, -1), (-1, -1), (-1, -1), (30, 60), (-1, -1), (-1, -1), (-1, -1), (-1, -1),
    (-1, -1), (-1, -1), (10, 24), (14, 44), (19, 63), (19, 79), (17, 61), (15, 45), (13, 27),
    (30, 55), (-1, -1), (-1, -1), (-1, -1), (-1, -1), (-1, -1), (-1, -1), (30, 60), (-1, -1),
    (-1, -1), (-1, -1), (-1, -1), (-1, -1), (-1, -1)]

# GameInUI.mpd: FlCFightingContol at (11, 20); its "light" statics 0x21 (over the LEFT key, side 1)
# and 0x22 (over the RIGHT key, side 0) at (376, 476) and (584, 476), 51 x 51.
LIGHT_LEFT = (11 + 376, 20 + 476, 51, 51)
LIGHT_RIGHT = (11 + 584, 20 + 476, 51, 51)
LIGHT_GREEN_PIXELS = 150  # the frame has ~890 opaque pixels


def log_lines():
    if not LOG.exists():
        return []
    return LOG.read_bytes().decode("utf-8", errors="replace").splitlines()


def count(text):
    return sum(1 for line in log_lines() if text in line)


def wait_count(text, n, timeout=30.0):
    t0 = time.time()
    while time.time() - t0 < timeout:
        if count(text) >= n:
            print(f"  ok: {text!r} x{n}")
            return
        time.sleep(0.05)
    raise SystemExit(f"FAILED: waited {timeout}s for {text!r} x{n} (have {count(text)})")


def window(pid):
    for hwnd, wpid, _name in oc.windows_titled(oc.WINDOW_TITLE):
        if wpid == pid and user32.IsWindowVisible(hwnd):
            return hwnd
    return None


def key_event(name, up):
    vk = oc.VK[name]
    scan = user32.MapVirtualKeyW(vk, 0)
    ext = oc.KEYEVENTF_EXTENDEDKEY if vk in oc.EXTENDED else 0
    i = oc.INPUT(type=oc.INPUT_KEYBOARD)
    i.u.ki = oc.KEYBDINPUT(vk, scan, ext | (oc.KEYEVENTF_KEYUP if up else 0), 0, 0)
    oc._send(i)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    others = [(h, p) for h, p, _n in oc.windows_titled(oc.WINDOW_TITLE) if user32.IsWindowVisible(h)]
    if others:
        raise SystemExit(f"POSTPONED: a visible FishingChamp window is open {others} (the user may be playing)")
    RULES.write_text('{"$extends": "builtin", "_about": "FIX4 hardware run: the shipped rules, clock 12:00.", '
                     '"time": {"mode": "fixed", "hour": 12, "minute": 0}}\n', encoding="utf-8")
    proc = subprocess.Popen([str(EXE), "--profile-dir", str(PROFILE), "--seed", "1", "--no-bots", "--multi-instance",
                             "--rules", str(RULES), "--perf-log", "5"])
    held = [None]
    try:
        hwnd = None
        for _ in range(300):
            hwnd = window(proc.pid)
            if hwnd:
                break
            time.sleep(0.1)
        if not hwnd:
            raise SystemExit("FAILED: no window")
        cx, cy, w, h = oc.client_rect(hwnd)
        print(f"window {hwnd:#x} client {w}x{h} at ({cx}, {cy})")
        sx, sy = w / 1024.0, h / 768.0
        cur = [512, 384]

        def glide(x, y, steps=12):
            x0, y0 = cur
            for k in range(1, steps + 1):
                oc.move_to(hwnd, round((x0 + (x - x0) * k / steps) * sx), round((y0 + (y - y0) * k / steps) * sy))
                time.sleep(0.015)
            cur[0], cur[1] = x, y

        def click(x, y, settle=0.6):
            oc.foreground(hwnd)
            glide(x, y)
            oc.click(hwnd, round(x * sx), round(y * sy))
            time.sleep(settle)

        def shot(name):
            oc.shot(hwnd, SHOTS / f"{name}.png", True)

        def hold(name):
            if held[0] == name:
                return
            if held[0]:
                key_event(held[0], True)
            if name:
                key_event(name, False)
            held[0] = name

        print("front screens: The Sanctuary, create Tester (level 1), channel 1")
        wait_count("Receive GS Key", 1, 60)
        time.sleep(1.5)
        click(225, 314)                      # The Sanctuary
        wait_count("CharCreBG.mpd Load OK!!", 1)
        time.sleep(1.0)
        click(167, 247)                      # Cory
        click(411, 582)                      # Create Character
        time.sleep(0.5)
        click(744, 435)                      # the name edit box
        for ch in "Tester":
            oc.type_text(hwnd, ch)
            time.sleep(0.15)
        click(682, 480)                      # OK
        wait_count("[world] character created: 'Tester'", 1)
        click(512, 439)                      # "Character created." OK
        click(170, 728)                      # EXIT -> select screen
        click(160, 172)                      # slot 1
        time.sleep(0.5)
        click(628, 447)                      # channel 1
        wait_count("Begin StateMainGame OK!", 1, 30)
        time.sleep(4.0)
        shot("zone_enter")
        click(600, 660)                      # walk towards the deck (g3_walk_sit_sanctuary.fcs)
        time.sleep(3.0)                      # (MoveReq has no [net] log line)
        shot("walked")
        click(440, 686)                      # chair 1 (the scenario's `chair 1` after the same walk)
        wait_count("[net] C->S TakeChairReq", 1, 10)
        wait_count("[net] S->C FishingReadyNotify", 1, 20)
        time.sleep(3.0)
        shot("seated")

        results = []
        for fight in range(FIGHTS):
            print(f"fight {fight + 1}: cast")
            n_bite = count("[net] S->C BiteFishNotify")
            n_fin = count("Fight: FightingFinishReq result")
            n_cork = count("Cork Ani: Cork_")
            n_strike = count("[net] C->S StrikeFishTrade")
            n_reply = count("[net] S->C StrikeFishReply")
            n_panel = count("UI message 0x2082134 (2, 0x0, 0)")
            glide(500, 300)
            time.sleep(1.0)
            click(587, 300, 0.2)             # left button up = cast
            wait_count("[net] S->C BiteFishNotify", n_bite + 1, 60)
            # Strike: wait for the BITE clip (Cork_abc, a != 0) and press Space in its window.
            t_end = time.time() + 40
            struck = False
            seen = n_cork
            while time.time() < t_end and not struck:
                lines = [ln for ln in log_lines() if "Cork Ani: Cork_" in ln]
                for ln in lines[seen:]:
                    seen += 1
                    m = re.search(r"Cork Ani: Cork_(\d)(\d)(\d)", ln)
                    if not m or m.group(1) == "0":
                        continue                 # a nibble
                    a, b, c = int(m.group(1)), int(m.group(2)), int(m.group(3))
                    lo, hi = WINDOWS[(a * 3 + b) * 7 + c]
                    t_press = (lo + hi) / 2 / 30.0
                    print(f"  bite clip Cork_{a}{b}{c}: window {lo}..{hi} frames, Space at +{t_press:.2f} s")
                    time.sleep(max(0.0, t_press - 0.05))
                    oc.key(hwnd, "SPACE", 40)
                    struck = True
                    break
                time.sleep(0.01)
            if not struck:
                raise SystemExit("FAILED: no bite clip in the log")
            wait_count("[net] C->S StrikeFishTrade", n_strike + 1, 10)
            if count("[net] S->C StrikeFishReply") <= n_reply:
                time.sleep(1.0)
                if count("[net] S->C StrikeFishReply") <= n_reply:
                    print("  strike missed; casting again")
                    time.sleep(4.0)
                    continue
            wait_count("UI message 0x2082134 (2, 0x0, 0)", n_panel + 1, 15)  # S6 begin: the fight panel
            print("  fight: holding the key the blinking hint shows")
            shot(f"fight{fight + 1}_start")
            t0 = time.time()
            switches = 0
            last_on = {"LEFT": 0.0, "RIGHT": 0.0}
            trace = open(OUT / f"fight{fight + 1}_lights.csv", "w", encoding="utf-8")
            trace.write("t,left_green_px,right_green_px,held\n")
            shot_done = False
            while count("Fight: FightingFinishReq result") <= n_fin:
                if time.time() - t0 > 240:
                    hold(None)
                    raise SystemExit("FAILED: no finish after 240 s")
                means = {}
                now = time.time()
                # One grab over both keys (a grab costs ~0.1 s; two per sample halved the rate).
                gx0, gy0 = LIGHT_LEFT[0], LIGHT_LEFT[1]
                gx1, gy1 = LIGHT_RIGHT[0] + LIGHT_RIGHT[2], LIGHT_RIGHT[1] + LIGHT_RIGHT[3]
                both = ImageGrab.grab(bbox=(cx + round(gx0 * sx), cy + round(gy0 * sy), cx + round(gx1 * sx),
                                            cy + round(gy1 * sy)), all_screens=True).convert("RGB")
                for name, (x, y, rw, rh) in (("LEFT", LIGHT_LEFT), ("RIGHT", LIGHT_RIGHT)):
                    img = both.crop((round((x - gx0) * sx), round((y - gy0) * sy), round((x - gx0 + rw) * sx),
                                     round((y - gy0 + rh) * sy)))
                    # The light (GameInUI.mpd image "gggggg") is a pure green (0, 255, 0) frame
                    # around the key: count its pixels (the water, the sand and the yellow combo ring
                    # are not pure green; a brightness test was fooled by them in runs 6-7).
                    r, g, b = img.split()
                    green = Image.eval(g, lambda v: 255 if v > 200 else 0)
                    not_red = Image.eval(r, lambda v: 255 if v < 110 else 0)
                    not_blue = Image.eval(b, lambda v: 255 if v < 110 else 0)
                    mask = ImageChops.multiply(ImageChops.multiply(green, not_red), not_blue)
                    means[name] = ImageStat.Stat(mask).sum[0] / 255.0  # green pixels
                    if means[name] > LIGHT_GREEN_PIXELS:
                        last_on[name] = now
                # A person follows the light that blinked last (it blinks every 0.233 s).
                want = held[0]
                if last_on["LEFT"] or last_on["RIGHT"]:
                    want = "LEFT" if last_on["LEFT"] >= last_on["RIGHT"] else "RIGHT"
                if want != held[0]:
                    switches += 1
                hold(want)
                trace.write(f"{time.time() - t0:.3f},{means['LEFT']:.1f},{means['RIGHT']:.1f},{held[0]}\n")
                if not shot_done and time.time() - t0 > 4.0:
                    oc.shot(hwnd, SHOTS / f"fight{fight + 1}_reeling.png", True)
                    shot_done = True
                time.sleep(0.02)
            trace.close()
            hold(None)
            line = [ln for ln in log_lines() if "Fight: FightingFinishReq result" in ln][-1]
            wline = [ln for ln in log_lines() if "[world] fight finished" in ln]
            print("  " + line)
            if wline:
                print("  " + wline[-1])
            results.append((line, wline[-1] if wline else "", switches))
            shot(f"fight{fight + 1}_end")
            time.sleep(6.0)
            click(512, 400, 1.0)             # leave S8 (the lift clips wait for a click)
            wait_count("[net] S->C FishingReadyNotify", fight + 2, 30)
            time.sleep(3.0)

        perf = [ln for ln in log_lines() if "[perf]" in ln]
        print("frame-time lines:")
        for ln in perf[-4:]:
            print("  " + ln)
        print("RESULTS")
        for line, wline, sw in results:
            print(f"  {line}\n    {wline}\n    key switches {sw}")
    finally:
        try:
            hold(None)
        except Exception:
            pass
        if proc.poll() is None:
            proc.kill()


if __name__ == "__main__":
    main()
