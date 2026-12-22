# 调研与验收依据

- [fleXstructures 线缆设计](https://flexstructures.com/products/ips-cable-simulation/) 与 [ITWM 研究产品](https://www.itwm.fraunhofer.de/en/departments/mathematics-vehicles-systems-production/products-services/ips.html) 用于核对边改边判断布线、重力与夹持下的物理形状和安装空间。设计采用现有工作台操作，不按宣传图猜测私有算法、响应速率和容差。
- [动力学与耐久](https://flexstructures.com/products/ips-durability-and-dynamics/) 将惯性与阻尼等影响另行处理。静态试算只冻结初始支承，工程全程仍需动态仿真。接触会改变反力与挠度，未纳入平衡时主动拒绝启用接触的线缆。
- [Duke 工程课梁表](https://people.duke.edu/~hpgavin/egr201/CourseNotes/BeamAnalysisTables-AISC.pdf) 和 [密苏里科技大学参考表](https://web.mst.edu/jthomas/classes/2210/fe_review/handbook_mom.pdf#page=8)。线载 q = 线密度(kg/m) × 重力加速度(m/s²) / 1000，单位 N/mm。悬臂端挠度 qL⁴/(8EI)、固定端承重 qL、力矩 qL²/2。两端固支跨中挠度 qL⁴/(384EI)，对称承重各 qL/2。选小变形、细长直梁以限制几何非线性和剪切影响，粗细网格复核。
- 接线盒练习工程重力为零，发动机线束为 −9806.65 mm/s²。零不代表缺省，提供单独的标准自重试算。不会把试算重力写入工程。
