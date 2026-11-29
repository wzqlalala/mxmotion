# PostWindow 模块说明（AI 修改指引）

> 本文档供后续 AI/开发者修改本模块前快速建立上下文。
> **硬性要求：① 每次对本模块的修改合入前，必须在当月日志卷 src/PostWindow/PostWindow-log/YYYY-MM.md 文末表格追加一行条目；**
> **② 每次开发/修改后必须执行回归测试（ctest 全 PASS + 隔离守卫；布局类改动另跑
> layout-repro 复现回归），并持续完善回归测试用例（见 §5）。**
> 最后更新：2026-11-26

> **设计原型基准（最新）**：`F:\htx\需求文档\后处理重构\前后处理与界面规范-V1.3-开发交接-20261112-230605\前后处理与界面规范-V1.3-开发交接-20261112-230605`
> （V1.3，2026-11-12 23:06 修订）。原型载体=`001_前后处理原型\V1.3\前处理原型-V1.3.html`，
> 其中后处理界面为三层内嵌（`window.CAEUnifiedPostDocument` → `CAEViewportBusinessSources.post`，
> 解码脚本 `Auto_Postpage_personal	ools\decode_v12_post.py`）；本轮对照差异表与实施记录见
> `doc/后处理V1.3原型对照差异表-20261113.md`。原型目录有新版本时更新本条路径。

---

## 1. 模块定位

PostWindow 是 MxSim.Mechanical 的**后处理 UI 模块**（独立 DLL：`PostWindowd.dll`），
承载全部后处理参数面板、后处理树窗口、后处理 Ribbon 菜单页。

它由 `src/MainWindow` 分批迁移析出（2026-09，见 §7 迁移史），与 PostCurve（曲线）、
PostCommon/PostIOFile（后处理数据/IO）平级。

## 2. 依赖方向（不可违反的不变量）

```
PostWindow ──► GUIFoundation ──► Common(MechCommon) ──► Basic(RebuildFunctions等)
    │
    └──► PreData / IOFile / PostCommon / PostIOFile / PostCurve
```

**PostWindow 不得依赖 MainWindow**（无链接、无 include）。这是 2026-09 断链工程
（批次 A~E）的成果，由守卫脚本把门：

```bash
bash scripts/check_postwindow_isolation.sh   # 提交前必须 PASS
```

守卫检查两件事：① `src/PostWindow/*` 不得 include 任何 `src/MainWindow/*.h`；
② `src/PostWindow/CMakeLists.txt` 不得出现 `${CurrentModel}MainWindow`/`MechMainWindow`/`../MainWindow`。

### 与 MainWindow 交互只允许三种通道

| 通道 | 位置 | 用途 |
|------|------|------|
| **全局信号总线** | `src/Common/mMechGlobalSignals.h` | 菜单动作/树入口/主窗事件（PostWindow 为接收端，如 clickAni*Sig、clickCreateNoteSig、requestUneditPostPanelsSig；2026-10 起新增接收 create3DResultSig/clickPostNoteSig/removePostModelTreeSig/solveFinishedSig，见 §2.1） |
| **IPanelHost 接口** | `src/Common/mPanelHostProvider.h` | hub 调度面板经 `MechCommon::panelHostRef()->setMainWidget/unEditInfoWindow`（mInfoWindow 实现并注册） |
| **Common 提供者** | `mPostDockProvider.h` / `mCenterWindowProvider.h` | 树 dock/video dock/NVH工具集 dock 注册（`nvhToolSetDockProvider` 面板自注册+主窗经提供者间接获取；原 browserTreeModelProvider 共享树模型转交通道已随树独立废止） |

新增 MainWindow→PostWindow 调用时：MainWindow 侧只 emit 总线信号，接收端写在本模块；
需要取 MainWindow 对象时一律走 provider/接口，**禁止直接 include 其头文件**。

### 2.1 后处理树独立后的信号承接（2026-10）

后处理树数据模型已独立为本模块的 `mPostTreeModel`（不再共享前处理树实例），以下信号
原先接在前处理树 mTreeView 上（借共享模型写后处理子树），现全部由 `mPostTreeView` 承接：

| 信号 | 承接槽 | 说明 |
|------|--------|------|
| `create3DResultSig` | `updateResultTree` | 云图节点创建（按本树选中上下文） |
| `clickPostNoteSig` | `slot_createNote` | 注释节点创建（休眠路径保留语义） |
| `removePostModelTreeSig(int)` | `slot_removePostModelTree` | 前处理侧（视图树）删除后处理模型时请求移除本树根 |
| `solveFinishedSig(QStringList)` | `mPostBrowserWindow::openPostResultFiles` | **计算完成跳转后处理接口**：求解接入方 emit 携结果文件路径即自动建模型/树/视口并导入（Ribbon/dock 经视口激活联动自动切换） |
| `requestShowPostResultSig(QString, QStringList)` | `mPostBrowserWindow::slot_showPostResult` | **幂等再次跳转**（服务于无key的求解完成自动跳转）：查结果跳转注册表（键=创建实例的modelDataID十进制串，存后处理模型/入口视口/文件列表/mtime，见 §2.2），命中激活已有云图视口不重复建模型；结果已更新（mtime 变）按原key删旧重建；未命中/失效回退新建+导入并登记新key。删除后处理模型的两个路径（树菜单/视图树经总线）自动清登记并发 `postResultRemovedSig` |
| `postResultRemovedSig(QString)`（本模块**发射**，方向与前几行相反） | 前处理接收 | **实例失效通知**：结果实例（key）被删除/登记作废时发射，前处理作废旧key（入口置灰）。触发边界：模型删除与漂移作废；mtime"删旧重建该key实例"（key保留）不发；进程退出不发 |
| `postResultImportFailedSig(int postModelID)`（本模块 mPost3DResult **发射**） | `mPostSessionCoordinator::onImportFailed`（恢复中跳过条目）+ `mPostBrowserWindow::slot_postImportFailedRollback`（回滚槽） | **异步导入失败通知**（2026-10-23 扩参）：native/mxdb新旧三链解析失败时携**导入启动时捕获的宿主模型ID**发射（失败瞬间当前模型可能已漂移，删库/回滚按捕获ID操作）。回滚槽判据：注册表有登记（=创建漏斗/服务流程新建实例）才回收整个空模型树，无登记（按工况更新/会话恢复补导）维持只删库 |
| `postResultCreateFailedSig(QString)`（本模块**发射**，2026-10-23 新增） | 前处理接收 | **实例创建失败通知（key级）**：异步导入失败回滚整模型时，对注册表作废的每个key发射（先于 `postResultRemovedSig`）。与 Removed 的语义区分：CreateFailed="该实例异步导入失败"（提示"结果导入失败"）、Removed="实例已被删除"（置灰入口）；两信号相伴到达，收到任一即作废key |
| `clickPostModelColorSig(int)`（MainWindow 发射，2026-11-23 新增） | `mPostDisplayMenuFunction::slot_setModelColorMode`（构造接线） | **模型颜色渲染模式切换**：视图工具栏"模型颜色"下拉（按部件0/按材料1/按属性2，值域=mPostGUIData::_modelColorMode）。写当前后处理模型 guidata；云图着色中仅记录（点"清除渲染"后按新模式显示），未着色立即应用（材料/属性桶取色→`REBUILD_PostRender::setPartColorOverride` 会话级下发→ColorAllPartOperate 重传+ShowSolidColor）；无材料部件（名空或"default"占位）置灰 |
| `postModelColorChangedSig(int)`（本模块**发射**，2026-11-23 新增） | MainWindow（mCenterMainWindow 回同步菜单勾选） | **模式变更通知**：模式落定（点击应用）与视口切换回读（mPostDisplayMenuFunction 构造内连 currentViewportChanged，非后处理视口不发——按钮已被 MainWindow 侧置灰）两路发射 |

### 2.2 对外服务接口 IPostResultService（2026-10）

前处理创建/跳转后处理实例的同步调用契约（跨模块通道的具体化：PostCommon 接口头 + 全局引用）。
契约头 `src/PostCommon/mPostResultServiceProvider.h`（namespace PostCommon），实现与自注册在本模块
`mPostBrowserWindow`（构造时 `PostCommon::postResultServiceRef() = this`，单例进程级存活无需反注册）。
设计文档：docs/superpowers/plans/2026-10-10-post-result-service-interface-plan.md；
**前处理侧使用说明（接入教程）：doc/post-result-service-usage.md**。

- `createPostResult(paths, options, syncErrorDetail=nullptr) → key`：经创建漏斗 `createAndRegisterResult`（手动打开/
  solveFinishedSig/接口三路共用）落地，返回**创建实例的 modelDataID 十进制串**（创建后冻结；
  唯一/永不复用由模型数据ID静态计数器保证，换ID路径已被 clearViewportModel 后处理守卫封死
  ——后处理模型清空=删除重导；同一文件多次导入各自独立实例；进程内有效不持久化；调用方只
  保存/透传，不得解析后调视口/模型API——服务方保留将来更换铸造源的权利）。
  `options.activateNow=false` 创建后切回原视口；失败返回空串。
  `options.modelFilePath`（2026-10-22 增）为 op2 显式伴随网格（.bdf/.nas，需拍平无 INCLUDE）：
  透传 filterFiles→importNativeFile，优先级 显式modelFilePath > paths内多选.bdf > 同名自动探测；
  仅对 op2 生效（其余原生格式库不消费伴随网格）。随 PostJumpRecord.modelFilePath 登记，
  mtime"删旧重建该key实例"重放时沿用。`syncErrorDetail` 可选出参在同步失败出口
  （未指定文件/恢复中拒绝/导入分发失败）带出中文原因；**原生格式解析失败是异步的**
  （读取线程内，key 已返回），无法经此出参带出——实例随后被自动回滚、key 作废，
  经 §2.1 的 postResultCreateFailedSig+postResultRemovedSig 双信号通知（见下条）。
- `showPostResult(key) → PostResultError`：四步切换（查表→模型存在性校验→mtime"删旧重建该key
  实例"（key 保留、记录内 postModelID 换绑新模型）→激活入口视口/兜底）。key 失效（模型被删，
  守卫后漂移不可达）返回 `InvalidKey` **报错不自动重建**——重新导入是用户的显式动作。
- 失效通知（后处理→前处理，被动）：注册表条目作废经 `onKeyInvalidated` 回调**单点**发射总线
  `postResultRemovedSig(key)`（模型删除 removeByPostModelID 与漂移作废 invalidateKey 都经回调；
  mtime 重建走 takeByKey 静默取出+原key重登记，不发）。前处理收到后作废旧 key 置灰入口，
  `InvalidKey` 返回值兜"信号未到先点击"的竞态。
- 异步导入失败回滚与 key 级失败通知（2026-10-23）：native/mxdb 新旧三链的解析失败发生在
  `import3DResult` 返回之后（漏斗同步段只等"读取线程已启动"），失败分支按**导入启动时捕获的
  宿主模型ID**删结果库并发 `postResultImportFailedSig(postModelID)`（同时修复导入期间切模型
  删错库的竞态、mxdb 新格式链不发信号致会话恢复 _importing 永不复位卡死的 D-4）。回滚槽
  `slot_postImportFailedRollback` 判注册表：有登记（=漏斗/服务流程新建实例）→ 回收整个空模型
  树并对每个作废 key 先发 `postResultCreateFailedSig(key)` 再发 `postResultRemovedSig(key)`
  （失败语义先到；removeByPostModelID 回调在函数内部触发，槽内临时断开回调静默取出再手动补发，
  契约由 PostResultRegistryTests 锁定）；无登记（=按工况更新/会话恢复等向既有模型补导）→
  不动用户模型维持只删库现状。会话恢复条目的回滚由协调器 onImportFailed 自理（先回滚该条
  新建空模型再推进队列），协调器连接在回滚槽之前、恢复条目无注册表登记故不重复删除。
- 线程契约：仅 UI 线程调用（内部创建/激活窗口部件与视口）。
- **前处理接入范式**（求解记录/结果查看入口落地时照抄；当前 MainWindow/MxMech 侧尚无调用点，
  前处理接入依赖其入口排期）：

```cpp
if (auto* svc = PostCommon::postResultServiceRef())
    key = svc->createPostResult(paths);            //创建拿key并保存
//跳转：
if (PostCommon::postResultServiceRef()->showPostResult(key) == PostCommon::PostResultError::InvalidKey)
    ;   //提示"该结果已失效或被删除"并作废入口；不自动重建，由用户重新导入
//另连接 postResultRemovedSig 主动置灰；服务为空（后处理未注册）时入口置灰或回落文件对话框
```

**新增对外接口的扩展规约**（一能力域一接口，防接口膨胀）：

- 新能力 = 新头文件 `src/PostCommon/mPost<X>ServiceProvider.h`：`I<X>Service` 纯虚类 +
  `POSTCOMMON_EXPORT <x>ServiceRef()` 全局引用（模式仿 IPanelHost / mPostResultServiceProvider）；
- 实现侧在本模块自注册（单例构造时），调用侧判空，双方不互相 include 对方模块头；
- 参数用选项结构体（带默认值）预留扩展，错误用枚举返回（不抛 C++ 异常跨 DLL）；
- 不向已有接口塞方法，不引入通用服务注册中心。

## 3. 目录结构与关键文件

| 文件/组 | 职责 |
|---------|------|
| `mPostTreeModel.h/.cpp` | **后处理树独立数据模型**（2026-10 自 MechPreData::mTreeModel 裁剪析出）：mPostTreeItem + mPostTreeModel，顶层行即后处理模型根；节点身份仍用 mItemKey（视口选中记忆/总线信号零改动）；Roles 沿用 MechPreData::Roles（委托数值一致） |
| `mPostInfoHub.h/.cpp` | **后处理面板集线器**（QObject 单例，堆常驻）：29 个面板的懒创建/编辑调度（ensurePanel 模板）、菜单信号接线（connectMenuSignals，26 条）。Info dock 经 IPanelHost 激活 |
| `mPostBrowserWindow.h/.cpp` | 后处理树窗口：`mPostTreeView`（QTreeView 直继承，源模型=本模块独立 mPostTreeModel 经 mPostTreeProxy 过滤）+ 树右键/双击菜单 + 全局信号接收端；`openPostResultFiles` 为程序化打开结果入口（手动对话框与 solveFinishedSig 共用，经 createAndRegisterResult 漏斗）；**实现 IPostResultService 对外服务**（§2.2，构造时自注册）。UI 面板注释含迁移地图 |
| `mPostResultRegistry.h/.cpp` | **结果跳转注册表**（纯数据类，无 QObject/UI 依赖，无头单测覆盖）：登记/查询/takeByKey（静默取出，mtime重建前收回登记防误发失效信号，原key重登记时 postModelID 换绑新模型）/invalidateKey与removeByPostModelID（经 onKeyInvalidated 回调单点通知失效）。key 由漏斗以 QString::number(modelDataID) 铸造、创建后冻结。契约见 §2.2 |
| `mPostMenuContributor.h/.cpp` | 全部后处理 Ribbon 页构建（云图/NVH曲线等），经 IRibbonHost 接口（Common）注入，由组合根 mAppInitializer 装配 |
| `mPostCloudMenuWidget/mPostAnimationMenuWidget` | 云图页/动画页菜单控件 |
| 面板族（21 组） | 3D结果/动画/生成动画/截屏/视频/高级查询/线性叠加/标量运算/等值面/切面/矢量/流线/集合/注释/爆炸/测量/路径/二维线/箭头/文本/Log，均继承 GUIFoundation 的 mPanelBase |
| 结果创建族（第1批迁入） | mPostCurve/mPostExportWord/mPostParrayMimage/mPostCompVideo/mPostResultPath/面板与传递路径两个贡献量面板（模态贡献量旧链 mPostModeParticipation 已下线 2026-11，见下行） |
| `mPostNVHContributionPanel.h/.cpp` + `mPostNVHContributionModel.h/.cpp` + `mPostNVHDisplayOptions.h` + `mNVHDisplayOptionsDlg`/`mNVHContributorPickDlg` | **NVH 工具集面板族**（dock key "NVHToolSet"，独立窗口页：底部条「函数与曲线」标签组右侧并排分栏，与曲线图表同屏对照；单例）：模态贡献量分析（Nastran PFMODE pch）前端，QTabWidget 三页签（加载结果/结果显示/结果研究）；数据层 ModalContributionModel（pch 聚合+复数分量/部分和/RSS 排序数据函数，无头单测覆盖）；图表产出经 mCurveDocController 落曲线工作台（响应曲线/柱状/极坐标/2D线图/部分和/叠加），beginMacro 组命令+覆盖确认；特定频率红线三联动（applyFrequencyState 漏斗）；显示选项三页签共享 NVHDisplayOptions（对话框白卡家族，极坐标仅 Linear 档，柱状语境显示行置灰留空 2026-11-20）；面板经 `nvhToolSetDockProvider` 自注册（PostWindow 隔离不破，mPostBrowserWindow/mVideoWindow 同模式）；入口唯一=曲线 Ribbon 诊断组-模态贡献量分析按钮（2026-11 结果页旧入口+旧 mPostModeParticipation 链下线，D9 用户确认 BREAKING）：门控=出现层单层（2026-11-16 二次裁定「曲线模式即可点」——「曲线」页为 Curve 工作模式专属页签，可见即可点，无 dock 置灰链；初版「函数与曲线」dock 口径系 key 映射错误，mCurveWindow 实为底部条老绘图面板，当轮撤除）、点击=总线信号→mPostInfoHub::createModalContribution→activateDock("NVHToolSet")；启动默认关+restoreLayout 强制关（唯一出现方式=按钮唤醒）；2026-11-13 参数栏嵌入挂载链已下线（add-nvh-toolset-window-page 2026-11-16 裁定反转回独立窗口页）；图表头四行层级（居中 + 第 2 行加粗放大，「编辑字符」改字后保持）与 Ranked By 英文名口径（投影=Abs of Projected、幅值=Magnitude，2D 线图带 RSS 后缀）见 CurveReadMe §5.18（2026-11-25 调用点核对 + 单测钉字面）；真机判读项见需求袋 modal-contribution-analysis/testing.md §3.5；2D 线图 X 轴列表标注法抽稀（`mPostNVHTickList.h`，约 11 个均匀频点）/2D 图例白底不透明/中间两条 Datum 显式空标签/参与量轴标题字面「Scale=」为 2026-11-26 回归图核对裁定，判读项同在 testing.md §3.5 |
| 支撑件 | ColorBarWidget/mCustomColorBar(+ui)/mAnimationRecordWidget/mPostSlider/mTreeItemUtil/mDraggableInfoLabel/UI_Post*.h |

命名空间统一 `PostWindow`（2026-10由MechMainWindow改名）。外部消费者已迁移完毕（组合根 mAppInitializer 经 `PostWindow::` 限定名引用），末尾兼容shim已移除；外部新代码引用本库类一律 `PostWindow::` 限定或显式using。

## 4. 构建与验证

- CMake：GLOB 扫描，**新增文件后必须重跑 `cmake .`**（构建目录 `bin/`）；
- 构建命令：`cd bin && cmake --build . --config Debug`；
- 全量构建必须 0 error；提交前跑隔离守卫（§2）与 ctest 回归测试全 PASS（§5；
  布局/面板类改动另在 tests/layout-repro 复现程序回归）；
- 运行冒烟：启动 MxMech → 后处理树右键各创建项 → 双击节点编辑 → 云图页过滤/动画播放 →
  曲线树双击编辑 → 主页截屏双钮。

## 5. 回归测试与布局诊断工具（tests/，仅本地保留）

`tests/` 整目录**仅本地保留、不入库**（根 `.gitignore` 忽略 `/tests/`；新克隆/换机没有
此目录，需按 `tests/Tests.md` 重建或自备份恢复）。工具统一登记入口：`tests/Tests.md`。
目录下两类内容用途与运行方式完全不同，不可混用：

### 5.1 ctest 自动化回归测试（tests/PostWindow/）

```bash
cmake --preset conan-default            # 根目录 MxSim_ENABLE_TESTS=ON（默认）启用，OFF 可裁掉测试目标
cmake --build --preset conan-debug      # 构建（含 PostWindowTests 与 PostIOFile 既有测试）
ctest --preset conan-debug              # 运行全部回归测试，必须全 PASS
```

- 首批用例 `tst_mPostTreeModel.cpp`：后处理树数据模型——建树骨架、index/parent 导航、
  键-索引往返、增删节点与模型信号、分组生命周期、data/setData 各角色、图标资源映射、
  空模型/非法参数边界；QCoreApplication 无头运行，不触碰视口/数据管理器单例。
- `tst_mPostResultRegistry.cpp`（独立目标 PostResultRegistryTests）：结果跳转注册表——
  key铸造唯一/永不复用、同路径多实例共存、失效回调触发边界（删除/漂移作废发、
  takeByKey静默取出与原key重登记不发）、按模型ID反查作废只影响匹配记录。
- `tst_mPostCorpusRegistry.cpp`（独立目标 PostCorpusRegistryTests，2026-11-26）：结果语料
  登记表（`mIMxdbFileNewChain` 发放面）——名字解析口径（点名直查、查无不回落、空名解析
  不出当前模型时取键序首条且与导入先后无关、帧表同口径）与模型持有登记（同名多模型全部
  释放才回收并连带帧表与文件名键、会话换代不误删、未登记释放空操作、重复登记幂等）。
  "空名跟随当前模型"的非空分支依赖真实视口，由 §6 第 19 条的脚本走查覆盖。
- `tst_mPostCoordinatePoints.cpp`（PostCoordinatePointTests，2026-11-26）：后处理坐标系定义点
  标记的显示规则（`mPostCoordinatePoints.h` 头内联纯函数）——置位才算定义点（不按坐标
  非零）、基准轴方式只留原点、定义点到局部轴槽/颜色的映射、标记键不撞三轴符号键。
  标记上屏依赖视口，由 ui-shot 走查覆盖（§6 第 20 条）。
- `src/PostIOFile` 既有测试已收编 ctest：Op2ImportTest 自包含直接注册；
  MxdbReaderTest/MxdbThreadVerify 需配置期 `-DMXDB_TEST_SAMPLE_FILE=<样例.mxdb>` 才注册。
- 分层策略：① 数据模型单测（无 GUI 依赖）→ ② IO/导入回归 → ③ 架构守卫
  （check_postwindow_isolation.sh）。窗口级/渲染级用例待接缝成熟再补，
  不强行实例化单例窗口。

### 5.2 布局诊断工具族（tests/layout-repro/，手动）

排查"参数面板被遮挡/右侧裁切/异常滚动条/不自适应"类 GUI 布局问题时使用，
**结论必须由实测数值/像素证据驱动，不凭视觉模型或理论猜测**（背景：2026-10
等值面面板裁切问题视觉判断反复矛盾，最终靠这套工具实测定案）。

| 工具 | 依赖 | 用途 |
|------|------|------|
| `repro_full` | Widgets | 加载软件真实 QSS 复刻参数栏控件树，在 316/300/280/240px 宽度 dump 每层布局实测值（最小宽/实际宽/滚动条范围）并截图 |
| `probe_size` | Widgets | 单控件/单行尺寸探针：实测控件在真实 QSS 下的 minimumSizeHint 与行布局 totalMinimumSize（含压缩策略对照） |
| `scan_edge` | Gui | 截图右缘逐行像素扫描（大量 gap=0/≤3 = 内容贴边或被裁）；dump 模式解剖右缘颜色结构；bottom 模式测垂直裁切 |
| `scan_vbar` | Gui | 滚动条轨道列颜色区段检测：判定右侧竖条是死轨道还是有滑块（能否滚动） |

- 构建：`tests/layout-repro/build_all.bat`（vcvars64 + conan Qt5 直连 cl，
  Qt 包路径写在 bat 内，换机只改 bat）；输出统一落 `out/`（已忽略，不产生脏工作区）。
- 触发场景（面板被遮挡/裁切、A 面板正常 B 不正常、异常滚动条、不自适应）与
  标准排查流程（AI 自动调用指引）、Qt 布局机制备忘（QSS width 对空文字按钮、
  组合框 minHint=最长条目、adjustSize 连宽等实测结论）详见 `tests/layout-repro/README.md`。

### 5.3 回归测试硬性要求

1. **每次开发/修改后必须回归**，合入前满足：
   - `ctest --preset conan-debug` 全 PASS；
   - 隔离守卫 `bash scripts/check_postwindow_isolation.sh` PASS（§2）；
   - 布局/面板类改动：在 layout-repro 复现程序回归——全部宽度段 `hbarMax == -1`
     且各折叠组 `min ≤ panel` 宽，再交用户验证。
2. **持续完善回归测试**：
   - 新增功能：同步补业务逻辑断言用例进 `tests/PostWindow/`（QtTest，无头可跑）；
   - 修 bug：先补能复现该 bug 的用例（红）再修复（绿），用例随修复留存防回归；
   - 布局类问题：复现结论沉淀进 layout-repro（工具或 README 机制备忘），
     同类问题复发时按 README 指引直接调用；
   - 新增诊断工具遵守 `tests/Tests.md` 登记规范（Tests.md / README.md /
     build_all.bat 三处同步登记，缺一不可）。

## 6. 修改注意事项（历史踩坑，务必阅读）

1. **Q_OBJECT 类跨 DLL 必须有导出宏**（`MPOSTWINDOW_EXPORT`，来自 mpostwindow_global.h），
   仅本 DLL 内使用的类可不导出——新增对外使用的类/自由函数忘了宏会 LNK2019。
2. **头文件自含**：不要依赖"某 include 顺带带出类型"——断链工程中三次翻车
   （mSelectMenuFunction 传递提供 mInputIDLineEdit、mTreeView.h 传递提供 REBUILD_PostRend/mCaseBase）。
3. **"死 include" 判定必须编译验证**：看似无符号使用的 include 可能是类型提供者。
4. 新增面板调度：hub 加函数 + ensurePanel 成员；MainWindow 侧入口走总线信号并在此接线。
5. 面板间互调（如 mPostGenerateAnimation 回调生成动画槽）直接走 `mPostInfoHub::getInstance()`。
6. 新外部库依赖：在 `src/PostWindow/CMakeLists.txt` 的 `_runtimes_libraries` 或
   `target_link_libraries` 补链并注明用途注释。
7. **通用 UI 控件必须用公共控件库 RebuildFunctions（产物 MxFunctions），禁止面板内手写**（2026-11-12 起，
   用户定案）：对象选择/拾取、复合行等跨面板形态一律取库中控件——已有 `mObjectPickComposite`（对象选择
   复合行：类型下拉1:通用拾取2共框）、`mGeneralPickButton`（V1.3 通用拾取入口钮，Standalone/Joined 两形态）、
   `mChoiceGroup`/`mSegmentGroup`/`mCheckComboBox`/`mAddRowsButton`/`mCalcLineEdit`/`mColorButton` 等。
   **库中不存在对应控件时，在库中新增控件**（`Basic/RebuildFunctions/src/` 加 m+名词 文件对，命名空间
   MxFunctions，导出宏 MXFUNCTIONS_EXPORT，尺寸/颜色一律取 UiMetrics/UiPalette 禁止写死像素，
   CMake GLOB 收录新文件需重跑 configure），不要在面板 cpp 里局部复刻。
   库是 gitlab `gui/RebuildFunctions` 仓库，各工作区持各自副本：本 GUI（RebuildBaseWorkspace）经
   `cmake/FindMxFunctions.cmake` 链接 **`RebuildBaseWorkspace/Basic/RebuildFunctions/install`**——改
   MechWorkspace 等其他工作区的副本对本 GUI 不生效，须改本工作区副本（或库侧合流后同步）。
   **改库后部署三步缺一不可**（basic-lib-deploy 技能流程 A）：库编译 → `cmake --install` →
   DLL+PDB 拷入 `RebuildGUI/bin/Debug` 并 md5 校验，再重链消费方（PostWindowd.dll 等）；只编 GUI
   不部署 = 运行旧 DLL。存量手写拾取行已全部收敛迁移完毕（mPostVectorPlot 对象选择 2026-11-13/14、
   mPostCurveExtract 局部类 PickEntryRow 2026-11-18）。
   **颜色拾取统一（2026-11-26 用户定案）**：色块一律库控件 `mColorButton`（注意其挂在
   `MechMainWindow` 命名空间下，历史遗留暂不动）、拾取一律 `QColorDialog::getColor` 模态（预设色传
   当前值）；自绘取色弹窗 FbdColorPicker 已删除，各面板"懒创建弹窗+popup 定位+colorChanged 实时
   回写"的写法不得回潮。要点：①色块钮创建后须显式 `setFixedSize(MxFunctions::UiMetrics::
   controlHeight(), …)`——mColorButton 只有 sizeHint，FoldSection 表单 AllNonFixedFieldsGrow
   会拉满致自绘错位；②读色用 `getColor()` 不是旧 property("currentColor")；③mColorButton 无
   colorChanged 信号只有 clicked，disabled 灰显由库 paintEvent 承担（本轮补的分支）；
   ④PostCurve 实心色块经 `PostCurve::attachColorPick(btn, onPicked)`（mCurveEditorWidgets.h）
   统一接线（clicked→模态→变值才 setColor+回调），mCurveColorButton 仅剩 bar 通栏形态 5 处
   （注释页文字/背景、style3D/3DProp band、datum 页），ColorBarWidget（图例色条本体）不属此口径。
8. **varType==2 双语义陷阱（2026-11-21 云图"使用角点数据"接入钉）**：mxdb 文件侧
   `MxdbVariable.varType` 的 2=**整体变量**（GUI 导入期跳过不显示）；而 corpus/渲染侧
   `frameResultType==2`=**共节点角点域**（由 `ValueSelection.useCornerData` 布尔承载，非登记
   varType）。两套编号语义不同源，**严禁**用登记 varType=2 表达角点。角点可用性门控=
   **结构探测** `MIOFile::qElementNodeCapable`→`PostCorpusQuery::elementNodeCapable`
   （PSB 单一来源：mxdb=角点变量名集 Stress(N)/Strain(N)，native=element_nodal 显式映射场；
   GUI 侧不自带名单——"(nodal averaged)" 伪变量非 element_nodal 形态，探测恒 false 属预期）。
   角点态值链：登记带 useCornerData → PSB valuesFor 走 elementNodeQuery 装双层表（外键=真实单元号/
   内键=连续节点号）+ values 侧挂节点平均值（平铺消费面兼容）→ 渲染 ft==2 逐角槽位着色。另注意：
   PSB 的 FrameValues/ValueSelection 改字段后，**静态链 PostBridge 的全部消费方（GUI：
   PostIOFile/PostWindow/MainWindow；渲染：RebuildRender 测试 exe）必须重编**——测试 exe 陈旧
   ABI 会出"莫名值错"（TestV2CellStateEditor 初红实例）。
9. **跟踪坐标系口径（2026-11-21 云图"使用跟踪坐标"接入钉）**：锚点=**部件刚体拟合**
   （Kabsch，参考构形+当帧**真实位移 scale=1**，与显示变形系数无关），不是 CS 定义点绑节点/
   mxdb bindIds（后续任务）。仅**自定义直角系**生效：柱/球逐节点基取参考构形位置
   （MxValueSource perNodeBasis 口径），随动轴系下会算错——GUI `refreshTrackingCoordGate`
   与值层 trackedUserCoordinateFor 双守卫拦。锚点节点集=对象选择拾取条**已拾部件**
   （类型=部件；单元类型/无拾取=空集**全模型**拟合，"所有部件"档语义）；登记侧
   trackNodeIds 要**连续节点号**（q.part().nodeIds() 返回真实号，须经 node().continuousId()
   逆映射）。位移缓存按设计 **float 截断**（loadDisplacement 原口径），跟踪读数带 ~1e-7
   量级噪声=数据精度属性非缺陷。位移变量用户系旋转（known-limitation ① 修复）门与 query
   旋转门同集：变量名=="Displacement" 精确比对（Displacement(R)/1 起序名不旋）、分量 ∈ X/Y/Z
   （Mag 旋转不变）；旋转算式单一来源=PSB 共享件（buildUserBasisMatrices/
   buildPerNodeBasis/rotateDisplacementByBasis），勿在消费方复写公式。
   **向量图（2026-11-21 同批接入）**：即席旋场不登记——readNodeVectorField/
   readElementNodeVectorField 返回前按 guidata 坐标系旋场（未勾跟踪=活跃静态定义、
   勾跟踪=经 MIOFile::qEffectiveUserCoordinate 取随动定义，PSB effectiveUserCoordinate
   拟合缓存与云图登记链共享）；向量图四张键控缓存（全程幅值域/全程角点幅值域/
   全帧场/全帧角点场）键含 vectorRotationSignature（系名+跟踪位+锚点指纹）；锚点
   快照存 guidata->_vectorPlotTrackNodes（最近一次应用口径，apply/勾选时收割）；
   柱/球系向量图暂不旋（现状同=全局原值）。
   **等值面（同批）**：零读数改动天然继承（共享控件同一实例 reparent+读值走云图
   登记链）；唯一产品层补丁=接管期勾/撤勾跟踪自动触发云图整幅重绘（云图 toggled
   槽检测 _objectFold 已 reparent 出本面板即调 slot_showCloud——"应用渲染"按钮
   接管期不可达）。
10. **变形面板坐标系口径（2026-11-23 接入钉）**：语义对齐 HyperView Deformed
   "Scale by Component + System"——变形显示位移 v_eff = T⁻¹·(s⊙(T·v))，位移
   分解到所选系分量、各乘分方向 X/Y/Z 系数后回全局；全局系=旧逐分量数乘**逐位
   等价**（回归基准）；等比例模式与系无关（数学自然等价，UI 不加门）；系数 0=
   剔除该方向变形分量。**渲染桥层矩阵态**（用户拍板架构）：合成单源=渲染侧
   mxrPrivate/data_bridge_v2/PostDeformDirection.h（PostDeformDirectionEval，
   基构造调 PSB 共享件——与 §6.9 值层钉同一单源约束，勿在消费方复写公式）；
   直角=GPU 折叠矩阵 M=A·diag(s)·A⁻¹（u_deformAxisX/Y/Z 三列 uniform，系数
   交互零数据搬运）；柱/球=逐节点基 CPU 烤位移流（GPU uniform 恒单位阵，流
   重拉经 REBUILD_PostModelRender.applyDeformationState 的 lastApplied 门控——
   每帧幂等重推不触发重烤）；快照/等值面/剖切 node_disp 同源经求值器
   （BuildInput.deform_direction+缓存键 w 段）。**GUI 侧**：guidata->
   _deformCoordSystem 经 applyPostDeformation 内 applyDeformDirectionSystem 下发
   （hub::coordinateDefinitionByName 取定义；"全局坐标系"/记录不在场=清除
   fail-soft）；坐标系/缩放策略切换即时应用（slot_saveDeformOptions 已摘"仅
   保存"帽）。柱/球逐节点基与值层 P3b 的 R/T/Z 分量同源同基。known-diff（记录
   不修）：拾取/测量在自定义系+分方向系数下按全局分量近似；柱/球烤态超大模型
   系数交互为全量流重烤（低频可接受）。**范围外**：跟踪坐标复选框（原型无）、
   "＋"快捷创建钮（置灰）、变形变量链复活（X1 空壳另案）。
   **存量缺陷（另立任务）**：RebuildRender contourNodeScalar 只有 ft==0/1 分支
   （PostModelRenderDataProxyV2.cpp），角点云图（ft==2）下等值面提取静默返回 0，
   与 PostWindow-log 条目 175 记载的批次一渲染侧改动不符（疑似未落此克隆）。
11. **模型颜色渲染与 slot_showCloud 绑帧基础设施（2026-11-23 接入钉，三轮返工教训）**：
   视图工具栏"模型颜色"（按部件/按材料/按属性，功能体 mPostDisplayMenuFunction，
   部件色经 `REBUILD_PostRender::setPartColorOverride` 会话权威表下发）替代了云图
   变量下拉的 SolidColor 伪变量。**`slot_showCloud` 是渲染会话绑模型+绑帧的唯一入口**
   ——`MIOFile::attachPostModelDispatch`（全 GUI 仅 slot_showCloud 与 slot_changedFrame
   两处调用）与 `postRender->seekFrame` 都在其体内，几何上屏全靠它；切帧尾处理
   `slot_changedFrame` 由渲染侧 frameChanged 驱动、假定帧已绑定。旧 SolidColor 就是
   slot_showCloud 内"走完整绑帧链但不读值/不着云图色"的分支。故模型颜色显示态
   **必须复用这条链**：两函数内判据 `plainModelColor = (变量名=="SolidColor" legacy)
   || !guidata->_cloudRenderApplied` 分流，着色处按 `guidata->_modelColorMode` 下发。
   **铁律：任何"不显示云图"的新显示态都不得绕开 slot_showCloud 另起平行路径，也
   不得在程序性重绘入口做"未应用即跳过"短路**——绕开=渲染会话从未绑到模型，视口
   空（2026-11-23 前两轮把症状误判为 FitView/异步时序，实为此）。程序性重绘统一走
   `drawCloudMapIfApplied()`（无条件转调 drawCloudMap）。SolidColor 体内守卫保留
   仅拦存量会话旧值；强度报告族"SolidColor=网格图槽"是自有语义不动。材料桶
   `postMaterialSectionBuckets`（mPostModelColorMap.h 声明，实现在 mPostTreeSetOps.cpp
   匿名命名空间经转发定义导出）v06+ 有值、v01-v05 恒空=按材料/属性全灰；
   "default" 占位=无材料置灰。颜色载体用 POD `PostPartColor` 不用 QVector3D
   （避免无头测试 exe 拉起 Qt5Guid.dll）。
12. **商软结果的模型元数据（材料/属性/集合/坐标系）与“未显示部件”提醒（2026-11-24 用户拍板，长期口径见此，过程见当月卷）**。数据落点不变：材料名/截面名=`MxPostModel::partMaterialNames/partSectionNames`、坐标系=`MxPostModel::coordinates`、集合=`PostSetStore`——商软桥（PostSourceBridge `NativeModelMetadata.cpp`）在 `translateNativeModel` 内填前两样并取一次 `model_metadata()` 视图（随 `NativeTranslateReport::metadata` 带出，视图构建抛错则为空并记 `metadataError`，导入不中止；**填名必须在部件目录挂到模型之后**——ODB 靠目录里的实例名去匹配截面赋值的拥有者，2026-11-24 实测过一次调用放早导致 ODB 材料名/截面名全空的回归，`native_metadata_tests` 第 140 节用原始记录走完整翻译流程钉住），GUI 导入线程 `mIONativeFile::importNative` 调 `collectNativeSets` 填集合存储；下游只认这几处，不得另开旁路。
   **提醒走 `outputMessageSig(2, 文本, true)`：类型 2 只在输出窗口着红色，不弹框**（`mOutputInfoWindow::outputMessage`，2026-11-24 核实）；商软链（`report.droppedParts`）与 mxdb 新格式链（`mIMxdbFileNewChain::reportDroppedMxdbParts`）同一句文案“以下部件未显示：其全部单元为暂不支持的类型——…”，部分单元被跳过的部件不报。
   **文件坐标系**（结果文件带来的求解器坐标系）节点 phyID ≤ `PostFileCoordinatePhyIdBase`（-1001），只读：模型 `flags` 不给 Editable/UserCheckable、`data(CheckStateRole)` 返回无效——**Qt 只要该角色有效就画复选框，与 flags 无关**；`setData`/`removeRows` 在模型本体守卫；视图侧单击只切“模型”页、不挂右键菜单、改名校验拒绝；“坐标系”分支重建经 `removeTreeItemUnchecked` 绕过守卫（仅重建内部使用，全局节点的守卫不放行），文件系排全局之后、用户系之前。下拉候选与定义读口在 hub：`coordinateCandidateNames`（用户系在前、文件系在后）、`coordinateDefinitionByName`（面板记录优先，未命中回落文件系）；面板 `externalNameExists` 钩子把文件系名纳入用户新建/改名的查重（重名时用户系优先）；`trackCoordApplicable` 对文件系恒 false（跟踪坐标系不对文件系开放）；多模型会话下文件系读登记表首条会话（与部件分支同口径，已知限制）。
   **OP2 的集合、坐标系与配套模型里的材料/截面只在配套 BDF/NAS 里**：读取器只在 OP2 自身没有网格时才自动找配套文件，`mIONativeFile` 补上自带网格的情形（同名 .bdf/.nas，否则同目录唯一；配套模型与 OP2 对不上时去掉它重读一次并提示“集合、坐标系可能不全”）。OP2 集合成员域先看 HyperMesh `$HMSET <sid> <type>` 声明（1 节点集、2 单元集；写在成员行之后），没有声明才按成员号在网格里的归属推断，两可不猜——样例 `hash.bdf` 的节点号与单元号完全重叠，只按成员推断会把单元集误判成节点集。
   **读取器附加元数据预算满时先让辅助记录让位**（逐单元备份、载荷、不支持的原始载荷；信息行 `SOURCE_METADATA_AUXILIARY_DROPPED` 带累计条数），`source_metadata_truncated` 只在材料/属性/集合/坐标系这类必要记录被丢时才置位。GUI 的字节上限 128 MiB、条数上限不动（条数提到 20 万实测峰值内存 +0.56 GB 仍截断；大 ODB 的集合成员数组本身就要 70 MB 上下）。
   **不在本轮**：H3D 柱/球坐标系（Altair 不公开格式、本地无柱/球样本，类型码与柱/球的对应缺证据，不猜）；ODB 表面集合上树；d3plot 材料标题（只在关键字文件里，d3plot 不存，显示名 `MAT<类型>_<槽>`，文件头无类型表时 `MAT0_<槽>`）。

13. **派生工况之间引用的取值口径（2026-11-25 用户拍板：三面板共用来源表，参照 HyperView；标量运算不允许被引用）**。
    引用别的派生工况时，引擎读的是对方**已生成的派生帧**（corpus 值块），不展开对方的定义——展开对包络这类
    非线性来源不成立（逐点 min(max(a,b),c)≠min(a,b,c)），也会让"引用单帧工况"出多帧。因此被引用的工况必须
    按**当前云图变量**生成过（派生帧一帧只存一个变量的值），引擎在解析时按"帧数 + 值块变量名/分量名"判新鲜度，
    不新鲜先自动生成；来源解析全部完成后才清自己的旧帧。`mIMxdbFile1::readCloudData` 查的帧表只收文件帧，
    派生帧取值只能走 `PostCorpus::derivedValuesFor`。引用行号约定 `derived:<定义id>|<子行id>`（子行 id 取
    `current`、`0` 或内层行 id，内层行 id 自身可含 `|`），拼装与解析走 `mPostDerivedCaseStore::makeDerivedRowId /
    parseDerivedRowId`，不要在面板里手拼。三面板来源表的派生行一律取 `store::derivedSourceItems`，不要各写一份
    （`kindDefinitions()` 已并入 `allDefinitions()`）。表内铅笔走 `mPostInfoHub::editDerivedCase` 按类型挂面板。
    线性叠加面板的引用校验、目标查找要用**全类型定义集**——只拿本类型建引用图会把跨类型目标判成缺失。
    成环、超两层有两道：面板提交时 `store::checkReferences`，引擎按"生成调用路径"兜底（`generationPath` 是
    TU 级状态，依赖预生成嵌套调用生成器时各层共用；不要在生成器里各建一份）。回归入口：
    `launch_uishot -Panel stepsequence|envelope|linear -Case <结果文件> -Invoke slot_debugDerivedReferenceE2E
    -DebugMode -ErrLog <日志>`，日志里看 `E2E SUMMARY failed=0`（检查本体 `mPostStepSequencePanel::
    debugDerivedReferenceE2E`，需要同一工况至少 1 个帧；多帧样例才能体现包络套包络的数值差异）。
    已知限制：依赖的定义改了但没有重新生成时，下游不提示，用的是依赖现有的帧。
14. **云图图例值域的口径（图例"模式=显示部件"修复，2026-11-25，长期口径见此，过程见当月卷）**。
    值域判定只有一张表（`mPostLegendRange::resolveLegendRange`）：手动锁值 → 全程值域 → 按模式取当前帧值域
    （显示部件下没有带值的可见部件时回退全部件值域）。`slot_showCloud`、`slot_changedFrame`、
    `mirrorFrameValueDisplay` 三条链都走它，不要再各写一套分支。
    **模式的权威在渲染会话**（`mPostRendStatus::_rangeType`，经 `ColorLegendParams::Mask_RangeType` 下发）：
    "显示部件"下 `getPartMinMax()`、极值 ID、最值标注位置只统计显示的部件。要全部件的值域必须读
    `getOriginalMin/MaxData`，不要把 `getPartMinMax()` 当全部件值域用。`getCurrentMin/MaxData` 是上层写入的
    当前显示值域，可能带着播放帧或手动档的残留，退化兜底不要读它。
    模式在三条重绘链取值之前下发（`pushRangeModeToSession`）；`slot_chooseRangeType` 自己不下发，保持
    "点应用渲染才生效"。口径为显示部件时，会话在隐藏/显示部件后不抢先重定位最值标注，图例和标注一起等
    应用渲染。
    "显示部件 × 全程"靠逐帧逐部件最值：渲染会话 `partRangesOfFrame`，面板缓存 `_allFramePartRanges`
    （键=值身份+视口，隐藏单元账本修订号变了整份作废；部件显隐不入键）。
    自动化：模式下拉 objectName 是 `comboRangeMode`，后处理树视图是 `postTreeView`（显隐动作可点分调用，如
    `postTreeView.slot_menuHideOtherPostPart()`）。脚本驱动要先 `comboRangeMode.setCurrentIndex(1)` 再调
    `slot_chooseRangeType(1)`；只调槽不改下拉框时取值仍按旧模式（2026-11-25 走查踩过）。
15. **派生工况的全变量物化与一帧多值块（2026-11-25，长期口径见此，过程见当月卷）**。
    线性叠加、包络生成的派生工况含来源帧全部可读的"变量×分量"，生成后可在派生工况上切变量；
    步序列、标量运算仍只物化云图当前变量一块（步序列是"帧数×变量数"的内存量级）。
    **corpus 派生帧值块是一帧多块**，块身份=变量+分量（`PostCorpus::appendDerivedFrame` 多块重载；
    单块重载保留）。块匹配规则只有一条（PostBridge `matchDerivedBlock`）：变量名相等，分量先找
    相等的、找不到再找分量为空的块；层、复部不参与。`valuesFor` 与只读口 `derivedValuesFor(frameId)`
    （选择感知：当前登记命中的块，否则首块）、`derivedValuesFor(frameId, var, compo)`、
    q 的 `derivedValueInfo` 同用这一条。域类型跟命中块走——一帧里可以混节点域与单元域的块。
    值行 float 承载（源值经 `q.value()` 读回本就是 float，一帧多块后行宽是内存量级的决定项）；
    给 `rows` 赋 double 字面量会报 C4244，测试里用 `f` 后缀。
    **目标集**=原生来源帧"变量→可选分量"表（`qCompoNamesOf`，含伪分量 Mag/Pressure）的交集，顺序照
    首个来源帧。首个来源帧上读不出来的目标跳过并汇总提示一次——元数据里有显示链读不了的变量是
    常态；云图当前变量读不出来才整体失败，中途读不出数据的非当前目标也剔除。
    **读不出来的目标只探测一次**（`unreadableTargets`，键=会话对象地址+结果名+变量+分量）：这类目标
    每试一次都要把它的整段数据走一遍（3 万节点级 1.3 秒，大文件 20 秒），同一段结果数据内结论不会变，
    目标探测与依赖新鲜度探测都不再重试；重新导入换了 corpus 自然失效。**探测阶段有进度框、可取消**
    （`prepareAllVariables` 里的 `probe`）：探测在主进度框创建之前进行，不给框的话大文件上界面会
    无反馈地卡几十秒。
    **Mag 的两种口径**：线性叠加在变量基础分量恰好 3 个且非复数结果时，Mag 取叠加后三个分量的模
    （`deriveMagnitude`），不再把各源的 Mag 线性相加（系数一正一负时会算出负的模）；其余情形与
    包络里的 Mag 仍当普通标量场处理（包络逐节点取各源模的极大极小）。
    **层与复部**：每个变量只物化生成时云图选的那一个（层名不在该变量层表里取首层；复部沿用云图
    当前模式，变量不按复数处理则空），层名与复部模式记在块上只做记录。派生工况上切层、切复部，
    显示链守卫给"不生效"提示，不拦截。
    **显示链守卫 `guardDerivedFrameVariable`**（`slot_showCloud` 与切帧读数链两处共用，不要再各写
    一份）：帧上登记的就是请求的变量→放行；不等但帧上有这个块→补登记（用块自己的名字）并失效
    渲染侧该帧的值缓存，放行；没有这个块→提示并保持当前画面。图例的身份治愈对"派生帧且没有这个
    块"不补登记（补了只会装出空值）。"该分量按复数处理"的判定是共享件 `qCompoComplexEffective`
    （显示链与引擎同用）；数据是否真为复数看 `compoComplex` 有无非零项，两者不是一回事。
    **引用派生工况**：包络/线性叠加类型的依赖按外层要的目标集生成，被引用工况由此含全部可读变量；
    步序列帧只有一块，外层目标集收窄到它并提示。新鲜度只看"读得出来却缺块"的目标——缺的块先在
    依赖自己的原生来源帧上探测一次，读不出来的不算不新鲜（否则每次生成引用方都把依赖重算一遍）。
    **源帧登记要恢复**：引擎逐目标读源帧，`readCloudData` 每次都改写该帧登记的变量。读之前
    `SelectionSnapshot::take(frameId)`，析构时恢复并失效缓存；新增读源帧的生成路径必须照做，
    否则云图、测量这些读"当前登记选择"的面板会读到别的变量。
    **累加器按目标分批**（`formBatches`，一批约 384MB 上限）：一批算完就转成值块释放；合量目标与
    它的三个分量目标同批。读数总次数不随分批增加。
    **内存预检**：`GenerateContext::memoryConfirm`（面板指向 `confirmDerivedMemory`）在目标定案后、
    清旧帧前调用；预估常驻内存 ≥512MB 弹确认、≥4GB 拒绝，此时还没动已生成的结果。
    **性能事实（2026-11-25 实测，样例 `D:\Program Files\htx\mx_doc\mxdb\mxdb结果文件`）**：读数本身很快
    （3 万节点每分量 10～15 毫秒），全变量只多出这一部分。耗时大头是值层/读器的两样既有代价，与
    分量数无关：读不出来的单元变量的探测（见上），以及**每帧的首次读取**（模态样例约 4 秒、770MB
    瞬态样例约 60 秒——位移装载要三次跨过大体积的单元变量记录，之后再读同帧只要 10 毫秒）。所以
    大文件上首次生成约 80 秒、涉及没读过的帧的生成约 60 秒，帧读热之后叠加/包络都在 1.3 秒内。
    排查生成慢先看走查钩子的 `E2E2 INFO generate … took … ms` 行，再区分是这两种一次性代价还是
    真正的读数开销。
    **已知缺口**：样例里的单元域变量（`Stress(E)`、`secforce`）元数据记成 0 分量、数据却是每单元多个
    值，`MxValueSource::query` 对这类"新版记录式单元变量（resultGroups 分组值区）"直接报"暂不支持按需
    读值"——云图自身也显示不出值，派生工况同样跳过。单元域的块因此只有桥库单测与渲染库测试覆盖，
    没有真实数据走过。
    **ABI**：`PostCorpus` 改成员布局后，链接 PostBridge 静态库的四个目标必须全部重编——GUI 的
    PostIOFile、PostWindow、MechMainWindow 与 RebuildRender 的 MxRenderLib；新旧混跑是布局错位
    崩溃。渲染库运行时从 `Basic/RebuildRender/install/bin` 加载，重编后要 `cmake --install`（install
    规则不带 PDB，需要崩溃栈符号时手动同步）。GUI 编译用的是各 Basic 库**安装树**的头文件：主干合入
    依赖新版渲染库的功能后，本机也要把渲染库重编并 install，否则 PostWindow 编不过
    （2026-11-25 阵列功能的 `ArrayApplyParams::arrayParts` 踩过）。
    自动化：`launch_uishot -Panel linear|envelope -Case <结果文件> -Invoke slot_debugAllVariableE2E
    -DebugMode -ErrLog <日志>`，看日志里的 `E2E2 PASS/FAIL` 行（检查本体
    `mPostStepSequencePanel::debugAllVariableE2E`）；PowerShell 执行策略拦脚本时加
    `-ExecutionPolicy Bypass`。无头单测 `PostDerivedCaseTargetTests` 盖目标交集、层名、复部、合量。
16. **向量图读场与 native 会话的取值口径（2026-11-26，长期口径见此，过程见当月卷）**。
    `readNodeVectorField`（mPostDeformation.cpp；向量图节点态的当前帧读场、全帧场预推、全程幅值域共用）
    取值顺序：mxdb 会话经 `mIMxdbFile1::readCloudData`（Compones 出参重载）直读；native 会话
    （OP2/RST/RTH/ODB/H3D/d3plot，判据=`isNativeResultFile(帧表条目 file)`，与导入分类 `filterFiles`
    是同一件）不试直读，直接 `q.valueAt`×3。
    原因：`mIMxdbFile1` 的 read* 懒读族只认 mxdb 帧文件，而 native 会话帧表条目的 `file` 记的是源结果
    文件（`mIONativeFile::importNative` 登记 `entry.file = _resultFile`）。直读必败，且每败一次往输出窗口
    刷一对"文件…版本错误！/打开失败！"（读器库 `MxdbReaderBase::open` 报 FileVersionInvalid，
    `openFileStatus` 再报一条），全帧读场按 2×(帧数+1) 行刷屏；箭头仍画得出来是因为失败后回落 q 成功。
    **新增"先直读、失败再回落 q"的读值点，必须先过 `isNativeResultFile` 这道判据**；native 会话的即席
    取值一律走 q（`valueAt`/`elementNodeAt`），不要把帧表条目的 file 交给 mxdb 读器。"不是 mxdb 文件"
    不是错误，不该出声；要报的只有"是 mxdb 却打不开"。
    回归：`NativeImportTest` 的 `checkNodeVectorField`——合成 H3D 两帧与样本（环境变量
    `MXDB_TEST_SAMPLE_FILE`，全帧）都调 `readNodeVectorField`，断言读场期间 `outputMessageSig` 零消息、
    场非空、行数=q 即席读，合成位移逐节点核对值（经 h3d float32 往返，容差用 1e-6 相对；1e-9 会误报）。
    **正式输出的 DLL 被运行中的实例占用时**（不杀进程）：工具库 `build/side_by_side_link.py` 把目标
    旁路链接到临时目录，`build/run_with_ctest_env.py` 按 ctest 同名用例的环境跑旁路 exe；界面走查把
    运行目录镜像到 bin 下同级目录、换入旁路 DLL 后用 `launch_uishot.ps1 -Bin <镜像> -Vcxproj …`
    （向量图面板注册名是 `vectorplot`，点真实按钮用 `-Invoke "applyVectorParameters.click()"`，
    状态行 objectName `vectorStatus`，读"矢量图已渲染"即成功）。只覆盖 OutDir 不够：vcxproj 把
    PDB/导入库写死成正式目录的绝对路径，须另挂 targets 改指 OutDir。
17. **视口激活绑回判据（2026-11-26，长期口径见此，过程见当月卷）**。
    `mPostTreeView::slot_viewportActivated` 的"派生视口绑回"只承接存量会话的派生视口（条目登记在
    派生视口自身名下），判据唯一口径=`mPostViewportBindBack.h`（头内联纯函数，回归
    `PostViewportBindBackTests`）。下面两类即使按视口名命中条目也不绑回：
    ① 视口绑定类条目（曲线/报告/路径）：2026-11-04 起数据键=激活云图视口名，它们没有独立视口
    （Post2D 视口在激活槽开头已早退）；
    ② 裸初始视口（导入即建、无云图节点，`findNodeByViewportName` 必未命中）：它就是云图视口本体。
    **凡新增"按视口名反查条目 → 当成该视口归属的功能"的判定，先过这份名单**——视口绑定模式下
    "条目 viewName == 激活视口名"只说明这个功能在这块云图上用过，不说明激活的是它的视口。
    症状备忘：视图页双击云图视口后菜单栏跳"分析报告"、参数栏换成报告（或曲线）面板。
    配套（MainWindow 侧）：视图页双击/点击视口统一走 `activateViewportByUser`，切换期间菜单栏挂起
    页签请求、结束后按目标视口记忆落点——详见条目 21（本条 2026-11-26 第一版的
    `begin/endKeepTabForViewPageSwitch` 直连接线已被其取代）。
18. **向量图图例"模式=显示部件"（2026-11-26 接线，长期口径见此，过程见当月卷）**。
    此前该下拉只有界面、没有消费方。值域判定与云图共用同一张表（`mPostLegendRange::resolveLegendRange`）：
    手动锁值 → 全程值域 → 按模式取当前帧值域。"显示部件"只跟随**树上的部件显隐**（渲染会话
    `hiddenParts()`），不看对象选择的拾取范围：逐帧、全程两路都只统计显示的部件，显示的部件一个
    带值的都没有（全部隐藏等）时回退全部件值域。模式存 `guidata->_vectorPlotLegendMode`（下拉一变
    就写，是待应用值），与云图同口径：树显隐或切模式后不立即重算，点"应用渲染"或切帧重建时才按
    当时显示的部件解析。
    实现（`mPostVectorPlot` 的 `detail`）：节点/单元→部件归属表 `VectorPartMembership`（q 部件目录
    展开，按结果名+节点数+部件数缓存单份）；当前帧按部件求幅值域 `vectorFieldPartRanges`；全程
    用逐帧逐部件缓存（键同全帧场缓存，隐藏集不入键），调用时按隐藏集求并集 `visiblePartsUnion`。
    共节点按"任一所属部件显示即计入"处理（`Test_rst.rst` 的壳片与实体共用节点）。候选值域在
    向量图这边保留 double（`VectorRange`），决策表只定取哪一路——云图的 `LegendRangeValue` 是
    float，直接借用会让"所有部件"这条老路的数值在第 8 位左右被舍入。
    **改 `mPostGUIData` 成员布局时**（本次加字段）：读过该头的工程必须全部重编重链，否则新旧
    DLL 混搭会错位。范围比直接 include 它的多——以编译器 tlog（`*.tlog/CL.read.1.tlog`）里出现
    该头为准，本次是 PreData、GUIFoundation、MechIOFile、PostIOFile、PostWindow、MainWindow。
    MxMech 在运行时这些 DLL 被占用，用旁路链接验证；正式目录要等一次全量构建整体重链，期间
    不要对其中单个工程做正式链接。多人/多会话共用一棵树时，构建前先看有没有别的 MSBuild 在跑
    （两路同时编同一棵树会撞出 LNK1104 之类的偶发失败）。
    自动化（ui-shot）：模式下拉 `vectorLegendMode`，范围档 `vectorLegendRangeControl`（逐帧 0 /
    全程 1 / 手动 2），帧 `vectorFrame`；读数看 dump 的 `vectorLegendMaximum/Minimum`（非手动档
    只读显示解析值域）。隐藏其它要求树上有选中：`--ui-shot-treeclick <部件显示名>` 接
    `--ui-shot-repanel vectorplot`，再用带 `post:` 前缀的 invoke 调 `postTreeView.slot_menuHideOtherPostPart()`
    （不带前缀的 invoke 在树单击之前执行）；全部隐藏不需要选中（`slot_menuHideAllPostPart`）。
    `treeclick` 按显示名匹配，属性/材料节点下的同名项不是部件（`yelun-mode.h3d` 只有一个部件，
    对它的属性节点做"隐藏其它"是空操作）。
    **走查耗时**：一轮的大头是"应用渲染"把结果文件全部帧的矢量场读一遍（播放跟随预推；21 帧的
    模态样例约 2.4 分钟），与显示多少部件、拾取多少点无关——拾取只收窄推送的箭头，读帧照旧整帧
    读。只验图例口径时用帧数少的样例：`01静力_test.mxdb`（单帧，一轮 31 秒）、`Test_rst.rst`
    （6 部件单帧，一轮 54 秒）。
19. **结果语料登记表的名字解析口径（2026-11-26，长期口径见此，过程见当月卷）**。
    桥会话/帧表/集合存储三张登记表（`mIMxdbFileNewChain`，进程级、按结果名键存取）的 find 族
    （`findPostBridgeSession/findPostSetStore/findPostFrameTable`，`findPostCorpusQuery` 经前者）：
    点名直查、查无不回落；**空名=`MIOFile::currentModelPostName()`**（当前视口模型为后处理模型时
    取它绑定的结果：优先当前后处理视口，派生视口未绑名时取模型内首个已绑定的后处理视口），
    解析不出（前处理上下文/非主线程/无 GUI 应用）才取登记表首条（键序最小者）。原口径"空名恒取
    首条"在多结果并存时让没有点名语境的消费方读到别的模型的结果——后处理模型树显示先前模型
    内容的根因（11-19 R2 换源引入；同批受影响的还有测量/截面/曲线提取/标签/强度报告采集等面板
    的 41 处空名查询，已随口径一起跟随当前模型）。
    **写新代码时**：要的是"当前模型的结果"而手上没有现成结果名，显式传 `currentModelPostName()`
    或视口渲染器的 `getPostDataName()`，不要传空串；树侧（`mPostTreeSetOps`、
    `fileCoordinateSystems`）已全部显式化，不要再退回空名。
    **结果语料的生命周期**：导入完成/结果更新把结果名绑到模型视口时登记模型持有
    （`bindPostResultToModel`），`slot_removePostModelTree` 开头释放——结果名无其它模型持有时三张
    表里它的条目一并移除；释放只认持有时那个会话对象，同名结果重新导入后旧持有不误删新会话。
    绕开删除漏斗直接清模型的路径（会话恢复开始时清空旧模型）靠下一次登记前的补释放。
    回归：`PostCorpusRegistryTests`（登记表语义，无头）；"空名跟随当前模型"的非空分支依赖真实
    视口，用 `tools_proto/post_tree_repro/`（不入库）下的 JSON 脚本走查——两次
    `API_Result_OpenFiles` + `API_Scene_Shot` 整窗截图，`tools/run_api_script.ps1` 运行，看第二个
    模型的树是不是它自己的结果。
20. **坐标系的定义点标记与拾取会话口径（2026-11-26，长期口径见此，过程见当月卷）**。
    定义点＝坐标系面板"位置与方向"的三个拾取行。视口里的定义点标记（`mCommonShapeRender` 圆点＋白描边，
    键 `coordinate_<id>_p<槽位>`、描边加 `_h`）是**选中反馈，只属于当前选中的坐标系**：拾到点即上屏，
    新建/选中别的坐标系（含点"全局坐标系"节点）、面板切走时撤，重新选中回画（同屏只亮一个坐标系的点，
    用户建议定案 2026-11-26）；随记录删除/清空撤除、随树勾选显隐。规则单源在 `mPostCoordinatePoints.h`
    （纯函数，回归 `PostCoordinatePointTests`）。
    **哪些点算定义点按置位（`pointSet`）判，不按"坐标非零"判**：新建/复位的三点全零是默认值，
    而原点真实落在 (0,0,0) 时只有置位能区分。拾取到点或手输确认过才置位；基准轴方式只有原点是定义点。
    **拾取高亮只是会话期反馈**：共享选中容器（高亮载体）只在拾取会话起点清、会话结束撤；会话期内
    快速创建接力、手动换行再拾都不清。由此取"本次拾取到的节点"不能再读共享容器首项（不清时里面是
    本会话全部已拾节点），要读拾取计算器的命中集（每次 `startPick` 先清后算）。别的面板要让多次
    拾取的高亮留存时，这两处要一起改；只去掉 `clearPick` 会回填错点。标记绘制走
    `updateCoordinateSymbol`→`updatePointMarkers`（非当前编辑的记录传入时只清不画，复制副本路径）；
    换编辑对象/退出编辑/面板 hideEvent 走 `releasePointMarkers`，showEvent 按当前编辑对象回画。
    **走查真实拾取链**：合成 Ctrl+左键时位置必须经真实屏幕坐标给出（InteractionSystem 按事件
    `globalPos()` 反算视口内坐标），投影用相机控制器的 `worldToScreen`
    （`mBaseRend::WorldvertexToScreenvertex` 是 protected）；被模型挡住的节点点击会命中离视点最近的
    那个，属正常语义。标记与三轴符号同样挂在当前渲染器上，切视口不随迁；坐标取参考构形，显示变形时
    不随动。
21. **视口切换按视口恢复菜单页签与参数面板（2026-11-26，长期口径见此，过程见当月卷）**。
    用户口径："模型 A 停在'结果'页、参数栏是截面剖切，切到别的模型再切回来，还是'结果'页加截面剖切"，
    且点击视口与视图页双击行为一致。四条机制：
    ① **记忆挂视口私有数据**（`mViewportPrivate::getLastMenuTab/getLastPanelKey`，仅后处理3D视口写，
    进程内有效不写会话文件）；
    ② **记录时机=切走前**：`mMenuWidget::slot_recordMenuTabForLeavingViewport` 与
    `mPostInfoHub::slot_recordPanelKeyForLeavingViewport` 挂 `viewportModelAboutToChange`（此刻当前
    视口尚未切换，对一切激活路径生效——点击/视图页双击/程序化/删除转移都记录）。**不要改挂到挂载
    面板或切页签时连续记录**：激活链自己会挂云图面板、跨模式落默认页，那些发生在目标视口已是当前
    之后，连续记录会冲掉目标视口的记忆；
    ③ **"用户切换视口"统一入口** `mViewportModelManager::activateViewportByUser(viewportID,
    fromViewPage)`：激活前后成对发总线 `viewportUserSwitchAboutToActivate/Activated`；点击视口
    （ViewportContainer）与视图页双击（mViewTreeView）都走它。点已激活视口/程序化激活/删除转移
    不发包络——恢复只在包络结束时做（D4）。前处理视口不写记忆不恢复面板；点击不发包络，视图页
    双击发包络但只落页签（D11）；
    ④ **恢复**：菜单栏按 `mViewportContextPolicy::landingTabForUserSwitch` 三级落页签（在栏直切/
    临时页按候选序重插/否则保持切换前页签）；调度中心按 `panelRestoreForUserSwitch` 门据做**编辑态
    重开**——只重挂+绑定当前视口，不 unEdit、不新建（不走 createXxx）。
    **三处登记必须同步**：`mPostPanelCatalog.h`（37 行目录表，无头用例 `PostPanelCatalogTests`
    锁数量）、`mPostInfoHub::buildPanelRegistry`（键→实例访问 37 行 + 21 个可恢复键的编辑态重开
    动作）、PostWindow.md §9（人读口径）；`mountToHost` 挂载自检（登记表查不到键输出警告）兜漏行。
    面板身份用目录表键，不用 objectName。
    E2E：`API_ViewportContext_E2E`（mPostAutoTestAPIRegistrar）单步进程内自走真实链断言 C1–C9，
    样例脚本=mx-autotest 仓 `apps/MxMech/samples/viewport_context_restore.json`；跑法见计划 §3.2
    （MxMech 关闭后正式目录 `MxMech.exe -e <脚本>`，退出码 0=全过；面板逐个 C3 依赖各总线入口有
    接收端，新增面板记得接）。构建注意：`mViewportPrivate` 改过成员布局，全量重编。
22. **坐标系显隐（三类覆盖、显隐态驱动，交互参考部件显隐；2026-11-26，长期口径见此，过程见当月卷）**。
    全局坐标系(-1)、文件坐标系(≤-1001)、用户坐标系(≥1) 三类统一支持显隐。**三轴符号随显隐态
    常显/常隐，选中节点不再自动显隐符号**——原"选中全局坐标系节点即显示、点击其他节点即隐藏"
    （含多选联动）已退役删除；定义点标记保持选中驱动（同屏只亮选中系的点，见第 20 条）。
    **入口**：树右键（子节点 显示当前/隐藏当前/隐藏其他——三类节点皆挂、同类多选批量；根节点
    显示全部/隐藏全部；用户系单选另有 编辑/重命名/复制/删除）+ 用户系保留树勾选框（两入口同态，
    `mPostTreeModel` CheckStateRole 通路不变）。**状态权威**：用户系=面板会话记录 `rec.visible`；
    全局/文件系=`mPostInfoHub::_coordinateVisibleOverride` 覆盖仓（会话级不持久化；无覆盖回落
    `mCoordinateVisibilityPolicy::defaultCoordinateVisible`——全局显/文件隐，文件系求解器坐标系
    数量不定按需显）。单一写入口 `hub setCoordinateVisible(id, visible, fitCamera)`：用户系路由
    面板（轴符号+定义点标记随记录显隐），全局/文件系写仓+树 `applyCoordinateSymbolVisible` 直
    应用（树→渲染直接函数调用，部件显隐同款模式）。fitCamera 仅"显示当前"用户动作置真（显示时
    相机对准该坐标系原点，保留原全局系观感；批量显隐/回放一律不动相机）。**文件坐标系符号**：
    显示时按 `fileCoordinateSystems()` 目录定义 upsert（键 `coordinate_<phyId>`，axes 行主序、
    列=局部轴映射到 `_vec_x/_vec_xy`，`_type` 按 typeIdx，`_depthState=false`）。**视口回放**（两处
    挂钩，均幂等）：任意视口激活（`slot_viewportActivated` ← currentViewportChanged，覆盖导入建
    首视口与页内切换——全局系默认显由此在导入后即上屏）与用户切换包络（`viewportUserSwitchActivated`
    → 树 `replayAllCoordinateSymbols()`；用户系段经面板 `applyAllVisibilityToViewport` 逐记录按态
    回放并清定义点标记；全局/文件系逐键重放/清理），补齐"切回视口只回放正编辑坐标系"的缺口。**跨模型切换**清覆盖仓文件系段（phyId 是当前结果
    目录序，跨结果必错位；切回按默认口径重放）；原 `slot_viewportModelAboutToChange` 跨模型隐藏
    全局符号随选中驱动一并退役（符号 per-viewport 不泄漏，切走不清理）。符号键单源
    `mCoordinateVisibilityPolicy::coordinateSymbolKey`（回归 `PostCoordinateVisibilityPolicyTests`，
    无头）。显隐纯视觉：云图/变形/查询等消费端的坐标系候选与求值不受影响。

## 7. 迁移史（自 MainWindow 析出）

| 批次 | 提交 | 内容 |
|------|------|------|
| 第1批 | （多笔，dc793384 收官） | PostWindow 建库、mPostBrowserWindow+结果创建族 20 文件、菜单贡献者模式、视口菜单联动 |
| 第2批 | 2213b39e | 21 面板族+55 调度函数+21 成员迁入 hub，mInfoWindow 后处理清零 |
| 断链A+B | 81a3fd93 | GUIFoundation 析出（共享 UI 基础设施新 DLL），9 组 UI 件下沉 |
| 断链C | 9dd0956a | dock 编排/树代理/视图功能三件下沉+三处解耦（provider/总线/属性标记） |
| 断链D+E | afd9e9a4 | IPanelHost 接口化+树模型 provider，删 MainWindow 链接，隔离达成 |

---

## 8. 后处理数据迁移正本导读与现状速记（2026-11-19）

> 本模块全部参数面板是后处理数据架构的直接消费方。**凡改动触碰后处理取数（面板读值/工况帧/变量分量/集合/显隐）的，先读本节建立上下文，再查 05 正表对号入座**；冲突口径一律以正本为准，本节只是导读不是正本。

### 8.1 正本在哪

迁移正本不在本仓——本仓只有指针 `docs/后处理数据迁移指针.md`。七篇正本全在 BasicData 仓 `Basic/RebuildBasicData/docs/后处理数据迁移/`：

| 文档 | 一句话定位 |
|---|---|
| 00-决策记录 | 决策口径正本（ADR 风格，A~U 节追加不改旧）：全部裁决、批次落地账、known-diff/断供总账 |
| 01-迁移设计（mxdb优先） | spec 正本：P0 地基→P1 翻译层→P2 影子对账+切源→P3 收编→P4 渲染直连；铁规矩（搬运层只填不读；凡改 GUI 接口有疑问必须先问用户） |
| 02-迁移路线逐步详解 | 人话版讲解（一行 `_nodedata.xyz` 代码贯穿全程） |
| 03-跨仓同步规程 | 十仓改动面总表（RebuildGUI 一仓三分支）、破坏性窗口标准动作 |
| 04-MxNativeReaders 桥接能力盘点 | 商软格式（OP2/RST/ODB/d3plot/H3D）四层证据能力矩阵——商软接入无限期延后，重启时的验收锚点 |
| 05-接口对照正表 | **旧接口→新接口对照正本（W3/W4 迁移依据）**：12 大族对照+断供八族+死面清单+q 33 口全清单+Render 新口速查 |
| 06-断供与恢复点 | 断供八族的恢复施工索引（逐族给 git 基线指针，恢复基线以 git 历史为准） |

背景一句话：mPost\* 老结构（1168 处库外直访+裸指针管理）→ MxPostStruct 新底座，strangler 式换底座，mxdb 路径优先；GUI 面板取数从直摸 db 换成 q 查询门面。

### 8.2 迁移现状（截至 2026-11-19）

- **路线中途大改**（K2，2026-11-11）：P3-b private 化取消，W3/W4 直迁 P4 终态；**push 点后移到 mPost\* 消费面清零后七仓协调一次推齐——全部迁移提交仍在本地未 push**。
- **主体战役已打完**：X1 删除批（11-18）删掉 BasicData PostData db 数据族 49 文件、PostBridge 搬运层（MxProjector/影子对账器）、Render 旧桥、本仓 native/vtk 两 IO 目录（NativeReadersIO/VtkIO/mIONativeFile）、mMxdbThread legacy 链、全部探针；grep 终验五标识符四仓生产代码零命中。
- **新架构在位**：`q`（PostCorpusQuery，PostSourceBridge）冻结面 v1.7 共 33 口；配套 PostSetStore（集合五族）、PostFaceRefTranslator（面拾取翻译）、Render V2 代理+`IPostPartStateEditor` 显隐编辑口。本仓领取面=`MIOFile::findPostCorpusQuery(postName)`（src/PostIOFile/mIMxdbFileNewChain）。
- **2026-11-19 两件事**：①删除后手测红修复批——R2 模型树部件全空修复（q v1.7 partName，用户已两轮复核通过）、R1 剖切/等值面变形基准修复（快照变形系数传入，"恒 (1,1,1)"known-diff 销账；值选择最近登记继承；**R1 七项手测复核进行中**，清单=00 决策记录 U5）；②第二次合流 merge2 三仓全绿。
- **断供八族等 W3/W4 恢复**：native、vtk、201/202 旧格式、H3D 导出、墙渲染、写回显示三件、三族角点、H2 弹窗——入口保留报错不崩；恢复=直迁终态不是复原旧链，恢复点索引=06。

### 8.3 面板开发最常踩的口径（详目必读 05"注意事项"列）

1. minMax 序：q 给 {min,max}，旧口返回 <max,min>，消费侧要翻回；`ValueView::empty()`=未登记/未装载，不是值 0。
2. 键域：节点域=连续号、单元域=真实单元号；缺键缺省 -1（旧口 0）。
3. 位移族不走 valueAt（恒空），走 `node(真实号).displacement(f)`；V 部（虚部）q 无口（known-diff H，虚部按 0 折算）。
4. 帧名=工况内 1 起序号生成（q 元数据不携带旧链文件帧名）；帧号表 `frames().ids()` 号不连续如实上报（含派生帧、墓碑不上表），勿假设连续；总帧数用 `ids().size()` 不是 `count()`。
5. 值行 float 承载对旧 double（1e-6 相对容差内同值）；登记态接口 `getResultVarNameByFrameID` 严禁换到 metadata 名表（那是登记态不是元数据）。
6. 显隐写族走 `setPostEleVisualDispatch` 族分派件到 Render 编辑口，db 直写已不存在；帧表扇出上界=`corpus->maxFrameId()`（含派生帧段）。
7. 集合五族读写走 PostSetStore（`findPostSetStore`）；面拾取翻译走 PostFaceRefTranslator/`getCellFaceBySurfaceId`，不再经 db 面表。

### 8.4 日志卷（PostWindow-log/当月卷）近期条目与迁移线的关系（新人交接先读）

日志卷 PostWindow-log/2026-11.md 中 2026-11-16~11-19 的"后处理取值链路优化"各行（IPostValueProvider 统一取值、mMxdbThread 死精度镜像坍缩、mIONativeFile 值列压缩、键域归一等）落在**团队线**（htx_dev_base→dev_base 主干，如 1ba207e20）。迁移线 merge2 合流时，其中依赖已删旧链（native/vtk/201-202 legacy 读链）的部分按断供决策拦下——账目正本=00 决策记录 U3（合流损耗清单九类）与 06 各族。**读这些条目时注意：凡涉及 native/vtk/legacy 链的做法，其代码在当前树已不存在（随 X1 删除），四仓遇到同形态以 05"死面"节坍缩口径为准，不要按优化批条目推断当前行为。**

---

## 9. 后处理面板现状（2026-11-26 盘点，视口上下文恢复计划提交 1）

> 调度中心 `mPostInfoHub` 共 37 个面板成员。本节是唯一口径：新增/退役面板必须同步更新本表
> 与 `mPostPanelCatalog.h`（目录表），否则视口上下文恢复与 E2E 会漂移。入口列写"用户怎么打开"。

### 9.1 界面在用——可恢复参数面板（21 个，视口上下文恢复的覆盖范围）

| 面板 | 键（目录表） | 入口 |
|---|---|---|
| 云图 | cloud | 结果页"云图"按钮 / 树云图节点 / 激活链默认挂载 |
| 向量图 | vectorplot | 结果页"向量图"按钮（clickPostVectorPlotSig） |
| 变形控制 | deformation | 云图页"变形控制"按钮 / 云图面板齿轮（clickDeformationSig） |
| 等值面图 | isosurface | 结果页"等值面图"按钮（clickIsosurfacePanelSig）/ 树等值面节点 |
| 阵列与回转 | parray | 菜单栏"功能阵列"（clickPostParrayMimageSig）/ 树节点 |
| 爆炸视图 | explode | 菜单栏"爆炸视图"（clickPostExplodeSig）/ 树节点 |
| 截面剖切 | sectioncut | 结果页"截面剖切"按钮（clickPostSectionCutSig） |
| 截面力 | sectionforce | 菜单栏"截面力"（树侧路由）/ 树节点 |
| 测量工具 | measure | 菜单栏"测量工具"（clickPostMeasureToolSig）/ 树测量子节点 |
| 标签 | tag | 结果页"标签"按钮（clickPostTagSig）/ 树标签子节点 |
| 查询 | query | 结果页"查询"按钮（clickPostQuerySig） |
| 高级查询 | advancedquery | 云图页"高级查询"按钮（clickAdvancedQuerySig） |
| 曲线提取 | curveextract | 结果页"曲线提取"按钮（clickPostCurveExtractSig） |
| 分析报告 | export | 菜单栏"导出Word"/树报告节点（clickPostExportWordSig 等） |
| 步序列 | stepsequence | 结果页"步序列"按钮（clickPostStepSequenceSig） |
| 包络 | envelope | 结果页"包络"按钮（clickPostEnvelopeSig） |
| 线性叠加 | linear | 菜单栏"线性叠加"/树节点（clickLinearSuperpositionSig） |
| 标量运算 | scalar | 菜单栏"标量运算"/树节点（clickScalarOperationSig） |
| 流线图 | streamline | 菜单栏"流线图"/树节点（clickStreamLineSig） |
| 集合 | set | 模型页"集合"组按钮（clickPostSetSig）/ 树集合子节点 |
| 坐标系 | coordinate | 模型页坐标系三按钮（clickPostCoordinateCreateSig）/ 树坐标系子节点 |

### 9.2 界面在用——工具类面板（3 个，视口上下文恢复明确不恢复）

| 面板 | 键（目录表） | 入口 | 不恢复的理由 |
|---|---|---|---|
| 自定义截屏 | customscreenshot | 主页"自定义截屏"按钮（clickCustomScreenshotSig） | 框选动作入口，跨视口自动回到框选态不合适 |
| 视频导出 | customvideo | 结果页"视频导出"按钮（clickPostExportVideoSig）/动画页自定义视频 | 导出动作入口 |
| 对比视频 | compvideo | 菜单栏"对比视频"（clickPostCompVideoSig）/ 树节点 | 绑定独立视频格视口，形态独立 |

### 9.3 入口已隐藏 / 走不到（13 个，代码保留、目录表记为已退役）

| 面板 | 键（目录表） | 现状 |
|---|---|---|
| 动画 | animation | 入口按钮 2026-11-19 隐藏；init 已掏空；Ctrl+G 仍注册（摘除见修改记录） |
| 自定义动画 | generateanimation | 同上，动画页隐藏 |
| 切面图 | section | 入口隐藏，函数空体 |
| 后处理曲线 | curve | 入口只在注释页（不在页签候选），走不到 |
| 注释 | note | 信息标签以弹窗形态在用（openNotesAsDialog），不进 Info dock |
| 路径 | path | 树节点入口已随派生系去耦走不到 |
| 结果路径 | resultpath | 入口走不到 |
| 路径贡献量 | pathcontribution | 入口走不到 |
| 旧矢量图 | vector | 云图页"矢量图"入口走不到（vectorplot 为现役） |
| 二维线 | line | 注释页走不到 |
| 二维箭头 | arrow | 注释页走不到 |
| 二维文本 | text | 注释页走不到 |
| Log | log | 注释页走不到 |

---

## 修改记录（已按月分卷归档）

自 2026-11-21 起，《修改记录》不再存放于本文件，按月分卷归档于 `src/PostWindow/PostWindow-log/`（每月一卷，文件名 `YYYY-MM.md`）：

- **登记**：每次修改合入前，在**当月卷**文末表格追加一行条目（格式不变：日期/提交/修改摘要）；当月卷不存在时照抄上月卷表头新建；
- **结论入正文、过程入日志**：条目中具有长期价值的口径/不变量/踩坑，随同一笔改动提炼进本文件对应节（§2 信号契约、§6 踩坑、§8 迁移口径），日志卷只留过程细节；
- **查询**：查历史按关键词/日期 grep 对应月卷，不要整读；
- **守卫联动**：隔离守卫检查3已改指当月卷——任一源文件晚于当月卷即拦截，登记后自然通过（`bash scripts/check_postwindow_isolation.sh`）。
