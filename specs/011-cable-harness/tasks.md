# 实施任务 · 专业线缆与线束

[规格](spec.md) · [实施计划](plan.md) · [复验步骤](quickstart.md)

## Phase 1 · 准备

- [x] T001 核对工作树、分支、引擎、原有九个入口、双端真实截图、工具链和分线隔离，整理公开技术依据及边界。FR-001、FR-009、SC-001。

## Phase 2 · 共同依赖

- [x] T002 [P] 独立 motionengine/src/motion/fea/CableHarnessLink.h 及 src/tests/unit_tests/fea 增加共点分叉、随体导向和偏置反力。验算约束雅可比、反力、功率和步长。FR-004、FR-005、SC-003。
- [x] T003 [P] 独立 motionengine/src/motion/fea/CablePairContact.h 及 src/tests/unit_tests/fea 增加逐对接触、自接触、几何切线、阻尼与采样。测导数、能量、分离、冲量和步长收敛。FR-006、SC-004。
- [x] T004 在 GUI/src/Extensions/Motion/Engine 的文档、线缆定义和引用检查中处理分支、夹具、接触的输入、单位与跨线校验。模板按相同契约检查。FR-003、SC-002。

## Phase 3 · US1 入口和模型树（P1）

- [x] T005 [P] 在 GUI/src/Extensions/Motion/MotionExtensionPlugin.cpp 和专用工作台组件组织线缆任务分组和树项，保证选择、取消、提示和撤销。FR-001、FR-002、SC-001。
- [x] T006 [P] 将既有截面、CAD 提取、夹持、初态、布线、重力预览、安装公差、动态余量和运动检查直达相应控件。校验未求解、窄窗和实际操作。FR-001、FR-002、SC-001。

## Phase 4 · US2 分支与夹具（P1）

- [x] T007 在 GUI/src/Extensions/Motion/UI/MotionCableEditors.cpp 和线束编辑器中实现主线选择、节点对齐、连接与解除、支承方向选择、夹具设置复用及错误反馈。FR-002、FR-003、FR-004、FR-005、SC-002。
- [x] T008 在 GUI/src/Extensions/Motion/Engine/NativeMotionCables.cpp 等接入原生线缆、支承、分叉与导向。随求解保留力、矩、滑程与功率并交叉核对。FR-004、FR-005、FR-007、SC-003、SC-005。

## Phase 5 · US3 接触和求解输出（P1）

- [x] T009 在线束编辑器与引擎适配层打通线间接触和自身接触。配置、拒绝重复、保存、启用、删除及作用力响应实测。FR-003、FR-006、SC-002、SC-004。
- [x] T010 在原生输出、曲线和归档中核对夹具、分支及接触量、部件归属和单位，复验取消、重复、失效及导出。FR-006、FR-007、SC-005。

## Phase 6 · US4 完整试算（P1）

- [x] T011 在 docs/examples 和试用练习中增加发动机多分支和独立接触工程，保留原练习，复算规定运动、夹持与接触调参。FR-008、SC-005。
- [x] T012 从两个程序导出同源真实时程，独立重算位置、力和接触，核对负例及变参前后，记录数据与适用条件。FR-004、FR-005、FR-006、FR-007、FR-008、SC-005。

## Phase 7 · 交付和回归

- [x] T013 桌面测试与真实界面核查，包含常规、窄窗、缩放、空工程、已有结果及持久化，复验原 24、27、30 至 32 和新增练习。FR-001、FR-002、FR-003、FR-008、SC-001、SC-002、SC-006。
- [x] T014 更新操作、设计手册及功能表、双端内外包、计算引擎接口说明、技术依据与案例说明，核对 CTest、发布兼容和最终解压包。FR-009、SC-006。

## Phase 8 · US5 装车及振动试验（P1，追加于交付前）

- [x] T015 [P] 核实整车、汽车发动机的可分发授权，完成前舱安装、线束路径、夹具位置和物性检查，形成 docs/examples/measurement 独立练习。FR-010、SC-007。
- [x] T016 [P] 独立 motionengine/src/motion/fea/CableVibration.h 实现中心线响应及谐波拟合，加入 FEA 测试、异常和导出精度复核。FR-011、SC-007。
- [x] T017 在 MotionCableStudyPanel.h 及线缆结果中接入响应分析、选点定位、数据导出和失效处理。实测两端面板。FR-011、SC-001、SC-007。
- [x] T018 完成装车规定运动与变参、减半步长复算，重读导出时程，交付模型、操作说明、数据、真实视图、技术边界和许可，再完成 T014。FR-010、FR-011、FR-009、SC-007。

## Phase 9 · US6 卫星地面收放与寿命筛查（追加于交付前）

- [x] T019 [P] 调研公开卫星、展开试验与线束弯折资料，在 docs/examples/measurement 中准备卫星装配、工装和过铰线束的往复运动与对照。FR-012、SC-008。
- [x] T020 [P] 在独立引擎 CableOutput.h、CableLine.h、CableCycleStudy.h 中增加材料站位采样和循环分析，单测与公开或独立基准对照。FR-013、FR-014、SC-009。
- [x] T021 NativeMotionCables.cpp、MotionCableStudyPanel.h 接入固定位置时程、指定材料点、原始和按范围统计的循环、损伤输入与条件、归档和导出。验证旧数据与无曲线行为。FR-013、FR-014、SC-001、SC-009。
- [x] T022 双端验算卫星工程、干涉与改进、循环和采样，核对步长、来源、手册和发布说明。FR-012、FR-013、FR-014、SC-008、SC-009。

## Phase 10 · 接触与真实视图（US6）

- [x] T023 独立引擎 CableContact.h 和 CableLine.h 新增沿弦分布接触及矩阵、功率、反力测试。FR-015、SC-010。
- [x] T024 两端线缆接触选择和参数接入，导入、重开、非法值、工况及采样收敛。FR-015、SC-010。
- [x] T025 截面绝对值云图、材料点和真实工程显示复核。FR-016、SC-011。

## Phase 11 · 重复干涉复核（US3、US6）

- [x] T026 在 motionengine/src/motion/fea/CableClearance.h 和 CableMeshClearance.h 实现有独立预算的逐帧查询。单测验证初始材料站位、转动、孤立帧、帧间干涉、阈值和无效数据。FR-017、SC-012。
- [x] T027 在 NativeCableStudy.h、NativeCablePartStudy.h 和 MotionCableStudyPanel.h 接入、绘图和导出，保留事件表，完成两端复验与说明。依赖 T026，计入 T013、T014。FR-007、FR-012、FR-017、SC-012。

## 依赖与顺序

T023 先于 T024，T025 依赖 T020。上述结果纳入 T014。

T019 与 T020 可并行，T021 依赖 T020，T022 在 T019 和 T021 后，最终合入 T014。

T015 和 T016 独立，T017 依赖 T016，T018 依赖 T015 与 T017。

T001 完成需求与架构确认后可并行准备 T002、T003、T004 和 T005 至 T006。T007 至 T010 依赖各自的接口与输入定义。T011 和 T012 复算通过后，T013 和 T014 在最终包重跑。不同工作目录采用相同输入，宿主只使用本机匹配的二进制。

## 验收证据

逐项记录至 [验收记录](acceptance.md)。尚未运行的用例不能作为完成依据。
