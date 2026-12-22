# 临时数据

- Route.maximumLengthMm 为安装中心线长预算，留空不限制，启用后必须有限正值。
- Study.forceLimitN 为两端夹具各自的合力上限，留空不限制，启用后必须有限正值。Study.part 由可选刚性运动体和零件标识确定。Study.clearanceMm 为独立、有限非负的零件净距下限。
- Witness.seconds、Witness.segment、Witness.triangle、Witness.point 取自候选自身已求解帧和帧间插值，界面和导出单元号从 1 起，时间 s，世界坐标 mm。无证据不填数。
- 工程只保存已应用的路径，比较草稿不入库。修改判据后丢弃旧批次，不得复用旧推荐。
