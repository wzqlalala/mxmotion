# 如何复验接入

在目标工作树根目录打开新的 PowerShell 7 会话，确保未设置其他项目的 `SPECIFY_INIT_DIR`。
以下命令在独立子进程中指定目标，不会改写本机选择。

```powershell
pwsh -NoProfile -Command {
    $env:SPECIFY_FEATURE_DIRECTORY = 'specs/001-adopt-spec-kit'
    $env:SPECIFY_FEATURE_NO_PERSIST = '1'
    ./.specify/scripts/powershell/check-prerequisites.ps1 -Json -PathsOnly
    ./.specify/scripts/powershell/check-prerequisites.ps1 -Json -RequireSpec -RequireTasks -IncludeTasks
    ./.specify/scripts/powershell/create-new-feature.ps1 -Json -DryRun -ShortName check-spec '检查新需求编号'
}
```

前两项应指向当前项目的 `001-adopt-spec-kit` 且列出 `tasks.md`（第二项）。
最后一项给出下一个可用编号，不创建目录。子进程退出后不会把示例目录传给下一项需求。

## 隔离复验

将 `.specify/` 和 `specs/` 复制到空临时目录，排除 `feature.json` 与本功能的 `tasks.md`。
在副本根目录显式选择本功能，运行上面的第二条检查，预期报缺少任务。
仅在副本补回 `tasks.md`，重跑应成功。重复执行 `setup-plan.ps1 -Json` 不应改变既有方案。

## 现有功能示例

在已安装 uv 且本地有 Python 解释器的环境中，从项目根目录运行下列命令，记录每个样本的错误和警告数。
它只检查输入模型，不能证明求解精度或界面正确。

```powershell
uv run --offline python -B docs/examples/json_templates/validate_motion_json.py --all-in-dir docs/examples/json_templates
```
