#!/usr/bin/env python3
"""Drive and capture the ORIGINAL FishingChamp client window (phase O1 oracle).

Run with `python -I tools/fc_worldd/oracle_client.py <command> ...`. Commands:

  launch [--exe PATH] [--game-dir DIR] [--backup-dir DIR]
        Starts the patched original client with the game folder as its working directory
        (nothing is copied into the game folder). Refuses when a window titled "FishingChamp"
        already exists (the original is single-instance by that title and would just quit) or
        when the client is already running. Before starting it copies the client's previous
        VirtualStore Log.txt/nb.log into --backup-dir (never overwriting).
  wait-window [--timeout S]       waits for the client window, prints its client rectangle
  shot FILE [--force]             captures ONLY the client area (1024x768) to FILE (PNG);
                                  refuses to overwrite an existing file unless --force
  click X Y [--right] [--hold MS] clicks at client coordinates (SendInput, real cursor)
  move X Y                        moves the cursor to client coordinates
  drag X1 Y1 X2 Y2 [--ms N] [--right]  button drag (right = camera turn in the game)
  key NAME [--hold MS]            presses a key: RETURN ESCAPE SPACE TAB BACK F1..F12 LEFT ...
                                  or a single letter/digit
  type TEXT                       types ASCII letters/digits
  log [--grep TEXT] [--wait TEXT] [--timeout S]
                                  prints the client's Log.txt (VirtualStore copy, cp949), or
                                  waits until a line contains TEXT
  kill                            terminates FishingChamp_local.exe
  pid                             prints the client's process id

Coordinates are client-area pixels of the 1024x768 game window. The script is DPI aware, so
they map 1:1 to screen pixels.
"""
from __future__ import annotations

import argparse
import ctypes
import ctypes.wintypes as wt
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

GAME_DIR = Path(r"C:\Program Files (x86)\Gamescampus\FishingChamp")


def default_ref_dir() -> Path:
    """The first folder above the repo that holds oracle/ (at most 3 levels up, so lane worktrees find
    it), else the folder above the repo."""
    repo = Path(__file__).resolve().parents[2]
    for up in list(repo.parents)[:3]:
        if (up / "oracle").is_dir():
            return up
    return repo.parent


CLIENT_EXE = default_ref_dir() / "FishingChamp_local.exe"
EXE_NAME = "FishingChamp_local.exe"
WINDOW_TITLE = "FishingChamp"
VSTORE = Path(os.environ.get("LOCALAPPDATA", "")) / "VirtualStore" / "Program Files (x86)" / "Gamescampus" / "FishingChamp"

user32 = ctypes.WinDLL("user32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
try:
    ctypes.WinDLL("shcore").SetProcessDpiAwareness(2)
except Exception:  # noqa: BLE001
    user32.SetProcessDPIAware()

# ------------------------------------------------------------------ windows / processes


def _pid_of_window(hwnd: int) -> int:
    pid = wt.DWORD()
    user32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
    return pid.value


def _process_name(pid: int) -> str:
    h = kernel32.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
    if not h:
        return ""
    try:
        buf = ctypes.create_unicode_buffer(1024)
        n = wt.DWORD(1024)
        if kernel32.QueryFullProcessImageNameW(h, 0, buf, ctypes.byref(n)):
            return Path(buf.value).name
        return ""
    finally:
        kernel32.CloseHandle(h)


def windows_titled(title: str) -> list[tuple[int, int, str]]:
    """(hwnd, pid, process name) of every top-level window whose title is exactly `title`."""
    out: list[tuple[int, int, str]] = []
    proto = ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)

    def cb(hwnd, _):
        n = user32.GetWindowTextLengthW(hwnd)
        if n == len(title):
            buf = ctypes.create_unicode_buffer(n + 1)
            user32.GetWindowTextW(hwnd, buf, n + 1)
            if buf.value == title:
                pid = _pid_of_window(hwnd)
                out.append((hwnd, pid, _process_name(pid)))
        return True

    user32.EnumWindows(proto(cb), 0)
    return out


def client_pids() -> list[int]:
    r = subprocess.run(["tasklist", "/FI", f"IMAGENAME eq {EXE_NAME}", "/FO", "CSV", "/NH"],
                       capture_output=True, text=True)
    pids = []
    for line in r.stdout.splitlines():
        parts = [p.strip('"') for p in line.split('","')]
        if len(parts) > 1 and parts[0].lower().strip('"') == EXE_NAME.lower():
            pids.append(int(parts[1]))
    return pids


def client_window() -> int | None:
    for hwnd, _pid, name in windows_titled(WINDOW_TITLE):
        if name.lower() == EXE_NAME.lower() and user32.IsWindowVisible(hwnd):
            return hwnd
    return None


def client_rect(hwnd: int) -> tuple[int, int, int, int]:
    r = wt.RECT()
    user32.GetClientRect(hwnd, ctypes.byref(r))
    p = wt.POINT(0, 0)
    user32.ClientToScreen(hwnd, ctypes.byref(p))
    return p.x, p.y, r.right - r.left, r.bottom - r.top


def need_window() -> int:
    hwnd = client_window()
    if not hwnd:
        sys.exit("no client window (is FishingChamp_local.exe running?)")
    return hwnd


def foreground(hwnd: int) -> None:
    if user32.GetForegroundWindow() == hwnd:
        return
    # Alt tap lets SetForegroundWindow succeed from a background process.
    user32.keybd_event(0x12, 0, 0, 0)
    user32.keybd_event(0x12, 0, 2, 0)
    user32.ShowWindow(hwnd, 9)  # SW_RESTORE
    user32.SetForegroundWindow(hwnd)
    time.sleep(0.25)

# ------------------------------------------------------------------ input

INPUT_MOUSE, INPUT_KEYBOARD = 0, 1
MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP = 0x2, 0x4
MOUSEEVENTF_RIGHTDOWN, MOUSEEVENTF_RIGHTUP = 0x8, 0x10
KEYEVENTF_KEYUP, KEYEVENTF_SCANCODE, KEYEVENTF_EXTENDEDKEY = 0x2, 0x8, 0x1


class MOUSEINPUT(ctypes.Structure):
    _fields_ = [("dx", wt.LONG), ("dy", wt.LONG), ("mouseData", wt.DWORD), ("dwFlags", wt.DWORD),
                ("time", wt.DWORD), ("dwExtraInfo", ctypes.c_size_t)]


class KEYBDINPUT(ctypes.Structure):
    _fields_ = [("wVk", wt.WORD), ("wScan", wt.WORD), ("dwFlags", wt.DWORD), ("time", wt.DWORD),
                ("dwExtraInfo", ctypes.c_size_t)]


class _U(ctypes.Union):
    _fields_ = [("mi", MOUSEINPUT), ("ki", KEYBDINPUT), ("pad", ctypes.c_byte * 32)]


class INPUT(ctypes.Structure):
    _fields_ = [("type", wt.DWORD), ("u", _U)]


def _send(inp: INPUT) -> None:
    if user32.SendInput(1, ctypes.byref(inp), ctypes.sizeof(INPUT)) != 1:
        raise OSError(ctypes.get_last_error(), "SendInput failed")


def _mouse(flags: int) -> None:
    i = INPUT(type=INPUT_MOUSE)
    i.u.mi = MOUSEINPUT(0, 0, 0, flags, 0, 0)
    _send(i)


def to_screen(hwnd: int, x: int, y: int) -> tuple[int, int]:
    cx, cy, _w, _h = client_rect(hwnd)
    return cx + x, cy + y


def move_to(hwnd: int, x: int, y: int) -> None:
    sx, sy = to_screen(hwnd, x, y)
    user32.SetCursorPos(sx, sy)


def click(hwnd: int, x: int, y: int, right: bool = False, hold_ms: int = 80) -> None:
    foreground(hwnd)
    move_to(hwnd, x, y)
    time.sleep(0.12)  # let the game see a hover first (buttons go Over before Push)
    _mouse(MOUSEEVENTF_RIGHTDOWN if right else MOUSEEVENTF_LEFTDOWN)
    time.sleep(hold_ms / 1000)
    _mouse(MOUSEEVENTF_RIGHTUP if right else MOUSEEVENTF_LEFTUP)


def drag(hwnd: int, x1: int, y1: int, x2: int, y2: int, ms: int = 400, right: bool = False) -> None:
    foreground(hwnd)
    move_to(hwnd, x1, y1)
    time.sleep(0.1)
    _mouse(MOUSEEVENTF_RIGHTDOWN if right else MOUSEEVENTF_LEFTDOWN)
    steps = max(2, ms // 20)
    for k in range(1, steps + 1):
        move_to(hwnd, x1 + (x2 - x1) * k // steps, y1 + (y2 - y1) * k // steps)
        time.sleep(ms / 1000 / steps)
    _mouse(MOUSEEVENTF_RIGHTUP if right else MOUSEEVENTF_LEFTUP)


VK = {"RETURN": 0x0D, "ENTER": 0x0D, "ESCAPE": 0x1B, "ESC": 0x1B, "SPACE": 0x20, "TAB": 0x09, "BACK": 0x08,
      "LEFT": 0x25, "UP": 0x26, "RIGHT": 0x27, "DOWN": 0x28, "SHIFT": 0x10, "CONTROL": 0x11, "ALT": 0x12,
      "HOME": 0x24, "END": 0x23, "DELETE": 0x2E, "INSERT": 0x2D}
VK.update({f"F{i}": 0x6F + i for i in range(1, 13)})
EXTENDED = {0x25, 0x26, 0x27, 0x28, 0x24, 0x23, 0x2E, 0x2D}


def key(hwnd: int, name: str, hold_ms: int = 60) -> None:
    n = name.upper()
    vk = VK.get(n)
    if vk is None:
        if len(n) == 1 and n.isalnum():
            vk = ord(n)
        else:
            raise SystemExit(f"unknown key {name}")
    foreground(hwnd)
    scan = user32.MapVirtualKeyW(vk, 0)
    ext = KEYEVENTF_EXTENDEDKEY if vk in EXTENDED else 0
    # Both VK and scan code: DirectInput reads scan codes, window messages read VKs.
    down = INPUT(type=INPUT_KEYBOARD)
    down.u.ki = KEYBDINPUT(vk, scan, ext, 0, 0)
    up = INPUT(type=INPUT_KEYBOARD)
    up.u.ki = KEYBDINPUT(vk, scan, ext | KEYEVENTF_KEYUP, 0, 0)
    _send(down)
    time.sleep(hold_ms / 1000)
    _send(up)


def type_text(hwnd: int, text: str) -> None:
    for ch in text:
        if ch.isupper():
            foreground(hwnd)
            sdown = INPUT(type=INPUT_KEYBOARD)
            sdown.u.ki = KEYBDINPUT(0x10, user32.MapVirtualKeyW(0x10, 0), 0, 0, 0)
            _send(sdown)
            key(hwnd, ch)
            sup = INPUT(type=INPUT_KEYBOARD)
            sup.u.ki = KEYBDINPUT(0x10, user32.MapVirtualKeyW(0x10, 0), KEYEVENTF_KEYUP, 0, 0)
            _send(sup)
        else:
            key(hwnd, ch)
        time.sleep(0.05)

# ------------------------------------------------------------------ capture


def shot(hwnd: int, path: Path, force: bool) -> None:
    from PIL import ImageGrab  # Pillow

    if path.exists() and not force:
        raise SystemExit(f"refusing to overwrite {path}")
    foreground(hwnd)
    time.sleep(0.3)
    x, y, w, h = client_rect(hwnd)
    img = ImageGrab.grab(bbox=(x, y, x + w, y + h), all_screens=True)
    path.parent.mkdir(parents=True, exist_ok=True)
    img.save(path)
    print(f"{path} {w}x{h} (screen {x},{y})")

# ------------------------------------------------------------------ log


def read_log() -> list[str]:
    f = VSTORE / "Log.txt"
    if not f.exists():
        return []
    return f.read_bytes().decode("cp949", errors="replace").splitlines()


def main() -> int:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")  # the client log is Korean cp949
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("launch")
    p.add_argument("--exe", type=Path, default=CLIENT_EXE)
    p.add_argument("--game-dir", type=Path, default=GAME_DIR)
    p.add_argument("--backup-dir", type=Path)
    p = sub.add_parser("wait-window")
    p.add_argument("--timeout", type=float, default=30)
    p = sub.add_parser("shot")
    p.add_argument("file", type=Path)
    p.add_argument("--force", action="store_true")
    p = sub.add_parser("click")
    p.add_argument("x", type=int)
    p.add_argument("y", type=int)
    p.add_argument("--right", action="store_true")
    p.add_argument("--hold", type=int, default=80)
    p = sub.add_parser("move")
    p.add_argument("x", type=int)
    p.add_argument("y", type=int)
    p = sub.add_parser("drag")
    for a in ("x1", "y1", "x2", "y2"):
        p.add_argument(a, type=int)
    p.add_argument("--ms", type=int, default=400)
    p.add_argument("--right", action="store_true")
    p = sub.add_parser("key")
    p.add_argument("name")
    p.add_argument("--hold", type=int, default=60)
    p = sub.add_parser("type")
    p.add_argument("text")
    p = sub.add_parser("log")
    p.add_argument("--grep")
    p.add_argument("--wait")
    p.add_argument("--timeout", type=float, default=30)
    sub.add_parser("kill")
    sub.add_parser("pid")
    a = ap.parse_args()

    if a.cmd == "launch":
        others = [w for w in windows_titled(WINDOW_TITLE)]
        if others:
            for hwnd, pid, name in others:
                print(f"window titled {WINDOW_TITLE!r}: hwnd {hwnd:#x} pid {pid} {name}", file=sys.stderr)
            raise SystemExit("refusing to launch: the original quits when a 'FishingChamp' window exists "
                             "(close the rewrite / that window first)")
        if client_pids():
            raise SystemExit("refusing to launch: FishingChamp_local.exe is already running")
        if a.backup_dir:
            a.backup_dir.mkdir(parents=True, exist_ok=True)
            stamp = time.strftime("%Y%m%d_%H%M%S")
            for name in ("Log.txt", "nb.log"):
                src = VSTORE / name
                if src.exists():
                    dst = a.backup_dir / f"{stamp}_{name}"
                    if not dst.exists():
                        shutil.copy2(src, dst)
        # The exe loads its DLLs from its own folder (the RE copies) and its data from the
        # working directory (the install). Nothing is written into the install folder by us.
        proc = subprocess.Popen([str(a.exe)], cwd=str(a.game_dir))
        print(f"started pid {proc.pid}")
        return 0
    if a.cmd == "wait-window":
        t0 = time.time()
        while time.time() - t0 < a.timeout:
            hwnd = client_window()
            if hwnd:
                print(f"hwnd {hwnd:#x} client {client_rect(hwnd)}")
                return 0
            time.sleep(0.5)
        print("timeout", file=sys.stderr)
        return 1
    if a.cmd == "log":
        if a.wait:
            t0 = time.time()
            while time.time() - t0 < a.timeout:
                lines = read_log()
                hit = [line for line in lines if a.wait in line]
                if hit:
                    print(hit[-1])
                    return 0
                time.sleep(0.5)
            print(f"timeout waiting for {a.wait!r}", file=sys.stderr)
            return 1
        for line in read_log():
            if not a.grep or a.grep in line:
                print(line)
        return 0
    if a.cmd == "kill":
        pids = client_pids()
        for pid in pids:
            subprocess.run(["taskkill", "/PID", str(pid), "/F"], capture_output=True)
        print(f"killed {pids}")
        return 0
    if a.cmd == "pid":
        print(client_pids())
        return 0

    hwnd = need_window()
    if a.cmd == "shot":
        shot(hwnd, a.file, a.force)
    elif a.cmd == "click":
        click(hwnd, a.x, a.y, a.right, a.hold)
    elif a.cmd == "move":
        foreground(hwnd)
        move_to(hwnd, a.x, a.y)
    elif a.cmd == "drag":
        drag(hwnd, a.x1, a.y1, a.x2, a.y2, a.ms, a.right)
    elif a.cmd == "key":
        key(hwnd, a.name, a.hold)
    elif a.cmd == "type":
        type_text(hwnd, a.text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
