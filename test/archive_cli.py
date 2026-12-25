"""Check the archive tool's redirected output and per-entry diagnostics."""

import subprocess
import sys
import tempfile
from pathlib import Path


def main(exe: Path) -> None:
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)

        def run(*args: str, expected: int = 0) -> subprocess.CompletedProcess[bytes]:
            result = subprocess.run(
                [exe, *args], cwd=root, capture_output=True, creationflags=subprocess.CREATE_NO_WINDOW, timeout=15
            )
            if result.returncode != expected:
                raise RuntimeError(result)
            return result

        if b"dnc_archive pack" not in run("--help").stdout:
            raise RuntimeError("missing CLI help")
        if run("--allow-multiple", "--help").stdout != run("--help").stdout:
            raise RuntimeError("allow-multiple changed CLI help")
        run("--invalid-option", "--allow-multiple", expected=2)
        for encoding, name in [("utf8", "弾幕龙🌟"), ("cp932", "弾幕風"), ("cp936", "简体龙")]:
            src = root / f"{name}.txt"
            src.write_bytes(b"archive")
            option = f"--format={encoding}"
            run("pack", "index.dat", src.name, option)
            for args in [(), (option,)]:
                if not run("list", "index.dat", *args).stdout.startswith(src.name.encode() + b"\t"):
                    raise RuntimeError(encoding)
            run("verify", "index.dat", option)
            run("unpack", "index.dat", encoding, option)
            if (root / encoding / src.name).read_bytes() != src.read_bytes():
                raise RuntimeError("content mismatch")
            if encoding == "utf8":
                path = root / "index.dat"
                data = bytearray(path.read_bytes())
                pos = data.index(src.name.encode())
                for invalid in (b"\xc0\x80", b"\xed\xa0\x80", b"\xf4\x90\x80\x80"):
                    data[pos:pos + len(invalid)] = invalid
                    path.write_bytes(data)
                    run("verify", path.name, option, expected=1)
            else:
                run("list", "index.dat", "--format=utf8", expected=1)
        folder = root / "scripts"
        folder.mkdir()
        name = "stage..01.dnh"
        (folder / name).write_bytes(b"z" * 8192)
        archive = root / "sample.dat"
        run("pack", archive.name, folder.name)
        entry = f"{folder.name}/{name}".encode()
        listing = run("list", archive.name).stdout
        if not listing.startswith(entry + b"\t8192\t") or not listing.endswith(b"\tzlib\n"):
            raise RuntimeError(listing)
        data = bytearray(archive.read_bytes())
        data[-1] ^= 1
        archive.write_bytes(data)
        result = run("verify", archive.name, expected=1)
        if result.stdout or entry not in result.stderr:
            raise RuntimeError(result)


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve())
