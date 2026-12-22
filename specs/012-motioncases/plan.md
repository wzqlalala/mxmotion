# 实施方案 · Next 算例库与回归入口

2026-12-22 · [功能规格](spec.md) · [项目章程](../../.specify/memory/constitution.md)

## Summary

独立本地库集中维护原始输入、基准及索引。按端侧清单重建运行时目录，兼容旧入口。原始目录保留至复核完成，禁止删除原始资料。

## Technical Context

- **当前工作树** next-occ-bgfx。复用现有试用练习、模板、航空和历史示例的导入、求解与回归入口。
- **专项技能** spec-workflow 管理可追溯记录。mbd-verification-and-benchmarking 要求分层记载输入、端侧运行、对照与异常。此次验证文件可移植性及复现能力，不改变数值方法及基准。
- **验证方法** 独立克隆、摘要及引用核对、空选择和篡改负控、后台复算，检查原始报告、帧数和既有物理判据。用独立目录检查输出边界。

## Constitution Check

本分支独立建立规格，不改其他任务选择，不切换分支。开发与回归工具单独说明，未修改建模或用户交互，不替换安装及产品手册。算例库仅本地提交，两端代码保留正常审核流程。

## Project Structure

独立 motioncases 中的分类目录、catalog、suites 与 tools/cases.py。产品侧 tools/ 接入复测，按需修改原有测试入口。参见 [调研记录](research.md)、[数据关系](data-model.md)、[接口](contracts/cases.md)、[复验](quickstart.md)。

## Complexity Tracking

利用版本和路径映射分开同名工况，保持原有 STEP 相对关系。已知风险包括旧入口缺件、内嵌装配、模板占位和多端显示差异。单列缺件与限制，保留历史基准并从新副本核对。
