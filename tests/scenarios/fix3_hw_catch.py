"""FIX3 hardware run: a REAL catch in the rewrite on the GPU in a normal window, bots ON, driven by real
OS mouse and keyboard input (SendInput), like the user's session (The Sanctuary seat 1, keyboard reel).

usage: python -I tests/scenarios/fix3_hw_catch.py <repo root> <out dir>   (not in ctest: it takes the real
mouse and keyboard; nothing else may use them while it runs; no visible "FishingChamp" window may be open)

Checks, each by the log line that proves it:
  EQUIP and NET open (and close) by real clicks in S2 seated idle, S3 cork floating, S6 fight,
  S8 catch pose, and after standing up; the catch effect (EFFECT 0x0C), the fish model lifted and the
  rod hidden, the Fish viewer entry -> the fish card, the fish manual over the card's picture.
Screenshots (LOOK at them): hw_s2_net, hw_s3_net, hw_s6_net, hw_catch_pose_*, hw_s8_net, hw_s8_equip,
hw_fish_info, hw_fish_menu, hw_standing_net.
"""
import ctypes
import subprocess
import sys
import time
from pathlib import Path

import numpy as np
from PIL import ImageGrab

WT = Path(sys.argv[1])
OUT = Path(sys.argv[2])
sys.path.insert(0, str(WT / "tools" / "fc_worldd"))
import oracle_client as oc  # noqa: E402  (input + capture helpers)

EXE = WT / "build" / "win64" / "bin" / "Release" / "FishingChamp.exe"
RULES = WT / "tests" / "data" / "q1_rules.json"  # The Sanctuary, 14:00, a bite after 9 s
PROFILE = OUT / "profile"
LOG = PROFILE / "Log.txt"
SHOTS = OUT / "shots"
user32 = ctypes.WinDLL("user32", use_last_error=True)
EQUIP, NET, STAND = (869, 734), (948, 734), (492, 728)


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


def expect_more(text, before, timeout=10.0):
    wait_count(text, before + 1, timeout)


def visible_fishingchamp_windows(own_pid=None):
    return [(h, p, n) for h, p, n in oc.windows_titled(oc.WINDOW_TITLE) if user32.IsWindowVisible(h) and p != own_pid]


def window(pid):
    for hwnd, wpid, _name in oc.windows_titled(oc.WINDOW_TITLE):
        if wpid == pid and user32.IsWindowVisible(hwnd):
            return hwnd
    return None


def main():
    others = visible_fishingchamp_windows()
    if others:
        raise SystemExit(f"POSTPONED: a visible FishingChamp window is open (maybe the user playing): {others}")
    OUT.mkdir(parents=True, exist_ok=True)
    SHOTS.mkdir(parents=True, exist_ok=True)
    proc = subprocess.Popen([str(EXE), "--profile-dir", str(PROFILE), "--seed", "1", "--bots", "--multi-instance",
                             "--rules", str(RULES)])
    try:
        hwnd = None
        for _ in range(300):
            hwnd = window(proc.pid)
            if hwnd:
                break
            time.sleep(0.1)
        if not hwnd:
            raise SystemExit("FAILED: no window")
        _x, _y, w, h = oc.client_rect(hwnd)
        print(f"window {hwnd:#x} client {w}x{h}")
        sx, sy = w / 1024.0, h / 768.0
        cur = [512, 384]

        def glide(x, y, steps=10):
            x0, y0 = cur
            for k in range(1, steps + 1):
                oc.move_to(hwnd, round((x0 + (x - x0) * k / steps) * sx), round((y0 + (y - y0) * k / steps) * sy))
                time.sleep(0.012)
            cur[0], cur[1] = x, y

        def click(x, y, settle=0.5, park=True):
            oc.foreground(hwnd)
            glide(x, y)
            oc.click(hwnd, round(x * sx), round(y * sy))
            if park:
                glide(x + 3, y + 3, 2)
            time.sleep(settle)

        def key(name, hold=60, settle=0.3):
            oc.key(hwnd, name, hold)
            time.sleep(settle)

        def shot(name):
            oc.shot(hwnd, SHOTS / f"{name}.png", True)

        def grab(box):
            cx, cy = oc.to_screen(hwnd, 0, 0)
            x0, y0, x1, y1 = box
            img = ImageGrab.grab(bbox=(cx + round(x0 * sx), cy + round(y0 * sy), cx + round(x1 * sx), cy + round(y1 * sy)),
                                 all_screens=True)
            return np.asarray(img.convert("RGB"), dtype=np.float32)

        def panels(state, shoot):
            """EQUIP then NET, each opened and closed by a real click; the FSM state must not change."""
            n = count("UI message 0x2082113 (2, 0x0, 0)")
            click(*EQUIP, settle=0.6)
            expect_more("UI message 0x2082113 (2, 0x0, 0)", n, 5)
            if shoot:
                shot(f"hw_{state}_equip")
            n = count("UI message 0x2082113 (1, 0x0, 0)")
            click(*EQUIP, settle=0.4)
            expect_more("UI message 0x2082113 (1, 0x0, 0)", n, 5)
            n = count("UI message 0x2082107 (2, 0x0, 0)")
            click(*NET, settle=0.6)
            expect_more("UI message 0x2082107 (2, 0x0, 0)", n, 5)
            if shoot:
                glide(1000, 20)
                time.sleep(0.3)
                shot(f"hw_{state}_net")
            n = count("UI message 0x2082107 (1, 0x0, 0)")
            click(*NET, settle=0.4)
            expect_more("UI message 0x2082107 (1, 0x0, 0)", n, 5)
            print(f"  EQUIP and NET opened and closed in {state}")

        print("A: Map Select -> The Sanctuary -> create 'HwCatch' -> channel 1")
        wait_count("Receive GS Key", 1, 60)
        time.sleep(1.5)
        click(225, 314)
        wait_count("CharCreBG.mpd Load OK!!", 1, 30)
        time.sleep(1.0)
        click(167, 247)
        click(411, 582)
        time.sleep(0.5)
        click(744, 435)
        for ch in "HwCatch":
            oc.type_text(hwnd, ch)
            time.sleep(0.12)
        time.sleep(0.4)
        click(682, 480)
        wait_count("[world] character created: 'HwCatch'", 1)
        click(512, 439)
        click(170, 728)
        click(160, 172)
        time.sleep(1.0)
        click(628, 447)
        wait_count("Begin StateMainGame OK!", 1, 30)
        time.sleep(4.0)

        print("B: walk to the deck, sit on seat 1 (the user's seat; the right chair of the two)")
        click(600, 660)  # the ground right of the umbrella (MoveReq is not logged outside scenarios)
        time.sleep(3.0)
        shot("hw_walked")
        click(448, 655)  # the chair right of the chat window
        wait_count("[net] S->C TakeChairReply", 1, 30)
        wait_count("sits on seat 1 of map 0", 1, 5)
        wait_count("[net] S->C FishingReadyNotify", 1, 10)
        time.sleep(3.5)  # the ready clip
        shot("hw_s2_seated")

        print("C: S2 seated idle")
        panels("s2", True)

        print("D: cast; S3 the cork floats")
        glide(512, 300)
        time.sleep(0.4)
        n = count("[net] C->S ThrowCorkReq")
        click(512, 300, park=False)
        expect_more("[net] C->S ThrowCorkReq", n, 5)
        wait_count("UI message 0x2082130 (2, 0x0, 0)", 1, 20)  # the cork mini window: the cork landed
        time.sleep(0.5)
        bites = count("PLAY SFX FISHINGEFFECT11.WAV")
        panels("s3", True)

        print("E: the bite; Space when the cork has dipped (a player watches the cork mini window)")
        # The cork in FLCorkWindow's view (0x2E0, 0x70): its yellow body rises in the view while the
        # bite clip pulls it; in the WARP calibration run the strike window opened when its lowest
        # yellow row had risen ~28 px (tests/scenarios/fix3_catch_display.fcs, Cork_113).
        corkbox = (738, 130, 814, 280)

        def cork_bottom():
            a = grab(corkbox)
            m = (a[:, :, 0] > 200) & (a[:, :, 1] > 150) & (a[:, :, 2] < 90)
            ys = np.where(m.any(1))[0]
            return int(ys.max()) if len(ys) else None

        caught_strike = False
        for attempt, rise in enumerate((26, 32, 20, 38)):
            wait_count("PLAY SFX FISHINGEFFECT11.WAV", bites + 1, 60)  # my bite (FishingEffect sound 15)
            bites = count("PLAY SFX FISHINGEFFECT11.WAV")
            rest = cork_bottom()
            t0 = time.time()
            while time.time() - t0 < 8.0:
                y = cork_bottom()
                if rest is not None and y is not None and rest - y >= rise * sy:
                    break
                time.sleep(0.02)
            print(f"  attempt {attempt + 1}: rest {rest}, now {cork_bottom()}, {time.time() - t0:.2f} s after the bite")
            n = count("[net] C->S StrikeFishTrade")
            key("SPACE", 50, 0.2)
            time.sleep(1.2)
            print(f"  StrikeFishTrade sent: {count('[net] C->S StrikeFishTrade') - n}")
            if count("[net] S->C StrikeFishReply") > 0:
                caught_strike = True
                break
            print(f"  strike {attempt + 1} missed; cast again")
            time.sleep(4.0)
            n = count("[net] C->S ThrowCorkReq")
            click(512, 300, park=False)
            expect_more("[net] C->S ThrowCorkReq", n, 10)
        if not caught_strike:
            raise SystemExit("FAILED: no hooked fish after 4 bites")
        wait_count("MainGame: effect 10 (0x404170)", 1, 10)  # FIGHTING
        time.sleep(1.5)

        print("F: S6 the fight: EQUIP / NET, then reel with D held")
        panels("s6", True)
        t0 = time.time()
        while count("[net] C->S FightingFinishReq") == 0 and time.time() - t0 < 90:
            key("D", 400, 0.0)
        wait_count("[net] S->C FightingFinishReply", 1, 10)

        print("G: S8 the catch pose")
        wait_count("MainGame: effect 12 (0x404170)", 1, 5)
        wait_count("MainGame: rod model hidden", 1, 5)
        wait_count("FLFish lifted (0x437A50)", 1, 5)
        for k, delay in enumerate((0.4, 0.9, 1.4, 2.4)):
            time.sleep(delay if k == 0 else delay - (0.4, 0.9, 1.4, 2.4)[k - 1])
            shot(f"hw_catch_pose_{k}")
        panels("s8", True)
        n = count("Fish viewer: entry 0")
        click(968, 611)  # the Fish viewer's top entry
        expect_more("Fish viewer: entry 0", n, 5)
        wait_count("UI message 0x2082109 (2, 0x2, 0)", 1, 5)
        glide(1000, 20)
        time.sleep(0.5)
        shot("hw_fish_info")
        n = count("UI message 0x2082126 (2, 0x0, 0)")
        glide(840, 576)  # the card's picture
        expect_more("UI message 0x2082126 (2, 0x0, 0)", n, 5)
        time.sleep(0.4)
        shot("hw_fish_menu")
        glide(600, 400)
        time.sleep(0.4)
        click(895, 534)  # the card's X
        n = count("[net] C->S FishingReadyReq")
        click(512, 600, park=False)  # leave the lift clips
        expect_more("[net] C->S FishingReadyReq", n, 10)
        wait_count("MainGame: rod model shown", 1, 5)
        time.sleep(2.0)
        shot("hw_ready_again")

        print("H: stand up; NET lists the fish")
        n = count("[net] C->S RiseChairReq")
        click(*STAND, settle=1.0)
        expect_more("[net] C->S RiseChairReq", n, 5)
        wait_count("[net] S->C RiseChairNotify", 1, 10)
        time.sleep(3.0)
        panels("standing", True)

        print("I: quit")
        proc.terminate()
        proc.wait(timeout=20)
        unhandled = [line for line in log_lines() if "unhandled" in line or "not drawn" in line]
        print(f"unhandled / not drawn lines: {len(unhandled)}")
        for line in unhandled[:20]:
            print("  " + line)
        print("HARDWARE RUN PASSED")
    finally:
        if proc.poll() is None:
            proc.kill()


if __name__ == "__main__":
    main()
