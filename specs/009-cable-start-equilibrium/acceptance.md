# 柔性线缆动力学初态验收记录

2026-12-22 · Next · next-occ-bgfx · Cable2

[规格](spec.md)　[计划](plan.md)　[任务](tasks.md)　[起算契约](contracts/start.md)　[复核步骤](quickstart.md)　[公开依据](research.md)

通过本规格中限定的起算、求解、回放和交付检查。默认仍从安装姿态释放。需要先承受自重的线缆，可在原属性中单独切换。结果按本机保存帧和指定工况核对。文件链接指向本次交付目录及独立测试记录。

## 逐项复核

| 编号 | 实测结果与证据 |
| --- | --- |
| FR-001、FR-002、SC-004 | 柔性线缆 → 初始状态与阻尼 → 动力学初态。原表单组合框在常规尺寸为 130 × 28，当前文字宽度 48。缺省安装姿态，提示、Esc 取消、切换一根线、撤销、重做、旧结果失效、保存重开、窄窗和 125% 缩放通过。材料、原长、夹点保持原值。见[原设计平衡](F:/MxMotion-%E7%BA%BF%E7%BC%86%E8%AF%95%E7%94%A8-20261222-Cable2/04%20%E5%86%85%E9%83%A8%E8%AF%84%E5%AE%A1/%E5%A4%8D%E9%AA%8C%E8%AE%B0%E5%BD%95/Next/32%20%E5%8E%9F%E8%AE%BE%E8%AE%A1%E5%B9%B3%E8%A1%A1.txt)和[不同尺寸回归](F:/MxMotion-%E7%BA%BF%E7%BC%86%E8%AF%95%E7%94%A8-20261222-Cable2/04%20%E5%86%85%E9%83%A8%E8%AF%84%E5%AE%A1/%E5%A4%8D%E9%AA%8C%E8%AE%B0%E5%BD%95/42%E7%BB%84%E5%B7%A5%E4%BD%9C%E5%8F%B0%E5%9B%9E%E5%BD%92.csv)。 |
| FR-003、SC-001 | 独立 MotionEngine 以工况重力求初始位置与截面朝向。验证支承合力及力矩、预伸与能量、材料参考、零重力、错误装配及中途取消。核对平衡力、力矩、约束上限分别为 10⁻⁷ N、10⁻⁶ N·mm、10⁻⁸。步长由 0.0005 s 减至 0.00025 s，自由端漂移分别为 1.70748 × 10⁻⁹ 与 1.77904 × 10⁻⁹ mm，冲量误差均小于 2.69 × 10⁻¹³ N·s。见[五项起算检验](F:/MxMotion-Cable-1221/logs/e-dynamicstart-final9.txt)和[独立引擎测试代码](E:/codex/UG/motionengine/src/tests/unit_tests/fea/utest_FEA_CableLine.cpp)。 |
| FR-002、FR-003、FR-004、SC-002 | 练习 32 每次 0.4 s、801 帧。直接释放时原设计在 0.218 s 到达最低高度 8.51798 mm。方案 7 的安装中心线长 214.301 mm，材料原长 211.253 mm，直接释放首帧约 80.42973 N。先承重再起算时原设计与方案 7 的首帧最大节点位置差均为 0 mm，夹具合力分别约 0.0394200、0.0390503 N。全程节点漂移分别小于 7.46 × 10⁻⁸、6.34 × 10⁻⁸ mm，合力误差小于 1.06 × 10⁻⁸、9.02 × 10⁻⁹ N。见[方案 7](F:/MxMotion-%E7%BA%BF%E7%BC%86%E8%AF%95%E7%94%A8-20261222-Cable2/04%20%E5%86%85%E9%83%A8%E8%AF%84%E5%AE%A1/%E5%A4%8D%E9%AA%8C%E8%AE%B0%E5%BD%95/Next/32%20%E6%96%B9%E6%A1%887%E5%B9%B3%E8%A1%A1.txt)和[独立时程复核](F:/MxMotion-%E7%BA%BF%E7%BC%86%E8%AF%95%E7%94%A8-20261222-Cable2/04%20%E5%86%85%E9%83%A8%E8%AF%84%E5%AE%A1/%E5%A4%8D%E9%AA%8C%E8%AE%B0%E5%BD%95/%E5%88%9D%E6%80%81%E5%A4%8D%E7%AE%97.txt)。 |
| FR-004、SC-003 | 练习 31 用 334 个装配叶件，规定摆角 ±10°，1.3 s、651 帧。仅动力线束先承重。原路径在 0 ≤ t < 0.1 s 的力分量变化小于 3 × 10⁻¹⁰ N，首端合力约 0.60493 N，驱动起点 0.1 s 约 0.61338 N。按每帧三分力及最大曲率复算，力及半径绝对差满足 10⁻⁵ N 和 10⁻⁵ mm。方案 6 在 0.846 s 的动力线束半径为 98.8474 mm，测控线束为 86.3152 mm。当前帧汇总标出测控线束，保留动力线束单独校核值。见[先承重再倾转](F:/MxMotion-%E7%BA%BF%E7%BC%86%E8%AF%95%E7%94%A8-20261222-Cable2/04%20%E5%86%85%E9%83%A8%E8%AF%84%E5%AE%A1/%E5%A4%8D%E9%AA%8C%E8%AE%B0%E5%BD%95/Next/31%20%E5%85%88%E6%89%BF%E9%87%8D%E5%86%8D%E5%80%BE%E8%BD%AC.txt)。 |
| FR-005、SC-004 | 非法枚举、空值、无固夹、接触开启、非共旋梁、支承初速、驱动初速及装配位姿变化由[主版批算](F:/MxMotion-%E7%BA%BF%E7%BC%86%E8%AF%95%E7%94%A8-20261222-Cable2/04%20%E5%86%85%E9%83%A8%E8%AF%84%E5%AE%A1/%E5%A4%8D%E9%AA%8C%E8%AE%B0%E5%BD%95/%E5%B7%A5%E5%86%B5%E5%8F%8A%E6%8B%92%E7%BB%9D%E8%AE%B0%E5%BD%95.txt)复核。引擎验证未收敛和迭代取消。Next在第 4 次停止检查后接收 0 帧。改为零重力及两倍重力后分别重新计算 801 帧，两倍重力最大力误差小于 3.53 × 10⁻⁷ N。拒绝不完整时程及单位错误，停止优化保留原路径。 |
| FR-006、SC-003 | InstalledLength 记录加载前的安装中心线长，运动时的线长单独取值。练习 31 动力线束的长度预算 10 mm，方案 6 从 359.237 增至 369.137 mm，最小弯曲半径从 75.6488 增至 98.8474 mm，夹具峰值从 233.89 降至 141.49 N。选择、撤销、重开再求解通过。练习 32 覆盖[先选初态再优化](F:/MxMotion-%E7%BA%BF%E7%BC%86%E8%AF%95%E7%94%A8-20261222-Cable2/04%20%E5%86%85%E9%83%A8%E8%AF%84%E5%AE%A1/%E5%A4%8D%E9%AA%8C%E8%AE%B0%E5%BD%95/Next/32%20%E5%88%9D%E6%80%81%E5%85%88%E8%AE%BE%E5%86%8D%E4%BC%98%E5%8C%96.txt)和先应用设计再选初态。对照[225 个样本](F:/MxMotion-%E7%BA%BF%E7%BC%86%E8%AF%95%E7%94%A8-20261222-Cable2/04%20%E5%86%85%E9%83%A8%E8%AF%84%E5%AE%A1/%E5%A4%8D%E9%AA%8C%E8%AE%B0%E5%BD%95/%E6%95%B0%E5%80%BC%E5%A4%8D%E7%AE%97.txt)与[六份 STL 回读](F:/MxMotion-%E7%BA%BF%E7%BC%86%E8%AF%95%E7%94%A8-20261222-Cable2/04%20%E5%86%85%E9%83%A8%E8%AF%84%E5%AE%A1/%E5%A4%8D%E9%AA%8C%E8%AE%B0%E5%BD%95/%E5%8C%85%E7%BB%9C%E5%9B%9E%E8%AF%BB.txt)。 |
| FR-007、SC-005 | Next从独立试用压缩包解压，21 组共 590 次检查，失败 0 次，含重复尺寸。覆盖练习 24、25、27、29、30、31、32，核对常规、1366 × 768 和 1536 × 864 的 125% 缩放。[常规校验](F:/MxMotion-Cable-1221/logs/examples-shipping9-n-plain.txt)、[Schema 校验](F:/MxMotion-Cable-1221/logs/examples-shipping9-n-schema.txt)各含 32 项练习、5 个模板、84 个非法值及 22 个可选写法。[操作手册检查](F:/MxMotion-Cable-1221/logs/mxmotion-next-%E6%93%8D%E4%BD%9C-pdfcheck.json)与[设计手册检查](F:/MxMotion-Cable-1221/logs/mxmotion-next-%E8%AE%BE%E8%AE%A1-pdfcheck.json)分别 141、37 页，核对字体、跳转及发布副本。[航空模块回归](F:/MxMotion-Cable-1221/logs/m-aircraft-release9.txt)在主版运行，含 11 个方案。 |

### Next 的试验诊断 · T013

练习 31 在单位错误和查找无匹配两项测试通过后，测试信息中的文字曾令工作台多计 1 条错误和 1 条警告。新增断言先复现，再将成功的测试说明留在测试报告，失败仍送入工作台。实际工程诊断和求解逻辑保持原样。常规、窄窗、125% 及先承重再倾转四组均保留负例检查，诊断计数没有增加。见[修复前 29 项通过、1 项失败](F:/MxMotion-Cable-1221/evidence/n-31-alerts9-before/cable_section_report.txt)与[重打包后 30 项通过](F:/MxMotion-%E7%BA%BF%E7%BC%86%E8%AF%95%E7%94%A8-20261222-Cable2/04%20%E5%86%85%E9%83%A8%E8%AF%84%E5%AE%A1/%E5%A4%8D%E9%AA%8C%E8%AE%B0%E5%BD%95/Next/31%20%E5%85%88%E6%89%BF%E9%87%8D%E5%86%8D%E5%80%BE%E8%BD%AC.txt)。

## 同源工程与重新求解

从[8 个初态对照工程](F:/MxMotion-%E7%BA%BF%E7%BC%86%E8%AF%95%E7%94%A8-20261222-Cable2/%E7%BA%BF%E7%BC%86%E5%88%9D%E6%80%81%E5%AF%B9%E7%85%A7_31-32.zip)解压，在主版和 Next 分别重新计算。主版取独立批算 CSV，Next 读工作台归档，校验工程内容和 STEP 绑定。以规定运动逐帧核对摆角，另用改为 ±6° 的工程反证错误工况会被拒绝。两版各 5,808 帧，逐帧长度类通道最大差 2.61131 × 10⁻⁷ mm、力通道 5.037128 × 10⁻⁸ N。见[工程与输入摘要](F:/MxMotion-%E7%BA%BF%E7%BC%86%E8%AF%95%E7%94%A8-20261222-Cable2/04%20%E5%86%85%E9%83%A8%E8%AF%84%E5%AE%A1/%E5%A4%8D%E9%AA%8C%E8%AE%B0%E5%BD%95/8%E5%B7%A5%E7%A8%8B%E5%A4%8D%E7%AE%97%E6%B1%87%E6%80%BB.csv)、[原始通道](F:/MxMotion-%E7%BA%BF%E7%BC%86%E8%AF%95%E7%94%A8-20261222-Cable2/04%20%E5%86%85%E9%83%A8%E8%AF%84%E5%AE%A1/%E5%A4%8D%E9%AA%8C%E8%AE%B0%E5%BD%95/8%E5%B7%A5%E7%A8%8B%E5%A4%8D%E7%AE%97%E9%80%9A%E9%81%93.zip)和[差异](F:/MxMotion-%E7%BA%BF%E7%BC%86%E8%AF%95%E7%94%A8-20261222-Cable2/04%20%E5%86%85%E9%83%A8%E8%AF%84%E5%AE%A1/%E5%A4%8D%E9%AA%8C%E8%AE%B0%E5%BD%95/8%E5%B7%A5%E7%A8%8B%E5%A4%8D%E7%AE%97.txt)。

### 复验命令

已构建环境下，在 PowerShell 执行以下命令。最后两项离线脚本读取已保存的数值。其余两项跨版本试算和包络回读命令见[复验说明](F:/MxMotion-%E7%BA%BF%E7%BC%86%E8%AF%95%E7%94%A8-20261222-Cable2/04%20%E5%86%85%E9%83%A8%E8%AF%84%E5%AE%A1/%E5%A4%8D%E9%AA%8C%E8%AE%B0%E5%BD%95/%E8%AF%B4%E6%98%8E.txt)。

~~~powershell
ctest --test-dir F:/MxMotion-Cable-1221/engine -LE integration --output-on-failure -j 4
ctest --test-dir F:/MxMotion-Cable-1221/example --output-on-failure
& 'F:/MxMotion-Cable-1221/engine/bin/utest_FEA_CableLine.exe' '--gtest_filter=CableLine.DynamicStart*'
Push-Location -LiteralPath 'F:/MxMotion-线缆试用-20261222-Cable2/04 内部评审/复验记录'
try {
    python -B verify_starts.py
    python -B verify_pairs.py
} finally {
    Pop-Location
}
~~~

[引擎非集成组](F:/MxMotion-Cable-1221/logs/e-ctest-sdk9.log) 97 项、[独立示例](F:/MxMotion-Cable-1221/logs/i-ctest-sdk9.log) 5 项均通过。工作台按[42 组记录](F:/MxMotion-%E7%BA%BF%E7%BC%86%E8%AF%95%E7%94%A8-20261222-Cable2/04%20%E5%86%85%E9%83%A8%E8%AF%84%E5%AE%A1/%E5%A4%8D%E9%AA%8C%E8%AE%B0%E5%BD%95/42%E7%BB%84%E5%B7%A5%E4%BD%9C%E5%8F%B0%E5%9B%9E%E5%BD%92.csv)中的程序摘要核对。[试用指南](F:/MxMotion-%E7%BA%BF%E7%BC%86%E8%AF%95%E7%94%A8-20261222-Cable2/%E4%BB%8E%E8%BF%99%E9%87%8C%E5%BC%80%E5%A7%8B.html)在三种宽度验证 71 个本地链接、30 幅图、两组曲线和四个视频，每种宽度检查 24 次章节跳转及实际解码帧。见[浏览器检查](F:/MxMotion-Cable-1221/logs/deliveredFilms9-guide.txt)。实录用实际控件事件，等待段已压缩。练习 31 实录使用安装姿态，指南中的对照曲线另取自重平衡工况。

## 发布与限制

- [试用包](F:/MxMotion-%E7%BA%BF%E7%BC%86%E8%AF%95%E7%94%A8-20261222-Cable2/01%20%E8%AF%95%E7%94%A8%E8%BD%AF%E4%BB%B6/MxSim.Motion-next20261222-Cable2.zip) SHA-256 为 76fe4cd78d8f03bbfe0166e3b7ca87f00c2255feb7c37e7eb6b947ed2d092305。
- [内网包](F:/MxMotion-%E7%BA%BF%E7%BC%86%E8%AF%95%E7%94%A8-20261222-Cable2/05%20%E5%86%85%E7%BD%91%E9%9B%86%E6%88%90/Next/MxExt_Motion_20261222_Cable2.zip) SHA-256 为 f4381d0b5479be22e4a3c382e5b3d0c1c6f229da1c86a14b8006ec529c514f03。
- [完整校验清单](F:/MxMotion-%E7%BA%BF%E7%BC%86%E8%AF%95%E7%94%A8-20261222-Cable2/SHA256.txt)含 207 项。试用包不含许可。Windows 10 x64 实机，Windows 7 SP1 x64 和 Windows 11 仅静态核查启动器、两处各 41 个 UCRT 10.0.10240.16384 文件、MSVC 14.44、TBB 与图形路由。
- 自重平衡起算限 2 至 64 单元、关闭接触、支承起始静止且至少一处固夹的共旋梁。每根线按工况独立求解，整机预载仍需另行收敛。发动机模型使用假设的台架倾转与材料，未模拟点火、运行振动和疲劳寿命。
- [功能表与公开依据](F:/MxMotion-%E7%BA%BF%E7%BC%86%E8%AF%95%E7%94%A8-20261222-Cable2/04%20%E5%86%85%E9%83%A8%E8%AF%84%E5%AE%A1/%E7%BA%BF%E7%BC%86%E4%B8%93%E7%94%A8%E6%A8%A1%E5%9D%97_IPS%E5%8A%9F%E8%83%BD%E5%AF%B9%E7%85%A7.html)记录双端、部分、独立引擎和未实现的范围。未在本机与商业软件做同一模型的数值或性能对算。
