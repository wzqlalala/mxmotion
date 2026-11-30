# MxSim.Motion V1.0 多体动力学与机电液扩展插件架构与实现逻辑设计手册

> **架构演进与文档同步强制规范**  
> 本手册详细阐述 `MxSim.Motion V1.0`（扩展插件 `MxExt_Motion`）的软件架构、核心类职责、数据流、三维高亮与现代符号渲染逻辑、刚柔/机电液求解桥接机制以及二次开发规范。  
> **强制规定：后续开发中对多体模块的任意功能修改、交互修复、规划按钮启用或新实体扩展，必须在同一次代码提交中同步更新本《设计手册》及配套《操作手册》（`MxSim_Motion_操作手册.md`），并运行 `MxMotion.exe --motion-self-test` 通过全部实机断言。**

| 版本 | 更新日期 | 对应底座版本 | 核心变更摘要 |
| :--- | :--- | :--- | :--- |
| V1.0 | 2026-11-28 | `RebuildGUI` (`d79e8f3`) | 完成零侵入插件化重构、规划功能显隐开关、单根多体树与原位增量更新、双轨数据仓库与 `.mxcae`/`.motion.json` 无损桥接、运动体 `PartALLFeatures` 整面高亮、`Sketch2DGeometryController` 现代三维符号渲染同步、自动柔性体/MNF 刚柔耦合、机电液二维回路原理图及 20 项实机自动化回归测试。 |
| V1.1 | 2026-11-29 | `RebuildGUI` (`d79e8f3`) | 全面修复 P0/P1 交互与多模型缺陷并落地统一界面设计规范：新增 `MotionUiHelpers.h` 统一公式求值、无边框弹窗按钮与窄停靠栏双行剪贴板/CSV 采样表工具；统一持久实体面板即时生效范式（移除冗余保存/取消）与一次性/重计算面板（`mMotionBodyBatchPanel`、`mMotionAutoFlexPanel`）`确定/取消` 范式；消除自动柔性体新建取消残留节点并接通三维节点拾取；开放关节驱动力/力矩模式与包络限制；修复多模型视口联动、异步求解按 `modelId` 隔离回写及复制/删除实体级联引用清理；扩展至 28 项实机自动化回归断言。 |
| V1.2 | 2026-11-29 | `RebuildGUI` (`be96158`, `base` 分支) | 建立 `base` 纯净基座分支并合并入 `lite-occ`；在 `MotionResources.qrc` 挂载 `/mMainWidgets` 反向图标实现零侵入图标补齐；在 `EquilibratedMotionQr` 中实现面向共回转全有限元的 2×2 块舒尔补（复用消去树 `SimplicialLDLT` + 小维约束 `ColPivHouseholderQR`）快速鞍点分解器，独立接口全有限元求解提速 30~50 倍；消除 `mMotionFlexBridge` 网格预览与 CAD/FEA 层同深度叠加的 Z-fighting 闪烁，改为按最大单元 ID 筛选最新重剖网格分量并避免连接半径二次膨胀；重构 `mMotionAnimationPanel` 帧间插值、多接口 Umeyama 质量加权刚体剥离、`[0, 100]` 归一化 GPU 云图送值与 `SetValuesNoCheck` 色标精确刻度更新；新增 `--record-fourbar-demos` 实机双流程视频录制入口。 |
| V1.3 | 2026-11-29 | `RebuildGUI` (`be96158`, `base` 分支) | 修复自动柔性体表面网格外法向与相机头灯漫反射明暗渲染（`mMotionFlexBridge::previewFlexBodyMesh` 与 `NativeMotionFlex::buildNativeFlex` 按四面体第 4 内点严格校验外法向，且预览网格由旧 `appendFlexBody`（底层 `CommonFaceOrLine_Lit.frag` 未对相机前向光线 `u_lightDir` 取反导致正面变暗、侧面过曝）切换至现代 `appendFlexBodyValue`（`CFDMeshFace_Cap` 标准 Phong 头灯 + 视线法向对齐 + `PolygonOffset(1.5)` 线框偏移）管线）；针对细步长多帧（如 `1.0 s / 0.5 ms` 2000 帧）刚柔求解新增 `EquilibratedMotionQr` 一般旋转姿态稀疏结构一次性锁定、`O(nnz)` 缓存散射索引表、OpenMP 多右端项并行回代及微步长亚微米级位置投影前置跳过，再提速约 4~5 倍。 |
| V1.4 | 2026-11-29 | `RebuildGUI` (`be96158`, `base` 分支) | 新增 `--motion-full-qa` 全功能实机自动化验证套件（`MotionFullQaSuite.h/.cpp`，覆盖 10 大模块共 60 项多体与多物理场核心功能及理论解析解对标）；自动柔性体新建默认采用 `SharedBody`（Craig-Bampton），动画面板默认开启逐帧色标自适应与弹性变形；清理全部面板冗余长段内联文字至 `setToolTip` 并精简 `NativeMotionTypedPanels` 告警文案；修复 `MotionJsonBridge` / `mIMotionJsonFile` 跨 5 类集中力集合共享映射键的 ID 冲突自动去重，以及 STEP `NAUO` 装配实例号交换表的 1-based 顺序槽位自动匹配兜底。 |
| V1.5 | 2026-11-30 | `RebuildGUI` (`be96158`, `base` 分支) | 实现 `enforceBodyFlexMutualExclusion` 与 `activateExportedMnfForBody` 自动柔性体/MNF 双向自动互斥接管与四面体外向表面面片回退补全（`fallbackSurfaceTriangles`）；在 `BaseMotionPrepare::tryReadMnfBodyProperties` 支持免 CAD 部件直接恢复 MNF `INVAR1/2/7` 质量惯量；重构 `NativeMotionSolver::Assembly`（`MnfNodeCatalog` 自动空间就近节点解析 + `ensureMnfHub` 按需焊接刚性接口毂 + `EquilibratedMotionQr` 缩放分解）与 `NativeMotionDocument`，全面放开外部 MNF 对全类型运动副（含摩擦/限位/柔连柔）、关节与运动体驱动、耦合副、弹簧、6 类力元、标记点、机电液作动器及静力平衡/预载动力学的限制；升级 `importedMnfBodies` 即时属性卡与 `previewMnfBodyMesh` 三维视口预览，并将全功能实机套件扩展至 62 项（`F01`～`F62`）。 |
| V1.6 | 2026-11-30 | `RebuildGUI` (`be96158`, `base` 分支) | 重构 `MotionTreeContributor` 全节点右键菜单体系（`appendAllJointActions/Coupling/Drive/Spring/ForceAndConn/Sensor/HydraulicComponent` 共享构建器 + `populateRootCreationActions` + `appendGroupClearAction` + `resolveActualEntityCollection` 跨 5 类力元集合重命名/复制/清空闭环 + `MotionModelStore::serializeModel` 前置 `syncRecordToDocument`）；在 `NativeMnfPreview::orientSurfaceTrianglesOutward` 实现流形半边 BFS 绕序传播 + 散度定理有向体积（$6V > 0$）外法向统一校正，彻底消除 `MxSim.exe` 导出 MNF `FACES` 混合顺逆时针绕序在 `CFDMeshFaceTrans_Cap` 单面光照下的明暗棋盘格伪影；修复 `MotionExtendedPanels`“查看振型 / 调整接口…”误传裸资产键为相对路径的缺陷并统一纯 ASCII 内嵌资产键（`mnf_asset_%1.mnf`）与 `resolveMnfAssetOnDisk` 按需恢复；在 `mMotionFlexBridge` 与 `mMotionFlexMxExport` 中取消自动附着节点二次半径膨胀、按运动副铰点归并 U 型叉头双耳片从节点并精确对齐唯一 RBE2 主节点至铰点中心；在 `NativeMotionFlex`、`FlexResultScalars` 与 `mMotionAnimationPanel` 中记录绑定接口节点帧位姿并以双精度弦线支撑参考系剥离刚体运动；全功能实机套件扩展至 `64 / 64` 全通过（`F01`～`F64`）。 |
| V1.7 | 2026-11-30 | `RebuildGUI` (`be96158`, `base` 分支) | 统一运动体与柔性体视口包围盒高亮（移除 `PartALLFeatures` 整面覆色，恢复 `addPreWidgetSelectPartID` 原生包围盒高亮）及机电液面板运动副符号实时高亮（`MotionExtendedEntityPanel::updateViewportReferenceHighlight` + `collectVisibleSymbols`）；在 `MotionPanelHub` 与 `MotionTreeContributor` 打通二维原理图 `selectEntityInTreeRequestedSig` 静默定位模型树选区；在 `mMotionAutoFlexPanel` 实现 `enterAttachNodePickMode / exitAttachNodePickMode` 附着节点拾取自动剖分与网格/几何掩码切换并隐藏冗余材料下拉行；移除 `MotionExtendedPanels` / `mMotionCouplingPanel` / `mMotionControlInputPanel` 面板内名称行并统一 `mCalcLineEdit::setUnit` 行尾单位槽与 `mMotionExprBuilderWidget` 底部防裁剪边距；新增 `computeMotionEntityTreeState` + `refreshAllMotionTreeStates` 全集合配置完备性状态机（未配齐标 `Tree_Failure` 冒泡至分组）；在 `BaseMotionPrepare`（最小二乘球心拟合 + 无向凸体积与六边界平面校验识别标准 `Sphere`/`Box`）与 `NativeMotionSolver`（默认参数自动升级解析 `AddSphere`/`AddBox`、`ContactAdaptiveTimestepper` 防隧穿与 10 μs 着地回滚二阶 Newmark 积分、子步峰值法向力采样、默认弹性碰撞阻尼校准）根治宽地面小球默认接触穿透/不弹/自旋横漂；全功能实机套件扩展至 `65 / 65` 全通过（`F01`～`F65`）。 |
| V1.7 | 2026-11-30 | MxSim.Motion V1.0 | 四杆柔性体确认和导出复用同一网格，写出 D3T4 单元时统一为正雅可比。补充逐帧色标、MNF 浮动坐标系对标和微小位移的双精度处理。 |
| V1.8 | 2026-11-30 | `RebuildGUI` (`be96158`, `base` 分支) | 完成窄停靠栏宽度自适应与刚柔耦合全手工路径加固：① 重写 `ParameterPageLayout::sizeHint / minimumSize` 仅度量当前活动页，新增 `makeComboCompactShrinkable` 并在 `mMotionDrivePanel::syncExcitationRowPlacement` 实现表达式/模板/表格激励通栏布局，消除 `245~250 px` 停靠栏水平滚动条与右侧按钮溢出；② 在 `mMotionAutoFlexPanel` 实现前置落库合法性校验（零孤儿树节点）、按实体独占 `mMaterialBase`（及模型树复制深拷贝材质）、改单元尺寸强制重剖与多部件体网格汇聚（`mMotionFlexBridge`）、自动附着空集与手选节点空间最近邻重映射 + `清空` 按钮、`slot_exportMx` 先保存后导出及防重入锁；③ 合并 `MotionExtendedPanels` 新建态（`id < 0`）与编辑态自动柔性体扩展区以支持未存直查振型/接口分组，打通 `NativeReducedAutoFlex` 独立接口 CMS 缓存缩减与瑞利阻尼（`SetModalRayleighDamping`），并在 `NativeMotionSolver` 支持同机构 `MNF + AutoFlex` 混合线性化隐式欧拉联算及 `BaseMotionPrepare` 内嵌 MNF 按需恢复；全功能实机套件扩展至 `69 / 69` 全通过（`F01`～`F69`）。 |
| V1.9 | 2026-11-30 | `RebuildGUI` (`be96158`, `base` 分支) | 完成刚柔耦合网格生命周期清理、后台多线程剖分/导出、树节点零卡顿切换及大坐标模态云图精度重构：① 在 `mMotionFlexBridge` 新增 `prepareCleanMeshEntityForParts` / `cleanBodyTetraMeshIfUnused`，严格对齐底座 `mMeshThread` 生命周期（`meshData->deleteMeshPart` + `MXGeoSolid/Face/Edge` 重置 `NoMesh` + `MXMeshParameters::_nodeNum/_elementNum` 水位线同步，主线程提交 `meshData->ensureMesh()`），并在 `MotionExtensionPlugin` 删除树实体、清空运动数据、删部件与新建面板取消时级联回收，彻底消除残留网格状态导致的二次剖分 `tet=0` 失败；② 实现 `ensureTetraMeshAsync`（`TetraMeshWorkerThread` 后台调用 `MXMeshInterface`）、`mMotionAutoFlexPanel::saveAsync`（先异步剖分成功再创建树实体，失败零孤儿残留）、`MnfExportWorkerThread`（移除 `QJsonArray` 大网格拷贝，在后台线程串行执行 `snprintf` 预分配缓冲 `.mx` 写出、`MxSim.exe` 多核模态求解、150 ms 节流日志刷新、`readMnfModePreview` 解析与字节预加载）及 `ModeInspectThread` 异步模态检查；③ 建立按部件 `_parteledata` 直读、`std::sort` 快速外表面提取缓存（`s_autoFlexSurfaceCache` / `s_mnfSurfaceCache`）与 `s_previewActive` 增量掩码比对，消除模型树刚柔节点与普通节点切换时的重复磁盘解析及无差别全量网格 VBO 重建；④ 在 `mMotionAnimationPanel` 与 `FlexResultScalars` 新增 `computeImportedMnfModalElasticValues` / `importedMnfModalElasticFrameScalars`，直接在模态位移空间 $\mathbf{u}=\boldsymbol{\Psi}\mathbf{q}$ 采用无灾难性抵消公式剥离接口支撑刚体分量，并为逐帧自适应色标设置零变形残差死区（`quietFrameFloor = max(1e-10, fullMaxE * 1e-3)`），彻底根除大全局坐标（如飞机站位 $X \approx 45855\text{ mm}$ 处 `1 ULP ≈ 7.28e-12 mm`）双精度减法尾数阶梯导致的云图红蓝突变。 |

---

## 目录

1. [总体架构设计与零侵入原则](#1-总体架构设计与零侵入原则)
2. [宿主扩展协议与主插件装配逻辑](#2-宿主扩展协议与主插件装配逻辑)
3. [单根模型树控制与原位增量更新逻辑](#3-单根模型树控制与原位增量更新逻辑)
4. [双轨数据仓库与多格式无损序列化逻辑](#4-双轨数据仓库与多格式无损序列化逻辑)
5. [参数面板调度中枢与动态引擎能力注入逻辑](#5-参数面板调度中枢与动态引擎能力注入逻辑)
6. [三维视口整面高亮与现代符号渲染桥接逻辑](#6-三维视口整面高亮与现代符号渲染桥接逻辑)
7. [多体、刚柔耦合、机电液求解与结构载荷映射逻辑](#7-多体刚柔耦合机电液求解与结构载荷映射逻辑)
8. [实机自动化回归自测体系（`MotionExeSelfTest`）](#8-实机自动化回归自测体系motionexeselftest)
9. [后续功能修改与新增开发规范（维护必读）](#9-后续功能修改与新增开发规范维护必读)

---

## 1. 总体架构设计与零侵入原则

### 1.1 核心设计约束与目标

多体动力学模块从早期深度侵入主窗口（`mMechMainWindow`、`mTreeView`、`mInfoWindow`、`mModelData`）的紧耦合分支重构为独立动态库插件 **`MxExt_Motion.dll`**，严格遵循三条架构红线：

1. **底座源码零业务污染**：全部多体与机电液代码收敛于 `RebuildGUI/src/Extensions/Motion/` 目录内，`RebuildGUI` 公共底座层不包含任何多体头文件、类引用或分支宏。若移走 `MxExt_Motion.dll`，宿主程序自动退化为纯净通用结构 CAE 平台。
2. **基础库枚举零改动**：不修改预编译二进制库 `RebuildFunctions`（`MxFunctions` 命名空间）中的 `BrowserTreeType`、`PhysicalFieldType` 等公共枚举；新增的机电液、运动体驱动、外部 MNF、软止挡、绳索等树节点统一采用本地整数段 `20001..20028` 编码。
3. **双生态能力 100% 融合**：既完整保留原多体 GUI 精细打磨的 25 个交互式参数面板（三维点/轴/边/面拾取器、函数构造器、三维符号辅助器），又无缝打通最新 `MotionEngine` 原生求解内核的全部高级特性（Craig-Bampton 自动柔性体、外部 MNF 刚柔耦合、三维 CAD 接触、单边力元、PID 控制、27 种机电液回路图元及结构特征工况导出）。

### 1.2 系统分层架构图

```mermaid
flowchart TB
    subgraph Host["RebuildGUI 通用宿主底座 (零多体耦合)"]
        H1["IWorkbenchModule\n(启动图 / 主窗口 / Ribbon 宿主)"]
        H2["IPreTreeContributor\n(模型树构建 / 点击 / 右键 / 符号钩子)"]
        H3["IModelStreamParticipant\n(.mxcae / .mxses 二进制尾块扩展流)"]
        H4["mPanelHostProvider + PanelUneditCallback\n(mInfoWindow 参数停靠窗挂载与总复位)"]
        H5["MxRenderLib (CCSMRendWidget)\n(HighlightController / CommonShapeRender / Sketch2DGeometryController)"]
    end

    subgraph Plugin["MxExt_Motion.dll 多体扩展插件 (src/Extensions/Motion/)"]
        P1["MotionExtensionPlugin.cpp\n(Ribbon 20页签装配 / 规划显隐状态机 / MotionTreeContributor 单根树)"]
        P2["MotionPanelHub\n(28 类参数面板生命周期托管 / 二维机电液原理图联动)"]
        P3["UI/Panels (25 个原生交互面板)\n+ MotionExtendedPanels (动态能力注入 + Schema 统一面板)"]
        P4["mMotionJointSymbolHelper / mMotionVectorSymbolHelper\n(自适应尺度计算 + Sketch2DGeometryController 现代渲染同步)"]
        P5["MotionModelStore + MotionModelProxy\n(按 modelID 隔离的双轨数据仓库: 17 个强类型 Manager + NativeMotionDocument)"]
        P6["MotionJsonBridge\n(C++ 强类型对象 <-> .motion.json 双向无损同步)"]
        P7["MotionSolverController + Engine/*\n(CAD 拓扑快照采样 / 约束雅可比诊断 / 刚柔与机电液求解 / 载荷映射)"]
    end

    subgraph Solvers["底层求解器与外部工具链"]
        S1["motionengine.dll\n(多体 / 接触 / 控制 / 机电液 DAE 求解内核)"]
        S2["MotionEngine_modal.dll\n(四面体有限元 Craig-Bampton 模态缩聚内核)"]
        S3["mxlibi/MxSim.exe + License/MxLicense.lic\n(结构模态缩聚生成标准二进制 .mnf)"]
    end

    H1 & H2 & H3 & H4 <--> P1
    P1 --> P2
    P2 --> P3
    P3 --> P4
    P4 --> H5
    P1 & P2 & P3 <--> P5
    P5 <--> P6
    P2 & P5 --> P7
    P7 --> S1 & S2 & S3
```

### 1.3 源码目录与核心模块清单

源码根路径：`RebuildGUI/src/Extensions/Motion/`

| 子目录 / 文件 | 核心类 / 接口 | 设计职责 |
| :--- | :--- | :--- |
| `CMakeLists.txt` | `MxExt_Motion` 目标 | 自动链接底座库与内置 `MotionEngine/lib/*.lib`，`POST_BUILD` 自动部署求解器 DLL |
| `MotionFeatureVisibilityConfig.h` | `shouldHideDisabledPlannedFeatures()` | 统一判定是否隐藏未启用的灰显规划功能（命令行 > 环境变量 > `Settings.ini` > 编译期常量） |
| `MotionExtensionPlugin.cpp` | `MotionWorkbenchModule`、`MotionTreeContributor`、`MotionStreamParticipant`、`mxRegisterWorkbenchExtension` | 插件唯一注册入口；管理启动图、软件标题、20 个 Ribbon 页签、单根树增量同步、右键菜单及 `.mxcae` 流接入 |
| `MotionExeSelfTest.h/.cpp` | `scheduleMotionExeSelfTestIfRequested` | `--motion-self-test` 进程内真实 GUI + OpenGL 帧缓冲 20 项自动化回归检查器 |
| `Data/MotionModelStore.h/.cpp` | `MotionModelStore`、`MotionModelRecord`、`MotionModelProxy` | 按 `modelID` 集中存储 17 类强类型多体 Manager、映射关系表、`NativeMotionDocument` 及求解结果缓存 |
| `Data/MotionRelationMap.h` | `MotionRelationMap`、`MotionHybridMapRelation` | 接管多体对象间及多体—几何部件（`Physical_Part`）间的双向 ID 映射关系，替代底座耦合 |
| `Data/MotionJsonBridge.h/.cpp` | `syncRecordToDocument`、`syncDocumentToRecord` | 实现 C++ `MechMotionData` 强类型实体与 `.motion.json` JSON 文档的双向无损转换 |
| `Data/MechMotionData/*` | `mMotionBody`、`mMotionJoint*`、`mMotionSpring*`、`mMotionForceElement*` 等 35+ 类 | 强类型多体领域模型与二进制流序列化兼容类 |
| `UI/MotionPanelHub.h/.cpp` | `MotionPanelHub` | 单例面板调度中枢，托管全部 28 类参数面板与二维机电液原理图窗口的挂载、复位及销毁解绑 |
| `UI/MotionWorkbenchSignals.h/.cpp` | `MotionWorkbenchSignals` | 插件内部解耦信号总线（实体增删改、求解完成、动画帧变化通知） |
| `UI/MotionUiHelpers.h` | `evalMotionCalcEdit`、`attachMotionTwoColumnTableTools`、`localizeDialogButtonBox`、`styleMotionPrimaryButton` | 多体 UI 公共规范工具：数学表达式求值、窄停靠栏自适应双行剪贴板粘贴/CSV 表格工具、`UiPalette`/`UiMetrics` 按钮与无边框弹窗本地化 |
| `UI/MotionExtendedPanels.h/.cpp` | `MotionExtendedEntityPanel`、`MotionHydraulicFluidPanel`、`MotionNativeLoadExportPanel`、`appendMotionEngineExtensions` | Schema 驱动的扩展实体统一面板 + 向原有面板无损追加最新求解器参数折叠组 |
| `UI/MultiphysicsSchematicDialog.h/.cpp` | `MultiphysicsSchematicDialog` | 二维交互式机电液回路原理图编辑器（SVG 图元、正交端口连线、树双向定位、回放联动） |
| `UI/MotionModeInspectorDialog.h/.cpp` | `MotionModeInspectorDialog` | 自动柔性体与外部 MNF 模态振型三维动态预览及运动副接口绑定弹窗 |
| `UI/MotionSolverController.h/.cpp` | `MotionSolverController` | 异步求解工作线程调度、进度/中断控制及约束自由度/回路诊断报告弹窗 |
| `UI/Panels/*` | `mMotionBodyPanel`、`mMotionJointPanel`、`mMotionAnimationPanel`、`mMotionJointSymbolHelper` 等 | 25 个专业参数面板、拾取状态机、函数构造器、MNF 导出桥接（`mMotionFlexMxExport`）及三维符号构建器 |
| `Engine/*` | `BaseMotionPrepare`、`NativeMotionSolver`、`NativeMotionDocument`、`NativeMotionFlex`、`NativeMotionLoadExport` 等 | CAD 几何离散与拓扑采样、不可变求解快照生成、刚柔耦合模态计算、机电液与控制联立求解、Nastran BDF/CSV 载荷导出 |

---

## 2. 宿主扩展协议与主插件装配逻辑

### 2.1 插件动态发现与注册时序

1. `MxMotion.exe` 启动时，`mAppInitializer` 扫描运行目录下的 `MxExt_*.dll` 并调用导出的 C 函数 `mxRegisterWorkbenchExtension()`。
2. `MotionExtensionPlugin.cpp` 在该入口内完成四项注册：
   - `MechCommon::registerWorkbenchModule(new MotionWorkbenchModule())`：接管启动画面 `:/Motion/Icon/Motion/start_Motion.png`、主窗口标题定制（`MxSim.Motion V1.0`）与 Ribbon 页签装配；
   - `MechCommon::registerPreTreeContributor(treeContributor)`：接管前处理模型树；
   - `MechCommon::registerModelStreamParticipant(new MotionStreamParticipant())`：接管 `.mxcae` / `.mxses` / 模型复制的数据流读写；
   - `MechCommon::registerPanelUneditCallback([](bool clearPicked){ MotionPanelHub::instance()->uneditAll(clearPicked); })`：当底座 `mInfoWindow::unEditInfoWindow` 被触发时联动复位全部多体面板与视口临时渲染。

### 2.2 Ribbon 定制与隐式有限元残留清理逻辑

在 `MotionWorkbenchModule::onMainWindowCreated` 中按以下顺序重塑菜单栏：

1. **软件标题锁定**：将 `mAppConfiguration` 单例产品名与 `mainWindow->windowTitle()` 同步设为 `MxSim.Motion V1.0`，并连接 `windowTitleChanged` 信号防止底座后续流程覆盖标题。
2. **公共页签多体化精简**：
   - `文件` 菜单与 `主页 -> 文件` 组：隐藏有限元专属的 `后处理`、`导入/导出计算模型`、`导入/导出网格模型`，原位插入 `导入运动数据`、`导出运动数据`、`外部模态中性文件 (*.mnf)` 与 `特征载荷工况`；
   - `主页 -> 创建` 组：隐藏 `分析 / 集合 / 优化`，保留通用的 `单位 / 剖面`；
   - `显示` 页签：隐藏 `实体化 / 编号 / 自由节点` 有限元分组，重排分组右侧分隔线；
   - `选择` 页签：隐藏 `网格` 分组及 `转换` 组内的节点/单元转换按钮，仅保留纯 CAD 几何与部件拾取工具。
3. **16 个多体与行业规划页签构建**：
   - 使用 `addBtn(..., enabled = true)` 注册已实现功能的按钮并绑定 `MotionPanelHub` 或 `MotionSolverController` 回调；
   - 使用 `addPlannedBtn` / `addPlannedGroup`（内部设 `enabled = false` 并追加至 `m_plannedDisabledButtons` 列表）注册路线图规划按钮与页签（如 `航空`、`车辆`、`机器人`、`振动耐久`、`设计分析`、`自动化` 等）。
4. **规划功能显隐状态机 `applyPlannedFeatureVisibility(bool hideDisabled)`**：
   - 遍历 `m_plannedDisabledButtons` 切换 `setVisible(!hideDisabled)`；
   - 遍历所有受管页签下的 `mGroupWidget`：若组内存在至少一个可见按钮则显示该组并重算布局，否则整组隐藏；自动消除每页最后一个可见组的末尾分隔竖线；
   - 若某个页签下可见分组数为 `0`（如纯规划行业页签及耦合副归口后的 `传动` 页签），则将其从 `IRibbonHost::setPreResidentTabNames` 常驻页签列表中剔除，实现从 **20 个规划页签** 到 **13 个纯可用页签** 的无闪烁即时切换；同时遵循**单一主入口去重原则**（`自动柔性体 / 导入 MNF… / 模态检查器` 唯一归属 `柔性体` 页，`齿轮副 / 齿轮齿条副` 唯一归属 `运动副与约束` 页）。
5. **隐式页签防误切拦截器**：监听 `mMechGlobalSignals::switchMenuBarWindow`，当底座内部因几何导入或视口激活尝试切换到已屏蔽的隐式页签（`模型 / 网格 / 材料 / 属性 / 相互作用 / 分析工况 / 载荷 / 边界`）时，自动拦截并恢复至最近一次合法的多体页签，同时调用 `alignContextToActiveViewport()` 防止误入空后处理模式。

---

## 3. 单根模型树控制与原位增量更新逻辑

### 3.1 单根树形态收口逻辑 `enforceSingleRootMotionTree`

底座 `mTreeModel` 默认创建名为 `模型-N` 的根节点及 `材料 / 截面属性 / 坐标系 / 相互作用 / 网格划分 / 载荷 / 边界 / 全局参数设置` 等隐式结构分组。`MotionTreeContributor` 通过三步将其收敛为纯净多体单根树：

1. **分组注入（`customizeModelGroupItems`）**：紧随第 0 项 `部件`（`ModelParentItem`）之后插入 12 个常驻多体分组与 `求解方案` 分组。
2. **根名重写与隐式组隐藏（`enforceSingleRootMotionTree` + `hideAllImplicitGroups`）**：
   - 将 `ModelRootItem` 显示名称由 `模型-N` 规范化为 **`多体动力学-N`**，替换多体根图标；
   - 对根下除 `部件`（`ModelParentItem`）和受管多体/机电液分组以外的所有底座默认分组设置 `Roles::HiddenRole = true`，并通过监听 `mTreeProxyModel::layoutAboutToBeChanged` 确保搜索过滤刷新时隐式分组永不意外露出。
3. **按需机电液一级分组**：9 类机电液集合（`alwaysShow = false`）仅在其集合非空时动态挂载至 `求解方案` 之前，保持纯机械多体工程的模型树高度清爽。

### 3.2 自定义树节点本地类型编码表

为保证零修改公共枚举库，`MotionExtensionPlugin.cpp` 内部定义了 >= `20000` 的扩展节点类型段：

| 编码值 | 常量名 | 对应集合 / 含义 |
| :---: | :--- | :--- |
| `20002` | `ExtTree_MnfFlexChild` | `importedMnfBodies`（挂于 `柔性体` 分组下） |
| `20003 / 20004` | `ExtTree_BodyDriveParent / Child` | `bodyDrives`（统一挂于 `驱动` 分组下） |
| `20005 / 20006` | `ExtTree_SoftStopChild / TensionCableChild` | `softStops`、`tensionCables`（统一挂于 `力元` 分组下） |
| `20007..20024` | `ExtTree_HydCylinderParent..ExtTree_EmaChild` | 9 类机电液元件父节点与子节点 |
| `20028` | `ExtTree_NativeExportChild` | 求解方案结果下的 `载荷与工况导出` 叶子节点 |

### 3.3 原位增量同步逻辑（防止参数面板白屏的核心不变量）

> **关键设计教训与不变量**：  
> 在 `QTreeView` 中，如果对父节点调用全量 `removeRows` 再重建子节点，Qt 的 `QItemSelectionModel` 会在删除当前选中行时发出选区变更信号，进而触发 `mTreeView` 调用 `mInfoWindow::unEditInfoWindow()` **把正在编辑的参数面板直接清空为白屏**！

因此，所有多体实体的创建与属性更新信号（`createUpdateMotion*Sig(bool isCreate, int id)` 及 `createUpdateExtendedEntitySig`）**严禁调用全量刷新 `queueSubtreeRefresh()`**，而是统一走 **`syncSingleEntityTreeItem`** 原位增量算法：

1. 若目标子节点已存在于分组父节点下（例如用户在旋转副面板下拉框选择了第一个运动体，发出 `isCreate = false` 更新信号）：**仅原位修改该 `mTreeItem` 的名称与图标并发送 `dataChanged`**，绝不移除节点、绝不触碰树选区、绝不打断当前参数面板！
2. 若目标子节点尚不存在（新建实体 `isCreate = true`）：仅通过 `beginInsertRows / endInsertRows` 在对应分组末尾追加该单个节点并自动展开父分组。
3. 全量 `populateModelTree` 仅在打开工程文件、导入 JSON、删除实体或清空模型时调用。

### 3.4 多模型树视口对齐与复制/删除级联引用清理不变量

1. **跨模型树点击与右键自动对齐视口**：在同进程存在 `多体动力学-1`、`多体动力学-2` 等多个模型时，用户点击非当前激活模型的树节点或调出右键菜单时，`handleSingleClick` 与 `buildContextMenu` 首先向上追溯所属 `ModelRootItem` 的 `modelId`，若与 `getCVM` 不一致则立即调用 `mViewportModelManager::setCurrentViewportByID(modelId)` 切换活动视口，杜绝跨模型读写错位。
2. **复制实体防冲突规则（`copyTreeEntity`）**：
   - 复制 `运动体` 时：深拷贝质量/惯量/初速度属性，但**清空几何部件独占绑定**（遵循单个 CAD 部件最多归属一个刚体的物理不变量）；
   - 复制 `自动柔性体` 或 `外部 MNF 柔性体` 时：清空副本的 `targetBodyId` 与关节绑定，防止两个柔性体同时替换同一个刚体；
   - 所有扩展集合副本统一经 `uniqueExtendedCopyName` 生成无重名递增后缀。
3. **删除实体级联清理（`deleteTreeEntities` + `cleanDanglingExtendedReferences`）**：删除刚体、运动副、驱动、传感器、控制输入或液压节点/电源/逆变器时，同步扫描并重置 `MotionRelationMap`、`mMotionDistanceSensor`（`pointA.bodyId` / `pointB.bodyId`）以及 `extDoc` 各扩展集合中的关联外键为 `-1`，防止悬空 ID 进入求解器。

---

## 4. 双轨数据仓库与多格式无损序列化逻辑

### 4.1 双轨数据模型（`MotionModelRecord`）设计动机

`MotionModelStore::instance().ensure(modelID)` 为每个模型维护一份独立的 `MotionModelRecord`，采用“**强类型 C++ Manager + 原生 JSON 文档**”双轨同步架构：

- **轨道 A（17 个 `MechMotionData::mMotion*Manager` + `MotionRelationMap`）**：直接服务于 25 个原有 C++ 交互面板，保留毫秒级内存指针读写与编译期类型安全；通过 `MotionModelProxy`（`mxMotionModel(modelData)`）透明代理 `getManager<T>()` 与 `getMapRelationManager()`，使原有面板代码无需依赖底座 `mModelData` 内部结构。
- **轨道 B（`MotionOcc::NativeMotionDocument extDoc` + `jsonBaseline`）**：直接服务于新求解内核 `NativeMotionSolver`、Schema 扩展面板与机电液回路原理图，保存完整的 `.motion.json` 根节点及 `bodyPartBindings`（`motionBodyId -> QVector<partId>`）。

### 4.2 `MotionJsonBridge` 双向同步机制

- **C++ -> JSON（`syncRecordToDocument(modelData, rec)`）**：每当任意强类型面板发出 `createUpdateMotion*Sig` 信号时自动触发。以 `rec.jsonBaseline` 为底板（确保外部 JSON 导入的高级扩展字段与机电液集合绝不丢失），将 17 个 C++ Manager 的最新属性值与 `MotionRelationMap` 引用关系覆写回 `rec.extDoc.root`，同时同步 `rec.extDoc.bodyPartBindings`。
- **JSON -> C++（`syncDocumentToRecord(modelData, rec)`）**：在打开 `.mxcae`、导入 `.motion.json` 或在扩展面板修改共享字段后触发，清空并按原始实体 `id` 重建全部 C++ Manager 实例与映射关系，保证模型树、原有面板与求解器看到的始终是同一份精确一致的数据。

### 4.3 文件持久化与几何自动配准逻辑

1. **`.mxcae` / `.mxses` 工程流（`MotionStreamParticipant`）**：
   - 保存时：若 `rec.hasAnyData() == false`，返回空 `QByteArray`（宿主写入 `0` 字节长度头，与纯结构版 `.mxcae` 字节级 100% 兼容）；否则通过 `QDataStream` 写入魔数头、版本号、压缩后的 `extDoc.root` JSON、`bodyPartBindings` 映射表及 `embeddedAssets`（内嵌 MNF 等二进制资产）。
2. **`*.motion.json` 导入几何整包同步、自适应视图与多模型精确绑定逻辑**：
   - **整包同步导入与立即 `FitView`（`MotionPanelHub::importMotionJsonInteractive`）**：若导入时当前模型尚无 CAD 部件，自动查找 `geometryExchange.stepFile`、`generatorNotes.geometryBinding.stepFile` 或同级/上级目录下的配套 `.step/.stp` 文件，调用底座 `GeoManager::importGeoFileSync(..., autoDisplay=true)` 一次性批量构建 `MeshEntity` 与部件树（避免逐部件 `registerCreatedPart` 引起的 $O(N^2)$ 刷新开销），并在导入完成后立即执行 `SetRotateCenterToModelCenter() -> FitView() -> immediateToTargetState()` 使三维视口自动居中适配模型；
   - **四级防错位部件绑定算法（`MotionJsonBridge::loadDocumentIntoRecord`）**：
     1. 先通过 `geoEngine->geoCalculate().getAllGeoIDByPart(pid, 2/3)` 过滤无几何面/体的空 STEP 装配容器根节点（如 `"MxMotion Assembly"`），仅保留真实实体零件参与映射；
     2. **优先级 1**：按 `geoEntityNames` 显式零件名精确/规范化匹配（天然免疫旧 XCAF 节点编号偏移与多模型全局 `PartID` 递增偏移）；
     3. **优先级 2**：按 `geometryExchange.bindings` + `geometryExchange.parts`（`occurrence` STEP 原始实例标识优先于重命名显示名）映射，严禁在存在交换表时盲目直接信任原始数字 `partId`；
     4. **优先级 3**：对中小型装配体（`<=128` 零件）的单部件非自定义质心运动体，惰性调用 `calcCalculatePartMass` 校验实测几何质心与运动体 `centerOfMass` 的空间距离（`0.5 mm` 容差内精确锁定实测部件），彻底消除重命名错位或同进程多模型下的部件串绑。

---

## 5. 参数面板调度中枢与动态引擎能力注入逻辑

### 5.1 `MotionPanelHub` 挂载与复位不变量

`MotionPanelHub`（`UI/MotionPanelHub.cpp`）以 `std::unique_ptr` 惰性持有全部 28 类面板实例，严格执行以下三条生命周期规则：

1. **挂载先于初始化（`mountPanel` -> `new*/edit*`）**：所有 `openNew*` 与 `openEdit*` 入口必须：
   - 第一步：调用 `panelHostRef()->unEditInfoWindow()` 复位上一个活动面板；
   - 第二步：**先调用 `mountPanel(p)`** 将目标面板挂入 `mInfoWindow`；
   - 第三步：对持久数据面板依次调用 `p->new*Panel()` -> **`p->edit*Panel(newId)`** -> **`appendMotionEngineExtensions(p, col, newId)`**（确保首次新建进入面板时下拉候选、默认类型布局、三维拾取器与引擎扩展分组一次性完整就绪，与从模型树二次进入 100% 等价）；对草稿型面板（`mMotionAutoFlexPanel`）仅初始化空白草稿，待用户点击 `确定` 生成数据后落库，若点击 `取消` 或中途切换面板则零残留退出。
2. **析构前解绑父指针**：由于面板被挂入 `mInfoWindow` 后其 `QWidget::parentWidget()` 归属停靠窗，`MotionPanelHub::~MotionPanelHub()` 在 `unique_ptr` 释放前统一将所有面板 `setParent(nullptr)`，彻底杜绝退出软件时的双重释放崩溃。
3. **删除前通知面板解绑裸指针与多模型复位（`notifyEntityAboutToBeDestroyed` + `currentViewportChanged`）**：模型树删除任意实体（含删除求解方案连带复位曲线/载荷导出面板并清空 `mCurveWindow`）或切换活动模型视口时，主动复位面板裸指针并同步切换二维回路原理图归属模型 `m_schematicModelId`。

### 5.2 动态引擎能力注入（`appendMotionEngineExtensions`）

位于 `UI/MotionExtendedPanels.cpp`。每当 `MotionPanelHub` 打开原有面板进入持久实体编辑态后，立即调用 `appendMotionEngineExtensions(panel, collection, id)`，在该面板的垂直布局末尾（若面板底部存在 `mxAutoFlexActionRow` 操作行则自动插于按钮行上方）动态创建或刷新与原界面风格完全一致的折叠参数组（`engineExtBox`），直连 `rec.extDoc` 读写最新 `MotionEngine` 扩展字段，例如：
- 为 `joints` 面板注入粘性摩擦与位置约束投影权重；
- 为 `drives` 面板开放 `Force / Torque` 控制模式下的额定输出、功率限制与空载速度执行器特性包络；
- 为 `couplings` 齿轮副注入螺旋角、法向压力角与啮合相位保持；
- 为 `springs` 注入支持 `Ctrl+C/V` 与 CSV 读写的非线性刚度查表编辑器；
- 为 `contacts` 注入解析球/盒碰撞几何代理参数；
- `autoFlexBodies` 支持独立接口和共用参考体两种模态边界。模态检查和动力学复用同一份结构输入。
- 为 `scenarios` 注入动力学前初始静载液压腔压平衡与广义 $\alpha$ / 柔体积分器参数。

### 5.3 参数面板提交范式与 `MxSimMechanical` UI 规范不变量

1. **两类面板提交范式严格区分**：
   - **持久实体与全局属性面板**（12 类核心实体面板、`MotionExtendedEntityPanel` 管理的 `bodyDrives / softStops / tensionCables / importedMnfBodies` 与全部机电液元件、`MotionHydraulicFluidPanel` 油液设置）：**严禁放置“保存/确定/取消”按钮**，所有控件信号即时写回并触发 `syncSingleEntityTreeItem`；
   - **一次性生成 / 网格重算面板**：仅 `mMotionBodyBatchPanel`（一次性批量生成器）与 `mMotionAutoFlexPanel`（网格剖分与模态计算）保留统一的 **`确定` / `取消`** 按钮（严禁混用“保存”文案），点击后统一经 `panelHostRef()->unEditInfoWindow()` 收起面板。
2. **外边距、三线对齐与防横向溢出规范**：
   - 所有多体面板顶层 `QVBoxLayout(this)` 保持宿主标准外边距（与 `mMotionJointPanel` 完全一致，禁止私设 `(0,0,0,0)` 或 `(12,12,12,12)`）；
   - `FoldSection::addRow` 左侧标签一律采用 `PanelLabel`（固定 `UiMetrics::labelWidth()` 7 汉字列宽，禁止裸 `new QLabel` 破坏对齐线），物理量单位一律置入 `mCalcLineEdit::setUnit(...)` 右侧单位槽（并经 `evalMotionCalcOrDefault` 支持公式求值），`QSpinBox / QDoubleSpinBox` 一律设置 `NoButtons`；
   - 停靠栏内嵌复合控件（如 `mMotionExprBuilderWidget` 2×4 运算符网格、`attachMotionTwoColumnTableTools` 双行自适应表格按钮组与 `QHeaderView::Stretch` 列宽）最小宽度严格控制在 `< 240 px`，确保窄参数停靠栏内右侧边框与单位槽 100% 完整可见、零横向截断。
3. **弹窗与主题色板统一**：
   - 全部模态/非模态对话框与消息框统一继承或调用 `MechMainWindow::mFramelessDialog` 与 `MechMainWindow::mFramelessMessageBox`；
   - 全部自定义样式表统一通过 `MxFunctions::UiPalette` 语义色接口（`actionHex / surfaceHex / panelHex / borderHex / textHex / labelHex / errorHex / successHex`）动态取色，严禁硬编码十六进制色值。

---

## 6. 三维视口整面高亮与现代符号渲染桥接逻辑

本章记录多体工作台与新底座 `MxRenderLib`（OpenGL 3.3 Core Profile `IRenderCapabilities` 架构）对接的完整图形渲染逻辑。

### 6.1 运动体三维几何部件整面高亮逻辑（`mMotionBodyPanel.cpp`）

新底座渲染层将拓扑拾取集状态与 GPU 高亮图元提交拆分为两步。在 `mMotionBodyPanel` 中：

1. **编辑态初始化顺序**：在 `editMotionBodyPanel` 中，**必须先执行 `activateFirstVisiblePointPicker({ m_cmPicker })`**（当质心处于“由几何体自动计算”隐藏态时，该函数内部会调用 `ClearPreWidgetGeoPick` 清理残留点拾取状态），**随后再执行 `highlightPart(id)`**，防止部件选择集被隐藏拾取器误清。
2. **整面特征高亮提交**：在 `highlightPart`、`unHighlightPart`、`slot_finishedPick` 与 `renderPartTempHighlight` 中，除了调用 `addPreWidgetSelectPartID` + `UpdatePreWidgetHighlight` 外，显式调用：
   - `HighlightController::updateHighlightGeoModel(selectPartId, mxr::HighStyle::PartALLFeatures)`
   - `HighlightController::updateHighlightMeshData(selectPartId, mxr::HighStyle::PartALLFeatures)`
   确保 CAD 实体所有边、面三角网格整面呈亮橙色高亮，同时通过 `CommonShapeRender::appendPoint("massPoint", ...)` 绘制质心圆点。

### 6.2 双体红/蓝对比高亮与总复位清理

- `mMotionJointPanel`、`mMotionSpringPanel`、`mMotionVectorForcePanel` 等双体面板使用命名额外高亮层（如 `"red"` / `"blue"`）调用 `HighlightController::addExtraPreGeoHighLightRender` 与 `addExtraPreMeshHighLightRender` 区分动作体与基本体。
- 当用户切换树节点（如点击父节点 `运动副`）或关闭面板触发 `MotionPanelHub::uneditAll(clearPicked = true)` 时，统一调用：
  - `deleteExtraPreMeshHighLightRender`
  - `deleteExtraPreMeshFaceHighLightRender`
  - `deleteExtraPreGeoHighLightRender`
  确保离开双体面板后红/蓝部件染色 100% 干净退场。

### 6.3 三维符号世界尺度自适应计算 `computeSceneScale`

位于 `UI/Panels/mMotionJointSymbolHelper.cpp`。由于新底座导入 STEP（`GN_Part`）时 `CCSMRendWidget::getAABBOfView()` 未必包含未划分有限元网格的几何离散包围盒，因此 `computeSceneScale` 按四重回退合并计算世界跨度 `span`：

1. 合并 `rendWidget->getAABBOfView()` 与 `rendWidget->getPartAABB(true)`；
2. 若仍无效，遍历当前模型 `mGeoPartManager` 下全部可见 `GN_Part::getGeoDiscreteData().globalPoints` 精确求并集包围盒；
3. 同时结合 `CameraLogicController::getCameraState()` 反算当前相机视口可见世界宽度（正交投影 `world_per_pixel * min(w, h)`，透视投影 `2 * dist * tan(fov/2)`）；
4. 取模型跨度与相机可见跨度的合理值乘以 **`0.055f`（5.5%）** 作为符号基准尺度 `sceneScale`，保证无论是空场景新建运动副还是百米级飞机起落架装配体，三维符号大小始终清晰匀称。

### 6.4 现代渲染能力通道同步逻辑 `syncVisibleMotionSymbolsToViewport`

#### （1）设计背景
在新底座 `MxRenderLib.dll` 的 OpenGL 3.3 Core Profile 渲染管线中，旧 `mSymbolController` 内部的 `OsgSymbolFx`（`UniversalSymbolFont`）依赖 `osg::Texture2D` 浮点纹理采样实例矩阵，在 Core Profile 下存在纹理不完整退化导致不产生片元；而底座现代能力层控制器 **`mxr::Sketch2DGeometryController`**（`CCSMRendWidget::getSketch2DGeoRender()`，底层基于 `IRenderCapabilities` 的 `LineHandle` 与 `MeshHandle`，且整个宿主底座无其他业务占用）工作稳定且支持前景无遮挡绘制。

#### （2）状态管理与渲染桥接分离架构
我们保留 `mSymbolController` 作为全部多体符号的**唯一业务状态源**（存储符号顶点 `_vexter`、线索引 `_lineIndex`、面索引 `_faceIndex`、颜色与显隐标志 `_showState`），并在 `mMotionJointSymbolHelper::syncVisibleMotionSymbolsToViewport` 中完成向现代渲染通道的幂等同步：

```mermaid
sequenceDiagram
    participant User as 用户交互 (树点击 / 面板编辑 / 动画帧)
    participant Tree as mTreeView / MotionTreeContributor
    participant SC as mSymbolController (状态源)
    participant Sync as syncVisibleMotionSymbolsToViewport
    participant Sketch as Sketch2DGeometryController (GPU 现代管线)

    alt 点击模型树父节点 (如“运动副 / 弹簧 / 力元”)
        User->>Tree: 单击分组父节点
        Tree->>SC: MotionPanelHub::uneditAll(true) 先隐藏旧面板符号与红蓝体高亮
        Tree->>SC: handleSingleClick 批量按需补建缺失的子符号 (ensure*SymbolByData)
        Tree->>SC: setSymbolShow -> collectVisibleSymbols 收集该组全部子符号名设为 _showState=true
        Tree->>Sync: onTreeSelectionUpdated 触发同步
    else 新建/编辑面板或动画回放更新弹簧
        User->>SC: createOrUpdateJoint/Coupling/Spring/VectorSymbol (_showState=true)
        SC->>Sync: 紧随 UpdateAllSymbol() 触发同步
    end

    Sync->>SC: 遍历 getAllSymbols() 筛选 motionJoint_ / motionCoupling_ / motionSpring_ / *Force_ / *Torque_
    Sync->>Sync: 提取所有 _showState == true 的 UniversalSymbolFont 线段对与三角面片并归一化 RGBA 颜色
    Sync->>Sketch: DrawLine(linePoses, lineColors, 2.0f, depth = -1.0f) + DrawFace(facePoses, faceColors)
```

- **`depth = -1.0f` 的作用**：将三维线框符号锁定在前景深度层，使得位于实体零件内部轴心处的旋转副圆柱铰、球铰十字环不会被外层零件表面遮挡，与原版 `_lineDepthState = false` 视觉效果完全一致；
- **全场景闭环覆盖**：当没有任何多体符号处于 `_showState == true` 时，`linePoses` 与 `facePoses` 为空向量，`DrawLine` / `DrawFace` 自动清空 GPU 缓冲，不留任何残影。

---

## 7. 多体、刚柔耦合、机电液求解与结构载荷映射逻辑

### 7.1 主线程快照采样 + 后台无锁求解架构

为保证求解期间三维 CAD 数据线程安全且 UI 响应流畅，`MotionSolverController::startSolve` 采用两阶段流水线：

1. **阶段一（UI 主线程，毫秒级）**：
   - 调用 `syncRecordToDocument` 确保最新参数落盘至 `rec.extDoc`；
   - 调用 `BaseMotionPrepare::buildCadDocumentFromModel` 从底座 `mModelData` 提取所有部件的精确三角化表面网格、BRep 拓扑边/面采样曲线及几何质量属性；
   - 调用 `MotionOcc::prepareNativeMotion` 生成完全独立、不可变的 **`NativeMotionInput`** 快照（内含所有刚体惯量、关节局部标架、接触网格、柔性体网格及机电液拓扑）。
2. **阶段二（后台 `QThread` 工作线程与多模型回写隔离）**：
   - 启动线程前锁定发起求解的 `m_solvingModelId`，进度窗与诊断弹窗统一采用宿主无边框 `mFramelessDialog` / `mFramelessMessageBox`；
   - 调用 `MotionOcc::solveNativeMotion(input, result, error, callbacks)`（底层驱动 `motionengine.dll` 与 `MotionEngine_modal.dll`），通过原子变量 `m_progress` / `m_cancelRequested` 刷新进度弹窗并支持随时安全取消；
   - 求解完成后切回主线程，严格按 `m_solvingModelId`（经 `mViewportModelManager::getViewportByID`）定位原发起模型的 `MotionModelRecord` 写入 `rec.solvedResults[scenarioId]` 与 `mMotionResultData`（即使求解期间用户切换到其他多模型视口也绝不串写结果），并在模型树该求解方案下增量挂载 `动画回放`、`结果曲线`、`载荷与工况导出` 三个结果节点。

### 7.2 刚柔耦合双路径实现逻辑

求解方案扩展字段 `mnfIntegratorType` 和 `mnfMaxInternalStep` 分别保存柔体积分器与内部步长上限（秒），同时随运动 JSON 和二进制工程保存。结果采样间隔由 `stepSize` 决定。HHT 缺省上限为 0.002 s，Radau IIA 五阶缺省上限为 0.000016 s。用户已填写的上限对所选积分器有效。

独立接口自动缩减和导入 MNF 的小步长 HHT 可在相邻子步复用完整数值力切线。这个分支用于具有标准双边运动副的机械系统。每步重新计算质量、约束雅可比、残差和 QR 分解。步长改变、收敛变慢、力切线间隔达到 0.5 ms 或达到 128 个子步时重新计算力切线。HHT 预测和校正均使用同一组 Newmark 运动学关系。

显式选择 `RADAU_IIA5` 时，独立接口自动柔性体与导入 MNF 共用三阶段五阶 Radau IIA。三个配点联立求解刚体加速度、模态加速度和双边约束反力，各级分别核对动力学残差、位置约束和修正量。局部转角过大或非线性迭代未收敛时，恢复试算前状态并减半内部步长。该实现使用稠密列主元 QR，工作矩阵估算上限为 64 MiB。含接触、单边限位、控制器或机电液状态的工况沿用原有积分器。F69 核验面板切换、步长及积分器的 JSON 和二进制工程持久化。

自动柔性体求解和对应的 MNF 导出应从同一份物理节点、四面体及附着组生成输入。单个共用刚性参考与两个独立销孔表示不同的运动边界，验证时分别记录每个销孔的节点组。

1. **路径 A：内置自动柔性体（`Engine/NativeMotionFlex.cpp` + `BaseMotionPrepare.cpp` + `NativeMotionSolver.cpp` + `mMotionFlexBridge.cpp`）**
   - 对目标部件几何生成协调四面体有限元网格（先按 `deleteElementByGeoSolid` 清理目标实体旧面/边/体单元，通过 `STANDRAD_MESHING` + `setPreMeshSize(3, elementSize)` + `TET_MESH` 精确响应用户单元尺寸设置；多次重剖时按单元最大 ID `maxEid` 精选最新连通分量并重紧凑节点索引；后台生成的 `MeshPart` 默认置隐藏掩码，预览时同步隐藏 `GeoPart` 与 `MeshPart` 彻底消除同深度 Z-fighting 闪烁；`mMotionFlexBridge::previewFlexBodyMesh` 与 `NativeMotionFlex::buildNativeFlex` 均按四面体第 4 个内部节点严格校验外法向绕序 `(pb - pa) x (pc - pa) · (pa - popp) > 0`，并统一通过 `mFlexBodyRender::appendFlexBodyValue`（`CFDMeshFace_Cap` 标准 Phong 相机头灯着色器 + `PolygonOffset(1.5)`）渲染，规避旧 `appendFlexBody`（`CommonFaceOrLine_Lit.frag`）未对视线方向光线取反造成的正面发暗与侧面过曝假象；若未改尺寸编辑 JSON 内嵌网格则无损保留原网格）；
   - 根据连接在该体上的运动副铰点自动搜索邻域节点建立多点约束接口集（存在多个空间分离运动副作用点时按最近副点执行 Voronoi 分区归组并保证每组非共线节点完备，避免圆孔周边节点被边连通性误拆为孤立碎片组；对已自动收组的节点片不再重复膨胀影响半径，避免过度锁死跨中单元）；
   - 共用参考体使用 MotionEngine 的固定界面模态综合。对独立接口，求解快照按实体保存的网格、材料、接口分组、阶数和截止频率生成与导出 MNF 相同的缩减输入。结构求解生成模态基和惯量不变量，多体求解和模态检查复用该资产。
   - 两销孔保留各自的接口主节点及约束模态；求解结果仍归属自动柔性体实体。结构模型缓存在本机，工程的可重算输入为结构源数据。缩减失败时反馈错误。历史全阶四面体结果仅用于数值研究。
2. **路径 B：外部 MNF 导出与导入、外表面法向统一、自动互斥接管及全耦合扩展（`mMotionFlexMxExport.cpp` + `NativeMnfPreview.cpp` + `MotionModeInspectorDialog.cpp` + `NativeMotionSolver.cpp`）**
   - **流形半边绕序传播与散度定理外法向统一校正（`NativeMnfPreview::orientSurfaceTrianglesOutward`）**：由于结构求解器写出的 `.mnf` `FACES` 表不保证三角面片顺逆时针绕序一致，而 `MxRenderLib` 的 `CFDMeshFace_Cap.vert` / `CFDMeshFaceTrans_Cap.frag` 直接按顶点叉积 `cross(p1 - p0, p2 - p1)` 计算单面漫反射法向，`makeMnfModePreview` 在读取 MNF 表面拓扑（及 `fallbackSurfaceTriangles`）后对每个流形连通壳执行共享半边 BFS 绕序对齐，再按散度定理有向体积 $6V = \sum p_0 \cdot (p_1 \times p_2) > 0$（开放薄壳回退质心径向通量检验）统一翻转为严格朝外法向；同时 `collectPartTetraMesh` 强制四面体雅可比行列式为正，从源头杜绝预览与云图中的明暗交错棋盘格阴影；
   - 写出 D3T4 时按实际导出精度检查四个节点的有向体积。负向单元交换两个局部节点，保留节点编号、接口组及运动副绑定。退化单元在启动结构求解器前按单元号报错。
   - **U 型叉头按铰点归并接口组与精确主节点对齐（`mMotionFlexBridge.cpp` + `mMotionFlexMxExport.cpp`）**：对已由运动副自动拾取的节点集禁止在 `collectFlexInputs` 中二次叠加 `connectionRadius` 扩张（避免锁死半根连杆），并优先按关联运动副铰点就近归组，使 U 型双耳叉头两侧不连通耳片合并为同一个 RBE2 接口组且唯一主节点精确落于运动副铰点中心（粗网格不足 4 节点时自动补齐近邻节点保证 `D3T4` 6 自由度满秩，杜绝 CMS 奇异产生 `NaN`）；
   - **“点谁就用谁”自动互斥接管与纯 ASCII 内嵌资产解析（`enforceBodyFlexMutualExclusion` + `activateExportedMnfForBody` + `resolveMnfAssetOnDisk`）**：点击 `导出 MNF` 生成 `*_mx.mnf` 后，统一以纯 ASCII 资产键 `mnf_asset_%1.mnf` 写入工程临时资产目录与 `embeddedAssets`，点击属性面板“查看振型 / 调整接口…”时传入空请求路径由 `resolveMnfAssetOnDisk` 自动定位或按需从内存字节流恢复磁盘临时文件，彻底消除工作目录相对路径找不到文件的报错；同时自动启用 MNF 并停用同体 `autoFlexBodies`（点回自动柔性体 `确定` 则自动反向切回）；
   - **免 CAD 纯 MNF 质量惯量恢复（`BaseMotionPrepare::tryReadMnfBodyProperties`）**：当活动运动体未绑定 CAD 部件且未手填惯量时，直接从 MNF `INVAR1 / INVAR2 / INVAR7` 按参考位姿还原精确质量、世界质心与质心惯量张量，支持零几何导入直接建模；
   - **全约束、全载荷、受驱耦合与静力学支持（`Assembly::MnfNodeCatalog` + `ensureMnfHub`）**：① 对未标记 `SELNOD` 接口列或未显式填写 `jointBindings` 的外部 MNF，自动按三维空间距离就近匹配接口/网格节点，并将实际引用的关节、标记点、集中力/力矩、衬套、弹簧与单边绳索/止挡节点按需裁剪装入运行时 `SELNOD / T_MODE / R_MODE`；② 全部 Lock/Mate/Universal 基本运动副（含摩擦、软限位及柔体连柔体）直接绑定模态 Marker 精确装配 `Cq_modal`；对挂载关节驱动、齿轮/齿条/线缆耦合副、机电液作动器及高副的 MNF 节点，按需自动建立微量正则化刚性接口毂 `MNF_HUB` 并以 `FIXED` 模态锁副焊接至 MNF 节点，配合 `EquilibratedMotionQr` 双侧对角平衡缩放稀疏 QR，同时支持瞬态动力学、静力平衡与预载后动力学求解。

### 7.3 动画回放、外部 MNF 节点云图与多模型视口隔离逻辑（`mMotionAnimationPanel.cpp`）

在 `mMotionAnimationPanel::renderCurrentFrame()` 与 `renderFlexBodies()` 中：
1. 使用 `mMotionResultQueryService::locateTime` 二分查找当前播放时刻 $t$ 所在的相邻输出帧区间 `[frame1, frame2]` 及线性插值比例；
2. **刚体位姿更新**：对普通刚体插值计算 $4\times 4$ 世界齐次变换矩阵，转置映射为 `glm::mat4` 后调用 `PreRender::setModelMat(partId, glmMat)` 驱动 GPU 硬件矩阵变换；
3. **柔性体双模态渲染分流与半透明外壳穿透显示**：
   - 被柔性体替换的原始静态刚体部件通过 `hideFlexReplacedParts` 记录原显隐掩码并隐藏，同时将其几何变换矩阵微缩至质心微点 `glm::mat4(1e-6f)`；若检测到模型其余可见部件设置了半透明（`_alpha < 255`），自动调用 `PreRender::setTransparent(true, 1.0f)` 激活几何透明渲染管线；
   - **CMS 约束模态柔性体（`K = m_nInterfaces > 0 && m_nModes > 0`）**：对模态坐标 $q(t)$ 与接口位姿（位置线性插值 + 四元数球面插值 `slerp`）做帧间平滑插值，实时展开顶点位置与模态弹性变形；
   - 默认的 MNF 弹性云图使用绑定接口位姿定义参考，单接口锚定约束端，多接口使用最大跨度的接口连线。动画面板的“柔体局部变形”使用结果中保存的初始和当前柔体浮动位姿，将节点还原到该局部坐标系。相邻输出帧的局部位移向量插值后取模，可与 Adams 的模态弹性位移比较。Base 工作台仅在所有柔性体结果均含有效的 MNF 浮动位姿时提供该项。
   - 独立接口自动缩减与外部 MNF 使用同一浮动位姿和节点场恢复路径。外表面三角形定义参与显示的材料节点，孔心辅助节点排除在色标统计之外。
   - **`[0, 100]` 线性归一化 GPU 值通道与 `SetValuesNoCheck` 精确色标**：动画面板默认选中 **`变形参照: 弹性变形`** 且默认勾选 **`云图色标逐帧自适应`**；CPU 端按逐帧自适应区间 `[frameMin, frameMax]`（或取消勾选时的统一峰值 `[0, fullMax]`）将物理变形标量线性映射至 `[0, 100]` 后送入 `mFlexBodyRender::updateFlexValues`（配合固定值域 `setFlexValueRange(key, 0.0, 100.0)`），彻底规避底层着色器对 `<1e-6` 微小物理值的截断阈值；图例窗口通过 `ZsEngine_NephogramWindow::GetFrameID()` 与 `SetValuesNoCheck` 直接写入 9 档严格线性等差刻度并动态切换科学计数法/定点格式，杜绝微米级变形下出现连续 `0.000E+00` 重复刻度；
4. **多模型视口状态隔离（`m_activeAnimViewport`）**：`mMotionAnimationPanel` 通过 `QPointer<mViewportModel> m_activeAnimViewport` 锁定当前回放所属视口；当用户在 `多体动力学-1` 与 `多体动力学-2` 之间切换模型或退出动画时，始终对原归属视口精确恢复部件掩码、清空 `mFlexBodyRender` 并重置刚体单位矩阵，绝不污染新活动模型；
5. **弹簧动态跟随**：根据当前帧两端运动体的世界变换矩阵实时重算弹簧两端挂点世界坐标，调用 `mMotionSpringPanel::createOrUpdateSpringSymbolByBodyTransforms` -> `syncVisibleMotionSymbolsToViewport` 实时更新视口中的三维弹簧伸缩形态。

---

## 8. 实机自动化回归自测体系（`MotionExeSelfTest`）

源码位于 `MotionExeSelfTest.cpp`，通过命令行 `MxMotion.exe --motion-self-test [输出目录]` 触发：

- **设计原则**：拒绝脱离界面的纯单元测试假阳性——必须在**真实的 `MxMotion.exe` 进程、真实的 `mMechMainWindow` 窗口、真实的 `QTreeView` 代理模型及真实的 OpenGL 帧缓冲**中执行端到端闭环验证。
- **双通道截图校验**：
  - 界面控件布局与面板挂载校验采用 `QWidget::grab()` 保存窗口全图；
  - 三维视口部件高亮、三维符号渲染与刚柔变形动画校验采用 `QOpenGLWidget::grabFramebuffer()` 抓取真实 GPU 帧缓冲，并通过 `countDiffPixels` 定量断言前后帧差异像素数。
- **无头/远程桌面断开环境兼容**：在 Windows 远程桌面断开无硬件 WGL 上下文时，测试脚本临时将 `dist/bin/opengl32sw.dll` 复制为 `opengl32.dll`（配合 `MESA_GL_VERSION_OVERRIDE=3.3`），测试结束后在 `finally` 块中立即删除临时 `opengl32.dll`，确保用户双击启动时始终使用原生硬件独立显卡。
- **当前覆盖的 28 项必过检查**：
  - `[0]` 进程名 `MxMotion.exe`、主窗口软件名 `MxSim.Motion V1.0`、双字体文件齐全、`QtWebEngineProcess.exe` 与 Chromium `resources/` 资源齐全（4 项）；
  - `[1]` 默认 20 个规划页签、航空页分组、开启隐藏禁用功能收敛至 13 个纯可用页签、主页/显示/选择无结构网格残留（4 项）；
  - `[2]` 初始单根 `多体动力学-1` 与 14 分组、新建模型 `多体动力学-2`、清空模型保持单根干净分组（3 项）；
  - `[3]` 12 大类核心参数面板逐一挂载 + 二维机电液原理图打开（1 项）；
  - `[4]` 刚柔四杆算例 JSON 导入导出全实体数量往返一致性（1 项）；
  - `[5]` 刚柔耦合瞬态求解 + 动画回放弹性变形幅值与 OpenGL 帧间像素变化断言（1 项）；
  - `[6]` 自动柔性体面板与真实模态振型检查器阶数断言（1 项）；
  - `[7]` 调用 `MxSim.exe` 真实导出 `*_mx.mnf` 文件字节数断言（1 项）；
  - `[8]` 导入外部 `.mnf`、模态检查器弹窗自动交互完成转动副接口绑定断言（1 项）；
  - `[9]` 手测交互回归：导入 STEP -> 一键建运动体 -> 点击运动体三维部件整面高亮像素差断言 -> 建运动副选第 1/2 运动体面板存活不白屏断言 -> 二次进入运动副子节点三维符号像素差断言 -> 点击“运动副”父节点清除体高亮并保留子运动副三维符号像素差断言（4 项）；
  - `[10]` 大型装配与多模型刚柔耦合回归：五缸星形发动机 `.motion.json` 整包同步导入自适应视图（`FitView`）与第 3 缸副连杆部件精确映射断言 -> 全机 0.9 透明度与不透明下外部 MNF 柔性连杆彩虹云图真实像素渲染断言 -> 同进程新建多模型导入闭环四杆（避免空装配根节点与全局 `PartID` 偏移错绑）并在 `0.084 s` 核验刚体隐藏与右摇杆正常运动断言（3 项）；
  - `[11]` UI/UX 规范统一与 P0/P1 修复闭环回归：功能区跨页签去重（体定义/求解/传动无重复按钮）断言 -> 持久实体面板无保存/取消按钮且即时入库、关节驱动开放力/力矩控制模式及窄停靠栏宽度零溢出断言 -> 自动柔性体与批量建体统一“确定/取消”且新建自动柔性体取消零空节点残留断言 -> 两列采样表剪贴板批量粘贴与 CSV 工具栏及数学表达式求值断言（4 项）。
- **全功能实机解析对标套件（`MotionFullQaSuite.cpp`，命令行 `--motion-full-qa <outDir>`，共 69 项 `F01`～`F69`）**：
  - 逐一覆盖工作台与文件交换及全节点右键菜单（`F01`～`F05`、`F63`～`F64`）、刚体与标记点（`F06`～`F10`）、全部 11 种基本运动副 + 6 种几何/姿态约束 + 3 种耦合副（`F11`～`F30`）、3 类关节驱动与 5 类运动体驱动及 `250 px` 窄停靠栏自适应核验（`F31`～`F38`、`F68`）、弹簧/衬套/止挡/只拉绳索/6 类集中力与三维默认球地接触弹跳（`F39`～`F44`、`F65`）、7 类传感器与 PID 闭环控制（`F45`～`F46`）、自动柔性体共用参考体/独立接口 CB 缩减/模态检查器/导出与免 CAD 外部 MNF/手工防呆多材质重剖/双柔体（`MNF+CB`）混合联算与内嵌资产恢复（`F47`～`F50`、`F61`～`F62`、`F66`～`F67`）、液压回路/伺服电机/EHA/EMA/二维原理图（`F51`～`F53`）、静力预载/雅可比诊断/云图曲线/BDF 与结构工况闭环及 MNF 内部步长控制（`F54`～`F58`、`F69`）以及两级太阳翼折展板与五缸星形发动机综合算例（`F59`～`F60`），自动生成 `qa_results.json`、`qa_summary.md` 及各模块实机截图。

---

## 9. 后续功能修改与新增开发规范（维护必读）

### 9.1 将现有“灰显规划按钮”启用为真实功能的标准步骤

当后续迭代需要实现某个当前灰显的规划按钮（例如启用 `运动副与约束 -> 耦合副 -> 凸轮副` 或 `航空 -> 起落架 -> 起落架模板`）时：

1. **替换按钮注册方式**：在 `MotionExtensionPlugin.cpp` 的 `onMainWindowCreated` 中，将该按钮从 `addPlannedBtn(...)`（或 `addPlannedGroup(...)`）改为 `addBtn(grp, text, iconRel, callback, row, col, large, /*enabled=*/true)`。改完后，该按钮将自动脱离 `m_plannedDisabledButtons` 禁用列表，在“隐藏禁用规划功能”模式下也会自动保留显示！
2. **接入面板与存储**：
   - 若属于新增 JSON 集合（如 `camCouplers`），在 `MotionExtendedPanels.cpp` 的 `createDefaultExtendedEntity` 与 `MotionExtendedEntityPanel::rebuildEditor` 中定义默认字段与表单控件；
   - 在 `MotionExtensionPlugin.cpp` 的 `motionGroupSpecs()`、`collectionForChildTreeType()`、`iconForCollectionRow()`、`handleSingleClick()` 中注册模型树分组或子节点映射；
   - 在 `Engine/` 求解准备与 `NativeMotionSolver` 中解析该集合并组装进求解器系统。
3. **补充三维符号（若涉及空间图元）**：
   - 若使用 `UniversalSymbolFont` 构建新的符号名称前缀（例如 `motionCam_%1`），务必将该前缀同步加入：
     1. `mMotionJointSymbolHelper.cpp` 的 `isMotionSymbolName()`；
     2. `MotionPanelHub.cpp` `uneditAll()` 中的符号隐藏前缀列表；
     3. `MotionExtensionPlugin.cpp` 的 `collectVisibleSymbols()` 与父节点 `handleSingleClick()` 懒构建分支；
     并在符号更新后调用 `mMotionJointSymbolHelper::syncVisibleMotionSymbolsToViewport()`。

### 9.2 修改现有多体面板或模型树逻辑的安全守则

1. **严禁破坏 `mountPanel` 时序**：任何打开面板的入口必须先 `mountPanel(panel)` 再调用面板业务初始化函数。
2. **严禁在属性更新信号中全量重建模型树**：参数修改信号（`isCreate == false`）只能走 `syncSingleEntityTreeItem` 原位更新文本/图标，防止丢失树选区清空参数面板。
3. **严禁修改 `RebuildGUI` 底座公共文件**：如确需宿主层新增通用扩展点，须先抽象为与具体学科无关的通用接口（如 `IWorkbenchModule` / `IPreTreeContributor`），不得引入任何 `Motion` 专属类型。
4. **严禁在参数面板内堆砌长段解释性文字**：所有参数面板只保留标准紧凑的 `标签: [控件]` 行与操作按钮，原理说明、算法细节、范围约定与单位说明统一写入对应控件的 `setToolTip(...)`；告警区（`参数告警`）仅在存在实际校验问题时动态显示，通过校验时自动隐藏。

### 9.3 文档与回归测试强制同步清单（Definition of Done）

每次完成多体相关代码修改或新功能开发后，开发者（含 AI 协同开发代理）在交付前**必须逐项核对以下清单**：

- [ ] **更新《操作手册》**（`docs/MxSim_Motion_操作手册.md`）：同步更新对应功能章节的操作步骤、参数单位说明，以及第 12 章《当前可用功能与规划功能对照清单》与顶部版本记录表；
- [ ] **更新《设计手册》**（`docs/MxSim_Motion_设计手册.md`）：同步更新新增/修改的类职责、集合名称、树节点类型编码、渲染/求解数据流说明及顶部版本记录表；
- [ ] **补充自动化自测断言**：在 `MotionExeSelfTest.cpp` 中为新功能或修复的缺陷补充进程内实机断言；
- [ ] **同步发布包与内网包**：将最新编译的 `MxExt_Motion.dll` 及更新后的双手册同步至 `dist/` 与 `内网/MxExt_Motion_*/`，并运行 `MxMotion.exe --motion-self-test` 确认 `fail=0`。
