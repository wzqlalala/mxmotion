# 线束与线缆对照依据

- [IPS Cable Simulation](https://flexstructures.com/products/ips-cable-simulation/) 和 [Industrial Path Solutions](https://industrialpathsolutions.com/ips-cable-simulation/) 提供复杂线束、运动夹具、路径优化、长度和安装位置、受力、包络及公差的公开说明。既有菜单把布线和动态优化分散在不同层级。本版采用任务直达，同一工作台内完成。
- [线束应用](https://flexstructures.com/solutions/wiring-harness/)与[接触和装配研究](https://www.itwm.fraunhofer.de/en/departments/mathematics-vehicles-systems-production/products-services/ips.html)用于确定运动状态下需要观察变形、力、间隙和接触。公开说明不提供当前版本完整菜单或同条件精度，未安装竞品，不能声称逐项等价。
- [细长梁的接触分类](https://www.sciencedirect.com/science/article/pii/S0045782516316486)说明小夹角接触与局部交叉接触需要区别。以中心线离散段及截面半径建立局部受力，检验段端归属、重合、分离、反力及能量，避免把单点近似解释为长接触带压强。
- [累计损伤和动力学](https://flexstructures.com/products/ips-durability-and-dynamics/)由厂商单列。当前结果中的峰值、载荷时程和超限帧数都不构成疲劳寿命。
- 已复核两版 Cable2 线缆页签和下拉选项，见 [当前入口图](../../../research/线缆菜单核查_20261222/线缆菜单与实际入口.html)。两个版本原有 3 组 9 项，6 个共享入口，线缆检查下有 6 种模式。保留已有命令，提供常用任务快捷方式，不为数量增加空按钮。

## 车身与发动机相对激励

[动力学应用](https://flexstructures.com/products/ips-durability-and-dynamics/)介绍发动机相对散热器运动时连接软管的仿真，运动输入源于实测。[汽车线束应用](https://flexstructures.com/solutions/wiring-harness/)将装配布置和动态输入拆开校核。采用这类工作流程，在本机用有明确参数的规定运动驱动汽车发动机，核对安装和中心线响应。没有实测输入，不作同车同工况或耐久强度断言。

## 卫星及循环试验

[NASA 动态柔性线束研究](https://ntrs.nasa.gov/citations/20210025968)提示应重视局部导体失效和弯曲循环。[展开与收拢试验](https://ntrs.nasa.gov/citations/19950020863)与[太阳翼地面鉴定经验](https://ntrs.nasa.gov/citations/20180003009)用于界定试验工装和地面收展。参考 [ASTM E1049 周次计数范围](https://store.astm.org/standards/e1049)选择雨流，单独验证实现，不主张认证。仿真用等效线弹性梁，不能直接替代线束弯折寿命及导体电性能试验。

## 线与支承接触

[线与弹性表面](https://www.orcina.com/webhelp/OrcaFlex/Content/html/Linetheory%2CInteractionwithseabedandshapes.htm)给出代表长度随力积分的依据。[线接触建模讨论](https://www.orcina.com/webhelp/OrcaFlex/Content/html/Linecontact%2CModelling.htm)说明离散方法的差别。本工程独立使用按安装弦长等分的复合中点积分和等效线刚度，支持有限采样，不等同于连续碰撞检测。
