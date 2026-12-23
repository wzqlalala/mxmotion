# 实施任务 · Adams 全模型与分析流程迁移

[功能规格](spec.md) · [实施方案](plan.md) · [覆盖清单](coverage.md) · [复核方法](quickstart.md)

2026-12-22 转入实施。下文扩展相对路径以 `GUI/src/Extensions/Motion/` 为根。测试输出使用工作树的 `.local/migration015/`。任务按可单独复验的增量拆分，勾选只适用于写明的输入范围。所有未列出的方言和选项仍按 [补项规则](coverage.md) 跟踪。

## Phase 1 · 工作树与来源

- [x] T001 核对 `AGENTS.md`、`.specify/feature.json`、`.local/base-ws-20261127/build-base-gui/CMakeCache.txt`、分支、子模块、已有变更，锁定本线写入位置。FR-011
- [x] T002 [P] 在 `tools/check_motion_migration.py` 清点 `motionengine/data/testing/` 的独立样本和请求，建立按格式、记录和版本变化可重复统计的基线。FR-001、FR-009
- [x] T003 [P] 在 `specs/015-adams-model-migration/research.md` 复核本机可用文档、原始库、配套文件及官方转换链，区分直读和辅助转换。FR-002、FR-012、SC-001

## Phase 2 · 共同数据和测试入口

- [x] T004 在 `Import/MotionMigration.h` 和 `CMakeLists.txt` 定义隔离检查、转换、诊断和报告接口。按 [data-model.md](data-model.md) 的 来源包.输入摘要、源记录.行列、源对象.原始键、资源.依赖摘要 处理。FR-001、FR-003、FR-011
- [x] T005 在 `Import/MotionMigration.cpp` 建立源文件只读解析、有限资源边界、内容识别、预览失效和出处记录。FR-002、FR-012
- [x] T006 在 `MotionExeSelfTest.cpp` 与 `Import/MotionMigrationChecks.cpp` 接入独立测试目录与可机器核验的逐文件报告，拒绝沿用旧成功记录。FR-013、SC-006

## Phase 3 · US1 评估工程（P1）

- [x] T007 [P] [US1] 在 `Import/MotionMigrationChecks.cpp` 覆盖空文件、错误后缀、命令执行、循环或越界引用、损坏库、中文路径和预览后换源。FR-003、FR-012、SC-003
- [x] T008 [P] [US1] 在 `Import/MotionDataset.cpp` 读取多行求解语句、续行、引用、单位和结果请求，核对仓内全部样本。FR-001、FR-002、FR-009
- [x] T009 [P] [US1] 在 `Import/MotionCommands.cpp` 实现建模命令、上下文、层级名、参数、修改及未知副作用诊断。FR-002、FR-004、FR-012
- [x] T010 [US1] 在 `Import/MotionMigration.cpp` 按 [contracts/import-report.md](contracts/import-report.md) 输出逐条处理记录、未支持参数和来源定位，区分可用与阻断。FR-001、FR-003、FR-014
- [x] T011 [US1] 在 `MotionExtensionPlugin.cpp`、`UI/MotionPanelHub.cpp`、`UI/MotionImportDialog.cpp` 接入主页与预检，允许查看问题、选择源文件与导出报告。FR-003、FR-011
- [x] T012 [US1] 在 `Import/MotionMigration.cpp` 和 `UI/MotionImportDialog.cpp` 识别工程目录、关联资源、同名冲突，支持用户补齐并重查。FR-003、FR-012
- [ ] T013 [US1] 在 `Import/MotionDatabase.cpp` 对有可部署官方接口的版本实施数据库独立读取，无源程序环境中以 H 组原库验证。不能以辅助转换关闭此项。FR-002、SC-002
- [x] T014 [US1] 在 `Import/MotionDatabase.cpp` 接入用户显式选择的源端辅助导出，隔离临时目录、记录进程结果与转换来源。FR-002、FR-012、SC-003
- [x] T015 [US1] 在 `Import/MotionMigrationChecks.cpp` 复验预检、阻断、窄窗和常规窗口、实际命令、取消与重试，按 A、B、H 分别留证。FR-003、SC-001、SC-006

## Phase 4 · US2 可编辑的通用模型（P1）

- [x] T016 [P] [US2] 在 `Import/MotionMigrationChecks.cpp` 写 A、B、C 组质量、偏置、转轴、单位、惯性积、冗余副与传力的独立断言。FR-004、FR-005、SC-004
- [x] T017 [US2] 在 `Import/MotionMapping.cpp` 实现部件、标架、参考系、重力与惯量转换，按 [data-model.md](data-model.md) 的 数量与表达式.源单位、数量与表达式.目标单位、映射.主从关系 落实。FR-004
- [x] T018 [US2] 在 `Import/MotionMapping.cpp` 恢复基本运动副、坐标、方向、运动驱动和弹簧，输出可校验的 `Engine/NativeMotionDocument.h` 文档。FR-004、FR-005
- [x] T019 [US2] 在 `Import/MotionMapping.cpp` 恢复六向衬套、载荷和接触，矩阵交叉项与非等价接触律单独诊断并实测。FR-005、SC-004
- [x] T020 [US2] 在 `Import/MotionCommands.cpp` 和 `Import/MotionMapping.cpp` 实现建模参数、表达式、依赖重算与编辑后的传播验证。FR-004、FR-005、SC-002
- [x] T021 [US2] 在 `Import/MotionMapping.cpp`、`UI/MotionPanelHub.cpp` 落实几何、拓扑与实例绑定，验证无几何、同名和缺几何时无错绑。FR-004、SC-003
- [x] T022 [US2] 在 `UI/MotionPanelHub.cpp` 验证目标模型并以单次事务写入，保护原有工作区，支持撤销、保存重开和参数复算。FR-011、SC-002、SC-003
- [x] T023 [US2] 在 `Import/MotionMigrationChecks.cpp` 验证原始值与改参值、求解初态、一周运动、关键反力和失效状态，分别核对 L1、L2、L3。FR-005、FR-013、SC-004
- [ ] T024 [US2] 按 `specs/015-adams-model-migration/coverage.md` 展开余下关节、传动、几何和复杂载荷族，对应 `Import/MotionMapping.cpp` 与引擎独立专项逐一复验。FR-001、FR-005、SC-001

## Phase 5 · US3 线缆与滑轮组（P1）

- [x] T025 [P] [US3] 在 `Import/MotionMigrationChecks.cpp` 核对 D 组比例、符号、张力、松弛、轮序、混合表述与缺件反例。FR-006、SC-003
- [x] T026 [US3] 在 `Import/MotionMapping.cpp` 区分运动耦合与真实绳力，恢复可表达的端点、跨段、卷扬与路径，单一所有权消除重复施力。FR-006
- [ ] T027 [US3] 在 `Import/MotionCommands.cpp`、`Engine/NativeMotionCables.cpp` 核对不同版本的离散与连续柔性绳、专业库展开及替代关系。FR-006、FR-007
- [x] T028 [US3] 在 `Import/MotionMigrationChecks.cpp` 按同源输入复验单股和二倍率、动滑轮换向、摩擦耗散、功率和改变预载的重算结果。FR-006、FR-013、SC-004

## Phase 6 · US4 专业模型和自动化（P1）

- [ ] T029 [P] [US4] 在 `Import/MotionMigrationChecks.cpp` 定义 E、F、G 组依赖缺失、展开、失效与多版本测试。FR-007、FR-010、SC-003
- [ ] T030 [US4] 在 `Import/MotionMapping.cpp` 实现模态件与非线性有限元的映射，结合 `016-flex-contact` 独立验证表面、振型和接口。FR-007、SC-004
- [ ] T031 [US4] 在 `Import/MotionMapping.cpp` 实现控制器、机电液、外部模型和通信时序，比较闭环稳定性和功率。FR-007、FR-008、SC-004
- [ ] T032 [US4] 在 `Import/MotionCommands.cpp` 建立专业传动、车辆、轮胎道面、航空及定制模板与展开件的版本关系，逐模块改参复装。FR-010、SC-002
- [ ] T033 [US4] 在 `Import/MotionCommands.cpp` 对宏、插件及用户代码建立受控依赖与可复验的替代接口，核对缺运行时和视图操作。FR-007、FR-008、FR-012、SC-005

## Phase 7 · US5 分析与结果（P1）

- [x] T034 [P] [US5] 在 `Import/MotionMigrationChecks.cpp` 验证 A、G 组声明、分量、实际列、截断、缺测与单位冲突。FR-009、SC-005
- [x] T035 [US5] 在 `Import/MotionDataset.cpp` 读取分析命令、基本时域设置和关联分析文件，按 [data-model.md](data-model.md) 的 方案与试验.时间、方案与试验.求解配置、方案与试验.输出请求 核对。FR-008、FR-009
- [ ] T036 [US5] 在 `Import/MotionMapping.cpp` 和 `Engine/NativeMotionSolver.cpp` 核对事件、续算、求解器等价条件、线性分析与模态，区分输出采样与积分步长。FR-008、SC-004
- [x] T037 [US5] 在 `Import/MotionMapping.cpp` 和 `UI/MotionImportDialog.cpp` 映射请求和结果参考，逐通道比较坐标、时刻、作用端与导出列。FR-009、SC-005
- [ ] T038 [US5] 在 `Import/MotionCommands.cpp` 保留优化、试验、振动声学、耐久、后处理和报告的依赖，逐试验点重放并复算。FR-008、FR-009、SC-005

## Phase 8 · US6 更新与交付（P2）

- [x] T039 [P] [US6] 在 `Import/MotionMigrationChecks.cpp` 覆盖本地与源端同时修改、批内失败、旧工程重开和受限项目。FR-011、SC-003
- [x] T040 [US6] 在 `Import/MotionMigration.cpp`、`Engine/NativeMotionDocument.cpp` 保留有版本来源和更新依据，按 [data-model.md](data-model.md) 的 迁移记录.上次导入基线、迁移记录.未解决项 做去重、冲突决策和重开。FR-011、SC-006
- [x] T041 [US6] 在 `Import/MotionMigration.cpp` 及测试入口实现批处理隔离、移机和 UI 同源报告。FR-011、FR-012、FR-014、SC-006

## Phase 9 · 每个交付批次

- [x] T042 在 `docs/MxSim_Motion_操作手册.md`、`docs/MxSim_Motion_设计手册.md`、`docs/MxSim_Motion_功能列表.*` 更新已启用范围、限制和对照表，核对内外网适用副本。FR-014
- [x] T043 在 `specs/015-adams-model-migration/acceptance.md` 记录构建、加载、实测数据、原始证据位置、既有流程回归及未覆盖项。FR-013、FR-014、SC-001、SC-006
- [ ] T044 用 `specs/015-adams-model-migration/coverage.md` 逐版本核对功能目录、工程和实际物理结果，在发布环境验证 Win7 SP1、Win10、Win11 的单包边界。FR-001、FR-013、FR-014

## 依赖与顺序

T001 至 T006 后先让 US1 对输入作出明确结论。US2、US3、US5 共享只读报告与文档，分别用 A 至 D 和 G 组独立验证，先接通文本模型，再增加方言和专业模块。US4 各版本须有来源。US6 依赖稳定的映射身份。数据库研究从 T003 开始，无法取得独立读取依据时 T013 保留开放。首批机械试用必须满足方案的三类同源复算门槛。

US1 的输入清点、US2 的独立解析参考、US3 的滑轮台架、US4 的行业资料、US5 的参考曲线和 US6 的回滚数据可分别准备。同一扩展入口、检查文件、手册和功能列表串行修改。每个可用增量执行 T042 至 T043，整包验收另核 T044。

## 验收证据

按 [验证指南](quickstart.md) 分开记录目标和实测。实施证据在 `acceptance.md` 维护，待验证组合不计通过。
