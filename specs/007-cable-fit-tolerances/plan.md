# 实施方案 · 线缆原长、夹点位置和安装公差

2026-12-22 · [功能规格](spec.md) · [项目章程](../../.specify/memory/constitution.md)

## Summary

沿用 004 的避让空间、006 共旋梁平衡和现有的实际装配数据转换。独立引擎负责样本生成、安装检查、夹具误差、平衡、受载检查、最坏指标和择优。工作台只提供不可变输入、现有工程定义转换、交互、视图和导出。所有设计均有明确标称值和样本列表。

## Technical Context

- **当前工作树** lite-occ。不切换分支，不触及内嵌子仓。主版同步引擎必要 SDK 头，Next 读取独立源码。F 盘构建、后台真实程序、留存结果。
- **建模与状态** mbd-kinematics-and-modeling、mbd-flex-and-multiphysics。名义设计可改变参考预成形与方向，安装偏差只在定义完成后平移已绑定独立支承。全局方向明示，夹点不可重复。沿用工程分段原长，未匹配的支承不可隐式替换。
- **数值** mbd-dae-solver-numerics、mbd-verification-and-benchmarking。复用 006 约束残差、力平衡和限步牛顿法。未增加力元、约束类型或切线。与双固夹轴向应变公式对照，方向和支承反力独立核验。线长与位移 mm，力 N。
- **交互** cae-ui-auto-design、cae-common-controls-standards、mxsimmechanical-prototype-ui、cae-3d-rendering-standards。沿用路径优化页、通用数值和下拉框、拾取与实际截面网格。仅显示相关参数。不可用态说明原因，逐个样本可选，表格汇总不冒充某一帧实际值。
- **数据与接口** [临时状态](data-model.md)、[搜索及导出契约](contracts/fit.md)。不扩展工程格式，显式原长与原有完整路径是唯一可写对象。
- **复验** [验证步骤](quickstart.md) 和 [调研与基准](research.md)。数字以同一工程、相同单位、同一几何实例计算，载荷与位移复核至 10⁻⁵ N 与 10⁻⁵ mm。

## Constitution Check

已读本树规范、章程、默认功能和既有规格。分别选择 007，保留 001 默认与并行开发。引擎独立求解并全量基础回归。试用包保留现有双运行库、启动器及 Win7 SP1 x64、Win10、Win11 所需组件。双手册、表格、练习和内外网资料随功能同步，内部对标材料隔离。复核无新增公共类布局变更，无求解器冻结文件改动。

## Project Structure

- 独立引擎 src/motion/fea/CableEquilibrium.h 和 CableFitStudy.h，测试 src/tests/unit_tests/fea/utest_FEA_CableLine.cpp。
- GUI/src/Extensions/Motion/Engine/NativeMotionCables.cpp、NativeCableFitStudy.h，GUI/src/Extensions/Motion/UI/MotionCableRouting.h、MotionCableFitStudy.h、MotionCableWeightPreview.h 和 GUI/src/Extensions/Motion/Advanced/TrialCableRouting.h。
- docs/examples/measurement/free-lead.motion.json、练习目录和两本手册。验收写入 acceptance.md。

## Complexity Tracking

两调整量与两公差同时启用共 225 个静平衡。单任务串行，限定样本，报告进度，停止检查细化至迭代。界面仅绘选中样本。对无解、未通过和不收敛分别处理，原试用功能独立复测。并行航空开发期间主版以既有 Mates2 交付源加线缆变更独立复建，另外验证当前工作树。
