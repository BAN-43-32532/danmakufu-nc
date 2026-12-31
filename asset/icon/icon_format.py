"""Encode and verify the project's square, 32-bit Windows icon frames."""

from __future__ import annotations

import pathlib
import struct
from io import BytesIO

from PIL import Image

# Store 16-40px frames as uncompressed DIB32 for broad legacy loader compatibility
# and >=48px frames as lossless PNG to match app/dnc.ico and app/dnc_archiver.ico.
PNG_MIN_SIZE = 48


def encode_dib_entry(im: Image.Image) -> bytes:
    im = im.convert("RGBA")
    w, h = im.size
    and_stride = ((w + 31) // 32) * 4
    xor_size = w * h * 4
    and_size = and_stride * h
    header = struct.pack(
        "<IiiHHIIiiII", 40, w, h * 2, 1, 32, 0, xor_size + and_size, 0, 0, 0, 0
    )
    pixels = im.load()
    xor_buf = bytearray(xor_size)
    and_buf = bytearray(and_size)
    pos = 0
    for y in range(h - 1, -1, -1):
        row_off = (h - 1 - y) * and_stride
        for x in range(w):
            r, g, b, a = pixels[x, y]
            xor_buf[pos] = b
            xor_buf[pos + 1] = g
            xor_buf[pos + 2] = r
            xor_buf[pos + 3] = a
            pos += 4
            if a == 0:
                and_buf[row_off + (x >> 3)] |= 1 << (7 - (x & 7))
    return header + bytes(xor_buf) + bytes(and_buf)


def encode_png_entry(im: Image.Image) -> bytes:
    buf = BytesIO()
    im.convert("RGBA").save(buf, format="PNG", optimize=True)
    return buf.getvalue()


def write_ico(frames: list[Image.Image], out_path: pathlib.Path) -> list[tuple[int, str, int]]:
    if not 1 <= len(frames) <= 256:
        raise ValueError("Expected between 1 and 256 icon frames")
    seen: set[int] = set()
    entries: list[tuple[int, int, str, bytes]] = []
    for im in frames:
        w, h = im.size
        if w != h or not 1 <= w <= 256 or w in seen:
            raise ValueError(f"Invalid or duplicate icon frame {w}x{h}")
        seen.add(w)
        if w >= PNG_MIN_SIZE:
            payload, fmt_lbl = encode_png_entry(im), "PNG"
        else:
            payload, fmt_lbl = encode_dib_entry(im), "DIB32"
        entries.append((w, h, fmt_lbl, payload))

    icondir = struct.pack("<HHH", 0, 1, len(entries))
    offset = 6 + 16 * len(entries)
    dir_entries = bytearray()
    payloads = bytearray()
    meta: list[tuple[int, str, int]] = []
    for w, h, fmt_lbl, data in entries:
        bw = 0 if w >= 256 else w
        bh = 0 if h >= 256 else h
        dir_entries += struct.pack("<BBBBHHII", bw, bh, 0, 0, 1, 32, len(data), offset)
        payloads += data
        offset += len(data)
        meta.append((w, fmt_lbl, len(data)))
    out_path.write_bytes(icondir + bytes(dir_entries) + bytes(payloads))
    return meta


def decode_dib(blob: bytes, size: int) -> Image.Image:
    stride = ((size + 31) // 32) * 4
    xor_size = size * size * 4
    payload = xor_size + stride * size
    if len(blob) != 40 + payload:
        raise ValueError("Wrong bitmap or AND mask length")
    header = struct.unpack_from("<IiiHHII", blob)
    if header != (40, size, size * 2, 1, 32, 0, payload):
        raise ValueError("Expected an uncompressed 32-bit icon bitmap")
    pixels = memoryview(blob)[40 : 40 + xor_size]
    mask = memoryview(blob)[40 + xor_size :]
    # Both planes are bottom up. Each mask row starts with the leftmost
    # pixel in its most significant bit and ends at a DWORD boundary.
    padding = stride * 8 - size
    for row in range(size):
        bits = int.from_bytes(mask[row * stride : (row + 1) * stride], "big")
        expected = 0
        for alpha in pixels[row * size * 4 + 3 : (row + 1) * size * 4 : 4]:
            expected = (expected << 1) | (alpha == 0)
        if bits != expected << padding:
            raise ValueError(f"Invalid AND mask for {size}px row {row}")
    return Image.frombytes("RGBA", (size, size), bytes(pixels), "raw", "BGRA", 0, -1)


def decode_ico_frames(ico_path: pathlib.Path) -> list[Image.Image]:
    """Validate the directory and the full frame payloads, including AND masks."""
    with ico_path.open("rb") as stream:
        data = stream.read(32 * 1024 * 1024 + 1)
    if not 6 <= len(data) <= 32 * 1024 * 1024:
        raise ValueError("Invalid icon bundle size")
    reserved, kind, count = struct.unpack_from("<HHH", data)
    cursor = 6 + 16 * count
    if reserved or kind != 1 or not 1 <= count <= 256 or cursor > len(data):
        raise ValueError("Invalid ICO directory")
    frames: list[Image.Image] = []
    seen: set[int] = set()
    for i in range(count):
        w, h, colors, unused, planes, bpp, length, offset = struct.unpack_from("<BBBBHHII", data, 6 + 16 * i)
        size = w or 256
        if w != h or size in seen or colors or unused or planes != 1 or bpp != 32:
            raise ValueError(f"Invalid ICO entry {i}")
        seen.add(size)
        if not length or offset != cursor or length > len(data) - offset:
            raise ValueError(f"Invalid payload bounds for ICO entry {i}")
        cursor += length
        blob = data[offset:cursor]
        if blob.startswith(b"\x89PNG\r\n\x1a\n"):
            with Image.open(BytesIO(blob), formats=["PNG"]) as frame:
                if frame.size != (size, size):
                    raise ValueError(f"Wrong PNG dimensions for ICO entry {i}")
                frame.verify()
            with Image.open(BytesIO(blob), formats=["PNG"]) as frame:
                frames.append(frame.convert("RGBA"))
        else:
            frames.append(decode_dib(blob, size))
    if cursor != len(data):
        raise ValueError("Trailing bytes in icon bundle")
    return frames
