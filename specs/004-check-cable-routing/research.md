# 调研与选择

[IPS Cable Simulation](https://industrialpathsolutions.com/ips-cable-simulation/) 公开说明交互变形、夹持、长度优化和力矩、间隙分析。[Fraunhofer ITWM](https://www.itwm.fraunhofer.de/en/departments/mathematics-vehicles-systems-production/products-services/ips.html) 分别列出碰撞检测与接触处理，发动机周边是实例之一。这里据此选择工作流，未推断其私有算法，也不声明软件等效。

实际代码已有安装绕障、六个拱形候选及线间净距。零件检查曾独立于候选，夹具力仅参与排序。将其改为可选硬条件，避免每次改线后才发现不合格。零件用既有运动体和零件双选择，避免加载整机时默认包含与接头接触的安装体。

[fleXstructures 的线缆设计说明](https://flexstructures.com/products/ips-cable-simulation/) 将预变形、自动布线、卡箍、安装空间与多约束优化列入设计工作。其[动力学与耐久模块](https://flexstructures.com/products/ips-durability-and-dynamics/)另列惯性、阻尼以及载荷谱损伤分析。分别登记交互、准静态、动力学和耐久能力，避免把安装路径的显示刷新率当作动力学求解速度。
