# MxSim.Motion 运动数据 JSON 模板与开放接口指南

本目录提供 MxSim.Motion 完整开放 JSON 接口（`formatVersion: 1`）的标准 Schema、分场景模板、全量参考模板与离线校验脚本，方便通过脚本、参数化工具或自定义程序批量生成复杂多体动力学、刚柔耦合及机电液一体化算例并直接导入软件求解。

## 目录清单

| 文件名 | 说明 |
| :--- | :--- |
| `motion-model.schema.json` | Draft-07 标准 JSON Schema（覆盖全部 30+ 实体集合、非线性曲线、刚柔与机电液字段、枚举及单位说明） |
| `00_full_reference.motion.json` | 全量字段参考总模板（一网打尽全部实体类型，ID 相互自洽） |
| `01_rigid_mechanism.motion.json` | 刚体机构模板（运动副/限位/摩擦、齿轮与齿条耦合、查表驱动、标记点、传感器与预设曲线） |
| `02_contact_nonlinear_curves.motion.json` | 冲击接触与非线性本构模板（解析接触、接触力-穿透与恢复系数曲线、速度硬化弹簧、状态公式力元、衬套/拉索/软限位、自定义横轴示功图） |
| `03_rigid_flex_autoflex_mnf.motion.json` | 四杆装配与连杆柔性响应。外部 MNF 摇杆默认关闭。 |
| `fourbar-flex.step` | 模板 03 的固定机座、主动曲柄、连杆和摇杆，请与工程放在同一目录。 |
| `04_mechatronics_hydraulics_pid.motion.json` | 机电液一体化与闭环控制模板（液压回路/泵/阀/蓄能器/作动缸、电源/逆变器/电机/EMA、PID 闭环及参数化优化） |
| `validate_motion_json.py` | 零依赖 Python 3 离线校验器（检查语法、Schema、枚举、力元共享 ID 冲突及全部跨集合引用完整性） |

## 统一工程单位制

- **长度 / 坐标 / 行程**：`mm`
- **质量**：`kg`；**转动惯量**：`kg·mm²`（`[Ixx, Iyy, Izz, Ixy, Ixz, Iyz]`，默认 `inertiaConvention: "tensor"`）
- **时间**：`s`；**角度**：`°`（deg）；**角速度**：`°/s`；**线速度**：`mm/s`；**重力加速度**：`mm/s²`（如 `-9810`）
- **力**：`N`；**力矩**：`N·mm`；**拉压刚度/阻尼**：`N/mm`、`N·s/mm`；**扭转刚度/阻尼**：`N·mm/°`、`N·mm·s/°`
- **材料弹性模量**：`MPa`；**材料密度**：`kg/mm³`（钢 `7.85e-6`，7075 铝 `2.81e-6`）
- **液压压力 / 体积模量**：`MPa`；**液压油密度**：`kg/m³`；**流量**：`L/min`；**排量**：`cc/rev`
- **电压 / 电流 / 功率 / 电阻 / 电感**：`V`、`A`、`W`、`Ω`、`mH`

## 复算模板 03

直接导入 `03_rigid_flex_autoflex_mnf.motion.json`，核对四个运动体的零件绑定。连杆两个旋转副的中心距为 300 mm，采用独立接口、残余矢量和 10 mm 目标网格。按 0.002 s 步长算到 1 s，计入初始状态共 501 帧。工程使用自定义惯量，不能用几何重算值直接替代。启用外部柔性摇杆前需另选 MNF 文件并核对节点对应关系。

## 快速上手

1. **开启编辑器智能补全**：在你的 `.motion.json` 首行保留 `"$schema": "./motion-model.schema.json"`，在 VS Code 等编辑器中即可实时获得字段补全、中文悬停提示与类型标红（软件导入时会自动忽略 `$schema` 与 `description` 元数据）。
2. **挂接 CAD 装配体**：
   - 将 `geometryExchange.stepFile` 设为相对路径（推荐与 `.motion.json` 同目录）或绝对路径；
   - 在 `motionData.bodies[]` 中直接填写 `geoEntityNames: ["零件名"]` 即可按名绑定（无需手填内部 `geoEntityIds`）。
3. **导入前离线校验**：
   ```bash
   python validate_motion_json.py your_case.motion.json
   ```
4. **导入软件求解**：在 MxSim.Motion 中单击 **文件 → 导入 → 运动数据 (\*.motion.json / \*.mxmotion)…** 或 **快速建模向导 → 导入算例…**，导入后直接求解即可。

## 常见编写注意事项

- **五类集中力/力矩共享 ID 空间**：`vectorForces`、`scalarForces`、`scalarTorques`、`threePointForces`、`threePointTorques` 在软件内部共用同一编号池，同一算例内不要让它们使用重复 `id`。
- **自动柔性体连接半径**：若对称多零件柔体的运动副中心位于零件外部对称面，建议将 `autoFlexBodies[].connectionRadius` 设为 `0`（自动最近邻节点耦合），避免固定小半径抓不到网格节点。
- **刚体接触**　使用非线性 `contactCurve` 时，`xs` 数组应严格递增且至少有两个点。
- **刚柔和柔柔接触**　启用的柔性侧按保留模态更新闭合外表面。使用动力学方案、常数接触参数及 `Auto` 或 `ExactMesh` 几何。自动柔性体使用单一参考体。导入模态文件应带外表面和节点振型。
- **表面采样**　`flexSampling` 默认 `Balanced`，双方采样并各取一半权重。`Action` 和 `Base` 分别只在动作体或基本体上采样。刚度按采样点给定，单位 N/mmⁿ。启用摩擦时，`stictionVelocity` 与 `frictionVelocity` 为正，单位 mm/s。
- **结果复核**　练习 39 至 41 比较压头作用下两侧的模态位移、最大压入和力。分离时接触点坐标无读数。练习 42、43 用同一柔性下片比较线缆节点和沿线接触。按节点设置的刚度单位为 N/mm，按单位长度设置时为 N/mm²。

### 试用工程与字段

- **气动力** 在 `vectorForces` 中选择 `loadType = Aerodynamic`。提供法向、作用点、密度、参考面积、全局来流矢量，以及常量升阻系数或按攻角递增的三列表。练习 20 给出系数表。
- **伸出方向** 对安装在移动副的作动缸有效。沿副轴使用 `AlongAxis`，逆副轴使用 `AgainstAxis`。练习 21 以相同指令比较正反安装。
- **动作时序** 的 `afterIds` 和 `afterId` 合并引用。用 `join` 指定全部或任一，`timeBase` 区分全局时间门限和局部延时。到位判据可另设容差、稳定时间及超时。
- **积分细分** 使用 `linearizedSubsteps`。仅线性化隐式欧拉采用此项。0 表示自动，1 至 64 为每个输出间隔的最少积分步数。练习 04 以 0.002 s 输出，细分数为 4。练习 23 采用隐式欧拉，每步 0.002 s，忽略此项。
- 离线校验检查数据结构、部分引用关系和输入范围。导入后需另外核对几何、量纲、接触与约束，再运行求解。

## 矢量力的作用点

普通矢量力在 `actionPoint` 中填写初始全局坐标，单位为 mm。省略 `actionPointMode` 或填写 `GlobalFixed` 时，力始终作用在同一全局位置。填写 `BodyFixed` 时，作用点随构件平移和转动。方向参考系通过 `directionMode` 单独选择。例如，设作用点随构件运动、方向固定在全局 Y 轴，力臂会随机构位置变化。请勿给纯力矩、衬套、面压、特性曲线力或气动力填写此字段。

## 线束分支、导向与线间接触

在 `motionData.flexibleCables[]` 中按需填写以下字段。未配置时省略，旧工程不会自动建立关系。引用使用同一工程中的对象 ID。启用的线缆须引用已启用的对象，参与关系的线缆用安装姿态起算（`dynamicStart: "Installed"`）。节点从 0 编到单元数，路径控制点编号不能代替节点编号。更改离散数量后须重选节点。

| 可选字段 | 填写示例 | 约束与单位 |
| --- | --- | --- |
| `harnessBranch` | `{"mainId":2,"mainNode":4,"mainElements":10,"end":"I","mode":"Pivot"}` | 本线 I 或 J 端须为 Free，端点安装坐标与另一条主线的自由内部节点重合。mainElements 记录主线单元数。Pivot 铰接，Weld 固接并保持初装夹角。允许多支线共点，禁止循环连接。 |
| `harnessGuides` | `[{"node":3,"elementCount":10,"bodyId":-1,"mode":"Slide","axis":{"x":0,"y":0,"z":1}}]` | bodyId 为启用的支承体编号，地面取 -1。Slide 的 axis 为初始世界方向，模长须大于 1e-10。导向直线通过初始节点并随支承运动，指定材料点可沿直线滑动及自由转动，不模拟跨单元穿环。Pivot 仅约束位置，Clamp 同时固定截面姿态。 |
| `cableContacts` | `[{"otherId":7,"stiffness":50,"damping":0.01,"ramp":0.2,"friction":0.1,"transitionSpeed":2}]` | 刚度 stiffness（N/mm）和阻尼渐入深度 ramp（mm）须为正，阻尼 damping（N·s/mm）非负。无量纲摩擦系数 friction 默认 0，须非负。系数为正时必填过渡速度 transitionSpeed（mm/s），填写时须为正。 |

分支、导向和滑动摩擦仅适用于共旋梁。已夹持的节点不能再作分支点或导向。各接触项可加 `"enabled": false` 停用并保留参数。停用时仍检查引用与参数。每对线只声明一次接触，共享分支点的线之间不能设置接触。otherId 等于本线编号表示自接触，至少需要三个单元，排除同段和相邻段。接触双方均需圆截面正外径，或直接刚度模式下的正检查外径。接触参数须为有限数值。

离线校验核对字段、引用、节点编号及单元数等。主线重采样后的共点误差、路径中夹占用节点、接触几何及力学相容性仍需在工作台安装和求解时复核。

## 柔性线缆原长

在 `flexibleCables` 中用 `stretchMode` 指定输入方式。旧文件可以省略该字段，软件将按实际参数识别。

- 按预张力（`Force`）输入时，`preloadForce` 为非负拉力，单位为 N，`restLengthScale` 设为 1。
- 按原长比（`Scale`）输入时，`restLengthScale` 等于无应力原长除以换算基准，须大于 0.05，`preloadForce` 设为 0。换算基准为 100 mm 时，原长比 0.98 对应 98 mm 原长。
- 按原长（`Length`）输入时，`referenceLength` 为全部单元的无应力原长之和（mm），`preloadForce` 为 0，`restLengthScale` 为 1。其余两种模式下须移除 `referenceLength`。改线后总原长保持不变。未指定中夹材料位置时，各段按新弦长比例分配。
- 自然形状为安装形状（`Assembled`）时，换算基准是离散节点弦长之和。选直线（`Straight`）时取布线路径长。面板的安装长度按单元中心线积分，可与换算基准有差异。求解前按当前路径及网格检查原长须大于换算基准的 5%。

### 中夹材料位置

`waypoints[].materialStation` 为从首端 I 沿无应力线缆量到中夹的原长，单位为 mm。仅用于 `CorotationalBeam`、`Waypoints`、`Length` 且 `clampMode` 为 `Pinned` 或 `Clamped` 的路径点。三维坐标用 `point` 指定。各个已指定位置从首端的 0 起严格递增，小于 `referenceLength`。已知位置之间的原长须大于该段安装节点弦长和的 5%。中间未指定的夹具按该段内的安装弦长比例分配。求解中夹住的材料点不会滑动。

总原长 158 mm 时，将中夹设在距首端 39.25 mm 的材料点上，夹具两侧的原长为 39.25 mm 和 118.75 mm。改变夹具安装坐标后两段原长仍分别保持。

```json
{"point":{"x":40,"y":0,"z":0},"clampMode":"Clamped","bodyId":1,"materialStation":39.25}
```

## 直接刚度与检查外径

在 `flexibleCables` 中选用 `sectionMode: DirectRigidity`。轴向刚度 EA 用 N，抗弯刚度 EIy、EIz 和抗扭刚度 GJ 用 N·mm²，线密度用 kg/m。共旋梁要求三项弯扭刚度均大于零。索单元按两个方向相同的抗弯刚度处理，不计算扭转。

- `inspectionDiameter` 是含护套的圆形检查外径（mm），用于净距检查、运动包络及线间或自身接触。未设置线间或自身接触时，省略或填 0 可继续求解、检查弯曲并导出中心线。补填后须重新求解。
- `visualDiameter` 是网格显示直径（mm）。启用节点接触时，请明确填写节点球半径 `contactRadius`（mm）及法向刚度 `contactStiffness`（N/mm）。修改检查外径不会同时改变接触参数。
- 圆形截面用外径检查，矩形截面用对角线作外接圆直径。直接刚度下没有足够的材料信息计算截面应力。

## 拱形线缆的余量优化

路径形式为 `Arch` 时，`archHeight` 为原始拱高。`archOffsetI`、`archOffsetMid`、`archOffsetJ` 分别为沿首尾连线 1/4、1/2、3/4 位置的拱起方向偏移，单位 mm。省略或置零时保留原始拱形。调整偏移不改变两端位置及切向，实际初始长度随之改变。载入练习 31 可检查优化前后结果。

## 线缆与运动体接触

开启 contactEnabled 时，contactBodyIds 指定参与接触的运动体。contactRadius 的单位为 mm。矩形截面接触采用等效半径，独立于外接圆净距。
- 省略 contactMethod 或填 Node 时，在自由节点计算接触。contactStiffness 为单点刚度（N/mm），contactDamping 为单点阻尼（N·s/mm）。
- 使用 Distributed 时需同时给出最大初始采样间距 contactMaxSpacing（mm）、单位初始长度刚度 contactLineStiffness（N/mm²）与单位初始长度阻尼 contactLineDamping（N·s/mm²）。每个安装弦段等分后在中点求积。载荷传给弦端和支承。每条线的采样点和目标组合上限为 65,536。请通过缩小时间步和间距检查收敛，尤其在尖角、窄柱或高速运动处。
- 载入伴随几何时，geometryExchange 可用 initialDisplayMode 指定 ShadedOnly 或 ShadedWithEdges，initialFit 取 Assembly，initialExpandAssembly 取 false 时收起明细。仅影响初始视图。
