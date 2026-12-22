# 线缆原长、夹点位置和安装公差验收记录

2026-12-22 · 主版 · lite-occ · Cable1

[规格](spec.md)　[计划](plan.md)　[实施任务](tasks.md)　[复核步骤](quickstart.md)　[公开依据](research.md)

## 需求与实测证据

| 要求 | 实测 |
| --- | --- |
| FR-001、FR-002、SC-001 | 练习 32，原长、首端 X 调整范围分别为 ±2、±1 mm，两项公差 ±0.5、±0.05 mm。两项范围与公差全开 25 × 9 = 225 组。仅公差 9 组，均为空 1 组。验证 0.0005 m、无效量纲、负数、重复零项及截面原长换算。 |
| FR-003、SC-002 | EquilibriumShiftedSupport、FitToleranceAndRobustChoice、FitKeepsIntermediateMaterialStation 核对固定材料站、保持夹向的刚性支承偏移、自由端及错误位置。直线双固夹按 EA × (实际安装长度 / 实际原长 − 1) 逐样本检查轴向力，绝对差 ≤10⁻⁵ N。 |
| FR-004、FR-005、FR-007、SC-003 | FitBoundariesAndTie 覆盖等于上限、并列小改动优先、任一偏差失败淘汰。0.0389 N 时原设计 9 组力均超限。0.042 N 下按短原长排序，推荐方案 2，原长约 211.253 mm，首端 X 为 −9 mm。fit-none.csv、fit-results.csv 分别 9、225 行 56 列。两端的 225 个判定均一致，圆柱接管表面离散使净距最大差为 0.0028261 mm。 |
| FR-005、FR-006、FR-007、SC-004 | 切换、停止、过时、无解、取消和导出保护通过。选方案 7 的非零偏差样本应用，实际写入名义原长约 211.253 mm、X=−10 mm。重开后复算位移 8.4593149800412 mm，夹具力 0.039050322184141 N，与方案名义值之差均为 0。 |
| FR-008、SC-005 | 两端工程重开、安装与运动流程及资料同步通过。详见下方构建、试用及独立复算记录。 |

**适用边界**　单个夹点单轴和原长离散组合。限值约束静平衡。方案 7 从安装形状直接启动动力学时，已缩短的原长导致首帧反力 80.4297321 N，与静平衡后的值不同。原练习直接释放峰值为 0.07028408 N。此差异已独立登记在交叉复算说明，不能将静平衡通过理解为运动全程合格。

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
