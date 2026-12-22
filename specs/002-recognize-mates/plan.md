# 实施方案 · 从几何识别装配配合

2026-12-21 · [功能规格](spec.md) · [项目章程](../../.specify/memory/constitution.md)

## Summary

以装配实例的世界变换匹配解析曲面，候选保留原型面序与局部锚点。视口临时高亮，确认时再接入装配命令栈。识别与求解使用同一个装配文档，原文件和相邻工程均不写入。

## Technical Context

- **工作树** next-occ-bgfx，Qt 5、OCC、bgfx，基于 build-next 的已构建目标在 D 盘隔离增量编译。
- **专项技能** cae-common-controls-standards 指导表格行选择、明确确认、可取消及焦点恢复。mbd-kinematics-and-modeling 指导局部坐标、方向符号和依赖关系检查。用已激活连接图过滤闭环及固定冲突，不以候选数当作自由度。
- **数据与接口** 使用 PartPrototype.faceMap、AssemblyNode.worldTransform、AssemblyMateConstraint 和 capturePositions/restorePositions。自带名称优先，通用导出器占位名可读化。临时状态不入工程，无格式迁移。
- **验证** 同一套专用后台桌面运行 --measurement-smoke，QWidget::grab 和 bgfx 取图。纯 STEP 样例输入 171 和 6 个零件实例，脚本只传几何文件路径。毫米制间隙及重叠，现有求解残差小于 1e-4。通过构造件覆盖反向轴、固定件和失败回退。

## Constitution Check

核对现有子模块和工作树，从本地覆盖模板建规格。只写 Next。双手册、功能清单同步，内部验证材料不打包。准备隔离工作台，发布另行协调，打包时必须审计 Win7 SP1 x64、Win10、Win11。

## Project Structure

src/GeoKernel/TrialMateFeatures.h 复用两端的几何判别，src/GeometryWorkbench/MxMateRecognition.h 与 MxGeometryWorkbench.cpp 负责配合及命令，tests/MeasurementSmokeRunner.cpp 接入专用回归。docs 下的两本手册和本目录 acceptance.md 分别记录操作与验收。

## Complexity Tracking

大量实例计算不改变工程，几何缺失或异常不生成支撑。避免从猜测自动创建约束。优先防止重复及闭环，人工保留补充复杂关系的入口。
在 src/GeoKernel/MxAssemblyDocument.cpp 处理占位名，src/UiShell/MxMainWindow.cpp 对 STEP 禁用自动猜副。按实例范围和几何类型筛选，距离通过原有 DistanceOffset 表示。
发布补充确认后用 R3 的文件清单和运行依赖建立隔离暂存区，逐文件核对 D 盘构建、发布压缩包及工作树 dist，核实许可文件和输入文件未改动。
