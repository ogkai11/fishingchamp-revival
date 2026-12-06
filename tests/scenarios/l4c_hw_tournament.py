"""L4c hardware run: the rewrite on the real GPU in a normal window, driven by REAL OS mouse and
keyboard input (SendInput), through the tournament windows: Map Select -> the Tournament tile ->
create "Champ" -> T (a real key, DirectInput) -> a row -> Participate -> Ready -> the bot master
starts -> the ranking (big / small) -> the result -> Exit -> Create a room (the name typed with real
keys: its letters C, P, U are hotkeys that must wait while the box has the keyboard) -> OK -> the
bots join -> START -> the ranking's Exit -> box 0x7A -> OK (leave) -> T closes the list -> MENU ->
GAME EXIT. Rules: tests/data/l4c_rules.json (a tournament minute = 18 s).

usage: python -I tests/scenarios/l4c_hw_tournament.py <repo root> <out dir>   (not in ctest: it takes the
real mouse and keyboard; nothing else may use them while it runs; no other visible FishingChamp window)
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
RULES = WT / "tests" / "data" / "l4c_rules.json"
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
    others = [h for h, _pid, _n in oc.windows_titled(oc.WINDOW_TITLE) if user32.IsWindowVisible(h)]
    if others:
        raise SystemExit("a visible FishingChamp window is open (the user's game?): not starting")
    OUT.mkdir(parents=True, exist_ok=True)
    proc = subprocess.Popen([str(EXE), "--profile-dir", str(PROFILE), "--seed", "1", "--no-bots", "--multi-instance",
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
            glide(x + 3, y + 3, 2)
            glide(1000, 20)
            time.sleep(settle)

        def key(name, settle=0.6):
            oc.key(hwnd, name)
            time.sleep(settle)

        def shot(name):
            oc.shot(hwnd, SHOTS / f"{name}.png", True)

        print("A: Map Select -> TournamentMap, create Champ, channel 1")
        wait_count("Receive GS Key", 1, 60)
        time.sleep(1.5)
        click(511, 412)                      # the Tournament tile
        wait_count("CharCreBG.mpd Load OK!!", 1, 30)
        time.sleep(1.0)
        click(167, 247)                      # Cory
        click(411, 582)                      # Create Character
        time.sleep(0.5)
        click(744, 435)                      # the name box
        for ch in "Champ":
            oc.type_text(hwnd, ch)
            time.sleep(0.15)
        click(682, 480)                      # OK
        wait_count("[world] character created: 'Champ'", 1)
        click(512, 439)                      # "Character created." OK
        click(170, 728)                      # EXIT -> select screen
        click(160, 172)                      # slot 1
        time.sleep(1.0)
        click(628, 447)                      # channel 1
        wait_count("Begin StateMainGame OK!", 1, 30)
        wait_count("[chat] Marlin created a new tournament room right now.", 1, 30)
        time.sleep(4.0)

        print("B: T -> the room list, a row, Participate, Ready")
        n = count("UI message 0x2082401 (2, 0x0, 0)")
        key("T")
        expect_more("UI message 0x2082401 (2, 0x0, 0)", n)
        time.sleep(1.0)
        shot("hw_l4c_01_list")
        n = count("UI message 0x2082402 (2, 0x0, 0)")
        click(150, 344)                      # the row
        expect_more("UI message 0x2082402 (2, 0x0, 0)", n)
        shot("hw_l4c_02_review")
        click(275, 293)                      # Participate
        wait_count("[tmt] 'Champ' joins room 1 (4 members)", 1)
        time.sleep(1.0)
        shot("hw_l4c_03_room")
        click(174, 464)                      # Ready
        wait_count("[tmt] 'Champ' ready 1 in room 1", 1)
        wait_count("[chat] The tournament has started.", 1, 30)
        time.sleep(1.5)
        shot("hw_l4c_04_ranking")
        n = count("UI message 0x2082408 (2, 0x0, 0)")
        click(123, 264)                      # the small frame
        expect_more("UI message 0x2082408 (2, 0x0, 0)", n)
        shot("hw_l4c_05_ranking_small")
        n = count("UI message 0x2082407 (2, 0x0, 0)")
        click(123, 262)                      # back to the big one
        expect_more("UI message 0x2082407 (2, 0x0, 0)", n)

        print("C: time up -> the result; Exit -> the list")
        wait_count("[chat] The tournament has ended.", 1, 150)
        time.sleep(1.5)
        shot("hw_l4c_06_result")
        click(694, 261)                      # the result's x: the room again
        click(896, 261)                      # the ranking list's x
        n = count("UI message 0x2082401 (2, 0x0, 0)")
        click(108, 472)                      # Exit (member frame)
        expect_more("UI message 0x2082401 (2, 0x0, 0)", n)

        print("D: Create a room, the name typed with real keys")
        click(195, 293)                      # Create a room
        wait_count("UI message 0x2082403 (2, 0x0, 0)", 1)
        click(481, 323)                      # the name box: emptied, takes the keyboard
        hot = ["[hud] character info", "UI message 0x2082111", "[hud] friends", "UI message 0x2082146"]
        before = [count(t) for t in hot]
        for ch in "Champ Cup":
            if ch == " ":
                oc.key(hwnd, "SPACE")
            else:
                oc.type_text(hwnd, ch)
            time.sleep(0.15)
        for t, n in zip(hot, before):                     # C (character info) and P (friends) waited
            expect_none(t, n, 0.2)
        shot("hw_l4c_07_create")
        click(422, 441)                      # OK
        wait_count("[tmt] room 2 'Champ Cup' created", 1)
        shot("hw_l4c_08_master")
        wait_count("is participating in the tournament.", 2, 40)
        time.sleep(6.0)                      # the bots get ready (2..5 s)
        click(179, 445)                      # START
        wait_count("[chat] The tournament has started.", 2, 30)
        time.sleep(1.5)

        print("E: the ranking's Exit -> box 0x7A -> OK: left, the list; T closes it")
        n = count("UI message 0x2089100 (2, 0x7A, 0)")
        click(105, 470)                      # Exit
        expect_more("UI message 0x2089100 (2, 0x7A, 0)", n)
        shot("hw_l4c_09_leave_box")
        n = count("UI message 0x2082401 (2, 0x0, 0)")
        click(462, 441)                      # OK
        expect_more("UI message 0x2082401 (2, 0x0, 0)", n)
        time.sleep(1.0)
        shot("hw_l4c_10_list_again")
        n = count("UI message 0x2082401 (1, 0x0, 0)")
        key("T")
        expect_more("UI message 0x2082401 (1, 0x0, 0)", n)

        print("F: GAME EXIT")
        n = count("UI message 0x2089902 (2, 0x0, 0)")
        key("ESCAPE")                        # the state-7 system menu at (14, 231)
        expect_more("UI message 0x2089902 (2, 0x0, 0)", n)
        shot("hw_l4c_11_menu")
        click(241, 690)                      # GAME EXIT (FlCGameSystemMenu/15 at (14, 231))
        oc.click(hwnd, round(462 * sx), round(441 * sy))  # OK
        proc.wait(timeout=20)
        wait_count("State begin 8 (Quit)", 1, 5)
        print(f"exit code {proc.returncode}")
        unhandled = [line for line in log_lines() if "unhandled" in line and "ADD_PC" not in line]
        print(f"unhandled lines: {len(unhandled)}")
        for line in unhandled:
            print("  " + line)
        print("HARDWARE RUN PASSED" if proc.returncode == 0 and not unhandled else "HARDWARE RUN: CHECK")
    finally:
        if proc.poll() is None:
            proc.kill()


if __name__ == "__main__":
    main()
