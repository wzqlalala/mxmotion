# 验收记录 · mxmotion-next

2026-12-21 · `next-occ-bgfx` · Specify CLI 1.5.1 · [规格](spec.md) · [复验步骤](quickstart.md)

## 核对结果

| 需求 | 结论 | 检查与实测 |
| --- | --- | --- |
| FR-001 | 通过 | `specify integration list` 显示 Codex 已安装且为默认集成。两份安装清单共 22 个文件逐一核对散列值，全部匹配。9 个项目技能入口均可被 Git 识别。 |
| FR-002 | 通过 | 从工作区和 [项目入口](../../AGENTS.md) 核对两种场景。测量设置保存重开先写规格，按钮错字直接修正并验证。本次接入已按流程建立 001 记录。 |
| FR-003 | 通过 | [技能选择表](../README.md) 把控件状态、三维拾取、单位、参考误差等要求对应到专项技能。在隔离副本试建 `002-measurement-settings`，规格、方案、任务分别解析到含旧工程、专项技能和验收证据的中文模板。 |
| FR-004 | 通过 | 移除本地选择的副本可显式续做 001。再次执行 `setup-plan.ps1`，方案散列值未变。副本选择 002 后，用环境变量临时检查 001，持久选择仍为 002。真实工作树仍指向自己的 001。 |
| FR-005 | 通过 | 隔离副本缺少 `tasks.md` 时，`check-prerequisites.ps1 -Json -RequireSpec -RequireTasks -IncludeTasks` 返回 1 并指出缺少任务。补回后返回 0 并列出该文件。[质量清单](checklists/requirements.md) 单独保存。 |

SC-001 至 SC-003 均通过。上表记录本工作树的验证结果。流程由项目指令和按需执行的脚本落实，未安装提交钩子。

## 已有模型校验示例

按 [现有功能示例](quickstart.md#现有功能示例) 运行项目校验器。`00_full_reference`、`01_rigid_mechanism`、
`02_contact_nonlinear_curves`、`03_rigid_flex_autoflex_mnf`、`04_mechatronics_hydraulics_pid`
五个输入均通过，各 0 错误、0 警告，退出码为 0。

本次未改应用源码、子模块或发布包，未运行 GUI、求解精度或安装包兼容性回归。
