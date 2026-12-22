# 主版算例复测

本端分支为 `lite-occ`。将本地算例库放在产品工作树旁边的 `motioncases` 目录，也可在下列命令中追加 `--root <算例库路径>`。本轮离线包的输入版本为 `ecf5179`。查询和提取使用 Python 3.10 及以上版本的标准库。

```powershell
python tools/motioncases.py check
python tools/motioncases.py evidence
python tools/motioncases.py list TR08
python tools/motioncases.py get TR08 --out "..\复测\主版间隙"
python tools/motioncases.py verify "..\复测\主版间隙"
python tools/motioncases.py stage --suite all --out "..\复测\主版兼容目录"
```

各次提取与运行均须使用新的输出目录。主版 TR08 取 JSON 和 STEP。 如需复查柔性体历史工况或整套练习，在 Windows 机器上指定可信任且授权有效的程序目录。

```powershell
python tools/motioncases.py run --suite flex --runtime dist --out "..\复测\主版刚柔"
python tools/motioncases.py run --runtime dist --out "..\复测\主版练习"
python tools/motioncases.py run --ids 10 18 --panels --runtime dist --out "..\复测\主版柔性体面板"
```

如需旧例目录，另行执行 `stage --suite legacy`。将 `MX_CASES_STAGE` 指向该目录再执行 `python tools/trial_engine_checks/legacy.py --list`。完整 QA 和车辆绳轮专项需指向 `all` 的提取目录。

综合练习应使用与本次验收记录一致的回归组件。默认程序目录并未被本次任务更新。软件回归在隔离桌面运行，不访问用户正在使用的窗口。详情和已知差异见 [验收记录](acceptance.md)。
