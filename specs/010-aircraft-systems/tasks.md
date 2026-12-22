# 实施任务 · 航空系统试验

[功能规格](spec.md) · [实施方案](plan.md)

以下 A 表示独立引擎 src/motion/aircraft，M 表示主版 GUI/src/Extensions/Motion。

## Phase 1 · 工作基准

- [x] T001 核对 005、独立引擎、CMake 和 Cable2 的可复现基线，隔离主版构建。FR-011。
- [x] T002 按 FR-001/010 在 A/AircraftSystems.h 定义工程量与接口，保留 A/Aircraft.h 的现有工况。

## Phase 2 · US1 命名装配

- [x] T003 [US1] 在 A/AircraftAssembly.cpp 实现 FR-001 命名接口、三种机架、机轮组合和拒绝条件，在 A/tests/SystemsTests.cpp 核查 SC-001。
- [x] T004 [US1] 在 M/Advanced/TrialAircraftSystemsData.cpp 实现 FR-010 版本化输入、模板与量纲。检查无损往返、未知字段与老工程。

## Phase 3 · US2 三维台架

- [x] T005 [US2] 在 M/Advanced/TrialAircraftSystemsRig.cpp 按 FR-002 识别几何、轮轴、支柱并检查重用和冲突。
- [x] T006 [US2] 在相同源文件与 M/Advanced/TrialAircraftSystemsChecks.cpp 创建独立三维台架并实跑 SC-002，验证原件、输入几何、轮载、支柱通道和重开。

## Phase 4 · US4 油气支柱与液压

- [x] T007 [US4] 在 A/AircraftOleo.cpp、A/AircraftExtension.cpp 和 M/Engine/NativeAircraftStruts.cpp 实现 FR-003 特性表、双级和卸压，检查 SC-003 全系统切线和单位。
- [x] T008 [US4] 在 A/AircraftActuator.cpp 实现 FR-005 双腔、节流、铰点力矩、门锁、流量及能量，测试伸缩、故障和步长。

## Phase 5 · US3 各轮与地面动力学

- [x] T009 [US3] 在 A/AircraftDynamics.cpp 按 FR-004 实现多支承静配平、逐轮接触、转向架与起旋，检查静载、地面、落震、冲量。
- [x] T010 [US3] 在 A/AircraftDynamics.cpp 按 FR-006 实现逐轮防滑与非线性转向摆振，SC-004 检查镜像、离地、间隙和制动压力。

## Phase 6 · US5 刚柔、飞行与甲板

- [x] T011 [US5] 在 A/AircraftDynamics.cpp 接入 FR-007 振型参与及双向载荷，验证 SC-005 静挠度和极限。
- [x] T012 [US5] 在 A/AircraftDynamics.cpp 接入 FR-008 操纵表、姿态及气动力，验证 SC-005 自由落体、操纵符号和轨迹。
- [x] T013 [US5] 在 A/AircraftDynamics.cpp 实现 FR-008 甲板与预载，核查平甲板、动态载荷与后倾。

## Phase 7 · US6 操作、批算与发布

- [x] T014 [US6] A/AircraftAssembly.cpp 扩展 FR-009 批次与状态。M/Advanced/TrialAircraftSystemsResults.cpp 导出采样、曲线、事件和工况。
- [x] T015 [US6] M/MotionExtensionPlugin.cpp、M/Advanced/TrialAircraftSystemsPanel.cpp 及工程存储入口实现 FR-010 系统编辑、连接预览、装配、异步计算与工程事务。
- [x] T016 [US6] M/MotionTrialChecks.cpp 和 M/Advanced/TrialAircraftSystemsChecks.cpp 实际运行 SC-001/002/006 的主版正常、拒绝、文件及图表检查。
- [x] T017 [US6] tools/trial_engine_checks 与 docs/examples 下交付 FR-011 实算输入和回读验证。更新 docs 双手册、配图、目录及功能清单。
- [x] T018 [US6] 按 SC-007 回归完整引擎与隔离解压包，核对 dist、内网、运行依赖、源包和文档，以本目录 acceptance.md 记录结论。

- [x] T019 [US6] FR-012。主版 Advanced/VehicleSchematic.h 共用二维正投影，plugins/Vehicle 的 TirePanels、轮胎与道面计算取样、航空试验参数及编辑器接线，固定图示和操作区。检查 SC-008，更新两份手册和两个模块的发布副本。

## 依赖与验收

接口先于数据和动力学。三维台架依赖支柱特性。联试依赖入口和算例。以实际运行和数据回读为依据。过程中如发生变更，先把验收变化写到本目录。
