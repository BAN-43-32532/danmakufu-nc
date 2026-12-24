"""Refresh the executor fingerprint without recompiling unrelated units."""
import subprocess
import sys
from pathlib import Path


def git(*args):
    return subprocess.check_output(["git", *args], stderr=subprocess.DEVNULL).strip()


try:
    commit = git("rev-parse", "--short=10", "HEAD").decode("ascii")
    if git("status", "--porcelain"):
        commit += "-dirty"
except (OSError, subprocess.CalledProcessError):
    commit = "unknown"

header = Path(sys.argv[1])
content = f'#define DNC_GIT_COMMIT "{commit}"\n'.encode("ascii")
if not header.exists() or header.read_bytes() != content:
    header.write_bytes(content)
