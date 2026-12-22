# 实施方案 · 安装公差包络

2026-12-22 · [功能规格](spec.md) · [项目章程](../../.specify/memory/constitution.md)

## Summary

从 007 的选中设计提取完整的受载梁节点，独立引擎生成标称与全部偏差的同网格占用体积、外表面。工作台不再求解其他组合，只管理选中设计、后台任务、视口与数据导出。

## Technical Context

- **当前工作树** next-occ-bgfx。保留原页签与方案比较表。构建目录 F:/MxMotion-Cable-1221/next，引擎为独立 motionengine 的头文件和 F:/MxMotion-Cable-1221/engine，运行时保留各自主库。
- **专项技能** 使用 spec-workflow 串联两树。按 cae-ui-auto-design、cae-common-controls-standards 和 mxsimmechanical-prototype-ui 复用当前结果行与系统字体，窄栏验证。按 cae-3d-rendering-standards 核对实体位置、颜色、背面法向与还原。用 mbd-verification-and-benchmarking、mbd-flex-and-multiphysics 的基准和坐标约定区分有限元节点、安装样条、体积与净距。
- **数据与接口** 只读样本，求解应用边界不变。外表面与统计不序列化。选择变更撤销旧任务。使用局部空间坐标降低数值损失，内存、单元访问和网格片数设上限，超限或精度丢失须报告。工程长度为 mm，体积为 mm³。
- **验证方法** 编译并运行独立引擎 ctest -LE integration 和 integration/cable。先用解析圆头体、重复、相交、分离、倾斜与无效输入验证，再用练习 32 验两个程序的真实偏差样本。按 SC-001 至 SC-004 检查误差、三角面和 STL 回读。主版用真实渲染帧与 QWidget 抓图，Next 用 bgfx 帧和面板抓图。复验练习 24、30、31 和 32。

## Constitution Check

规格先行，分支与子模块状态只读复核，保持并行功能、发布基线和用户进程。仅在独立引擎的线缆域增加无状态计算，更新主版编译 SDK 同名头，保持既有引擎 ABI，不改 System、子模块、现有物理元件及运行库。同步操作与设计手册、功能表、目录 PDF、示例、内外包。清查 Win7 SP1 x64、Win10、Win11 的启动器、UCRT、MSVC、TBB、GL 组件。分开记录实机测试和组件检查。无章程例外。

## Project Structure

- motionengine/src/motion/fea/CableToleranceEnvelope.h 和 src/tests/unit_tests/fea/utest_FEA_CableLine.cpp。
- src/MotionCore/Engine/NativeCableFitStudy.h、NativeCableFitEnvelope.h 与 NativeMotionCables.cpp 负责快照和适配。
- src/MotionWorkbench/MotionCableFitStudy.h、MotionCableRouting.h、MotionCableRouteDrag.h 与 src/MotionWorkbench/MxMotionWorkbench.h、MxMotionWorkbench.cpp、MxMotionCablePanels.cpp、src/RenderBgfx/MxPostOverlayTypes.h 和 MxPostOverlayBuilder.cpp 负责交互及三维显示。
- tests/TrialCableRouting.h，工作区 research/线缆专用模块_20261221 下的数值校验，docs 下两本手册和算例、dist 与内网发布。
- [调研](research.md)、[数据](data-model.md)、[契约](contracts/envelope.md)、[复核](quickstart.md)。

## Complexity Tracking

不沿用时间扫掠的帧插值。优先带状距离场配合共用格边的四面体截面，用一份确定的实际网格导出与绘制，标称和总空间共用网格原点。最坏工况会产生大量表面片，后台计算时可停止。超出限额可提示调整模型或偏差范围，不得剔除工况。先验证数值和运行上限，再接界面。

复核后将显示类型只传给临时布线视图。NativeCablePolylineSample 是两端已有数据类型，保持原布局。计算和导出复用已存的受载节点。

窄窗口实测发现结果下方的操作区需额外滚动。结果区收起避让范围和输入下限，用修改条件调回，切换视图或工况仍可达。Next 在 MxMotionPlotDockWidget.cpp 检查通道框、叠加、响应类型、导出和统计区不重叠。不改变原有控件与导出命令。
