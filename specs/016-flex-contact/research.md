# 物理与交互依据

查询日期 2026-12-22。这里只记录公开依据和实现选择。

- [MotionView · Flex Contact](https://help.altair.com/hwdesktop/hwx/topics/motionview/flex_contact_r.htm) 通过原接触工具选择柔性体，强调接触区变形模态。采用原入口、自动识别、支承与局部模态检查。单独勾选“柔性”可能与本次实际装配冲突。
- [Adams Solver User Guide 2022.4](https://help-be.hexagonmi.com/bundle/Adams_2022.4_Adams_Solver_User_Guide/raw/resource/enus/Adams_2022.4_Adams_Solver_User_Guide.pdf#page=118) 的变形几何接触提示必须跟随受力状态更新离散表面。仅在回放阶段移动顶点无法改变求解。
- [Abaqus · 接触约束](https://docs.software.vt.edu/abaqusv2026/English/SIMACAEITNRefMap/simaitn-c-expcontactconstraints.htm) 提供点面相互作用、节点及面侧力分配的依据。实现采用实际接触处的材料速度和重心权重。隐式迭代需区分材料速度与最近点滑动造成的投影变化。
- 现有 NativeMotionFlex 归一化导入节点及基底，内存缩减含边界列。源编号与几何行号不能混用。应在初态修正前确定参考系，不能依赖被缩减网格的零速度，不能只按时间戳缓存隐式试探状态。
- 两片悬臂的法向柔度由独立四面体有限元刚度、质量及模态截断计算，并与刚体结果、全阶参考分别比较。保留现有线缆材料原长和沿线积分规则，验证禁用、净距与实际承载。

- [平衡采样与单面取点](https://docs.software.vt.edu/abaqusv2025/English/SIMACAEITNRefMap/simaitn-c-expcontactconstraints.htm) 为双向权重选择提供依据。离散形式与本构需要独立检验。
