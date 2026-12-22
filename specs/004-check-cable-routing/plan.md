# 实施方案 · 布线反馈与全行程约束优化

2026-12-21 · [功能规格](spec.md) · [项目章程](../../.specify/memory/constitution.md)

## Summary

安装时让手动和自动路径遵守同一个长度上限。仿真后将夹具载荷和刚性零件表面净距纳入原路径及所有候选，分别输出判据和极值。保留其他邻线、弯曲和新增长度限制。采用既有工程试算和后台任务，不创建第二套求解器。

## Technical Context

- **当前工作树** lite-occ。沿用 Qt 与本工程已有线缆页签、优化侧栏、运动体和零件分级选择，独立构建到 F:/MxMotion-Cable-1221。
- **专项技能** spec-workflow 跟踪需求与任务。cae-ui-auto-design、mxsimmechanical-prototype-ui V1.3 和 cae-common-controls-standards 采用原 FoldSection、数值输入、已有下拉，核对窄侧栏和取消。cae-3d-rendering-standards 用现有视口和实际帧缓冲核查。mbd-kinematics-and-modeling 按 MBD-KIN-01 统一 mm、s、N，mbd-flex-and-multiphysics 保留 MBD-FLX-02 大变形梁。mbd-verification-and-benchmarking 依 MBD-VER-03/04/05 对解析量、实际模型、数值边界分别留证。
- **数据与接口** 仅传不可变网格、每个方案独立位姿、节点和已输出载荷。MotionEngine 在已有 CableArchSearch、CableMeshClearance、CableRoute 中判定，无新增力元、约束、接触切线、DLL 公共类或工程必填字段。内核独立仓开发，不编辑子模块。
- **验证方法** 引擎 CTest、解析平面/旋转/帧间/临界距离与两端三分力手算，安装长预算边界及不可行负例。发动机和安装板通过实际宿主入口跑完，截图和 CSV 在 F 盘。判据见 SC-001 至 SC-003。覆盖停止与重新编辑。

## Constitution Check

在各自项目固定本次目录，保留 001 选择与并行工作。发布沿用各自引擎、启动器及运行库，核查 Win7 SP1 x64、Win10、Win11 的分发前提和本机实际加载，区分静态与真机证据。同步双手册、功能清单、工程及内外网副本，发布包排除内部记录。

## Project Structure

- GUI/src/Extensions/Motion/Engine/NativeCableArchStudy.h 读取工况，关联结果，导出对比。NativeCableRoute.h 处理安装约束。独立引擎 src/motion/fea 为判据唯一维护源。
- GUI/src/Extensions/Motion/UI/MotionCableArchStudy.h、MotionCableStudyPanel.h、MotionCableRouting.h 负责控件和状态。
- GUI/src/Extensions/Motion/Advanced/TrialCableDynamics.h、TrialCableRouting.h 验证实际场景。docs/ 下操作、设计手册及发布副本同步。

## Complexity Tracking

初态装配和运动表面使用不同几何模型，估计值不能替代接触力。网格过大、数据未定或计算被停止时不推荐。遵循现有后处理的最短弧姿态插值及净距误差范围，保存触限点。设计后复核未改变工程格式，未扩大引擎公共 ABI。

## 复核补充 · 目标识别

初轮验收发现两套宿主分配的叶件编号不同。以几何交换表唯一 occurrence 映射显示名，保持运行时标识、真实网格和用户改名不变。复用 MotionCableStudyPanel 的运动体、零件下拉，大列表额外显示可清除的筛选字段。实机试验以唯一名称、刚体归属、端点与三角面位置对照，禁用按相同内部序号选件的回退。FR-008 只在研究目录与 F 盘提供，不发布竞品信息。

补充复核 FR-006。布线模板离线校验器与 JSON Schema 的现行非负长度约定保持一致。在启用和未启用 Schema 的环境运行有效、无效类型和负值试验，验证压缩包、源文件、32 项练习与交付一致。

补充复核 FR-008。复跑已有截面复用与运动包络，检查两端字段、旋转和导出。对于主版取用栏裁切，在原控件内按表单字体和按钮外框布局，不更改应用、保存或撤销语义。
