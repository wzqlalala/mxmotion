# 实施任务 · 常用高级装配配合

## 准备及公共能力

- [x] T001 核查 Mates1、编译对象和两端 MxAssemblyKinematics.h 接口。
- [x] T002 扩展 src/GeoKernel/MxCadAdvancedTypes.h 与 src/MotionCore/MxMotionPackage.cpp，重建所有依赖。

## US1 建立和编辑

- [x] T003 [US1] 适配 MxDetailAndMateEngine.cpp 的联立求解、拖动和残差，覆盖 FR-001。
- [x] T004 [US1] 在 src/GeometryWorkbench 实现高级配合入口和树中编辑，覆盖 FR-002。
- [x] T005 [US1] 在 tests 中覆盖所有类型的数值、限制和错误恢复，复核 SC-001、SC-002。

## US2 识别

- [x] T006 [US2] 在 MxMateRecognition.h 和对应窗口接入新增识别、三件检查及临时预览，验证 FR-003。

## 交付

- [x] T007 同步 docs 双手册与功能清单，执行原有回归，核对 SC-004 后交付 Mates2。

- [x] T008 同轴锁转转移动副，复核 FR-005 / SC-005 并同步手册和包。
- [x] T009 验证遮挡筛选、面板连续拾取、四面回读和实际大型几何高级候选。

## 依赖与验收

按 T001 至 T007 次序实施，识别和界面复用 T002 数据结构。实际命令和数值见 acceptance.md。
