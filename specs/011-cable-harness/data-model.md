# 线缆附加关系

- flexibleCables 行内新增可选 harnessBranch、harnessGuides、cableContacts。没有关系时省略字段。依赖指向同一工程内稳定对象编号。未确认的编辑留在面板，只有应用才变更数据。
- harnessBranch 为单个支端与主线相连的配置。mainId 为主线编号，mainNode 为从零开始的主线内部节点，mainElements 为建立时的主线单元数，end 为 I 或 J，mode 为 Pivot 或 Weld。建立时支端位置取主线安装节点，支端原生约束改为 Free。主线相关位置改变后验证，坐标不一致要求重接。其他端和材料定义沿用原值。
- harnessGuides 为夹具列表。node、elementCount 为节点及其离散依据，bodyId 为支承运动体或地面。mode 为 Slide、Pivot 或 Clamp。axis 为初始世界方向，安装时换算为支承局部轴。原点由节点初始位置确定。参数文件只传递可复用的物理选项，须在本工程重新选择夹持位置与支承。
- cableContacts 为该线声明的接触列表。otherId 与本条编号相同为自接触。不同线的无序对只声明一次。按工程长度、刚度、阻尼、阻尼渐入深度保存，数值必须有限。截面外半径来自各自圆线或明确的检查外径。接触仅随实际参与对象启用。stiffness 单位 N/mm，damping 单位 N·s/mm，ramp 单位 mm，friction 为滑动摩擦系数，非零摩擦必须指定 transitionSpeed（mm/s）。enabled 默认为 true，切为 false 时保留编号与参数供同一模型复算，仍校验配置与引用，不装配该载荷、不写空值通道。时程后缀按列表从 1 编号，停用中间项不会导致后续编号前移。
- 关系依附在线上，能从原模型树编辑、重命名和删除。输出记录归属线及对端、位置、分量和单位。多重依赖有环、对象删除、网格改变、已占用节点或错误类型时，不自动重绑到其他对象。

## 线缆与支承

contactMethod 为 Node 或 Distributed。省略用 Node。Distributed 的 contactMaxSpacing 为初始弦长上的最大间隔（mm），contactLineStiffness 为单位长度法向刚度（N/mm²），contactLineDamping 为单位长度法向阻尼（N·s/mm²）。节点法保持原 contactStiffness 和 contactDamping。接触截面取显式半径，净距按几何截面外接圆。

### 逐帧净距（FR-017）

逐帧净距由求解批次和当前检查对象派生。每行对应一个保存时刻，保留帧号、时间、两侧标识、最近段或三角面、最近点世界坐标、净距和阈值。单位为 s 和 mm。表面检查的零件侧为实际最近面点。帧间首个达限事件和区间最小值仍由独立事件表提供。
