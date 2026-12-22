# 实施方案 · 交互布线的自重平衡

2026-12-22 · [功能规格](spec.md) · [项目章程](../../.specify/memory/constitution.md)

## Summary

在现有交互布线和路径优化的安装态控制点上增加静平衡预览。在独立 MotionEngine 中安装同一共旋梁、固定装配夹持位姿，复用已有材料、原长和约束。将当前已求平衡的节点位置与转角交给已有管线渲染和校核。所有编辑仍基于安装草稿。平衡导出独立于动态结果。

## Technical Context

- **当前工作树** lite-occ。在 GUI/src/Extensions/Motion/UI/MotionCableRouting.h 内接入布线和既有样式。通过 GUI/src/Extensions/Motion/Engine/NativeMotionCables.cpp 唯一一套装配参数转换，调用独立库的静力入口。F:/MxMotion-Cable-1221/classic 作隔离构建。
- **建模与柔性体** mbd-kinematics-and-modeling、mbd-flex-and-multiphysics 规定世界坐标、mN 内部量、N 与 mm 用户量、夹具对外作用方向、参考长度和实际固夹。复用已验证单元与连接，不另设近似力律。
- **数值与验证** mbd-dae-solver-numerics、mbd-verification-and-benchmarking。非线性迭代设上限，防止发散，验证最终载荷、独立平衡残差、约束与方向，对照双固支和悬臂解析解、网格加密和异常输入。有限结果不等于收敛。
- **交互与三维** cae-ui-auto-design、mxsimmechanical-prototype-ui、cae-common-controls-standards、cae-3d-rendering-standards。使用相同紧凑下拉框和动作行，不另开配置窗，不加命名框。安装控制点明确，按住拖动时立刻请求平衡，松手复核最终形状。停止后修改数字时短延迟合并输入。三维取真实帧，面板取控件图。
- **数据与接口** 见 [临时状态](data-model.md) 和 [求解与导出](contracts/equilibrium.md)。无持久化迁移。过期、失败、取消立即清理。
- **验证方法** 见 [复验](quickstart.md) 和 [调研与基准](research.md)，真实运行 GUI/src/Extensions/Motion/Advanced/TrialCableRouting.h，复核 004 的 30、31 号流程。

## Constitution Check

已读本树工作约定、章程和规格，核对分支、状态、子模块与默认功能选择。保留 004 和其他并行修改、原有构建与试用包，独立选择 006。求解只在独立引擎仓维护，不改冻结的通用类及二进制布局。只同步主版私有 SDK 必需的头，Next 使用独立源码。按相同范围更新双手册、功能表、例题和内外网目录。保持既有 Win7 SP1 x64、Win10、Win11 运行库、启动器、TBB 和图形路由，清点依赖并用解包后的程序实测，缺少的操作系统环境单独列明。
设计复核通过。无题外仓库修改、默认功能切换或打包时夹带内部资料安排。

## Project Structure

- 独立引擎 src/motion/fea/CableEquilibrium.h、CableRoute.h 和 src/tests/unit_tests/fea/utest_FEA_CableLine.cpp。
- GUI/src/Extensions/Motion/Engine/NativeMotionCables.h、NativeMotionCables.cpp 及布线适配层。GUI/src/Extensions/Motion/UI/MotionCableRouting.h 及视口服务。GUI/src/Extensions/Motion/Advanced/TrialCableRouting.h。
- docs/MxSim_Motion_操作手册.md、docs/MxSim_Motion_设计手册.md、docs/examples/measurement。内部记录 specs/006-cable-equilibrium/acceptance.md。

## Complexity Tracking

高刚度、超长原长、大转角可能令静力失稳。复核收敛，失败时保留编辑机会，不注入阻尼、不篡改刚度。线程只持有不可变快照，每一编辑器同时最多运行一份平衡任务，合并后续编辑。几何路径搜索与自重结果分别报告。计算与渲染以相同中心线和转角为准。

## 交互复核修订

首轮 32 单元练习在 Next 上静平衡与复核约 3 至 7 ms。修订 FR-003 以支持按住鼠标继续刷新。跨线程只使用最新请求，编辑中的结果禁写。校核耗时与整帧耗时分别报告，不承诺任意模型的固定帧率。首轮按钮可调用而截图未见，SC-002 增加可见区域和点击位置验证。SC-003 增加单端预成形引线与已知装配的练习，按实际尺寸展示形变，并明确几何与接触边界。
