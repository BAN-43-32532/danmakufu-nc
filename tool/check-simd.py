"""Check the linked PE files, using the corresponding GNU ld maps for symbol ranges."""

import re
import subprocess
from bisect import bisect_right
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
REGION = re.compile(
    r"^ .text\$(\S+)\s+0x([0-9a-f]+)\s+0x([0-9a-f]+) lib/libdnc_engine.a"
    r"\((scalar|sse2|sse41|avx2|avx512)_(logic|media).cpp.obj\)",
    re.MULTILINE,
)
INSTRUCTION = re.compile(r"^\s*([0-9a-f]+):[ \t]+(\w+)[ \t]*(.*)$", re.MULTILINE)
FUSED = re.compile(r"^vfn?m(?:add|sub)")
SCALAR = re.compile(r"^v?(?:add|mul|sub|div|sqrt|cmp.*)sd$")
PACKED = re.compile(r"^v?(?:add|mul|sub|div|sqrt|cmp.*)pd$")
Row = tuple[int, str, str]


def require(ok: bool, message: str) -> None:
    if not ok:
        raise RuntimeError(message)


def inspect_kernel(key: str, tier: str, kind: str, rows: list[Row]) -> None:
    packed = sum(bool(PACKED.match(op)) for _, op, _ in rows)
    scalar = sum(bool(SCALAR.match(op)) for _, op, _ in rows)
    fused = sum(bool(FUSED.match(op)) for _, op, _ in rows)
    upper = sum(op == "vzeroupper" for _, op, _ in rows)
    calls = Counter(args.split()[0] for _, op, args in rows if op == "call")
    width = max([0] + [n for n, reg in [(128, "xmm"), (256, "ymm"), (512, "zmm")]
                       if any(reg in args for _, _, args in rows)])
    print(f"{key} width={width} packed={packed} scalar={scalar} fused={fused} vzu={upper} calls={dict(calls)}")
    if tier != "scalar":
        expected = {"avx2": 256, "avx512": 512}.get(tier, 128)
        require(width == expected, key + " unexpected vector width")
        if kind == "logic" and key.endswith(("/linear", "/polar")):
            # Each mode must have a straight-line packed body, with only
            # the loop latch branching. Exclude tail copies and cold exits.
            loops = 0
            addresses = {pc: i for i, (pc, _, _) in enumerate(rows)}
            for stop, (pc, op, args) in enumerate(rows):
                if not op.startswith("j") or op == "jmp" or not args.startswith("0x"):
                    continue
                target = int(args.split()[0], 16)
                if target >= pc or target not in addresses:
                    continue
                body = rows[addresses[target]:stop]
                if any(name.startswith(("j", "call")) for _, name, _ in body):
                    continue
                if any(PACKED.match(name) for _, name, _ in body):
                    loops += 1
            expected_loops = 8 if key.endswith("/polar") else 4
            require(loops == expected_loops, f"{key} straight-line packed loops={loops}/{expected_loops}")
            print(f"{key} straight-line packed loops={loops}")
        if kind == "logic":
            require(packed > 0 and scalar == 0, key + " scalar arithmetic")
        elif expected > 128:
            require(fused > 0, key + " missing explicit FP32 FMA")
        if expected > 128:
            require(upper > 0, key + " missing vzeroupper")


def audit(name: str) -> None:
    link_map = (BUILD / "bin" / f"{name}.map").read_text(encoding="utf-8", errors="replace")
    exe = BUILD / "bin" / f"{name}.exe"
    regions = []
    for symbol, addr, size, tier, kind in REGION.findall(link_map):
        start = int(addr, 16)
        if start and int(size, 16):
            regions.append((start, start + int(size, 16), symbol, tier, kind))
    regions.sort()
    require(bool(regions), f"No ISA sections for {name}")
    code = subprocess.check_output(
        ["objdump", "-d", "-M", "intel", "--no-show-raw-insn", exe], text=True, errors="replace"
    )
    # libdeflate has its own CPUID dispatch. Bound every resolver and its
    # selected implementations by the PE exception function table.
    pdata = subprocess.check_output(["objdump", "-p", exe], text=True, errors="replace")
    bounds = {
        int(a, 16): int(b, 16) for a, b in re.findall(
            r"^\s*[0-9a-f]{16}:\s+([0-9a-f]{16}) ([0-9a-f]{16}) ", pdata, re.MULTILINE
        )
    }
    gates = [int(a, 16) for a in re.findall(
        r"0x([0-9a-f]+)\s+dispatch_(?:crc32|adler32|decomp)\b", link_map
    )]
    # LTO can internalize the resolver symbols. Only admit additional
    # resolvers that call the library's mapped CPU feature initializer.
    starts = sorted(bounds)
    for initializer in re.findall(r"0x([0-9a-f]+)\s+libdeflate_init_x86_cpu_features\b", link_map):
        call = rf"^\s*([0-9a-f]+):\s+call\s+0x{int(initializer, 16):x}\b"
        for address in re.findall(call, code, re.MULTILINE):
            pc = int(address, 16)
            index = bisect_right(starts, pc) - 1
            if index >= 0 and pc < bounds[starts[index]]:
                gates.append(starts[index])
    targets = set()
    for gate in set(gates):
        if gate not in bounds:
            continue
        start = code.find(f"{gate:x}:")
        require(start >= 0, "missing libdeflate resolver")
        previous = []
        for match in INSTRUCTION.finditer(code, start - 1):
            address, op, args = match.groups()
            if int(address, 16) >= bounds[gate]:
                break
            ref = re.search(r"# 0x([0-9a-f]+)", args)
            if op == "lea" and ref and int(ref[1], 16) in bounds:
                targets.add(int(ref[1], 16))
            # The compressor uses a direct call skipped by JZ when the
            # X86_CPU_FEATURE_AVX2 bit is clear, instead of a LEA table.
            if (op == "call" and args.startswith("0x") and len(previous) == 2
                    and previous[0] == ("test", "al,0x8") and previous[1][0] == "je"
                    and previous[1][1].startswith("0x")):
                skip = int(previous[1][1].split()[0], 16)
                target = int(args.split()[0], 16)
                if int(address, 16) < skip < bounds[gate] and target in bounds:
                    targets.add(target)
            previous = [*previous[-1:], (op, args.strip())]
    idx = 0
    groups: list[list[Row]] = [[] for _ in regions]
    for match in INSTRUCTION.finditer(code):
        address, op, args = match.groups()
        pc = int(address, 16)
        while idx < len(regions) and pc >= regions[idx][1]:
            idx += 1
        if idx < len(regions) and regions[idx][0] <= pc:
            groups[idx].append((pc, op, args))
        elif op.startswith("v"):
            require(any(a <= pc < bounds[a] for a in targets),
                    f"{name} unexpected baseline instruction {pc:x} {op}")
    kernels: Counter[str] = Counter()
    copy_targets = {int(addr, 16) for addr in re.findall(
        r"^\s+0x([0-9a-f]+)\s+memcpy\s*$", link_map, re.MULTILINE
    )}
    polar_finish = {int(addr, 16) for addr in re.findall(
        r"^\s+0x([0-9a-f]+)\s+engine::simd::detail::finish@dnc\.engine\.simd\(engine::simd::Polar@", link_map, re.MULTILINE
    )}
    media_tails = {start for start, _, _, tier, kind in regions
                   if tier == "scalar" and kind == "media"}
    for (_, _, symbol, tier, kind), body in zip(regions, groups, strict=True):
        for addr, op, args in body:
            if op == "call" and tier != "scalar":
                target = args.split()[0]
                allowed = copy_targets if kind == "logic" else media_tails
                if kind == "logic" and "5polar" in symbol:
                    allowed = allowed | polar_finish
                require(target.startswith("0x") and int(target, 16) in allowed,
                        f"unexpected call at {addr:x} to {target}")
            if kind == "logic":
                require(not FUSED.match(op), f"logic FMA at {addr:x}")
            if tier in ("scalar", "sse2", "sse41"):
                require(not op.startswith("v"), f"AVX at {addr:x} in {tier}")
            if op.startswith(("vmova", "vmovdqa")) and "rsp" in args:
                require("ymm" not in args and "zmm" not in args, f"over-aligned Win64 stack access at {addr:x}")
        kernel = re.search(r"tierE\dEE\d+([a-z]+)", symbol)
        if kernel and body:
            kernels[tier] += 1
            inspect_kernel(f"{name}/{tier}/{kernel[1]}", tier, kind, body)
    if name == "dnc_simd_test":
        require(len(kernels) == 5 and min(kernels.values()) >= 10, "missing kernels")
    print(f"{name} baseline OK {dict(kernels)}")


if __name__ == "__main__":
    audit("dnc_simd_test")
    audit("dnc")
