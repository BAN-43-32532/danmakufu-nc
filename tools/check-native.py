"""Audit only executable text of emitted images, never their literal pools."""
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile

if len(sys.argv) < 2:
    raise SystemExit('usage: check-native.py <dnh_script_cache> ...')

for root in map(Path, sys.argv[1:]):
    for isa in ('sse2', 'avx2'):
        images = list(root.rglob('*.' + isa))
        assert images, (root, isa)
        count = calls = branches = 0
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / 'jit.bin'
            with path.open('wb') as stream:
                for image in images:
                    data = image.read_bytes()
                    magic, version, key, length, checksum, abi, wide, size, fixes, pool, loops, expr, source, build = struct.unpack_from('<14Q', data)
                    assert length == len(data) - 40 and wide < 4 and wide & 1 == (isa == 'avx2')
                    start = 112 + 8 * (fixes + pool) + 4 * (loops + expr)
                    assert abi == 0x444e480000000008 and source == key and build
                    assert start + size < len(data) and size > 0
                    stream.write(data[start:start + size])
            proc = subprocess.Popen(['objdump', '-D', '-b', 'binary', '-m', 'i386:x86-64',
                                     '--no-show-raw-insn', str(path)], stdout=subprocess.PIPE, text=True)
            for line in proc.stdout:
                m = re.match(r'^\s*[0-9a-f]+:\s+(\S+)', line)
                if not m:
                    continue
                count += 1
                op = m[1]
                calls += op == 'call'
                branches += op.startswith('j') and op != 'jmp'
                if re.match(r'v?fn?m(add|sub)|\(bad\)|\.byte', op) or (isa == 'sse2' and op.startswith('v')):
                    raise ValueError(line)
            assert proc.wait() == 0 and count > 0
        print(root, isa, 'images', len(images), 'instructions', count, 'calls', calls, 'branches', branches, 'FMA=0')
