"""在单独的 Windows 桌面运行已部署的 Qt 回归，避免改变用户前台焦点。"""
from pathlib import Path
import argparse,ctypes as c, ctypes.wintypes as w, os, subprocess, sys, time, uuid

class Startup(c.Structure):
    _fields_=[("cb",w.DWORD),("reserved",w.LPWSTR),("desktop",w.LPWSTR),("title",w.LPWSTR)]+[
        (k,w.DWORD) for k in ("x","y","sx","sy","cx","cy","attr","flags")]+[
        ("show",w.WORD),("cbReserved",w.WORD),("reserved2",c.c_void_p),
        ("stdin",w.HANDLE),("stdout",w.HANDLE),("stderr",w.HANDLE)]
class Info(c.Structure):
    _fields_=[("process",w.HANDLE),("thread",w.HANDLE),("pid",w.DWORD),("tid",w.DWORD)]

def run(folder,output,extra,limit,launcher=False):
    k=c.WinDLL("kernel32",use_last_error=True)
    u=c.WinDLL("user32",use_last_error=True)
    u.CreateDesktopW.restype=w.HANDLE
    u.CreateDesktopW.argtypes=[w.LPCWSTR,w.LPCWSTR,c.c_void_p,w.DWORD,w.DWORD,c.c_void_p]
    k.CreateProcessW.argtypes=[w.LPCWSTR,w.LPWSTR,c.c_void_p,c.c_void_p,w.BOOL,w.DWORD,c.c_void_p,w.LPCWSTR,c.POINTER(Startup),c.POINTER(Info)]
    name="MxTrial_"+uuid.uuid4().hex
    desk=u.CreateDesktopW(name,None,None,0,0x1ff,None)
    if not desk: raise c.WinError(c.get_last_error())
    startup=Startup()
    startup.cb=c.sizeof(startup)
    startup.desktop=name
    info=Info()
    output.mkdir(parents=True,exist_ok=True)
    exe=folder/"MotionLauncher.exe" if launcher else folder/"bin"/"MxMotion.exe"
    if "--tender" in extra:
        args=[str(exe),"--motion-swarm-smoke",str(output),"tender"]
    else:
        mode=[] if "--migration-trial" in extra else ["--measurement-trial"]
        args=[str(exe),"--motion-self-test",str(output),*mode,*extra]
    cmd=c.create_unicode_buffer(subprocess.list2cmdline(args))
    root=Path(os.environ["SystemRoot"])
    os.environ["PATH"]=str(root/"System32")+";"+str(root)
    for key in ("QT_PLUGIN_PATH","QML2_IMPORT_PATH","PYTHONHOME","PYTHONPATH"):os.environ.pop(key,None)
    try:
        if not k.CreateProcessW(str(exe),cmd,None,None,False,0,None,str(exe.parent),c.byref(startup),c.byref(info)):
            raise c.WinError(c.get_last_error())
        k.CloseHandle(w.HANDLE(info.thread))
        print("回归进程",info.pid," 输出目录",output,flush=True)
        proc=w.HANDLE(info.process)
        try:
            if k.WaitForSingleObject(proc,int(limit*1000))!=0:
                # 只清理本脚本刚创建、且仍在隔离桌面的自动化回归进程。
                k.TerminateProcess(proc,124)
                k.WaitForSingleObject(proc,5000)
                raise TimeoutError(f"独立回归超时 {limit} s")
            code=w.DWORD()
            k.GetExitCodeProcess(proc,c.byref(code))
            print("进程返回",hex(code.value))
            if "--migration-trial" in extra:
                p=output/"migration.json"
                if not p.is_file():return 2
                return int(code.value!=0)
            if "--tender" in extra:
                p=output/"swarm_smoke_report.txt"
                if not p.is_file():return 2
                lines=p.read_text(encoding="utf-8-sig").splitlines()
                for line in lines:
                    if "FAIL" in line:print(line[:260])
                print("验收记录",len(lines),"行")
                return int(code.value!=0 or not lines or any("FAIL" in s for s in lines))
            if "--trial-legacy" in extra:
                p=output/"legacy.txt"
                if not p.is_file():return 2
                lines=p.read_text(encoding="utf-8").splitlines()
                if lines:print(lines[-1])
                return int(code.value!=0 or not lines or " ms  PASS  " not in lines[-1])
            p=output/"trial.txt"
            if not p.is_file():return 2
            lines=p.read_text(encoding="utf-8").splitlines()
            for line in lines:
                if line.startswith("FAIL"):print(line)
            if lines:print(lines[-1])
            return int(code.value!=0 or not lines or not lines[-1].endswith("失败 0"))
        finally:k.CloseHandle(proc)
    finally:u.CloseDesktop(w.HANDLE(desk))

if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("folder",type=Path)
    parser.add_argument("output",type=Path)
    parser.add_argument("--timeout",type=int,default=360)
    parser.add_argument("--cases",default="")
    parser.add_argument("--panels",action="store_true")
    parser.add_argument("--monitor",action="store_true",help="验证先定位后开监测、区间、回读和曲线导出（默认练习 01）")
    parser.add_argument("--legacy",action="store_true")
    parser.add_argument("--tender",action="store_true",help="核对原有工作台、结构模型与载荷交换入口")
    parser.add_argument("--capture",action="store_true",help="在隔离桌面记录界面事件与操作帧")
    parser.add_argument("--scenes",action="store_true",help="实点全部试用练习的场景入口，可用 --cases 选择编号")
    parser.add_argument("--launcher",action="store_true",help="从发布包的启动器执行回归")
    arg=parser.parse_args()
    staged = os.environ.get("MX_CASES_STAGE", "").strip()
    if staged and not arg.legacy and not os.environ.get("MX_TRIAL_CASE_ROOT"):
        data = Path(staged).resolve() / "docs/examples/measurement"
        if not (data / "练习目录.json").is_file():
            parser.error(f"指定的复测目录不含试用练习 {data}")
        os.environ["MX_TRIAL_CASE_ROOT"] = str(data)
    os.environ["MX_TRIAL_CASES"]=arg.cases or ("01" if arg.monitor else "")
    if arg.capture:
        arg.panels=True
        os.environ["MX_TRIAL_CAPTURE"]="1"
    extra=[]
    if arg.monitor:extra=["--trial-monitor"]
    elif arg.scenes:extra=["--trial-panels","--trial-scenes"]
    elif arg.panels:extra=["--trial-panels"]
    elif arg.legacy:extra=["--trial-legacy"]
    elif arg.tender:extra=["--tender"]
    sys.exit(run(arg.folder.resolve(),arg.output.resolve(),extra,arg.timeout,arg.launcher))
