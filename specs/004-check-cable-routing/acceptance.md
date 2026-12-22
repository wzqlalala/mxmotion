# 布线反馈与全行程约束优化验收记录

2026-12-22 · 主版 · lite-occ · Cable1

[规格](spec.md)　[计划](plan.md)　[实施任务](tasks.md)　[复核步骤](quickstart.md)　[公开依据](research.md)

## 需求与实测证据

| 要求 | 实测 |
| --- | --- |
| FR-001、FR-002、SC-001 | MotionLimitsAndMovingSurface 的移动平面首次触限 0.3 s，0.5 s 最小净距 −1 mm，误差限 10⁻⁶ mm。另验临界、缺帧、未确定和不同候选姿态。原工程 651 帧两夹具由力分量独立取模，绝对差小于 10⁻⁸ N。首端 0.298 s 首次过 150 N，0.362 s 达 233.891657 N。 |
| FR-003、FR-004、SC-001、SC-002 | 练习 31 取 10 mm 增量，优先增大最小半径。无附加限制和指定 150 N、线间 0、接线盒 52 mm 两次均推荐 6。仅线间 69.2 mm 改推 1。再合用 150 N 和接线盒 54 mm 则无解。检查量纲、停止、失效、选择超限候选、另存重开和原子输出。31-limited.csv、31-strict.csv、31-none.csv 分别 7 行 44 列，保留旧列。 |
| FR-005、SC-003 | 练习 30 轴向和平面拖动、插点、撤销、Esc、径向超限和穿入保护通过。原长约 253.34 mm，输入 0.25 m 不允许应用，20 N 量纲报错，清空恢复。全部 20 件、净距 2 mm 和半径 15 mm 条件下，路径约 210.626033 mm。重开后复算 201 帧，初始中心线长度一致。 |
| FR-007、SC-004 | 发动机接线盒按 STEP 实例 BOX 配对，主版 279、Next 280，均可用名称筛出。无匹配使旧候选失效。夹点 X=205 mm、面 X=145 mm、半径 7 mm 的名义净距为 53 mm。0.641 s 的帧间估计 52.99982618 mm，短弧姿态与节点插值引起约 −0.000174 mm 位置偏差。此量不作为解析移动平面单元测试的误差。 |
| FR-003、FR-004、SC-002 | 方案 6 初始中心线 359.237 → 369.137 mm，最小半径 75.648796 → 98.847368 mm，峰值力 233.891657 → 141.490161 N，线间净距 70.115 → 68.1214 mm。每次分段表 651 × 32 行。重新求解后半径与按时间分组的分段最小值相差小于 7 × 10⁻⁸ mm。原有 77 帧半径不足、104 帧力超限，应用后两项均为 0。 |
| FR-006、FR-008、SC-005 | 截面复用、排线空间包络、模板校验、发布手册和两端真实程序通过。内部清单分工作区、建模、布线、夹具、求解、校核、优化、后处理和应用。首版 29 项中 16 项两端实测、1 项引擎实测、8 项部分支持、4 项待开发。来源和检查方法逐行列出。 |

**适用边界**　规定 ±10° 倾转，时长 1.3 s。使用每条候选自己的位姿和离散受力记录。三角面距离不判断初始实体包含。零件净距、线间距离不能表明存在接触力。未做真实发动机点火、振动或寿命测量。

## 复验条件

- 独立 MotionEngine 的 src/tests/unit_tests/fea/utest_FEA_CableLine.cpp 与工作台分开编译。运行下面的命令。非集成组 97/97，通过专用示例 5/5。单独运行 3 个包络数值测试均通过。最新线缆头文件与主版随附 SDK 一致。
- 主版用 tools/run_measurement_trial.py 的独立桌面入口，30、32 增加 --trial-panels --trial-cables 和 MX_TRIAL_CABLE_SECTION=1。31 启用 MX_TRIAL_ARCH、MX_TRIAL_ARCH_GAP 及 MX_TRIAL_ARCH_LIMITS。 MX_TRIAL_PROFILE 与 MX_TRIAL_CASES 选择练习号。交互断言见 GUI/src/Extensions/Motion/Advanced/TrialCableRouting.h 与 TrialCableDynamics.h。使用程序内事件与真实视图抓取，无前台操作。
- 实际解压包的三项专项分别为 30 为 51 项、31 为 31 项、32 为 34 项，连同截面、运动包络、新建布线、压板、材料站和双线共 173 项断言，失败 0。1920×1080 正常窗口之外，1366×768 和 1536×864 配 QT_SCALE_FACTOR=1.25 分别复跑 30 至 32，断言数与各自常规窗口相同。
- 安装包内 32 项练习、5 个模板、73 个拒绝样本、19 个兼容写法通过。匹配 23 个 STEP 与 2 个截面文件。手册已生成并复核目录与版面，操作手册 147 页，设计手册 43 页。正式程序与目录不带内部对标表。
- 主版启动器在含空格和中文的目录再次打开 3 个原始工程及两端各 3 个应用后的工程。3 对应用后模型由同一程序复算，历史曲线文件逐字节相同。Next 另走启动器完成练习 32 的 36 项。跨版本互开与两端各自的独立求解分开计数。

~~~powershell
cmake --build F:/MxMotion-Cable-1221/engine --parallel 5
ctest --test-dir F:/MxMotion-Cable-1221/engine -LE integration --output-on-failure -j 4
ctest --test-dir F:/MxMotion-Cable-1221/example --output-on-failure
~~~

## 证据位置与兼容范围

- 试用程序 MxSim.Motion_独立试用_20261222_Cable1.zip，共 3311 个文件。SHA-256 为 8378aa3b54160c5494af57e5b556ef5d18250b01baa3f26f805cd26985bad144。基包 MxSim.Motion_独立试用_20261222_Aircraft1.zip。已合并航空更新并补跑航空入口、解算及导出。
- 内网包 MxExt_Motion_20261222_Cable1.zip，共 2989 项，压缩包 SHA-256 为 f4dee1654b1e590cc30094c31b02ff2d9032ced3c0224782383d203459be377c。核对了内外包及仓库交付副本。
- 原始日志 F:/MxMotion-Cable-1221/logs/e-ctest-space8.log，实际程序记录 F:/MxMotion-Cable-1221/evidence/m-练习号-joint8，另有 m-练习号-j8-small 和 m-练习号-j8-scale。
- 交接副本 F:/MxMotion-线缆试用-20261222/03 计算结果/主版。在同级的 04 内部评审/复验记录 运行说明.txt 内命令，用 verify_trials.py、verify_envelopes.py 复算。研究脚本位于 [独立数值复算](../../../research/线缆专用模块_20261221/verify_trials.py) 和 [包络回读](../../../research/线缆专用模块_20261221/verify_envelopes.py)。
- Windows 10 x64 本机运行。检查原启动器、两处各 41 个 10.0.10240.16384 UCRT 文件、匹配 MSVC 14.44 运行库、TBB 兼容层与 OpenGL 路由。未做 Windows 7 SP1 和 Windows 11 实机或持久运行试验。商业软件对照限公开说明，未在同机做同模型对算。
