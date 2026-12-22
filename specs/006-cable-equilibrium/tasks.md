# 实施任务 · 交互布线的自重平衡

[功能规格](spec.md) · [实施方案](plan.md)

## Phase 1 · 范围

- [x] T001 核查两端及引擎状态、装配和工程重力数据、004 的边界，独立建立 006、冻结契约与验收基准。

## Phase 2 · 通用依赖

- [x] T002 在 src/tests/unit_tests/fea/utest_FEA_CableLine.cpp 先建基准和失败测试，覆盖 FR-001、FR-002、FR-006，SC-001。
- [x] T003 在 src/motion/fea/CableEquilibrium.h 实现共旋梁隔离静力、残差和诊断，复核 SC-001，拒绝超出边界的支承和单元。

## Phase 3 · US1 受载形状

- [x] T004 [US1] NativeMotionCables.cpp、.h 复用截面和长度及夹具转换，接入工程与标准重力。验证 FR-001、FR-002。
- [x] T005 [US1] MotionCableRouting.h、视口服务和两端显示接入快照、交互刷新与真实受载形状。验证 FR-003、SC-002。

## Phase 4 · US2 检查与导出

- [x] T006 [US2] CableRoute.h、布线适配与控制面板复核承载后的净距、弯曲和自交。用解析位置障碍测 FR-004、SC-003。
- [x] T007 [US2] 复用试算与节点快照，实现原子导出。TrialCableRouting.h、独立复核覆盖 FR-005、SC-004。

## Phase 5 · US3 安全退出

- [x] T008 [US3] 试算失效、撤回、取消、切换和工程不变，错误输入禁止旧结果。TrialCableRouting.h 验证 FR-003、FR-006。

## Phase 6 · 回归与交付

- [x] T009 引擎和真实双端构建回归，核对截面、受载渲染帧、控件及三维交互。覆盖 SC-001 至 SC-004。
- [x] T010 同步手册、表格、示例、内外网与解包复验，记录限制。复核 FR-007、SC-005。

- [x] T011 [US1] FR-003、SC-002 在 MotionCableWeightPreview.h 与 MotionCableRouting.h 按住拖动期间刷新最新结果，检验过期失效、导出按钮可见且可点击、释放后写入。依赖 T003、T004。
- [x] T012 [US2] FR-004、FR-007、SC-003 在 docs/examples/measurement 增加单端引线受载试验，复用已有安装板几何，核验自由端挠度和支承载荷。依赖 T006，随 T010 分发。

## 依赖与顺序

T001 → T002 → T003 → T004。T005 依赖 T004，T006 与 T007 复用 T003 和 T004 的结果。T008 复验所有分支，T009、T010 合并至交付。

## 验收证据

逐项记录在 [验收记录](acceptance.md)。
