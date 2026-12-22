# 实施方案 · 接入 Spec Kit

2026-12-21 · mxmotion-next · [功能规格](spec.md) · [项目章程](../../.specify/memory/constitution.md)

## Summary

从当前工作树的 `AGENTS.md` 进入规格流程。保留 Spec Kit 自带脚本和技能，在项目覆盖目录维护中文模板。
首次接入用本需求实测从规格到验收的全过程，另以现有运动模型校验说明如何记录证据。

## Technical Context

使用本机 Specify CLI 1.5.1、Codex Skills、PowerShell 7。对应模块化工作台分支 `next-occ-bgfx`。
[技术依据](research.md) 列出选择理由。[状态说明](data-model.md) 区分共享文档和本地选择。
没有新增应用接口、数据库或运行时依赖。

## Constitution Check

- I、II · 使用 `spec-workflow` 进行分级，项目自带 `speckit-*` 执行具体步骤。专项技能按问题选择。
- III · 每个工作树单独初始化。仅让 Spec Kit 的技能入口参与版本管理。保留现有修改与子模块状态。
- IV、V · 依据 [复验步骤](quickstart.md) 检查路径、模板、缺失任务及现有模型样本。只改内部工具和文档，不重打包。

## Project Structure

| 路径 | 职责 |
| --- | --- |
| `AGENTS.md`、`specs/README.md` | 分级规则、技能选择与日常入口 |
| `.agents/skills/speckit-*/SKILL.md` | 项目级技能说明 |
| `.specify/memory/constitution.md` | 工作树规则与实际验收入口 |
| `.specify/templates/overrides/` | 中文规格、方案和任务模板 |
| `specs/001-adopt-spec-kit/` | 本次需求、任务及验收结果 |

## Complexity Tracking

复用官方检查脚本。无需自建任务引擎或 Git 钩子。
