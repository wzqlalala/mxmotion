# 接入任务

[功能规格](spec.md) · [实施方案](plan.md) · [验收依据](acceptance.md)

## Phase 1 · 初始化

- [x] T001 检查当前工作树与子模块，初始化 `.specify/` 和 `.agents/skills/speckit-*/`（FR-001）。

## Phase 2 · 分支约束

- [x] T002 在 `.specify/memory/constitution.md` 核对分支路径、构建入口与验收约定（FR-001）。

## Phase 3 · US1 按变更范围选择流程

- [x] T003 [US1] 更新 `AGENTS.md` 和 `specs/README.md`，区分测量设置持久化与按钮错字两种情形（FR-002、FR-003）。
- [x] T004 [US1] 在 `.specify/templates/overrides/` 配置中文模板，用新功能试建验证技能、需求和证据字段（FR-002、FR-003）。

## Phase 4 · US2 独立续做与验收

- [x] T005 [US2] 核对 `.gitignore` 和 `.specify/.gitignore`，确保技能可共享、个人配置与功能选择被排除（FR-001、FR-004）。
- [x] T006 [US2] 按 `specs/001-adopt-spec-kit/quickstart.md` 验证缺失任务、恢复、重复操作和当前工作树路径（FR-004、FR-005）。

## Phase 5 · 复核

- [x] T007 复核现有模型示例和变更范围，在 `specs/001-adopt-spec-kit/acceptance.md` 逐项记录证据（FR-005）。

T001 和 T002 完成后，两组场景可以独立验证。T007 汇总两组结果。
