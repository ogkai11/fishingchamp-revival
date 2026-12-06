"""L9: the window icon. Starts FishingChamp.exe (hidden WARP run of a short scenario, or attaches
to a running PID), finds its top-level window, and checks that the window class has a big and a
small icon (GCLP_HICON / GCLP_HICONSM) and that WM_GETICON answers. With --png the big icon is
rendered into a PNG (for the report). Exit 0 ok, 1 no icon, 2 usage / start failure.

    python -I tests/scenarios/l9_icon_check.py --exe build/win64/bin/Release/FishingChamp.exe \
        --profile-dir out/profiles/l9_icon --png out/shots/l9_icon/icon.png
    python -I tests/scenarios/l9_icon_check.py --pid 1234          # an already running window
"""
import argparse
import ctypes
import subprocess
import sys
import time
from ctypes import wintypes
from pathlib import Path

user32 = ctypes.WinDLL("user32", use_last_error=True)
gdi32 = ctypes.WinDLL("gdi32")
user32.GetClassLongPtrW.restype = ctypes.c_void_p
user32.GetClassLongPtrW.argtypes = [wintypes.HWND, ctypes.c_int]
user32.SendMessageTimeoutW.restype = ctypes.c_void_p
user32.SendMessageTimeoutW.argtypes = [wintypes.HWND, wintypes.UINT, ctypes.c_void_p, ctypes.c_void_p,
                                       wintypes.UINT, wintypes.UINT, ctypes.POINTER(ctypes.c_void_p)]
GCLP_HICON, GCLP_HICONSM = -14, -34
WM_GETICON, ICON_SMALL, ICON_BIG = 0x007F, 0, 1
WNDENUMPROC = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)


def windows_of(pid: int):
    found = []

    def cb(hwnd, _):
        p = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(p))
        if p.value == pid:
            buf = ctypes.create_unicode_buffer(256)
            user32.GetWindowTextW(hwnd, buf, 256)
            found.append((hwnd, buf.value))
        return True

    user32.EnumWindows(WNDENUMPROC(cb), 0)
    return found


def get_icon(hwnd, which):
    out = ctypes.c_void_p()
    user32.SendMessageTimeoutW(hwnd, WM_GETICON, which, None, 0x0002, 2000, ctypes.byref(out))
    return out.value or 0


def icon_png(hicon, path: Path, size=32):
    from PIL import Image
    hdc = user32.GetDC(None)
    mem = gdi32.CreateCompatibleDC(hdc)

    class BITMAPINFOHEADER(ctypes.Structure):
        _fields_ = [("biSize", wintypes.DWORD), ("biWidth", wintypes.LONG), ("biHeight", wintypes.LONG),
                    ("biPlanes", wintypes.WORD), ("biBitCount", wintypes.WORD), ("biCompression", wintypes.DWORD),
                    ("biSizeImage", wintypes.DWORD), ("biXPelsPerMeter", wintypes.LONG),
                    ("biYPelsPerMeter", wintypes.LONG), ("biClrUsed", wintypes.DWORD), ("biClrImportant", wintypes.DWORD)]

    bi = BITMAPINFOHEADER(ctypes.sizeof(BITMAPINFOHEADER), size, -size, 1, 32, 0, 0, 0, 0, 0, 0)
    bits = ctypes.c_void_p()
    gdi32.CreateDIBSection.restype = ctypes.c_void_p
    gdi32.CreateDIBSection.argtypes = [ctypes.c_void_p, ctypes.c_void_p, wintypes.UINT, ctypes.POINTER(ctypes.c_void_p),
                                       ctypes.c_void_p, wintypes.DWORD]
    gdi32.SelectObject.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    user32.DrawIconEx.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_void_p, ctypes.c_int,
                                  ctypes.c_int, wintypes.UINT, ctypes.c_void_p, wintypes.UINT]
    bmp = gdi32.CreateDIBSection(mem, ctypes.byref(bi), 0, ctypes.byref(bits), None, 0)
    gdi32.SelectObject(mem, bmp)
    user32.DrawIconEx(mem, 0, 0, hicon, size, size, 0, None, 3)
    raw = ctypes.string_at(bits, size * size * 4)
    img = Image.frombuffer("RGBA", (size, size), raw, "raw", "BGRA", 0, 1).convert("RGB")
    path.parent.mkdir(parents=True, exist_ok=True)
    img.resize((size * 4, size * 4), Image.NEAREST).save(path)
    gdi32.DeleteObject(ctypes.c_void_p(bmp))
    gdi32.DeleteDC(mem)
    user32.ReleaseDC(None, hdc)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", type=Path)
    ap.add_argument("--pid", type=int)
    ap.add_argument("--profile-dir", type=Path, default=Path("out/profiles/l9_icon"))
    ap.add_argument("--png", type=Path)
    a = ap.parse_args()
    proc = None
    if a.pid:
        pid = a.pid
    elif a.exe:
        script = a.profile_dir / "icon_wait.fcs"
        a.profile_dir.mkdir(parents=True, exist_ok=True)
        script.write_text("waitstate 1 10\nwait 240\nquit\n", encoding="utf-8")
        proc = subprocess.Popen([str(a.exe), "--warp", "--hidden", "--no-audio", "--fixed-dt", "0.0166667",
                                 "--profile-dir", str(a.profile_dir), "--scenario", str(script)])
        pid = proc.pid
    else:
        ap.error("--exe or --pid")
        return 2
    wins = []
    for _ in range(100):
        wins = [w for w in windows_of(pid) if w[1] == "FishingChamp"]
        if wins:
            break
        time.sleep(0.1)
    bad = 0
    if not wins:
        print(f"l9_icon_check: no 'FishingChamp' window of pid {pid}")
        bad = 1
    else:
        hwnd = wins[0][0]
        cls_big = user32.GetClassLongPtrW(hwnd, GCLP_HICON) or 0
        cls_small = user32.GetClassLongPtrW(hwnd, GCLP_HICONSM) or 0
        big, small = get_icon(hwnd, ICON_BIG), get_icon(hwnd, ICON_SMALL)
        print(f"l9_icon_check: pid {pid} hwnd 0x{hwnd:x}: class icon 0x{cls_big:x} small 0x{cls_small:x}, "
              f"WM_GETICON big 0x{big:x} small 0x{small:x}")
        if not (cls_big and cls_small and big and small):
            bad = 1
        elif a.png:
            icon_png(big, a.png)
            print(f"l9_icon_check: icon drawn to {a.png}")
    if proc is not None:
        try:
            proc.wait(timeout=60)
        except subprocess.TimeoutExpired:
            proc.kill()
    print("l9_icon_check: OK" if bad == 0 else "l9_icon_check: FAILED")
    return bad


if __name__ == "__main__":
    sys.exit(main())
