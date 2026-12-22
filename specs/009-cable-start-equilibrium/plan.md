# 实施方案 · 线缆动力学初态

2026-12-22 · [功能规格](spec.md) · [项目章程](../../.specify/memory/constitution.md)

## Summary

沿用 006 共旋梁平衡与整机原有装配。增加局部平衡起算的可选项，保持旧项目原始释放。见 [调研](research.md)、[字段与状态](data-model.md)、[起算契约](contracts/start.md) 与 [复核顺序](quickstart.md)。

## Technical Context

- **当前工作树** lite-occ。专用物理逻辑在独立 motionengine 的 src/motion/fea 及 src/tests/unit_tests/fea。工作台只传递工况和线缆定义，负责校验、状态及反馈。主版 SDK 保持与头文件一致。独立引擎、两端程序在 F:/MxMotion-Cable-1221 的 engine、classic、next 目录构建。
- **引擎实现** 使用现有 CableEquilibrium.h 的 Newton 平衡。新 CableDynamicStart.h 在加入正式系统前核验支承和收敛。按原安装形状构建材料参考、夹点再赋平衡位姿。保留原质量、阻尼与全程求解。验证整机装配前后节点姿态及支承速度，失败停止。绝不放宽整机容差。
- **专项技能** spec-workflow 按编号记录证据。mbd-kinematics-and-modeling 核对惯性系、支承坐标及初始速度。mbd-flex-and-multiphysics 区分材料参考、局部平衡、整机预载和瞬态。mbd-dae-solver-numerics 复查位姿、速度、力矩残差及步长。mbd-verification-and-benchmarking 按静载、步长减半与时程交叉复核。cae-ui-auto-design、mxsimmechanical-prototype-ui、cae-common-controls-standards 使用原属性组合框、提示、撤销和窄窗验证。cae-3d-rendering-standards 核对真实首帧、截面朝向、显示和取点。
- **数据与接口** 仅增加可选 dynamicStart。保留已有通道，仅局部平衡时增加 InstalledLength 表示安装中心线长。每条线独立，按每次工况重新计算。原始安装预算与动态首帧长度分离。停止、失败时不保留本次无效结果。已在 [契约](contracts/start.md) 规定工况边界。
- **验证方法** 运行独立引擎 CableLine 和非集成组、完整线缆示例，应用两个真实版本练习 31、32。以 [成功标准](spec.md#success-criteria) 的误差、单位及原验收数据复核，单独保存输出、截面网格、点击及缩放画面。重新解压后验证。

## Constitution Check

已确认现有选择未被更改。两个仓库分开运行规格步骤，不改子模块。新初态复用已有物理求解及传感通道，无新力元、约束、求解器切线或公共对象布局变更。独立引擎只改线缆相关头文件、测试和文档。双手册、清单、算例、模板与发布包同步更新，外发目录只保留核准资料。保留原启动器、UCRT、MSVC、TBB 与图形兼容层。仅在真实运行过的平台记录实机结果。复查时维持现有航空与装配成果。

## Project Structure

- GUI/src/Extensions/Motion/Engine/NativeMotionDocument.cpp、NativeCableDefaults.h、NativeMotionCables.cpp、NativeMotionCables.h、NativeMotionSolver.cpp 及 NativeCableArchStudy.h 承担字段、求解接入与实际起点检查。
- GUI/src/Extensions/Motion/UI/MotionCableEditors.cpp 按原柔性线缆属性布局接入。GUI/src/Extensions/Motion/Advanced/TrialCableRouting.h 和 TrialCableDynamics.h 附近扩展真实试验与回读。
- docs/examples/json_templates/、docs/examples/measurement/、docs/MxSim_Motion_操作手册.md 和 docs/MxSim_Motion_设计手册.md 与两种交付副本。内部证据位于 specs/009-cable-start-equilibrium 和工作区 research/线缆专用模块_20261221。

## Complexity Tracking

支承随刚体运动时必须区别初始静止和全过程固定。局部平衡只约束夹点初始姿态，整机刚体可在加速度求解阶段响应。保持原运动自由度和输出时间。对无法核验的支承初态拒绝求解。全局预载的迭代失败不得被局部成功覆盖。设计复核通过，不拆换运行库。

### 异常通路复核

主版 silent import 在失败时将实际校验错误传给调用方，空场景或旧模型不得被当成本次成功。通过独立启动器核对 summary、返回原因与无新结果。在 MotionPanelHub 与 MotionPythonBridge 之间按次传递导入状态，沿用交互入口，不改 JSON 格式、业务算法、公共对象布局或启动器。检查进程返回和 summary.ok。

停止验证覆盖平衡迭代中途。求解回调只传递停止请求，不传入工作台对象。沿用引擎原有原子标志的入口，临时迭代在提交前取消时不得向装配添加线缆或发布求解帧。初态先于候选应用及后于候选应用的顺序都要核对。

两根线同屏时，MotionCableBendPanel 的当前帧汇总标明对应线缆名称，保持原选择范围与插值提示。单线动态校核仍按当前选中对象读数。实测练习 31 的原路径、方案 6 和两种初态，并回归单线及定位。
