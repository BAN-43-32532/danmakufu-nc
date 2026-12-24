"""Check dnc_asset_audit --text output with independent codecs, including archived assets."""

import argparse
from collections import Counter
from pathlib import Path


def check(path: Path) -> None:
    codecs = {
        "utf8": "utf-8",
        "utf8-bom": "utf-8-sig",
        "utf16le": "utf-16-le",
        "utf16le-bom": "utf-16",
        "utf16be-bom": "utf-16",
        "cp932": "cp932",
    }
    counts: Counter[str] = Counter()
    ambiguous = 0
    with path.open("rb") as stream:
        while header := stream.readline():
            label, size, length, name = header.decode().rstrip().split(" ", 3)
            raw = stream.read(int(size))
            output = stream.read(int(length))
            if len(raw) != int(size) or len(output) != int(length):
                raise ValueError(f"{name} truncated record")
            if raw.decode(codecs[label]) != output.decode("utf-8"):
                raise ValueError(f"{name} incorrect {label} conversion")
            if label == "utf8" and raw.isascii():
                label = "ascii"
            elif label in ("utf8", "cp932"):
                alternate = "utf-8" if label == "cp932" else "cp932"
                try:
                    raw.decode(alternate)
                except UnicodeDecodeError:
                    pass
                else:
                    print(f"Review ambiguous encoding in {name}")
                    ambiguous += 1
            counts[label] += 1
    print(f"files={counts.total()} ambiguous={ambiguous} {dict(counts)}")
    if ambiguous or not counts:
        raise SystemExit(1)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("path", type=Path)
    check(parser.parse_args().path)
