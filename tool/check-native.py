"""Audit only executable text of emitted images, never their literal pools."""
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile

if len(sys.argv) < 2:
    raise SystemExit('usage: check-native.py <dnc_cache/script> ...')

cache_header = struct.Struct('<6Q')
native_header = struct.Struct('<9Q')
header_size = cache_header.size + native_header.size

for root in map(Path, sys.argv[1:]):
    for isa in ('sse2', 'avx2'):
        images = sorted(root.rglob('*.' + isa))
        if not images:
            raise SystemExit(f'{root}: no {isa} images')
        count = calls = branches = 0
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / 'jit.bin'
            with path.open('wb') as stream:
                for image in images:
                    data = image.read_bytes()
                    if len(data) < header_size:
                        raise ValueError(f'{image}: truncated native header')
                    magic, version, cache_build, key, length, _ = cache_header.unpack_from(data)
                    (abi, wide, size, fixes, pool, loops, expr, source, build) = native_header.unpack_from(
                        data, cache_header.size)
                    if (magic != 0x3152495449524353 or version != 25 or length != len(data) - cache_header.size
                            or cache_build != build
                            or wide >= 4 or wide & 1 != (isa == 'avx2')
                            or abi != 0x444e48000000000d or source != key or not build):
                        raise ValueError(f'{image}: invalid cache version, key or ISA')
                    start = header_size + 8 * (fixes + pool) + 4 * (loops + expr)
                    # Native ABI 13: LoopRecord has five input slots and SiteRecord has nine words.
                    trailer = 4 * ((3 + 4 * 5) * loops + 9 * expr) + 32
                    if not size or start + size + trailer != len(data):
                        raise ValueError(f'{image}: invalid native section lengths')
                    stream.write(data[start:start + size])
            command = ['objdump', '-D', '-z', '-b', 'binary', '-m', 'i386:x86-64',
                       '--no-show-raw-insn', str(path)]
            with subprocess.Popen(command, stdout=subprocess.PIPE, text=True) as proc:
                for line in proc.stdout:
                    m = re.match(r'^\s*[0-9a-f]+:\s+(\S+)', line)
                    if not m:
                        continue
                    count += 1
                    op = m[1]
                    calls += op == 'call'
                    branches += op.startswith('j') and op != 'jmp'
                    if re.match(r'v?fn?m(add|sub)|\(bad\)|\.byte', op) or (isa == 'sse2' and op.startswith('v')):
                        proc.kill()
                        raise ValueError(line)
                if proc.wait() != 0 or not count:
                    raise RuntimeError(f'{root}: failed to inspect {isa} instructions')
        print(root, isa, 'images', len(images), 'instructions', count, 'calls', calls, 'branches', branches, 'FMA=0')
