# 实施任务 · 线缆安装公差包络

[功能规格](spec.md) · [实施方案](plan.md)

## Phase 1 · 准备

- [x] T001 比对两树、引擎、现有 007 样本与时间包络，明确 IPS 公开说明和实际可比边界。确认 32 练习和包内回归基线。

## Phase 2 · 共同依赖

- [x] T002 在 src/tests/unit_tests/fea/utest_FEA_CableLine.cpp 建立圆头体、加密、重复、分离、相交、坐标、索引闭合、停止与无效输入的数值基准。FR-002、FR-003、SC-001、SC-002。
- [x] T003 在 src/motion/fea/CableToleranceEnvelope.h 生成独立空间网格和同基准的标称、总占用体积，约束运行资源，无效结果不返回旧网格。主版同步 SDK。FR-002、FR-003、FR-004、SC-001。

## Phase 3 · US1 单个设计的空间（P1）

- [x] T004 [US1] 在 NativeCableFitStudy.h、NativeCableFitEnvelope.h 和 NativeMotionCables.cpp 构建单个设计快照，验证受载节点、截面和样本完整性。FR-002、FR-003、SC-001。
- [x] T005 [US1] 在 MotionCableFitStudy.h、MotionCableRouting.h、MotionCableRouteDrag.h 及本树三维路径接入包络、体积对照、停止、切换与失效。FR-001、FR-003、FR-004、SC-003。
- [x] T006 [US1] 在 TrialCableRouting.h 及练习 32 验证超限、设计切换、停止、窄窗口、缩放与装配位置。FR-001、FR-002、FR-004、SC-003。

## Phase 4 · US2 交接复核（P1）

- [x] T007 [US2] 在 NativeCableFitEnvelope.h 与 MotionCableFitStudy.h 原子导出 STL 和 CSV，复验旧对比表，失效或失败保护。FR-005、SC-002。
- [x] T008 [US2] 在研究目录独立回读两端导出，检查方向、闭合、体积、样本位置、偏差及实际截面。FR-002、FR-003、FR-005、SC-002、SC-003。

## Phase 5 · US3 保持试算独立（P2）

- [x] T009 [US3] 复验所选设计应用、取消、失效与工程重开，重跑练习 24、30、31、32 及两端实际程序，核对未改原有运动包络。FR-006、SC-004。

## Phase 6 · 交付和回归

- [x] T010 双端手册、清单、内外包与兼容检查，解压复验，按编号记录证据和支持边界。FR-007、SC-004。

- [x] T011 在 CableToleranceEnvelope.h 与测试中复核仅变化偏差时相同标称形状的体积相对差 ≤ 10⁻⁹，节点表明确截面半径字段，跨表复核弯曲和截面单位。FR-003、FR-005、SC-002。

- [x] T012 收敛复核。MotionCableRouting.h 在查看安装结果时收起仅输入使用的条件，修改条件后恢复。Next 在 MxMotionPlotDockWidget.cpp 检查通道框、叠加、响应类型、导出和统计区不重叠。以 1366×768 及 125% 缩放在 TrialCableRouting.h 复核。FR-001、SC-003。

## 依赖与顺序

先 T001 至 T003，后 T004 和 T005。T006 和 T007 共享结果回调与面板，串行维护后执行 T008。T009 与 T010 在构建和异常验证后收敛。禁止覆盖并行开发的手册章节和运行包。

## 验收证据

按 [复核步骤](quickstart.md) 记录独立引擎、每一树真实程序、文件回读和发布核验。

各项结论见 [验收记录](acceptance.md)。
