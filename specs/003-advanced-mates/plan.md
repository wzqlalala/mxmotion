# 实施方案 · 常用高级装配配合

## Summary

在原 AssemblyMateConstraint 内追加高级参数。共用两端的 MxAssemblyKinematics 和 TrialMateAdvancedFeatures，保留既有几何配合求解和树中编辑逻辑。

## Technical Context

- 工作树 next-occ-bgfx，Qt5 Widgets、OCC、bgfx 和 Eigen。以 Mates1 为基线，在 D 盘重新编译所有依赖变更类型的对象。保留子模块现状。
- cae-common-controls-standards 约束动态选择、标签、尺寸、撤销和退出。mbd-kinematics-and-modeling 指导多件局部坐标变换、主动与被动约束、自由度及公差检查。
- 参数保存在 MxMotionPackage 现有配合条目内，新增类型 9 至 20，同轴锁转保留原枚举。局部坐标、尺寸、模式、第三件与第三面随工程存储，无此属性的旧包沿用原逻辑。
- 用 --measurement-smoke 在独立桌面通过实测几何、Qt 拾取与面板事件验证，采用 QWidget::grab 与 grabFramebufferImage。角度用度、长度用毫米。

- 规格补充。MxMateJointAdapter 复核每侧局部横轴在当前姿态的方向，MxMateJointRules 在装配同轴、锁定旋转且轴向未限时推荐 Translational，其他完全定位、无有效绑定或方向不符均不可转换。既有运动副和原始配合保持不变。

## Constitution Check

规格、计划、任务与验收在本目录。只修改 Next。更新 docs 双手册、功能清单和发布副本，审计 Win7 SP1 x64、10、11 兼容性，保护旧包和许可。

## Project Structure

src/GeoKernel/MxCadAdvancedTypes.h、MxDetailAndMateEngine.cpp、MxAssemblyKinematics.h，src/GeometryWorkbench 的高级面板和识别适配，src/MotionCore/MxMotionPackage.cpp，tests/MeasurementSmokeRunner.cpp 及专项头。

## Complexity Tracking

高风险点包括跨对象二进制布局、限位跨界、退化几何、三件连接与保存。按依赖重编译；先用解析几何验证，再用桌面复验，任何失败恢复原状态。
