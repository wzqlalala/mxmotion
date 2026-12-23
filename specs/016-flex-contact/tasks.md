# 实施任务 · 刚柔和柔柔接触

[功能规格](spec.md) · [实施方案](plan.md) · [复验方法](quickstart.md)

## Phase 1 · 准备

- [x] T001 复核工作树、独立引擎和分支，完成 spec.md、research.md、data-model.md、contracts/contact.md 及需求清单，按 FR-001 至 FR-010 核查。
- [x] T002 核对主版 docs/MxSim_Motion_功能列表.md、xlsx 和 docs/examples/measurement/ 的基线及编号，登记 FR-002、FR-006、FR-008，隔离构建目录。

## Phase 2 · 共同依赖

- [x] T003 在 ../motionengine/src/tests/unit_tests/physics/ 增加可复现几何、刚体极限及受力试验，锁定 FR-002、FR-003、FR-004 的 SC-002 基准。
- [x] T004 在 ../motionengine/src/motion/physics/ 及 modal/ModalAssembly.h 定义参考表面、运动学、接触搜索、单位与扩展构建，检查 FR-002、FR-003、FR-010。同步测试与引擎 CMakeLists.txt。
- [x] T005 在同目录实现本构、广义力和解析切线，按 FR-003、FR-005 运行 JacobianFiniteDiffChecker.h 的系统差分、平衡和能量试验，核查 SC-004。

## Phase 3 · US1 刚柔接触（P1）

- [x] T006 [US1] 在 GUI/src/Extensions/Motion/Engine/NativeMotionFlex.cpp、NativeMotionSolver.cpp 及 GUI/src/Extensions/Motion/Engine/BaseMotionPrepare.cpp 识别两侧、关联自动与导入表面，按 FR-002、FR-007 移除刚体重复力。
- [x] T007 [US1] 在 GUI/src/Extensions/Motion/Engine/NativeMotionDocument.cpp 与 GUI/src/Extensions/Motion/UI/ 复用编辑与拾取，加入采样方向和旧工程默认值，处理 FR-001、FR-004、FR-005 的单位、限制、失效和失败诊断。
- [x] T008 [US1] 在 docs/examples/measurement/ 复算压头和导入表面，按 SC-001、SC-002、SC-003 核对交换、停用、窄窗口、无效输入、支承与模态数。

## Phase 4 · US2 两柔性体共同承载（P1）

- [x] T009 [US2] 在 ../motionengine/src/tests/unit_tests/physics/ 增加两个可变形对象、滑移、独立多对及步长变化用例。按 FR-002、FR-003、FR-005 验证 SC-002、SC-004。
- [x] T010 [US2] 在 GUI/src/Extensions/Motion/Engine/ 与 docs/examples/measurement/ 验证 FR-010 双面变形、改刚度复算、同网格独立解及初始间隙，按 SC-003 记录误差。

## Phase 5 · US3 线缆和支承（P2）

- [x] T011 [US3] 在 ../motionengine/src/tests/unit_tests/ 与 src/motion/physics/ 验证 FR-008 线缆双向接触、长度权重、切线、反力及停用。
- [x] T012 [US3] 在 GUI/src/Extensions/Motion/Engine/NativeMotionCables.cpp 与相关装配入口绑定有效表面，检查 docs/examples/measurement/ 新旧试验和 SC-006。

## Phase 6 · US4 结果与交接（P1）

- [x] T013 [US4] 在 ../motionengine/src/motion/physics/ 注册通道，经 GUI/src/Extensions/Motion/Engine/NativeMotionSolver.cpp 和 GUI/src/Extensions/Motion/UI/ 接入曲线、单位、导出及缺值语义，覆盖 FR-006、FR-007。
- [x] T014 [US4] 在 docs/examples/measurement/ 同步附件、实际结果、操作说明和练习索引。双端核对 FR-006、FR-007、FR-009 的重开、参数变更、无接触和 SC-005。

## Phase 7 · 交付和回归

- [x] T015 更新 docs/MxSim_Motion_操作手册.md、docs/MxSim_Motion_设计手册.md、PDF 与主版两份功能清单。按 FR-009 复核适用边界、表格、链接和版面。
- [x] T016 按 SC-007 全量引擎非集成回归并核对两端实测、dist/docs/、内网与外网副本、兼容文件和解压复算。
- [x] T017 按 FR-001 至 FR-010 与 SC-001 至 SC-007 复核 acceptance.md、差异、证据、遗漏及未验证边界。

## 依赖与顺序

T001、T002 先行。T003 至 T005 为物理依赖，T006 后两种表面使用共用装配。T009 与 T011 的试验可分别设计，涉及同一源码和运行库的改动顺序执行。T013 的结果接入是 T008、T010、T012 定量复算的前置。T014 至 T017 依次验收。文档源、功能清单和两端发布目录不并发写入。

## 验收证据

见 [逐项复验](acceptance.md)。检查清单只记录需求质量，勾选开发任务须有实际证据。
