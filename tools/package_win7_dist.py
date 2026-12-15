#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
MxSim.Motion (next-occ-bgfx) Win7 SP1 / Win10 / Win11 单包通跑组装与全量二进制审计脚本

职责：
1. 确保生成 Win7 兼容的 oneTBB 垫片 (tbb_k32.dll + 改写导入表后的 tbb12.dll)；
2. 从 build-next 组装 dist/（MotionLauncher.exe、启动MxMotion.bat、Config/launcher.config、
   bin/MxMotion.exe、Qt5、OCCT 7.9.1、FreeType、MotionEngine、MSVC 14.44 运行库及 41 个
   Windows 7 专用 10.0.10240.16384 App-Local UCRT DLL，纯净版 docs/ 与 Examples/）；
3. 严禁强杀正在运行的 MxMotion.exe：遇文件占用 (WinError 32) 自动同卷原子移入 .local/old_locked_bins/；
4. 执行全量 PE 静态审计（SubsystemVersion <= 6.01、零 Win8+ 未代理导入符号、零 WinRT 依赖、
   MotionLauncher 纯静态零 CRT、主程序与启动器均内嵌多分辨率图标资源、dist/docs 零 .md 源文件）；
5. 可选 (--smoke) 通过 dist/MotionLauncher.exe 连续实测“硬件 D3D11”与“WARP 纯软光栅 (模拟无显卡 Win7/虚拟机/远程桌面)”双模式渲染冒烟。
"""

from __future__ import annotations

import argparse
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_BUILD_DIR = REPO_ROOT / "build-next"
DEFAULT_DIST_DIR = REPO_ROOT / "dist"
LOCKED_BACKUP_DIR = REPO_ROOT / ".local" / "old_locked_bins"

WIN7_UCRT_DIR = Path(r"C:\Program Files (x86)\Windows Kits\10\Redist\ucrt\DLLs\x64")
MSVC_REDIST_ROOT = Path(r"D:\Program Files\Siemens\ChronoDev\BuildTools\VC\Redist\MSVC")

FORBIDDEN_MSVC_DLLS = {
    "vccorlib140.dll",   # 引入 Win8+ WinRT RoInitialize / api-ms-win-core-winrt-*
    "vcamp140.dll",      # 未使用的 C++ AMP 运行库
}

# Windows 8 / 8.1 / 10+ 新增且在未打补丁 Windows 7 SP1 x64 上不存在的典型系统导出符号
WIN8_PLUS_FORBIDDEN_IMPORTS = {
    "GetCurrentThreadStackLimits",
    "GetSystemTimePreciseAsFileTime",
    "CreateFile2",
    "WaitOnAddress",
    "WakeByAddressSingle",
    "WakeByAddressAll",
    "SetThreadDescription",
    "GetThreadDescription",
    "GetDpiForWindow",
    "GetDpiForSystem",
    "GetSystemMetricsForDpi",
    "AdjustWindowRectExForDpi",
    "SetProcessDpiAwareness",
    "SetProcessDpiAwarenessContext",
    "AreDpiAwarenessContextsEqual",
    "AddDllDirectory",
    "RemoveDllDirectory",
    "SetDefaultDllDirectories",
    "RoInitialize",
    "RoGetActivationFactory",
    "WindowsCreateStringReference",
    "CreateDXGIFactory2",
    "DXGIGetDebugInterface1",
    "VirtualAlloc2",
    "MapViewOfFile3",
    "DiscardVirtualMemory",
    "PrefetchVirtualMemory",
    "GetOverlappedResultEx",
    "GetTempPath2W",
    "GetTempPath2A",
    "ProcessPrng",
    "EnumDynamicTimeZoneInformation",
}

SKIP_BUILD_BIN_NAMES = {
    "mxstudio.exe",
    "mxstudio.pdb",
    "mxstudio.ilk",
    "mxstudio.exp",
    "mxstudio.lib",
    "robustpredicates.dll",
}
SKIP_BUILD_BIN_EXTS = {".pdb", ".ilk", ".exp", ".lib", ".obj"}
SKIP_BUILD_BIN_DIRS = {
    "m0_smoke_out",
    "m1_m2_smoke_out",
    "m3_mesh_smoke_out",
    "m4_motion_smoke_out",
    "m5_motion_parity_out",
    "xiaomai_v2_smoke_out",
    "fps_bench_out",
    "legacy_examples_out",
}


def safe_copy_file(src: Path, dst: Path) -> None:
    """同卷锁安全拷贝：绝不强杀用户正在运行的交互进程，若遇占用则原子改名移至 .local/old_locked_bins/。"""
    dst.parent.mkdir(parents=True, exist_ok=True)
    try:
        shutil.copy2(src, dst)
    except PermissionError:
        LOCKED_BACKUP_DIR.mkdir(parents=True, exist_ok=True)
        ts = time.strftime("%Y%m%d_%H%M%S") + f"_{int((time.time() % 1) * 1000):03d}"
        rotated = LOCKED_BACKUP_DIR / f"{dst.name}.{ts}.old"
        os.replace(dst, rotated)
        print(f"[HOT-SWAP] 目标被占用，已原子轮转至 {rotated}")
        shutil.copy2(src, dst)


def ensure_win7_tbb_shim() -> tuple[Path, Path]:
    shim_dir = REPO_ROOT / "tools" / "win7_tbb_shim"
    tbb_patched = shim_dir / "out" / "tbb12.dll"
    tbb_k32 = shim_dir / "out" / "tbb_k32.dll"
    if not (tbb_patched.exists() and tbb_k32.exists()):
        print("[TBB-SHIM] 正在编译 Windows 7 oneTBB 内核垫片...")
        subprocess.run([sys.executable, str(shim_dir / "build_win7_tbb.py")], check=True)
    return tbb_patched, tbb_k32


def locate_msvc_redist_dlls() -> list[Path]:
    if not MSVC_REDIST_ROOT.exists():
        raise FileNotFoundError(f"未找到 MSVC Redist 根目录: {MSVC_REDIST_ROOT}")
    ver_dirs = sorted(
        [d for d in MSVC_REDIST_ROOT.iterdir() if d.is_dir() and d.name[0].isdigit()],
        reverse=True,
    )
    if not ver_dirs:
        raise FileNotFoundError(f"未在 {MSVC_REDIST_ROOT} 下找到版本号子目录")
    picked = ver_dirs[0] / "x64"
    dlls: list[Path] = []
    for sub_name in ("Microsoft.VC143.CRT", "Microsoft.VC143.OpenMP"):
        sub = picked / sub_name
        if sub.exists():
            for f in sorted(sub.glob("*.dll")):
                if f.name.lower() not in FORBIDDEN_MSVC_DLLS:
                    dlls.append(f)
    return dlls


def locate_win7_ucrt_dlls() -> list[Path]:
    if not WIN7_UCRT_DIR.exists():
        raise FileNotFoundError(f"未找到 Win7 10.0.10240 UCRT 目录: {WIN7_UCRT_DIR}")
    dlls = sorted(WIN7_UCRT_DIR.glob("*.dll"))
    if len(dlls) != 41:
        raise RuntimeError(
            f"Win7 App-Local UCRT DLL 数量异常：期望 41 个 (10.0.10240.16384)，实际 {len(dlls)} 个 ({WIN7_UCRT_DIR})"
        )
    return dlls


def find_qt_vista_style_plugin() -> Path | None:
    cand = Path(
        r"E:\codex\UG\mxmotion\.local\base-ws-20261127\ThirdLib\thirdparty_release\Qt\plugins\styles\qwindowsvistastyle.dll"
    )
    return cand if cand.exists() else None


def stage_dist(build_dir: Path, dist_dir: Path) -> None:
    launcher_src = build_dir / "MotionLauncher.exe"
    main_exe_src = build_dir / "bin" / "MxMotion.exe"
    if not launcher_src.exists():
        raise FileNotFoundError(f"缺少构建产物: {launcher_src}")
    if not main_exe_src.exists():
        raise FileNotFoundError(f"缺少构建产物: {main_exe_src}")

    tbb_patched, tbb_k32 = ensure_win7_tbb_shim()
    msvc_dlls = locate_msvc_redist_dlls()
    ucrt_dlls = locate_win7_ucrt_dlls()

    for sub in ("Config", "ConfigFiles", "Examples", "License", "LogFiles", "Setting", "WorkingDir", "bin", "docs", "案例库"):
        (dist_dir / sub).mkdir(parents=True, exist_ok=True)

    # 清除早期测试遗留的 256 字节自动生成占位 license.lic，确保发布包严格执行真实许可证校验
    for stale_lic_dir in (dist_dir / "License", build_dir / "License"):
        cand_lic = stale_lic_dir / "license.lic"
        if cand_lic.exists() and cand_lic.stat().st_size == 256:
            try:
                cand_lic.unlink()
            except OSError:
                pass

    # 1. 启动器与快捷启动批处理、launcher.config
    safe_copy_file(launcher_src, dist_dir / "MotionLauncher.exe")
    (dist_dir / "启动MxMotion.bat").write_bytes(b'@echo off\r\nstart "" "%~dp0MotionLauncher.exe" %*\r\n')
    launcher_cfg = (
        '{\n'
        '  "PATH": {\n'
        '    "type": "env",\n'
        '    "rpath": [\n'
        '      "./bin"\n'
        '    ],\n'
        '    "apath": []\n'
        '  },\n'
        '  "MXR_FILE_PATH": {\n'
        '    "type": "env",\n'
        '    "rpath": [\n'
        '      "./bin"\n'
        '    ]\n'
        '  },\n'
        '  "THIRD_PARTY_DIR": {\n'
        '    "type": "env",\n'
        '    "rpath": [\n'
        '      "tools"\n'
        '    ]\n'
        '  },\n'
        '  "exePath": {\n'
        '    "type": "exe",\n'
        '    "rpath": [\n'
        '      "./bin/MxMotion.exe"\n'
        '    ]\n'
        '  }\n'
        '}\n'
    )
    (dist_dir / "Config" / "launcher.config").write_text(launcher_cfg, encoding="utf-8")

    # 2. 拷贝 build-next/bin 运行时文件（排除旧名残留、调试符号与冒烟输出目录）
    build_bin = build_dir / "bin"
    dist_bin = dist_dir / "bin"
    stale_studio = dist_bin / "MxStudio.exe"
    if stale_studio.exists():
        try:
            stale_studio.unlink()
        except PermissionError:
            pass
    stale_rpred = dist_bin / "RobustPredicates.dll"
    if stale_rpred.exists():
        try:
            stale_rpred.unlink()
        except PermissionError:
            pass

    for item in sorted(build_bin.rglob("*")):
        rel = item.relative_to(build_bin)
        if rel.parts[0] in SKIP_BUILD_BIN_DIRS:
            continue
        if item.is_dir():
            continue
        if item.name.lower() in SKIP_BUILD_BIN_NAMES or item.suffix.lower() in SKIP_BUILD_BIN_EXTS:
            continue
        safe_copy_file(item, dist_bin / rel)

    vista_style = find_qt_vista_style_plugin()
    if vista_style is not None:
        safe_copy_file(vista_style, dist_bin / "styles" / vista_style.name)

    fonts_src = REPO_ROOT / "resources" / "fonts"
    for otf_name in ("SourceHanSansSC-Normal.otf", "SourceHanSansSC-Regular.otf"):
        otf_file = fonts_src / otf_name
        if otf_file.exists():
            safe_copy_file(otf_file, dist_bin / otf_name)

    # 3. 覆盖 Win7 TBB 垫片、MSVC 14.44 运行库及 41 个 Win7 10.0.10240 UCRT
    safe_copy_file(tbb_patched, dist_bin / "tbb12.dll")
    safe_copy_file(tbb_k32, dist_bin / "tbb_k32.dll")
    forbidden_dst = dist_bin / "vccorlib140.dll"
    if forbidden_dst.exists():
        forbidden_dst.unlink()
    for dll in msvc_dlls:
        safe_copy_file(dll, dist_bin / dll.name)
    for dll in ucrt_dlls:
        safe_copy_file(dll, dist_bin / dll.name)

    # 4. 纯净外发文档目录 dist/docs/（严格遵守 AGENTS.md：仅保留两份正式手册 PDF 与 examples/，绝不混入 .md 源文件）
    docs_src = REPO_ROOT / "docs"
    docs_dst = dist_dir / "docs"
    for stale_md in list(docs_dst.rglob("*.md")):
        stale_md.unlink()
    for pdf_name in ("MxSim_Motion_操作手册.pdf", "MxSim_Motion_设计手册.pdf"):
        pdf_src = docs_src / pdf_name
        if pdf_src.exists():
            safe_copy_file(pdf_src, docs_dst / pdf_name)
    if (docs_src / "examples").exists():
        for ex_file in sorted((docs_src / "examples").rglob("*")):
            if ex_file.is_file() and ex_file.suffix.lower() != ".md":
                safe_copy_file(ex_file, docs_dst / "examples" / ex_file.relative_to(docs_src / "examples"))

    # 5. 内置《案例库/》（按四大工程领域归档的三维几何、多体、刚柔耦合与机电液完整案例）及 Examples/
    case_lib_src = REPO_ROOT / "案例库"
    case_lib_dst = dist_dir / "案例库"
    if case_lib_src.exists():
        for cf in sorted(case_lib_src.rglob("*")):
            if cf.is_file():
                safe_copy_file(cf, case_lib_dst / cf.relative_to(case_lib_src))

    ex_root = REPO_ROOT / "examples"
    if ex_root.exists():
        for ex_file in sorted(ex_root.glob("*.mxmotion")):
            safe_copy_file(ex_file, dist_dir / "Examples" / ex_file.name)

    print(
        f"[STAGE] dist/ 组装完成: {dist_dir} "
        f"(MSVC CRT={len(msvc_dlls)}, Win7 UCRT={len(ucrt_dlls)}, TBB Win7 shim=2)"
    )


def parse_pe_info(path: Path) -> dict:
    data = path.read_bytes()
    if data[:2] != b"MZ":
        return {"valid": False}
    pe_off = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe_off : pe_off + 4] != b"PE\x00\x00":
        return {"valid": False}
    num_sec = struct.unpack_from("<H", data, pe_off + 6)[0]
    opt_size = struct.unpack_from("<H", data, pe_off + 20)[0]
    opt_off = pe_off + 24
    magic = struct.unpack_from("<H", data, opt_off)[0]
    is64 = magic == 0x20B
    maj_os, min_os, _, _, maj_sub, min_sub = struct.unpack_from("<HHHHHH", data, opt_off + 40)
    dd_off = opt_off + (112 if is64 else 96)
    sec_off = opt_off + opt_size
    sections = []
    for i in range(num_sec):
        s = sec_off + i * 40
        vs, va, rs, ptr = struct.unpack_from("<IIII", data, s + 8)
        sections.append((va, vs, ptr, rs))

    def rva_to_off(rva: int) -> int | None:
        for va, vs, ptr, rs in sections:
            if va <= rva < va + max(vs, rs):
                off = ptr + (rva - va)
                if off < len(data):
                    return off
        return None

    def read_cstr(off: int | None) -> str:
        if off is None or off >= len(data):
            return ""
        end = data.find(b"\x00", off)
        return data[off:end].decode("ascii", "replace") if end != -1 else ""

    imports: dict[str, list[str]] = {}
    step = 8 if is64 else 4
    ord_flag = (1 << 63) if is64 else (1 << 31)

    # Directory 1: Normal Imports
    imp_rva, _ = struct.unpack_from("<II", data, dd_off + 1 * 8)
    if imp_rva:
        off = rva_to_off(imp_rva)
        while off is not None and off + 20 <= len(data):
            ilt, _, _, name_rva, iat = struct.unpack_from("<IIIII", data, off)
            if not (ilt or name_rva or iat):
                break
            dll = read_cstr(rva_to_off(name_rva))
            fns = imports.setdefault(dll, [])
            th_off = rva_to_off(ilt if ilt else iat)
            while th_off is not None and th_off + step <= len(data):
                val = struct.unpack_from("<Q" if is64 else "<I", data, th_off)[0]
                if val == 0:
                    break
                if not (val & ord_flag):
                    ho = rva_to_off(val & 0x7FFFFFFF)
                    if ho is not None:
                        fns.append(read_cstr(ho + 2))
                th_off += step
            off += 20

    # Directory 13: Delay-Load Imports
    dimp_rva, _ = struct.unpack_from("<II", data, dd_off + 13 * 8)
    if dimp_rva:
        off = rva_to_off(dimp_rva)
        while off is not None and off + 32 <= len(data):
            _, name_rva, _, _, int_rva, _, _, _ = struct.unpack_from("<IIIIIIII", data, off)
            if not name_rva:
                break
            dll = read_cstr(rva_to_off(name_rva))
            fns = imports.setdefault(dll, [])
            th_off = rva_to_off(int_rva)
            while th_off is not None and th_off + step <= len(data):
                val = struct.unpack_from("<Q" if is64 else "<I", data, th_off)[0]
                if val == 0:
                    break
                if not (val & ord_flag):
                    ho = rva_to_off(val & 0x7FFFFFFF)
                    if ho is not None:
                        fns.append(read_cstr(ho + 2))
                th_off += step
            off += 32

    # Directory 2: Top-level Resource Types (3=RT_ICON, 14=RT_GROUP_ICON, 16=RT_VERSION, 24=RT_MANIFEST)
    rsrc_rva, rsrc_sz = struct.unpack_from("<II", data, dd_off + 2 * 8)
    rsrc_types: set[int] = set()
    if rsrc_rva and rsrc_sz:
        roff = rva_to_off(rsrc_rva)
        if roff is not None and roff + 16 <= len(data):
            _, _, _, _, named_cnt, id_cnt = struct.unpack_from("<IIHHHH", data, roff)
            entry_off = roff + 16 + named_cnt * 8
            for _ in range(id_cnt):
                if entry_off + 8 <= len(data):
                    rid, _ = struct.unpack_from("<II", data, entry_off)
                    rsrc_types.add(rid)
                entry_off += 8

    return {
        "valid": True,
        "os_ver": (maj_os, min_os),
        "subsys_ver": (maj_sub, min_sub),
        "imports": imports,
        "rsrc_types": rsrc_types,
        "rsrc_size": rsrc_sz,
    }


def audit_dist_win7_compat(dist_dir: Path, require_clean_license: bool = False) -> None:
    errors: list[str] = []
    dist_bin = dist_dir / "bin"
    bundled_dlls_lower = {p.name.lower() for p in dist_bin.glob("*.dll")}

    binaries = [dist_dir / "MotionLauncher.exe"] + sorted(
        [p for p in dist_bin.rglob("*") if p.is_file() and p.suffix.lower() in (".exe", ".dll", ".pyd")]
    )

    for bp in binaries:
        if not bp.exists():
            errors.append(f"缺少必要二进制文件: {bp}")
            continue
        rel = bp.relative_to(dist_dir)
        info = parse_pe_info(bp)
        if not info.get("valid"):
            errors.append(f"{rel}: 非法 PE 头")
            continue

        # 1) Windows CreateProcess 仅对 .exe 主程序校验 SubsystemVersion <= 6.1 (Windows 7 SP1 为 6.1；微软官方 10.0.10240 UCRT DLL 头为 10.0 但 LdrLoadDll 不校验 DLL 子系统号)
        sub_maj, sub_min = info["subsys_ver"]
        if bp.suffix.lower() == ".exe" and (sub_maj, sub_min) > (6, 1):
            errors.append(f"{rel}: EXE PE SubsystemVersion={sub_maj}.{sub_min} 超出 Windows 7 SP1 上限 (6.1)")

        # 2) 检查导入 DLL 与函数符号（跳过微软官方签名 10.0.10240 UCRT 内部 api-ms 互指，以及已由 tbb_k32.dll 代理的 TEB 栈界限符号）
        is_ucrt_file = bp.name.lower().startswith("api-ms-win-") or bp.name.lower() == "ucrtbase.dll"
        for dll_name, fns in info["imports"].items():
            dl = dll_name.lower()
            if dl.startswith("api-ms-win-core-winrt"):
                errors.append(f"{rel}: 依赖 Win8+ WinRT 接口库 {dll_name}")
            if dl.startswith("api-ms-win-") and not is_ucrt_file and dl not in bundled_dlls_lower:
                errors.append(f"{rel}: 依赖未随包携带的 ApiSet 转发库 {dll_name}")
            if not is_ucrt_file and dl != "tbb_k32.dll":
                for fn in fns:
                    if fn in WIN8_PLUS_FORBIDDEN_IMPORTS:
                        errors.append(f"{rel}: 存在未代理的 Win8+ 导入符号 {dll_name}!{fn}")

    # 3) 专项校验 MotionLauncher.exe 纯静态零 CRT + 内嵌图标
    launcher_info = parse_pe_info(dist_dir / "MotionLauncher.exe")
    launcher_dlls = {d.lower() for d in launcher_info["imports"].keys()}
    allowed_launcher_dlls = {"kernel32.dll", "user32.dll", "shell32.dll"}
    extra_launcher_dlls = launcher_dlls - allowed_launcher_dlls
    if extra_launcher_dlls:
        errors.append(f"MotionLauncher.exe 非纯静态编译，意外依赖外部 DLL: {sorted(extra_launcher_dlls)}")
    if 14 not in launcher_info["rsrc_types"] or 3 not in launcher_info["rsrc_types"]:
        errors.append("MotionLauncher.exe 未内嵌 RT_GROUP_ICON / RT_ICON 图标资源")

    # 4) 专项校验 MxMotion.exe 内嵌图标与版本信息资源
    main_info = parse_pe_info(dist_bin / "MxMotion.exe")
    for req_rt, rt_name in ((3, "RT_ICON"), (14, "RT_GROUP_ICON"), (16, "RT_VERSION")):
        if req_rt not in main_info["rsrc_types"]:
            errors.append(f"bin/MxMotion.exe 缺少 {rt_name} 资源")

    # 5) 专项校验 tbb12.dll 已重定向至 tbb_k32.dll 且 tbb_k32.dll 零 CRT
    tbb_info = parse_pe_info(dist_bin / "tbb12.dll")
    tbb_dlls = {d.lower() for d in tbb_info["imports"].keys()}
    if "tbb_k32.dll" not in tbb_dlls:
        errors.append(f"bin/tbb12.dll 未重定向至 tbb_k32.dll (当前导入: {sorted(tbb_dlls)})")
    shim_info = parse_pe_info(dist_bin / "tbb_k32.dll")
    shim_dlls = {d.lower() for d in shim_info["imports"].keys()}
    if shim_dlls != {"kernel32.dll"}:
        errors.append(f"bin/tbb_k32.dll 必须仅依赖 KERNEL32.dll，实际: {sorted(shim_dlls)}")

    # 6) 专项校验 Win7 10.0.10240 App-Local UCRT 数量严格为 41 个且不存在 vccorlib140.dll
    api_ms_count = len(list(dist_bin.glob("api-ms-win-*.dll")))
    if api_ms_count != 40 or not (dist_bin / "ucrtbase.dll").exists():
        errors.append(f"dist/bin Win7 UCRT 集合不完整: api-ms-win-*.dll={api_ms_count} (期望 40) + ucrtbase.dll")
    if (dist_bin / "vccorlib140.dll").exists():
        errors.append("dist/bin 严禁包含 vccorlib140.dll")
    if (dist_bin / "RobustPredicates.dll").exists():
        errors.append("dist/bin 严禁携带 RobustPredicates.dll，几何精确谓词已由自研无传染许可证 MxExactPredicates 接管")

    # 7) 专项校验 dist/docs 发布纯净性及 dist/License 无自动伪造 license.lic（保留开发者已手动激活的 MxLicense.lic，--clean-license 外发模式下严格零 .lic）
    md_leaks = list((dist_dir / "docs").rglob("*.md"))
    if md_leaks:
        errors.append(f"dist/docs 混入 Markdown 源文件: {[str(p.relative_to(dist_dir)) for p in md_leaks]}")
    forged_lic = dist_dir / "License" / "license.lic"
    if forged_lic.exists():
        errors.append(f"dist/License 严禁存在自动生成的占位许可证文件: {forged_lic}")
    if require_clean_license:
        for any_lic in sorted((dist_dir / "License").glob("*.lic")):
            errors.append(f"外发纯净模式下 dist/License 严禁包含任何许可证文件: {any_lic}")

    if errors:
        print("[AUDIT FAILED] Windows 7/10/11 静态兼容性审计发现问题：")
        for e in errors:
            print("  -", e)
        raise SystemExit(1)

    print(
        f"[AUDIT PASS] 全量 {len(binaries)} 个 PE 二进制文件通过 Windows 7 SP1 / 10 / 11 兼容性审计！"
        f" (MxMotion.exe RSRC={main_info['rsrc_size']}B, MotionLauncher.exe 纯静态 DLLs={sorted(launcher_dlls)})"
    )


def run_dual_mode_smoke(dist_dir: Path) -> None:
    launcher = dist_dir / "MotionLauncher.exe"
    log_dir = dist_dir / "LogFiles"
    pre_dmps = set(log_dir.glob("*.dmp"))

    for mode_label, extra_env, expected_tag in (
        ("Hardware D3D11", {"MX_RENDER_BACKEND": ""}, "Hardware GPU"),
        ("WARP Software D3D11 (Win7 VM/RDP Fallback)", {"MX_RENDER_BACKEND": "warp"}, "WARP Software Rasterizer"),
    ):
        with tempfile.TemporaryDirectory(prefix="mxmotion_dist_smoke_") as tmp_out:
            splash_shot = Path(tmp_out) / "splash_captured.png"
            env = os.environ.copy()
            env["MXMOTION_SILENT_UI"] = "1"
            env["MX_CAPTURE_SPLASH_TO"] = str(splash_shot)
            for k, v in extra_env.items():
                if v:
                    env[k] = v
                else:
                    env.pop(k, None)
                    env.pop("MX_D3D11_BACKEND", None)

            print(f"[SMOKE] 正在通过 MotionLauncher.exe 验证 [{mode_label}] 模式...")
            res = subprocess.run(
                [str(launcher), "--m0-smoke", tmp_out],
                cwd=str(dist_dir),
                env=env,
                timeout=90,
            )
            if res.returncode != 0:
                raise RuntimeError(f"[{mode_label}] MotionLauncher 冒烟退出码非 0: {res.returncode}")

            post_dmps = set(log_dir.glob("*.dmp")) - pre_dmps
            if post_dmps:
                raise RuntimeError(f"[{mode_label}] 产生了崩溃转储文件: {post_dmps}")

            startup_log = (log_dir / "startup.log").read_text(encoding="utf-8", errors="replace")
            if expected_tag not in startup_log:
                raise RuntimeError(
                    f"[{mode_label}] startup.log 未匹配预期渲染后端 '{expected_tag}'，实际日志:\n{startup_log}"
                )
            if expected_tag == "WARP Software Rasterizer" and ("0x1414" not in startup_log and "0x0001" not in startup_log):
                raise RuntimeError(
                    f"[{mode_label}] 未命中微软真实 WARP 软件设备 (期望 0x1414/0x0001)，实际日志:\n{startup_log}"
                )
            pngs = list(Path(tmp_out).glob("*.png"))
            if not pngs:
                raise RuntimeError(f"[{mode_label}] 未产出任何视口渲染截图")
            if not splash_shot.exists() or splash_shot.stat().st_size < 4096:
                raise RuntimeError(f"[{mode_label}] 启动画面抓图校验失败: {splash_shot}")
            print(
                f"[SMOKE PASS] [{mode_label}] 通过 (启动画面={splash_shot.stat().st_size}B, 截图={len(pngs)} 张) -> "
                f"{startup_log.strip().splitlines()[-1]}"
            )

    # 3) 真实无许可证目录启动器主动弹窗冒烟：若本机开发者已手动激活 MxLicense.lic 则指向空白临时许可目录检验开箱主动弹出「警告」与「许可证」窗口，且零自动写盘
    with tempfile.TemporaryDirectory(prefix="mxmotion_dist_lic_popup_") as popup_out:
        user_activated_lic = (dist_dir / "License" / "MxLicense.lic").exists()
        isolated_lic_root = Path(popup_out) / "clean_dist_root"
        (isolated_lic_root / "License").mkdir(parents=True, exist_ok=True)
        env_popup = os.environ.copy()
        env_popup.pop("MXMOTION_SILENT_UI", None)
        env_popup.pop("MX_FORCE_LICENSE_GATE_CHECK", None)
        if user_activated_lic:
            env_popup["MX_LICENSE_ROOT_OVERRIDE"] = str(isolated_lic_root)
            checked_lic_dir = isolated_lic_root / "License"
        else:
            env_popup.pop("MX_LICENSE_ROOT_OVERRIDE", None)
            checked_lic_dir = dist_dir / "License"
        print("[SMOKE] 正在通过 dist/MotionLauncher.exe 验证真实无许可证开箱主动弹窗...")
        res_popup = subprocess.run(
            [str(launcher), "--verify-license-popup", popup_out],
            cwd=str(dist_dir),
            env=env_popup,
            timeout=30,
        )
        verify_txt_path = Path(popup_out) / "startup_popup_verify.txt"
        verify_txt = verify_txt_path.read_text(encoding="utf-8", errors="replace") if verify_txt_path.exists() else ""
        if (
            res_popup.returncode != 0
            or "warn_native_vis=1" not in verify_txt
            or "lic_native_vis=1" not in verify_txt
            or "no_file_dlg_ghost_hwnd=1" not in verify_txt
        ):
            raise RuntimeError(
                f"[无许可证主动弹窗] 校验失败 (exit={res_popup.returncode}):\n{verify_txt}"
            )
        leaked_lics = list(checked_lic_dir.glob("*.lic"))
        if leaked_lics or (dist_dir / "License" / "license.lic").exists():
            raise RuntimeError(f"冒烟后意外生成了许可证文件: {leaked_lics}")
        print("[SMOKE PASS] [无许可证开箱主动弹窗] 通过 (warn_native_vis=1, lic_native_vis=1, 零自动生成许可)")


def main() -> None:
    ap = argparse.ArgumentParser(description="组装并审计 MxSim.Motion Win7/10/11 单一发布包 dist/")
    ap.add_argument("--build-dir", type=Path, default=DEFAULT_BUILD_DIR)
    ap.add_argument("--dist-dir", type=Path, default=DEFAULT_DIST_DIR)
    ap.add_argument("--audit-only", action="store_true", help="仅对现有 dist/ 执行全量静态 PE 审计")
    ap.add_argument("--clean-license", action="store_true", help="外发纯净审计模式：要求 dist/License 下不含任何已激活 .lic")
    ap.add_argument("--smoke", action="store_true", help="组装并审计后执行硬件 D3D11 + WARP 纯软光栅双模式启动器冒烟")
    args = ap.parse_args()

    if not args.audit_only:
        stage_dist(args.build_dir, args.dist_dir)
    audit_dist_win7_compat(args.dist_dir, require_clean_license=args.clean_license)
    if args.smoke:
        run_dual_mode_smoke(args.dist_dir)


if __name__ == "__main__":
    main()
