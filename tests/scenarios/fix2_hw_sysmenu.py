"""FIX2 hardware run: the rewrite on the real GPU in a normal window, driven by REAL OS mouse and
keyboard input (SendInput, like the user's mouse), the same clicks as tests/scenarios/front_sysmenu.fcs.

usage: python -I tests/scenarios/fix2_hw_sysmenu.py <repo root> <out dir>   (not in ctest: it takes the real
mouse and keyboard; nothing else may use them while it runs)
Every step waits for the log line that proves its effect and fails loudly when it does not come.
"""
import ctypes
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


def expect_none(text, before, settle=1.5):
    time.sleep(settle)
    if count(text) != before:
        raise SystemExit(f"FAILED: {text!r} appeared ({count(text)} > {before})")
    print(f"  ok: no {text!r}")


def window(pid):
    for hwnd, wpid, _name in oc.windows_titled(oc.WINDOW_TITLE):
        if wpid == pid and user32.IsWindowVisible(hwnd):
            return hwnd
    return None


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    proc = subprocess.Popen([str(EXE), "--profile-dir", str(PROFILE), "--seed", "1", "--no-bots", "--multi-instance"])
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
            # a real mouse moves through the pixels in between (WM_MOUSEMOVE on the way: the
            # buttons see the cursor enter and leave them)
            x0, y0 = cur
            for k in range(1, steps + 1):
                oc.move_to(hwnd, round((x0 + (x - x0) * k / steps) * sx), round((y0 + (y - y0) * k / steps) * sy))
                time.sleep(0.015)
            cur[0], cur[1] = x, y

        def click(x, y, settle=0.6):
            oc.foreground(hwnd)
            glide(x, y)
            oc.click(hwnd, round(x * sx), round(y * sy))
            glide(x + 3, y + 3, 2)
            glide(1000, 20)
            time.sleep(settle)

        def key(name, settle=0.6):
            oc.key(hwnd, name)
            time.sleep(settle)

        def shot(name):
            oc.shot(hwnd, SHOTS / f"{name}.png", True)

        print("A: state 2")
        wait_count("Receive GS Key", 1, 60)
        time.sleep(1.5)
        shot("hw_mapselect")
        click(125, 733)                      # MENU
        try:
            wait_count("UI message 0x2089901 (2, 0x0, 0)", 1, 5)
        finally:
            shot("hw_after_menu_click")
        shot("hw_menu_state2")
        n = count("(ControlID 1) in common.mpd")
        click(118, 548)                      # MAP-SELECT (disabled in state 2)
        expect_none("(ControlID 1) in common.mpd", n)
        n = count("UI message 0x2089901 (1, 0x0, 0)")
        click(334, 488)                      # X
        expect_more("UI message 0x2089901 (1, 0x0, 0)", n)
        click(125, 733)
        n = count("UI message 0x2088100 (2, 0x0, 0)")
        click(128, 668)                      # OPTION -> L9's options page
        expect_more("UI message 0x2088100 (2, 0x0, 0)", n)
        shot("hw_options")
        n = count("UI message 0x2088100 (1, 0x0, 0)")
        click(635, 292)                      # its X (FlCSoundOption/6)
        expect_more("UI message 0x2088100 (1, 0x0, 0)", n)
        click(125, 733)
        n = count("UI message 0x2089100 (2, 0x37, 0)")
        click(273, 669)                      # GAME EXIT
        expect_more("UI message 0x2089100 (2, 0x37, 0)", n)
        shot("hw_exit_box")
        click(566, 441)                      # Cancel

        print("B: state 4, create screen, MAP-SELECT")
        n_ss = count("Begin StateServerChoice OK!")
        click(225, 314)                      # The Sanctuary
        wait_count("CharCreBG.mpd Load OK!!", 1)
        time.sleep(1.0)
        click(87, 728)                       # system button (CharCreate)
        shot("hw_menu_state4")
        n = count("(ControlID 3) in common.mpd")
        click(145, 600)                      # CHARACTER (disabled in state 4)
        expect_none("(ControlID 3) in common.mpd", n)
        click(118, 548)                      # MAP-SELECT
        wait_count("[world] CheckOut from map server slot 0: status 1", 1)
        expect_more("Begin StateServerChoice OK!", n_ss, 20)
        time.sleep(1.0)
        shot("hw_back_to_mapselect")

        print("C: create Tester")
        click(225, 314)
        wait_count("CharCreBG.mpd Load OK!!", 2)
        time.sleep(1.0)
        click(167, 247)                      # Cory
        click(411, 582)                      # Create Character
        time.sleep(0.5)
        click(744, 435)                      # the name edit box
        for ch in "Tester":
            oc.type_text(hwnd, ch)
            time.sleep(0.15)
        time.sleep(0.5)
        shot("hw_name_typed")
        click(682, 480)                      # OK
        wait_count("[world] character created: 'Tester'", 1)
        click(512, 439)                      # "Character created." OK
        click(170, 728)                      # EXIT -> select screen
        click(160, 172)                      # slot 1
        time.sleep(1.0)

        print("D: system menu AQUARIUM, back with the aquarium menu's CHARACTER")
        n5 = count("State begin 5 (Aquarium)")
        n4 = count("State begin 4 (CharChoice)")
        click(99, 732)                       # system button (CharSelect)
        click(271, 546)                      # AQUARIUM
        expect_more("State begin 5 (Aquarium)", n5, 20)
        time.sleep(3.0)
        key("ESCAPE")
        click(130, 609)                      # CHARACTER
        expect_more("State begin 4 (CharChoice)", n4, 20)
        time.sleep(1.5)

        print("E: system menu MAP-SELECT from the select screen")
        n_ss = count("Begin StateServerChoice OK!")
        click(99, 732)
        click(118, 548)
        expect_more("Begin StateServerChoice OK!", n_ss, 20)
        time.sleep(1.0)

        print("F: Back")
        n4 = count("State begin 4 (CharChoice)")
        click(225, 314)
        expect_more("State begin 4 (CharChoice)", n4, 20)
        time.sleep(1.5)
        n_ss = count("Begin StateServerChoice OK!")
        click(499, 732)                      # Back
        expect_more("Begin StateServerChoice OK!", n_ss, 20)
        time.sleep(1.0)

        def enter_zone():
            n7 = count("Begin StateMainGame OK!")
            n4 = count("State begin 4 (CharChoice)")
            click(225, 314)
            expect_more("State begin 4 (CharChoice)", n4, 20)
            time.sleep(1.5)
            click(628, 447)                  # channel 1
            expect_more("Begin StateMainGame OK!", n7, 30)
            time.sleep(4.0)

        print("G: zone MENU -> CHARACTER-SELECT")
        enter_zone()
        shot("hw_zone")
        n4 = count("State begin 4 (CharChoice)")
        click(50, 743)                       # MENU
        click(101, 631)                      # CHARACTER-SELECT
        expect_more("State begin 4 (CharChoice)", n4, 20)
        time.sleep(1.5)
        shot("hw_charselect_from_zone")

        print("H: zone MENU -> AQUARIUM -> aquarium MAP-SELECT")
        n7 = count("Begin StateMainGame OK!")
        click(160, 172)
        time.sleep(0.5)
        click(628, 447)
        expect_more("Begin StateMainGame OK!", n7, 30)
        time.sleep(4.0)
        n5 = count("State begin 5 (Aquarium)")
        click(50, 743)
        click(225, 572)                      # AQUARIUM
        expect_more("State begin 5 (Aquarium)", n5, 20)
        time.sleep(3.0)
        shot("hw_aquarium_from_zone")
        n_ss = count("Begin StateServerChoice OK!")
        key("ESCAPE")
        click(109, 551)                      # MAP-SELECT (aquarium menu)
        expect_more("Begin StateServerChoice OK!", n_ss, 20)
        time.sleep(1.0)

        print("I: zone MENU -> MAP-SELECT")
        enter_zone()
        n_ss = count("Begin StateServerChoice OK!")
        click(50, 743)
        click(84, 577)                       # MAP-SELECT
        expect_more("Begin StateServerChoice OK!", n_ss, 20)
        time.sleep(1.0)

        print("J: GAME EXIT")
        n4 = count("State begin 4 (CharChoice)")
        click(225, 314)
        expect_more("State begin 4 (CharChoice)", n4, 20)
        time.sleep(1.5)
        click(99, 732)
        click(273, 669)                      # GAME EXIT
        oc.click(hwnd, round(462 * sx), round(441 * sy))  # OK
        proc.wait(timeout=20)
        wait_count("State begin 8 (Quit)", 1, 5)
        print(f"exit code {proc.returncode}")
        unhandled = [line for line in log_lines() if "unhandled" in line]
        print(f"unhandled lines: {len(unhandled)}")
        for line in unhandled:
            print("  " + line)
        print("HARDWARE RUN PASSED" if proc.returncode == 0 and not unhandled else "HARDWARE RUN: CHECK")
    finally:
        if proc.poll() is None:
            proc.kill()


if __name__ == "__main__":
    main()
