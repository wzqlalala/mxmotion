//-----------------------------------------------------------------------------
// mPostNodeContributionPanel —— NVH工具集·节点贡献量分析外壳实现
//
// openspec add-node-contribution-analysis tasks 4.2~4.6（design D4~D9）。结构母本
// =面板壳 mPostPanelContributionPanel（同目录），控件规格族照两壳：行控件高 26
// （家族令牌 H）、图标钮 24×24+图标 18、底部两钮等宽铺满、页顶边距 rowGap、无逐
// 控件 QSS（UiPalette 取色 QSS 三处挂容器级经 refreshPaletteStyles 统一重发）。
// 本期有效面：加载页全链 + 应用链响应曲线 + 结果显示页峰值列表 / 红线；高级
// 选择五行、结果显示页两钮、整个结果研究页按原型置灰不接信号（N10）。
// 节点独有：Y 轴后缀等号式（N9）、表头四行、列表项科学计数、图例白底实心与
// 节点名不写（N15）。读取入口占位（Q20），加载对任何文件恒走失败弹窗。
// 研究页去除节点行（2026-11-27）：mPost 通用拾取条（mPostGeneralPickUp 工厂，云图 /
// 爆炸 / 阵列同款）替换占位文字钮；条体激活→视口节点拾取过滤器的收口随家族
// pickActiveChanged 链（整页置灰期不可激活）。
//-----------------------------------------------------------------------------
#include "mPostNodeContributionPanel.h"

#include "mPostNodeContributionModel.h"
#include "mNVHDisplayOptionsDlg.h"      //显示选项对话框（加载语境，回显 / 回写）
#include "mPostNVHCurveDecor.h"         //产出曲线图例钉名+线宽统一（三壳共享）
#include "mPostNVHReuseClear.h"         //复用清空副轴（三壳共享，2026-11-26）
#include "mFoldSection.h"               //MechMainWindow::FoldSection / PanelLabel（共享折叠分组）
#include "UiPalette.h"                  //MxFunctions::UiPalette 语义槽
#include "mFramelessMessageBox.h"       //加载失败 / 覆盖确认 / 缺数据提示框（家族形态）
#include "MyTabBar.h"                   //MechMainWindow::MyTabBar（扁平页签钦定件）
#include "mDockLayoutManager.h"         //产出链收尾回抬本面板 dock
#include "CurveView/mCurveViewportFactory.h"   //落点 / 红线中继 / 收尾激活（产出链）
#include "CurveView/mCurveChartView.h"         //频率红线下发（chartView(chartId)）
#include "CurveCore/mCurveDocController.h"     //产出链门面
#include "CurveCore/CurveDocument.h"           //文档查询（childNodeIds / nodeType / parentNodeId）
#include "CurveCore/CurveDefine.h"             //CurveProp / CurveNodeType / CurveLegendData
#include "CurveWidgets/mCurveEditorWidgets.h"  //PostCurve::mCurveCheckBox（通用勾选框）
#include "mPostGeneralPickUp.h"        //去除节点通用拾取条工厂（createPickWidget）
#include "mGlobalSignals.h"            //拾取失活恢复工具栏拾取类型白名单
#include "mxr/view/REBUILD_PostRend.h" //拾取过滤器 PickFilter
#include "mpostwindow_global.h"

#include <QApplication>                 //表头三级字体
#include <QColor>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QEvent>
#include <QFileDialog>
#include <QFont>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QToolButton>
#include <QTabWidget>
#include <QUndoStack>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <string>

namespace PostWindow {

namespace {

//面板页签容器：唯一目的是暴露 protected setTabBar 换装工程扁平页签 MyTabBar
//（规则 1.2；两壳同款）。documentMode 关掉原生页签基座与 pane 边框
class NodeTabWidget : public QTabWidget
{
public:
	explicit NodeTabWidget(QWidget* panelParent = nullptr)
		: QTabWidget(panelParent)
	{
		auto* bar = new MechMainWindow::MyTabBar(this);
		bar->setBaselineEnabled(true);
		setTabBar(bar);
		setDocumentMode(true);
	}
};

//产出链收尾回抬本面板 dock（两壳同款）：图表激活链尾环把与 NVHToolSet 同标签组的
//「参数」dock 置前盖住本面板，链走完后把本面板抬回前台
void reassertToolSetDock()
{
	if (QCoreApplication::closingDown()) {
		return;
	}
	MechMainWindow::mDockLayoutManager::getInstance()->activateDock(QStringLiteral("NVHToolSet"));
}

//复用布局清空重建（design D1）：删除图表下全部曲线 / 基准线 / 注释子树 + 副轴
//（共享头 removeSecondaryAxesOnReuse：右轴不随曲线清，不清则同窗反复生成逐枚累积；
//复数图 Phase 副轴为固定骨架成员自动保留）；主轴 / 图例 / 图表本体保留；须处于
//beginMacro 宏内随整组撤销
void clearChartContent(PostCurve::mCurveDocController* controller, int chartId)
{
	auto* doc = controller->document();
	const auto children = doc->childNodeIds(chartId);
	for (int childId : children) {
		const auto type = doc->nodeType(childId);
		if (type == PostCurve::CurveNodeType::Curve
			|| type == PostCurve::CurveNodeType::Baseline
			|| type == PostCurve::CurveNodeType::Annotation) {
			controller->removeNode(childId);
		}
	}
	removeSecondaryAxesOnReuse(controller, chartId);
}

//布局 0（当前视图页打开新窗口）落点解析（两壳 A0 修复同构）：落点 = 当前视图页
//绑定的曲线页；无绑定页时新建曲线页并绑到当前视图页 + 页名对齐。返回落点曲线页
//id（<0 = 解析失败）
int resolveCurrentViewPageTarget(PostCurve::mCurveViewportFactory* factory,
	PostCurve::mCurveDocController* controller, const QString& fallbackName)
{
	const int viewPageId = factory->currentViewPageId();
	int pageId = viewPageId >= 0 ? controller->curvePageIdForViewPage(viewPageId) : -1;
	if (pageId < 0) {
		pageId = controller->addPage(fallbackName);
		if (viewPageId >= 0) {
			controller->setPageViewPageId(pageId, viewPageId);
			const QString name = factory->viewPageName(viewPageId);
			if (!name.isEmpty())
				controller->setPageName(pageId, name);
		}
	}
	return pageId;
}

//底部两钮行工厂（两壳同形态：等宽铺满内容区、缝 = rowGap、高 26、左右缘 = fieldInset）
QHBoxLayout* makeButtonRow(QPushButton* left, QPushButton* right)
{
	for (QPushButton* btn : { left, right }) {
		btn->setFixedHeight(26);
		btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	}
	auto* row = new QHBoxLayout();
	row->setContentsMargins(MxFunctions::UiMetrics::fieldInset(), 0,
		MxFunctions::UiMetrics::fieldInset(), 0);
	row->setSpacing(MxFunctions::UiMetrics::rowGap());
	row->addWidget(left, 1);
	row->addWidget(right, 1);
	return row;
}

} // namespace

//单例（堆常驻，无父级，随主窗口生命周期；两壳同款）
mPostNodeContributionPanel* mPostNodeContributionPanel::_instance = nullptr;

mPostNodeContributionPanel* mPostNodeContributionPanel::getInstance()
{
	if (_instance == nullptr) {
		_instance = new mPostNodeContributionPanel();
	}
	return _instance;
}

mPostNodeContributionPanel::~mPostNodeContributionPanel()
{
	delete _model;
	_instance = nullptr;
}

mPostNodeContributionPanel::mPostNodeContributionPanel(QWidget* parent)
	: MechMainWindow::mPanelBase(parent)
	, _model(new NodeContributionModel)
{
	//语境置定（design D5，需求大图 01「默认选项」）：全语境 dB 参考 20e-12；加载
	//语境起步 dB20；计权默认不勾（加载语境副本与公共行同置，对话框回显即不勾）
	for (int ctx = 0; ctx < NVHCtx_Count; ++ctx) {
		_ctxScale[ctx].db10Ref = 20.0e-12;
		_ctxScale[ctx].db20Ref = 20.0e-12;
	}
	_ctxScale[NVHCtx_Load].scale = NVHScale_dB20;
	_ctxWeighting[NVHCtx_Load].on = false;
	_commonOpts.weightingOn = false;
	//公共行其余缺省不动（不显示相位 / 布局 = 当前视图页新窗口 / 设为全局不勾）
	setObjectName(QStringLiteral("mPostNodeContributionPanel"));
	//面板边距对齐家族（两壳同款 2,0,2,0，内缩由折叠框自理）
	auto* mainLayout = new QVBoxLayout(this);
	mainLayout->setContentsMargins(2, 0, 2, 0);
	mainLayout->setSpacing(0);

	_tabs = new NodeTabWidget(this);
	_tabs->addTab(createLoadPage(), tr("加载结果"));
	_tabs->addTab(createResultDisplayPage(), tr("结果显示"));
	_tabs->addTab(createResearchPage(), tr("结果研究"));
	mainLayout->addWidget(_tabs);

	//三页构建完成后首次设色（图标行 / 峰值列表 / 右轨三处 UiPalette QSS；此后切
	//主题经 applyTheme 覆写重发）
	refreshPaletteStyles();
}

// =============================================================================
// 加载结果页（design D4：文件选择 / 结果选择四行 / 显示选项 + 应用）
// =============================================================================

QWidget* mPostNodeContributionPanel::createLoadPage()
{
	auto* page = new QWidget(this);
	auto* pageLayout = new QVBoxLayout(page);
	//顶边距 = rowGap（页签行基线→首条折叠头气口，家族令牌）
	pageLayout->setContentsMargins(0, MxFunctions::UiMetrics::rowGap(), 0, 0);
	pageLayout->setSpacing(4);

	//—— 文件选择组（标签逐字「节点贡献量结果」）——
	auto* fileFold = new MechMainWindow::FoldSection(tr("文件选择"), page);
	_filePathEdit = new QLineEdit(page);
	_filePathEdit->setReadOnly(true);
	_filePathEdit->setPlaceholderText(tr("请选择节点贡献量 h3d 结果文件"));
	_browseBtn = new QPushButton(page);
	_browseBtn->setFixedHeight(26);
	_browseBtn->setFixedWidth(26);
	_browseBtn->setIcon(QIcon(QStringLiteral(":/mMainWidgets/Icon/PostCurve/nvh_file_browse.png")));
	_browseBtn->setIconSize(QSize(18, 16));   //供图原生 18×16，免缩放畸变
	_browseBtn->setToolTip(tr("浏览"));
	_loadBtn = new QPushButton(tr("加载"));
	fileFold->addRow(new PanelLabel(tr("节点贡献量结果")), _filePathEdit, _browseBtn);
	//加载钮独立行铺满（空标签行落字段列）；路径非空才可用
	_loadBtn->setFixedHeight(26);
	_loadBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	_loadBtn->setEnabled(false);
	fileFold->addRow(QString(), _loadBtn);

	//—— 结果选择组（四行；三个下拉窄栏自适应——长工况名 / 结果集名不顶高参数栏）——
	_resultFold = new MechMainWindow::FoldSection(tr("结果选择"), page);
	_subcaseCombo = new QComboBox(page);
	_pointIdCombo = new QComboBox(page);
	_pointNameEdit = new QLineEdit(page);       //可编辑，默认空，不回显（N11）
	_resultSetsCombo = new QComboBox(page);
	for (QComboBox* combo : { _subcaseCombo, _pointIdCombo, _resultSetsCombo }) {
		combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		combo->setMinimumContentsLength(4);
	}
	_resultFold->addRow(tr("工况"), _subcaseCombo);
	_resultFold->addRow(tr("响应点ID"), _pointIdCombo);
	_resultFold->addRow(tr("响应点名称"), _pointNameEdit);
	_resultFold->addRow(tr("结果集"), _resultSetsCombo);

	//—— 显示选项 / 应用钮行 ——
	_displayOptionsBtn = new QPushButton(tr("显示选项"));
	_applyBtn = new QPushButton(tr("应用"));
	auto* btnRow = makeButtonRow(_displayOptionsBtn, _applyBtn);

	pageLayout->addWidget(fileFold);
	pageLayout->addWidget(_resultFold);
	pageLayout->addLayout(btnRow);
	pageLayout->addStretch();

	//—— 接线 ——
	connect(_browseBtn, &QPushButton::clicked, this, [this]()
		{
			const QString path = QFileDialog::getOpenFileName(this, tr("打开文件"),
				QString(), tr("H3D File (*.h3d)"));
			if (!path.isEmpty()) {
				_filePathEdit->setText(path);
			}
		});
	//「加载」可用性随路径（唯一随路径变化的钮）
	connect(_filePathEdit, &QLineEdit::textChanged, this, [this](const QString& text)
		{
			_loadBtn->setEnabled(!text.isEmpty());
		});
	connect(_loadBtn, &QPushButton::clicked, this, &mPostNodeContributionPanel::slot_loadFile);
	connect(_applyBtn, &QPushButton::clicked, this, &mPostNodeContributionPanel::slot_apply);
	connect(_displayOptionsBtn, &QPushButton::clicked, this,
		&mPostNodeContributionPanel::onDisplayOptions);
	//切工况 → 研究页范围随当前工况频率表刷新（回显两位小数）
	connect(_subcaseCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
		this, [this](int) { refreshResearchFreqRange(); });
	//未加载态置灰（四行 + 两钮；加载成功后 setLoadedUiEnabled(true) 解禁）
	setLoadedUiEnabled(false);
	return page;
}

// =============================================================================
// 结果显示页（design D9：云图图标行 + 高级选择五行 + 频率选择列表 + 两钮；
// 除峰值列表与右轨三钮外本页控件全部置灰、不接信号）
// =============================================================================

QWidget* mPostNodeContributionPanel::createResultDisplayPage()
{
	auto* page = new QWidget(this);
	auto* pageLayout = new QVBoxLayout(page);
	pageLayout->setContentsMargins(0, MxFunctions::UiMetrics::rowGap(), 0, 0);
	pageLayout->setSpacing(4);

	//—— 云图图标行（家族图标钮 24×24 + 图标 18；云图属下一期 → 置灰占位）——
	_iconRow = new QWidget(page);
	auto* iconLay = new QHBoxLayout(_iconRow);
	iconLay->setContentsMargins(0, 0, 0, 0);
	iconLay->setSpacing(4);
	_cloudBtn = new QToolButton(_iconRow);
	_cloudBtn->setFixedSize(24, 24);
	_cloudBtn->setIcon(QIcon(QStringLiteral(":/mMainWidgets/Icon/PostCurve/nvh_result_cloud.png")));
	_cloudBtn->setIconSize(QSize(18, 18));
	_cloudBtn->setToolTip(tr("云图"));
	_cloudBtn->setEnabled(false);
	iconLay->addWidget(_cloudBtn);
	iconLay->addStretch(1);   //贴左防线（一行全 Fixed 无 stretch 会被均分摊开）
	pageLayout->addWidget(_iconRow);

	//—— 高级选择（五行原型字面，默认 X / 投影 / 指定频率 / Arithmetic / A weighted
	//response；本期置灰不接信号，值不消费）——
	auto* advancedFold = new MechMainWindow::FoldSection(tr("高级选择"), page);
	_directionCombo = new QComboBox(page);
	_directionCombo->addItems({ tr("X"), tr("Y"), tr("Z") });
	_complexCombo = new QComboBox(page);
	_complexCombo->addItems({ tr("投影"), tr("实部"), tr("虚部"), tr("幅值"), tr("相位") });
	_freqOptionCombo = new QComboBox(page);
	_freqOptionCombo->addItems({ tr("指定频率"), tr("频率和") });
	_sumModeCombo = new QComboBox(page);
	_sumModeCombo->addItem(tr("Arithmetic"));
	_weightingCombo = new QComboBox(page);
	_weightingCombo->addItem(tr("A weighted response"));
	advancedFold->addRow(tr("方向分量"), _directionCombo);
	advancedFold->addRow(tr("复数分量"), _complexCombo);
	advancedFold->addRow(tr("频率选项"), _freqOptionCombo);
	advancedFold->addRow(tr("求和方式"), _sumModeCombo);
	advancedFold->addRow(tr("频率计权"), _weightingCombo);
	for (QComboBox* combo : { _directionCombo, _complexCombo, _freqOptionCombo,
			_sumModeCombo, _weightingCombo }) {
		advancedFold->setRowEnabled(combo, false);   //行标签随编辑器一并置灰
	}
	advancedFold->refreshLayout();   //追加行契约（mFoldSection「追加后需 refreshLayout()」）
	pageLayout->addWidget(advancedFold);

	//—— 频率选择：峰值频率列表（多选，可见高 198）+ 右轨竖排三钮（24×24、缝 10）——
	auto* peakFold = new MechMainWindow::FoldSection(tr("频率选择"), page);
	{
		auto* listWrap = new QWidget(page);
		auto* listLayout = new QHBoxLayout(listWrap);
		//块横边距 = fieldInset（addBlock 块挂内容区 VBox 零边距，自补横边距对齐表单）
		listLayout->setContentsMargins(MxFunctions::UiMetrics::fieldInset(), 0,
			MxFunctions::UiMetrics::fieldInset(), 0);
		listLayout->setSpacing(10);
		_peakList = new QListWidget(page);
		_peakList->setSelectionMode(QAbstractItemView::MultiSelection);
		_peakList->setFixedHeight(198);
		//取色 QSS 在 refreshPaletteStyles（QListWidget::item 三态全钉，切主题重取色）
		listLayout->addWidget(_peakList, 1);
		_listRail = new QWidget(listWrap);
		auto* railLay = new QVBoxLayout(_listRail);
		railLay->setContentsMargins(0, 0, 0, 0);
		railLay->setSpacing(10);
		const auto railBtn = [this, railLay](const char* iconRes, const QString& tip)
		{
			auto* btn = new QToolButton(_listRail);
			btn->setFixedSize(24, 24);
			btn->setIconSize(QSize(18, 18));
			btn->setIcon(QIcon(QLatin1String(iconRes)));
			btn->setToolTip(tip);
			railLay->addWidget(btn);
			return btn;
		};
		_selAllBtn = railBtn(":/mMainWidgets/Icon/post/nvh_mode_all.svg", tr("全选"));
		_selNoneBtn = railBtn(":/mMainWidgets/Icon/post/nvh_mode_none.svg", tr("全不选"));
		_selInvBtn = railBtn(":/mMainWidgets/Icon/post/nvh_mode_invert.svg", tr("反选"));
		railLay->addStretch(1);   //贴顶防线
		listLayout->addWidget(_listRail);
		peakFold->addBlock(listWrap);
		peakFold->refreshLayout();
	}

	//—— 显示选项 / 显示钮行（本期置灰：云图属下一期）——
	_rdOptionsBtn = new QPushButton(tr("显示选项"));
	_rdShowBtn = new QPushButton(tr("显示"));
	_rdOptionsBtn->setEnabled(false);
	_rdShowBtn->setEnabled(false);
	auto* showBtnRow = makeButtonRow(_rdOptionsBtn, _rdShowBtn);

	pageLayout->addWidget(peakFold);
	pageLayout->addLayout(showBtnRow);
	pageLayout->addStretch();

	//—— 接线（本页仅列表与右轨三钮有效）——
	connect(_selAllBtn, &QAbstractButton::clicked, this, [this]()
		{
			for (int i = 0; i < _peakList->count(); ++i)
				_peakList->item(i)->setSelected(true);
		});
	connect(_selNoneBtn, &QAbstractButton::clicked, this, [this]()
		{
			_peakList->clearSelection();
		});
	connect(_selInvBtn, &QAbstractButton::clicked, this, [this]()
		{
			for (int i = 0, n = _peakList->count(); i < n; ++i) {
				auto* it = _peakList->item(i);
				it->setSelected(!it->isSelected());
			}
		});
	//红线落点（design D8）：鼠标点选先记「最近点中行」再解析（itemPressed 在选择
	//变化之后到达，此处解析为终态）；程序化选中（右轨三钮 / 列表重建）经
	//itemSelectionChanged 到达，沿用既有最近点中行
	connect(_peakList, &QListWidget::itemSelectionChanged, this,
		&mPostNodeContributionPanel::applyRedLine);
	connect(_peakList, &QListWidget::itemPressed, this, [this](QListWidgetItem* item)
		{
			_lastClickedRow = _peakList->row(item);
			applyRedLine();
		});
	return page;
}

// =============================================================================
// 结果研究页（design D9：整页置灰，本期除拾取条激活收口外不接信号；范围行加载后照常回显）
// =============================================================================

QWidget* mPostNodeContributionPanel::createResearchPage()
{
	auto* page = new QWidget(this);
	auto* pageLayout = new QVBoxLayout(page);
	pageLayout->setContentsMargins(0, MxFunctions::UiMetrics::rowGap(), 0, 0);
	pageLayout->setSpacing(4);

	//—— 响应研究组：频率范围提示 → 起始 / 终止 / Hz → 计算类型 → 去除比例 → 求和算法 ——
	auto* researchFold = new MechMainWindow::FoldSection(tr("响应研究"), page);
	_rFreqRangeHint = new QLabel(page);
	researchFold->addRow(_rFreqRangeHint);   //跨列行
	_rFreqStartEdit = new QLineEdit(page);
	_rFreqStartEdit->setFixedWidth(70);
	_rFreqEndEdit = new QLineEdit(page);
	_rFreqEndEdit->setFixedWidth(70);
	{
		auto* rangeRow = new QWidget(page);
		auto* rangeLayout = new QHBoxLayout(rangeRow);
		rangeLayout->setContentsMargins(0, 0, 0, 0);
		rangeLayout->setSpacing(6);
		rangeLayout->addWidget(new QLabel(tr("起始"), rangeRow));
		rangeLayout->addWidget(_rFreqStartEdit);
		rangeLayout->addWidget(new QLabel(tr("终止"), rangeRow));
		rangeLayout->addWidget(_rFreqEndEdit);
		rangeLayout->addWidget(new QLabel(QStringLiteral("Hz"), rangeRow));
		researchFold->addRow(rangeRow);
	}
	_calcTypeCombo = new QComboBox(page);
	_calcTypeCombo->addItems({ tr("部分节点求和"), tr("忽略相位求和") });
	researchFold->addRow(tr("计算类型"), _calcTypeCombo);
	_excludePctSpin = new QSpinBox(page);
	_excludePctSpin->setRange(0, 100);
	_excludePctSpin->setValue(100);
	researchFold->addRow(tr("去除比例 (%)"), _excludePctSpin);
	_sumAlgoCombo = new QComboBox(page);
	_sumAlgoCombo->addItems({ tr("算术和"), tr("能量幅值") });
	researchFold->addRow(tr("求和算法"), _sumAlgoCombo);

	//—— 选择要去除的节点：mPost 通用拾取条铺满字段列 + 柱状图图标钮（原型同位）——
	//拾取条（2026-11-27 由占位「选择节点」文字钮替换；原型两态 = 控件空态 / 已选态本尊）：
	//点条体激活视口拾取 / 再点停止、清空钮、详情弹窗、计数文案内建；CBBlue 色块 = 云图同款
	//视觉标识；空态文案「选择节点」= 原型字面。本行仅节点（白名单 Node），不出类型下拉
	auto* pickFold = new MechMainWindow::FoldSection(tr("选择要去除的节点"), page);
	_excludedNodePick = mPostGeneralPickUp::createPickWidget(CBBlue, page);
	_excludedNodePick->widget()->setObjectName("nodeExcludedPick");
	_excludedNodePick->setSelectSetBtnVisible(false);          //后处理无集合语义
	_excludedNodePick->setKeepHighlightOnDeactivate(false);    //解除拾取即清视口高亮
	_excludedNodePick->setAllowedTypes([]() {
		return QSet<MxFunctions::PickDataType>{ MxFunctions::PickDataType::Node };
	});
	_excludedNodePick->setDefultTip(tr("选择节点"));
	//拾取条激活 / 失活收口（云图 / 爆炸 / 阵列同口径；勿用 activePickSig——该信号只同步
	//前处理工具栏按钮组，对后处理视口不生效）：激活 = 后处理视口在场 + 设节点拾取过滤器
	//（无效立即失活回退）；失活 = 清过滤器 + 恢复工具栏全部拾取类型。收割 / 高亮 / 回显
	//由拾取栈控制器自管
	connect(_excludedNodePick, &mPostPickWidgetController::pickActiveChanged, this, [this](bool active)
		{
			mxr::REBUILD_PostRend* postRend = getCVM ? getCVM->getPostRenderWidget() : nullptr;
			if (active) {
				if (postRend == nullptr || postRend->getPostRender() == nullptr) {
					_excludedNodePick->setPickActive(false);
					return;
				}
				postRend->setPickFilter(mxr::PickFilter::PickMeshNode);
			} else {
				if (postRend != nullptr) {
					postRend->setPickFilter(mxr::PickFilter::PickNothing);
				}
				emit MxFunctions::mGlobalSignals::getInstance()->setPickTypesEnabledSig(QVector<bool>());
			}
		});
	_pickBarBtn = new QToolButton(page);
	_pickBarBtn->setFixedSize(24, 24);   //家族图标钮 24×24
	_pickBarBtn->setIconSize(QSize(18, 18));
	//图标 = 需求大图 03 同位位图（斜条纹柱状图，自原型抠出；@3x 供图待需求方）
	_pickBarBtn->setIcon(QIcon(QStringLiteral(":/mMainWidgets/Icon/PostCurve/nvh_pick_bar_chart.png")));
	_pickBarBtn->setToolTip(tr("选中柱状图显示节点"));
	{
		auto* pickLayout = new QHBoxLayout();
		pickLayout->setSpacing(MxFunctions::UiMetrics::rowGap());
		pickLayout->addWidget(_excludedNodePick->widget(), 1);
		pickLayout->addWidget(_pickBarBtn);
		pickFold->addRow(pickLayout);
	}

	//—— 显示差值曲线行（默认勾选 = 面板壳研究页口径；控件序 = 勾选框 → 标签 → 下拉）——
	auto* diffRow = new QWidget(page);
	_diffCheck = new PostCurve::mCurveCheckBox(page);   //通用勾选框（勿裸 QCheckBox）
	_diffCheck->setChecked(true);
	_diffModeCombo = new QComboBox(page);
	_diffModeCombo->addItems({ tr("% of Response"), tr("Scale same as Response") });
	{
		auto* diffLayout = new QHBoxLayout(diffRow);
		diffLayout->setContentsMargins(MxFunctions::UiMetrics::fieldInset(), 0,
			MxFunctions::UiMetrics::fieldInset(), 0);
		diffLayout->setSpacing(6);
		diffLayout->addWidget(_diffCheck);
		diffLayout->addWidget(new PanelLabel(tr("显示差值曲线")));
		diffLayout->addWidget(_diffModeCombo);
	}

	//—— 钮行：显示选项 / 显示 ——
	_rOptionsBtn = new QPushButton(tr("显示选项"));
	_rShowBtn = new QPushButton(tr("显示"));
	auto* rBtnRow = makeButtonRow(_rOptionsBtn, _rShowBtn);
	pageLayout->addWidget(researchFold);
	pageLayout->addWidget(pickFold);
	pageLayout->addWidget(diffRow);
	pageLayout->addLayout(rBtnRow);
	pageLayout->addStretch();
	page->setEnabled(false);   //整页置灰（N10：研究页计算属下一期）
	//拾取条白底皮肤不吃父级禁用调色板（QSS 钉了白底 / 蓝字，置灰期仍是亮态，与整页灰
	//不协调）→ 经透明度效果显式置灰（mPostSectionCut 点拾取条同款）；下期解禁研究页时
	//随之撤回（setOpacity(1.0)）
	auto* pickOpacity = new QGraphicsOpacityEffect(_excludedNodePick->widget());
	pickOpacity->setOpacity(0.45);
	_excludedNodePick->widget()->setGraphicsEffect(pickOpacity);
	return page;
}

//三处 UiPalette 取色 QSS 统一重发（构造期首次设色 + applyTheme 切主题重取色；串内不写
//注释——QSS 静默失效坑，注释在串外）：①图标行 QToolButton 透明底 / 悬停浅蓝 /
//选中蓝底；②峰值列表 item 三态全钉（全局 qss height:26+margin 漏入防线，selected
//置末；选中字色 #333333 = 先例 mTemplateCurveDlg 同款）；③右轨 QToolButton 1px
//描边透明底 / 悬停浅蓝——三处均为两壳同款容器级一次下发
void mPostNodeContributionPanel::refreshPaletteStyles()
{
	if (_iconRow != nullptr) {
		_iconRow->setStyleSheet(QStringLiteral(
			"QToolButton { background:transparent; border:none; border-radius:4px; }"
			"QToolButton:hover { background:%1; }"
			"QToolButton:checked { background:%2; }")
			.arg(MxFunctions::UiPalette::hoverHex(), MxFunctions::UiPalette::selectedHex()));
	}
	if (_peakList != nullptr) {
		_peakList->setStyleSheet(QStringLiteral(
			"QListWidget::item { height:23px; margin:0px; border:none; }"
			"QListWidget::item:hover { height:23px; margin:0px; background:%1; }"
			"QListWidget::item:selected { height:23px; margin:0px; background:%2; color:#333333; }")
			.arg(MxFunctions::UiPalette::hoverHex(), MxFunctions::UiPalette::selectedHex()));
	}
	if (_listRail != nullptr) {
		_listRail->setStyleSheet(QStringLiteral(
			"QToolButton { border:1px solid %1; border-radius:4px; background:transparent; }"
			"QToolButton:hover { background:%2; }")
			.arg(MxFunctions::UiPalette::borderHex(), MxFunctions::UiPalette::hoverHex()));
	}
}

//主题 / 档位重发（mPanelBase 覆写）：基类 applyTheme 非 virtual，同名 slot 遮蔽
void mPostNodeContributionPanel::applyTheme()
{
	MechMainWindow::mPanelBase::applyTheme();
	refreshPaletteStyles();
}

//面板隐藏（NVH 工具集切到其他壳 / dock 收起）：拾取条收口——失活 + 置隐藏态拒绝再激活
//（云图 / 爆炸 / 阵列同款）；详情弹窗为 Qt::Popup 随宿主隐藏自动关闭
void mPostNodeContributionPanel::hideEvent(QHideEvent* event)
{
	if (_excludedNodePick != nullptr) {
		_excludedNodePick->setPickWidgetVisible(false);
	}
	MechMainWindow::mPanelBase::hideEvent(event);
}

//面板重显：隐藏期 setPickWidgetVisible(false) 的对称恢复（已拾取数据保留在控件数据模型）
void mPostNodeContributionPanel::showEvent(QShowEvent* event)
{
	MechMainWindow::mPanelBase::showEvent(event);
	if (_excludedNodePick != nullptr) {
		_excludedNodePick->setPickWidgetVisible(true);
	}
}

// =============================================================================
// 加载链（design D4）
// =============================================================================

//加载态级联：结果选择四行（行标签随编辑器一并置灰）+ 加载页两钮
void mPostNodeContributionPanel::setLoadedUiEnabled(bool on)
{
	_resultFold->setRowEnabled(_subcaseCombo, on);
	_resultFold->setRowEnabled(_pointIdCombo, on);
	_resultFold->setRowEnabled(_pointNameEdit, on);
	_resultFold->setRowEnabled(_resultSetsCombo, on);
	_applyBtn->setEnabled(on);
	_displayOptionsBtn->setEnabled(on);
}

void mPostNodeContributionPanel::slot_loadFile()
{
	const QString path = _filePathEdit->text();
	if (path.isEmpty()) {
		return;
	}
	std::string error;
	//窄字符 CRT API 按本地 8 位编码解释路径（toStdString 的 UTF-8 在中文 Windows 打
	//不开中文路径）→ toLocal8Bit（家族惯例）。读取入口占位（Q20）：当前对任何文件
	//都走失败分支
	if (!_model->loadFromFile(path.toLocal8Bit().toStdString(), &error)) {
		//加载失败弹窗（spec 逐字两行文案 + 「知道了」钮；两壳九参重载 + prototypeStyle
		//先例；不区分错误类别、不展示明细）。界面不变（design D4）
		MechMainWindow::mFramelessMessageBox::warning(this, tr("提示"),
			tr("加载失败，当前选择文件不是节点贡献量结果文件，\n请替换文件后，再尝试重新加载。"),
			tr("知道了"), QString(), QString(), 0, 0, true);
		return;
	}
	fillAfterLoad();
}

void mPostNodeContributionPanel::fillAfterLoad()
{
	//工况：全部工况名字面，项数据挂工况序号（重名工况靠序号区分）；重建期阻塞
	//信号，范围回显在末尾显式做
	{
		const QSignalBlocker blocker(_subcaseCombo);
		_subcaseCombo->clear();
		for (const auto& sc : _model->subcases()) {
			_subcaseCombo->addItem(QString::fromStdString(sc.name), sc.index);
		}
		if (_subcaseCombo->count() > 0) {
			_subcaseCombo->setCurrentIndex(0);
		}
	}
	const auto fillCombo = [](QComboBox* combo, const QStringList& items)
	{
		combo->clear();
		combo->addItems(items);
		if (combo->count() > 0) {
			combo->setCurrentIndex(0);
		}
	};
	QStringList pointIds;
	for (int id : _model->responsePointIds()) {
		pointIds << QString::number(id);
	}
	fillCombo(_pointIdCombo, pointIds);
	QStringList setNames;
	for (const auto& name : _model->resultSetNames()) {
		setNames << QString::fromStdString(name);
	}
	fillCombo(_resultSetsCombo, setNames);
	//响应点名称不回显、不清空（N11）
	setLoadedUiEnabled(true);
	//重新加载 = 三元组失效：摘旧线、清联动集合、峰值列表清空（design D8）
	clearLinkageScope();
	_appliedSubcase = -1;
	_appliedPointId = -1;
	_appliedResultSet.clear();
	refreshPeakList();
	refreshResearchFreqRange();
}

//应用链：产出响应曲线，产出成功才切「结果显示」页签（空集不跳页，两壳口径）
void mPostNodeContributionPanel::slot_apply()
{
	if (_model == nullptr || !_model->isLoaded()) {
		return;     //未加载数据不动作（按钮常态置灰，防御）
	}
	if (!produceCharts().isEmpty()) {
		_tabs->setCurrentIndex(1);
	}
}

//三把键：下拉选区 → 模型键（空下拉 / 未加载为无效值）
int mPostNodeContributionPanel::currentSubcaseIndex() const
{
	const QVariant data = _subcaseCombo->currentData();
	return data.isValid() ? data.toInt() : -1;
}

int mPostNodeContributionPanel::currentPointId() const
{
	return _pointIdCombo->currentText().toInt();
}

std::string mPostNodeContributionPanel::currentResultSetName() const
{
	return _resultSetsCombo->currentText().toStdString();
}

//响应点表头令牌：名称框非空取名称（simplified 折叠空白防破坏表头行结构），否则 ID
QString mPostNodeContributionPanel::pointHeaderToken(int pointId) const
{
	const QString name = _pointNameEdit->text().simplified();
	return name.isEmpty() ? QString::number(pointId) : name;
}

// =============================================================================
// 产出链（design D6）
// =============================================================================

QList<int> mPostNodeContributionPanel::produceCharts()
{
	_producedChartIds.clear();
	if (_model == nullptr || !_model->isLoaded()) {
		return _producedChartIds;
	}
	const int subcaseIndex = currentSubcaseIndex();
	const int pointId = currentPointId();
	const std::string resultSet = currentResultSetName();
	if (subcaseIndex < 0 || pointId < 0 || resultSet.empty()) {
		MechMainWindow::mFramelessMessageBox::warning(this, tr("提示"),
			tr("请先选择工况/响应点ID/结果集"));
		return _producedChartIds;
	}
	//数据先行：所选工况下没有该响应点的响应数据 → 提示、不出图、不跳页、已有曲线
	//不变（spec；提示先于落点解析，避免建了空页）
	const auto freqs = _model->frequencies(subcaseIndex);
	const auto series = _model->responseSeries(subcaseIndex, pointId);
	if (freqs.empty() || !series.has_value() || series->empty()) {
		MechMainWindow::mFramelessMessageBox::warning(this, tr("提示"),
			tr("所选工况下没有该响应点的响应数据"));
		return _producedChartIds;
	}

	auto* factory = PostCurve::mCurveViewportFactory::getInstance();
	auto* controller = PostCurve::mCurveDocController::getInstance();

	//覆盖确认：仅「当前激活窗口打开」布局且激活视口有内容时弹（取消 = 不出图不跳页）
	int reuseChartId = -1;
	if (_commonOpts.layout == 1) {
		reuseChartId = factory->currentChartId();
		if (reuseChartId >= 0) {
			const int choice = MechMainWindow::mFramelessMessageBox::warning(this, tr("提示"),
				tr("当前窗口已有内容，此操作将覆盖当前内容\n您希望继续吗?"),
				tr("取消"), tr("继续"), QString(), 1, 0, true);
			if (choice != 1) {
				return _producedChartIds;
			}
		}
	}

	//三元组一换（含重新加载后首次应用）：先摘旧线再清联动集合——旧三元组的曲线
	//不再跟新列表（design D8）。视图态不进命令栈，故在宏外
	const bool tripleChanged = subcaseIndex != _appliedSubcase || pointId != _appliedPointId
		|| resultSet != _appliedResultSet;
	if (tripleChanged) {
		clearLinkageScope();
	}
	//复用窗口重建：视图游标跨轮次存活，先摘并出集合（宏内清空后重新入集）
	if (reuseChartId >= 0) {
		_linkageChartIds.removeAll(reuseChartId);
		if (auto* view = factory->chartView(reuseChartId)) {
			view->setFrequencyCursor(-1.0);
		}
	}

	//落点页解析：布局 1 = 当前激活图表所在页；0 = 当前视图页绑定曲线页；2 = 新视图页
	factory->setDeferCardActivation(true);
	int pageId = -1;
	if (reuseChartId >= 0) {
		pageId = controller->document()->parentNodeId(reuseChartId);
	} else if (_commonOpts.layout == 2) {
		pageId = controller->addPage(tr("节点贡献量分析"));
	} else {
		pageId = resolveCurrentViewPageTarget(factory, controller, tr("节点贡献量分析"));
	}
	if (reuseChartId >= 0) {
		factory->setPlacementOverride(PostCurve::ChartPlacement::ReuseCurrent);
	}
	controller->undoStack()->beginMacro(tr("节点贡献量分析-生成图表"));
	bool produced = false;
	try {
		if (reuseChartId >= 0) {
			clearChartContent(controller, reuseChartId);   //清子树 + 副轴
		}
		_producedChartIds << produceResponseCurve(pageId, reuseChartId, freqs, *series);
		produced = !_producedChartIds.isEmpty() && _producedChartIds.first() >= 0;
	} catch (...) {
		//异常安全：宏闭合防撤销栈卡在半开状态（半途内容随宏整体可撤销）
		controller->undoStack()->endMacro();
		factory->clearPlacementOverride();
		factory->setDeferCardActivation(false);
		throw;
	}
	controller->undoStack()->endMacro();
	factory->clearPlacementOverride();
	factory->setDeferCardActivation(false);

	if (produced && pageId >= 0) {
		//联动集合只收应用链响应曲线（频域图；多次应用累加、去重，design D8——
		//节点 id 自 1 起，> 0 即有效）
		const int chartId = _producedChartIds.first();
		if (chartId > 0 && !_linkageChartIds.contains(chartId)) {
			_linkageChartIds << chartId;
		}
		_appliedSubcase = subcaseIndex;
		_appliedPointId = pointId;
		_appliedResultSet = resultSet;
		//方向下拉回显本次出图所用方向（工况名推导；下拉无此项时不改选）
		const int dirIndex = _directionCombo->findText(
			QString::fromStdString(_model->directionLetter(subcaseIndex)));
		if (dirIndex >= 0) {
			_directionCombo->setCurrentIndex(dirIndex);
		}
		//落位收口（两壳同款）：按本次产出集合平铺后激活本次首图（视图自此物化）
		factory->presentProducedCharts(pageId, _producedChartIds);
		factory->activateChartViewport(chartId);
		//峰值列表跟"最近一次应用"的三元组：换了 → 重建、默认选首项、红线落首项；
		//没换 → 列表与选中态都不动，只把现行选中重下发给新入集的图（design D8）
		if (tripleChanged) {
			refreshPeakList();
		} else {
			applyRedLine();
		}
		reassertToolSetDock();   //激活链尾环置前「参数」dock 的回抬（本面板保持前台）
	}
	return _producedChartIds;
}

//节点响应曲线（design D6）：不显示相位 = 幅值实序列普通折线图；显示相位 = 复数
//序列家族双面板复数图（chartType=2，引擎 reconcile 补 Y2 "Phase"）。相位弧度→
//角度并归一 (−180, 180]；声压级由图表按缩放档/参考值自算，不看文件有无声压级
//通道；不登记来源五元组（数据内嵌图表文档）；工程树节点名不下发 = 引擎缺省 XY Plot
int mPostNodeContributionPanel::produceResponseCurve(int pageId, int reuseChartId,
	const std::vector<double>& frequencies, const std::vector<std::complex<double>>& series)
{
	auto* controller = PostCurve::mCurveDocController::getInstance();
	const int chartId = reuseChartId >= 0 ? reuseChartId : controller->addChart(pageId);
	if (chartId < 0) {
		return chartId;
	}
	//落型按显示相位（复用窗口先清空后须复位类型——kChartType 宏清注释，此刻尚无注释）
	controller->setNodeProperty(chartId, PostCurve::CurveProp::kChartType,
		_commonOpts.displayPhase ? 2 : 0);

	QVector<double> xData;
	QVector<double> magData;
	QVector<double> phaseData;
	xData.reserve(static_cast<int>(frequencies.size()));
	magData.reserve(xData.size());
	phaseData.reserve(xData.size());
	for (std::size_t i = 0; i < frequencies.size() && i < series.size(); ++i) {
		xData << frequencies[i];
		magData << std::abs(series[i]);
		phaseData << phaseDegrees(series[i]);
	}

	//曲线名 / 图例名恒用响应点ID（N11：名称只进表头令牌）
	const QString curveName = tr("Response @ %1").arg(currentPointId());
	if (_commonOpts.displayPhase) {
		//Phase+Magnitude 双面板复数图（上面板幅值/下面板相位，X 共用）
		const int curveId = controller->addComplexCurve(chartId, curveName);
		applyNvhLineCurveDecor(controller, curveId, curveName);   //图例钉曲线名+线宽 2
		controller->setComplexSeriesData(curveId, xData, magData, phaseData);
	} else {
		//单幅值 XY 曲线
		const int curveId = controller->addCurve(chartId, curveName);
		applyNvhLineCurveDecor(controller, curveId, curveName);   //图例钉曲线名+线宽 2
		controller->setSeriesData(curveId, xData, magData);
	}

	//轴标题/刻度随显示选项（NVHCtx_Load 语境档）
	const auto children = controller->document()->childNodeIds(chartId);
	for (int childId : children) {
		const auto type = controller->document()->nodeType(childId);
		if (type == PostCurve::CurveNodeType::XAxis) {
			//X 轴形态（两壳同构）：自动档（kTickCount=0 走引擎内自动档）+ 定点 2 位
			//小数 + 标题 "Frequency"
			controller->setNodeProperty(childId, PostCurve::CurveProp::kTitle, tr("Frequency"));
			controller->setNodeProperty(childId, PostCurve::CurveProp::kTickCount, 0.0);
			controller->setNodeProperty(childId, PostCurve::CurveProp::kLabelFormat, 2);
			controller->setNodeProperty(childId, PostCurve::CurveProp::kPrecision, 2);
		} else if (type == PostCurve::CurveNodeType::YAxis) {
			controller->setNodeProperty(childId, PostCurve::CurveProp::kTitle,
				responseAxisTitle(_ctxScale[NVHCtx_Load], _ctxWeighting[NVHCtx_Load]));
			controller->setNodeProperty(childId, PostCurve::CurveProp::kScaleMode,
				_ctxScale[NVHCtx_Load].axisScaleMode());
			controller->setNodeProperty(childId, PostCurve::CurveProp::kDbRef,
				_ctxScale[NVHCtx_Load].axisDbRef());
			//语境计权（引擎闸：Linear/Log 强制 0、dB 档放行）
			controller->setNodeProperty(childId, PostCurve::CurveProp::kWeightMode,
				_ctxWeighting[NVHCtx_Load].axisWeightMode());
			//Y 对数档每十倍刻度数 1（两壳同构；全局默认 5 不动）
			controller->setNodeProperty(childId, PostCurve::CurveProp::kDecadeTickCount, 1);
		} else if (type == PostCurve::CurveNodeType::YAxis2) {
			//Phase 轴钉线性、不计权（2026-11-27，三壳同修）：Phase 副轴由类型切换的
			//骨架协调补建，刻度档/计权抄的是幅值轴切换瞬间的值——复用自 2D 线图
			//（对数档）的窗口会把角度当对数画（数字/网格叠成一团）；相位是角度，
			//不随幅值档位取对数
			controller->setNodeProperty(childId, PostCurve::CurveProp::kScaleMode, 0);
			controller->setNodeProperty(childId, PostCurve::CurveProp::kWeightMode, 0);
		} else if (type == PostCurve::CurveNodeType::Legend) {
			//图例白底不透明（2026-11-26 裁定，两壳 2D 同批）：引擎缺省底色半透明
			//白 alpha 200，曲线从图例底下透出；色相取引擎缺省值只提不透明度，
			//边框沿用引擎缺省墨色不另钉
			QColor legendBg = PostCurve::CurveLegendData().bgColor;
			legendBg.setAlpha(255);
			controller->setNodeProperty(childId, PostCurve::CurveProp::kBgColor, legendBg);
		}
	}

	//图表头四行直排（design D6）：①工况名 - Grid Participation ②Response @ 令牌
	//③Node 令牌, 方向, 结果集（无方向字母省略）④文件路径
	const NodeSubcase* sc = _model->subcase(currentSubcaseIndex());
	const QString headerText = responseHeaderLines(
		sc != nullptr ? QString::fromStdString(sc->name) : QString(),
		pointHeaderToken(currentPointId()),
		QString::fromStdString(_model->directionLetter(currentSubcaseIndex())),
		QString::fromStdString(currentResultSetName()), _filePathEdit->text()).join(QLatin1Char('\n'));
	controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderText, headerText);
	//行 3/4 显式三级字体（两壳同通道收口）；行 1 一级字体显式钉应用默认字体（非
	//粗体，堵通用建图/复用链残留的粗体一级字体）
	QFont headerL3Font = QApplication::font();
	headerL3Font.setPointSizeF(qBound(7.0, headerL3Font.pointSizeF() - 1.0, 12.0));
	controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderFont,
		QApplication::font());
	controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderFont3, headerL3Font);
	controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderVisible, true);
	//表头形态：居中 + 第 2 行 Response 行加粗放大（kHeaderAlign 0=居中，kHeaderEmphLine 1）
	controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderAlign, 0);
	controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderEmphLine, 1);
	//图表节点名不下发（2026-11-26 裁定）：工程树/卡片标题用引擎缺省名 XY Plot
	return chartId;
}

// =============================================================================
// 峰值频率列表 / 红线（design D8）
// =============================================================================

//联动集合清空：先对旧集合的图摘红线（传 -1）再清集合。视图未物化时 chartView 返回
//空跳过（再物化时新视图游标本就关闭）
void mPostNodeContributionPanel::clearLinkageScope()
{
	auto* factory = PostCurve::mCurveViewportFactory::getInstance();
	for (int chartId : _linkageChartIds) {
		if (auto* view = factory->chartView(chartId)) {
			view->setFrequencyCursor(-1.0);
		}
	}
	_linkageChartIds.clear();
}

//峰值列表跟"最近一次应用"的三元组：重建期阻塞信号，默认选中首项 → 红线落首项
//（原型一条红线在首峰）；三元组无效（未加载 / 重载后未应用）→ 空列表、无红线
void mPostNodeContributionPanel::refreshPeakList()
{
	_appliedPeaks.clear();
	_lastClickedRow = -1;
	{
		const QSignalBlocker blocker(_peakList);
		_peakList->clear();
		if (_model != nullptr && _appliedSubcase >= 0 && _appliedPointId >= 0
			&& !_appliedResultSet.empty()) {
			for (double freq : _model->peakFrequencies(_appliedSubcase, _appliedPointId,
				_appliedResultSet)) {
				_appliedPeaks << freq;
				new QListWidgetItem(peakItemText(freq), _peakList);
			}
			if (_peakList->count() > 0) {
				//MultiSelection 下程序化设当前行不保证选中（视图 selectedOnPress
				//分叉），显式选首项
				_peakList->setCurrentRow(0);
				_peakList->item(0)->setSelected(true);
			}
		}
	}
	applyRedLine();
}

//红线下发：目标行按纯规则 redLineTargetRow 解析，目标频率取列表里那个频率（即
//曲线的数据点）；对联动集合每张图 setFrequencyCursor，无目标传 -1。单向：不接
//画布点选（N5）。触发点 = 选中变化（程序化 / 键盘 + 鼠标抬起的选中翻转）与
//鼠标按下（记录最近点击行后重解析）
void mPostNodeContributionPanel::applyRedLine()
{
	QList<int> rows;
	const auto items = _peakList->selectedItems();
	for (QListWidgetItem* item : items) {
		rows << _peakList->row(item);
	}
	const int target = redLineTargetRow(rows, _lastClickedRow);
	double frequency = -1.0;
	if (target >= 0 && target < _appliedPeaks.size()) {
		frequency = _appliedPeaks[target];
	}
	auto* factory = PostCurve::mCurveViewportFactory::getInstance();
	for (int chartId : _linkageChartIds) {
		if (auto* view = factory->chartView(chartId)) {
			view->setFrequencyCursor(frequency);
		}
	}
}

// =============================================================================
// 结果研究页回显 / 显示选项
// =============================================================================

//频率范围回显（design D9）：所选工况频率表首尾，两位小数；加载成功后与切工况时
//调用。未加载 / 无数据不改写（两壳同款早退）
void mPostNodeContributionPanel::refreshResearchFreqRange()
{
	if (_model == nullptr || !_model->isLoaded()) {
		return;
	}
	const auto freqs = _model->frequencies(currentSubcaseIndex());
	if (freqs.empty()) {
		return;
	}
	const QString startText = QString::number(freqs.front(), 'f', 2);
	const QString endText = QString::number(freqs.back(), 'f', 2);
	_rFreqStartEdit->setText(startText);
	_rFreqEndEdit->setText(endText);
	if (_rFreqRangeHint != nullptr) {
		_rFreqRangeHint->setText(tr("频率范围：%1 Hz ~ %2 Hz").arg(startText, endText));
	}
}

//显示选项对话框（两壳同构）：模态 exec 回显加载语境存量档；确定经双结果回写语境
//缩放 + 语境计权 + 公共行（应用到后续生成——已产出视口不自动重产），取消不动。
//本期三枚「显示选项」钮只有加载页一枚可用 → 语境恒 NVHCtx_Load（结果显示 /
//研究页两枚置灰，N10）。「设为全局」= 当档计权同步到全部语境副本 + 公共行计权
//字段（面板壳 design D12 裁定①同款）
void mPostNodeContributionPanel::onDisplayOptions()
{
	if (_model == nullptr || !_model->isLoaded()) {
		return;
	}
	const NVHDisplayCtx ctx = NVHCtx_Load;
	mNVHDisplayOptionsDlg dlg(ctx, _ctxScale[ctx], _commonOpts, true, false, this,
		&_ctxWeighting[ctx]);
	if (dlg.exec() != QDialog::Accepted) {
		return;
	}
	_ctxScale[ctx] = dlg.ctxScaleResult();
	_ctxWeighting[ctx] = dlg.ctxWeightingResult();
	_commonOpts = dlg.commonResult();
	if (_commonOpts.weightingGlobal) {
		const NVHContextWeighting globalWeighting = dlg.ctxWeightingResult();
		for (int c = 0; c < NVHCtx_Count; ++c) {
			_ctxWeighting[c] = globalWeighting;
		}
		_commonOpts.weightingOn = globalWeighting.on;
		_commonOpts.weightMode = globalWeighting.mode;
	}
}

// =============================================================================
// 纯函数（单测面）
// =============================================================================

//Y 轴后缀 = 节点原型等号式（design D7；不改两壳共享 axisScaleSuffix）：dB 档带计权
//字母与参考值，Linear / % Plot / Log 不带；参考值文字与显示选项框共用一条规则
//（curveSciRefText；整数形态一位小数），保证 "20e-12" 字面一致
QString mPostNodeContributionPanel::nodeAxisScaleSuffix(const NVHContextScale& scale,
	const NVHContextWeighting& weighting)
{
	switch (scale.scale) {
	case NVHScale_Linear:
	case NVHScale_PercentPlot:
		return QStringLiteral("(Scale=Linear)");
	case NVHScale_Log:
		return QStringLiteral("(Scale=Log)");
	default:
		break;
	}
	QString text = QStringLiteral("(Scale=dB%1").arg(scale.scale == NVHScale_dB10 ? 10 : 20);
	const int weightMode = weighting.axisWeightMode();
	if (weightMode >= 1 && weightMode <= 4) {
		//映射表 {1:'A',2:'B',3:'C',4:'U'}（U = 不计权档；共享函数同表）
		const QChar letter = QChar::fromLatin1("ABCU"[weightMode - 1]);
		text += QStringLiteral("(%1)").arg(letter);
	}
	const double ref = scale.axisDbRef();
	const QString refText = ref == static_cast<long double>(static_cast<long long>(ref))
		? QString::number(ref, 'f', 1)
		: PostCurve::curveSciRefText(ref, 6);
	return text + QStringLiteral(" Ref=%1)").arg(refText);
}

//Y 轴标题（design D6）："Acoustic Response " + 节点等号式后缀
QString mPostNodeContributionPanel::responseAxisTitle(const NVHContextScale& scale,
	const NVHContextWeighting& weighting)
{
	return QStringLiteral("Acoustic Response ") + nodeAxisScaleSuffix(scale, weighting);
}

//图表头四行（design D6）：①工况名 - Grid Participation ②Response @ 令牌 ③Node 令牌,
//方向, 结果集（方向 / 结果集为空时省略该段）④文件路径
QStringList mPostNodeContributionPanel::responseHeaderLines(const QString& subcaseName,
	const QString& pointToken, const QString& directionLetter, const QString& resultSetName,
	const QString& filePath)
{
	QString nodeLine = QStringLiteral("Node %1").arg(pointToken);
	if (!directionLetter.isEmpty()) {
		nodeLine += QStringLiteral(", %1").arg(directionLetter);
	}
	if (!resultSetName.isEmpty()) {
		nodeLine += QStringLiteral(", %1").arg(resultSetName);
	}
	return { QStringLiteral("%1 - Grid Participation").arg(subcaseName),
		QStringLiteral("Response @ %1").arg(pointToken), nodeLine, filePath };
}

//列表项字面：Frequency= + 六位小数科学记法（48 → Frequency=4.800000E+01，原型同）；
//QString::number 走 C 语言环境，不受系统区域设置影响
QString mPostNodeContributionPanel::peakItemText(double frequency)
{
	return QStringLiteral("Frequency=") + QString::number(frequency, 'E', 6);
}

//相位弧度 → 角度并归一到 (−180, 180]（design D6，与同族复数图刻度一致；2026-11-25
//用户确认区间）：±π 统一落 180（区间右闭）、近零吸到 0（吸掉极角换算的浮点残差
//与 "-0"）
double mPostNodeContributionPanel::phaseDegrees(const std::complex<double>& value)
{
	if (value.real() == 0.0 && value.imag() == 0.0) {
		return 0.0;
	}
	const double deg = std::arg(value) * 180.0 / 3.14159265358979323846;   //(-π, π]
	if (std::fabs(deg) >= 180.0 - 1e-9) {
		return 180.0;
	}
	if (std::fabs(deg) < 1e-9) {
		return 0.0;
	}
	return deg;
}

//红线目标行纯规则（design D8）：最近一次鼠标点击的项仍在选中集 → 它；否则选中集
//最上一项；一项都没选 → -1
int mPostNodeContributionPanel::redLineTargetRow(const QList<int>& selectedRows, int lastClickedRow)
{
	if (selectedRows.isEmpty()) {
		return -1;
	}
	if (lastClickedRow >= 0 && selectedRows.contains(lastClickedRow)) {
		return lastClickedRow;
	}
	int top = selectedRows.first();
	for (int row : selectedRows) {
		top = qMin(top, row);
	}
	return top;
}

} // namespace PostWindow
