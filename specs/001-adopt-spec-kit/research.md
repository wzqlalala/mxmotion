# 接入依据

- `specify init --help` 与本机试装表明，1.5.1 可直接安装 Codex 技能和 PowerShell 脚本。使用项目级安装，其他项目的命令和个人配置保持原状。
- `common.ps1` 优先解析 `SPECIFY_FEATURE_DIRECTORY`，其次使用本地 `feature.json`。两条线共享 Git 历史，但各有项目根，故使用相对路径并在操作前核对绝对路径。
- 原仓库忽略整个 `.agents/`。只开放 Spec Kit 技能入口，已有本地兼容性技能继续忽略。
- `Resolve-TemplateContent` 优先读取 `.specify/templates/overrides/`。使用该目录可保留官方模板及其校验值。
