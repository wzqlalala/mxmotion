# 实施方案 · 专业线缆与线束

2026-12-22 · 主版 · [规格](spec.md) · [章程](../../.specify/memory/constitution.md)

## Summary

优先把已经可用的操作在两端按工作顺序展开到页签。共用工作台内的柔性线缆属性和回放检查，保留选择、提示与旧命令。线缆上记录分叉、导向和接触的物理定义，在全部柔性线缆装入同一系统后连接。每次接受一帧，随原生线缆保存实际受力与几何量，在现有结果曲线和文件中核对。真实发动机装配案例覆盖主线与多支线；独立接触工况验证有无接触的物理差异。

## Technical Context

- **当前工作树** lite-occ。工程命令在 GUI/src/Extensions/Motion/MotionExtensionPlugin.cpp。GUI/src/Extensions/Motion/UI 使用现有宿主控件，GUI/src/Extensions/Motion/Engine 管理输入、装配和输出。引擎在 E:/codex/UG/motionengine，沿用现有独立 F 盘构建及主版 SDK 镜像。源码写入不跨到工作树内的引擎子模块。
- **专项技能** spec-workflow 明确交互、兼容和误差条件。cae-ui-auto-design、mxsimmechanical-prototype-ui、cae-common-controls-standards 采用当前面板布局、鼠标选择与通用控件。cae-3d-rendering-standards 核对实际帧缓冲及线的相接位置。mbd-kinematics-and-modeling、mbd-flex-and-multiphysics 区分独立材料参考和约束关系。mbd-elements-and-industry 审查偏置力矩、功率和单位。mbd-contact-and-tribology 采用解析线段，区分穿透与阻尼渐入深度，检验运动反力。mbd-dae-solver-numerics、mbd-verification-and-benchmarking 要求切空间有限差分、动量、能量和减半步长。
- **数据与接口** 见[数据模型](data-model.md)与[契约](contracts/harness.md)。可选字段随原线序列化，不给旧工程注入新物理。位置单位 mm，时间 s，工作台力 N、力矩 N·mm。引擎采用一致的 mm、kg、s，力 mN。
- **验证方法** 见[复验步骤](quickstart.md)。数值工况与失效输入在[规格](spec.md)中设限。测试命令、截图、时程及证据留在 F:/MxMotion-Cable-1221。两端测试在隔离环境运行，通过实际 Qt 事件与视口读回，不干扰用户前台。

## Constitution Check

已确认编号和本地选择。独立引擎复用既有线缆构造、原生约束与载荷接口，不修改 System、通用积分器或公共对象二进制布局。两端分别构建、分别核对装载的程序。主版航空系统并行开发，避免写入其章节、功能、包及构建目录。文档从最新双手册源合并，仅部署本次验证内容，保留启动器、双份 Win7 UCRT、匹配的 VC、TBB 和图形路由。出包前后核对磁盘、文件版本及其他分线。客户界面、手册、图、练习和发布内容不含竞品与开发说明。

## Project Structure

- GUI/src/Extensions/Motion/MotionExtensionPlugin.cpp，GUI/src/Extensions/Motion/UI/MotionCableEditors.cpp 及线缆检查/布线组件。两端共享同样的属性行为和字段。
- GUI/src/Extensions/Motion/Engine/NativeMotionCables.cpp、NativeMotionDocument.cpp、NativeCableReferences.h 及线束适配器。按次装配，仅接受帧进入结果。
- 独立仓 src/motion/fea/CableHarnessLink.h、CablePairContact.h 和 src/tests/unit_tests/fea 及 docs/flexible。校验主版 SDK 对应头文件。
- 两端 docs/examples、操作与设计手册、各自试用测试与内外网交付。内部核对见 [公开依据](research.md)。

## Complexity Tracking

线间接触按低速离散段局部接触处理，不据此声称连续长线接触压强或高速撞击能力。先验证法向力和切线，摩擦需要另测光滑过渡、合力矩、功率和步长。导向夹约束材料点沿支承轴移动，不能当作线材穿过多单元孔眼。强耦合时拒绝相互矛盾的单线平衡与独立安装优化，防止遗漏相邻线传力。已完成架构复查。

## 追加装车验证

用户要求实际汽车发动机装车及线束振动。延续 US4，另设 US5。不改原练习及既有工程格式。分头核实可合法随试用包提供的汽车、发动机资产与振动方法，统一毫米和坐标系，制作独立装配，保存原始归属和修改说明。核查安装空间、支承、电气盒与端子的实际相对位置，给出整车和前舱视图。发动机作为受激刚体，车身作为参考。选用量纲明确的平滑振动激励，做稳态窗口、改参及减半步长对照。示例不推定车型匹配、碰撞性能、路谱及寿命。

用独立 motionengine/src/motion/fea/CableVibration.h 处理接受帧的中心线和方向响应，检查采样时间和窗口，分离重力产生的静态均值。指定频率以含常数项的谐波拟合得到，参考量和实际使用窗口随数据导出。界面沿用既有校核、字段选择和聚焦操作，不增加命名栏和独立弹窗。保留原版结果。补充双手册、模板和交付目录。在两端分别打开、求解、复算和导出，用独立脚本核对。FR-010、FR-011 对应 T015 至 T018 及 SC-007。

## 地面往复展开和循环校核

续接用户卫星地面展开试验场景。选用公开可用的卫星资料、尺寸及模型或依公开数据构造的分件装配，不含机构徽标和背书。竖轴过铰工装保留重力，地面规定收展对照。用真实输入和几何检查，标明线缆、限值、障碍、装夹和部署过程的示例性质。校核反力、弯曲和间隙，若仅检查了穿透则不声称存在碰撞反馈。
引擎 CableLine.h 和 CableOutput.h 在已有共旋梁采样中追加固定站位的带符号轴向应变与两向曲率，使用截面刚度和本地力矩，保留原始输出。CableCycleStudy.h 独立处理固定材料点的纵向应变、弹性正应力、转折点、雨流循环与可选应变幅寿命曲线，单独复核参考轴和符号。两端共用通道单位及结果页。曲线约定、未封闭试验段、适用范围、归档和失效均需实测。线弹性等效外缘不直接代表编织导体、绝缘层或焊点。未经标定不预测寿命。按现有扩展点处理，不修改通用求解器。

循环面板在 T020、T021 内支持给定材料位置与全线搜索。循环范围下限仅用于观察数值微振敏感性，禁止影响全谱损伤和极值排序。默认未提供标定。

## 追加收展接触与云图

现有接触曲线只在自由节点检查。实测卫星检查柱在 42 单元时出现全程无接触力而中段侵入的情况。保留原节点算法和两套无接触工况。附加接触工况按安装弦长离散，由双端位移与速度插值，从动采样点与三角表面判定，单位初始长度罚力经权重装配回双端与支承。总采样量设保护，复核节点之间、开启关闭、分段密度和步长。仅给有限采样的近似结果。增加绝对值云图，不以其替代材料点。

## 卫星干涉复核的逐帧净距（FR-017）

保留现有连续检查，独立引擎复用同一材料站位和局部三角形树，另算各个输出时刻的最小净距。帧间判定、收敛界限和逐帧数据分别控制工作量和完整性。检查界面把净距与阈值叠在同一曲线窗口，新增一项时程导出。对照原极值事件、独立矩形柱距离和两个宿主。公开依据见 [IPS Cable Simulation](https://flexstructures.com/products/ips-cable-simulation/)，仅将公开的碰撞检查和距离度量作为场景依据。
