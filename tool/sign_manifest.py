"""Offline CNG publisher. Keep the private ECC blob outside the checkout."""
import argparse
import ctypes as ct
import json
from pathlib import Path

cng = ct.WinDLL("bcrypt")
handle = ct.c_void_p
ptr = ct.byref


def call(name, *args):
    status = getattr(cng, "BCrypt" + name)(*args)
    if status:
        raise OSError(f"BCrypt{name}: NTSTATUS {status & 0xffffffff:#x}")


def algorithm(name):
    alg = handle()
    call("OpenAlgorithmProvider", ptr(alg), name, None, 0)
    return alg


def sha256(data):
    alg = algorithm("SHA256")
    try:
        digest = ct.create_string_buffer(32)
        call("Hash", alg, None, 0, data, len(data), digest, 32)
        return digest.raw
    finally:
        call("CloseAlgorithmProvider", alg, 0)


class Publisher:
    def __init__(self, private=None):
        self.alg = algorithm("ECDSA_P256")
        self.key = handle()
        if private is None:
            call("GenerateKeyPair", self.alg, ptr(self.key), 256, 0)
            call("FinalizeKeyPair", self.key, 0)
        else:
            call("ImportKeyPair", self.alg, None, "ECCPRIVATEBLOB", ptr(self.key), private, len(private), 0)

    def export(self, private=False):
        kind = "ECCPRIVATEBLOB" if private else "ECCPUBLICBLOB"
        size = ct.c_ulong()
        call("ExportKey", self.key, None, kind, None, 0, ptr(size), 0)
        blob = ct.create_string_buffer(size.value)
        call("ExportKey", self.key, None, kind, blob, len(blob), ptr(size), 0)
        return blob.raw if private else blob.raw[8:].hex()

    def sign(self, data):
        result = ct.create_string_buffer(64)
        size = ct.c_ulong()
        call("SignHash", self.key, None, sha256(data), 32, result, 64, ptr(size), 0)
        if size.value != 64:
            raise ValueError("Expected a 64-byte P-256 signature")
        return result.raw

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        call("DestroyKey", self.key)
        call("CloseAlgorithmProvider", self.alg, 0)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--key", required=True, type=Path, help="private CNG blob in a protected directory outside the repository")
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--generate", action="store_true")
    mode.add_argument("--sign", type=Path, metavar="manifest.json")
    parser.add_argument("--archiver", type=Path, help="include this optional sibling release asset before signing")
    args = parser.parse_args()
    if args.generate and args.archiver:
        parser.error("--archiver requires --sign")
    path = args.key.resolve()
    if path.is_relative_to(Path(__file__).resolve().parents[1]):
        parser.error("Choose a private-key location outside the repository")
    if args.generate:
        with Publisher() as signer, path.open("xb") as out:
            out.write(signer.export(private=True))
            print("-DDNC_UPDATE_PUBLIC_KEY=" + signer.export())
        return
    manifest = args.sign.resolve()
    data = manifest.read_bytes()
    if manifest.name != "manifest.json" or not 0 < len(data) <= 65536:
        parser.error("Expected manifest.json (1 to 65536 bytes)")
    if args.archiver:
        asset = args.archiver.resolve()
        if asset.parent != manifest.parent or asset.name != "dnc_archiver.exe":
            parser.error("Expected dnc_archiver.exe beside manifest.json")
        payload = asset.read_bytes()
        fields = json.loads(data)
        fields.update(archiver_url=asset.name, archiver_size=len(payload), archiver_sha256=sha256(payload).hex())
        data = json.dumps(fields, ensure_ascii=False, separators=(",", ":")).encode()
        if not payload or len(data) > 65536:
            parser.error("Empty archiver or oversized manifest")
    data.decode("utf-8")
    signature = manifest.with_suffix(".sig")
    if signature.resolve() == path:
        parser.error("Refusing to overwrite the private key")
    with Publisher(path.read_bytes()) as signer:
        signed = signer.sign(data)
        if args.archiver:
            manifest.write_bytes(data)
        signature.write_bytes(signed)
        print(signature)


if __name__ == "__main__":
    main()
