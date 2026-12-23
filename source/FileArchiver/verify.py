"""Read every field and decompress independently of the writer."""
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path


def check(folder: Path, exe: Path) -> None:
    items = {
        "resources/empty": b"",
        "resources/repeat.dnh": b"Hello world\n" * 1000,
        "resources/test.png": b"x" * 1024,
        "resources/track.OgG": b"x" * 4096,
        "resources/背景/title.txt": "日本語".encode("cp932"),
    }
    for key, payload in items.items():
        path = folder / key
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(payload)
    target = folder / "existing.dat"
    target.write_bytes(b"preserved")
    subprocess.run([exe], cwd=folder, check=True, timeout=30)
    if target.read_bytes() != b"preserved" or list(folder.glob("*.tmp.*")):
        raise ValueError("Failed save modified destination or left a temporary file")
    data = (folder / "packed.dat").read_bytes()
    index = 0

    def take(size: int) -> bytes:
        nonlocal index
        index += size
        if index > len(data):
            raise ValueError("Truncated archive")
        return data[index - size:index]

    def number() -> int:
        return struct.unpack("<I", take(4))[0]

    def text() -> str:
        return take(number() * 2).decode("utf-16-le")

    if take(11) != b"ArchiveFile" or number() != len(items) or take(5) != bytes(5):
        raise ValueError("Invalid archive header")
    offsets = []
    for expected, payload in items.items():
        length = number()
        start = index
        name = text() + text()
        kind, raw, packed, offset = number(), number(), number(), number()
        if name != expected or index - start != length or raw != len(payload):
            raise ValueError((name, length, raw))
        if kind != int(expected.endswith(".dnh")) or bool(packed) != bool(kind):
            raise ValueError((name, kind, packed))
        block = data[offset:offset + (packed or raw)]
        offsets.append((offset, len(block)))
        if (zlib.decompress(block) if kind else block) != payload:
            raise ValueError(name)
        if (folder / name).read_bytes() != payload:
            raise ValueError("Input changed")
    for offset, size in offsets:
        if offset != index:
            raise ValueError(offset)
        index += size
    if index != len(data):
        raise ValueError("Unexpected trailing data")


def main() -> int:
    with tempfile.TemporaryDirectory(dir=Path.cwd()) as tmp:
        check(Path(tmp), Path(sys.argv[1]).resolve())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
