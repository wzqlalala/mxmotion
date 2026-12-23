# 迁移范围与依据

2026-12-22 · 方案研究 · [实施方案](plan.md) · [兼容性清单](coverage.md)

## 结论和取舍

用户要求覆盖 Adams 的全部模型相关能力。按版本盘点标准模块、专业模块、接口和用户扩展。分期决定先做什么，不改变最终清单。下列资料用于确定对象类别和复核方法，不能证明 MxSim 已支持任何一种新导入方式。

| 来源和核对点 | 对方案的影响 |
| --- | --- |
| [View 2023.2 数据库与保存](https://documentation-be.hexagon.com/bundle/Adams_2023.2_Adams_View_User_Guide/raw/resource/enus/Adams_2023.2_Adams_View_User_Guide.pdf#page=76)、[2026.1 文件类别](https://nexus.hexagon.com/documentationcenter/en-US/bundle/adams_help_2026.1/page/adams_configure/Adams_View_Solver_PPT_File_Types.html) | `.bin` 是建模数据库，可能含多个模型与定制内容。数据库直接读取和源端辅助转换须分别验收。公开资料中尚未取得可用于覆盖所有版本的稳定二进制读写规范。 |
| [View 数据交换](https://documentation-be.hexagon.com/bundle/Adams_2023.2_Adams_View_User_Guide/raw/resource/enus/Adams_2023.2_Adams_View_User_Guide.pdf#page=731)、[命令文件读写](https://documentation-be.hexagon.com/bundle/Adams_2023.4.1_Adams_View_Command_User_Guide/raw/resource/enus/Adams_2023.4.1_Adams_View_Command_User_Guide.pdf#page=533) | `.cmd` 可包含建模、参数化和操作逻辑。将其作为命令语言处理，不能调用操作系统运行同扩展名的文件。`.adm`、`.acf`、`.req`、`.res`、`.gra` 分别登记模型、分析过程和结果用途。 |
| [求解器声明分类](https://documentation-be.hexagon.com/bundle/Adams_2021.2_Adams_Solver_User_Guide/raw/resource/enus/Adams_2021.2_Adams_Solver_User_Guide.pdf#page=72)、[分析和输出声明](https://documentation-be.hexagon.com/bundle/Adams_2022.4_Adams_Solver_User_Guide/raw/resource/enus/Adams_2022.4_Adams_Solver_User_Guide.pdf#page=73)、[旧式声明](https://nexus.hexagon.com/documentationcenter/en-US/bundle/adams_help_2024.2/page/adams_solver/fortran_statements.html) | 同一名字在不同求解器和年代的支持程度可能不同。按来源方言记录，不把旧实现没有接受的字段当作新版本默认值。 |
| [求解命令](https://nexus.hexagon.com/documentationcenter/en-US/bundle/adams_help_2025.2/page/adams_solver/c_commands.html)、[运行时函数](https://nexus.hexagon.com/documentationcenter/en-US/bundle/adams_help_2026.1.1/page/adams_solver/c_functions_138.html)、[设计变量](https://nexus.hexagon.com/documentationcenter/en-US/bundle/adams_help_2026.1.1/page/adams_view/design_var_creating.html) | 区分建模时求值、求解时求值和后处理求值，保留命令执行先后、激活状态与参数依赖。 |
| [Machinery 模块范围](https://documentation-be.hexagon.com/bundle/Adams_2020_Adams_Machinery_User_Guide/raw/resource/enus/Adams_2020_Adams_Machinery_User_Guide.pdf#page=6)、[简化拉索](https://documentation-be.hexagon.com/bundle/Adams_2020_Adams_Machinery_User_Guide/raw/resource/enus/Adams_2020_Adams_Machinery_User_Guide.pdf#page=111)、[离散拉索](https://documentation-be.hexagon.com/bundle/Adams_2020_Adams_Machinery_User_Guide/raw/resource/enus/Adams_2020_Adams_Machinery_User_Guide.pdf#page=112) | 齿轮、带、链、轴承、绳索、电机和凸轮分别立项核对。简化绳索的绕轮几何与离散质量、弯扭和接触模型必须分开验证。高级定义在部分输出中可能只剩展开体、约束和力。 |
| [2026.1 版本说明中有关 Cable 的差异](https://documentation.cadence.com/msc/Adams/Adams_2026.1_Release_Guide.pdf#page=42) | 张力、阻尼表达与版本有关。优先用同源同版本的测量、解析台架和单位换算逐项核对。发现分歧时保留两份基线与解释，禁止修改参数来压低误差。 |
| [车辆文件与数据库](https://documentation-be.hexagon.com/bundle/Adams_2024.1_Configuring_Adams/raw/resource/enus/Adams_2024.1_Configuring_Adams.pdf#page=57)、[Car Truck](https://documentation-be.hexagon.com/bundle/Adams_2024.1_Adams_Car_Truck_User_Guide/raw/resource/enus/Adams_2024.1_Adams_Car_Truck_User_Guide.pdf#page=28)、[实时模型](https://documentation.cadence.com/msc/Adams/Adams_2026.1_Release_Guide.pdf#page=157) | 模板、子系统、试验台、整车、道路、轮胎、驾驶工况和实时部署要分别验证。展开整机不能代替可再次装配的模板。 |
| [柔性及耐久资源](https://documentation-be.hexagon.com/bundle/Adams_2022.4_Configuring_Adams/raw/resource/enus/Adams_2022.4_Configuring_Adams.pdf#page=60)、[MaxFlex](https://documentation-be.hexagon.com/bundle/Adams_2024.1_Adams_Maxflex_User_Guide/raw/resource/enus/Adams_2024.1_Adams_Maxflex_User_Guide.pdf#page=5)、[Controls](https://documentation-be.hexagon.com/bundle/Adams_2024.1_Adams_Controls_User_Guide/raw/resource/enus/Adams_2024.1_Adams_Controls_User_Guide.pdf#page=83)、[声学](https://documentation-be.hexagon.com/bundle/Adams_2024.1_Adams_Acoustics_User_Guide/raw/resource/enus/Adams_2024.1_Adams_Acoustics_User_Guide.pdf#page=9) | 配套文件、运行时依赖、信号、测点与物理结果一起纳入完整性检查。线性模态和几何非线性模型不能合并统计。 |
| [2026.1 产品目录](https://nexus.hexagon.com/documentationcenter/en-US/bundle/adams_help_2026.1/page/about_adams/about.html)、[2026.2 安装指南](https://documentation.cadence.com/msc/Adams/Adams_2026.2_Installation_Guide.pdf#page=88)、[2026.2 帮助入口](https://documentation.cadence.com/msc/Adams/Adams_2026.2_en/master.htm) | 用作产品与版本对照起点。2026.2 安装项只说明可定位的产品，不能据此推定语法、支持版本、授权或已有客户配置。以客户原始版本、补丁和插件组合补证。 |

**版本策略。** 第一组基线来自仓内测试数据，第二组取客户实际版本的同源文件，第三组取相邻发布版本与不同分析后端。历史产品、地区定制和未列出的第三方扩展保留独立入口。不假定客户采用最新版。旧版在线文档如发生站点迁移，按表中年份、产品及章节回查原版，不以链接可访问性判定支持程度。

## 现有主版的证据

以下均为静态检查。主版 `lite-occ` 的基线为 `ae42b93`，子模块 `motionengine` 为 `de2da18`。源码路径相对主版根目录。

| 已核对位置 | 现状及设计结论 |
| --- | --- |
| [导入入口](../../GUI/src/Extensions/Motion/MotionExtensionPlugin.cpp) 和 [工作台导入流程](../../GUI/src/Extensions/Motion/UI/MotionPanelHub.cpp) | 现有 `importMotionJsonImpl` 选择本机运动数据，已有后台状态和模型载入过程。新增独立的外部模型预检入口，保留原生读写路径。 |
| [可编辑文档](../../GUI/src/Extensions/Motion/Engine/NativeMotionDocument.h) | 文档保存完整根对象。标识按集合区分，几何实例另有绑定和证据。导入先在独立文档校验，再接入工作台。源端数字不能直接当作零件号。 |
| [模型组装](../../GUI/src/Extensions/Motion/Engine/NativeMotionSolver.cpp) | 主版先从当前文档构造系统，再调用 `Parse(system, …)`。该调用不负责读取外部命令或反向生成可编辑工程。 |
| [文本解析](../../motionengine/src/motion/utils/ParserAdams.cpp) 与 [扩展注册](../../motionengine/src/motion/utils/AdmStatementExtension.cpp) | 已有部分声明读取及特定柔性、场力路径。常规分派中 `REQUEST` 分支会跳过，扩展注册中 `STRING` 有空处理器。建立独立的原文覆盖检查，禁止依据命中了某个分支就宣布已支持。 |
| [物理单位及表达式](../../GUI/src/Extensions/Motion/Engine/NativePhysicalInput.h) 与 [测量记录](../../GUI/src/Extensions/Motion/Engine/NativeMeasurementRecorder.cpp) | 可复用量纲与通道基础。分别验证函数变量时机、单位、参考系和结果记录，不能只复用表达式文本。 |
| [原生绳索](../../GUI/src/Extensions/Motion/Engine/NativeMotionCables.cpp)、[轮系几何](../../GUI/src/Extensions/Motion/Engine/NativePulleyPath.h)、[收放](../../GUI/src/Extensions/Motion/Engine/NativeWinchCurve.h) | `ParserAdams.cpp` 中的 `CABLE/CABLECOUPLER` 路径按两个基础副、比例与反向构造耦合。此处仅描述本仓内部实现，不假定这是外部产品的标准 Cable 语句。绕绳传力要另查源插件参数与实际展开对象。 |
| [钢丝绳传力既有复核](../012-hoist-tb22j/acceptance.md)、[航空系统](../010-aircraft-systems/spec.md)、[线束](../011-cable-harness/spec.md) | 这些工程可以作目标端回归参考。机械传力试验与国际格式兼容须分别留证。整车工况的已知未通过项不进入迁移真值。 |

## 当前需单独解决的原生能力

| 静态证据 | 影响和实施判据 |
| --- | --- |
| [衬套数据类型](../../GUI/src/Extensions/Motion/Data/MechMotionData/mMotionBushing.h) 的该类刚度和阻尼各有 6 个分量，另有预力、预矩和偏置 | 先检验六向独立参数及标架。完整耦合 FIELD 另走可保留全矩阵的对象或补齐原生定义。只有对角量时不能据此宣布 36 项耦合全部可转。 |
| [文档检查](../../GUI/src/Extensions/Motion/Engine/NativeMotionDocument.cpp) 与 [接触组装](../../GUI/src/Extensions/Motion/Engine/NativeMotionSolver.cpp) 均对直接作用在外部 MNF 柔性体上的接触有限制 | M4 先在目标端用同一接口和接触面建立独立对照。限制解除前将受影响工程标为受限，不能删接触、改刚体或替换为未验证的近似后宣称通过。 |
| 文档校验当前仅接受显式格式版本 1，原有文档另有附件及几何绑定约定 | 非物理附加信息按可选字段做兼容试验。若新增物理语义无法被旧读取器辨别，则需单独设计新版本或受限草稿。 |
| [项目设计手册](../../docs/MxSim_Motion_设计手册.md) 区分表达式、结构交换和结果通道单位 | 同一数值不能在所有接口使用同一个缩放倍率。按物理量和接口分别对照，防止二次换算。 |

## 首批证据缺口

- 在 `motionengine/data/testing` 逐文件清点到 20 个 `.adm`，其中 19 个位于关节目录，1 个在物理目录。按行首声明统计，20 个含单位、部件和标记，19 个含输出请求，16 个含普通关节，3 个含通用约束，1 个含场力。同一文件可含多类。未对这些文件执行迁移或求解。
- 本次清点的主版与子模块受版本管理文件中，未确认可当客户工程使用的成套 `.cmd`、`.bin`、`.acf` 与专业包。构建命令脚本、回归缓存和序列化测试文件不能充当对应的建模原件。客户的实际版本、插件与授权方式尚未提供。
- 先用已有数据验证只读盘点及缺项报告。后续争取同一机构的源数据库、命令文件、求解数据、分析脚本、几何、曲线、外部资源、源结果和导出选项。真实样本留在授权工作区，进入回归库前核对可分发范围。仅对实际取得的版本和文件组合给出通过结论。

### 首轮数据对账基线

在上述 20 个文件中按大写声明行起始词统计，排除标题和注释、续行，单列结束标记。它是防漏读基线，不是语法解析或产品能力验证。以下共 428 行输入声明，另有 20 行结束标记。每一行都要在预检报告中有去向。

| 声明 | 含该声明的文件数 | 起始行数 | 核对重点 |
| --- | ---: | ---: | --- |
| UNITS | 20 | 20 | 源单位，尤其质量、力与长度组合 |
| PART | 20 | 44 | 地面、刚体、惯量与引用 |
| MARKER | 20 | 133 | 所属部件、局部坐标与角度 |
| GRAPHICS | 19 | 57 | 图形与物理绑定的区别 |
| JOINT | 16 | 21 | 类型、标记、自由度与方向 |
| GCON | 3 | 3 | 通用约束方程 |
| VARIABLE | 2 | 6 | 变量与依赖顺序 |
| SFORCE | 2 | 2 | 单向力或力矩的输入定义 |
| FIELD | 1 | 1 | 场力参数和引用 |
| ACCGRAV | 20 | 20 | 重力方向及量纲 |
| REQUEST | 19 | 102 | 请求的引用端、坐标和输出分量 |
| OUTPUT | 19 | 19 | 实际输出设置 |
| END | 20 | 20 | 记录边界 |

同一条 REQUEST 可包含多个分量。102 条请求不等于 102 条曲线。验收时分别对账语句、每条请求下的有效分量和实际导出列。基线若随引擎版本变化，必须保留新旧文件清单和变动原因。

## 已考虑的路线

1. 直接复用旧解析器创建运行时系统可快速试算，但会遗失可编辑参数、视图关系和部分请求，不能满足整机迁移。
2. 统一要求导出求解数据集可用于排查问题，但无法证明原始设计关系、宏和专业模板已恢复，也无法服务仅剩数据库的用户。
3. 采用多格式读取、同一对象与依赖清单、可编辑文档转换及独立结果复核。数据库独立直读持续保留为目标，另设可选的本地源端转换。禁止用后者的成功替代前者的验收。

## 本机校核记录（2026-12-22）

- 在安装的 2024.1 版本中核对 `help/adams_solver/state_*.html`、`help/adams_view_cmd` 和 [配置手册中的批处理选项](https://documentation-be.hexagon.com/bundle/Adams_2024.1_Configuring_Adams/raw/resource/enus/Adams_2024.1_Configuring_Adams.pdf#page=37)。安装目录中也有大量同扩展名的操作系统脚本、缓存和二进制库，只使用确认过的模型。仓库的 20 份 ADM 来源单独计算。
- 用自建刚杆的建模命令在源端生成 12,337,351 字节的普通数据库。通过源程序读取工作副本、枚举模型并导出建模命令及求解文件。独立指定模型名的批作业和自动识别作业得到相同文件。CMD 的 SHA-256 为 `b09c4064f2f4d7ea739cf373c4db270c5140fe05de4ed8e328acbafbadfe3e95`，ADM 为 `4335b8ead05547bc37bd49dc11e9fa3d52911c8aeaddd8f99065763950b67186`。原件与输出分别放在 `.local/migration015/nativeprobe`、`dbtest`、`dbpy`，均不随发布包提供。
- 初次源端导出曾因不支持 `write_to_terminal=no` 而未产出 ADM。已移除该选项，使用输出清单和实际可读性判断结果。未检测到许可、程序、模型或目标格式时须返回明确原因，禁止用已有同名文本冒充数据库读取。仅可对用户确认可信的数据库调用源程序，工作目录隔离不提供系统级沙箱。
- 以两端相距 200 mm、宽 20 mm、厚 10 mm、密度 7.801 × 10⁻⁶ kg/mm³ 的标准连杆交叉核对几何质量，源端质量为 0.3361464157 kg，重算为 0.336146415731 kg。端部采用源程序标准离散圆弧截面。此次证据限于这一截面，未推广至任意布尔实体或外部几何。
- 试验说明可在已验证安装版本上做可选的源程序辅助转换。尚无无需源程序的可部署数据库读取接口证据，保留 T013 及多版本复验。

## 模态附件、分段仿真与求解控制（2026-12-23）

- [柔性体手册中的模态中性文件](https://help-be.hexagonmi.com/bundle/Adams_2023.1_Adams_Flex_User_Guide/raw/resource/enus/Adams_2023.1_Adams_Flex_User_Guide.pdf#page=151)和本机 2024.1 `help/adams_solver/state_flex_body.html`、`state_marker.html`、`com_integrator.html` 分别核对文件单位、保留阶次、接口节点、惯性项和积分参数。MNF 读取与求解器矩阵核对分开实施。矩阵无有效附件、节点无法唯一绑定、模态截断或坐标不一致时禁止作为同一模态件还原。未用可视化网格替换非线性有限元。
- [SIMULATE 参数](https://help-be.hexagonmi.com/bundle/Adams_2021.0.2_Adams_Solver_User_Guide/raw/resource/enus/Adams_2021.0.2_Adams_Solver_User_Guide.pdf#page=1580)和本机 2024.1 `com_simulate.html` 说明工况终点与持续时间、输出步数与输出间隔的区别。`com_integrator.html` 中的 HMAX 约束积分推进。2024.1 原程序对自编模型 `srcSegmentsA`、`srcSegmentsB` 的实际求解各输出 35、16 个时刻。3.7 ms 终点会保留，后续 0.8 ms 的第一帧为 4.5 ms，末段从 6.7 ms 续算。各段延续全局 TIME。此结论限定在同一分析文件内的同类连续工况。未将多条独立运行命令自动串联。

### 显式状态反馈

[求解手册 DIF 与 DIF1](https://help-be.hexagonmi.com/bundle/Adams_2021.0.2_Adams_Solver_User_Guide/raw/resource/enus/Adams_2021.0.2_Adams_Solver_User_Guide.pdf#page=556) 区分状态数值和时间导数。结合本机 2024.1 的 DIFF 说明及独立运行的 `fixtures/state.acf`，把已有明确长度单位、同端点的轴向速度积分和线性回归项作为第一批显式方程。初值与安装距离可不同。隐式代数环、未确定的状态单位及共享反馈不可用重复创建单元代替。

### 控制端口

[求解手册的输入输出声明](https://help-be.hexagonmi.com/bundle/Adams_2021.0.2_Adams_Solver_User_Guide/raw/resource/enus/Adams_2021.0.2_Adams_Solver_User_Guide.pdf#page=403) 给出按变量顺序组织系统输入和输出的方法。本机 2024.1 核对 VARIABLE、VARVAL、AZ、THETA、JOINT 和 VFORCE。端口列表本身不能证明实际通信、闭环控制或线性化已执行。先验证有明确独立输入且引用完整的非线性时域工况，再独立验收通信与矩阵。

### 样条数据

核对本机 2024.1 的 SPLINE、CUBSPL、AKISPL、data_element create spline 说明和[函数手册](https://help-be.hexagonmi.com/bundle/Adams_2021.0.2_Adams_Solver_User_Guide/raw/resource/enus/Adams_2021.0.2_Adams_Solver_User_Guide.pdf#page=542)。自编 7 个非等距点、平直片段和三层表，分别导出三次插值、导数及端部外推。2、3 点曲线均被源程序拒绝。局部三次使用相邻斜率变化绝对值加权，两端借助端部二次延伸斜率。整体三次对内点解二阶导数三对角方程，边界采用端部四点三阶差商。层间对 Z 线性插值。以上为通过自编数据验证的算法选择，其他版本及外部数据接口另验。

### 单位制及三维请求文件

- [官方 Solver 手册 UNITS](https://documentation-be.hexagon.com/bundle/Adams_2022.4_Adams_Solver_User_Guide/raw/resource/enus/Adams_2022.4_Adams_Solver_User_Guide.pdf#page=490) 与本机 2024.1 的 `help/adams_solver/state_units.html`。完整声明、预设单位制、自定义一致性系数分别校核。省略单位声明的求解文件按无量纲处理，系数为 1。相同系数可由不同实体单位组合产生，缺少明确单位时只能记录待确认项。
- 基于同一 2 kg 滑块、4 N 激励、80 mm 初始位置和 0.1 s 工况，分别写入 18 组独立源模型及请求结果。文件头单位区分大小写。对有名称的单位，经 15 个样本分别验证，头中数值符合 `T²/L`（以秒与米表示），不随质量与力的单位变化。自定义单位的 `USUSUSUSRACA` 须校核用户选择和系数。`MILLISECOND` 在 2024.1 实测可接受，帮助中的复数拼写在该构建被拒，录入时保留对应差异。

### 线性耦合传动

[官方求解器手册的 COUPLER 条目](https://documentation-be.hexagon.com/bundle/Adams_2022.4_Adams_Solver_User_Guide/raw/resource/enus/Adams_2022.4_Adams_Solver_User_Guide.pdf#page=128)及本机 2024.1 的 `adams_solver/state_coupler.html` 定义两副或三副单个行程方程。对各个自由度的位置乘以各自系数后求和为零。少一个系数时首项默认为 1。圆柱副需说明转动或平移方向，混合单位按实际量纲换算。`TYPE=T:R, SCALES=90D,-1` 表示第一副每走一个源长度单位，第二副转动 90°。自定义用户子程序必须单列，不能自动等同于固定倍率。

### 载荷中的测量与轮槽（2026-12-23）

- [Machinery 用户指南，Cable](https://help-be.hexagonmi.com/bundle/Adams_2021.2_Adams_Machinery_User_Guide/raw/resource/enus/Adams_2021.2_Adams_Machinery_User_Guide.pdf#page=112) 及本机 `help/adams_machinery/cable.18.{2,3}.html` 分别列出简化和离散表示。`.local/migration015/discrete1` 的自建模型只把 `for=sim` 改成 `for=dis`，用 2024.1 导出。60 个带独立质量和惯量的绳段、59 个基本约束、59 个六分量内力、60 个轮槽力及相关变量。CMD 实例保存网格等设置，ADM 包含展开的计算拓扑。只有前者不能直接推定已经保留后者的全部状态。
- [Solver 函数手册，BISTOP](https://help-be.hexagonmi.com/bundle/Adams_2021.0.2_Adams_Solver_User_Guide/raw/resource/enus/Adams_2021.0.2_Adams_Solver_User_Guide.pdf#page=1319) 与本机 `help/adams_solver/cfunc_impact.html`、`cfunc_bistop.html`。按相对运动、穿透量和立方过渡阻尼建立独立参考，另用同版求解程序给出原始请求。接触表达式与几何接触分开，不推断形状或替用户建立接触。

### 运动副初始状态和局部圆柱

[求解器 JOINT 初值定义](https://help-be.hexagonmi.com/bundle/Adams_2021.0.2_Adams_Solver_User_Guide/raw/resource/enus/Adams_2021.0.2_Adams_Solver_User_Guide.pdf#page=1125) 与本机 `state_joint.html`、`constraint_cre_joi_rev.html`、`constraint_cre_joi_tra.html`。初态按 I 相对 J 的位置与速度，只在装配时施加。在自建算例中把地面选为 I，源角 −30°、角速度 −1.2 rad/s，活动指针应在 +30°，其角速度为 +1.2 rad/s。本机 `geo_cre_sha_cyl.html` 指定以标记的 Z 轴为转轴，正角按右手规则。几何、质量属性和接触外形要保持同一扇区。

## 起始步长、载荷轴和位姿定义

核对本机 2024.1 的 `adams_solver/state_integrator.html`、`state_motion.html`、`state_ic.html`、`state_diff.html`、`state_array.html`、`cfunc_aryval.html`、`cfunc_gforce.html`、`state_request.html`。HINIT 是求解器第一次尝试的步长，HMAX 控制最大内步，输出间隔取工况定义。未给出分析命令时仅创建明示的试算，来源工况标记保持为否。载荷分量的 I、J 端和参考轴均须独立对应。位移请求的平动分解可以指定参考标记，姿态是 I 相对 J 的角度，且输出选项可改变角度定义。[官方求解器手册中的 PSI 定义](https://help-be.hexagonmi.com/bundle/Adams_2021.0.2_Adams_Solver_User_Guide/raw/resource/enus/Adams_2021.0.2_Adams_Solver_User_Guide.pdf#page=620)采用绕随体轴的 3-1-3 顺序。核对时必须处理角度分支和奇异位姿，不可将旋转向量当成欧拉角。
