#pragma once
#include "mCommon_global.h"
#include "mOutputMessage.h"
#include "mModelEnum.h"
#include "mPhysicalFieldEnum.h"
#include "mModelStruct.h"

//QT
#include <QObject>
#include <QTreeWidgetItem>
#include <set>
#include <qvector.h>
#include <qvector3d.h>

namespace MechCommon
{
	class COMMON_EXPORT mMechGlobalSignals : public QObject
	{
		Q_OBJECT
	public:
		/*
		* 获取单例指针
		*/
		static mMechGlobalSignals* getInstance();

		//模型树右键
		bool _isTreeRight;
	private:
		/*
		* 默认构造函数
		*/
		mMechGlobalSignals() = default;

	private:
		//单例指针
		static mMechGlobalSignals* _instance;

	signals:

		/*
		* 主动发送切换拾取模式(0://智能拾取;1:// 几何点 2://几何边 3:几何面;4:// 几何体;5:// 网格点;6:// 网格线;7:// 网格面; 8:// 网格单元
		*/
		void activePickSig(int pickFilter);

		/*
		* 用户切换视口包络（成对发出，由 mViewportModelManager::activateViewportByUser
		* 在激活前/后各发一次，参数=目标视口全局ID；点击已激活视口、程序化激活
		* （activateViewportByID）、删除后的激活转移都不发）。
		* 记录时机不在此包络——"切走前存上下文"挂在 viewportModelAboutToChange（切走
		* 前信号对一切激活路径生效）；本包络只承载"切换完成后按目标视口记忆恢复"
		* （菜单栏落页签 / 调度中心重开面板）。跨模块信号经总线，符合 PostWindow.md §2
		*/
		void viewportUserSwitchAboutToActivate(int viewportID);
		void viewportUserSwitchActivated(int viewportID);

		/*
		* 当前视口/模型即将切换：由视口模型管理器在切换内部状态（当前模型/视口指针）之前发出，
		* newViewportID 为即将激活的视口全局ID（模型切换/删除等目标视口未知场景传 -1）。
		* 与 currentViewportChanged 的关键区别：后者发出时当前模型已完成切换，
		* 需要以"旧当前模型"为落盘目标的接收者（如通用拾取控件，commit 按 getCVM 写入）
		* 必须在本信号中完成提交，否则旧模型拾取数据会写入新模型
		*/
		void viewportModelAboutToChange(int newViewportID);

		/*
		* 显示信息到状态栏，永不消失
		*/
		void outputPermanentInfoSig(const QString& msg);

		/*
		* 创建集合成功信号
		*/
		void createUpdateSetSig(bool isCreate, int setID);

		/*
		* 创建坐标系成功信号
		*/
		void createUpdateCoordinateSig(bool isCreate, int coordID);

		/*
		* 创建函数成功信号
		*/
		void createUpdateFunctionSig(bool isCreate, int funcID);

		/*
		* 创建截面形状成功信号
		*/
		void createUpdateSectionShapeSig(bool isCreate, int sectionshapeID);

		/*
		* 创建分析工况成功信号
		*/
		void createUpdateCaseSig(bool isCreate, int caseID);

		/*
		* 创建载荷成功信号
		*/
		void createUpdateLoadSig(bool isCreate, int loadID);

		/*
		* 创建边界成功信号
		*/
		void createUpdateBoundarySig(bool isCreate, int boundaryID);

		/*
		* 创建连接成功信号
		*/
		void createUpdateConnectorSig(bool isCreate, int connectorID);

		/*
		* 创建接触成功信号
		*/
		void createUpdateContactSig(bool isCreate, int contactID);

		/*
		* 批量创建接触
		*/
		void batchCreateContactSig(std::vector<int> ids);

		/*
		* 连接副名称更新
		*/
		void updateConnectingDeputyName(int connid, QString newname);

		/*
		* 创建材料成功信号
		*/
		void createUpdateMaterialSig(bool isCreate, int matID);

		/*
		* 创建属性成功信号
		*/
		void createUpdatePropertySig(bool isCreate, int propertyID);

		/*
		* 更新材料模块菜单
		*/
		void updateMaterialMenuSig(int matID);
		
		/*
		* 创建三维结果信号
		*/
		void create3DResultSig();

		/*
		* 菜单栏点击三维结果
		*/
		void click3DResultSig();

		/*
		* 菜单栏点击曲线
		*/
		void clickPostCurveSig();

        /*
        * 曲线页点击表格（曲线数据表格窗口）
        */
        void clickShowTableDataSig();

        /*
        * 曲线显隐变化后刷新曲线显示
        */
        void clickUpdateCurveDisplaySig();

        /*
        * 曲线页点击曲线样式
        */
        void clickCurveStyleSig();

        /*
        * 结果页NVH诊断优化：传递路径贡献量
        */
        void clickPathContributionSig();

        /*
        * 动画页帧控制：第一帧/上一帧/下一帧/最后一帧
        */
        void clickAniFirstFrameSig();
        void clickAniPrevFrameSig();
        void clickAniNextFrameSig();
        void clickAniLastFrameSig();

        /*
        * 动画页播放控制：播放暂停开关/动画参数区启用状态
        */
        void clickAniPlaySig(bool isrun);
        void clickAniSetStatusSig(bool isEnable);

        /*
        * 动画页渲染设置：渲染范围/循环播放/失效单元隐藏/动画速率
        */
        void clickAniSetRenderRangeSig(const QString& type);
        void clickAniSetLoopPlaySig(bool istrue);
        void clickAniSetHideFailedElementSig(bool checked);
        void clickAniSetFrameRateSig(int fr);

        /*
        * 动画页输出：导出视频/自定义视频
        */
        void clickAniExportVideoSig();
        void clickCreateCustomVideoSig();

        /*
        * 云图页查询：显示值/隐藏值/隐藏全部/高级查询
        */
        void clickCloudShowValueSig();
        void clickCloudHideValueSig();
        void clickCloudHideAllSig();
        void clickAdvancedQuerySig();

        /*
        * 云图页过滤：启动过滤(min,max,规则)/清空过滤
        */
        void clickCloudStartFilterSig(QString min, QString max, QString type);
        void clickCloudClearFilterSig();

        /*
        * 云图页导出过滤后模型STL（文件路径由发起方选定）
        */
        void clickExportFilterSTLSig(QString fileName);

        /*
        * 截屏双钮（主页视图区）：快速截屏/自定义截屏
        * （接收端mPostInfoHub，经总线解耦MainWindow->PostWindow）
        */
        void clickAniQuickScreenshotSig();
        void clickCustomScreenshotSig();

        /*
        * 命令行导入成功后自动快照（带求解目录路径）
        */
        void clickAniQuickScreenshotPathSig(const QString& path);

        /*
        * 前处理树入口的注释/3D结果创建（结果树右键"标注"、导入后处理结果）
        */
        void clickCreateNoteSig(int caseid);
        void clickCreate3DResultSig(bool isRead, int caseid);

        /*
        * 主窗口resize/move：重绘自定义截屏框
        */
        void requestRepaintRecordWindowSig();

        /*
        * 参数栏总复位时连带复位后处理面板（路径拾取态等，
        * 接收端mPostInfoHub::uneditPath，直连保持原同步语义）
        */
        void requestUneditPostPanelsSig();

        /*
        * 前处理树信号挂起/恢复（mViewTreeFunction 视口激活操作包裹用；
        * 接收端mBrowserWindow直连到树视图 disconnectSig/connectSig，保持同步语义）
        */
        void suspendBrowserTreeSig();
        void resumeBrowserTreeSig();

        /*
        * 打开后处理结果文件：云图结果 / 曲线结果
        * （入口：主页文件菜单"后处理"子菜单与主页"后处理"按钮，
        *   执行方：mPostBrowserWindow——后处理树建/删入口所在）
        */
        void clickOpenPostCloudFileSig();
        void clickOpenPostNVHFileSig();

        /*
        * 后处理结果树整体刷新（导入/删除模型后；发送方mPost3DResult等，
        * 接收方PostWindow侧mPostBrowserWindow）
        */
        void updateResultTreeSig();

        /*
        * 后处理结果文件导入失败（异步解析失败/结果库无效；发送方mPost3DResult，
        * postModelID 为导入启动时捕获的宿主后处理模型ID——失败瞬间当前模型可能已漂移）。
        * 接收方：会话恢复协调器mPostSessionCoordinator（恢复中跳过该条继续推进，
        * 无参旧槽连接兼容）、后处理树窗口mPostBrowserWindow（回滚槽回收创建漏斗
        * 新建的空模型树）。异步失败时 key 级作废通知见 postResultCreateFailedSig
        */
        void postResultImportFailedSig(int postModelID);

        /*
        * 菜单栏导出Word
        */
        void clickPostExportWordSig();

        /*
        * 菜单栏功能阵列
        */
        void clickPostParrayMimageSig();

        /*
        * 菜单栏功能阵列
        */
        void clickPostCompVideoSig();

        /*
        * 菜单栏结果页视频导出（对比视频左侧入口；打开自定义视频面板，
        * 与动画页"自定义视频"同一 mPostCustomVideoPanel 链路）
        */
        void clickPostExportVideoSig();

        /*
        * 对比视频-独立视口形态（图表卡片同款"信号请求+主窗口代办"模式）：
        * PostWindow 侧 mVideoWindow 不依赖 MainWindow，建/关视口格子经此请求；
        * 外部删除（视图树删节点）回落时经 sig_videoViewportClosed 通知面板回弹
        */
        void sig_requestVideoViewportOpen();
        void sig_requestVideoViewportClose();
        void sig_videoViewportClosed();

        /*
        * Python 批量命令功能4（API_View_CreateCaseMatrix，mPostBatchAPIRegistrar）：
        * 新建视图页并切换（同线程直连=同步执行，返回前页已就绪）；pageName 空=
        * 视图树自动命名"视图页-N"。主窗口接线到视图树 createPageAndGetId+switchToPage
        */
        void sig_requestCreateViewPage(const QString& pageName);

        /*
        * Python 批量命令功能4：设置当前视图页布局（layoutIndex=视图布局表下标，
        * 与 mCenterMainWindow 布局网格按钮同口径）；-1=不动作
        */
        void sig_requestSetViewPageLayout(int layoutIndex);

        /*
        * 菜单栏爆炸视图
        */
        void clickPostExplodeSig();

        /*
        * 菜单栏测量工具视图
        */
        void clickPostMeasureToolSig();

        /*
        * 菜单栏截面力
        */
        void clickPostSectionForceSig();

        /*
        * 菜单栏曲线提取（结果分析组，参数面板）
        */
        void clickPostCurveExtractSig();

        /*
        * 菜单栏查询（结果分析组，V1.3 查询参数面板，≠既有"高级查询"clickAdvancedQuerySig）
        */
        void clickPostQuerySig();

        /*
        * 菜单栏截面剖切（结果页空间显示组，参数面板）
        */
        void clickPostSectionCutSig();

        /*
        * 菜单栏步序列（结果页工况组，V1.3 派生工况参数面板，≠云图派生旧线性叠加 clickLinearSuperpositionSig）
        */
        void clickPostStepSequenceSig();

        /*
        * 菜单栏包络（结果页工况组，V1.3 包络派生工况参数面板）
        */
        void clickPostEnvelopeSig();

        /*
        * 菜单栏向量图（结果页结果图形组，V1.3 向量参数面板，≠云图派生旧矢量图 clickVectorSig）
        */
        void clickPostVectorPlotSig();

        /*
        * 菜单栏模态贡献量分析（曲线页诊断组，唯一入口）：唤醒 NVHToolSet 独立
        * 窗口页（mPostInfoHub::createModalContribution→activateDock；
        * add-nvh-toolset-window-page 2026-11-16 裁定，参数栏嵌入链已下线）
        */
        void clickPostModalContributionSig();

        /*
        * 菜单栏面板贡献量分析（曲线页诊断组，唯一入口）：唤醒 NVHToolSet 独立
        * 窗口页并切面板外壳页（mPostInfoHub::createPanelContribution→宿主切页
        * +activateDock；openspec add-panel-contribution-analysis 6.1）
        */
        void clickPostPanelContributionSig();

        /*
        * 菜单栏节点贡献量分析（曲线页诊断组，唯一入口）：唤醒 NVHToolSet 独立
        * 窗口页并切节点外壳页（mPostInfoHub::createNodeContribution→宿主切页
        * +activateDock；openspec add-node-contribution-analysis D2 / D10）
        */
        void clickPostNodeContributionSig();

        /*
        * 菜单栏路径结果显示
        */
        void clickPostResultPathSig();

        /*
        * 菜单栏点击注释
        */
        void clickPostNoteSig();

        /*
        * 菜单栏点击标注
        */
        void clickPostLabelSig();

        /*
        * 菜单栏点击标签（结果页签·结果分析组，≠既有"标注"的 clickPostLabelSig）
        */
        void clickPostTagSig();

		/*
		* 菜单栏点击路径
		*/
		void clickPathSig();

		/*
		* 点击动画信号（1:一键生成 2:自定义）
		*/
		void clickAnimationSig(int type);

		/*
		* 创建动画信号（1:一键生成 2:自定义）
		*/
		void createAnimationSig(int type);

		/*
		* 生成视频信号（快捷键 Ctrl+Shift+V）：触发报告面板导出动画视频
		* （与"导出分析报告→导出动画"按钮同链，AVI/GIF/MPEG/MP4/H3D）
		*/
		void clickExportVideoSig();

		/*
		* 隐藏单元信号（快捷键 Ctrl+D 后处理支路）：广播给 PostWindow 版
		* mPostDisplayMenuFunction::slot_maskModel（与"隐藏当前"按钮同链）。
		* MainWindow 版 mDisplayMenuFunction::slot_maskModel 的后处理分支已随
		* X1 件2（31a6be7f7，db 库族退役）坍缩早退，快捷键需双路分发：
		* 前处理走 MainWindow 版（直调），后处理走本信号。双侧均按当前视口
		* 自门控（getPre/PostRenderWidget 非本类视口时为空），不会同时生效
		*/
		void clickHideElementSig();

		/*
		* 点击线性叠加信号
		*/
		void clickLinearSuperpositionSig();

		/*
		* 点击标量运算信号
		*/
		void clickScalarOperationSig();

		/*
		* 模型颜色渲染模式切换信号（视图工具栏"模型颜色"下拉菜单；2026-11-23 接入）。
		* mode：0=按部件/1=按材料/2=按属性（与 mPostGUIData::_modelColorMode 同号）。
		* 发射端 MainWindow 工具栏按钮，接收端 mPostDisplayMenuFunction——写当前后处理
		* 模型 guidata 并在云图未着色时立即应用渲染；云图着色中仅记录（点"清除渲染"
		* 后按新模式显示）
		*/
		void clickPostModelColorSig(int mode);

		/*
		* 模型颜色渲染模式变更通知（方向与 clickPostModelColorSig 相反；2026-11-23 接入）。
		* PostWindow 在模式落定（点击应用/云图面板按模型激活回读）时发射，MainWindow
		* 收到后同步工具栏菜单勾选态。mode 值域同上
		*/
		void postModelColorChangedSig(int mode);

		      /*
		      * 点击切面图信号
		      */
        void clickSectionSig();

        /*
        * 点击等值面图信号
        */
        void clickIsosurfaceSig();

        /*
        * 点击等值面图信号（结果页工具栏：打开等值面参数面板，作用于当前激活
        * 云图视口，不建树节点；树节点创建入口仍走 clickIsosurfaceSig）
        */
        void clickIsosurfacePanelSig();

        /*
        * 点击变形控制信号（打开变形控制参数面板）
        */
        void clickDeformationSig();

        /*
        * 创建云图缓存树节点信号（viewName-云图视口名 presetIndex-缓存快照索引，负 phyID 子节点）
        */
        void createCloudPresetSig(QString viewName, int presetIndex);

        /*
        * 点击矢量图信号
        */
        void clickVectorSig();

        /*
        * 点击流线图信号
        */
        void clickStreamLineSig();

        /*
        * 点击分区信号
        */
        void clickPartitionSig();

        /*
        * 点击集合信号
        */
        void clickPostSetSig();

        /*
        * 模型页按类型创建集合信号（setType 按原型按钮序：0 部件集/1 节点集/2 单元边集/
        * 3 单元面集/4 单元集，接收槽内映射到集合面板类型下拉）
        */
        void clickPostSetCreateSig(int setType);

        /*
        * 模型页创建后处理坐标系信号（coordType：0 直角/1 柱/2 球，
        * 对应 MxFunctions::CoordinateType Cartesian/Cylindrical/Spherical，供后续接线）
        */
        void clickPostCoordinateCreateSig(int coordType);

        /*
        * 点击二维线信号
        */
        void clickLineSig();

        /*
        * 点击箭头信号
        */
        void clickArrowSig();

        /*
        * 点击文本信号
        */
        void clickTextSig();

        /*
        * 点击Log信号
        */
        void clickLogSig();

		/*
		* 创建线性叠加节点信号
		*/
		void createLinearSuperpositionSig();

		/*
		* 创建标量运算视口信号
		*/
		void createScalarOperationViewport(QString viewport);

		/*
		* 创建标量运算节点信号
		*/
		void createScalarOperationSig();

		 /*
		* 创建切面图节点信号
		*/
        void createSectionSig();

        /*
       * 创建集合节点信号
       */
        void createPostSetSig();

        /*
        * 创建等值面图节点信号
        */
        void createIsosurfaceSig();

        /*
        * 创建矢量图节点信号
        */
        void createVectorSig();

        /*
        * 创建流线图节点信号
        */
        void createStreamLineSig();

  /*
  * 创建曲线信号
  */
  void createCurveSig();

		/*
		* 创建路径信号
		*/
		void createPathSig();

        /*
        * 创建二维线节点信号
        */
        void createLineSig();

        /*
        * 创建箭头节点信号
        */
        void createArrowSig();

        /*
        * 创建导出Word报告节点信号
        */
        void createExportWordSig();

        /*
        * 创建文本节点信号
        */
        void createTextSig();

        /*
        * 创建Log节点信号
        */
        void createLogSig();

		/*
		* 创建三维结果视口
		*/
		void create3DResultViewport(QString viewportName); 

		/*
		* 创建动画视口（FR-01/FR-05 单视口形态：语义为"进入动画模式"，viewportName
		* 已是云图视口名，不再派生/创建第二视口）
		*/
		void createAnimationViewport(QString viewportName, int type);

		/*
		* 重算后处理 Ribbon 页启停（"结果/云图/动画"页 enable 态）。FR-01/FR-05 单视口
		* 形态下动画在云图视口就地生成/播放、全程无视口切换——原依赖 currentViewportChanged
		* 触发的"动画"页启停重算改为生成/删除收尾显式发射本信号（mMenuWidget 消费）
		*/
		void refreshPostMenuEnableSig();

		/*
		* 创建线性叠加视口
		*/
		void createLinearViewport(QString viewportName);

		/*
		* 设置动画菜单栏禁用状态
		*/
		void setAnimationMenuStatus(bool isenable);

		/*
		* 传递postrender发出的信号传到动画界面
		*/
		void updateAnimationPanelSigManger(int f);

		/*
		* 更新三维结果
		*/
		void update3DResultMenu(QString viewport);

		/*
		* 高级查询切帧信号
		*/
		void changedFrame(int f);

		/*
		* 云图面板切帧信号
		* 用于通知标注面板等跟随云图当前帧刷新
		*/
		void postCloudFrameChanged(int f);

		/*
		* 更新三维结果菜单界面
		*/
		void updateResultMenuGUI();

		/*
		* 更新三维结果信息页界面
		*/
		void updateResultInfoGUI();

		/*
		* 更新后处理视口名称
		*/
		void updatePostViewName(QString name);

		/*
		* 更新后处理模型树
		*/
		void updatePostModelTree();

		/*
		* 后处理测量记录变更（测量工具面板镜像写回数据管理器后发射；
		* 后处理树"测量"分支据此同步子节点）
		*/
		void postMeasureRecordsChangedSig();

		/*
		* 后处理测量编辑对象变化（测量工具面板选中切换/新建登记/删除回落后发射；
		* 参数=当前编辑记录 id（-1 无编辑对象）。后处理树"测量"分支高亮据此跟随
		* ——V1.3"延迟切换后高亮与编辑对象一致"）
		*/
		void measureEditingChangedSig(int recordId);

		/*
		* 后处理标签编辑对象变化（标签面板列表行选中/树节点点击/新建登记后发射；
		* 参数=当前编辑记录 id（-1 无编辑对象）。后处理树"标签"分支高亮据此跟随，
		* 与"测量"分支同款口径——面板当前记录与树选中项恒一致）
		*/
		void tagEditingChangedSig(int recordId);

		/*
		* 后处理标签记录变更（结果标签面板记录结构变化[新建/转正/删除]后发射；
		* 后处理树"标签"分支据此重建子节点）
		*/
		void postTagRecordsChangedSig();

		/*
		* 移除后处理模型树根（后处理树模型独立后，前处理侧删除后处理模型时
		* 经本信号请求后处理树移除对应根节点；参数为模型数据ID）
		*/
		void removePostModelTreeSig(int modelDataID);

		/*
		* 计算完成跳转后处理：携带结果文件路径列表请求打开后处理
		* （新建后处理模型+树+视口 → 导入结果 → 视口激活自动切换 Ribbon/dock 到后处理模式）。
		* 由求解接入方在计算完成回调中 emit；若发自非UI线程，接收端为Auto连接会排队到主线程执行
		*/
		void solveFinishedSig(const QStringList& resultFilePaths);

		/*
		* 幂等跳转到后处理结果（"再次跳转"接口）：resultKey 为结果跳转注册表的实例key
		* （创建实例的modelDataID十进制串，见 PostCommon::IPostResultService），
		* resultFilePaths 为导入回退用的完整文件列表。接收端（后处理树窗口）查结果跳转注册表：
		* 命中→激活已创建的云图视口（不重复建模型/导入，结果文件已更新时删旧重建）；
		* 未命中→回退为 solveFinishedSig 同款"新建+导入"并登记新key
		*/
		void requestShowPostResultSig(const QString& resultKey, const QStringList& resultFilePaths);

		/*
		* 后处理实例失效通知：后处理侧某结果实例（resultKey，见 PostCommon::IPostResultService）
		* 被删除或登记失效时发射。接收方（前处理）应作废保存的同值key（入口置灰/标记失效）。
		* 触发边界：模型删除（含showPostResult存在性校验发现模型已删）时发射；
		* 结果文件mtime变化"删旧重建该key实例"（key保留）不发；进程退出不发（key契约进程内）
		*/
        void postResultRemovedSig(const QString& resultKey);

        /*
        * 后处理实例创建失败通知（key级）：异步导入解析失败且回滚整个新建模型时，
        * 由 mPostBrowserWindow 回滚槽对被作废的每个key发射（先于 postResultRemovedSig）。
        * 与 postResultRemovedSig 的语义区分：本信号="该实例的异步导入失败"（前处理提示
        * "结果导入失败"）；postResultRemovedSig="实例已被删除"（入口置灰）。两信号相伴
        * 到达、收到任一即作废key；仅"异步导入失败"场景有本信号
        */
        void postResultCreateFailedSig(const QString& resultKey);

		/*
		* 更新动画菜单栏界面
		*/
		void updateAnimationMenuGUI(QString view);

		/*
		* 更新动画失效单元隐藏开关界面
		*/
		void updateAnimationHideFailedElementGUI(bool checked);

		/*
		* 更新动画参数页界面
		*/
		void updateAnimationInfoGUI();

		/*
		* 设置动画输出视口
		*/
		void setAnimationOutputViewport(QString view);

		/*
		* 动画输出时暂停动画
		*/
		void pauseAnimation();

		/*
		* 更新三维结果
		*/
		void updateFreeNodeBtnStatus(bool isDisabled);

		/*
		* 切换菜单栏窗口
		*/
		void switchMenuBarWindow(const QString& name);

		/*
		* 材料属性可用性
		*/
		void disableAllMaterialProps(bool on);

		/*
		* 创建网格(全局尺寸)成功信号
		*/
		void createUpdateGlobalDimSig(bool isCreate);



		/*
		* 创建网格(体网格)成功信号
		*/
		void createUpdateMeshSig(bool isCreate,int meshPanelID);

		/*
		* 创建网格操作节点成功信号
		*/
		void createUpdateMeshOptSig(bool isCreate,int meshPanelID);

		/*
		* 视图事件过滤器
		*/
		void signal_osgWidgetEvent(QEvent* event);

		/*
		* 获取屏幕绘制曲线的点坐标
		*/
		void signal_GeoDividerLineData(QVector<QVector3D>);

		/*
		* 模型树状态更新
		*/
		void updateBrowserTreeStatus(MxFunctions::PhysicalFieldType, QHash<int, MxFunctions::BrowserTreeStatus>);

		/*
		* 后处理模型树状态更新
		*/
		void updatePostBrowserTreeStatus(MxFunctions::BrowserTreeType, int phyID, int caseID, MxFunctions::BrowserTreeStatus statu);

		/*
		* 信息输出表格更新
		*/
		void updateOutPutInfoTable(const QHash<QString, QSet<int>>&, const QList<outputInfoData>&);

		/*
		* 常态信息表格更新
		*/
		void updataNormalInfo(QList<outputInfoData>&);

		/*
		* 重命名，改变信息输出表格
		*/
		void resetNameUpdateOutPutInfoTable(const QString& module, const int& phyID, const QString& newName);

		/*
		* 单位系统切换
		*/
		void switchUnitSystem();

		/*
		* 单位制切换
		*/
		void unitSystemChanged(int);
		void angleUnitChanged(int);
		void speedUnitChanged(int);
		void tempUnitChanged(int);

		/*
		* 模型树选中状态改变
		*/
		void browsertreeSelectedChanged(const QList<mItemKey>& items, bool valid);

		/*
		* 重新点击树上节点
		*/
		void clikNodesOnTree(bool clearPicked);

		/*
		* 清空截面形状视图
		*/
		void clearGeoWidget();
		
		/*
		* 相同网格类型的交集，更新状态
		*/
		void updateMeshStatus();

		/*
		* 删除几何，更新网格子节点列表
		*/
		void updateMeshList(std::map<int, std::set<int>> map);

		/*
		* 导入几何模型，更新状态
		*/
		void updateStatusImportGeo();

        /*
        * 删除模型树几何节点
        */
        void deleteGeoTree(std::set<int> partIds);

        // 写文件前通知界面做准备（无参数）
        void requestPrepareWriteFile();
	};
}
