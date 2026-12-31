"""Serve signed fixtures on IPv4 loopback only. No private keys are written."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import json
import os
import shutil
import socketserver
import subprocess
import sys
import tempfile
import threading
import time

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tool"))
from sign_manifest import Publisher, sha256


class Server(ThreadingHTTPServer):
    server_bind = socketserver.TCPServer.server_bind  # No reverse DNS lookup.


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        name = self.path.lstrip("/")
        self.server.requests.append((name, time.monotonic()))
        data = self.server.files.get(name)
        if data is None:
            self.send_error(404)
            return
        if name in ("slow/manifest.json", "cancel/dnc.exe"):
            time.sleep(5)
        if name in ("mirror/manifest.json", "backup/manifest.json"):
            time.sleep(0.150)
        if name == "fast/manifest.json":
            time.sleep(0.020)
        try:
            self.send_response(200)
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            if name in ("disconnect/dnc.exe", "disconnect/dnc_config.exe"):
                self.wfile.write(data[:len(data)//2])
                self.close_connection = True
            else:
                self.wfile.write(data)
        except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):
            pass


def fixtures(key):
    files = {}
    game, config = b"new game", b"new config"
    for mode in ("ok", "same", "slow", "bad", "short", "long", "corrupt", "cancel", "disconnect", "mirror", "backup", "fast", "alternate"):
        payload = dict(version={"same": "0.3.0", "cancel": "0.5.0"}.get(mode, "0.4.0"),
                       dnc_file="dnc.exe", dnc_sha256=sha256(game).hex(), dnc_size=len(game),
                       config_file="dnc_config.exe", config_sha256=sha256(config).hex(), config_size=len(config),
                       notes_zh="新版本", notes_ja="更新", notes_en="New release")
        body = json.dumps(payload, ensure_ascii=False).encode()
        files[mode + "/manifest.json"] = body + (b" " if mode == "bad" else b"")
        files[mode + "/manifest.sig"] = key.sign(body)
        files[mode + "/dnc.exe"] = {"short": game[:-1], "long": game+b"!"}.get(mode, game)
        files[mode + "/dnc_config.exe"] = b"bad config" if mode == "corrupt" else config
    return files


def main(exe):
    with Publisher() as key, Server(("127.0.0.1", 0), Handler) as server, \
            tempfile.TemporaryDirectory(dir=exe.parent.parent, prefix="update-") as work:
        server.files = fixtures(key)
        server.requests = []
        root = Path(work)
        (root / "game").mkdir()
        target = root / "game/dnc.exe"
        shutil.copyfile(exe, target)
        for name in ("manifest.json", "manifest.sig"):
            (root / name).write_bytes(server.files["ok/" + name])
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            base = f"http://127.0.0.1:{server.server_address[1]}"
            result = subprocess.run([target, base, key.export()], cwd=root, capture_output=True, timeout=40,
                           env=dict(os.environ, DNC_NO_UPDATE="1"), creationflags=subprocess.CREATE_NO_WINDOW)
            print(result.stdout.decode(), result.stderr.decode(), flush=True)
            if result.returncode:
                raise SystemExit(result.returncode)
            paths = [p for p, _ in server.requests]
            fast, slow = ([t for p,t in server.requests if p == name + "/manifest.json"]
                          for name in ("fast", "slow"))
            assert len(fast) == len(slow) == 18
            gaps = [abs(x-y) for x,y in zip(fast, slow)]
            assert max(gaps) < 0.150, gaps
            print(f"{len(fast)} simultaneous requests per source, max arrival gap {max(gaps)*1000:.2f} ms")
            for name in ("dnc.exe", "dnc_config.exe"):
                assert paths.index("disconnect/" + name) < paths.index("mirror/" + name)
                assert "backup/" + name not in paths
        finally:
            server.shutdown()
            thread.join()


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve())
