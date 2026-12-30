"""Generate deterministic synthetic media for the asset tests and optional benchmark."""
import argparse
import base64
from io import BytesIO
import json
import math
from pathlib import Path
import struct
import subprocess
import wave

from PIL import Image


def tone(folder, frames, prefix):
    pcm = b"".join(struct.pack("<h", round(
        10000 * math.sin(math.tau * 440 * n / 48000)
        + 3000 * math.sin(math.tau * 880 * n / 48000)
    )) for n in range(frames))
    wav = folder / (prefix + ".wav")
    with wave.open(str(wav), "wb") as sound:
        sound.setparams((1, 2, 48000, frames, "NONE", ""))
        sound.writeframes(pcm)
    for extension, codec in (("flac", "flac"), ("opus", "libopus"),
                             ("ogg", "libvorbis"), ("mp3", "libmp3lame")):
        if prefix == "short" and extension not in ("flac", "opus"):
            continue
        subprocess.run(["ffmpeg", "-v", "error", "-nostdin", "-y", "-i", str(wav),
                        "-map_metadata", "-1", "-fflags", "+bitexact", "-flags:a", "+bitexact",
                        "-c:a", codec, "-metadata_header_padding", "0",
                        str(folder / f"{prefix}.{extension}")], check=True)


def precision(folder):
    # RFC 9639, one fixed 64-sample block with two independent verbatim subframes.
    def crc(data, width, poly):
        value = 0
        for byte in data:
            value ^= byte << (width - 8)
            for _ in range(8):
                value = (value << 1) ^ (poly if value >> (width - 1) else 0)
                value &= (1 << width) - 1
        return value.to_bytes(width // 8, "big")

    for bits in (24, 32):
        packed = (48000 << 44) | (1 << 41) | ((bits - 1) << 36) | 64
        info = struct.pack(">HH6xQ16x", 64, 64, packed)
        block = bytearray.fromhex("fff86010003f")
        block.extend(crc(block, 8, 0x07))
        for sign in (1, -1):
            block.append(2)
            for i in range(64):
                sample = sign * ((i - 32) * (1 << (bits - 7)) + 1)
                block.extend(sample.to_bytes(bits // 8, "big", signed=True))
        block.extend(crc(block, 16, 0x8005))
        (folder / f"stereo{bits}.flac").write_bytes(b"fLaC" + bytes([128, 0, 0, 34]) + info + block)
    for channels in (2, 6):
        subprocess.run(["ffmpeg", "-v", "error", "-nostdin", "-y", "-i", str(folder / "short.wav"),
                        "-map_metadata", "-1", "-fflags", "+bitexact", "-flags:a", "+bitexact",
                        "-ac", str(channels), "-c:a", "libopus", str(folder / f"ch{channels}.opus")], check=True)


def triangle(folder):
    binary = bytearray()
    views = []
    accessors = []

    def view(data):
        binary.extend(bytes(-len(binary) % 4))
        views.append(dict(buffer=0, byteOffset=len(binary), byteLength=len(data)))
        binary.extend(data)
        return len(views) - 1

    def attribute(kind, count, values, encoding="f"):
        data = struct.pack(f"<{len(values)}{encoding}", *values)
        accessors.append(dict(bufferView=view(data), componentType={"f": 5126, "B": 5121}[encoding],
                              count=count, type=kind))
        return len(accessors) - 1

    pos = attribute("VEC3", 3, [-1, -1, 0, 1, -1, 0, 0, 1, 0])
    accessors[pos].update(min=[-1, -1, 0], max=[1, 1, 0])
    uv = attribute("VEC2", 3, [0, 0, 1, 0, .5, 1])
    colors = attribute("VEC4", 3, [1, .5, 1, 1] * 3)
    joints = attribute("VEC4", 3, [0] * 12, "B")
    weights = attribute("VEC4", 3, [.8, .2, 0, 0] * 3)
    indices = attribute("SCALAR", 3, [0, 1, 2], "B")
    inverse = attribute("MAT4", 1, [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -1, 0, 0, 1])
    time = attribute("SCALAR", 2, [0, 1])
    accessors[time].update(min=[0], max=[1])
    translation = attribute("VEC3", 2, [0, 0, 0, 0, 0, 2])
    scale = attribute("VEC3", 2, [1, 1, 1, 2, 2, 2])
    rotation = attribute("VEC4", 2, [0, 0, 0, 1, 0, 0, 1, 0])
    cubic = attribute("VEC3", 6, [0, 0, 0, 0, 0, 0, 4, 0, 0] + [0] * 9)
    texture = BytesIO()
    Image.new("RGBA", (2, 2), (255, 64, 0, 255)).save(texture, "WEBP", lossless=True)
    image = view(texture.getvalue())
    (folder / "orange.webp").write_bytes(texture.getvalue())
    attrs = dict(POSITION=pos, TEXCOORD_0=uv, COLOR_0=colors)
    doc = dict(asset={"version": "2.0"}, buffers=[dict(byteLength=len(binary))],
               bufferViews=views, accessors=accessors, nodes=[dict(mesh=0)],
               scenes=[dict(nodes=[0])], scene=0,
               meshes=[dict(primitives=[dict(attributes=attrs, indices=indices, material=0)])],
               materials=[dict(pbrMetallicRoughness=dict(baseColorFactor=[1, .5, 1, 1],
                                                           baseColorTexture=dict(index=0)),
                               doubleSided=True, alphaMode="MASK", alphaCutoff=.4)],
               textures=[dict(source=0)], images=[dict(bufferView=image, mimeType="image/webp")])

    def glb(name):
        text = json.dumps(doc, separators=(",", ":")).encode()
        text += b" " * (-len(text) % 4)
        data = binary + bytes(-len(binary) % 4)
        header = struct.pack("<4sIIII", b"glTF", 2, 28 + len(text) + len(data), len(text), 0x4E4F534A)
        (folder / name).write_bytes(header + text + struct.pack("<I4s", len(data), b"BIN\0") + data)

    glb("static.glb")
    doc["buffers"][0]["uri"] = "model.bin"
    doc["images"] = [dict(uri="orange.webp")]
    (folder / "model.bin").write_bytes(binary)
    (folder / "model.gltf").write_text(json.dumps(doc, indent=2) + "\n", encoding="utf8", newline="\n")
    doc["buffers"][0]["uri"] = "data:application/octet-stream;base64," + base64.b64encode(binary).decode()
    doc["images"] = [dict(uri="data:image/webp;base64," + base64.b64encode(texture.getvalue()).decode())]
    (folder / "inline.gltf").write_text(json.dumps(doc, indent=2) + "\n", encoding="utf8", newline="\n")
    del doc["buffers"][0]["uri"]
    doc["images"] = [dict(bufferView=image, mimeType="image/webp")]
    attrs.update(JOINTS_0=joints, WEIGHTS_0=weights)
    doc.update(nodes=[dict(mesh=0, skin=0), dict(name="root", translation=[1, 0, 0], children=[2]),
                      dict(name="tip")], skins=[dict(joints=[2], inverseBindMatrices=inverse)])
    doc["scenes"][0]["nodes"].append(1)
    doc["animations"] = []
    for name, keys in [("move", [(translation, "translation", "LINEAR"), (scale, "scale", "STEP"),
                                (rotation, "rotation", "LINEAR")]), ("curve", [(cubic, "translation", "CUBICSPLINE")])]:
        doc["animations"].append(dict(name=name, samplers=[
            dict(input=time, output=output, interpolation=mode) for output, _, mode in keys
        ], channels=[dict(sampler=i, target=dict(node=2, path=path)) for i, (_, path, _) in enumerate(keys)]))
    glb("skin.glb")


def archive(folder):
    # ph3 ArchiveFile, UTF-16LE names, uncompressed table and file slices.
    def text(value):
        return struct.pack("<I", len(value)) + value.encode("utf-16le")

    items = []
    for name in ("model.gltf", "model.bin", "orange.webp", "short.flac", "short.opus"):
        items.append((text("scene/") + text(name), (folder / name).read_bytes()))
    offset = 20 + sum(len(names) + 20 for names, _ in items)
    data = bytearray(b"ArchiveFile" + struct.pack("<IBI", len(items), 0, 0))
    for names, payload in items:
        data.extend(struct.pack("<I", len(names) + 16) + names)
        data.extend(struct.pack("<4I", 0, len(payload), 0, offset))
        offset += len(payload)
    (folder / "scene.dat").write_bytes(data + b"".join(blob for _, blob in items))


def pictures(folder):
    # BC7 mode 6, all endpoints and p-bits set, all indices zero (opaque white).
    side = 1024
    header = bytearray(148)
    header[:4] = b"DDS "
    for index, value in {4: 124, 8: 0x81007, 12: side, 16: side, 20: side ** 2, 28: 1,
                         76: 32, 80: 4, 108: 4096, 128: 98, 132: 3, 140: 1}.items():
        struct.pack_into("<I", header, index, value)
    header[84:88] = b"DX10"
    block = ((1 << 65) - 64).to_bytes(16, "little")
    (folder / "white.dds").write_bytes(header + block * (side ** 2 // 16))
    image = Image.new("RGBA", (side, side), (255, 255, 255, 255))
    image.save(folder / "white.png")
    image.save(folder / "white.webp", lossless=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--bench", type=Path)
    args = parser.parse_args()
    target = args.bench or Path(__file__).resolve().parents[1] / "test" / "media"
    target.mkdir(exist_ok=True, parents=True)
    if args.bench:
        tone(target, 48000 * 16, "long")
        pictures(target)
    else:
        tone(target, 4800, "short")
        precision(target)
        triangle(target)
        archive(target)
        Image.new("RGBA", (37, 7), (23, 45, 67, 255)).save(target / "row.png")
