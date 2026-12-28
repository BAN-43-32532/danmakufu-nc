"""Check the archive tool's redirected output and per-entry diagnostics."""

import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path


def shift(data: bytes, base: int, step: int) -> bytes:
    return bytes(value ^ ((base + i * step) & 255) for i, value in enumerate(data))


def fixture(name: str, *, offset: int = 28, delta: int = 0, corrupt: bool = False, empty: bool = False) -> bytes:
    # Deliberately use stored per-entry parameters independent of the writer's path convention.
    content = b"" if empty else b"script" * 800
    payload = b"" if empty else zlib.compress(content)
    if corrupt:
        payload = payload[:-1] + bytes([payload[-1] ^ 1])
    path = name.encode("utf-16le")
    record = struct.pack("<I", len(path) // 2) + path
    record += struct.pack("<BIIIBB", 1, len(content) + delta, len(payload), offset, 37, 91)
    table = zlib.compress(struct.pack("<I", len(record)) + record)
    header = struct.pack("<8sQIII", b"DNHARC\0\0", 0x26D0010004000001, 1, 28 + len(payload), len(table))
    return shift(header, 46, 179) + shift(payload, 37, 91) + shift(table, 194, 179)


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

        if b"dnc_archiver pack" not in run("--help").stdout:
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
        src = root / "ph3sx"
        src.mkdir()
        (src / "empty").write_bytes(b"")
        (src / "small").write_bytes(bytes(range(127)))
        (src / "script.dnh").write_bytes(b"z" * 8192)
        ph3sx = "ph3sx.dat"
        run("pack", ph3sx, src.name, "--format=ph3sx", "--key=cli fixture")
        run("list", ph3sx, "--format=ph3sx", "--key=cli fixture")
        run("verify", ph3sx, "--format=ph3sx", "--key=cli fixture")
        run("unpack", ph3sx, "ph3sx-out", "--format=ph3sx", "--key=cli fixture")
        run("list", ph3sx)
        run("verify", ph3sx)
        run("unpack", ph3sx, "ph3sx-auto-out")
        run("list", ph3sx, "--format=ph3sx", "--key=wrong", expected=1)
        for command in (("verify", ph3sx), ("unpack", ph3sx, "wrong")):
            run(*command, "--key=wrong", expected=1)
        run("list", ph3sx, "--key=", expected=2)
        run("list", ph3sx, "--format=utf16", "--key=cli fixture", expected=1)
        for name in ("empty", "small", "script.dnh"):
            if (root / "ph3sx-out" / "ph3sx" / name).read_bytes() != (src / name).read_bytes():
                raise RuntimeError("ph3sx content mismatch")
            if (root / "ph3sx-auto-out" / "ph3sx" / name).read_bytes() != (src / name).read_bytes():
                raise RuntimeError("ph3sx auto-detect content mismatch")
        ref = root / "reference.dat"
        entry_name = "資料/星🌟.dnh"
        valid = fixture(entry_name)
        ref.write_bytes(fixture("blank", empty=True))
        run("verify", ref.name)
        run("unpack", ref.name, "empty-out")
        if (root / "empty-out/blank").read_bytes():
            raise RuntimeError("unexpected nonempty entry")
        ref.write_bytes(valid)
        run("verify", ref.name)
        run("unpack", ref.name, "ref-out", "--key=Mima for Touhou 18")
        if (root / "ref-out" / entry_name).read_bytes() != b"script" * 800:
            raise RuntimeError("stored entry parameters ignored")
        for data in (valid[:27], valid[:-1], valid[:-1] + bytes([valid[-1] ^ 1]),
                     b"private" * 20, fixture("../escape"), fixture("C:/escape"),
                     fixture("bad", offset=27), fixture("bad", offset=0xffffffff),
                     fixture("bad", delta=1), fixture("bad", corrupt=True)):
            ref.write_bytes(data)
            run("verify", ref.name, expected=1)
        ref.write_bytes(fixture("../escape"))
        run("unpack", ref.name, "unsafe", expected=1)
        if (root / "escape").exists():
            raise RuntimeError("path escaped extraction directory")
        run("pack", ref.name, src.name, "--format=ph3sx")
        header = shift(ref.read_bytes()[:28], 46, 179)
        if struct.unpack_from("<8sQI", header) != (b"DNHARC\0\0", 0x26D0010004000001, 3):
            raise RuntimeError("incompatible ph3sx header")
        run("verify", ref.name)
        folder = root / "scripts"
        folder.mkdir()
        name = "stage..01.dnh"
        (folder / name).write_bytes(b"z" * 8192)
        archive = root / "sample.dat"
        run("pack", archive.name, folder.name)
        run("list", archive.name, "--format=ph3sx", expected=1)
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
