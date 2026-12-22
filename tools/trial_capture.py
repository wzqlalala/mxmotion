"""Run the opt-in trial recorder in a private Windows desktop. No global input."""
import argparse
import ctypes as c
from ctypes import wintypes as w
from pathlib import Path
import json
import os
import subprocess
import uuid


class StartupInfo(c.Structure):
    _fields_ = [("cb",w.DWORD), ("lpReserved", w.LPWSTR), ("lpDesktop",w.LPWSTR),
                ("lpTitle", w.LPWSTR)] + [(s,w.DWORD) for s in
                ("dwX","dwY","dwXSize","dwYSize","dwXCountChars","dwYCountChars","dwFillAttribute","dwFlags")] + [
                ("wShowWindow",w.WORD),("cbReserved2",w.WORD),("lpReserved2",c.c_void_p),
                ("hStdInput",w.HANDLE),("hStdOutput",w.HANDLE),("hStdError",w.HANDLE)]


class ProcessInfo(c.Structure):
    _fields_ = [("hProcess",w.HANDLE), ("hThread",w.HANDLE), ("dwProcessId",w.DWORD), ("dwThreadId",w.DWORD)]


def private_process(argv, cwd, timeout):
    u = c.WinDLL("user32",use_last_error=True)
    k = c.WinDLL("kernel32",use_last_error=True)
    u.CreateDesktopW.restype = w.HANDLE
    u.CreateDesktopW.argtypes = [w.LPCWSTR,w.LPCWSTR,c.c_void_p,w.DWORD,w.DWORD,c.c_void_p]
    u.CloseDesktop.argtypes = [w.HANDLE]
    k.CreateProcessW.argtypes = [w.LPCWSTR,w.LPWSTR,c.c_void_p,c.c_void_p,w.BOOL,w.DWORD,c.c_void_p,
                                  w.LPCWSTR,c.POINTER(StartupInfo),c.POINTER(ProcessInfo)]
    k.CloseHandle.argtypes = [w.HANDLE]
    k.WaitForSingleObject.argtypes = [w.HANDLE,w.DWORD]
    k.GetExitCodeProcess.argtypes = [w.HANDLE,c.POINTER(w.DWORD)]
    k.TerminateProcess.argtypes = [w.HANDLE,w.UINT]
    name = "MxSimTrial_"+uuid.uuid4().hex
    desk = u.CreateDesktopW(name,None,None,0,0x10000000,None)
    if not desk:
        raise c.WinError(c.get_last_error())
    try:
        si,pi = StartupInfo(),ProcessInfo()
        si.cb = c.sizeof(si)
        si.lpDesktop = name
        command = c.create_unicode_buffer(subprocess.list2cmdline([str(x) for x in argv]))
        if not k.CreateProcessW(str(argv[0]),command,None,None,False,0,None,str(cwd),c.byref(si),c.byref(pi)):
            raise c.WinError(c.get_last_error())
        k.CloseHandle(pi.hThread)
        try:
            if k.WaitForSingleObject(pi.hProcess,timeout*1000) != 0:
                # Only the test process created here, using its handle, never an interactive window.
                k.TerminateProcess(pi.hProcess,124)
                k.WaitForSingleObject(pi.hProcess,5000)
                raise TimeoutError(f"trial capture {pi.dwProcessId}")
            rc = w.DWORD()
            if not k.GetExitCodeProcess(pi.hProcess,c.byref(rc)):
                raise c.WinError(c.get_last_error())
            return rc.value
        finally:
            k.CloseHandle(pi.hProcess)
    finally:
        u.CloseDesktop(desk)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("recipe", type=Path)
    parser.add_argument("--build",type=Path,default=Path("build-next"))
    parser.add_argument("--timeout",type=int,default=195)
    parser.add_argument("--out",type=Path)
    parser.add_argument("--preview",action="store_true")
    opts = parser.parse_args()
    build = opts.build.resolve()
    take = json.loads(opts.recipe.read_text(encoding="utf-8-sig"))
    path = (opts.out or build/"capture"/opts.recipe.stem).resolve()
    path.mkdir(exist_ok=True,parents=True)
    if take.get("video") and not opts.preview:
        import imageio_ffmpeg
        os.environ["MX_TRIAL_ENCODER"] = imageio_ffmpeg.get_ffmpeg_exe()
    os.environ["MX_TRIAL_TAKE"] = str(opts.recipe.resolve())
    os.environ["MX_TRIAL_PREVIEW"] = str(int(opts.preview))
    os.environ["QT_SCALE_FACTOR"] = "1"
    os.environ["QT_AUTO_SCREEN_SCALE_FACTOR"] = "0"
    rc = private_process([build/"bin/MxMotion.exe","--measurement-smoke",path],build,opts.timeout)
    log = path/"events.tsv"
    print(path,rc)
    if log.exists():
        print("\n".join(log.read_text(encoding="utf-8-sig").splitlines()[-5:]))
    return 1 if rc else 0


if __name__ == "__main__":
    raise SystemExit(main())
