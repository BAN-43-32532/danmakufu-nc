"""Check the build volume before Ninja or CTest writes project outputs."""

import shutil
import sys
from pathlib import Path

RESERVE = 10 * 1024**3


def check_space(directory: Path, free: int) -> None:
    if free < RESERVE:
        raise SystemExit(
            f"Insufficient free space on {directory.anchor} for dnc. "
            f"Available {free:,} bytes, required {RESERVE:,} bytes (10 GiB)."
        )


if __name__ == "__main__":
    root = Path(sys.argv[1]).resolve(strict=True) if len(sys.argv) > 1 else Path(__file__).resolve().parents[1]
    check_space(root, shutil.disk_usage(root).free)
