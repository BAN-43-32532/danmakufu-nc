"""Exercise only a copied dnc_config.exe on a new, non-input Windows desktop."""

import ctypes as ct
from ctypes import wintypes as win
from pathlib import Path
import os
import struct
import shutil
import subprocess
import sys
import tempfile
import time
import uuid

ROOT = Path(__file__).resolve().parents[1]
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / "tool"))
from private_window import U, Pi, Si, api, close, endDesk, newDesk, spawn, stop, wait

callback = ct.WINFUNCTYPE(win.BOOL, win.HWND, win.LPARAM)
enumerate_desktop = api(U, "EnumDesktopWindows", win.BOOL, win.HANDLE, callback, win.LPARAM)
pid_for = api(U, "GetWindowThreadProcessId", win.DWORD, win.HWND, ct.POINTER(win.DWORD))
send = api(U, "SendMessageTimeoutW", win.LPARAM, win.HWND, win.UINT,
           win.WPARAM, win.LPARAM, win.UINT, win.UINT, ct.POINTER(win.WPARAM))
visible = api(U, "IsWindowVisible", win.BOOL, win.HWND)
post = api(U, "PostMessageW", win.BOOL, win.HWND, win.UINT, win.WPARAM, win.LPARAM)
exit_code = api(ct.windll.kernel32, "GetExitCodeProcess", win.BOOL, win.HANDLE, ct.POINTER(win.DWORD))


process_times = api(ct.windll.kernel32, "GetProcessTimes", win.BOOL, win.HANDLE,
                    *([ct.POINTER(win.FILETIME)] * 4))


def cpu_seconds(process: int) -> float:
    times = [win.FILETIME() for _ in range(4)]
    if not process_times(process, *(ct.byref(t) for t in times)):
        raise ct.WinError(ct.get_last_error())
    return sum((t.dwHighDateTime << 32) + t.dwLowDateTime for t in times[2:]) / 1e7


titles = {"en": "Danmakufu: New Classic Config", "zh-CN": "弹幕风：新典 设置", "ja": "Danmakufu: New Classic 設定"}
native_keys = {"bLogFile", "bLogWindow", "bMouseVisible", "fpsType", "mapKey", "mapKey_size",
               "modeScreen", "padIndex", "sizeWindow", "version"}


def records(path: Path, fixture: Path | None = None) -> dict[str, bytes]:
    with path.open("rb") as stream:
        def block() -> bytes:
            size = int.from_bytes(stream.read(4), "little")
            data = stream.read(size)
            assert len(data) == size
            return data

        assert stream.read(16) == b"RecordBufferFile"
        count = int.from_bytes(stream.read(4), "little")
        result = {}
        selected = []
        for _ in range(count):
            tag = stream.read(1)
            assert tag
            key = block().decode("ascii")
            value = block()
            result[key] = value
            if key in native_keys:
                selected.append(tag + struct.pack("<I", len(key)) + key.encode() + struct.pack("<I", len(value)) + value)
        if fixture:
            fixture.write_bytes(b"RecordBufferFile" + struct.pack("<I", len(selected)) + b"".join(selected))
        assert len(result) == count and not stream.read(1)
        return result


def cli(exe: Path, *tokens: str, code: int = 0) -> bytes:
    proc = subprocess.run([exe, *tokens], cwd=exe.parent, timeout=40,
                          creationflags=subprocess.CREATE_NO_WINDOW, capture_output=True)
    assert proc.returncode == code, (tokens, proc.returncode, proc.stderr)
    return proc.stdout


def caption(hwnd: int) -> str:
    text = ct.create_unicode_buffer(256)
    result = win.WPARAM()
    if not send(hwnd, 0xD, len(text), ct.addressof(text), 2, 5000, ct.byref(result)):
        raise RuntimeError("SDL window not responding")
    return text.value


def drag_window(hwnd: int, process: int, title: str) -> None:
    """Exercise SDL's real Win32 modal timer without touching the system pointer."""
    rect = win.RECT()
    bounds = api(U, "GetWindowRect", win.BOOL, win.HWND, ct.POINTER(win.RECT))
    move = api(U, "MoveWindow", win.BOOL, win.HWND, win.INT, win.INT, win.INT, win.INT, win.BOOL)
    assert bounds(hwnd, ct.byref(rect))
    width, height = rect.right - rect.left, rect.bottom - rect.top
    assert post(hwnd, 0x0231, 0, 0)  # WM_ENTERSIZEMOVE
    # An unmoving drag is the critical case. No input wakes a nested event wait.
    if wait(process, 20000) == 0:
        code = win.DWORD()
        assert exit_code(process, ct.byref(code))
        raise RuntimeError(f"exit while dragging: {code.value:#x}")
    assert caption(hwnd) == title
    for delta in (4, 12, 24, 0):
        assert move(hwnd, rect.left + delta, rect.top, width + delta, height + delta, True)
        time.sleep(0.12)
        assert caption(hwnd) == title
    assert post(hwnd, 0x0232, 0, 0)  # WM_EXITSIZEMOVE
    assert bounds(hwnd, ct.byref(rect))
    assert (rect.right - rect.left, rect.bottom - rect.top) == (width, height)
    print("modal drag, move and resize passed", flush=True)


def exercise(exe: Path, theme: str, lang: str) -> None:
    os.environ["DNC_CONFIG_THEME"] = theme
    cli(exe, "--ui_language=" + lang, "--mute=0", "--auto_update=1")
    desktop = "DncConfig" + uuid.uuid4().hex
    handle = newDesk(desktop, None, None, 0, 0x10000000, None)
    if not handle:
        raise ct.WinError(ct.get_last_error())
    info, start = Pi(), Si()
    start.cb = ct.sizeof(start)
    start.desktop = desktop
    windows: list[int] = []

    @callback
    def window(hwnd: int, _: int) -> bool:
        pid = win.DWORD()
        pid_for(hwnd, ct.byref(pid))
        if pid.value == info.pid and visible(hwnd):
            windows.append(hwnd)
        return True

    try:
        cmd = ct.create_unicode_buffer(subprocess.list2cmdline([str(exe)]))
        if not spawn(str(exe), cmd, None, None, False, subprocess.CREATE_NO_WINDOW,
                     None, str(exe.parent), ct.byref(start), ct.byref(info)):
            raise ct.WinError(ct.get_last_error())
        limit = time.monotonic() + 45
        while time.monotonic() < limit:
            windows.clear()
            enumerate_desktop(handle, window, 0)
            hwnd = next((w for w in windows if caption(w) == titles[lang]), None)
            if hwnd:
                break
            assert wait(info.proc, 50) != 0, "early exit"
        else:
            raise TimeoutError((lang, theme))
        time.sleep(0.5)
        if theme == "light" and lang == "en":
            drag_window(hwnd, info.proc, titles[lang])
        start_time = time.monotonic()
        start_cpu = cpu_seconds(info.proc)
        time.sleep(1.25)
        idle = 100 * (cpu_seconds(info.proc) - start_cpu) / (time.monotonic() - start_time)
        assert caption(hwnd) == titles[lang]
        assert post(hwnd, 0x10, 0, 0)
        assert wait(info.proc, 10000) == 0, (lang, theme, "hung")
        result = win.DWORD()
        assert exit_code(info.proc, ct.byref(result)) and result.value == 0, result.value
        assert cli(exe, "--get-mute") == b"mute=0\r\n"
        settings = records(exe.parent / "dnc_config.dat")
        assert settings["auto_update"] == b"\x01"
        assert settings["ui_language"] == lang.encode()
        assert not (exe.parent / "config.dat").exists()
        print(theme, lang, f"close=0 idle={idle:.2f}% of one CPU", flush=True)
    finally:
        if info.proc:
            if wait(info.proc, 0) != 0:
                stop(info.proc, 1)
                wait(info.proc, 5000)
            close(info.proc)
        if info.thread:
            close(info.thread)
        endDesk(handle)


def main() -> None:
    api(U, "SetThreadDpiAwarenessContext", win.HANDLE, win.HANDLE)(-4)
    with tempfile.TemporaryDirectory(dir=ROOT / "build", prefix="mute-ui-") as tmp:
        exe = Path(tmp) / "dnc_config.exe"
        shutil.copyfile(ROOT / "build/bin/dnc_config.exe", exe)
        data = exe.read_bytes()
        pe = struct.unpack_from("<I", data, 60)[0]
        assert data[pe:pe+4] == b"PE\0\0" and struct.unpack_from("<H", data, pe+4)[0] == 0x8664
        for theme in ("light", "dark"):
            for lang in titles:
                exercise(exe, theme, lang)
        native = exe.parent / "config.dat"
        assert not native.exists()
        # Copy only the ten native records into the legacy fixture.
        records(exe.parent / "dnc_config.dat", native)
        snapshot = native.read_bytes()
        assert set(records(native)) == native_keys
        assert cli(exe, "--get-ui-theme") == b"ui_theme=auto\n"
        os.environ.pop("DNC_CONFIG_THEME", None)
        for theme in ("light", "dark", "auto"):
            assert cli(exe, "--ui-theme=" + theme) == b""
            assert cli(exe, "--get-ui-theme") == f"ui_theme={theme}\n".encode()
            assert records(exe.parent / "dnc_config.dat")["ui_theme"] == theme.encode()
            assert native.read_bytes() == snapshot
        cli(exe, "--ui-theme=bogus", code=2)
        assert cli(exe, "--get-ui-theme") == b"ui_theme=auto\n"
        assert cli(exe, "--get-hdr") == (
            b"hdr_mode=off hdr_style=danmaku_glow hdr_black_nits=auto hdr_paper_white=auto hdr_peak_nits=auto "
            b"hdr_boost=100 hdr_saturation=100 hdr_ui_nits=auto\n")
        cli(exe, "--window-size=2880x2160", "--hdr-paper-white=auto", "--hdr-peak-nits=auto")
        assert cli(exe, "--get-window-size") == b"window_size=2880x2160\n"
        assert int.from_bytes(records(exe.parent / "dnc_config.dat")["sizeWindow"], "little") == 5
        for bad in ("319x240", "3841x2160", "640x2161", "640X480", "640x480x"):
            cli(exe, "--window-size=" + bad, code=2)
        cli(exe, "--window-size=960x720")
        assert int.from_bytes(records(exe.parent / "dnc_config.dat")["sizeWindow"], "little") == 2
        assert cli(exe, "--get-window-size") == b"window_size=\n"
        cli(exe, "--window-size=1440x1080")
        assert cli(exe, "--get-window-size") == b"window_size=1440x1080\n"
        cli(exe, "--window-size=")
        assert cli(exe, "--get-window-size") == b"window_size=\n"
        assert native.read_bytes() == snapshot
        cli(exe, "--hdr-mode=auto", "--hdr-style=vivid_arcade", "--hdr-paper-white=240",
            "--hdr-black-nits=0.07", "--hdr-peak-nits=10000", "--hdr-boost=160", "--hdr-saturation=110",
            "--hdr-ui-nits=180", "--sprite-filter=bicubic")
        for bad in ("--hdr-mode=maybe", "--hdr-style=off", "--hdr_paper_white=79",
                    "--hdr-peak-nits=10001", "--hdr-boost=201", "--hdr-saturation=49",
                    "--hdr-ui-nits=501", "--sprite-filter=cubic"):
            cli(exe, bad, code=2)
        assert cli(exe, "--get-hdr") == (
            b"hdr_mode=auto hdr_style=vivid_arcade hdr_black_nits=0.07 hdr_paper_white=240 hdr_peak_nits=10000 "
            b"hdr_boost=160 hdr_saturation=110 hdr_ui_nits=180\n")
        assert records(exe.parent / "dnc_config.dat")["sprite_filter"] == b"bicubic"
        assert native.read_bytes() == snapshot
        assert cli(exe, "--get-backend") == b"backend=auto\r\n"
        available = dict(row.split(b"=") for row in cli(exe, "--list-backends").splitlines())
        assert available.keys() == {b"auto", b"d3d11", b"d3d12", b"vulkan"}
        for name, enabled in available.items():
            arg = "--backend=" + name.decode()
            if enabled == b"1":
                cli(exe, arg)
                assert cli(exe, "--get-backend") == b"backend=" + name + b"\r\n"
            else:
                cli(exe, arg, code=2)
        cli(exe, "--backend=auto", "--disable-ime=0", "--mute=1", "--vsync=1", "--gpu=integrated",
            "--filter=easu", "--sprite_filter=point", "--cas=1", "--cas_sharpness=62",
            "--fxaa=1", "--fxaa_strength=75", "--pause-on-blur=0")
        assert cli(exe, "--get-mute") == b"mute=1\r\n"
        assert cli(exe, "--get-ime") == b"disable_ime=0\n"
        cli(exe, "--disable_ime=1")
        assert cli(exe, "--get-ime") == b"disable_ime=1\n"
        assert cli(exe, "--get-display") == b"vsync=1 gpu=integrated\r\n"
        assert cli(exe, "--get-graphics") == (
            b"sprite_filter=point filter=easu subpixel=1 separate_text=1 cas=1 cas_sharpness=62 fxaa=1 fxaa_strength=75\r\n")
        for lang, page, status, failure in (
            ("en", "auto", "Removed 0 files, freed 0 bytes, 0 failed.", "Check the executable and cache directories."),
            ("zh-CN", "cp936", "清除 0 个缓存文件，释放 0 字节，失败 0", "缓存操作失败，请检查执行器和缓存目录。"),
            ("ja", "cp932", "0 ファイルを削除、0 バイト解放、失敗 0 件", "実行ファイルとキャッシュフォルダーを確認してください。"),
        ):
            cli(exe, "--ui_language=" + lang, "--script_codepage=" + page)
            assert cli(exe, "--get-options") == f"ui_language={lang} script_codepage={page}\n".encode()
            result = cli(exe, "--clear-cache").decode()
            assert result == f"cache ok=1\r\n{status}\r\n"
            assert cli(exe, "--precompile-cache", code=1) == f"cache ok=0\r\n{failure}\r\n".encode()
            assert native.read_bytes() == snapshot
            print("CLI and cache", lang)


if __name__ == "__main__":
    main()
