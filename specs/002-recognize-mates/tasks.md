# 实施任务 · 从几何识别装配配合

[功能规格](spec.md) · [实施方案](plan.md)

## Phase 1 · 准备

- [x] T001 核对工作树和子模块，独立链接 MxGeoKernel.lib，读取两份 STEP 建立纯几何基线。

## Phase 2 · 共同依赖

- [x] T002 在 src/GeoKernel/TrialMateFeatures.h 接入 OCC 曲面匹配，在 tests/MeasurementSmokeRunner.cpp 加入隔离回归。

## Phase 3 · US1 导入和识别（P1）

- [x] T003 [US1] 在 tests/ 独立测量 STEP 树、位姿、候选、取消与面预览，覆盖 FR-001、FR-002。
- [x] T004 [US1] 在 src/GeometryWorkbench/MxGeometryWorkbench.cpp 和 MxMateRecognition.h 实现入口、扫描、表格与临时视口高亮。

- [x] T009 [US1] 补充验证 MxAssemblyDocument.cpp 的可读占位名、MxMainWindow.cpp 的纯 STEP 导入、子装配/类型/间距筛选。

## Phase 4 · US2 确认与编辑（P1）

- [x] T005 [US2] 在 MxMateRecognition.h 实现 FR-003，固定件参考、重复和闭环检查，求解失败整体恢复。
- [x] T006 [US2] 在 tests/ 检查 SC-003 正常提交、撤销重做、编辑、重开、错误及无候选行为。

## Phase 5 · 交付和回归

- [x] T007 在 docs/ 更新双手册、功能清单及隔离交付副本，核对不含用户文件。
- [x] T008 回归原有装配与新入口，记录 SC-001 至 SC-004 的结果和限制。

## 依赖与顺序

T001 → T002 → T003、T004 → T005、T006 → T007、T008。独立构建目录，不改另一工作树与子模块。按补充要求核对既有版本后更新本机发布，保留原版本压缩包。

## 验收证据

详见 [验收记录](acceptance.md)。
