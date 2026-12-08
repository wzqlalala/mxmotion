# MxSim.Motion 运动数据 JSON 模板与开放接口指南

本目录提供 MxSim.Motion 完整开放 JSON 接口（`formatVersion: 1`）的标准 Schema、分场景模板、全量参考模板与离线校验脚本，方便通过脚本、参数化工具或自定义程序批量生成复杂多体动力学、刚柔耦合及机电液一体化算例并直接导入软件求解。

## 目录清单

| 文件名 | 说明 |
| :--- | :--- |
| `motion-model.schema.json` | Draft-07 标准 JSON Schema（覆盖全部 30+ 实体集合、非线性曲线、刚柔与机电液字段、枚举及单位说明） |
| `00_full_reference.motion.json` | 全量字段参考总模板（一网打尽全部实体类型，ID 相互自洽） |
| `01_rigid_mechanism.motion.json` | 刚体机构模板（运动副/限位/摩擦、齿轮与齿条耦合、查表驱动、标记点、传感器与预设曲线） |
| `02_contact_nonlinear_curves.motion.json` | 冲击接触与非线性本构模板（解析接触、接触力-穿透与恢复系数曲线、速度硬化弹簧、状态公式力元、衬套/拉索/软限位、自定义横轴示功图） |
| `03_rigid_flex_autoflex_mnf.motion.json` | 刚柔耦合与动应力模板（`Independent` 独立接口 + 残余矢量自动柔性体、外部 MNF 柔体、热点虚拟应变片及全行程间隙校核） |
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
- **三维接触 + 柔体共存**：求解器会自动启用刚性接触切线块与隐式欧拉牛顿迭代保证冲击稳定；若接触对包含非线性 `contactCurve`，`xs` 数组须严格递增且不少于 2 点。
