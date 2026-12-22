# 实施任务 · 主版功能清单与需求登记

[功能规格](spec.md) · [实施方案](plan.md)

## Phase 1 · 准备

- [x] T001 核对 lite-occ、已有约定及 docs/MxSim_Motion_功能列表.md 与同名 Excel 基线，保留隔离副本。

## Phase 2 · 共同依赖

- [x] T002 在 data-model.md 记录状态、字段、方向和身份规则，核查 checklists/requirements.md。

## Phase 3 · US1 查找未规划需求（P1）

- [x] T003 [US1] 在 docs/MxSim_Motion_功能列表.md 保留原条目并按入口区分状态，逐项列出候选的来源与验收要点，撤下算例索引（FR-001、005）。
- [x] T004 [US1] 由 tools/check_motion_features.py 校验现有手册及入口，比较新旧编码集合及统计（SC-001）。

## Phase 4 · US2 增改功能（P1）

- [x] T005 [US2] 修改 tools/build_motion_features.mjs，在两张工作表实现录入、选择、筛选、计数和摘要（FR-002、005）。
- [x] T006 [US2] 在 tools/check_motion_features.py、tools/同步功能列表.cmd 实现双向更新、空行及编码分配（FR-003）。
- [x] T007 [US2] 按 quickstart.md 在隔离副本内新增两项、调整行序、改名和状态，重开后复验，检查渲染及公式（SC-002）。

## Phase 5 · US3 保护修改（P1）

- [x] T008 [US3] 在 tools/check_motion_features.py 校验身份、冲突、旧版、保存前变更及替换失败（FR-004）。
- [x] T009 [US3] 按 quickstart.md 验证不覆盖、升级、错误定位与重复同步（SC-003）。

## Phase 6 · 交付和回归

- [x] T010 更新 AGENTS.md，核对 docs/MxSim_Motion_功能列表.xlsx，在无算例副本复验并确认无产品改动（FR-005、SC-004）。
- [x] T011 运行主版核对，按 FR-001 至 FR-005 复查判据，记录 acceptance.md。

## 依赖与顺序

T001、T002 先行。T003 与 T005 可分别设计，T004、T006、T008 共享脚本依次处理。T007、T009 依赖写入保护，分开使用隔离副本。最后执行 T010 与 T011。

## 验收证据

见 [实测记录](acceptance.md)。
