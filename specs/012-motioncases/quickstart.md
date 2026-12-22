# Next算例复测

本端分支为 `next-occ-bgfx`。将本地算例库放在产品工作树旁边的 `motioncases` 目录，也可在下列命令中追加 `--root <算例库路径>`。本轮离线包的输入版本为 `ecf5179`。查询和提取使用 Python 3.10 及以上版本的标准库。

```powershell
python tools/motioncases.py check
python tools/motioncases.py evidence
python tools/motioncases.py list TR08
python tools/motioncases.py get TR08 --out "..\复测\Next间隙"
python tools/motioncases.py verify "..\复测\Next间隙"
python tools/motioncases.py stage --suite all --out "..\复测\Next兼容目录"
```

各次提取与运行均须使用新的输出目录。Next 的 TR08 取含装配索引与原型的工程包。 如需复查柔性体历史工况或整套练习，在 Windows 机器上指定可信任且授权有效的程序目录。

```powershell
python tools/motioncases.py run --suite flex --runtime dist --out "..\复测\Next刚柔"
python tools/motioncases.py run --runtime dist --out "..\复测\Next练习"
```

旧例使用 `stage --suite legacy`。历史示例入口按 `MX_LEGACY_EXAMPLES_ROOT` 和 `MX_CASES_STAGE` 顺序取数。综合练习由 `run` 将输入放回临时应用的相对位置，保留文件菜单、说明与工程标识。

综合练习应使用与本次验收记录一致的回归组件。默认程序目录并未被本次任务更新。软件回归在隔离桌面运行，不访问用户正在使用的窗口。详情和已知差异见 [验收记录](acceptance.md)。
