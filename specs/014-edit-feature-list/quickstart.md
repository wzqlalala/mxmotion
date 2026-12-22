# 维护与复核

1. 在仓库根目录运行 `uv run tools/check_motion_features.py --check` 检查两份清单。生成时需要 Node.js 和已有的 @oai/artifact-tool。
2. 打开 docs/MxSim_Motion_功能列表.xlsx，筛选「未规划」，查看来源、边界、验收要点。直接改行，或在功能明细首个空行从 B 列开始填写。新增时 A 列留空。保存并关闭 Excel，双击 tools/同步功能列表.cmd，或执行 `uv run tools/check_motion_features.py --sync`。
3. 重新打开。新增项已分配编码，原项保留编码，总览随状态变化。单独修改 Markdown 后使用相同同步命令。再次核对不应多出条目。
4. 仅在隔离副本中测试两侧同时修改、删行、重复编码、非法状态、错误引用与缺项。确认脚本拒绝覆盖，两个文件均能按原内容重新打开。测试目录无需配套算例。
