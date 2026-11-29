#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

// =============================================================================
// mPostPanelContributionPanel —— NVH工具集·面板贡献量分析外壳（堆常驻单例）
//
// 面板贡献量分析（Nastran $PANEL PARTICIPATION FACTORS pch）前端：结构镜像
// mPostNVHContributionPanel（模态外壳，同目录）三页签（加载结果/结果显示/
// 结果研究），数据层换 PanelContributionModel（$PANEL 聚合，单测已覆盖）；
// 宿主与入口（NVHToolSet dock provider 自注册/ribbon 入口/Hub 路由）属 tasks
// §6.1 后续批次，本批不接线（openspec add-panel-contribution-analysis）。
// 语境置定（design D3，tasks 4.2）：面板五语境构造期置定——Load/Research
// 默认 dB20、全语境 dB 参考 20e-12（2026-11-23 勘误按大图01 原型；模态保持 1.0 不顺带改）、
// ShowBar 起步 %Plot、ShowPolar 起步 Linear、Show2D 起步 dB20（2026-11-24 裁定按
// 需求大图 05「默认选项」，原缺省 Log 作废）；公共行
// _commonOpts 维持缺省（不显示相位/加权勾选 A/布局=当前视图页新窗口）。切
// 复数分量 ShowBar 重置规则（design D4，tasks 4.3）经 resolveBarScaleOnComplex
// Switch 联动（接线在复数分量↔排序依据双向联动之后，同模态外壳）。
// spec 文案锚点（panel-contribution-analysis）：文件行「面板贡献量结果」；
// 结果集固定「Panels」；加载失败弹窗两行文案+「知道了」；柱状复数分量
// {投影,幅值}/排序{投影绝对值,幅值}、极坐标{投影,幅值-相位}、2D{投影绝对值,
// 幅值-相位}/{投影绝对值RSS,幅值RSS}；研究页差值曲线默认勾选（面板口径）。
// §5.2 批填充（本文件交付态）：四 producer 接 PanelContributionModel 真实产出
// 链（模态外壳同构手法，文案/形态换面板口径）+ §4 红线三联动漏斗（三路输入
// 统一 applyFrequencyState → 红线下发累计联动集合 _linkageChartIds，柱状/极
// 坐标不入集合——类目/角域轴无频率语义，模态 2026-11-19 裁定同款）；柱状
// Datum 仅投影态（spec「Datum 仅投影态」场景）+缩放双态（design D4/D5）；
// 极坐标四档接档（§5.4 批，design D11/D12）：kScaleMode 语境下发/kWeightMode
// 语境计权态/Y1 标题 axisScaleSuffix 随档/刻度按档分派+切复数分量档即重置
// （resolvePolarScaleOnComplexSwitch）+语境计权通道 _ctxWeighting 五语境
// （design D12 裁定①：加权态按语境独立存取，ShowPolar 默认不勾）。§5.3 批填充（本文件
// 交付态）：研究两链填实——onResearchShow 漏斗（部分和=弹 D7 QString 键贡献项
// 对话框 mNVHContributorPickDlg 双轨重载确认排除集合、叠加=面板列表多选直接
// 产出）+ producePartialSumChart（总响应 100% 蓝实线/部分和红虚线 % 归一/差值
// 绿线 Y2/图注粉框）+ produceOverlayChart（Response 蓝粗线/逐选中面板色轮/
// Research 语境三行下发，默认 dB20）。
// 家族基座：继承 mPanelBase（参数栏控件态样式单一来源）；四处 UiPalette 取色
// QSS（图标行/滑条/面板列表/右轨）经 refreshPaletteStyles 统一重发。
// =============================================================================

#include "mpostwindow_global.h"

#include "mPanelBase.h"                 //MechMainWindow::mPanelBase（参数面板家族基座）

#include <QWidget>

#include <QList>
#include <QSet>
#include <QStringList>
#include <QVector>
#include <map>
#include <string>

class QTabWidget;
class QLineEdit;
class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QButtonGroup;
class QSlider;
class QSpinBox;
class QToolButton;

//NVHDisplayOptions/NVHContextScale 值成员（非指针）需完整类型——直接包含
//状态头（context-display-options-state 结构拆分后两者均为栈值）
#include "mPostNVHDisplayOptions.h"

#include <QColor>
#include <complex>

//单测友元前置（tests/PostWindow/tst_PostPanelContributionPanel.cpp；4.2 语境
//置定/4.3 联动/5.1 五槽回填断言读私有态——私有构造单例不为此扩公开 API）
class TestPostPanelContributionPanel;

namespace PostWindow
{
	class PanelContributionModel;
	class mPostNVHSliderBubble;   //特定频率滑条气泡（按值声明成员指针，见 _freqBubble）

	class MPOSTWINDOW_EXPORT mPostPanelContributionPanel : public MechMainWindow::mPanelBase
	{
		Q_OBJECT

	public:
		//获取单例指针（首次调用时创建；容器形态与模态外壳同族：堆常驻，无父级）
		static mPostPanelContributionPanel* getInstance();

		//析构函数
		~mPostPanelContributionPanel() override;

	private:
		//默认构造函数（私有，单例）
		explicit mPostPanelContributionPanel(QWidget* parent = nullptr);

		//单例指针
		static mPostPanelContributionPanel* _instance;

		//单测接缝（本文件头注释）
		friend class ::TestPostPanelContributionPanel;

		//四处 UiPalette 取色 QSS 统一重发（图标行/滑条/面板列表/右轨）：构造与
		//applyTheme 覆写共用（切主题后语义槽重取色，模态外壳家族对齐手法）
		void refreshPaletteStyles();

	//主题/档位重发：基类 applyTheme 非 virtual（mParamPanelBase slots 非虚），
	//按家族元方法解耦手法以同名 slot 遮蔽——先调基类版本重发参数栏控件态
	//样式，本面板四处 UiPalette 取色 QSS 随后同步重取色（模态外壳同款）
	public slots:
		void applyTheme();

	private:

		//加载结果页（页签 0）：文件选择/结果选择两可折叠分组 + 显示选项/应用钮
		QWidget* createLoadPage();

		//结果显示页（页签 1）：图表类型三选/特定频率（2D线图下替换为频率
		//范围行）/显示最高贡献量 1~30/复数分量/排序依据 + 显示选项/显示钮——
		//控件选项集随图表类型收敛（spec 结果显示页签设置项）
		QWidget* createResultDisplayPage();

		//结果研究页（页签 2）：响应研究组（频率范围回显/计算类型/去除比例/
		//选择操作/显示差值曲线+差值模式下拉，差值曲线默认勾选=面板 spec 口径）
		//+ 面板列表组（多选+全选/清空/反选/右轨工具条）+ 显示选项/显示钮
		//（R5「为所有响应点计算部分和」本期不做，无此控件——spec 研究页节）
		QWidget* createResearchPage();

		//加载成功后回显文件实际频率范围到研究页范围框 + 面板列表回填（内容=
		//面板名，多选默认全不选；spec 研究页：频率范围默认随文件）
		void refreshResearchFreqRange();

		//「…」钮（选择贡献项编辑入口）门控刷新：可用=部分和档 && 面板列表
		//选中集非空（模态外壳 2026-11-20 空选置灰裁定同款交互语言）；叠加档
		//置灰簇判据并入本函数统一计算。触发点=计算类型切换/列表选中变化/
		//列表重建回填后显式调
		void updateSelContribBtnGating();

		//研究页"显示"漏斗（模态外壳 §7.2 同构）：部分和=先弹 D7 QString 键
		//贡献项对话框确认排除集合再产出（取消/未勾选不产出）、贡献量叠加=面板
		//列表多选直接产出
		void onResearchShow();

		//研究页面板列表当前多选集（面板名，列表序）：部分和 pickedMap/叠加
		//选中集两分支单源收集（模态外壳 item data 口径的 QString 版）；亦为
		//空选守卫判据输入（「…」钮置灰已挡主流入口，漏斗内再防御一层）
		QStringList selectedResearchPanels() const;

		//加载按钮：浏览选择 pch → PanelContributionModel 装载 → 回填级联选项集
		void slot_loadFile();

		//应用按钮（加载结果页）：图表生成（produceCharts 应用链）→ 产出非空
		//才自动切"结果显示"页签（空集不跳页，模态外壳口径）
		void slot_apply();

		//图表类型三图标钮切换：折叠框标题与行集随类型切换（柱状图/极坐标图/
		//2D线图，单框动态标题）、复数分量/排序依据选项集随类型收敛（spec），
		//特定频率行与频率范围行互斥显隐（2D线图下替换）
		void slot_chartTypeChanged();

		//当前图表类型（三图标钮互斥组选中档：0 柱状/1 极坐标/2 2D线图；无选中
		//兜底 0 柱状）
		int currentChartType() const;

		//显示按钮（结果显示页）：走产出链显示链（只产当前图表类型一张）——
		//本批经 produceCharts 留桩恒空集
		void slot_show();

		QTabWidget* _tabs = nullptr;

		//—— 图表产出链骨架（应用/显示共用；本批四 producer 留桩 §5.2 批填充）——

		//当前选择元组解析（下拉文案→模型键；未就绪返回 valid()==false）。
		//面板口径：本格式无分量段，component 恒空串是合法占位——valid() 放开
		//!component.empty() 判断（模态版有该项），模型查询接口以空串 component
		//工作（PanelContributionModel 索引以空串分量占位）
		struct PointSelection
		{
			int subcaseId = -1;
			std::string resultType;
			int gridId = -1;
			std::string component;
			bool valid() const
			{
				return subcaseId >= 0 && gridId >= 0 && !resultType.empty();
			}
		};
		PointSelection currentSelection() const;

		//当前工况号（工况下拉 item userData 回取；空下拉/未加载返回 -1，
		//维持 currentSelection 有效性门语义——模态外壳同款）
		int currentSubcaseId() const;

		//产出入口（模态外壳 §3.1 同构）：覆盖确认→布局映射→组命令内产出→
		//收尾激活；返回本次产出 chartId 集合（取消/失败返回空，slot_apply
		//空集不跳页），并累计频域图入 §4 红线联动集合 _linkageChartIds
		QList<int> produceCharts(bool showChain);

		//应用链响应曲线 producer（模态外壳 §3.3 同构；总响应合成单条）
		int produceResponseCurve(int pageId, int reuseChartId = -1);

		//2D线图 producer（模态外壳 §3.4 同构；频率范围+RSS 排序前 N 曲线族
		//+Others 红虚线+Ranked By 粉框标签；曲线族命名 spec 两串）
		int produce2DLineChart(int pageId, int reuseChartId = -1);

		//柱状图 producer（模态外壳 §3.5/3.6 同构，缩放双态 design D4/D5：
		//投影 {Linear,%Plot} 数据级换算+Datum 仅投影态；幅值 {Linear,Log,dB10,
		//dB20} 轴刻度档下发无 Datum；成柱集记录+第 4 钮启用）
		int produceBarChart(int pageId, int reuseChartId = -1);

		//极坐标图 producer（模态外壳 §3.7 同构；四档接档（tasks §5.4，design
		//D11/D12）：kScaleMode 语境下发/kWeightMode 语境计权态/Y1 标题
		//axisScaleSuffix 随档/刻度按档分派——Linear 显式 6 环/无次环，Log/dB
		//走引擎每十倍环 decade 路径缺省 5/11）
		int producePolarChart(int pageId, int reuseChartId = -1);

		//—— §4 特定频率红线三联动（模态外壳同构）——

		//三联动漏斗（任一路输入统一入口）：最近频率点归一 → 三路状态回写
		//（输入框/滑条阻塞互斥）→ 红线下发累计联动集合 _linkageChartIds（视图
		//未物化空跳过）。图表内容不随频率重绘（模态 2026-11-11 用户需求澄清
		//同款：辅助图内容随下一次"显示"按当期频率再产出）
		void applyFrequencyState(double freq);

		//视图→面板：画布左键频率拾取（工厂中继带 chartId，X 已在视图侧吸附
		//最近数据点）；仅处理本功能累计产出的频域图事件（_linkageChartIds 过滤）
		void onCanvasFrequencyPicked(int chartId, double xValue);

		//极坐标"首尾相接"形态下发（视图态不进命令栈，模态外壳 §5.3 同构）：
		//随显示选项"显示"行（displayPhase）应用到本图视口；视图未物化空跳过
		//（物化后随下次下发补齐）
		void applyPolarChainForm(int chartId);

		//响应类 Y 轴标题（2026-11-24 需求大图裁定：词面 "Acoustic Response"，原
		//"Structural Response" 作废）："Acoustic Response " + 缩放后缀（随 ctx
		//语境档+当语境计权——响应曲线取 Load、部分和/叠加取 Research）
		QString acousticAxisTitle(int ctx) const;

		//响应曲线 Y 轴标题（Load 语境档 acousticAxisTitle 便捷入口）
		QString responseAxisTitle() const;

		//图表标题行 1（六图统一全句"Subcase N - Panel Participation to Fluid Grid
		//(Global)"，无条件）。工程树图表节点名不再写此句（2026-11-26 裁定：用引擎
		//缺省名 XY Plot / Bar Plot / Polar Plot，撤 2026-11-24「节点名=行 1」）
		static QString subcaseHeaderLine(int subcaseId);

		//参与量轴标题：%Plot="% Participation"（数据级换算档无后缀），其余
		//"Participation (Scale=…)"（2026-11-26 裁定字面；后缀读各语境档+公共行计权）
		QString participationAxisTitle(int ctx) const;

		//响应点表头令牌：响应点名称框非空→以名称替换表头行内 ID 令牌（各段
		//整体换名，simplified 折叠换行）；空→ID 数字。仅表头消费——曲线名/
		//来源五元组/Note 维持 ID 口径（模态 2026-11-16 用户裁定同款）
		QString pointHeaderToken(const PointSelection& sel) const;

		//排序依据英文名（Note 末行/Ranked By 标签；读排序依据组合框——柱状/2D
		//路径口径）
		QString sortMetricEnglishName(bool rss = false) const;

		//排序依据英文名纯映射（rss=RSS 档后缀、projected=投影绝对值口径）——
		//极坐标表头按真实排序口径（复数分量组合框）取值，排序依据组合框不参与
		//极坐标排序（模态外壳同款分工）
		static QString sortMetricEnglishText(bool rss, bool projected);

		//—— 产出链可测纯逻辑（单测经 friend 接缝直调；语义锚=模态外壳同款
		//实现，tasks §5.2 验收要求抽静态可测）——

		//2D线图标题行（2026-11-24 需求大图裁定："Projected Participation @ <响应
		//点> (Panels)" / "Participation Magnitude @ <响应点> (Panels)"——Ranked By
		//说明只在图内粉框，不再内嵌标题）
		static QString chart2DTitleLine(bool projected, const QString& pointToken);

		//柱状图标题行（表头行 2；"(Panels)" 尾注；频率整数去尾零且 Hz 前无空格
		//=2026-11-24 需求大图裁定 "(Frequency = 48Hz)"，原 'f' 2 形态作废）
		static QString chartBarTitleLine(bool projected, const QString& pointToken,
			double freq);

		//极坐标图标题行（两组合同式恒幅值形态，模态外壳同款；"(Panels)" 尾注）
		static QString chartPolarTitleLine(const QString& pointToken, double freq);

		//%Plot 数据级换算（贡献/总响应×100；总响应 0 防除零回退原值——模态
		//valueOf 同式，design D6）
		static double percentPlotValue(double rawValue, double totalAbs);

		//部分和红虚线 % 归一值：|partial|/|total|×100，总响应 0 防除零回退 0
		//（模态研究页同式，§5.3 抽静态可测）
		static double partialSumPctValue(double partialAbs, double totalAbs);

		//部分和图左轴取值（2026-11-24 裁定：%Plot 档保留 % 归一画法——
		//partialSumPctValue 同式；其余档原值随轴刻度档变换）
		static double partialSumPlotValue(bool percentPlot, double valueAbs,
			double totalAbs);

		//差值曲线值：% of Response 档=|diff|/|total|×100（总响应 0 回退 0），
		//Scale same as Response 档=|diff| 绝对值（模态研究页同式）
		static double differenceChartValue(bool pctMode, double diffAbs,
			double totalAbs);

		//柱状 Others 聚合（模态 2026-11-18 裁定同式）：投影=非前 N 带符号投影
		//直和；幅值=残差复向量 |total − Σ 前 N 原始复数|
		static double barOthersValue(bool projected, const std::complex<double>& total,
			const std::map<QString, std::complex<double>>& panelContributions,
			const QSet<QString>& topPanels);

		//最高贡献量截取（请求值 1~30 → 不超池深钳制；池深不足取池深——模态
		//qBound 同式）
		static int clampTopN(int requestedTopN, int poolSize);

		//柱状 Datum 基准线规格（投影专属四条：1/2=域顶红/灰、3/4=域底蓝/灰，
		//仅 1/3 带标签 In-Phase/Out-of-Phase——模态 2026-11-17 第六批②A 裁定
		//同构；幅值态返回空集=不生成，spec「Datum 仅投影态」）
		struct BarDatumSpec
		{
			double value = 0.0;
			QColor color;
			const char* label = "";    //空串=无标签（中间两条无标签）
		};
		static QVector<BarDatumSpec> barDatumSpecs(bool projected, double yMin,
			double yMax);

		//部分和图 producer（模态外壳 §7.3 同构，键=面板名 QString；tasks §5.3
		//批填实：2026-11-24 裁定改左轴真实数值随研究页缩放档（Response/Partial
		//sum 同轴），%Plot 档保留 % 归一画法；差值绿线 Y2/粉框注解）
		int producePartialSumChart(const std::map<QString, double>& panelRatiosPercent,
			bool excludeOp);

		//贡献量叠加图 producer（模态外壳 §7.4 同构，键=面板名；Response 蓝粗线
		//+逐选中面板色轮曲线，Y 轴 Research 语境三行下发）
		int produceOverlayChart(const QStringList& selectedPanels);

		//§6.1 显示选项对话框：五语境路由（加载/研究/结果显示按当前图表类型
		//三档）模态 exec 回显本语境存量档；确定经双结果回写语境缩放+公共行
		//（应用到后续生成），取消不动
		void onDisplayOptions();

		//—— 文件选择组 ——
		QLineEdit* _filePathEdit = nullptr;     //pch 路径回显（只读）
		QPushButton* _browseBtn = nullptr;      //浏览…
		QPushButton* _loadBtn = nullptr;        //加载

		//—— 结果选择组（五项；矢量分量行 2026-11-23 用户裁定移除，本格式无分量段）——
		QComboBox* _subcaseCombo = nullptr;     //工况
		QComboBox* _resultTypeCombo = nullptr;  //结果类型
		QComboBox* _pointIdCombo = nullptr;     //响应点ID
		QComboBox* _resultSetsCombo = nullptr;  //结果集（固定 Panels）
		QLineEdit* _pointNameEdit = nullptr;    //响应点名称（可编辑，默认空，不自动回显）

		QPushButton* _displayOptionsBtn = nullptr;  //显示选项
		QPushButton* _applyBtn = nullptr;           //应用（加载成功后解禁）

		//—— 结果显示页控件 ——
		QWidget* _iconRow = nullptr;            //图表类型图标行容器（UiPalette 取色
		                                        //QSS 挂此层，refreshPaletteStyles 重发）
		QToolButton* _chartTypeBtns[3] = { nullptr, nullptr, nullptr };
		                                        //图表类型图标钮（柱状/极坐标/2D线图）
		QButtonGroup* _chartTypeBtnGroup = nullptr; //互斥组（防再点已选项取消选中）
		MechMainWindow::FoldSection* _rdFold = nullptr;  //图表档折叠框（单框动态标题）
		QLineEdit* _freqEdit = nullptr;         //特定频率（数值输入框）
		QSlider* _freqSlider = nullptr;         //特定频率滑条（按频率点索引步进）
		mPostNVHSliderBubble* _freqBubble = nullptr; //特定频率滑条气泡（拖动/点击轨道/
		                                        //键盘调节期间显示，2026-11-26 用户裁定）
		QWidget* _freqRangeRow = nullptr;       //频率范围行（2D线图档框内行，与
		                                        //特定频率/滑条行互斥）
		QLineEdit* _freqStartEdit = nullptr;    //起始 Hz
		QLineEdit* _freqEndEdit = nullptr;      //终止 Hz
		QLabel* _freqRangeHint = nullptr;       //"频率范围：a Hz ~ b Hz" 说明行
		QComboBox* _topNCombo = nullptr;        //显示最高贡献量（1~30 默认 10）
		QComboBox* _complexCombo = nullptr;     //复数分量（选项集随图表类型收敛）
		QComboBox* _complexSortCombo = nullptr; //排序依据（选项集随图表类型收敛）
		QPushButton* _rdOptionsBtn = nullptr;   //显示选项（结果显示页）
		QPushButton* _showBtn = nullptr;        //显示

		//—— 结果研究页控件 ——
		QComboBox* _calcTypeCombo = nullptr;    //计算类型：部分和/贡献量叠加
		QLineEdit* _rFreqStartEdit = nullptr;   //频率范围起（回显文件实际范围）
		QLineEdit* _rFreqEndEdit = nullptr;     //频率范围止（回显文件实际范围）
		QLabel* _rFreqRangeHint = nullptr;      //频率范围提示行（加载后回写实际范围）
		QSpinBox* _excludePctSpin = nullptr;    //去除比例(%)（叠加模式置灰）
		QComboBox* _pickOpCombo = nullptr;      //选择操作 Exclude/Include
		QCheckBox* _diffCheck = nullptr;        //显示差值曲线（默认勾选=面板 spec 口径）
		QComboBox* _diffModeCombo = nullptr;    //差值模式：% of Response / Scale same as Response
		QListWidget* _panelList = nullptr;      //面板列表（多选，内容=面板名，初始空）
		QPushButton* _rOptionsBtn = nullptr;    //显示选项（研究页）
		QPushButton* _rShowBtn = nullptr;       //显示（研究页）
		QWidget* _listRail = nullptr;           //面板列表右轨容器（UiPalette 取色
		                                        //QSS 挂此层，refreshPaletteStyles 重发）
		QToolButton* _selAllBtn = nullptr;      //面板列表右轨图标钮：全选
		QToolButton* _selNoneBtn = nullptr;     //清空
		QToolButton* _selInvBtn = nullptr;      //反选
		QToolButton* _selBarBtn = nullptr;      //第 4 钮：选中柱状图显示面板（模态
		                                        //外壳 D2 同构；柱状图成柱后启用，
		                                        //§5.2 批 producer 成柱重记录）
		QSet<QString> _barChartBarPanels;       //最近一次柱状图成柱面板名集（第 4 钮
		                                        //点击按集合选中列表命中行；loadFile 清空）
		QToolButton* _selContribBtn = nullptr;  //第 5 钮「…」：选择贡献项对话框入口
		                                        //（D7 QString 键重载，§5.3 批接线：
		                                        //onResearchShow 部分和分支弹框）

		QList<int> _producedChartIds;           //本次产出 chartId 集合（落位收口/
		                                        //激活用；红线联动作用域见
		                                        //_linkageChartIds）
		QList<int> _linkageChartIds;            //§4 红线联动作用域=本功能累计产出
		                                        //的频域图（chartType∉{1 柱状,
		                                        //3 极坐标}，换文件重置——模态
		                                        //2026-11-19 裁定累计口径同款）
		int _producedAuxChartId = -1;           //显示选项确定后补发形态的辅助图
		                                        //id（极坐标；-1 无）
		int _producedAuxChartType = -1;         //辅助图类型（0 柱状/1 极坐标）

		PanelContributionModel* _model = nullptr;   //$PANEL 数据模型（任务 3.2）
		//显示选项：公共行单份 + 缩放三元组按五语境独立（同模态外壳；面板五语境
		//起步档构造期置定，见本文件头注释 design D3）+ 计权按五语境独立（design
		//D12 裁定①，2026-11-20：加权态从公共行单值改为按语境独立存储，仿
		//_ctxScale 先例——模态外壳不接入，仍走公共行）
		NVHDisplayOptions _commonOpts;              //公共行（显示/加权/单位/绘图布局/设为全局）
		NVHContextScale _ctxScale[NVHCtx_Count];    //语境缩放（下标=NVHDisplayCtx）
		NVHContextWeighting _ctxWeighting[NVHCtx_Count]; //语境计权（下标=NVHDisplayCtx；
		                                                 //ShowPolar 构造期置 on=false，
		                                                 //其余缺省勾选 A）
	};
} // namespace PostWindow
