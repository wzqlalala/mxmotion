#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
组装 MxSim.Motion 内置《案例库/》目录（含多领域三维几何、多体/刚柔/机电液模型与中文案例说明）。
"""

from __future__ import annotations

import re
import shutil
import zipfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
CASE_LIB_ROOT = REPO_ROOT / "案例库"
DOCS_EXAMPLES_DIR = REPO_ROOT / "docs" / "examples"
LOCAL_EXAMPLES_DIR = REPO_ROOT / "examples"
REF_INDUSTRIAL_LIB = REPO_ROOT.parent / "mxmotion" / "典型工业算例库"

COMPETITOR_REPLACEMENTS = (
    (re.compile(r"\bAdams\b", re.IGNORECASE), "主流商业多体软件"),
    (re.compile(r"\bRecurDyn\b", re.IGNORECASE), "主流商业多体软件"),
    (re.compile(r"\bSIMPACK\b", re.IGNORECASE), "主流商业多体软件"),
)


def scrub_text(md_text: str) -> str:
    out = md_text
    for pat, repl in COMPETITOR_REPLACEMENTS:
        out = pat.sub(repl, out)
    return out.strip() + "\n"


def write_readme(case_dir: Path, title: str, body: str) -> None:
    case_dir.mkdir(parents=True, exist_ok=True)
    text = f"# {title}\n\n{scrub_text(body)}"
    (case_dir / "案例说明.md").write_text(text, encoding="utf-8")


def unpack_zip_case(zip_name: str, rel_dst: str, title: str, desc: str) -> None:
    src_zip = DOCS_EXAMPLES_DIR / zip_name
    if not src_zip.exists():
        raise FileNotFoundError(f"缺少算例包: {src_zip}")
    dst_dir = CASE_LIB_ROOT / rel_dst
    if dst_dir.exists():
        shutil.rmtree(dst_dir)
    dst_dir.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(src_zip, "r") as zf:
        zf.extractall(dst_dir)
    write_readme(dst_dir, title, desc)


def copy_industrial_case(src_folder_name: str, rel_dst: str, fallback_title: str) -> None:
    src_dir = REF_INDUSTRIAL_LIB / src_folder_name
    if not src_dir.exists():
        raise FileNotFoundError(f"缺少工业案例源目录: {src_dir}")
    dst_dir = CASE_LIB_ROOT / rel_dst
    if dst_dir.exists():
        shutil.rmtree(dst_dir)
    dst_dir.mkdir(parents=True, exist_ok=True)

    keep_exts = {".json", ".step", ".stp", ".mnf", ".fmu", ".mxmotion", ".mxcae"}
    for f in sorted(src_dir.iterdir()):
        if not f.is_file():
            continue
        name_low = f.name.lower()
        if f.name == "target_bucket_trajectory.csv":
            shutil.copy2(f, dst_dir / f.name)
            continue
        if any(skip_kw in name_low for skip_kw in ("metrics", "验收", "核验", "检查")):
            continue
        if f.suffix.lower() in keep_exts:
            shutil.copy2(f, dst_dir / f.name)

    src_md = src_dir / "算例说明.md"
    if src_md.exists():
        raw_md = scrub_text(src_md.read_text(encoding="utf-8", errors="replace"))
        (dst_dir / "案例说明.md").write_text(raw_md, encoding="utf-8")
    else:
        write_readme(dst_dir, fallback_title, f"打开本目录下的 `.motion.json` 即可自动加载配套三维几何与仿真工况。")


def populate_all() -> None:
    CASE_LIB_ROOT.mkdir(parents=True, exist_ok=True)

    # ================= 01_基础机构与精密传动 =================
    unpack_zip_case(
        "viewport-picking.zip",
        "01_基础机构与精密传动/01_四槽轮间歇分度机构",
        "四槽轮间歇分度机构",
        "包含主动拨盘、四槽轮与机架底座的经典间歇分度机构算例。\n\n"
        "- 模型文件：`geneva.motion.json` 与配套三维几何 `geneva.step`。\n"
        "- 考察要点：销槽周期性啮合接触、停歇段锁止弧限位以及分度角速度与接触冲击力提取。",
    )

    # 02_精密行星齿轮减速器总成（将原启动默认演示模型归档为标准内置案例）
    pg_dir = CASE_LIB_ROOT / "01_基础机构与精密传动/02_精密行星齿轮减速器总成"
    if pg_dir.exists():
        shutil.rmtree(pg_dir)
    pg_dir.mkdir(parents=True, exist_ok=True)
    pg_step_candidates = [
        REPO_ROOT / "build-next" / "m0_smoke_out" / "planetary_gearbox_roundtrip.step",
        REPO_ROOT / "dist" / "planetary_gearbox.step",
    ]
    copied_pg = False
    for cand in pg_step_candidates:
        if cand.exists():
            shutil.copy2(cand, pg_dir / "planetary_gearbox.step")
            copied_pg = True
            break
    if not copied_pg:
        raise FileNotFoundError("未找到 planetary_gearbox_roundtrip.step，请先运行一次 M0 生成 STEP")
    write_readme(
        pg_dir,
        "精密行星齿轮减速器总成",
        "由 9 类享元原型驱动 22 个三维装配实例的多级行星齿轮减速器总成模型。\n\n"
        "- 模型文件：`planetary_gearbox.step`（含上下箱体法兰、半透明观察盖、太阳轮、4 个周转行星轮、行星架、销轴组与 8 颗紧固螺栓）。\n"
        "- 考察要点：享元多级装配树浏览、三维剖切面检视、单实例/同原型独立四面体网格剖分、一键生成运动体与同轴运动副识别。",
    )

    copy_industrial_case(
        "09_精密阿基米德蜗轮蜗杆高比传动与摩擦接触",
        "01_基础机构与精密传动/03_精密阿基米德蜗轮蜗杆高比传动",
        "精密阿基米德蜗轮蜗杆高比传动",
    )
    copy_industrial_case(
        "03_挖掘装载机铲斗36件反转四杆防死点寻优",
        "01_基础机构与精密传动/04_挖掘装载机铲斗反转四杆防死点寻优",
        "挖掘装载机铲斗反转四杆防死点寻优",
    )

    # ================= 02_碰撞接触与缓冲动力学 =================
    unpack_zip_case(
        "drop-ball-buffer.zip",
        "02_碰撞接触与缓冲动力学/01_落球非线性速度缓冲冲击",
        "落球非线性速度缓冲冲击",
        "自由落球撞击带非线性速度刚度与阻尼本构缓冲台面的冲击算例。\n\n"
        "- 模型文件：`drop-ball-velocity-buffer.motion.json` 与 `drop-ball-velocity-buffer.step`。\n"
        "- 考察要点：三维解析/网格接触力、初速度锁存恢复系数曲线及缓冲反弹时程校验。",
    )
    unpack_zip_case(
        "landing-gear-drop.zip",
        "02_碰撞接触与缓冲动力学/02_航空起落架油气缓冲落震",
        "航空起落架油气缓冲落震",
        "机身吊篮—油气缓冲支柱—机轮与跑道接触耦合落震冲击算例。\n\n"
        "- 模型文件：`landing-gear-oleo-drop.motion.json` 与 `landing-gear-oleo-drop.step`。\n"
        "- 考察要点：油气弹簧多变指数气压与油孔平方阻尼耗能、轮胎接地冲击以及载荷—行程闭合滞回示功环绘制。",
    )
    copy_industrial_case(
        "06_三级门架液压叉车30件多级导轨与链缆耦合",
        "02_碰撞接触与缓冲动力学/03_三级门架液压叉车多级导轨与链缆耦合",
        "三级门架液压叉车多级导轨与链缆耦合",
    )
    copy_industrial_case(
        "07_矿用铰接装载机15件Z型连杆与双缸EMA校核",
        "02_碰撞接触与缓冲动力学/04_矿用铰接装载机Z型连杆与双缸EMA校核",
        "矿用铰接装载机Z型连杆与双缸EMA校核",
    )

    # ================= 03_刚柔耦合与动态应力 =================
    beam_dir = CASE_LIB_ROOT / "03_刚柔耦合与动态应力/01_悬臂梁独立接口模态缩减"
    if beam_dir.exists():
        shutil.rmtree(beam_dir)
    beam_dir.mkdir(parents=True, exist_ok=True)
    shutil.copy2(LOCAL_EXAMPLES_DIR / "native-independent-beam.mxmotion", beam_dir / "native-independent-beam.mxmotion")
    write_readme(
        beam_dir,
        "悬臂梁独立接口模态缩减",
        "采用自研四面体网格与 Craig-Bampton 固定界面模态缩减的刚柔耦合基准算例。\n\n"
        "- 模型文件：`native-independent-beam.mxmotion` 自包含工程包。\n"
        "- 考察要点：独立接口自动收组、真实模态振型检查器及浮动参考系下弹性变形与 17 分量动态应力恢复。",
    )
    copy_industrial_case(
        "14_起落架撑杆刚柔耦合与动态应力",
        "03_刚柔耦合与动态应力/02_起落架撑杆刚柔耦合与动态应力",
        "起落架撑杆刚柔耦合与动态应力",
    )
    unpack_zip_case(
        "micro-motor-isolation.zip",
        "03_刚柔耦合与动态应力/03_微特电机精密齿轮箱刚柔与频域隔振",
        "微特电机精密齿轮箱刚柔与频域隔振",
        "集成残余矢量增广柔性悬臂底座、一维伺服 FMU 参数映射与橡胶衬套隔振悬置的综合算例。\n\n"
        "- 模型文件：`micro_motor_precision_gearbox.motion.json`、`micro_motor_precision_gearbox.stp` 与 `micro_motor_servo_1d.fmu`。\n"
        "- 考察要点：残余矢量模态补偿、工作点状态空间线性化、频域强迫振动 Bode 图与隔振刚度阻尼参数寻优。",
    )

    # ================= 04_机电液多物理场协同 =================
    unpack_zip_case(
        "hydraulic-motor.zip",
        "04_机电液多物理场协同/01_比例阀控液压马达回路",
        "比例阀控液压马达回路",
        "比例换向阀控液压马达驱动齿轮齿条机构换向传动的机液耦合算例。\n\n"
        "- 模型文件：`gear-rack-hydraulic-motor.motion.json` 与 `gear-rack.step`。\n"
        "- 考察要点：二维机电液回路原理图浏览、液压容腔压力动态响应与机械负载反力实时耦合。",
    )
    unpack_zip_case(
        "servo-bus.zip",
        "04_机电液多物理场协同/02_双轴共母线伺服定位转台",
        "双轴共母线伺服定位转台",
        "双轴永磁伺服电机共享直流母线、逆变器限流与闭环 PID 定位控制算例。\n\n"
        "- 模型文件：`dual-axis-positioner.motion.json` 与 `dual-axis-positioner.step`。\n"
        "- 考察要点：直流母线电压波动、制动能量回馈与多轴机电耦合定位精度分析。",
    )
    copy_industrial_case(
        "01_航空舵面双耳支臂EHA伺服配平与线性化",
        "04_机电液多物理场协同/03_航空舵面双耳支臂EHA伺服配平与线性化",
        "航空舵面双耳支臂EHA伺服配平与线性化",
    )
    copy_industrial_case(
        "05_履带挖掘机16件双缸动臂斗杆电液协同",
        "04_机电液多物理场协同/04_履带挖掘机双缸动臂斗杆电液协同",
        "履带挖掘机双缸动臂斗杆电液协同",
    )
    copy_industrial_case(
        "12_火箭双轴伺服万向推力矢量架闭环控制",
        "04_机电液多物理场协同/05_火箭双轴伺服万向推力矢量控制",
        "火箭双轴伺服万向推力矢量控制",
    )

    (CASE_LIB_ROOT / "案例库目录说明.txt").write_text(
        "MxSim.Motion 内置工程案例库\n"
        "============================\n"
        "本目录按工程领域收录 4 大类共 16 套典型三维几何、多体动力学、刚柔耦合与机电液协同仿真案例：\n"
        "  01_基础机构与精密传动\n"
        "  02_碰撞接触与缓冲动力学\n"
        "  03_刚柔耦合与动态应力\n"
        "  04_机电液多物理场协同\n\n"
        "使用方法：\n"
        "1. 在软件内点击「主页 -> 文件 -> 案例库」或左上角「文件 -> 案例库」，可按领域筛选、查阅说明并一键加载；\n"
        "2. 也可直接将自定义的 .motion.json / .mxcae / .mxmotion / .step 案例文件夹放入本目录，软件会自动扫描识别。\n",
        encoding="utf-8",
    )

    all_files = [p for p in CASE_LIB_ROOT.rglob("*") if p.is_file()]
    total_mb = sum(p.stat().st_size for p in all_files) / 1048576.0
    case_dirs = [d for d in CASE_LIB_ROOT.glob("*/*") if d.is_dir()]
    print(f"[CASE-LIB] 已组装内置案例库: {CASE_LIB_ROOT} (共 {len(case_dirs)} 套案例, {len(all_files)} 个文件, {total_mb:.2f} MB)")


if __name__ == "__main__":
    populate_all()
