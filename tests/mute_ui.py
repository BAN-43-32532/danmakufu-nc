"""Exercise only a copied config.exe on a new, non-input Windows desktop."""

import ctypes as ct
from ctypes import wintypes as win
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import uuid

ROOT = Path(__file__).resolve().parents[1]
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / "tools"))
from private_window import U, Pi, Si, api, close, endDesk, newDesk, spawn, stop, wait

callback = ct.WINFUNCTYPE(win.BOOL, win.HWND, win.LPARAM)
enumerate_desktop = api(U, "EnumDesktopWindows", win.BOOL, win.HANDLE, callback, win.LPARAM)
enumerate_children = api(U, "EnumChildWindows", win.BOOL, win.HWND, callback, win.LPARAM)
window_id = api(U, "GetDlgCtrlID", ct.c_int, win.HWND)
pid_for = api(U, "GetWindowThreadProcessId", win.DWORD, win.HWND, ct.POINTER(win.DWORD))
send = api(U, "SendMessageTimeoutW", win.LPARAM, win.HWND, win.UINT,
           win.WPARAM, win.LPARAM, win.UINT, win.UINT, ct.POINTER(win.WPARAM))
get_item = api(U, "GetDlgItem", win.HWND, win.HWND, ct.c_int)
mute_id = 1125
bm_click = 0xF5
bm_getcheck = 0xF0
idok, idcancel = 1, 2


def message(hwnd, code):
    result = win.WPARAM()
    if not hwnd or not send(hwnd, code, 0, 0, 2, 5000, ct.byref(result)):
        raise RuntimeError("config control not responding")
    return result.value


def exercise(exe, initial, save):
    desktop = "WooConfig" + uuid.uuid4().hex
    handle = newDesk(desktop, None, None, 0, 0x10000000, None)
    if not handle:
        raise ct.WinError(ct.get_last_error())
    info, start = Pi(), Si()
    start.cb = ct.sizeof(start)
    start.desktop = desktop
    controls = {}

    @callback
    def child(hwnd, parent):
        if window_id(hwnd) == mute_id:
            controls["mute"], controls["dialog"] = hwnd, parent
        return True

    @callback
    def window(hwnd, _):
        pid = win.DWORD()
        pid_for(hwnd, ct.byref(pid))
        if pid.value == info.pid:
            enumerate_children(hwnd, child, hwnd)
        return True

    try:
        cmd = ct.create_unicode_buffer(subprocess.list2cmdline([str(exe)]))
        if not spawn(str(exe), cmd, None, None, False, subprocess.CREATE_NO_WINDOW,
                     None, str(exe.parent), ct.byref(start), ct.byref(info)):
            raise ct.WinError(ct.get_last_error())
        for _ in range(200):
            enumerate_desktop(handle, window, 0)
            if controls:
                break
            time.sleep(0.05)
        box = controls["mute"]
        assert message(box, bm_getcheck) == initial
        message(box, bm_click)
        assert message(box, bm_getcheck) == 1 - initial
        message(get_item(controls["dialog"], idok if save else idcancel), bm_click)
        assert wait(info.proc, 10000) == 0
        status = subprocess.check_output([str(exe), "--get-mute"], cwd=exe.parent,
                                         timeout=10, creationflags=subprocess.CREATE_NO_WINDOW)
        assert status.strip() == f"mute={1-initial if save else initial}".encode(), status
        print("save" if save else "cancel", status.decode().strip())
    finally:
        if info.proc:
            if wait(info.proc, 0) != 0:
                stop(info.proc, 1)
                wait(info.proc, 5000)
            close(info.proc)
        if info.thread:
            close(info.thread)
        endDesk(handle)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(dir=ROOT / "build", prefix="mute-ui-") as tmp:
        target = Path(tmp) / "config.exe"
        shutil.copyfile(ROOT / "build/bin/config.exe", target)
        exercise(target, 0, True)
        exercise(target, 1, False)
        exercise(target, 1, True)
