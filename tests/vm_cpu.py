"""Single-group Windows VM benchmark controls. Only the private worker and its children change policy."""
import _winapi as win
import csv
import ctypes as ct
import msvcrt
import os
import struct
import subprocess
import tempfile
import time
from contextlib import contextmanager

kernel = ct.WinDLL("kernel32", use_last_error=True)
pdh = ct.WinDLL("pdh")
ptr = ct.c_void_p
word = ct.c_ulong


def check(ok):
    if not ok:
        raise ct.WinError(ct.get_last_error())


def performance_mask():
    if kernel.GetActiveProcessorGroupCount() != 1:
        raise ValueError("multi-group machines require a group-aware benchmark")
    size = word()
    query = kernel.GetLogicalProcessorInformationEx
    query(0, None, ct.byref(size))  # RelationProcessorCore
    data = ct.create_string_buffer(size.value)
    check(query(0, data, ct.byref(size)))
    masks = {}
    offset = 0
    while offset < size.value:
        _, length, _, efficiency = struct.unpack_from("IIBB", data, offset)
        if length < 32 + ct.sizeof(ptr) or offset + length > size.value:
            raise ValueError("invalid processor topology")
        masks[efficiency] = masks.get(efficiency, 0) | ct.c_size_t.from_buffer(data, offset + 32).value
        offset += length
    print("efficiency classes", {k: hex(v) for k, v in masks.items()}, flush=True)
    return masks[max(masks)]


def control(handle, mask):
    # ProcessPowerThrottling with EXECUTION_SPEED controlled and disabled.
    policy = (word * 3)(1, 1, 0)
    check(kernel.SetProcessAffinityMask(handle, ct.c_size_t(mask)))
    check(kernel.SetProcessInformation(handle, 4, policy, ct.sizeof(policy)))


def verify(handle, mask):
    effective, system = ct.c_size_t(), ct.c_size_t()
    check(kernel.GetProcessAffinityMask(handle, ct.byref(effective), ct.byref(system)))
    policy = (word * 3)(1, 0, 0)
    check(kernel.GetProcessInformation(handle, 4, policy, ct.sizeof(policy)))
    if effective.value != mask or not policy[1] & 1 or policy[2] & 1:
        raise RuntimeError(("CPU policy changed", effective.value, list(policy)))
    return hex(effective.value), policy[1], policy[2]


class Counter(ct.Structure):
    _fields_ = [("status", word), ("value", ct.c_double)]


def checked(status):
    if status:
        raise RuntimeError(f"PDH status {status:#x}")


@contextmanager
def monitor(options):
    allowed = performance_mask()
    mask = allowed if options.affinity is None else options.affinity
    if mask <= 0 or mask.bit_count() < 2 or mask & ~allowed:
        raise ValueError("select at least two logical CPUs from the highest efficiency class")
    control(ptr(-1), mask)
    print("worker", verify(ptr(-1), mask), flush=True)
    query = ptr()
    checked(pdh.PdhOpenQueryW(None, None, ct.byref(query)))
    try:
        counters = {}
        for cpu in range(mask.bit_length()):
            if not mask & (1 << cpu):
                continue
            counters[cpu] = []
            for name in ("Processor Frequency", "% Processor Performance", "% Processor Time"):
                counter = ptr()
                path = fr"\Processor Information(0,{cpu})\{name}"
                checked(pdh.PdhAddEnglishCounterW(query, path, 0, ct.byref(counter)))
                counters[cpu].append(counter)
        checked(pdh.PdhCollectQueryData(query))
        with (options.out/"cpu.csv").open("w", newline="") as log:
            writer = csv.writer(log)
            writer.writerow(["tag", "pid", "utc_ms", "mask", "control", "state", "cpu",
                             "frequency_mhz", "performance_pct", "busy_pct"])

            def sample(tag, pid, policy):
                verify(ptr(-1), mask)
                checked(pdh.PdhCollectQueryData(query))
                stamp = time.time_ns() // 1_000_000
                for cpu, handles in counters.items():
                    row = []
                    for counter in handles:
                        value = Counter()
                        status = pdh.PdhGetFormattedCounterValue(counter, 0x8200, None, ct.byref(value))
                        # An idle CPU can have no active cycles in the interval.
                        if status & 0xffffffff in (0x800007d6, 0x800007d7, 0x800007d8):
                            row.append("")
                            continue
                        checked(status)
                        if value.status not in (0, 1):
                            raise RuntimeError((cpu, value.status))
                        row.append(round(value.value, 2))
                    if row[0] and row[0] <= 0:
                        raise RuntimeError((cpu, row))
                    writer.writerow([tag, pid, stamp, *policy, cpu, *row])
                log.flush()

            yield mask, sample
    finally:
        checked(pdh.PdhCloseQuery(query))


def run(cpu, tag, args, folder, env):
    mask, sample = cpu
    with open(os.devnull, "rb") as inp, tempfile.TemporaryFile() as output:
        start = subprocess.STARTUPINFO()
        start.dwFlags = win.STARTF_USESTDHANDLES
        start.hStdInput = msvcrt.get_osfhandle(inp.fileno())
        start.hStdOutput = start.hStdError = msvcrt.get_osfhandle(output.fileno())
        start.lpAttributeList = {"handle_list": [start.hStdInput, start.hStdOutput]}
        for handle in start.lpAttributeList["handle_list"]:
            os.set_handle_inheritable(handle, True)
        proc, thread, pid, _ = win.CreateProcess(
            str(args[0]), subprocess.list2cmdline(args), None, None, True,
            4, env, str(folder), start)  # CREATE_SUSPENDED
        try:
            control(ptr(proc), mask)
            initial = verify(ptr(proc), mask)
            deadline = time.monotonic() + 150
            check(kernel.ResumeThread(ptr(thread)) != -1)
            while win.WaitForSingleObject(proc, 300) == win.WAIT_TIMEOUT:
                if time.monotonic() > deadline:
                    raise TimeoutError(tag)
                try:
                    active = verify(ptr(proc), mask)
                except (OSError, RuntimeError):
                    # Windows clears the policy during teardown before signalling.
                    if win.WaitForSingleObject(proc, 250) != win.WAIT_OBJECT_0:
                        raise
                    break
                sample(tag, pid, active)
            result = win.GetExitCodeProcess(proc)
            sample(tag, pid, initial)
        except BaseException:
            if win.WaitForSingleObject(proc, 0) == win.WAIT_TIMEOUT:
                try:
                    win.TerminateProcess(proc, 1)
                except PermissionError:
                    if win.WaitForSingleObject(proc, 250) != win.WAIT_OBJECT_0:
                        raise
                win.WaitForSingleObject(proc, 5000)
            raise
        finally:
            win.CloseHandle(thread)
            win.CloseHandle(proc)
        output.seek(0)
        return subprocess.CompletedProcess(args, result, output.read(), b"")

