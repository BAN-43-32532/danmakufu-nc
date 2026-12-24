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
