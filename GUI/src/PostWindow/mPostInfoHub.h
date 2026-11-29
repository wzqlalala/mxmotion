#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

#include <memory>
#include <set>
#include <functional>
#include <QWidget>
#include <QObject>
#include <QHash>
#include <QStringList>

#include "mpostwindow_global.h"

//兼容：本库代码引用库外 MechMainWindow 命名空间符号（mPanelBase/FoldSection 等）；
//空定义保证未包含MechMainWindow头文件的编译单元中该命名空间亦已声明（命名空间定义可合并）
namespace MechMainWindow { class mFramelessDialog; }
using namespace MechMainWindow;


class QComboBox;

namespace PostWindow
{
	class mPostCurvePanel;
	class mPostExportWordPanel;
	class mPostParrayMimagePanel;
	class mPostCompVideoPanel;
	class mPostResultPath;
	class mPostTransferPathAnalysis;

	class mPost3DResultPanel;
	class mPostAnimationPanel;
	class mPostGenerateAnimationPanel;
	class mPostCustomScreenshotPanel;
	class mPostCustomVideoPanel;
class mPostAdvancedQueryPanel;
	class mPostCurveExtractPanel;
	class mPostQueryPanel;
	class mPostSectionCutPanel;
	class mPostStepSequencePanel;
	class mPostEnvelopePanel;
	class mPostVectorPlotPanel;
class mPostLinearSuperpositionPanel;
	class mPostScalarOperationPanel;
	class mPostIsosurfacePanel;
	class mPostDeformationPanel;
	class mPostSectionPanel;
	class mPostVectorPanel;
	class mPostStreamLinePanel;
	class mPostSetPanel;
	class mPostNotesPanel;
	class mPostExplodePanel;
	class mPostMeasureTool;
	class mPostTagPanel;
	class mPostSectionForce;
	class mPostCoordinatePanel;
	class mPostPathPanel;
	class mPostLinePanel;
	class mPostArrowPanel;
	class mPostTextPanel;
	class mPostLogPanel;

	/*
	* 后处理信息面板集线器（自 mInfoWindow 增量迁出，居 PostWindow）
	*
	* mInfoWindow 是 Info dock 的容器与前处理参数面板调度者，其中寄生的后处理
	* 面板调度（面板懒创建+显示+初始化）逐步迁入本类——面板类迁入PostWindow后
	* mInfoWindow（留居MainWindow）不得再include其头（否则MainWindow->PostWindow
	* 反向include成循环链接）。
	*
	* 迁移地图（源 mInfoWindow.cpp，按族渐进迁入）：
	*   第1批  结果创建族/编辑族/路径贡献量族（createCurve/createExportWord/
	*          createParrayMimage/createCompVideo/editCurve/editExportWord/
	*          createResultPath/三个贡献量/updateDisplayCurve/showTableData）
	*   第2批  动画族/截屏视频族/3D结果过滤族/查询族/图表族(切面/等值面/矢量/
	*          流线/集合/二维线/箭头/文本/Log/路径)/注释族/爆炸/测量/叠加/标量
	*          （55函数+21面板成员+菜单信号connect自mInfoWindow构造函数迁入；
	*          mInfoWindow至此不再持有任何后处理面板成员与调度函数）
	*
	* 接收端约定：后处理菜单页(mPostMenuContributor)与MainWindow侧入口
	* （主页截屏按钮/主窗resize/前处理树的注释·3D结果·快照入口）经
	* mMechGlobalSignals 全局信号总线广播，由本类构造函数统一接线。
	*/
	class MPOSTWINDOW_EXPORT mPostInfoHub : public QObject
	{
		Q_OBJECT

	public:
		static mPostInfoHub* getInstance();

		/*
		* "结果"页创建族：激活Info dock、显示对应后处理面板并按工况初始化
		* （自 mInfoWindow::createXXX 迁入，行为原样）
		*/
		void createCurve(int caseid);
		void createExportWord(int caseid);
		void createParrayMimage(int caseid);
		void createCompVideo(int caseid);

	/*
	* 编辑族（树双击已有节点）：显示对应面板并按视图名刷新
	* （自 mInfoWindow::editCurve/editExportWord 迁入，调用方 mPostBrowserWindow）
	*/
	void editCurve(const QString& viewname);
	void editExportWord(const QString& viewname);

	/*
	* 编辑态重开族（2026-11-26 视口上下文恢复 D9）：与既有 editXxx 同构——只激活
	* Info dock、重挂面板、刷新绑定，不 unEditInfoWindow 整体复位、不新建对象。
	* 接收端=slot_restorePanelForViewport（按目标视口记忆重开）；与对应 createXxx
	* 语义独立（create 将来补重置逻辑时不得被恢复误触发，见 editCompVideo 先例）
	*/
	void editVectorPlot();
	void editParrayMimage();
	void editExplode();
	void editSectionCut();
	void editSectionForce();
	void editTag();
	void editQuery();
	void editAdvancedQuery();
	void editCurveExtract();

	/*
	* 重挂已有对比视频面板（不重置状态，无树节点/视图名，区别于 createCompVideo
	* 的新建语义）：叠加到视口勾选后云图激活联动把 Info 挂成云图面板，由此拉回
	* （newCompVideoPanel 现为空实现，但 createXxx 语义上属新建入口，将来补实现
	* 重置逻辑时不应被形态切换误触发）
	*/
	void editCompVideo();

		/*
		* 生成视频（快捷键 Ctrl+Shift+V 接收端转发目标，clickExportVideoSig 接线）：
		* 懒创建报告面板（不挂载不动 Info dock——导出动画走当前激活视口，无需面板
		* 可见）后直触"导出动画"链（mPostExportWordPanel::slot_exportAnimation）
		*/
		void exportAnimationVideo();

		/*
		* 通用动画导出链转发（2026-11-24 视频导出改道）：主视口截帧+ffmpeg 串帧
		* 共用入口，消费方=自定义视频面板"导出"/动画页"导出视频"。实现见
		* mPostExportWordPanel::exportAnimationFrames（懒创建报告面板不挂载，
		* 同 exportAnimationVideo 惯例——截帧链只依赖激活视口与云图面板）
		*/
		bool exportAnimationFrames(const QString& dir, const QString& baseName, const QString& suffix,
			int fNo, int sNo, int fps);

		/*
		* 曲线显示刷新/表格数据（clickUpdateCurveDisplaySig/clickShowTableDataSig
		* 接收端转发目标，自 mInfoWindow 同名方法迁入）
		*/
		void updateDisplayCurve();
		void showTableData();

		/*
		* 路径结果/贡献量族（自 mInfoWindow::createResultPath/
		* pathContributionAmount 迁入）
		*/
		void createResultPath(int caseid);
		void pathContributionAmount();

		/*
		* 模态贡献量分析参数面板（曲线页诊断组入口，embed-nvh-toolset-into-info-panel）：
		* NVH工具集面板三页签原样挂入参数栏——面板为自管理单例（getInstance 堆常驻），
		* 不经 ensurePanel，mountToHost 后宿主接管父子关系，切走再切回状态保留
		*/
		void createModalContribution();

		/*
		* 面板贡献量分析入口（曲线页诊断组，openspec add-panel-contribution-analysis
		* 6.1）：NVHToolSet 宿主切面板外壳页（页懒建）后唤醒 dock——与模态入口共用
		* 同一 dock 位（design D1），切换语义=每次入口点击按入口置页
		*/
		void createPanelContribution();

		/*
		* 节点贡献量分析入口（曲线页诊断组，openspec add-node-contribution-analysis
		* D2 / D10）：NVHToolSet 宿主切节点外壳页（页懒建）后唤醒 dock——与模态 /
		* 面板入口共用同一 dock 位，切换语义=每次入口点击按入口置页
		*/
		void createNodeContribution();

		//-------------- 第2批（自 mInfoWindow 迁入） --------------

		/*
		* 3D结果族：创建/导入/更新/编辑 + 云图过滤/显隐值/导出STL/切最大帧
		*/
		void create3DResult(bool isRead, int caseid = -1);
		bool import3DResult(QStringList paths, int caseid = -1,
			const QString& modelFilePath = QString(),   //modelFilePath：op2显式伴随网格（透传给原生读取，空=自动探测）
			bool notifyScanHint = true);                //新版格式大文件扫描提示，仅用户手动导入发（会话恢复传 false）
		void update3DResult(int caseid, QStringList viewports);
		//把结果数据批量应用到一组云图视口（会话恢复用：逐视口 clear+绑定结果库+
		//面板级联应用；与导入收尾链的单视口应用互补，保证恢复的全部云图视口均有模型）
		void applyResultToViewports(const QStringList& viewports, const QString& postname);
		void edit3DResult(QString viewname);
		void slot_startFilter(QString min, QString max, QString type);
		void slot_clearFilter();
		void slot_exportFilterSTL(const QString& fileName);
		void slot_showValue();
		void slot_hideValue();
		void slot_hideAll();
		void slot_switchToMaxFrame();

		/*
		* 云图结果面板访问（懒创建）：等值面面板接管/归还"云图变量"等共享折叠组的宿主
		*/
		std::shared_ptr<mPost3DResultPanel> cloudResultPanel();

		/*
		* 注释/爆炸/测量/截面力
		*/
		void createNote(int caseid = -1);
		void autoApplyNotes(int caseid = -1);

		/*
		* 信息标签配置弹窗：共享注释面板临时顶层窗口化（不切 Info dock、不 unEdit 当前面板）；
		* 关闭仅隐藏不销毁，之后 setMainWidget 会按 Qt reparent 语义自动归位 dock
		*/
		void openNotesAsDialog(int caseid = -1);
		void createExplode(int caseid = -1);
	void createMeasureTool(int caseid = -1);

	/*
	* 树"测量"分支联动出口（V1.3 原型测量树入口）：
	* editMeasure=树子节点点击（打开面板并定位记录进编辑，统一编辑契约三选一
	* 确认内建——dirty 被"继续编辑"拦截时面板编辑对象不变）；
	* existingMeasureToolPanel=面板已创建则返回不懒创建（未开过返回 nullptr，
	* 树分支重建后的高亮查询用）
	*/
	void editMeasure(int recordId);
	mPostMeasureTool* existingMeasureToolPanel() const;
	void createTagPanel(int caseid = -1);

	/*
	* 树"标签"分支联动出口（结果标签面板会话记录的树侧只读通道）：
	* tagTreeRecords=记录快照（分支重建源；面板未创建返回空）；
	* selectTagRecord=树子节点点击路由（面板已由调用方先行打开，此处仅选中记录）
	*/
	QVector<QPair<int, QString>> tagTreeRecords() const;
	void selectTagRecord(int recordId);
	void createSectionForce(int caseid = -1);

		/*
		* 坐标系（模型页 直角/柱/球 三入口，clickPostCoordinateCreateSig 经树侧槽路由）：
		* createCoordinate=按类型新建（数据入 CoordinateData 管理器+面板预设+树分支重建）；
		* editCoordinate=树"坐标系"子节点单击/右键"编辑"路由（面板回填该坐标系进编辑）
		*/
		void createCoordinate(int coordType);
		void editCoordinate(int coordinateId);

		/*
		* 树"坐标系"分支联动出口：existingCoordinatePanel=面板已创建则返回不懒创建
		* （重命名同步查询用）；notifyCoordinateRenamed=树侧内联重命名后面板名称行跟随
		* （面板正编辑该坐标系时同步，避免下次提交回写旧名）；其余为面板会话记录的
		* 树侧操作通道（标签 tagTreeRecords 同款模式，树不直接改数据）
		*/
		mPostCoordinatePanel* existingCoordinatePanel() const;
		void notifyCoordinateRenamed(int coordinateId, const QString& newName);
		QVector<QPair<int, QString>> coordinateTreeRecords() const;
		int coordinateRecordType(int coordinateId) const;   //树侧按类型分图查询（面板未创建回落 0=直角）
		QStringList coordinateCandidateNames() const;   //用户坐标系名列表（云图/向量图/变形坐标系下拉候选源；面板未创建返回空）
		//按名取归一化坐标系定义（P3 登记链：origin/axes 行主序列=局部轴；面板未创建/无效=false）
		bool coordinateDefinitionByName(const QString& name, double origin[3], double axes[9], int& typeIdx) const;
		//按名取文件坐标系的定义（结果文件带来的求解器坐标系，只读；面板记录不参与）
		bool fileCoordinateDefinitionByName(const QString& name, double origin[3], double axes[9], int& typeIdx) const;
		//结果文件带来的求解器坐标系（2026-11-24）：读当前模型绑定结果的模型坐标目录
		//（q->coordinateSystems(1)，与部件分支同口径；按当前模型的结果名查，多模型
		//会话下各模型读各自结果的坐标系）。
		//phyId = 树节点编号（mPostTreeModel 的 PostFileCoordinatePhyIdBase 起按目录序）；
		//typeIdx 0直角/1柱/2球；axes 行主序、第 k 列=局部 k 轴。未导入=空
		struct PostFileCoordinate
		{
			int phyId = 0;
			QString name;
			int typeIdx = 0;
			double origin[3] = { 0, 0, 0 };
			double axes[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
		};
		QVector<PostFileCoordinate> fileCoordinateSystems() const;
		//名字是否是当前模型的文件坐标系名（面板查重钩子用；静态便于面板侧注入）
		static bool isFileCoordinateName(const QString& name);
		//面板创建口内部使用：面板懒创建后注入文件坐标系名查重钩子（D7）
		void attachCoordinateNameHook();
		//消费端坐标系选择同步桥登记层（全局/未命中=清除活跃定义；命中=定义随行）
		void syncActiveCoordinateToBridge(const QString& csName);
		//T7（2026-11-21 云图"使用跟踪坐标"向量图批起共享）：坐标系名是否为可跟踪的
		//自定义直角系（面板记录在场且 typeIdx==0）——云图/向量图可用性门与向量场
		//读链旋转门共用（全局系无跟踪意义；柱/球逐节点基取参考构形位置，随动轴系
		//下会算错）
		bool trackCoordApplicable(const QString& csName) const;
		//T7：部件号集→拟合锚点连续节点号集（q 部件目录 nodeIds 为真实号，值层
		//trackNodeIds 要连续号，经 node().continuousId() 逆映射；帧 1 初始目录
		//取数，变拓扑帧越界号由值层防御丢弃）。云图/向量图面板拾取收割后共用；
		//节点集缓存（键=postName+部件号集）由各面板自持，本口纯转换
		static QList<int> trackAnchorNodeIdsOfParts(const QString& postName, const std::set<int>& partIds);
		/*
		* A2→显隐态驱动（2026-11-26 坐标系显隐，参考部件显隐）：三类坐标系统一入口。
		* 用户系(id≥1)=面板会话记录 rec.visible 权威（树勾选框与右键菜单同此态）；
		* 全局(-1)/文件系(≤-1001)=覆盖仓 _coordinateVisibleOverride（会话级，无覆盖
		* 回落 mCoordinateVisibilityPolicy::defaultCoordinateVisible：全局显/文件隐），
		* 写入后经树 applyCoordinateSymbolVisible 直应用三轴符号。fitCamera 仅用户
		* "显示当前"动作置真（显示时相机对准原点，保留原全局系选中显示的观感；
		* 回放/批量显隐一律不动相机）
		*/
		void setCoordinateVisible(int coordinateId, bool visible, bool fitCamera = false);
		bool coordinateVisible(int coordinateId) const;
		//三类坐标系 id 全集（显隐批量菜单/视口符号回放遍历用）：全局(-1)+文件系
		//目录序 phyId+用户记录 id；面板未创建时用户段为空
		QList<int> allCoordinateIds() const;
		//坐标系下拉候选统一口径（云图/向量图/变形共用）：候选=全局坐标系+用户坐标系记录名（单一源=坐标系面板记录）；
		//persisted=持久化选中（非空且在候选内则优先；否则保持当前选中；再否则回全局）。返回最终选中名（调用方自行写 guidata）
		static QString fillCoordSystemCombo(QComboBox* combo, const QString& persisted = QString());
		bool deleteCoordinateRecords(const QList<int>& ids);
		int copyCoordinateRecord(int id);
		void clearCoordinateRecords();
		void renameCoordinateRecord(int coordinateId, const QString& newName);

		/*
		* 线性叠加/标量运算
		*/
		void createLinearSuperposition(int caseid);
		void createScalarOperation(int caseid);
		void editLinear(QString viewname);

		/*
		* 派生工况定义回编（树"派生工况"分支单击/右键"编辑"入口，批次A0）：
		* 按当前模型实例的 store 定义 kind 路由到对应面板装载编辑。
		*/
		void editDerivedCase(int definitionId);
		void editScalarOperation(QString viewname);

		/*
		* 动画族（云图页/动画页菜单信号接收端）
		*/
		void createAnimation(int type, int caseid);
		void editAnimation(QString viewname);
		//删除指定视口上的动画（FR-01/FR-05 单视口形态：树侧删除入口转发；
		//stop 回退停止时帧，视口不关闭）
		void deleteAnimation(QString viewname);
		void slot_firstFrame();
		void slot_lastFrame();
		void slot_PlayAnimation(bool isrun);
		void slot_nextFrame();
		void slot_endFrame();
		void slot_setRenderRange(const QString& type);
		void slot_setHideFailedElement(bool checked);
		void slot_setLoopPlay(bool istrue);
		void slot_setFrameRate(int fr);
		void slot_setStatus(bool isEnable);
		void slot_generateAnimation(QString ani, QString var, QString start, QString end);
		void slot_updateGenerateAnimationGUI(QString ani, QString var, QString start, QString end);
		int slot_aniCurFrame();
		int slot_aniStartFrame();
		int slot_aniEndFrame();

		/*
		* 截屏/视频族
		*/
		void createCustomScreenshot();
		void createCustomVideo();
		void slot_aniQuickScreenshot();
		void aniQuickScreenshot(QString path);
		void slot_aniExportVideo();
		void slot_videoFrameRange(int min, int max);
		void slot_videoEndFrame(int val);
		void slot_rePainterRecordWindow();

		/*
		* 录制×实时动画互斥（实时动画 v1.1）
		* - notifyRecordingStarted：录制发起广播。录制面板在引擎链
		*   RecordScreen 调用之前发射（同步直连）——实时动画面板收到后
		*   按 v1 停止语义停掉播放中的浮层，画面与逐帧控制权让给录制走查；
		* - isRecordingActive：录制进行中权威查询。自定义截屏 _isStart 簿记
		*   （引擎链发起成功处置位、CaptureFinished 回执复位）。视频导出
		*   2026-11-24 改道屏幕截帧链后无引擎录制簿记（同报告链不走互斥）。
		*   判定点说明：引擎侧 ZsEngine_AnimationWindow::isRecording() 为 protected
		*   不可达，GUI 侧录制簿记为唯一可及权威态（离线录制引擎链与 v1 走帧共用
		*   同一门面 seekFrame，录制期间 playbackState 保持 Stopped，须独立判定）
		*/
		void notifyRecordingStarted();
		bool isRecordingActive() const;

		/*
		* 高级查询
		*/
		void createAdvancedQuery();

		/*
		* 曲线提取参数面板（结果分析组入口）
		*/
		void createCurveExtract();

		/*
		* 查询参数面板（结果分析组入口，V1.3 查询界面）
		*/
		void createQuery();

		/*
		* 截面剖切参数面板（结果页空间显示组入口）
		*/
		void createSectionCut();

		/*
		* 步序列派生工况参数面板（结果页工况组入口，V1.3 派生载荷界面；
		* 每次入口点击新建一条"步序列-N"定义进入编辑——原型 createDerivedCase 语义）
		*/
		void createStepSequence();

		/*
		* 包络派生工况参数面板（结果页工况组入口，V1.3 派生载荷界面；
		* 每次入口点击新建一条"包络-N"定义进入编辑——原型 createDerivedCase 语义）
		*/
		void createEnvelope();

		/*
		* 向量图参数面板（结果页结果图形组入口，V1.3 向量参数界面）
		*/
		void createVectorPlot();

		/*
		* 图表族：切面/等值面/矢量/流线/集合/二维线/箭头/文本/Log/路径
		*/
		void createSection(int caseid);
		void editSection(QString viewname);
		void createIsosurface(int caseid);
		void editIsosurface(QString viewname);

		/*
		* 等值面参数面板入口（无树节点创建：作用于当前激活云图视口，同变形控制；
		* 入口为"结果"页"等值面图"按钮，经总线 clickIsosurfacePanelSig。
		* 等值面树节点创建入口仍走 clickIsosurfaceSig→createIsosurface）
		*/
		void openIsosurfacePanel();

		/*
		* 动画生成完成后恢复等值面（HyperView 语义：等值面随动画逐帧提取）：
		* 动画生成链重建渲染器会销毁源视口等值面，生成完成后按面板存储态立即
		* 重建；面板未创建/该视口未生成过则无操作。动画生成链（一键/自定义）收尾调用
		*/
		void restoreIsosurfaceAfterAnimation(const QString& viewname);

		/*
		* 变形控制（无树节点：作用于当前激活云图视口；入口为 Ribbon"云图"页
		* "变形控制"按钮与云图面板变形系数齿轮，均经总线 clickDeformationSig）
		*/
		void createDeformation();
		void editDeformation(QString viewname);
		void createVector(int caseid);
		void editVector(QString viewname);
		bool haveVector(QString cloudView);
		void createStreamLine(int caseid);
		void editStreamLine(QString viewname);
		bool haveStreamLine(QString cloudView);
		void createSet(int caseid, int panelType = -1);
		void editSet(QString viewname);
		//树单击集合子节点→面板编辑该集合（库内自动判型）
		void editSetByName(const QString& name);
		//树重命名/删除集合→面板同步（改名：编辑中集合跟随新名；删除：编辑中集合同型重开新集；
		//面板未创建时跳过——通知不触发懒加载挂载）
		void notifySetRenamed(const QString& oldName, const QString& newName);
		void notifySetsDeleted(const QStringList& names);
		void createLine(int caseid);
		void editLine(QString viewname);
		void createArrow(int caseid);
		void editArrow(QString viewname);
		void createText(int caseid);
		void editText(QString viewname);
		void createLog(int caseid);
		void editLog(QString viewname);
	void createPath(int caseid);
	void editPath(QString viewname);
	void uneditPath();

public slots:
	/*
	* 切走前记录当前挂载面板键（viewportModelAboutToChange 接收端，D2）：把当前挂载
	* 面板的目录表键写进旧当前视口（本信号发出时当前视口尚未切换）；仅后处理3D视口
	* 写（D1）。对一切激活路径生效，恢复只在包络结束时做
	*/
	void slot_recordPanelKeyForLeavingViewport(int newViewportID);

	/*
	* 用户切换视口包络结束（viewportUserSwitchActivated 接收端，D6）：激活链已跑完、
	* 树的选中恢复不动；按目标视口记忆的面板键做编辑态重开——只重新挂载并绑定当前
	* 视口，不走 createXxx、不整体复位、不新建。落点判定收口在
	* mViewportContextPolicy::panelRestoreForUserSwitch（记忆为空/目标非后处理3D/
	* 键不可恢复/当前已挂同键 → 不动）
	*/
	void slot_restorePanelForViewport(int viewportID);

public:
	/*
	* 当前挂载面板的目录表键（E2E C3/C5/C6/C8 断言用；无面板/键不在登记表=空串）
	*/
	QString currentMountedPanelKey() const { return mountedPanelKey(); }

	private:
		/*
		* 面板挂载统一入口：setMainWidget 前套用窄参数栏通用适配（全部面板生效）。
		* Info dock 最小宽 300 且忽略内容最小宽（mDockLayoutManager 注册配置），
		* 行控件最小宽超出字段列时整行被折叠块右缘裁掉——云图面板四轮实证
		* （2026-10-26，详见 docs/云图参数面板-图例和标签窄栏裁切修复记录.md）。
		* 适配只降不升：下限取 min(规范值, 控件当前有效最小值)，紧凑面板零扰动；
		* 不改 sizeHint/拉伸，宽栏外观不变。幂等，可重复挂载。
		*/
		void mountToHost(QWidget* panel);

	signals:
		//录制发起广播（notifyRecordingStarted 转发；实时动画面板构造期接线，
		//接收端按 v1 停止语义停播放中的浮层——录制×实时互斥正向）
		void recordingStarted();

	private:
		mPostInfoHub(QObject* parent = nullptr);
		~mPostInfoHub() = default;
		mPostInfoHub(const mPostInfoHub&) = delete;
		mPostInfoHub& operator=(const mPostInfoHub&) = delete;

		/*
		* 菜单/主窗信号接线（自 mInfoWindow 构造函数迁入）
		*/
		void connectMenuSignals();

	/*
	* 面板懒加载（与mInfoWindow::ensurePanel同模式：首次使用时才创建）
	*
	* 所有权归 Qt 父对象：setMainWidget 会把面板 setParent 进 Info dock 容器，
	* 关窗时 Qt 按对象指针 delete 面板。若用 make_shared，对象嵌在控制块内
	* （偏移16字节），Qt 释放的是块内偏移指针 → 调试堆断言崩溃，故必须裸 new
	* 配空删除器（shared_ptr 仅作非占有式引用）。
	*/
	template<typename PanelT>
	std::shared_ptr<PanelT>& ensurePanel(std::shared_ptr<PanelT>& panel)
	{
		if (!panel)
			panel = std::shared_ptr<PanelT>(new PanelT, [](PanelT*) {});
		return panel;
	}

	/*
	* 面板登记表（2026-11-26 视口上下文恢复 D7，目录表=mPostPanelCatalog.h）：
	* 构造期填充，覆盖全部 37 个面板成员。
	* _panelByKey：键 → 面板实例访问（不懒创建，未创建返回 nullptr）；
	*   mountedPanelKey 据此把当前挂载部件反查成键（记录与恢复共用），
	*   mountToHost 挂载自检也走它（查不到键=登记表漏行，调试输出提示）。
	* _restoreByKey：可恢复键（21）→ 编辑态重开动作（D6/D8/D9，一一对应
	*   PostWindow.md §9.1 表）。
	*/
	void buildPanelRegistry();
	QString mountedPanelKey() const;
	QHash<QString, std::function<QWidget*()>> _panelByKey;
	QHash<QString, std::function<void()>> _restoreByKey;
	//坐标系显隐覆盖仓（2026-11-26 显隐态驱动）：仅存 全局(-1)/文件系(≤-1001) 的
	//显隐覆盖值（用户系权威态在面板会话记录，不在此）；会话级不持久化；跨模型
	//切换清文件段（phyId 是当前结果目录序，跨结果必错位）
	QHash<int, bool> _coordinateVisibleOverride;

	private:
		std::shared_ptr<mPostCurvePanel> _postCurvePanel;
		std::shared_ptr<mPostExportWordPanel> _postExportWordPanel;
		std::shared_ptr<mPostParrayMimagePanel> _postParrayMimagePanel;
		std::shared_ptr<mPostCompVideoPanel> _postCompVideoPanel;
			std::shared_ptr<mPostResultPath> _postResultPathPanel;
		std::shared_ptr<mPostTransferPathAnalysis> _postPathContributionAmount;

		std::shared_ptr<mPost3DResultPanel> _3DResultPanel;
		std::shared_ptr<mPostAnimationPanel> _animationPanel;
		std::shared_ptr<mPostGenerateAnimationPanel> _generateAnimationPanel;
		std::shared_ptr<mPostCustomScreenshotPanel> _postCustomScreenshotPanel;
		std::shared_ptr<mPostCustomVideoPanel> _postCustomVideoPanel;
		std::shared_ptr<mPostAdvancedQueryPanel> _postAdvancedQueryPanel;
		std::shared_ptr<mPostCurveExtractPanel> _postCurveExtractPanel;
		std::shared_ptr<mPostQueryPanel> _postQueryPanel;
		std::shared_ptr<mPostSectionCutPanel> _postSectionCutPanel;
		std::shared_ptr<mPostStepSequencePanel> _postStepSequencePanel;
		std::shared_ptr<mPostEnvelopePanel> _postEnvelopePanel;
		std::shared_ptr<mPostVectorPlotPanel> _postVectorPlotPanel;
		std::shared_ptr<mPostLinearSuperpositionPanel> _postLinearSuperpositionPanel;
		std::shared_ptr<mPostScalarOperationPanel> _postScalarOperationPanel;
		std::shared_ptr<mPostIsosurfacePanel> _postIsosurfacePanel;
		std::shared_ptr<mPostDeformationPanel> _postDeformationPanel;
		std::shared_ptr<mPostSectionPanel> _postSectionPanel;
		std::shared_ptr<mPostVectorPanel> _postVectorPanel;
		std::shared_ptr<mPostStreamLinePanel> _postStreamLinePanel;
		std::shared_ptr<mPostSetPanel> _postSetPanel;
		std::shared_ptr<mPostNotesPanel> _postNotesPanel;
		//信息标签弹窗宿主（openNotesAsDialog 懒创建，父挂主窗随其销毁；注释面板
		//从 dock 弹出时装进其内容区，回 dock 时 mountToHost 收起）
		MechMainWindow::mFramelessDialog* _notesDlg{};
		std::shared_ptr<mPostExplodePanel> _postExplodePanel;
		std::shared_ptr<mPostMeasureTool> _postMeasureToolPanel;
		std::shared_ptr<mPostTagPanel> _postTagPanel;
		std::shared_ptr<mPostSectionForce> _postSectionForcePanel;
		std::shared_ptr<mPostCoordinatePanel> _postCoordinatePanel;
		std::shared_ptr<mPostPathPanel> _postPathPanel;
		std::shared_ptr<mPostLinePanel> _postLinePanel;
		std::shared_ptr<mPostArrowPanel> _postArrowPanel;
		std::shared_ptr<mPostTextPanel> _postTextPanel;
		std::shared_ptr<mPostLogPanel> _postLogPanel;
	};
}
