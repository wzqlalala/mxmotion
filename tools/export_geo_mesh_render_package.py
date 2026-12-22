#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
导出几何 + 网格 + 渲染独立源码包（不含多体动力学、许可证与智能体模块）。

用法：
    uv run tools/export_geo_mesh_render_package.py                 # 只打源码包
    uv run tools/export_geo_mesh_render_package.py --with-sdk      # 同时打第三方 SDK 包
    uv run tools/export_geo_mesh_render_package.py --out-dir D:/交付
"""

from __future__ import annotations

import argparse
import datetime as _dt
import re
import shutil
import sys
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
TEMPLATE = REPO / "tools" / "geo_mesh_render_pkg"
PKG_NAME = "MxGeoMeshRender"

# 参与编译的源码目录（整目录复制）
SRC_DIRS = ["GeoKernel", "MeshKernel", "RenderBgfx", "Sketch", "GcsSolver"]

# Foundation 中不对外提供的文件：许可证、加密、国产化合规与任务栏重启
FOUNDATION_EXCLUDE = {
    "MxLicenseManager.h", "MxLicenseManager.cpp",
    "MxDomesticCompliance.h", "MxDomesticCompliance.cpp",
    "mDES.h", "mDES.cpp",
}
FOUNDATION_EXCLUDE_DIRS = {"Win32"}

# 单独挑出的文件
EXTRA_SRC_FILES = [
    "PluginBridge/MxHostProviders.h",
    "PluginBridge/MxHostProviders.cpp",
    "UiShell/MxAsyncTaskRunner.h",
    "UiShell/MxAsyncTaskRunner.cpp",
    "UiShell/MxParamWidgets.h",
    "UiShell/MxParamWidgets.cpp",
]

# 仅供参考的工作台界面代码（依赖完整主窗口，不参与编译）
REFERENCE_FILES = [
    "GeometryWorkbench/MxGeometryWorkbench.h",
    "GeometryWorkbench/MxGeometryWorkbench.cpp",
    "GeometryWorkbench/MxGeometryInspectPanels.cpp",
    "GeometryWorkbench/MxAdvancedCadPanels.cpp",
    "SketchWorkbench/MxSketchWorkbench.h",
    "SketchWorkbench/MxSketchWorkbench.cpp",
    "MeshWorkbench/MxMeshWorkbench.h",
    "MeshWorkbench/MxMeshWorkbench.cpp",
    "UiShell/MxFeatureModelingPanel.h",
    "UiShell/MxFeatureModelingPanel.cpp",
]

CMAKE_FILES = ["BgfxSdk.cmake", "PatchBgfxWin7Compat.cmake", "shaderc_alloc_shim.cpp"]

SDK_SUBDIRS = ["Qt", "QtAdvancedDocking", "OpenCASCADE_1", "oneTBB", "FreeType", "eigen", "bgfx_sdk"]

# 打包后编译代码中不允许出现的依赖
FORBIDDEN_INCLUDE = re.compile(
    r'#\s*include\s*[<"](MotionCore/|MotionWorkbench/|XiaoMai/|motion/|Native\w+\.h|'
    r'MxLicenseManager\.h|mDES\.h|MxDomesticCompliance\.h|UiShell/MxMainWindow\.h)'
)
RESOURCE_REF = re.compile(r':/mMainWidgets/([A-Za-z0-9_./\-]+\.(?:png|svg|qss|css|ico|jpg|qm))')


def copy_file(src: Path, dst: Path) -> None:
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst)


def stage_sources(stage: Path) -> None:
    src_root = REPO / "src"
    for d in SRC_DIRS:
        shutil.copytree(src_root / d, stage / "src" / d)

    for f in (src_root / "Foundation").rglob("*"):
        if not f.is_file():
            continue
        rel = f.relative_to(src_root)
        if f.name in FOUNDATION_EXCLUDE or any(p in FOUNDATION_EXCLUDE_DIRS for p in rel.parts):
            continue
        copy_file(f, stage / "src" / rel)

    for rel in EXTRA_SRC_FILES:
        copy_file(src_root / rel, stage / "src" / rel)

    for rel in REFERENCE_FILES:
        copy_file(src_root / rel, stage / "reference" / "workbench_ui" / rel)

    shutil.copytree(REPO / "shaders", stage / "shaders")
    for name in CMAKE_FILES:
        copy_file(REPO / "cmake" / name, stage / "cmake" / name)

    # 模板：CMakeLists、演示程序、说明文档、一键编译脚本
    for f in TEMPLATE.rglob("*"):
        if f.is_file():
            copy_file(f, stage / f.relative_to(TEMPLATE))

    # Windows 批处理必须使用 CRLF 换行
    for f in stage.rglob("*.cmd"):
        data = f.read_bytes().replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
        f.write_bytes(data)


def stage_resources(stage: Path) -> list[str]:
    """扫描编译源码与样式表中引用的资源，生成精简 qrc。"""
    ui_root = REPO / "resources" / "ui"
    refs: set[str] = set()
    scan_files = [p for p in (stage / "src").rglob("*") if p.suffix in {".h", ".cpp"}]
    scan_files += [p for p in (stage / "examples").rglob("*") if p.suffix in {".h", ".cpp"}]
    for p in scan_files:
        refs.update(RESOURCE_REF.findall(p.read_text(encoding="utf-8", errors="ignore")))

    # 样式表内部还会引用图标，递归一层
    for qss in [r for r in list(refs) if r.endswith((".qss", ".css"))]:
        qss_path = ui_root / qss
        if qss_path.exists():
            refs.update(RESOURCE_REF.findall(qss_path.read_text(encoding="utf-8", errors="ignore")))

    present = sorted(r for r in refs if (ui_root / r).exists())
    missing = sorted(r for r in refs if not (ui_root / r).exists())
    for rel in present:
        copy_file(ui_root / rel, stage / "resources" / rel)

    lines = ['<!DOCTYPE RCC>', '<RCC version="1.0">', '    <qresource prefix="/mMainWidgets">']
    lines += [f"        <file>{rel}</file>" for rel in present]
    lines += ["    </qresource>", "</RCC>", ""]
    (stage / "resources" / "mxgmr_resources.qrc").write_text("\n".join(lines), encoding="utf-8")
    if missing:
        print(f"[资源] 源码引用但仓库中不存在的资源 {len(missing)} 个（运行时自动忽略）：")
        for m in missing:
            print(f"    {m}")
    return present


def audit(stage: Path) -> None:
    bad: list[str] = []
    for p in list((stage / "src").rglob("*")) + list((stage / "examples").rglob("*")):
        if p.suffix not in {".h", ".cpp"}:
            continue
        for ln, line in enumerate(p.read_text(encoding="utf-8", errors="ignore").splitlines(), 1):
            if FORBIDDEN_INCLUDE.search(line):
                bad.append(f"{p.relative_to(stage)}:{ln}: {line.strip()}")
    if bad:
        print("[审计] 编译源码中仍有被剔除模块的引用：")
        print("\n".join(bad))
        raise SystemExit(2)
    print("[审计] 编译源码不含多体、许可证、智能体与主窗口依赖")


def zip_dir(src_dir: Path, zip_path: Path, arc_root: str) -> tuple[int, int]:
    zip_path.parent.mkdir(parents=True, exist_ok=True)
    if zip_path.exists():
        zip_path.unlink()
    count = 0
    raw = 0
    with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
        for f in sorted(src_dir.rglob("*")):
            if f.is_file():
                zf.write(f, f"{arc_root}/{f.relative_to(src_dir).as_posix()}")
                count += 1
                raw += f.stat().st_size
    return count, raw


def zip_sdk(zip_path: Path) -> tuple[int, int]:
    sdk_root = REPO / ".local" / "sdk"
    zip_path.parent.mkdir(parents=True, exist_ok=True)
    if zip_path.exists():
        zip_path.unlink()
    count = 0
    raw = 0
    skip_dirs = {".git", "__pycache__"}
    with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
        for sub in SDK_SUBDIRS:
            base = sdk_root / sub
            if not base.exists():
                raise SystemExit(f"缺少第三方目录 {base}")
            for f in sorted(base.rglob("*")):
                if not f.is_file() or any(p in skip_dirs for p in f.parts):
                    continue
                if f.suffix.lower() in {".pdb", ".ilk", ".obj"}:
                    continue
                zf.write(f, f"third_party/sdk/{f.relative_to(sdk_root).as_posix()}")
                count += 1
                raw += f.stat().st_size
    return count, raw


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out-dir", type=Path, default=REPO.parent / "对外交付")
    ap.add_argument("--stage-dir", type=Path, default=REPO / ".local" / "pkg_geo_mesh_render")
    ap.add_argument("--with-sdk", action="store_true")
    ap.add_argument("--no-zip", action="store_true")
    args = ap.parse_args()

    stage = args.stage_dir / PKG_NAME
    if args.stage_dir.exists():
        shutil.rmtree(args.stage_dir)
    stage.mkdir(parents=True)

    stage_sources(stage)
    res = stage_resources(stage)
    audit(stage)

    files = [p for p in stage.rglob("*") if p.is_file()]
    print(f"[源码] 已整理 {len(files)} 个文件到 {stage}（资源 {len(res)} 个）")

    if args.no_zip:
        return 0

    date = _dt.date.today().strftime("%Y%m%d")
    src_zip = args.out_dir / f"{PKG_NAME}_几何网格渲染源码_{date}.zip"
    n, raw = zip_dir(stage, src_zip, PKG_NAME)
    print(f"[打包] {src_zip}  文件 {n}  原始 {raw / 1048576:.1f} MB  压缩后 {src_zip.stat().st_size / 1048576:.1f} MB")

    if args.with_sdk:
        sdk_zip = args.out_dir / f"{PKG_NAME}_ThirdParty_SDK_win64.zip"
        n, raw = zip_sdk(sdk_zip)
        print(f"[打包] {sdk_zip}  文件 {n}  原始 {raw / 1048576:.1f} MB  压缩后 {sdk_zip.stat().st_size / 1048576:.1f} MB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
