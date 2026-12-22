# MxMotion 规格驱动开发

在 `mxmotion/` 根目录工作。先读 [协作约定](../AGENTS.md) 和 [项目章程](../.specify/memory/constitution.md)。
可以直接用中文描述需求。由助手选步骤、写文档并验证，无需用户逐一运行命令。

## 什么时候建规格

- 新增功能，或改变状态流转、模块协作、保存与重开行为、接口契约时，先查 `specs/` 下是否已有同一需求。
- 只修正按钮错字、间距、配色或范围明确且不影响契约的问题，直接修改并做针对性验证。只答疑、调研时不建目录。
- 例如“测量设置随工程保存，重开后恢复”涉及界面和持久化。规格要写明新工程默认值、旧工程缺字段、保存重开及非法值处理。方案应核查 `GUI/src/Extensions/Motion/UI/` 与 `GUI/src/Extensions/Motion/Data/`，用实际工程验证重开结果。

## 一项功能怎么做

1. **确认目标。** 查分支和本地改动，对照当前需求、`specs/`、`.specify/feature.json` 及环境变量。新需求用 `$speckit-specify` 创建目录，续做时只补缺失阶段，避免覆盖已有内容。
2. **写规格。** 在 `spec.md` 中按场景描述交互、异常、兼容边界和可测判据，给需求编号。仅对影响范围或验收的歧义用 `$speckit-clarify`。需求质量检查放在 `checklists/`。
3. **定方案。** `$speckit-plan` 写 `plan.md`，核对本分支的实现位置、数据变化、专项技能及验证方法。高影响变更按需用 `$speckit-checklist` 检查遗漏。用户仅要求方案时在此停下。
4. **拆任务。** `$speckit-tasks` 写 `tasks.md`，标出依赖、涉及的文件、需求编号和验证任务。跨模块或高风险变更实施前用 `$speckit-analyze` 核对三份文档。
5. **实施和复核。** `$speckit-implement` 按任务执行，实测后勾选。需求改变先修订规格。按需求记录命令、数据、结果、证据与限制，再用 `$speckit-converge` 找出未完成项，补做并复验。简单功能可以在任务表里记录证据，复杂功能单列 `acceptance.md`。

## 技能选择表

`spec-workflow` 负责组织流程。只读取与本次问题相关且可用的技能，采用的判据应落到任务或验收中。

| 变更内容 | 可选技能 | 在规格或方案中落实 |
| --- | --- | --- |
| 工作台布局、面板和控件 | `cae-ui-auto-design`、`cae-common-controls-standards` | 选择、切换、取消、错误提示与界面截图 |
| 三维交互、拾取和显示 | `cae-3d-rendering-standards` | 视角、遮挡、拾取一致性及实际渲染图 |
| 建模、运动副和力元 | `mbd-kinematics-and-modeling`、`mbd-elements-and-industry` | 坐标系、单位、约束方向及边界工况 |
| 接触、刚柔或多物理场 | `mbd-contact-and-tribology`、`mbd-flex-and-multiphysics` | 接触状态、耦合量、输入异常和参考算例 |
| 求解及结果可信度 | `mbd-dae-solver-numerics`、`mbd-verification-and-benchmarking` | 参考值、误差阈值、收敛与失败判定 |

跨领域且不清楚适用规范时，可先查 `cae-standards-advisor`。本机缺少专项技能时，使用项目内现有约定、算例和可复现测试，记录未核实的边界。
项目命令如未出现在技能列表，读取 [项目技能目录](../.agents/skills/) 下对应的 `SKILL.md`。章程修订才使用 `$speckit-constitution`。

## 续做与隔离

`.specify/feature.json` 仅是本机选择。新签出、并行工作或选择过期时，先在独立 PowerShell 会话中显式指定当前功能。
以下用 [001 接入记录](001-adopt-spec-kit/spec.md) 演示，续做其他功能时替换路径。

```powershell
pwsh -NoProfile -Command {
    $env:SPECIFY_FEATURE_DIRECTORY = 'specs/001-adopt-spec-kit'
    $env:SPECIFY_FEATURE_NO_PERSIST = '1'
    ./.specify/scripts/powershell/check-prerequisites.ps1 -PathsOnly -Json
    ./.specify/scripts/powershell/check-prerequisites.ps1 -RequireSpec -RequireTasks -IncludeTasks -Json
}
```

先确认 `REPO_ROOT` 和 `FEATURE_DIR` 指向本工作树内的目标，再执行写操作。
第二条仅检查实施所需文件，不能替代内容评审与产品测试。示例中的临时选择随子进程退出自动失效。
新建需求前，确认当前会话没有遗留的 `SPECIFY_FEATURE_DIRECTORY`、`SPECIFY_INIT_DIR` 或 `SPECIFY_FEATURE` 指向旧需求。
并行会话各自显式指定功能目录，不要通过改 Git 分支选择规格。

[复验步骤](001-adopt-spec-kit/quickstart.md) · [实际验收](001-adopt-spec-kit/acceptance.md) · [项目中文模板](../.specify/templates/overrides/)
