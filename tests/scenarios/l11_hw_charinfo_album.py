"""L11 hardware run: the rewrite on the real GPU in a normal window, driven by REAL OS mouse and
keyboard input (SendInput / SetCursorPos, like the user's mouse), the steps of
tests/scenarios/l11_charinfo_album.fcs: the zone, one catch (cast, Space, mouse circles), STAND UP,
MENU -> CHARACTER INFO (stat balloon, Close), C / X, MENU -> CATALOG, the album pages, the Fish
Data panel of an entry, L.

usage: python -I tests/scenarios/l11_hw_charinfo_album.py <repo root> <out dir>   (not in ctest: it
takes the real mouse and keyboard; nothing else may use them while it runs)
Every step waits for the log line that proves its effect and fails loudly when it does not come.
Template: tests/scenarios/fix2_hw_sysmenu.py.
"""
import ctypes
import math
import shutil
import subprocess
import sys
import time
from pathlib import Path

WT = Path(sys.argv[1])
OUT = Path(sys.argv[2])
sys.path.insert(0, str(WT / "tools" / "fc_worldd"))
import oracle_client as oc  # noqa: E402  (input + capture helpers)

EXE = WT / "build" / "win64" / "bin" / "Release" / "FishingChamp.exe"
PROFILE = OUT / "profile"
LOG = PROFILE / "Log.txt"
SHOTS = OUT / "shots"
user32 = ctypes.WinDLL("user32", use_last_error=True)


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
        time.sleep(0.1)
    raise SystemExit(f"FAILED: waited {timeout}s for {text!r} x{n} (have {count(text)})")


def expect_more(text, before, timeout=10.0):
    wait_count(text, before + 1, timeout)


def window(pid):
    for hwnd, wpid, _name in oc.windows_titled(oc.WINDOW_TITLE):
        if wpid == pid and user32.IsWindowVisible(hwnd):
            return hwnd
    return None


def main():
    if OUT.exists():
        shutil.rmtree(OUT)
    PROFILE.mkdir(parents=True)
    shutil.copy(WT / "tests" / "scenarios" / "l11_album_profile.json", PROFILE / "profile.json")
    proc = subprocess.Popen([str(EXE), "--profile-dir", str(PROFILE), "--seed", "1", "--no-bots", "--multi-instance",
                             "--rules", str(WT / "tests" / "data" / "l11_rules.json"), "--reel", "mouse"])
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

        def glide(x, y, steps=12):
            x0, y0 = cur
            for k in range(1, steps + 1):
                oc.move_to(hwnd, round((x0 + (x - x0) * k / steps) * sx), round((y0 + (y - y0) * k / steps) * sy))
                time.sleep(0.015)
            cur[0], cur[1] = x, y

        def click(x, y, settle=0.6, away=True):
            oc.foreground(hwnd)
            glide(x, y)
            oc.click(hwnd, round(x * sx), round(y * sy))
            if away:
                glide(x + 3, y + 3, 2)
                glide(1000, 20)
            time.sleep(settle)

        def key(name, settle=0.6):
            oc.foreground(hwnd)
            oc.key(hwnd, name)
            time.sleep(settle)

        def shot(name):
            oc.shot(hwnd, SHOTS / f"{name}.png", True)

        print("A: Map Select -> channel 1 -> the zone")
        wait_count("Receive GS Key", 1, 90)
        time.sleep(1.5)
        click(225, 314)                      # The Sanctuary
        wait_count("State begin 4 (CharChoice)", 1, 30)
        time.sleep(2.0)
        click(628, 447)                      # channel 1
        wait_count("Begin StateMainGame OK!", 1, 60)
        wait_count("GameInUI.mpd Load OK!!", 1, 30)
        time.sleep(4.0)
        shot("hw_zone")

        print("B: walk, sit, one catch")
        click(600, 660, 6.0, away=False)     # walk towards the deck (MoveReq; not logged)
        n = count("[net] S->C FishingReadyNotify")
        click(440, 686, 0.3, away=False)     # chair 1 (scenario log: "chair 1 at (440, 686)")
        expect_more("[net] S->C FishingReadyNotify", n, 60)
        glide(512, 300)
        time.sleep(5.0)
        n_fin = count("[net] S->C FightingFinishReply")
        # The strike must fall inside the cork's window, which opens about 5 s after the bite
        # (the WARP scenario: BiteFishNotify at frame 1319, cork window at 1632). A strike
        # outside it is a miss (no reply, A-W4-12): then the next cast tries a later moment.
        struck = False
        for delay in (5.4, 5.9, 6.4, 4.9):
            n_bite = count("[net] S->C BiteFishNotify")
            n_cork = count("[net] S->C ThrowCorkReply")
            n_ready = count("[net] S->C FishingReadyNotify")
            click(512, 300, 0.3, away=False)     # cast
            expect_more("[net] S->C ThrowCorkReply", n_cork, 30)
            expect_more("[net] S->C BiteFishNotify", n_bite, 60)
            time.sleep(delay)
            n = count("[net] S->C StrikeFishReply")
            key("SPACE", 0.1)                    # strike
            try:
                expect_more("[net] S->C StrikeFishReply", n, 4)
                struck = True
                break
            except SystemExit:
                print(f"  strike {delay} s after the bite missed; casting again")
                expect_more("[net] S->C FishingReadyNotify", n_ready, 60)
                glide(512, 300)
                time.sleep(3.0)
        if not struck:
            raise SystemExit("FAILED: no strike landed")
        t0 = time.time()
        a = 0.0
        while count("[net] S->C FightingFinishReply") <= n_fin and time.time() - t0 < 180:
            a += 2 * math.pi / 16
            oc.move_to(hwnd, round((512 + 60 * math.cos(a)) * sx), round((400 + 60 * math.sin(a)) * sy))
            time.sleep(0.016)
        expect_more("[net] S->C FightingFinishReply", n_fin, 5)
        caught = count("[world] caught fish")
        print(f"  catches: {caught}")
        time.sleep(3.0)
        shot("hw_catch")
        cur[0], cur[1] = 512, 400
        click(512, 300, 1.0, away=False)     # leave the lift clips
        time.sleep(3.0)
        n = count("[net] S->C RiseChairNotify")
        click(492, 728)                      # STAND UP (FlCMainPannelBottom/4)
        expect_more("[net] S->C RiseChairNotify", n, 10)
        time.sleep(2.0)

        print("C: MENU -> CHARACTER INFO")
        n = count("UI message 0x2082111 (2, 0x0, 0)")
        click(48, 742)                       # MENU
        click(110, 397)                      # CHARACTER (ControlID 5)
        expect_more("UI message 0x2082111 (2, 0x0, 0)", n)
        time.sleep(1.0)
        shot("hw_charinfo")
        n = count("UI message 0x2082137 (2, 0x0, 0)")
        glide(261, 460)                      # Equipment Capacity label
        expect_more("UI message 0x2082137 (2, 0x0, 0)", n, 5)
        time.sleep(0.8)
        shot("hw_charinfo_balloon")
        n = count("UI message 0x2082111 (1, 0x0, 0)")
        click(337, 608)                      # Close
        expect_more("UI message 0x2082111 (1, 0x0, 0)", n)
        n = count("UI message 0x2082111 (2, 0x0, 0)")
        key("C")
        expect_more("UI message 0x2082111 (2, 0x0, 0)", n)
        n = count("UI message 0x2082111 (1, 0x0, 0)")
        click(435, 330)                      # X
        expect_more("UI message 0x2082111 (1, 0x0, 0)", n)

        print("D: MENU -> CATALOG, the pages")
        n = count("(ControlID 6) in common.mpd")
        click(48, 742)
        click(250, 397)                      # CATALOG
        expect_more("(ControlID 6) in common.mpd", n)
        time.sleep(1.0)
        shot("hw_album_p1")
        for name, x, y in (("p2", 576, 515), ("p3", 576, 515)):
            n = count("(ControlID 3) in GameInUISub.mpd")
            click(x, y)
            expect_more("(ControlID 3) in GameInUISub.mpd", n)
            shot(f"hw_album_{name}")
        for _ in range(3):
            n = count("(ControlID 2) in GameInUISub.mpd")
            click(479, 514)
            expect_more("(ControlID 2) in GameInUISub.mpd", n)
        shot("hw_album_p11")
        click(576, 515)                      # wraps to 1

        print("E: the entries under the cursor")
        n = count("UI message 0x2082126 (2, 0x0, 0)")
        glide(304, 230)                      # No.1
        expect_more("UI message 0x2082126 (2, 0x0, 0)", n, 5)
        time.sleep(0.8)
        shot("hw_album_hover_caught")
        n = count("UI message 0x2082126 (1, 0x0, 0)")
        glide(455, 231)                      # No.2 (never registered)
        expect_more("UI message 0x2082126 (1, 0x0, 0)", n, 5)
        time.sleep(0.8)
        shot("hw_album_hover_uncaught")
        glide(304, 230)
        time.sleep(0.5)
        glide(304, 393, 1)                   # straight onto No.5
        time.sleep(0.8)
        shot("hw_album_hover_lower")
        key("L")
        time.sleep(0.8)
        shot("hw_album_closed")

        print("F: quit")
        proc.terminate()
        proc.wait(timeout=20)
        unhandled = [line for line in log_lines() if "unhandled" in line]
        print(f"unhandled lines: {len(unhandled)}")
        for line in unhandled:
            print("  " + line)
        print("HARDWARE RUN PASSED" if caught >= 1 and not unhandled else "HARDWARE RUN: CHECK")
    finally:
        if proc.poll() is None:
            proc.kill()


if __name__ == "__main__":
    main()
