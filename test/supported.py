"""Headless package smoke tests, with a separate desktop and clean files per game."""
from __future__ import annotations

import argparse
import csv
import ctypes as ct
from ctypes import wintypes as win
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tool"))
from private_window import K, U, api, run_private

GAMES = ("dlw", "hsob", "thrss", "bsm", "gml", "ibp", "th_ad", "iefh")
# Disabled until ph3sx encrypted archives and dialect support land; move into GAMES to unlock.
PENDING_PH3SX = ("sp", "tk_ep", "tcl", "fnpc")
ROUTES = {"dlw": "dlw-replay1", "hsob": "hsob-scene"}
HEAD = ["case", "status", "frames", "stage_frames", "replay", "created", "played", "live",
        "root_errors", "script_errors", "missing_files", "elapsed_ms", "detail"]


def verify_worker() -> None:
    def desktop_name(handle: int) -> str:
        buf = ct.create_unicode_buffer(512)
        length = win.DWORD()
        query = api(U, "GetUserObjectInformationW", win.BOOL, win.HANDLE, ct.c_int,
                    ct.c_void_p, win.DWORD, ct.c_void_p)
        if not handle or not query(handle, 2, buf, ct.sizeof(buf), ct.byref(length)):
            raise ct.WinError(ct.get_last_error())
        return buf.value

    thread = api(K, "GetCurrentThreadId", win.DWORD)()
    current = api(U, "GetThreadDesktop", win.HANDLE, win.DWORD)(thread)
    active = api(U, "OpenInputDesktop", win.HANDLE, win.DWORD, win.BOOL, win.DWORD)(0, False, 1)
    try:
        name = desktop_name(current)
        if not name.startswith("WooStress") or name == desktop_name(active):
            raise RuntimeError("not an isolated desktop")
    finally:
        if active:
            api(U, "CloseDesktop", win.BOOL, win.HANDLE)(active)
    mask, system = ct.c_size_t(), ct.c_size_t()
    process = api(K, "GetCurrentProcess", win.HANDLE)()
    if not api(K, "GetProcessAffinityMask", win.BOOL, win.HANDLE, ct.c_void_p, ct.c_void_p)(
            process, ct.byref(mask), ct.byref(system)) or mask.value.bit_count() < 2:
        raise RuntimeError("multi-core process affinity required")
    print(name, "affinity", hex(mask.value), flush=True)


def link_or_copy(src: str | os.PathLike[str], dst: str | os.PathLike[str]) -> str:
    try:
        os.link(src, dst)
        return os.fspath(dst)
    except OSError:
        return shutil.copyfile(src, dst)


def replace_once(path: Path, before: bytes, after: bytes) -> None:
    raw = path.read_bytes()
    if raw.startswith(b"\xff\xfe"):
        before = before.decode("ascii").encode("utf-16le")
        after = after.decode("ascii").encode("utf-16le")
    if raw.count(before) != 1:
        raise ValueError(f"unexpected script revision in {path.name}")
    updated = raw.replace(before, after)
    path.unlink()
    path.write_bytes(updated)


def game_over(folder: Path, choice: str) -> None:
    # Only edit the disposable copy. Keep the original BGM and scene ownership code.
    script = folder / "script"
    replace_once(script / "Package.dnh", b"CallTitleScene(-1);",
                 b'StartScript(LoadScript("script/Package/Package_StageScene.dnh"));')
    replace_once(script / "Package/Package_StageScene.dnh", b"My_StartStage(false);",
                 b'My_StartStage(false); if (!GetCommonData("test_down", false)) {'
                 b'SetCommonData("test_down", true); loop(120) { yield; } '
                 b'SetAreaCommonData("GetPlayer","State",1); }')
    result = b"RESULT_RETRY" if choice == "retry" else b"RESULT_END"
    end = script / "default_system/Default_EndScene.dnh"
    replace_once(end, b"TMenu();", b"TestChoice();")
    task = ("\r\ntask TestChoice { WriteLog(\"原文 X:/test/log\"); loop(60) { yield; } SetScriptResult("
            + result.decode("ascii") + "); CloseScript(GetOwnScriptID()); }\r\n")
    raw = end.read_bytes()
    end.unlink()
    end.write_bytes(raw + task.encode("utf-16le"))


def prepare(game: str, folder: Path, exe: Path, case: str) -> list[str]:
    source = ROOT / "playtest" / game
    if game == "th_ad":
        source /= "th_ad_v.1.10a"
    for filename in ("th_dnh.def", "config.dat", "DLW.dat"):
        if (source / filename).is_file():
            link_or_copy(source / filename, folder / filename)
    for part in ("script", "resource", "languages", "data"):
        if (source / part).is_dir():
            if game == "hsob" and part == "script":
                shutil.copytree(source / "script/th_hsob", folder / "script/th_hsob",
                                ignore=shutil.ignore_patterns("data"), copy_function=link_or_copy)
            else:
                shutil.copytree(source / part, folder / part, copy_function=link_or_copy)
    if game == "dlw":
        (folder / "replay").mkdir()
        link_or_copy(source / "replay/DLW_replay1.dat", folder / "replay/DLW_replay1.dat")
    if game == "th_ad" and case != game:
        game_over(folder, case)
    link_or_copy(exe, folder / "dnc.exe")
    args = [str(folder / "dnc.exe"), "--headless", "--mute=1"]
    if case == "title":
        # The executor clears scripted keys at stage entry. Choose Game Start
        # at the title's own dispatch point after the Game Over transition.
        replace_once(folder / "script/Package/Package_TitleScene.dnh",
                     b"if(key==0&&GetVirtualKeyState(VK_OK)==KEY_PUSH){", b"if(key==0){")
    if case == "thrss-menu":
        shutil.copyfile(ROOT / "tool/thrss-menu.keys", folder / "route.keys")
        return args + ["--keys", "route.keys", "--menu-only", "--frames", "2000"]
    if game in ROUTES:
        shutil.copyfile(ROOT / "tool" / (ROUTES[game] + ".keys"), folder / "route.keys")
        args += ["--keys", "route.keys"]
    if game == "dlw":
        return args + ["--stage-frames", "2000", "--frames", "4200"]
    if game == "hsob":
        return args + "--live-stage --hold-shot --stage-seed 12345 --stage-frames 180 --frames 1800".split()
    return args + ["--frames", "1200" if game == "th_ad" else "900"]


def decode(data: bytes) -> str:
    if data.startswith((b"\xff\xfe", b"\xfe\xff")):
        return data.decode("utf-16", "replace")
    try:
        return data.decode("utf-8-sig")
    except UnicodeDecodeError:
        return data.decode("cp932", "replace")


def run_case(game: str, case: str, folder: Path, exe: Path, out: Path, timeout: int) -> list[str]:
    args = prepare(game, folder, exe, case)
    env = {k: v for k, v in os.environ.items() if not k.startswith(("DNC_", "DNC_"))}
    env.update(DNC_NO_UPDATE="1", DNC_AUDIO_TRACE="1", DNC_AUDIO_LIFETIME="1", DNC_ORDER_SEED="12345")
    print(case, args[1:], flush=True)
    issues = []
    trace = out / (case + ".txt")
    with trace.open("wb") as log:
        try:
            result = subprocess.run(args, cwd=folder, stdout=log, stderr=subprocess.STDOUT, env=env,
                                    timeout=timeout, creationflags=subprocess.CREATE_NO_WINDOW)
            if result.returncode:
                issues.append(f"exit {result.returncode}")
        except subprocess.TimeoutExpired:
            issues.append(f"timeout {timeout}s")
    text = decode(trace.read_bytes())
    source = folder / "dnc.log"
    log_text = ""
    if source.exists():
        shutil.copyfile(source, out / (case + ".log"))
        log_text = decode(source.read_bytes())
    package = re.search(rb"(?m)^package\.script\.main\s*=\s*([^\r\n]+)", (folder / "th_dnh.def").read_bytes())
    if (not package or decode(package[1]).strip().lower() not in log_text.replace("\\", "/").lower()
            or "Package script: [" not in log_text or "Application finalized." not in log_text):
        issues.append("missing package or shutdown log")
    summary = re.search(r"^headless frames=.*", text, re.M)
    fields = dict(re.findall(r"(\w+)=(\S+)", summary[0])) if summary else {}
    steps = fields.get("stage_frames", "")
    if fields.get("state") != "running" or not int(fields.get("script_threads", 0)):
        issues.append("bad state")
    if game in ROUTES:
        if steps != ("2000" if game == "dlw" else "180"):
            issues.append("stage progress")
        if game == "dlw" and fields.get("replay") != "1":
            issues.append("replay")
    elif fields.get("frames") != args[-1]:
        issues.append("short run")
    shutdown = re.findall(r"^audio_shutdown live=(\d+)", text, re.M)
    if shutdown != ["0"]:
        issues.append("live handles or missing census")
    lines = log_text.splitlines()
    if (len(lines) < 3 or not re.search(r"\[INFO\]\[app\] Danmakufu: New Classic \S+ \([^)]+\)", lines[0])
            or "[INFO][config] screen_mode=" not in lines[1] or " package_script=[" not in lines[1]
            or "[INFO][config] backend=" not in lines[2] or "headless=true" not in lines[2]
            or not re.search(r" game_mode=auto effective_game_mode=(woo|ph3|ph3sx|zlabel) ", lines[2])):
        issues.append("missing startup fingerprint or config")
    if any(re.search(r"(?i)[a-z]:[/\\]|Users[/\\]|(?:^|[\s\[\x22])(?:\\\\|//)\w", line)
           for line in lines if "[INFO][script]" not in line):
        issues.append("absolute path in engine log")
    if case in ("retry","title") and "[INFO][script] 原文 X:/test/log" not in log_text:
        issues.append("script channel or message changed")
    errors = [line for line in (text + "\n" + log_text).splitlines() if re.search(
        r"\[ERROR\]|script (?:error|failure)|runtime error:|スクリプトエラー|エラーが発生|audio (play|decode) failed", line, re.I)]
    roots = log_text.count("[/]")
    if roots or errors:
        issues.append("log errors")
    if case == "thrss-menu":
        warnings = log_text.count("Sound reservation could not be started.")
        starts = re.findall(r"^audio_event frame=(\d+).*started=1 file=menu(select|decide|cancel)\.ogg\s*$",
                            text, re.M)
        print(case, "menu_starts", len(starts), "reservation_failures", warnings, flush=True)
        if warnings:
            issues.append(f"{warnings} failed sound reservations")
        # The first OK skips the intro. Each subsequent press must start its own SE
        # before the next press, including the delayed cancel on leaving options.
        keys = (folder / "route.keys").read_text(encoding="ascii").splitlines()[1:]
        presses = [(int(frame), key) for frame, key in (line.split() for line in keys)]
        if steps != "0" or len(presses) < 28 or int(fields.get("audio_voices_played", 0)) < 29:
            issues.append("incomplete menu audio route")
        if len(starts) != len(presses):
            issues.append(f"expected BGM and {len(presses)} menu sounds, got {len(starts)} menu sounds")
        else:
            for i, ((frame, key), (start, sound)) in enumerate(zip(presses, starts)):
                end = presses[i + 1][0] if i + 1 < len(presses) else int(args[-1])
                expected = {"OK": "decide", "CANCEL": "cancel"}.get(key, "select")
                if sound != expected or not frame <= int(start) < end:
                    issues.append(f"expected {expected} at frame {frame}, got {sound} at {start}")
                    break
    if game == "th_ad" and case != game:
        play = re.findall(r"^audio_event frame=(\d+).*started=1 file=22\.mp3\s*$", text, re.M)
        stop = re.findall(r"^audio_stop frame=(\d+) deleted=1 playing=0 file=22\.mp3\s*$", text, re.M)
        print(case, "22.mp3", play, stop, flush=True)
        if len(play) != 1 or len(stop) != 1 or not 58 <= int(stop[0])-int(play[0]) <= 63:
            issues.append("Game Over sound lifetime")
        if case == "retry" and log_text.count("Player script: [") < 2:
            issues.append("stage did not restart")
        if case == "title":
            theme = re.search(r"^audio_event frame=(\d+).*started=1 file=1\.mp3\s*$", text, re.M)
            if not theme or stop != [theme[1]] or "rank_selectBG.png" not in log_text:
                issues.append("title or Game Start not reached")
    return [case, "FAIL" if issues else "PASS", fields.get("frames", ""), steps, fields.get("replay", ""),
            fields.get("audio_voices_created", ""), fields.get("audio_voices_played", ""),
            ",".join(shutdown), str(roots), str(len(errors)), str(log_text.count("Cannot open file")),
            fields.get("elapsed_ms", ""), " / ".join(issues)]


def routes(selection: str):
    for game in GAMES if selection == "all" else (selection,):
        yield game, game
        if game == "thrss":
            yield game, "thrss-menu"
        if game == "th_ad":
            yield game, "retry"
            yield game, "title"


def read_summary(path: Path, selection: str) -> list[list[str]]:
    with path.open(encoding="utf8", newline="") as stream:
        reader = csv.reader(stream)
        if next(reader, None) != HEAD:
            raise ValueError("Unexpected supported-game summary header")
        rows = list(reader)
    if (any(len(row) != len(HEAD) for row in rows)
            or [row[0] for row in rows] != [case for _, case in routes(selection)]):
        raise ValueError("Missing, duplicate or out-of-order game results")
    return rows


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", choices=(*GAMES, *PENDING_PH3SX, "all"), default="all", nargs="?")
    parser.add_argument("--exe", type=Path, default=ROOT / "build/bin/dnc.exe")
    parser.add_argument("--timeout", type=int, default=90)
    parser.add_argument("--worker", type=Path, help=argparse.SUPPRESS)
    opts = parser.parse_args()
    if opts.timeout <= 0:
        parser.error("timeout must be positive")
    if opts.worker is None:
        parent = ROOT / "build"
        out = Path(tempfile.mkdtemp(prefix="supported-", dir=parent))
        print(out, flush=True)
        args = [sys.executable, "-B", str(Path(__file__).resolve()), opts.game, "--exe",
                str(opts.exe.resolve()), "--timeout", str(opts.timeout), "--worker", str(out)]
        run_private(args, ROOT, out / "worker.txt",
                    len(list(routes(opts.game))) * (opts.timeout + 90) + 60)
        results = read_summary(out / "summary.csv", opts.game)
        for row in results:
            print(*row)
        return int(any(row[1] != "PASS" for row in results))
    verify_worker()
    with (opts.worker / "summary.csv").open("w", encoding="utf8", newline="") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(HEAD)
        for game, case in routes(opts.game):
            try:
                with tempfile.TemporaryDirectory(dir=opts.worker) as tmp:
                    row = run_case(game, case, Path(tmp), opts.exe, opts.worker, opts.timeout)
            except (OSError, ValueError) as error:
                row = [case, "FAIL", *([""] * (len(HEAD)-3)), str(error)]
            writer.writerow(row)
            stream.flush()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
