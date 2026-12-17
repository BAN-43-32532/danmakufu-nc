"""Run a private diagnostic copy on a newly created, non-input desktop. No desktop activation."""
import ctypes as c, ctypes.wintypes as w, sys, os, time, uuid
from pathlib import Path
K=c.WinDLL('kernel32',use_last_error=True)
U=c.WinDLL('user32',use_last_error=True)
def api(lib,name,res,*args):
 f=getattr(lib,name);f.restype=res;f.argtypes=args;return f
p=c.c_void_p; h=w.HANDLE; d=w.DWORD; s=w.LPCWSTR
class Si(c.Structure):
 _fields_=[('cb',d),('res',s),('desktop',s),('title',s),('fields',d*8),('show',w.WORD),('size',w.WORD),('buf',p),('io',h*3)]
class Pi(c.Structure):
 _fields_=[('proc',h),('thread',h),('pid',d),('tid',d)]
newDesk=api(U,'CreateDesktopW',h,s,p,p,d,d,p)
endDesk=api(U,'CloseDesktop',w.BOOL,h)
spawn=api(K,'CreateProcessW',w.BOOL,s,w.LPWSTR,p,p,w.BOOL,d,p,s,c.POINTER(Si),c.POINTER(Pi))
wait=api(K,'WaitForSingleObject',d,h,d)
stop=api(K,'TerminateProcess',w.BOOL,h,d)
close=api(K,'CloseHandle',w.BOOL,h)

import msvcrt
import subprocess


def run_private(args, folder, output, timeout=240):
    """Never switch the input desktop."""
    desk = 'WooStress' + uuid.uuid4().hex
    handle = newDesk(desk, None, None, 0, 0x10000000, None)
    if not handle:
        raise c.WinError(c.get_last_error())
    start = Si()
    start.cb = c.sizeof(Si)
    start.desktop = desk
    start.fields[7] = 0x100  # STARTF_USESTDHANDLES
    info = Pi()
    try:
        with open(os.devnull, 'rb') as inp, output.open('wb') as log:
            for i, stream in enumerate((inp, log, log)):
                start.io[i] = msvcrt.get_osfhandle(stream.fileno())
                os.set_handle_inheritable(start.io[i], True)
            cmd = c.create_unicode_buffer(subprocess.list2cmdline(args))
            if not spawn(str(args[0]), cmd, None, None, True, 0x08000000, None, str(folder),
                         c.byref(start), c.byref(info)):
                raise c.WinError(c.get_last_error())
            if wait(info.proc, timeout * 1000) != 0:
                stop(info.proc, 1)
                wait(info.proc, 5000)
                raise TimeoutError(output)
            status = d()
            if not api(K, 'GetExitCodeProcess', w.BOOL, h, p)(info.proc, c.byref(status)):
                raise c.WinError(c.get_last_error())
            if status.value:
                raise RuntimeError((output, status.value))
    finally:
        if info.thread:
            close(info.thread)
            close(info.proc)
        endDesk(handle)
