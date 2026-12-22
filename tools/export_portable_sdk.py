#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
生成 MxSim.Motion 绿色免安装 Windows x64 编译依赖 SDK (.local/sdk/ 与 .local/mxmotion-next-sdk-win64.zip)。

收集清单（纯 Release，精简剔除 QML/QtWebEngine/3D/Debug 等无关体积）：
  1. Qt 5.15.2（Core, Gui, Widgets, Svg, PrintSupport, Network, ANGLE + moc/rcc/uic/qmake + 必需插件）
  2. QtAdvancedDocking 4.4.1
  3. OpenCASCADE 7.9.1
  4. oneTBB + Windows 7 oneTBB 内核垫片 (tbb12.dll + tbb_k32.dll)
  5. FreeType
  6. Eigen 3.4（仅 Eigen/ 与 unsupported/ 头文件）
  7. MotionEngine 预编译核心库与模态库（头文件 + .lib + .dll）
  8. bgfx / bimg / bx 编译必需源码（include/src/3rdparty/tools/shaderc，剔除 .git 与示例二进制）

用法：
  uv run python tools/export_portable_sdk.py
"""

from __future__ import annotations

import argparse
import json
import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent


def probe_first_existing(candidates: list[Path | None], marker: str, label: str) -> Path:
    for cand in candidates:
        if cand and (cand / marker).exists():
            return cand
    searched = "\n  - ".join(str(c) for c in candidates if c)
    raise FileNotFoundError(f"未找到 {label}（校验标识: {marker}），已探测路径:\n  - {searched}")


def clean_copy_tree(src: Path, dst: Path, ignore_patterns: tuple[str, ...] = ()) -> None:
    if dst.exists():
        shutil.rmtree(dst)
    ignore = shutil.ignore_patterns(*ignore_patterns) if ignore_patterns else None
    shutil.copytree(src, dst, ignore=ignore)


def patch_qt_cmake_release_only(cmake_file: Path) -> None:
    text = cmake_file.read_text(encoding="utf-8")
    text = re.sub(
        r"[ \t]*_populate_\w+_target_properties\(\s*DEBUG\b[^\n]*\)\r?\n?",
        "",
        text,
    )
    text = re.sub(
        r"[ \t]*_populate_qt5gui_gl_target_properties\([^)\n]*\bDEBUG\b[^\n]*\)\r?\n?",
        "",
        text,
    )
    text = re.sub(
        r"[ \t]*set_property\(TARGET Qt5::WinMain APPEND PROPERTY IMPORTED_CONFIGURATIONS DEBUG\)"
        r"[\s\S]*?IMPORTED_LOCATION_DEBUG[^\n]*\r?\n[ \t]*\)\r?\n?",
        "",
        text,
    )
    cmake_file.write_text(text, encoding="utf-8")


def stage_qt_release(qt_src: Path, qt_dst: Path) -> None:
    print(f"[SDK] 收集精简 Qt5 Release: {qt_src}")
    if qt_dst.exists():
        shutil.rmtree(qt_dst)
    (qt_dst / "bin").mkdir(parents=True, exist_ok=True)
    (qt_dst / "lib").mkdir(parents=True, exist_ok=True)
    (qt_dst / "include").mkdir(parents=True, exist_ok=True)

    # 1. bin (代码生成工具 + 运行时 DLL + qt.conf)
    qt_bin_files = (
        "moc.exe", "rcc.exe", "uic.exe", "qmake.exe",
        "Qt5Core.dll", "Qt5Gui.dll", "Qt5Widgets.dll",
        "Qt5Svg.dll", "Qt5PrintSupport.dll", "Qt5Network.dll",
        "libEGL.dll", "libGLESv2.dll", "d3dcompiler_47.dll", "opengl32sw.dll",
    )
    for fname in qt_bin_files:
        fsrc = qt_src / "bin" / fname
        if fsrc.exists():
            shutil.copy2(fsrc, qt_dst / "bin" / fname)
    (qt_dst / "bin" / "qt.conf").write_text("[Paths]\nPrefix = ..\n", encoding="ascii")

    # 2. lib
    qt_lib_files = (
        "qtmain.lib", "Qt5Core.lib", "Qt5Gui.lib", "Qt5Widgets.lib",
        "Qt5Svg.lib", "Qt5PrintSupport.lib", "Qt5Network.lib",
        "libEGL.lib", "libGLESv2.lib",
    )
    for fname in qt_lib_files:
        fsrc = qt_src / "lib" / fname
        if fsrc.exists():
            shutil.copy2(fsrc, qt_dst / "lib" / fname)

    # 3. include（含 5.15.x Private 私有头，供 qzipreader_p.h 等使用）
    qt_inc_dirs = ("QtCore", "QtGui", "QtWidgets", "QtSvg", "QtPrintSupport", "QtNetwork", "QtANGLE")
    for dname in qt_inc_dirs:
        dsrc = qt_src / "include" / dname
        if dsrc.exists():
            shutil.copytree(dsrc, qt_dst / "include" / dname)

    # 4. mkspecs（Qt5CoreConfigExtrasMkspecDir.cmake 依赖 win32-msvc 与 .pri）
    mkspecs_dst = qt_dst / "mkspecs"
    mkspecs_dst.mkdir(parents=True, exist_ok=True)
    for sub in ("win32-msvc", "common", "features"):
        ssrc = qt_src / "mkspecs" / sub
        if ssrc.exists():
            shutil.copytree(ssrc, mkspecs_dst / sub)
    for pri in ("qconfig.pri", "qmodule.pri", "qdevice.pri"):
        psrc = qt_src / "mkspecs" / pri
        if psrc.exists():
            shutil.copy2(psrc, mkspecs_dst / pri)

    # 5. plugins（仅拷贝桌面渲染与导出所需 Release 插件）
    plugin_map = {
        "platforms": ("qwindows.dll", "qoffscreen.dll", "qminimal.dll"),
        "imageformats": ("qsvg.dll", "qico.dll", "qjpeg.dll", "qgif.dll"),
        "styles": ("qwindowsvistastyle.dll",),
        "iconengines": ("qsvgicon.dll",),
        "printsupport": ("windowsprintersupport.dll",),
    }
    for sub, dlls in plugin_map.items():
        (qt_dst / "plugins" / sub).mkdir(parents=True, exist_ok=True)
        for dll in dlls:
            psrc = qt_src / "plugins" / sub / dll
            if psrc.exists():
                shutil.copy2(psrc, qt_dst / "plugins" / sub / dll)

    # 6. lib/cmake（仅保留 7 个模块的基础配置，剥离 DEBUG 与未使用插件静态检查）
    cmake_modules = ("Qt5", "Qt5Core", "Qt5Gui", "Qt5Widgets", "Qt5Svg", "Qt5PrintSupport", "Qt5Network")
    for mod in cmake_modules:
        msrc = qt_src / "lib" / "cmake" / mod
        mdst = qt_dst / "lib" / "cmake" / mod
        mdst.mkdir(parents=True, exist_ok=True)
        for f in msrc.glob("*.cmake"):
            if f.name.endswith("Plugin.cmake"):
                continue
            shutil.copy2(f, mdst / f.name)
            patch_qt_cmake_release_only(mdst / f.name)


def stage_bgfx_compile_sources(bgfx_src: Path, bgfx_dst: Path) -> dict[str, str]:
    print(f"[SDK] 收集 bgfx 编译期源码: {bgfx_src}")
    if bgfx_dst.exists():
        shutil.rmtree(bgfx_dst)
    commits: dict[str, str] = {}
    repo_subdirs = {
        "bx": ("include", "src", "3rdparty"),
        "bimg": ("include", "src", "3rdparty"),
        "bgfx": ("include", "src", "3rdparty", "tools/shaderc"),
    }
    for repo, subs in repo_subdirs.items():
        rsrc = bgfx_src / repo
        if (rsrc / ".git").exists():
            try:
                commits[repo] = subprocess.check_output(
                    ["git", "-C", str(rsrc), "rev-parse", "HEAD"], text=True
                ).strip()
            except Exception:
                pass
        for sub in subs:
            ssrc = rsrc / sub
            if ssrc.exists():
                shutil.copytree(ssrc, bgfx_dst / repo / sub, ignore=shutil.ignore_patterns(".git", "*.pdb", "*.obj"))
    return commits


def main() -> int:
    parser = argparse.ArgumentParser(description="打包 MxSim.Motion Windows x64 便携编译 SDK")
    parser.add_argument("--qt-src", type=Path, default=None)
    parser.add_argument("--thirdlib-src", type=Path, default=None)
    parser.add_argument("--bgfx-src", type=Path, default=None)
    parser.add_argument("--engine-src", type=Path, default=None)
    parser.add_argument("--eigen-src", type=Path, default=None)
    parser.add_argument("--out-dir", type=Path, default=REPO_ROOT / ".local" / "sdk")
    parser.add_argument("--zip-out", type=Path, default=REPO_ROOT / ".local" / "mxmotion-next-sdk-win64.zip")
    parser.add_argument("--no-zip", action="store_true")
    args = parser.parse_args()

    sibling_ws = REPO_ROOT.parent / "mxmotion" / ".local" / "base-ws-20261127" / "ThirdLib" / "thirdparty_release"

    qt_src = probe_first_existing(
        [args.qt_src, Path(r"D:\Qt\5.15.2\msvc2019_64"), Path(r"C:\Qt\5.15.2\msvc2019_64"), args.out_dir / "Qt"],
        "lib/cmake/Qt5/Qt5Config.cmake",
        "Qt 5.15 MSVC x64",
    )
    thirdlib_src = probe_first_existing(
        [args.thirdlib_src, sibling_ws, args.out_dir],
        "OpenCASCADE_1/include/STEPCAFControl_Reader.hxx",
        "OpenCASCADE 7.9.1 / QtADS / oneTBB / FreeType SDK 目录",
    )
    bgfx_src = probe_first_existing(
        [args.bgfx_src, REPO_ROOT / ".local" / "bgfx_sdk", args.out_dir / "bgfx_sdk"],
        "bgfx/src/amalgamated.cpp",
        "bx/bimg/bgfx 源码目录",
    )
    engine_src = probe_first_existing(
        [args.engine_src, REPO_ROOT / "third_party" / "MotionEngine", args.out_dir / "MotionEngine"],
        "lib/motionengine.lib",
        "MotionEngine 预编译 SDK 目录",
    )
    eigen_src = probe_first_existing(
        [
            args.eigen_src,
            REPO_ROOT / "motionengine" / "packages" / "eigen",
            REPO_ROOT.parent / "mxmotion" / "motionengine" / "packages" / "eigen",
            args.out_dir / "eigen",
        ],
        "Eigen/Core",
        "Eigen 3.4 头文件目录",
    )

    out_dir = args.out_dir.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    # 1. Qt 5.15.2 Release
    stage_qt_release(qt_src, out_dir / "Qt")

    # 2. OCCT 7.9.1 / QtADS / oneTBB / FreeType / RobustPredicates
    for pkg in ("OpenCASCADE_1", "QtAdvancedDocking", "oneTBB", "FreeType"):
        print(f"[SDK] 收集 {pkg}")
        psrc = thirdlib_src / pkg
        pdst = out_dir / pkg
        if psrc.resolve() != pdst.resolve():
            clean_copy_tree(psrc, pdst, ignore_patterns=("*.pdb", "*.ilk"))

    # 3. Eigen（仅头文件）
    print(f"[SDK] 收集 Eigen: {eigen_src}")
    eigen_dst = out_dir / "eigen"
    if eigen_src.resolve() != eigen_dst.resolve():
        if eigen_dst.exists():
            shutil.rmtree(eigen_dst)
        eigen_dst.mkdir(parents=True, exist_ok=True)
        for sub in ("Eigen", "unsupported"):
            if (eigen_src / sub).exists():
                shutil.copytree(eigen_src / sub, eigen_dst / sub)

    # 4. MotionEngine 预编译 SDK
    print(f"[SDK] 收集 MotionEngine: {engine_src}")
    me_dst = out_dir / "MotionEngine"
    if engine_src.resolve() != me_dst.resolve():
        clean_copy_tree(engine_src, me_dst, ignore_patterns=("*.pdb", "*.ilk"))

    # 5. bgfx 编译源码子集
    bgfx_commits = stage_bgfx_compile_sources(bgfx_src, out_dir / "bgfx_sdk")

    # 6. Win7 oneTBB 内核垫片
    shim_out = REPO_ROOT / "tools" / "win7_tbb_shim" / "out"
    if not ((shim_out / "tbb12.dll").exists() and (shim_out / "tbb_k32.dll").exists()):
        print("[SDK] 正在构建 Win7 oneTBB 垫片...")
        subprocess.run([sys.executable, str(REPO_ROOT / "tools" / "win7_tbb_shim" / "build_win7_tbb.py")], check=True)
    shim_dst = out_dir / "win7_tbb_shim"
    shim_dst.mkdir(parents=True, exist_ok=True)
    shutil.copy2(shim_out / "tbb12.dll", shim_dst / "tbb12.dll")
    shutil.copy2(shim_out / "tbb_k32.dll", shim_dst / "tbb_k32.dll")

    # 7. 清单文件
    total_files = sum(1 for p in out_dir.rglob("*") if p.is_file())
    total_bytes = sum(p.stat().st_size for p in out_dir.rglob("*") if p.is_file())
    manifest = {
        "sdk": "mxmotion-next-sdk-win64",
        "qtVersion": "5.15.2",
        "occtVersion": "7.9.1",
        "qtAdsVersion": "4.4.1",
        "bgfxCommits": bgfx_commits,
        "fileCount": total_files,
        "uncompressedMB": round(total_bytes / (1024 * 1024), 2),
    }
    (out_dir / "sdk_manifest.json").write_text(json.dumps(manifest, indent=2, ensure_ascii=False), encoding="utf-8")
    print(f"[SDK] 绿色目录就绪: {out_dir} ({total_files} files, {manifest['uncompressedMB']:.1f} MB)")

    if not args.no_zip:
        zip_path = args.zip_out.resolve()
        zip_path.parent.mkdir(parents=True, exist_ok=True)
        if zip_path.exists():
            zip_path.unlink()
        print(f"[SDK] 正在压缩生成 {zip_path} ...")
        with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
            for item in sorted(out_dir.rglob("*")):
                if item.is_file():
                    zf.write(item, item.relative_to(out_dir).as_posix())
        zip_mb = zip_path.stat().st_size / (1024 * 1024)
        print(f"[SDK] 压缩包已生成: {zip_path} ({zip_mb:.1f} MB)")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
