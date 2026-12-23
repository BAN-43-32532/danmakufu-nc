"""Exercise only a copied dnc_config.exe on a new, non-input Windows desktop."""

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
get_rect = api(U, "GetWindowRect", win.BOOL, win.HWND, ct.POINTER(win.RECT))
needs_paint = api(U, "GetUpdateRect", win.BOOL, win.HWND, ct.POINTER(win.RECT), win.BOOL)
visible = api(U, "IsWindowVisible", win.BOOL, win.HWND)
mute_id = 1125
bm_click = 0xF5
bm_getcheck = 0xF0
idok, idcancel = 1, 2
bm_getstate, bst_focus = 0xF2, 8
wm_activate, wm_close = 6, 0x10
post = api(U, "PostMessageW", win.BOOL, win.HWND, win.UINT, win.WPARAM, win.LPARAM)
exit_code = api(ct.windll.kernel32, "GetExitCodeProcess", win.BOOL, win.HANDLE, ct.POINTER(win.DWORD))


def message(hwnd, code, wp=0, lp=0):
    result = win.WPARAM()
    if not hwnd or not send(hwnd, code, wp, lp, 2, 5000, ct.byref(result)):
        raise RuntimeError("config control not responding")
    return result.value


def caption(hwnd):
    buf = ct.create_unicode_buffer(256)
    message(hwnd, 0xD, len(buf), ct.addressof(buf))
    return buf.value


def option_caption(hwnd):
    # Read the fourth ListView row through Windows accessibility, child IDs start at 1.
    class Child(ct.Structure):
        _fields_ = [("vt", ct.c_ushort), ("reserved", ct.c_ushort * 3), ("index", ct.c_long),
                    ("padding", ct.c_int * (3 if ct.sizeof(ct.c_void_p) == 8 else 1))]

    ptr = ct.c_void_p
    obj, name = ptr(), ptr()
    iid = uuid.UUID("618736e0-3c3d-11cf-810c-00aa00389b71").bytes_le
    get_object = api(ct.windll.oleacc, "AccessibleObjectFromWindow", ct.c_long,
                     win.HWND, win.DWORD, ptr, ct.POINTER(ptr))
    assert get_object(hwnd, 0xFFFFFFFC, iid, ct.byref(obj)) == 0
    table = ct.cast(obj, ct.POINTER(ct.POINTER(ptr))).contents
    try:
        get_name = ct.WINFUNCTYPE(ct.c_long, ptr, Child, ct.POINTER(ptr))(table[10])
        assert get_name(obj, Child(vt=3, index=4), ct.byref(name)) == 0 and name
        return ct.wstring_at(name)
    finally:
        ct.windll.oleaut32.SysFreeString(name)
        ct.WINFUNCTYPE(ct.c_ulong, ptr)(table[2])(obj)


def check_rows(controls):
    def bounds(item):
        rect = win.RECT()
        assert get_rect(controls[item], ct.byref(rect))
        return rect.top, rect.bottom

    top, bottom = bounds(idok)
    for item in (idcancel, 3, 1138):
        assert bounds(item) == (top, bottom), (item, bounds(item), (top, bottom))
    ref_top, ref_bottom = bounds(1003)
    for combo, label in ((1136, 1138), (1137, 1139), (1121, 1151), (1134, 1146), (1135, 1147), (1127, 1148)):
        y, end = bounds(combo)
        assert end - y == ref_bottom - ref_top, (combo, end - y, ref_bottom - ref_top)
        a, b = bounds(label)
        assert abs(a + b - y - end) <= 1, (combo, label, (y, end), (a, b))


def translate(controls, before, after):
    dialog = controls["dialog"]
    lang, page = controls[1136], controls[1137]
    labels = [("Config", "Mute", "Start Game", "Script Encoding", "Precompile Cache"),
              ("设置", "静音", "开始游戏", "脚本编码", "预编译缓存"),
              ("設定", "ミュート", "ゲーム開始", "スクリプト文字コード", "事前コンパイル")]
    assert message(controls[1004], 0x1004) == 12  # LVM_GETITEMCOUNT
    assert message(controls[1005], 0x1004) == 4
    assert message(lang, 0x147) == before
    assert message(page, 0x147) == (0, 2, 1)[before]
    assert caption(dialog).endswith(labels[before][0])
    message(page, 0x14E, (0, 2, 1)[after])
    for tab, language in enumerate((1, 2, 0, after)):
        message(controls[1000], 0x1330, tab)  # TCM_SETCURFOCUS selects and notifies the parent
        assert visible(controls[(1125, 1134, 1004, 1137)[tab]])
        message(lang, 0x14E, language)
        message(dialog, 0x111, 1136 | 1 << 16, lang)
        # Inspect repaint state before sending any further messages to the dialog.
        pending = [i for i, hwnd in controls.items() if visible(hwnd) and needs_paint(hwnd, None, False)]
        assert not pending, (tab, language, pending)
        check_rows(controls)
        row = option_caption(controls[1005])
        assert row == ("Check for updates on startup", "启动时检查更新", "起動時に更新を確認")[language], row
        assert message(page, 0x147) == (0, 2, 1)[after]
        texts = [caption(controls[i]) for i in (1125, 3, 1139, 1122)]
        assert caption(dialog).endswith(labels[language][0]) and texts == list(labels[language][1:]), texts
        links = caption(controls[1152])
        assert "https://lenen.vip/dnc" in links and "https://github.com/BAN-43-32532/danmakufu-nc/releases/latest" in links, links
    message(controls[1000], 0x1330, 0)
    print("language and encoding", before, "->", after, "update checkbox label verified")


def exercise(exe, initial, save, close_inactive=False, languages=None, updates=None):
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
        controls[window_id(hwnd)] = hwnd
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
            required = {"mute", 3, 1004, 1005, 1122, 1136, 1137, 1139, 1152}
            if required <= controls.keys() and visible(controls["dialog"]) and message(controls[1137], 0x146) == 3:
                break
            time.sleep(0.05)
        box = controls["mute"]
        options = controls[1005]
        def update_state():
            return message(options, 0x102C, 3, 0xF000) >> 12  # LVM_GETITEMSTATE
        if updates is not None:
            message(controls[1000], 0x1330, 3)
            assert update_state() == 1 + updates
            message(options, 0x100, 0x23)  # End
            message(options, 0x100, 0x20)  # Space
            assert update_state() == 2 - updates, update_state()
            message(controls[1000], 0x1330, 0)
        if languages:
            state = update_state()
            translate(controls, *languages)
            assert state == update_state()
        assert message(box, bm_getcheck) == initial
        message(box, bm_click)
        assert message(box, bm_getcheck) == 1 - initial
        if close_inactive:
            # Keep focus inside the child page when the dialog loses activation.
            assert message(box, bm_getstate) & bst_focus
            for code in (wm_activate, wm_close):
                if not post(controls["dialog"], code, 0, 0):
                    raise ct.WinError(ct.get_last_error())
        else:
            message(get_item(controls["dialog"], idok if save else idcancel), bm_click)
        assert wait(info.proc, 10000) == 0, "configuration process survived dialog close"
        result = win.DWORD()
        assert exit_code(info.proc, ct.byref(result)) and result.value == 0
        status = subprocess.check_output([str(exe), "--get-mute"], cwd=exe.parent,
                                         timeout=10, creationflags=subprocess.CREATE_NO_WINDOW)
        assert status.strip() == f"mute={1-initial if save else initial}".encode(), status
        action = "inactive close" if close_inactive else ("save" if save else "cancel")
        print(action, status.decode().strip())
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
    assert ct.windll.ole32.CoInitialize(None) in (0, 1)
    api(U, "SetThreadDpiAwarenessContext", win.HANDLE, win.HANDLE)(-4)  # Per-monitor v2 pixel coordinates
    with tempfile.TemporaryDirectory(dir=ROOT / "build", prefix="mute-ui-") as tmp:
        target = Path(tmp) / "dnc_config.exe"
        shutil.copyfile(ROOT / "build/bin/dnc_config.exe", target)
        exercise(target, 0, True, updates=True)
        exercise(target, 1, False, updates=False)
        exercise(target, 1, True, updates=False)
        exercise(target, 0, False, close_inactive=True)
        exercise(target, 0, True, languages=(0, 1), updates=True)
        exercise(target, 1, True, languages=(1, 2), updates=False)
        exercise(target, 0, False, languages=(2, 0))
        exercise(target, 0, True, languages=(2, 0))
        exercise(target, 1, False, languages=(0, 2))
        native = (target.parent / "config.dat").read_bytes()
        assert b"ui_language" not in native and b"script_codepage" not in native
        assert b"auto_update" not in native and b"ignored_update_version" not in native
        for lang, status in (("zh-CN", "清除"), ("ja", "ファイルを削除"), ("en", "Removed")):
            subprocess.run([target, "--ui_language=" + lang], cwd=tmp, check=True, timeout=60, creationflags=subprocess.CREATE_NO_WINDOW)
            result = subprocess.check_output([target, "--clear-cache"], cwd=tmp, timeout=60, creationflags=subprocess.CREATE_NO_WINDOW)
            assert status in result.decode("utf-8"), result
            print("localized cache status", lang)
    ct.windll.ole32.CoUninitialize()
