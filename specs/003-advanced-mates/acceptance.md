# 高级装配配合验收

2026-12-21，next-occ-bgfx 工作树。以 Mates1 及 build-next 为基线。以下证据路径相对于 D:/MxNextTmp/step-mates2-1221。变更配合结构后按头文件依赖重新编译 82 个对象，另行链接测试程序。没有修改运动引擎或更换运行库。测试使用独立 Windows 桌面运行 --measurement-smoke，选取事件送入真实视口接收器，面板用 QWidget::grab，三维用 grabFramebufferImage。

## 验收结果

| 规格 | 实测与判据 | 证据 |
| --- | --- | --- |
| FR-001 / SC-001 | 双耳支座净宽 30 mm，插入件 20 mm。中心位置为 0 mm，偏置 2 mm 时两侧 7 和 3 mm。75% 位置为 2.5 mm，自由模式由 4 mm 试拖至 11 mm 截止于 5 mm。沿面 3 mm 仍可移动。宽度不足、重复约束均拒绝。 | reports/advancedV3/measurement.txt、fork.png |
| FR-001 / SC-001 | 12 种高级关系与同轴锁转。点线、点面、线面、镜像与等距均核对目标坐标。距离限制 1 至 5 mm，角度限制 15° 至 25°，直槽销心截止于 5 mm，球面与平面、圆柱与平面及两圆柱分别检查 2、2、5 mm。刚性组合由一端试拖带动另一端。 | reports/advancedV3/measurement.txt |
| FR-002 / SC-002 | 从功能区进入，切换方式，按插入件、另一外面、槽内面一、槽内面二的顺序拾取。重复拾取同面立即提示。核对 0.2 cm、6 mm 输入和状态。确认、撤销、重做、导出 ZIP、重新导入、编辑、取消、二次提交均检查原始选择与位置。 | reports/advancedV3/width.png、measurement.txt |
| FR-003 / SC-003 | 插入平面件、插入销轴时各增加一块隔板，验证隔板阻挡后剔除居中。人工构造实体检查居中、对称和相切确认。04 双轮纯 STEP 共 6 件，7 同轴、1 距离、1 居中。大型纯 STEP 共 171 实例，170 个非单位变换。新增 28 居中、2 相切逐项创建，位置变化和误差均在 0.0001 内。旧类型 75 同轴、120 贴合、50 距离，无环批次 117 项通过。 | reports/recognizeV3/measurement.txt、reports/advancedV3/measurement.txt |
| FR-005 / SC-005 | 同轴锁转保留滑动，成功建立移动副。锁转后夹角发生变化，或同时有轴向偏置，或任意顺序的同对端面配合时拒绝转换。已有连接和重复绑定保护沿用原用例。 | reports/advancedV3/measurement.txt、reports/assembly/measurement.txt |
| FR-004 / SC-004 | 高级配合 48 项、识别 28 项、装配 32 项、输入 75 项、测量 642 项，合计 825 项均通过。中间复用旧测量产物目录曾出现 3 个文件与界面检查失败，独立输出目录先后复验两次均通过 642 项。 | reports/{advancedV3,recognizeV3,assembly,input,measureV3}/measurement.txt |
| FR-004 / SC-004 | uv run tools/build_manual_pdfs.py 生成操作手册 137 页、设计手册 35 页。核对 211、19 个链接，抽查双耳支座操作、设计原理与功能表。 | pdfverify.log、op43.png、op133.png、de8.png、de9.png |
| FR-004 / SC-004 | 外网 329 项，内网 211 项，均按 SHA-256 逐项复核。对比 Mates1，外网仅主程序与两份 PDF 变化，内网文档与接口包仅手册、说明和摘要变化。四套装配练习及所有发布 DLL 一致。169 项 PE 通过 Win7 SP1、10、11 静态审计。 | Next发布核对.json、delta.json、stage.log、deploy.log、verify.log |

## 适用边界

平行面宽度按同一件上的两平面确定，直槽按等半径端弧确定。对称和等间距定位所选锚点。装配范围约束不产生动态接触力。大坐标下只有联立已收敛时才允许单精度位置回写舍入，最大 0.0009 mm，角度校验保持 0.0001°。三个 Windows 版本未逐一实机测试。大型模型仅用于本机只读核对，未随包交付。

核心程序 SHA-256 为 fe4f1093feb7428c2c876ab3c77e725d09756e82ababeeefede19cf52e26d665。
