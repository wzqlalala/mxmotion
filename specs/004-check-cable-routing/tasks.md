# 实施任务 · 布线反馈与全行程约束优化

[功能规格](spec.md) · [实施方案](plan.md)

## Phase 1 · 准备

- [x] T001 核对工作树、冻结原有改动范围，独立选择规格并对照旧界面和引擎。

## Phase 2 · 共同依赖

- [x] T002 建立 F 盘隔离构建和引擎、GUI 基线，检查主版 SDK 头文件来源。

## Phase 3 · US1 带载选择路径（P1）

- [x] T003 [US1] 引擎 src/tests/unit_tests/fea 验证 FR-001、FR-002、FR-003 平面、帧间、合力、临界与不同目标负例。
- [x] T004 [US1] 在 CableArchSearch.h、NativeCableArchStudy.h 接入 [临时数据](data-model.md) Study.forceLimitN、Study.part、Study.clearanceMm。逐方案按独立姿态判断。
- [x] T005 [US1] 在 MotionCableStudyPanel.h、MotionCableArchStudy.h 接入限制、失效和停止，TrialCableDynamics.h 验证 SC-001。

## Phase 4 · US2 查因与改线（P1）

- [x] T006 [US2] 在 NativeCableArchStudy.h、MotionCableArchStudy.h 按 FR-004 展示并导出 [临时数据](data-model.md) Witness.seconds、Witness.segment、Witness.triangle、Witness.point，核对原有列及失败路径。
- [x] T007 [US2] TrialCableDynamics.h 核对选中、禁用、应用、重开与复算，记录 SC-002。

## Phase 5 · US3 视口改线（P1）

- [x] T008 [US3] 在 CableRoute.h、NativeCableRoute.h、MotionCableRouting.h 按 FR-005 统一 [临时数据](data-model.md) Route.maximumLengthMm、余量和预算反馈。
- [x] T009 [US3] TrialCableRouting.h 复核 SC-003，测试预算、撤销、取消与应用。

## Phase 6 · 交付和回归

- [x] T010 同步 FR-006 双手册与功能表、PDF、练习、内外网交付并验证分发边界。
- [x] T011 复验 FR-001 至 FR-006，分开列出真实程序、独立数值证据及未验证项。

- [x] T012 [US1] FR-007 在 NativeCablePartSnapshot.h 和 MotionCableStudyPanel.h 匹配实例、筛选结果，TrialCableDynamics.h 独立核查 SC-004，检查目标失效与重开。
- [x] T013 FR-008 依据原始文献、既有源码和运行证据整理功能列表，按 SC-005 复核。

- [x] T014 FR-006 复核 docs/examples/json_templates/validate_motion_json.py 及模板包中的净距、弯曲单位和合法类型。验证两种校验环境与 32 项练习。

- [x] T015 FR-008、SC-005 复验旧有 MotionCableSectionPicker.h 及 TrialCableSection.h 的按钮、字体、单位与逐列内容，重跑排线包络生成、采样与导出。

## 依赖与顺序

T001 → T002 → T003、T004 → T005 → T006、T007。T008、T009 可独立验证，构建按仓库串行。所有场景汇合至 T010、T011。

## 验收证据

按需求记入 [验收记录](acceptance.md)。
