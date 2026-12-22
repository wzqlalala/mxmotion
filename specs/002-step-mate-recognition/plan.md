# 实施方案 · STEP 装配复原与智能识别配合
2026-12-21 · [功能规格](spec.md)
## Summary
先为纯 STEP 增加进程内导入诊断，测量实体映射与树，再纠正混合几何和实例定位。用当前位姿的解析面生成备选，复用原配合构造和校验。保留装配与运动副的独立确认。
## Technical Context
- lite-occ 的 GUI/src/Extensions/Motion。Advanced/TrialAssembly、TrialPlacementSelection 与 Data/MotionModelStore 承担交换几何关联。TrialMatePanel 与 TrialMates 管理界面和校验。MotionExtensionPlugin 或 MotionTrialRibbon 增加入口。
- spec-workflow 组织复验。mbd-kinematics-and-modeling 中 MBD-KIN-01、05、06 要求 mm、明确轴向、保留自由度、避免冗余。拒绝预览漂移、冗余和失败时写入。沿用原工程 assemblyOffsets 和撤销。无内核单位、惯量、反力、积分器变更。
- 采用现有 CAE 控件。默认不批量约束，关闭即恢复选中。用 MotionTrialChecks 进程内界面事件、真实视口与面板截图验证。对照已知 6 件、137 实体及混合实例。独立读档，依次复核识别、取消、应用、撤销和配合转运动副。
## Constitution Check
保持分支和子模块，隔离重编 R3 对应插件。同步 docs 双手册与清单。内外包沿用兼容启动器、运行库，复查 Win7/10/11 发布文件及敏感样本排除。
## Project Structure
当前规格目录保存验收；主版修改限于上述扩展与双手册，Next 单独适配，测试材料在双端装配研究目录。
## Complexity Tracking
纯曲面及仅参考件区别于实体槽位。几何同轴不保证旋转副，配合识别必须用户确认。避免穷举所有平行面造成大量无关匹配。
