"""复用 lite-occ 的 Ninja / MSVC Release 对象，独立运行求解层回归。"""
import argparse
import hashlib
import os
from pathlib import Path
import re
import subprocess
import sys
import time

TOOLS = Path(__file__).resolve().parent
ROOT = TOOLS.parents[1]
SOURCE = ROOT / "GUI/src/Extensions/Motion"
if not SOURCE.is_dir():
    SOURCE = ROOT / "src/Extensions/Motion"
DEFAULT_BUILD = ROOT / ".local/base-ws-20261127/build-base-gui"


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build_check(build, out, geometry=False, mechanisms=False, cables=False, contact=False):
    rules = (build / "build.ninja").read_text(encoding="utf-8")
    cache = (build / "CMakeCache.txt").read_text(encoding="utf-8")
    compiler = re.search(r"^CMAKE_CXX_COMPILER:FILEPATH=(.+)$", cache, re.MULTILINE)
    settings = re.search(
        r"build [^\n]*NativeMotionSolver.cpp.obj: [^\n]+\n"
        r"  DEFINES = ([^\n]+)\n  FLAGS = ([^\n]+)\n  INCLUDES = ([^\n]+)", rules)
    libs = re.search(r"# Link the shared library Release\\MxExt_Motion\.dll.*?"
                     r"\n  LINK_LIBRARIES = (.*?)\n", rules, re.DOTALL)
    if not (compiler and settings and libs):
        raise RuntimeError("需要 MSVC x64 Release 的 lite-occ Ninja 构建目录")
    vc = next(p for p in Path(compiler[1]).parents if p.name.lower() == "vc")
    vcvars = vc / "Auxiliary/Build/vcvars64.bat"
    project = build / "src/Extensions/Motion"
    objects = project / "CMakeFiles/MxExt_Motion.dir"
    moc = next((project / "MxExt_Motion_autogen").rglob("moc_MotionVelocityCurveForce.cpp"))
    # 直接复用 GUI 编译的求解、数据及曲线对象。只需单独编译入口和相关 Qt 元对象。
    excluded = {"NativeMotionDiagnostics", "NativeKinematicStudy"}
    engine = [p for p in sorted((SOURCE / "Engine").glob("Native*.cpp")) if p.stem not in excluded]
    engine.extend(SOURCE / "Engine" / f"{name}.cpp" for name in
                  ("FemMesh", "FlexModalBasis", "FlexResultScalars", "MotionVelocityCurveForce"))
    engine.extend([SOURCE / "UI/MotionCurveTable.cpp", SOURCE / "UI/Panels/mMotionFlexMxExport.cpp"])
    # 这些组件与工作台一起编译，独立求解测试也要链接相同的对象。
    engine.extend(SOURCE / name for name in (
        "Advanced/TrialAircraftData.cpp",
        "Advanced/TrialAircraftSystemsData.cpp",
        "MotionEngine/include/motion/physics/FlexibleContact.cpp",
    ))
    entry = "geometry" if geometry else "mechanisms" if mechanisms else "cables" if cables else "check"
    if contact:
        entry = "flex_contact"
    if entry == "check":
        engine.append(SOURCE / "Engine" / "MotionLinearizationEngine.cpp")
    if geometry or mechanisms:
        engine.append(SOURCE / "Engine" / "NativeKinematicStudy.cpp")
    if geometry:
        engine.extend(SOURCE / "Advanced" / f"{name}.cpp" for name in
                      ("MxMotionGeometry", "MxMotionSweep", "MxMotionSweepExport", "MxFlexStressRecovery"))
    linked = []
    for src in engine:
        obj = objects / (str(src.relative_to(SOURCE)) + ".obj")
        if not obj.is_file() or obj.stat().st_mtime < src.stat().st_mtime:
            raise RuntimeError(f"请先重编 MxExt_Motion，缺少或过期的对象: {obj}")
        linked.append(obj)
    linked.extend(sorted((objects / "Data/MechMotionData").glob("*.obj")))
    flags = " ".join(settings.groups()) + " /D_SILENCE_STDEXT_ARR_ITERS_DEPRECATION_WARNING"
    if entry == "check":
        flags += " /DMX_CHECK_ACTUATOR_LINEARIZATION"
    compile_rsp = out / "compile.rsp"
    link_rsp = out / "link.rsp"
    compile_rsp.write_text(
        f'{flags} /nologo /c "{TOOLS / entry}.cpp" "{moc}"\n', encoding="utf-8-sig")
    inputs = "\n".join(f'"{obj}"' for obj in linked)
    link_rsp.write_text(
        f'/nologo /machine:x64 /OPT:REF /OPT:ICF /incremental:no /out:"{out / "check.exe"}" '
        f'"{out / entry}.obj" "{out / "moc_MotionVelocityCurveForce.obj"}"\n'
        f'{inputs}\n{libs[1]}\n', encoding="utf-8-sig")
    # 通过环境变量传路径，支持包含空格和中文的目录。
    script = out / "build_check.cmd"
    script.write_text(
        '@echo off\ncall "%MX_CHECK_VC%" || exit /b 1\n'
        'cl @compile.rsp || exit /b 1\ncd /d "%MX_CHECK_BUILD%" || exit /b 1\n'
        'link @"%MX_CHECK_LINK%"\n', encoding="ascii")
    env = dict(os.environ, MX_CHECK_VC=str(vcvars), MX_CHECK_BUILD=str(build), MX_CHECK_LINK=str(link_rsp))
    subprocess.run(["cmd.exe", "/d", "/c", "build_check.cmd"], cwd=out, env=env, check=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--build", type=Path, default=DEFAULT_BUILD)
    ap.add_argument("--runtime", type=Path, default=ROOT / "dist/bin", help="GUI 的 Qt 和运行库目录")
    ap.add_argument("--examples", type=Path, default=ROOT / "docs/examples/measurement")
    ap.add_argument("--out", type=Path, default=ROOT / ".local" / time.strftime("engine-%Y%m%d-%H%M%S"))
    group = ap.add_mutually_exclusive_group()
    group.add_argument("--mechanisms", action="store_true", help="复核运动体驱动、耦合副、柔性接口和传动角")
    group.add_argument("--geometry", action="store_true", help="复核轨迹、组合包络与柔体应力恢复")
    group.add_argument("--cables", action="store_true", help="复核线缆、滑轮、夹具、截面、接触与阻尼")
    group.add_argument("--flex-contact", action="store_true", help="复核柔性接触中止、重算、分离及停用")
    args = ap.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    build = args.build.resolve()
    runtime = args.runtime.resolve()
    model_paths = [args.examples.resolve(), ROOT / "examples"]
    if args.mechanisms:
        model_paths = [args.examples.resolve()]
        for directory, name in (("典型工业算例库", "backhoe-bucket-4bar-opt"), ("机电液算例", "gear-rack-hydraulic-motor")):
            candidates = sorted((ROOT / directory).glob(f"*/{name}.motion.json"))
            if len(candidates) != 1:
                ap.error(f"应有一份 {directory} 下的 {name}.motion.json，实际 {len(candidates)} 份")
            model_paths.append(candidates[0].parent)
    build_check(build, out, args.geometry, args.mechanisms, args.cables, args.flex_contact)
    system = Path(os.environ["SystemRoot"])
    paths = [build / "Release", runtime, runtime / "mxlibi", system / "System32", system]
    env = dict(os.environ, PATH=os.pathsep.join(map(str, paths)), OMP_NUM_THREADS="2")
    for dll in ("motionengine.dll", "MotionEngine_modal.dll"):
        linked = build / "Release" / dll
        sdk = SOURCE / "MotionEngine/bin" / dll
        if sha(linked) != sha(sdk):
            raise RuntimeError(f"{dll} 与本端 SDK 不同，请核对使用的构建和 ABI")
        print(dll, sha(linked))
    print("输出目录", out, flush=True)
    log = out / "results.log"
    with log.open("wb") as stream:
        result = subprocess.run([str(out / "check.exe"), *map(str, model_paths)],
                                env=env, cwd=out, stdout=stream, stderr=subprocess.STDOUT)
    lines = log.read_text(encoding="utf-8", errors="replace").splitlines()
    for line in lines:
        if line.startswith(("OK ", "FAIL ", "ERROR ")):
            print(line)
    return result.returncode or int(not any(x.startswith("OK ") for x in lines))


if __name__ == "__main__":
    sys.exit(main())
