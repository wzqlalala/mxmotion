# 安装公差包络验收记录

2026-12-22 · 主版 · lite-occ · Cable1

[规格](spec.md)　[计划](plan.md)　[实施任务](tasks.md)　[复核步骤](quickstart.md)　[公开依据](research.md)

## 需求与实测证据

| 要求 | 实测 |
| --- | --- |
| FR-002、FR-003、SC-001 | EnvelopeCapsuleMeshAndRefinement、EnvelopeUnionAndSeparateConfigurations、EnvelopeRefusesPartialOrOversizeGeometry 通过。长 40 mm、半径 2 mm 直线圆头体解析 536.16514621 mm³。网格 0.4、0.2、0.125 mm 分别误差 1.7802%、0.4348%、0.1681%。0.1 mm 触发面数保护。检查重复、分离、相交、任意朝向、平移、固定格点及无效输入。 |
| FR-002、FR-003、FR-005、SC-002 | 从两端 6 个二进制 STL 回读三角面、朝向、退化、边和有符号体积。推荐方案 160908 面和 241362 条共享边，每边恰有两个反向使用者。STL 体积与原表相对差约 7.4 × 10⁻⁹，最大相对差 1.2 × 10⁻⁸。每网格 4095 处斜射线抽检，受载节点与原表对照，圆截面半径字段为 section_radius_mm。 |
| FR-001、FR-004、FR-005、SC-003 | 方案 1 同一名义形状在无偏差与 9 个偏差样本下均为 2755.6530817 mm³。超限仍显示完整并集 2881.0970717 mm³。方案 2 从 2730.0841739 增至 2854.0124866 mm³。方案 7 为 2853.7214742 mm³。双端对齐到上述精度。单独测试切换、停止、失效、返回样本、导出、恢复和修改条件。 |
| FR-001、FR-004、SC-003 | 查看结果时收起输入，修改时恢复。常规、窄窗和 125% 缩放下修改、导出、应用及取消均可点。Next 曲线工具区在 1393 宽度显示单行，在 839 和 702 时自动分为两行，未遮挡读数。三维截图见练习 32 的 04 至 06。 |
| FR-006、FR-007、SC-004 | 练习 24 运动包络、30 拖动、31 全程、32 应用与重开回归通过。原运动包络仍可输出和加入装配。工程不记录临时网格，切换展示不改推荐，原方案对比和节点输出保留。 |

**适用边界**　每个名义设计的 1、3 或 9 组已解静态样本。保留不合格但已解出的样本。按半径和线段估算空间并集，排线按外接圆。离散网格、截面简化和偏差采样各有误差。文件回读误差不能当作真实几何误差，空间并集不提供连续公差认证。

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
