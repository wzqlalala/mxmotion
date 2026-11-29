#pragma once
#pragma execution_character_set("utf-8")

// =============================================================================
// 曲线模块 - 三维图工具页：基准（基准平面管理，R37 建占位、R41 翻活，T41-3；
// R60 单选基准+创建截面曲线接线，T60-2）
//
// Ribbon"3D曲线"页"基准"按钮挂载的参数栏工具页（非节点绑定工具页机制不变：
// 不继承 mCurvePropPageBase、不进 mCurvePropPageManager 注册表、宿主
// mPostMenuContributor 挂载链零改动——懒创建 QPointer 缓存复用原样）。
//
// 行集对齐设计稿 design/3d-curve/ref-3dcurve-datum-page.png 三组：
//   ▾基准管理：☑显示基准(图表级总开关 kDatum3DVisible，走命令栈)+名称框
//     (当前勾选基准本名，编辑失焦且变更提交 kName)同行/勾选列表(本图表全部
//     DatumPlane3D 子节点树序，R60 起单选语义：任一时刻最多勾选一个，条目
//     勾选=该基准 kVisible 提交且勾选即选中——位置与属性组/名称框/复制/删除
//     全部跟随勾选项；勾选互斥仅页面层强制，模型 kVisible 仍逐节点存真，
//     回显以"最后一个 kVisible=true"为准防撤销/重做中途态多勾选；Qt::UserRole
//     携带节点 id)/[新增][复制][删除] 三钮：
//     新增=宏"新建基准面"内含"取消旧勾+勾选新项"两写+属性行回显；
//     复制=宏"复制基准面"(新节点+逐键克隆当前勾选基准全部属性、名不克隆
//     续计数+同宏取消旧勾勾选新项)；删除=removeNode(删勾选项后全不勾)；
//     按钮启停随勾选态/列表空态；图表删除兜底=列表清空全钮禁用不崩溃
//   ▾位置与属性：类型(单选项"参考平面"下拉，可用但变更零提交——无第二类型)/
//     法向方向(X轴/Y轴/Z轴→kNormalAxis)/X·Y·Z坐标(双精度 spin→kPosX/kPosY/
//     kPosZ)/移动增量(默认 0.1)+横向滑条(绝对刻度，见下"移动增量值框+滑条"
//     段)/文字(单行编辑，失焦且变更才一次提交
//     →kText，对齐注释页纪律)/标签位置(9 宫格下拉→kLabelPos，默认中心)/
//     基准颜色(mCurveColorButton→kColor)/不透明度(0..1→kDatumOpacity，默认
//     0.25)/☐反向裁剪=占位。
//     占位纪律（R31/R37 口径逐条）：反向裁剪勾选=构造即禁用、不连 commit/
//     信号、不进回填（移动增量值框+滑条 20261123 翻活）
//   ▾创建截面曲线（R60 翻活）：曲线横坐标(X/Y/Z 三选，默认 X)/曲线纵坐标
//     (X/Y/Z 三选，默认 Z)/创建窗口(当前窗口/新建窗口两选)/[创建截面曲线]钮。
//     变更即生效无确认钮（下拉现值创建时读取，R53 数据查询页同款）；组启停=
//     存在勾选基准 ∧ 存在可用曲线（本图表 kVisible=true 的 Curve 子节点中
//     三维曲线任意条或网格类任意条——R61 起网格法向 Z 等值线提取补齐，三法
//     向均可解析，判据退回类型级；空结果按创建时真实原因逐条警告，不在判据
//     层预判），否则整组禁用（含主钮）；图表删除兜底=禁用不崩。
//     [创建截面曲线]=按勾选基准面（法向轴+该轴坐标）切割本图表可见曲线：
//     三维曲线(plot3dType=1)→mDatumSectionCore::intersectCurvePlane 逐段
//     线性插值求交（任意法向），网格类(0/2/3)→法向 X/Y assembleGridSlice
//     最近列/行切片（装配后末段已接贪心链，T61-1 口径）／法向 Z
//     extractContourPoints 等值线散点+chainPointsByColumnScan X 主序链（R64，
//     原法向 Z 跳过分支退役，等值线为空记因不阻断他条）；全部源曲线不可用→
//     警告框零副作用；否则宏「创建截面曲线」：当前窗口=当前图父页 addChart
//     一次/新建窗口=controller->addPage() 新页后 addChart 一次，视口图表名
//     「截面 <法向轴>=<值>」'f',4，逐源曲线 addCurve(曲线名=源名，R23 重名
//     允许)+setSeriesData(按横/纵下拉取截面三数组对应分量)→endMacro，一次
//     Ctrl+Z 整批撤销；创建后无 setCurrentNodeId（导航归页面，R41 同款）
//
// 移动增量值框+滑条（20261123 翻活；20261124 用户否决首版"相对步进+到头回中"
// 口径，改为绝对刻度——滑块位置即基准面位置，可精准拖到目标处）：
//   滑条=勾选基准法向轴**当前生效显示范围**上的绝对位置刻度：范围取
//   m3DChartView::queryAxis3DDisplayRange（与三维视图所示上下限同源——自动
//   适配=可见曲线数据并集统计、手动=轴最小/最大值；mAxis3DPropPage 同一查询
//   先例）。滑块左端=下限、右端=上限，拖到哪基准面就在哪，到端不弹回。
//   格距=移动增量，格数=范围/增量向上取整（相对容差吸收除法噪声），末格不
//   足一格时位置钳在上限——滑条两端恰为上下限；格数封顶 1000 万防 int 溢
//   出，封顶后每格距离变粗为 范围/封顶格数。第 k 格=下限+k×格距（钳到上
//   限），写该轴坐标键（kPosX/kPosY/kPosZ 按法向轴取，与坐标框同一提交路
//   径——渲染走 R48 基准面位置键保视角增量刷新不重置相机），落点取 9 位小
//   数去二进制累计噪声；回显=基准面现位四舍五入到最近格、恰在上下限则落端
//   点格（越界时滑块停在最近端点格、位置本身不动，tooltip 注明）。
//   移动增量=页面级步长，不入模、不进撤销栈、不随文档保存（默认 0.1=设计稿
//   口径，范围 0.0001..999999，回显去尾随 0），切换基准/图表保持现值；改增
//   量=按新格距重刻滑条、基准面位置不动。无可用数据范围（三维图无可见曲线
//   数据）时两行禁用，坐标框照常可手填。
//   范围重查时机：只有曲线数据/可见性、轴范围/自动适配、图表或勾选基准/法
//   向轴/增量变化才会改变显示范围——基准面自身属性写入（滑条逐格提交、坐标
//   框、撤销重做）不影响范围，只重摆滑块；故非基准面节点的属性变化与结构增
//   删置 _stepRangeDirty，rebuildStepScale 据此与刻度缓存比对决定是否重查，
//   大数据量下拖动/撤销不逐格重扫全部曲线。
//   撤销粒度：按下→松手期间的逐格提交包进宏「移动基准面」一次 Ctrl+Z 整体
//   回退（首格实际提交时才开宏——Qt 5.13 空宏不丢弃会在栈上留一条空撤销项，
//   原地点击零痕迹），键盘←→/滚轮/滑槽翻页=逐次单命令；松手或页面隐藏（拖
//   拽途中被隐藏则鼠标抓取失效、松手信号不再到达）收口关宏——宏滞留期间撤
//   销栈拒绝 undo/redo，析构兜底同因。滑条 tooltip 实时报"轴=位置（范围，
//   每格距离）"。
//
// 上下文维护（mCurveStyle3DPage 同构）：构造函数全局监听控制器三信号
// （sig_nodePropertyChanged/nodeAdded/nodeRemoved——本图表后代增删/属性变化
// 即幂等刷新，图表删除→列表清空全钮禁用）；setChart(chartNodeId) 绑定当前
// 三维图。宿主挂载链零改动口径下 setChart 由页面自身调用：构造时与 showEvent
// （挂载=show）各以工厂 currentChartId() 刷新一次，另订阅工厂
// sig_currentChartChanged 跟随三维图切换（仅有效三维图重绑，-1/非三维图保持
// 现绑定不冲空）——等效于 mCurveStyle3DPage 的"挂载前 setChart"。
// 回显全程 QSignalBlocker（R30 教训）；_syncing 双保险防回环。
//
// 渲染触发零额外代码（属 T41-2 键已在 m3DChartView 白名单）；本页不直接触
// 渲染。窄宽自适配 B01/B02 纪律同 mWaterfall3DPage（按钮 setMinimumWidth(1)
// +紧凑内边距，整页 minimumSizeHint 宽 ≈142px，窄 dock 无裁切）。
// =============================================================================

#include "../PostCurveGlobal.h"
#include "../CurveWidgets/mCurveFoldSection.h"

//QT
#include <QWidget>
#include <QList>
#include <QListWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QHideEvent;
class QPushButton;
class QShowEvent;
class QSlider;

namespace PostCurve
{
	class mCurveColorButton;   //实心色块按钮（CurveWidgets，bar 形态=通栏色条）

	class POSTCURVE_EXPORT mDatum3DPage : public QWidget
	{
		Q_OBJECT
	public:
		explicit mDatum3DPage(QWidget* parent = nullptr);
		~mDatum3DPage() override;

		//绑定当前三维图（构造/showEvent 以工厂 currentChartId() 自调，语义同
		//mCurveStyle3DPage 挂载前刷新上下文；仅有效三维图（chartType=5）重绑，
		//-1/非三维图保持现绑定——图表删除清空走控制器信号兜底）
		void setChart(int chartNodeId);
		int chartId() const { return _chartId; }

	protected:
		//挂载即刷新上下文（宿主 setMainWidget→show；幂等）
		void showEvent(QShowEvent* event) override;
		//拖拽途中被隐藏=松手信号不再到达，在此收口拖拽宏
		void hideEvent(QHideEvent* event) override;

	private:
		void buildUi();
		//按 _chartId 现状整体刷新（显示基准回显+列表+按钮启停+属性行回显+
		//创建组启停；幂等，可重入）
		void refreshAll();
		//基准列表重建（树序全部 DatumPlane3D 子节点；勾选回显以"最后一个
		//kVisible=true"为锚（单选互斥仅页面层强制），选中行跟随勾选项；全程
		//阻塞信号）
		void refreshList();
		//位置与属性回显+启停（按勾选基准 nodeProperty 先查；无勾选/图表无效
		//整组禁用；移动增量值框+滑条经 rebuildStepScale 按范围与现位回显——页面
		//级步长无模型值可回填，反向裁剪占位行不在回填路径）
		void refreshProps();
		//创建截面曲线组启停（勾选基准 ∧ 可用曲线判据见文件头；图表无效整组禁用）
		void refreshCreateGroup();
		//勾选基准节点 id（文档扫描"最后一个 kVisible=true"为锚；全不勾返回 -1）
		int checkedDatumId() const;
		//组启用判据的可用曲线检查（本图表 kVisible=true 的 Curve 子节点：
		//三维曲线 plot3dType=1 任意条，或网格类 0/2/3 任意条——R61 起法向 Z
		//等值线补齐，判据类型级不再随法向分流）
		bool hasUsableSourceCurve() const;
		//列表条目勾选态变化提交（R60 单选互斥页面层强制）：勾选=已有旧勾时宏
		//「切换基准面」包两写（取消旧勾+勾选新项）否则单写；取消勾选=单写
		//kVisible=false。入参取自条目（提交经全局监听同步刷新列表，条目指针
		//随之失效——调用侧不得再触碰条目）
		void applyCheckState(int datumId, bool checked);
		//对勾选基准单键提交（无勾选/_syncing 期间静默忽略）
		void commitCurrent(const QString& prop, const QVariant& value);
		//新增（宏内含"取消旧勾+勾选新项"两写，新增后勾选新项+属性行回显）
		void addDatum();
		//复制（宏"复制基准面"：新节点+逐键克隆勾选基准全部属性、名续计数+
		//同宏取消旧勾勾选新项）
		void copyCurrent();
		//删除当前勾选基准（removeNode，命令栈可撤销；删后全不勾）
		void deleteCurrent();
		//[创建截面曲线]：按勾选基准面切割本图表可见曲线建 2D 截面曲线
		//（解析→全不可用警告零副作用→宏「创建截面曲线」整批入栈，见文件头）
		void createSectionCurves();
		//滑条刻度同步（刷新/改增量共用，全程阻塞信号零提交）：按勾选基准法向轴
		//当前生效显示范围与移动增量定格数与格距（仅范围输入变化时重查，见文件
		//头"范围重查时机"），滑块摆到基准面现位最近格并刷新 tooltip
		void rebuildStepScale();
		//滑条步进（valueChanged）：第 value 格=下限+value×格距，沿勾选基准法向轴
		//写该轴坐标并提交（口径见文件头）
		void onStepSliderMoved(int value);
		//拖拽收口（松手/页面隐藏共用）：关「移动基准面」宏
		void endStepDrag();

		int _chartId = -1;           //绑定的三维图节点 id（-1=未绑定/图表已删）
		bool _syncing = false;       //回填标志：refreshAll 期间屏蔽提交（防回环）
		//滑条刻度缓存（rebuildStepScale 维护；_stepRangeOk=false 时无可用数据范围）
		bool _stepRangeDirty = true; //显示范围待重查（曲线数据/可见性/轴范围变化、结构增删置位）
		bool _stepRangeOk = false;   //是否取到可用数据范围（false=两行禁用）
		int _stepScaleChart = -1;    //刻度缓存对应的图表节点 id
		int _stepScaleDatum = -1;    //刻度缓存对应的勾选基准节点 id
		int _stepScaleAxis = -1;     //刻度缓存对应的法向轴
		double _stepScaleInc = 0.0;  //刻度缓存对应的移动增量
		double _stepLo = 0.0;        //刻度下限（法向轴当前生效显示范围）
		double _stepHi = 1.0;        //刻度上限
		double _stepInc = 0.1;       //每格距离（=移动增量；格数封顶时为范围/封顶格数）
		bool _stepDragging = false;  //滑条按下→松手期间为真（拖拽中的格变动并入宏）
		bool _stepDragMacro = false; //拖拽宏「移动基准面」已开未闭

		mCurveFoldSection* _manageFold = nullptr;    //▾基准管理
		QCheckBox* _showCheck = nullptr;             //显示基准（图表级 kDatum3DVisible）
		QLineEdit* _nameEdit = nullptr;              //名称框（勾选基准本名，kName）
		QListWidget* _datumList = nullptr;           //基准列表（单选勾选=kVisible，勾选即选中）
		QList<int> _datumIds;                        //列表条目基准 id（树序，与条目一一对应）
		QPushButton* _addBtn = nullptr;              //新增
		QPushButton* _copyBtn = nullptr;             //复制
		QPushButton* _delBtn = nullptr;              //删除

		mCurveFoldSection* _propFold = nullptr;      //▾位置与属性
		QComboBox* _typeCombo = nullptr;             //类型（单选项"参考平面"，可用零提交）
		QComboBox* _normalCombo = nullptr;           //法向方向（kNormalAxis 0=X/1=Y/2=Z）
		QDoubleSpinBox* _posXSpin = nullptr;         //X坐标（kPosX）
		QDoubleSpinBox* _posYSpin = nullptr;         //Y坐标（kPosY）
		QDoubleSpinBox* _posZSpin = nullptr;         //Z坐标（kPosZ）
		QDoubleSpinBox* _stepSpin = nullptr;         //移动增量（页面级步长，默认 0.1）
		QSlider* _stepSlider = nullptr;              //移动增量横向滑条（绝对刻度）
		QLineEdit* _textEdit = nullptr;              //文字（kText，失焦且变更提交）
		QComboBox* _labelPosCombo = nullptr;         //标签位置（kLabelPos 9 宫格，默认中心）
		mCurveColorButton* _colorBtn = nullptr;      //基准颜色（kColor）
		QDoubleSpinBox* _opacitySpin = nullptr;      //不透明度（kDatumOpacity 0..1 默认 0.25）
		QCheckBox* _reverseClipCheck = nullptr;      //反向裁剪（占位禁用）

		mCurveFoldSection* _createFold = nullptr;    //▾创建截面曲线（R60 翻活）
		QComboBox* _xAxisCombo = nullptr;            //曲线横坐标（X/Y/Z 三选，默认 X）
		QComboBox* _yAxisCombo = nullptr;            //曲线纵坐标（X/Y/Z 三选，默认 Z）
		QComboBox* _windowCombo = nullptr;           //创建窗口（当前窗口/新建窗口）
		QPushButton* _createBtn = nullptr;           //[创建截面曲线]
	};
}
