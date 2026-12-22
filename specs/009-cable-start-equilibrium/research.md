# 线缆瞬态初始条件调研

## 公开依据

- [IPS Cable Simulation](https://flexstructures.com/products/ips-cable-simulation/) 将初始预成形、安装点、长度、动态运动和设计空间作为不同问题。保留现有自然形状与原长设置。
- [IPS Durability and Dynamics](https://flexstructures.com/products/ips-durability-and-dynamics/) 说明在准静态设计后进一步考虑惯性和阻尼。公开资料未给出具体起算按钮、迭代方法和收敛阈值，本方案不推断其内部实现。
- [OrcaFlex 静力分析](https://www.orcina.com/webhelp/OrcaFlex/Content/html/Staticanalysis.htm) 和 [线体静平衡](https://www.orcina.com/webhelp/OrcaFlex/Content/html/Linestatics.htm) 区分固定其他物体的单线平衡、整机平衡及非平衡起动。用户要么观察释放、要么先承重再运动，故必须让用户明确选择。本工作台按共旋梁材料和支承实现，不移用其他产品的线型或单位假设。

## 现状实测

Cable1 新解压主版批算练习 32 的原始工程和原长与夹点方案 7。原工程单端固定，释放峰值 0.07028408 N，方案 7 指定原长约 211.253 mm，安装中心线约 214.301 mm，释放首帧夹具合力 80.4297321 N。按同一工况重力单独平衡后合力约 0.03905 N。两次释放不应被覆盖。F:/MxMotion-Cable-1221/同事复验 Cable1/计算输出 保留复验文件。

对照整体预载后动力学。在只改工况类型的两个工程中，整机预载均未收敛。原工程报告未降低实际平衡残差，方案 7 在 100 次迭代后相对残差约 0.000144896，指定容差为 10⁻⁸。记录在 F:/MxMotion-Cable-1221/evidence/cli-baseline-preload32-orig 和 cli-baseline-preload32-7。启动器返回 0，报告 ok 为 false。复验必须以报告、帧数、时间和量值共同判断。局部单线初始化独立于整机预载，无权改变后者收敛判定。

## 设计取舍

每根线独立设置，默认安装姿态，沿用原有的属性和撤销链。按初始工况冻结支承求局部平衡，参考截面、夹持点局部变换及材料坐标保持不变。写入当前位姿，整机仍进行完整初始装配、加速度求解和真实积分。按收敛位姿和原安装姿态分别取瞬态与安装长度。禁止把节点坐标在帧间插值当作真实动力学。
