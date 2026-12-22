# 实施方案 · 高级装配配合
## Summary
复用装配配合面板的拾取、标注、几何锚点、预览和提交。扩充 assemblyOffsets 按类型记录附加引用和参数。几何处理和约束求解分开，旧记录按旧语义读取，未支持的配合不直接推断运动副。
## Technical Context
主版 GUI/src/Extensions/Motion/Advanced。TrialMatePanel、TrialMateModel 建模和选择，TrialMates 与 MxAssemblyKinematics 负责局部几何和约束联立，TrialRecognitionPanel、TrialMateRecognition 识别。试用自检用 MotionTrialChecks。Next 独立适配。
## Constitution Check
按 spec-workflow 和 mbd-kinematics-and-modeling 中 MBD-KIN-01、03、05、06 检查长度角度单位、姿态、允许方向、独立秩与冲突。采用现有 CAE 面板和视口，角色清晰、按需显示。后台 Qt 事件、真实截图、装配解、保存重开、三组旧用例核对。
## Project Structure
保持当前分支，基于 Mates1 在 .local/base-ws-20261127/build-base-gui/mateqa 隔离编译。手册源和功能表在 docs，内外包按 Mates1 清单和 Win7 SP1/10/11 兼容依赖复核。
## Complexity Tracking
多个面产生派生中面与偏置，必须保留各次拾取。约束限位采用有效边界处理。附加方向与反向注意相对初始姿态，禁止错误引用或重复添加后静默成功。

## 追加方案
同轴锁转在 MxMateJointAdapter 取当前世界横向向量投影，在 MxMateJointRules 复核自由方向。阈值与原规则一致，方向弦长误差 2e-5，位置误差 0.001 mm。MotionPanelHub 将已定位装配的便携副本元数据与当前编辑快照隔离，保留原有撤销冲突保护。重新测试旧工程和双轮 STEP 的导出、撤销和重载。四杆及压气机在独立试验目录录制，分别验证真实运动结果和文件移机可用性。

## 主版回放复核

FR-008。录制发现散件装配后原始质心和求解时采用的世界参考质心可能不同。采样帧已有完整刚体变换，帧间从求解结果中的位置、位移与转动恢复同一局部参考。采用四元数球面插值并保持质心连续，不修改输入几何。通过共同查询服务覆盖播放、导出与间隙聚焦。主版单独编译，按未对齐模型抽查半步时间、旋转轴不动、末态闭合。