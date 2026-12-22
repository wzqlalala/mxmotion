# 实施方案 · 航空专用试验

2026-12-21 · [功能规格](spec.md) · [项目章程](../../.specify/memory/constitution.md)

## Summary

在独立求解器仓库从 dev 建立单独工作树。新增可独立配置、单测且无 Qt 依赖的 MotionEngine_aircraft 静态库。应用与求解器复用同一源码目标。整库构建通过自注册扩展提供与主时间轴同步的油气支柱通道。主版插件直接链接独立库以保持已发布核心动态库 ABI。界面负责选择、量纲、事务和输出，模型方程仅在库内。

## Technical Context

- **当前工作树** lite-occ。GUI/src/Extensions/Motion 的 MotionExtensionPlugin.cpp 用真实命令替换航空页面预留组，Advanced/ 沿用 PropertyDock、Context 和 commitTrialEdit。分支已有线缆、装配等并行改动，限定改动区块。主版构建使用 .local/base-ws-20261127/build-base-gui 对应工作树和隔离产物。
- **专项技能** spec-workflow 对齐需求任务。mbd-elements-and-industry 决定多变气体、计量针保形 Akima、摩擦止挡、纵横松弛和双曲线密封。mbd-contact-and-tribology 用解析单边轮胎接触和压入渐变。mbd-verification-and-benchmarking 用平衡、守恒、步长与独立积分对拍。cae-common-controls-standards 决定参数栏、窄列、防止过期、原位错误、事务和实测抓图。
- **数据与接口** [数据模型](data-model.md) 和 [契约](contracts/aircraft.md)。旧工程无字段时不写入，显式应用后保存。航空输入与通用时序互不改写。结果与启动模型、参数快照绑定。
- **验证方法** [复验](quickstart.md)。按 SC-001 至 SC-006 检查三维机构、入口、结果窗口、曲线、文件重开、单位和故障。数值对照采用解析平衡、独立积分和独立特征根。

## Constitution Check

不切换主版分支，不修改其引擎子模块或其他工作树。基础引擎接入只使用现有扩展和输出槽，不向 System 或解析器增加分支。规定运动的卡锁状态在航空独立试验内部，不激活通用约束或改变其拓扑。无新增专有 ADM 语句。外发只交产品、手册与示例。内网同时提供可构建源码。保留 Win7 SP1 x64、Win10、Win11 兼容启动器、运行库与路由，记录实测系统。

## Project Structure

- 独立 motionengine 仓库的 feat/aircraft 工作树，src/motion/aircraft/ 含输入、方程、求解、测试，父级 CMake 串联现有引擎。
- 主版 GUI/src/Extensions/Motion/ 的 Advanced/TrialAircraft*、MotionExtensionPlugin.cpp、CMake 接入、后台试验入口。按需使用现有试验路由。数据存于工程根的独立节。
- docs/MxSim_Motion_操作手册.md、docs/MxSim_Motion_设计手册.md 及 examples。发布副本和验证记录分别维护。

## Complexity Tracking

数据量由持续时间、步长、采样上限约束。空、错误、部分完成和已过期结果分别处理。高速冲击和止挡具有数值刚性，采用小内步和越界失败处理，避免把最后成功时刻当整段结束。验证参照 [调研与边界](research.md)，无实机数据不作型号精度声明。

## 引擎实时接入补充

在引擎完整构建中注册 AIRCRAFT_OLEO。复用 MotionLinkTSDA 力函数与刚性装配，扩展参数显式定义支柱 SI 输入及标记点模型的单位体系。原生引擎转换行程、速度与轴力后注册相应单位通道。在 src/tests/unit_tests/physics 增加非对称刚体的 VerifySystemJacobiansFiniteDiff 和标记点负例，避免将预计算试验当作双向耦合。

## 实际机构接入

用户侧增加航空安装面板，沿用固定标记点和工程事务，按实体名称选择。参数快照与引用单独保存到工程根 aircraftStruts。建立通用模型时校验安装记录和单位，使用已发布引擎支持的扩展注册机制。适配器源文件与完整引擎共用，在缺内建构建器的主版运行库上以本地方式挂接同一力律，避免安装旧运行库时静默丢力。将通道纳入通用结果。将原落震工程复制为新的配套练习，保留结构和接触，移除被替代的力曲线。依赖 SC-001 的真实切线与单位测试，按 SC-006 复核。

独立舱门按开度初始状态选择两个相反的阶段序列，共用角度载荷表和局部时钟，收放的门开触发定义保持不变。极值按内步统计，图表和 CSV 共用输出时刻。

**三维复核**　以示例建模脚本产生带名称和分组的机轮、轮叉与落震台，用运动数据和 STEP 配对导入。确认接触何时发生、三维响应与额定行程的关系及计算曲线可读性。保持教学质量惯性独立于可视几何。修订前后比较时间基准、载荷通道和单位。

**安装记录定位**　沿用力元分组和模型树的专用子节点，按模型和记录查找。树和航空栏共用同一个安装编辑器，不向使用者显示内部标识。

**算例入口**　从应用相对路径查找配套方案。专项文件和三维运动数据分别使用对应入口。分发目录及单独的算例包带一份简明操作说明。
