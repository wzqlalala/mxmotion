# 实施任务 · 线缆原长、夹点位置和安装公差

[功能规格](spec.md) · [实施方案](plan.md)

## Phase 1 · 范围

- [x] T001 核对两树和子模块、公开对标、基准、006 计算边界及并行开发范围。

## Phase 2 · 共同依赖

- [x] T002 在 src/tests/unit_tests/fea/utest_FEA_CableLine.cpp 验证双固夹受力、偏差方向、重复零项、失败与取消。FR-002、FR-003、SC-001、SC-002。
- [x] T003 在 CableEquilibrium.h 支持装配后单个固定支承移动，保留自然形状并核对 SC-002。

## Phase 3 · US1 公差复核

- [x] T004 [US1] 在 CableFitStudy.h 实现全部样本、最坏工况和完整性。FR-002、FR-003、FR-004、SC-001、SC-003。
- [x] T005 [US1] 在 NativeMotionCables.cpp 与 NativeCableFitStudy.h 复用安装转换和原长，在 MotionCableFitStudy.h 接入输入。FR-001、FR-002、SC-001。

## Phase 4 · US2 设计优化

- [x] T006 [US2] 在独立引擎按目标、限制与并列规则择优，覆盖限值等号、无解和失败。FR-004、FR-005、SC-003。
- [x] T007 [US2] MotionCableRouting.h、MotionCableFitStudy.h 运行、停止、查看样本与实际外形，验证名义设计重开复算。FR-005、FR-006、SC-004。

## Phase 5 · US3 复核交付

- [x] T008 [US3] 在 NativeCableFitStudy.h 和界面接入 CSV、原子保存、失效管理。TrialCableRouting.h 复验 FR-006、FR-007、SC-003、SC-004。
- [x] T009 引擎回归和两个工作台 30 至 32 练习实测、核对截图和能否交互。FR-001 至 FR-008、SC-005。
- [x] T010 更新试用说明、双手册、功能对照、内外网包，核对分发一致性及兼容组件，按 FR-008、SC-005 收敛。

## 依赖与顺序

T001 → T002 → T003 → T004。T005、T006 共用 T004。T007 → T008 后复验 T009、T010。

## 验收证据

见 [验收记录](acceptance.md)。
