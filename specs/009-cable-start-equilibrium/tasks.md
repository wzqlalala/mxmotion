# 实施任务 · 线缆动力学初态

[功能规格](spec.md) · [实施方案](plan.md) · [验收方法](quickstart.md)

## Phase 1 · 准备

- [x] T001 核对分支、子模块、已有改动、公开依据和原练习 32 两次释放及整体预载结果。详见 research.md。SC-002、SC-005。

## Phase 2 · 共同依赖

- [x] T002 在独立引擎 src/tests/unit_tests/fea/utest_FEA_CableLine.cpp 增加静载反力和力矩、零重力、原长、参考朝向、运动支承、取消与步长减半的独立检验。FR-003、FR-005、SC-001。
- [x] T003 在 src/motion/fea/CableDynamicStart.h 实现独立初始化、装配相容检查、失败清理及静载与动力学交接。保留原材料和运动系统，复核主版 SDK。FR-003、FR-004、FR-005、SC-001。

## Phase 3 · US1 初态选择和静止复核（P1）

- [x] T004 [US1] 在 NativeCableDefaults.h、NativeMotionDocument.cpp 与 docs/examples/json_templates/ 增加 dynamicStart 校验、兼容与错误测试。FR-002、FR-005、SC-004。
- [x] T005 [US1] 在 NativeMotionCables.cpp、NativeMotionCables.h、NativeMotionSolver.cpp 接入按工况重算、初始化和装配核验。保持时间、载荷及原生输出。FR-003、FR-004、FR-005、SC-002。
- [x] T006 [US1] 在 MxMotionCablePanels.cpp 按初始状态与阻尼原样式加入选择和提示。复验编辑、取消、撤销、重做、重开、失效及窄窗。FR-001、FR-002、SC-004。
- [x] T007 [US1] 在 TrialCableRouting.h 对照练习 32 的原工程和应用方案 7，核对平衡、直接释放、原长和工况重算的首末帧、全程力和文件读回。FR-002、FR-003、FR-004、SC-002。

## Phase 4 · US2 发动机运动与优化（P1）

- [x] T008 [US2] 在 NativeCableArchStudy.h 及线缆适配层保持安装长度预算与动态中心线长度分离。每条候选重建平衡，保持另一路设置，校验 InstalledLength 及 MxMotionResultLabels.h 的通道名。FR-004、FR-006、SC-003。
- [x] T009 [US2] 在 TrialCableDynamics.h 和研究脚本核查练习 31 静止、运动、首帧、分段场、夹具力、优化及重开结果。在 MotionCableBendPanel.h 和回放测试中复核多线时半径读数的对象归属。FR-004、FR-006、SC-003。

## Phase 5 · US3 异常与恢复（P1）

- [x] T010 [US3] 运动支承的非零初速、姿态变化、铰接、接触、非法值、未收敛和停止需定位并拒绝无效结果。核实安装姿态恢复，增加迭代中止与初态先选再优化的复验。核对工作台和工程读取的实际错误，禁止沿用上次成功的结果。FR-005、SC-001、SC-004。

## Phase 6 · 交付

- [x] T011 更新双手册、内外包说明、模板与练习、内部对照清单和复验脚本，核对位姿、受力与求解状态。FR-007、SC-005。
- [x] T012 两端构建、独立引擎与原练习 24、30、31、32、航空集成、缩放、解包验收和兼容核查。按 FR-001 至 FR-007 及 SC-001 至 SC-005 记录证据。
- [x] T013 复核测试日志与工作台告警。成功记录进入测试报告，保留失败诊断。用练习 31 的非法单位和查找无匹配两项验证计数不被通过记录改变。重核交付包、时程、截图及内外版本。FR-007、SC-005。

## 依赖与顺序

T001 → T002 → T003。T004 至 T007 依赖引擎接口，T008、T009 依赖 T005。T010 穿插负例并在两端补测。T013 依赖 T009 的截图和 T010 的拒绝测试。T011 至 T013 完成后按验收记录逐项复核。两端仅按各自宿主构建。

## 验收证据

按需求记入 [验收记录](acceptance.md)。
