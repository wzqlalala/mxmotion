# 实施方案 · 主版功能清单与需求登记

日期 2026-12-22 · lite-occ · [功能规格](spec.md)

## Summary

保留原来 22 个模块与编码，区分可用程度和需求进度。支持在 Excel 明细中增改、重新汇总，保存后安全同步到 Markdown。移除索引与算例目录依赖。预先检查数据，验证生成文件后再替换。

## Technical Context

沿用 Python 3.10 以上标准库做读取、比对与命令检查，Node.js 和现有电子表格生成器导出两页无宏工作簿。只读检查不需要 Excel 或 Node。以电子表格技能的公式回读、单元格检查与分表渲染验收。使用隔离副本测试，不操作工作台或运行算例。

## Constitution Check

按项目章程 I 至 V 依次完成规格、技能选择、隔离、验证与边界检查。操作仅限主版内部文档、校验工具和本规格。无新增产品命令、对外接口、工程格式或求解行为，两本手册和发布包不变。协作约定中调整清单维护要求。设计复核未发现章程例外。

## Project Structure

- 清单及字段见 [核对结论](research.md) 与 [数据定义](data-model.md)。保留 docs/MxSim_Motion_功能列表.md 和同名工作簿，修改 tools/check_motion_features.py、tools/build_motion_features.mjs。提供本地同步入口，更新 AGENTS.md 对应条款。
- 按 [验证指南](quickstart.md) 及 tasks.md 核对需求，记录验收结果。仅内部维护，未增加外部服务。

## Complexity Tracking

沿用原来两个工具和格式。工作簿包含上次同步的摘要，避免依赖另一份数据库。可重复测试增改、重排和异常分支。
