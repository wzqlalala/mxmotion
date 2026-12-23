# 实施方案 · 刚柔和柔柔接触

2026-12-22 · [功能规格](spec.md) · [项目章程](../../.specify/memory/constitution.md)

## Summary

接触力沿用两侧运动体、原有参数和启用状态。两侧都按本次求解实际表示确定。柔性一侧用外表面与平动振型，刚体一侧用三角表面。碰撞位置、速度、本构、虚功映射、切线和物理诊断统一归独立引擎。工作台只做几何和参数适配、表面校验、装配、曲线与归档。共享零件不共享接触对结果。线缆对变形面使用同一求解状态和作用反作用约定。

## Technical Context

- 工作树 lite-occ，扩展 GUI/src/Extensions/Motion 与 GUI/src/Extensions/Motion/UI，引擎为独立 motionengine/feat/contact-flexible-surfaces，基于 dev。两端分开构建于 F:/MxMotion-FlexContact-1222/classic，引擎同级 engine。主版沿用匹配的宿主运行库与同步源码头，Next 对应独立源码。禁止改子模块或混装运行库。
- spec-workflow 记录输入和验收。mbd-contact-and-tribology 核对单边力、接缝、摩擦功。mbd-flex-and-multiphysics 核对运动参考与模态虚功。mbd-dae-solver-numerics 和 mbd-verification-and-benchmarking 要求解析切线与流形差分、步长、能量、冲量和同网格独立对照，具体误差见 SC-002 至 SC-006。
- cae-ui-auto-design、cae-common-controls-standards、mxsimmechanical-prototype-ui 复核沿用接触面板、通用选择、组合框、单位、提示及滚动。cae-3d-rendering-standards 复核选中、取消、三维对象与回放、不同缩放，使用实际窗口抓取与帧缓冲。保留树上改名。
- [调研记录](research.md)、[数据定义](data-model.md)、[装配与结果契约](contracts/contact.md) 和 [复验方法](quickstart.md) 共同约束实现。接触 ID 固定，启用配置变化后重新构建，无旧载荷复用。刚体专用力律只用于刚体对。不能构造的表面直接报告对象和原因。

## Constitution Check

规格目录独立选择。保留现有迁移工作、未跟踪工程与本机选择。引擎内不改冻结的系统与解析器文件，不改公共类布局、虚表与通用求解器。独立新增受力元件采用扩展构建和通道注册。无需拓扑切换或文本语句。普通接触与线缆由相同表面提供数据。开发和交付分别核对主版清单、双端双手册、练习、内外目录和压缩包。验证启动器、运行库、两套 41 件 UCRT、图形路由及线程兼容文件，区分 Win7 SP1 x64、Win10 和 Win11 的静态检查与真机证据。完成设计后复核无章程例外。

## Project Structure

- ../motionengine/src/motion/physics/*Contact*、modal/ModalAssembly.h 及 src/tests/unit_tests/physics/。仅补充必要的非虚访问方法。按需同步 SDK。
- GUI/src/Extensions/Motion/Engine/BaseMotionPrepare.cpp、GUI/src/Extensions/Motion/Engine/NativeMotion{Document,Solver,Flex,Cables}.*、GUI/src/Extensions/Motion/UI/。复用原模型及结果链。
- docs/MxSim_Motion_操作手册.md、docs/MxSim_Motion_设计手册.md、主版 docs/MxSim_Motion_功能列表.md 和同名 xlsx、docs/examples/measurement/。复验记录见 acceptance.md。

## Complexity Tracking

闭合表面的离散点面方法存在棱边漏检和步间穿越风险。不能推断连续碰撞、壳厚、塑性或任意高频冲击。保留模态数、采样密度和步长三项独立核查。多接口静态形函数、重复约束和辅助节点需单独验证。若有效自由度与当前映射不一致，在求解前拒绝。大规模求解关注搜索代价和切线稀疏性。

## 交付复核

开发构建路径与隔离发布路径分开。最终验收使用主版 classic-release、Next next 和独立 engine 目录。主版另用 classic-livecheck 检查并行开发的快照。核对程序见 [verify_exports.py](verify_exports.py)，实测误差、试用目录、文件指纹和操作系统限制见 [验收记录](acceptance.md)。主版回归入口补链航空数据和接触扩展对象，并加入中止后有效帧检查。两端用相同中止条件和完整时间窗核对。未修改求解容差或材料以通过回归。
