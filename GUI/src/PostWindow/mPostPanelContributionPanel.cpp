//-----------------------------------------------------------------------------
// mPostPanelContributionPanel —— NVH工具集·面板贡献量分析外壳实现
//
// 骨架纪律（add-panel-contribution-analysis tasks §4.2/§4.3/§5.1 批）：
// 三页签全建成 + 加载页完整逻辑（失败弹窗逐字文案/五槽回填 D10/应用键解禁）+
// 4.2 语境置定 + 4.3 切复数分量联动。
// §5.2 批填充（本文件交付态）：produceCharts 骨架填实（覆盖确认→布局映射→
// beginMacro 组命令内产出→收尾激活，模态外壳同构手法）+ 四 producer 接
// PanelContributionModel 真实产出链 + §4 红线三联动漏斗（applyFrequencyState
// 统一入口/工厂中继拾取/_linkageChartIds 累计作用域，柱状/极坐标不入集合）+
// 显示选项确定回写（极坐标已产出补发链形态）。面板口径：键=面板名 QString
// （排序/RSS 数学走 mPostNVHContributionSeries.h 共享模板，design D6 勿复制
// 实现）、无 EIGEN 表（曲线名=面板名/柱状 Note 无频率段/极坐标无补位行——
// 模态 Mode 17 补位系 EIGEN 专属语义）；柱状缩放双态（design D4/D5）+ Datum
// 仅投影态（spec 场景）；极坐标忠实移植模态 Linear 钳制版（四档扩档属 §5.4
// 批）。
// §5.3 批填充（本文件交付态）：研究两链填实——onResearchShow 漏斗（部分和=
// 弹 D7 QString 键贡献项对话框 mNVHContributorPickDlg 双轨重载确认排除集合、
// 叠加=面板列表多选直接产出，pickedMap 值 0.0 占位不消费）+ producePartialSumChart
// （左轴真实数值随研究页缩放档——%Plot 档保留 % 归一画法 partialSumPlotValue，
// 2026-11-24 裁定；差值绿线 Y2 differenceChartValue/图注粉框面板名行无频率段）
// + produceOverlayChart
// （Response 蓝粗线/逐选中面板色轮/NVHCtx_Research 语境三行下发默认 dB20，
// 曲线名=面板名）；resolveResearchPlacement/formatPctTrim 模态单源同款落本文件
// 匿名域（前者页名换面板口径）。
// 控件规格族照模态外壳（mPostNVHContributionPanel，本文件结构母本）：行控件
// 统一高 26（家族令牌 H=UiMetrics::baseH）、图标钮 24×24+图标 18、控件态样式
// 随 mPanelBase 家族基座（applyParamBarStyle 单一来源+applyTheme 重发），四处
// UiPalette 取色 QSS 挂容器级经 refreshPaletteStyles 统一重发；本批不接 dock
// provider 自注册与入口信号（tasks §6.1 后续批次）。
//-----------------------------------------------------------------------------
#include "mPostPanelContributionPanel.h"

#include "mPostPanelContributionModel.h"
#include "mPostNVHContributionModel.h"  //模态侧导出静态（barYAutoDomain/phaseDegrees——类型无关调参/工具件，design D6 勿复制实现）
#include "mPostNVHDisplayOptions.h"     //显示选项状态（三页签共享 struct）+4.3 联动规则
#include "mNVHDisplayOptionsDlg.h"      //显示选项对话框（五语境路由回写）
#include "mNVHContributorPickDlg.h"     //贡献项选择对话框（design D7 QString 键重载，研究页部分和链）
#include "mPostNVHCurveDecor.h"         //产出曲线图例钉名+线宽统一（2026-11-23 第一批，两壳共享）
#include "mPostNVHReuseClear.h"         //复用清空副轴（2026-11-26 副轴累积修复，两壳共享）
#include "mPostNVHSliderBubble.h"       //特定频率滑条气泡（2026-11-26 用户裁定，两壳共享）
#include "mPostNVHResultTypeCombo.h"    //「结果类型」下拉：显示分析类型原文、键挂 userData（2026-11-26 裁定甲）
#include "mFoldSection.h"               //MechMainWindow::FoldSection（共享折叠分组）
#include "UiPalette.h"                  //MxFunctions::UiPalette 语义槽（图标钮选中/悬停取色）
#include "mFramelessMessageBox.h"       //加载失败/覆盖确认提示框（家族形态）
#include "MyTabBar.h"                   //MechMainWindow::MyTabBar（规则 1.2 扁平页签钦定件）
#include "mDockLayoutManager.h"         //产出链收尾回抬本面板 dock（reassertToolSetDock）
#include "mCurveDataSourceStore.h"      //工况显示文本同源口径（subcaseDisplayText，定义曲线工况列）
#include "CurveView/mCurveViewportFactory.h"   //覆盖确认判定/红线中继/收尾激活（§4，产出链）
#include "CurveView/mCurveChartView.h"         //频率红线下发（§4，chartView(chartId)）
#include "CurveCore/mCurveDocController.h"     //产出链门面（§3，D1：同向合法）
#include "CurveCore/CurveDocument.h"           //文档查询（childNodeIds/nodeType/parentNodeId）
#include "CurveCore/CurveDefine.h"             //CurveProp/CurveNodeType
#include "PostCurveGlobal.h"                   //curveDefaultColorWheel
#include "CurveWidgets/mCurveEditorWidgets.h"  //PostCurve::mCurveCheckBox（通用勾选框）
#include "mpostwindow_global.h"

#include <QApplication>                 //表头三级字体（行 3/4 显式可读字号）
#include <QButtonGroup>
#include <QComboBox>
#include <QCoreApplication>             //closingDown 守卫（reassertToolSetDock）
#include <QDialog>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QToolButton>
#include <QTabWidget>
#include <QUndoStack>                   //beginMacro/endMacro 组命令（产出链）
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <string>

namespace PostWindow {

namespace {

//面板页签容器：唯一目的是暴露 protected setTabBar 换装工程扁平页签 MyTabBar
//（规则 1.2；裸 QTabWidget 自带原生盒状页签，与全工程页签语言不符）。document
//Mode 关掉原生页签基座与 pane 边框，页签行下边界由 MyTabBar 整行基线承担
//（模态外壳同款）
class PanelTabWidget : public QTabWidget
{
public:
    explicit PanelTabWidget(QWidget* panelParent = nullptr)
        : QTabWidget(panelParent)
    {
        auto* bar = new MechMainWindow::MyTabBar(this);
        bar->setBaselineEnabled(true);
        setTabBar(bar);
        setDocumentMode(true);
    }
};

//产出链收尾回抬本面板 dock（应用/显示链收尾共用）：图表激活链各环同步直连
//——activateChartViewport → sig_requestActivateChartCard → 容器激活 → 回投
//notifyChartViewportActivated → syncTreeSelectionForChart → sig_currentNodeChanged
//→ mInfoWindow::editCurveNode，尾环 activateDock("Info") 把与 NVHToolSet 同标签组
//的「参数」dock 置前盖住本面板（模态外壳真机缺陷同坑：点"应用"跳到参数页）。
//链至此已走完，此处即最终态：把本面板抬回前台——应用后落点=NVH工具集·结果
//显示页签（模态 2026-11-17 用户裁定同款）；"显示"链同理，面板正被操作不得被
//产出动作顶掉
void reassertToolSetDock()
{
    if (QCoreApplication::closingDown()) {
        return;
    }
    MechMainWindow::mDockLayoutManager::getInstance()->activateDock(QStringLiteral("NVHToolSet"));
}

//带号科学计数法（柱状 Note 行值恒带 +/− 号，模态 spec："+1.16e-06" 同款）
QString formatSci(double value)
{
    const QString text = QString::number(std::fabs(value), 'e', 2);
    return value < 0 ? QStringLiteral("-") + text : QStringLiteral("+") + text;
}

//% 值文本 trim 尾部小数（100.0→"100"、12.5→"12.5"——研究页 Note 首行 D4
//口径，样张 100% 非 100.0%；模态外壳同款单源，§5.3 研究两链批接入）
QString formatPctTrim(double value)
{
    QString text = QString::number(value, 'f', 1);
    while (text.endsWith(QLatin1Char('0'))) {
        text.chop(1);
    }
    if (text.endsWith(QLatin1Char('.'))) {
        text.chop(1);
    }
    return text;
}

//标题行频率文本：'f' 2 去尾零（176.00→"176"、48.50→"48.5"）——2026-11-24 需求
//大图裁定 "(Frequency = 48Hz)" 整数形态；柱状/极坐标标题行共用（极坐标既有
//去尾零逻辑收敛到本函数）
QString trimFreqText(double freq)
{
    QString text = QString::number(freq, 'f', 2);
    while (text.endsWith(QLatin1Char('0'))) {
        text.chop(1);
    }
    if (text.endsWith(QLatin1Char('.'))) {
        text.chop(1);
    }
    return text;
}

//复用布局清空重建（§3.2 布局二）：删除图表下全部曲线/基准线/注释子树 + 副轴
//（XAxis2/YAxis2——部分和图每生成一次新建一枚右轴，不清则同窗反复生成右轴逐枚
//累积、新差值曲线恒绑第一枚旧轴；2026-11-26 用户裁定修）；主轴/图例/页眉页脚
//固定子节点与图表本体保留（复数图 Phase 副轴为固定骨架成员亦保留）；须处于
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

//布局0（当前视图页打开新窗口）落点解析（模态 A0 修复同构）：落点=当前视图页
//绑定的曲线页（页对齐反查 curvePageIdForViewPage）；无绑定页时新建曲线页并绑
//到当前视图页+页名对齐（同登记链建页分支语义）。返回落点曲线页 id（<0=解析
//失败）。旧逻辑取"当前激活图表所在页"，空页时退回 addPage 产生未绑定新页→
//openChart 携 viewPageId=-1→主窗口新建视图页（违背"新窗口模式不新建视图页"，
//模态真机缺陷 A0 同坑）
int resolveCurrentViewPageTarget(PostCurve::mCurveViewportFactory* factory,
    PostCurve::mCurveDocController* controller, const QString& fallbackName)
{
    const int viewPageId = factory->currentViewPageId();
    int pageId = viewPageId >= 0 ? controller->curvePageIdForViewPage(viewPageId) : -1;
    if (pageId < 0)
    {
        pageId = controller->addPage(fallbackName);
        if (viewPageId >= 0)
        {
            controller->setPageViewPageId(pageId, viewPageId);
            const QString name = factory->viewPageName(viewPageId);
            if (!name.isEmpty())
                controller->setPageName(pageId, name);
        }
    }
    return pageId;
}

//研究图产出落点解析（§7.3/§7.4 研究两链批新增，模态外壳同口径）：布局 1=当前
//激活窗口复用（有内容弹覆盖确认，取消返回 false）；0=当前页新窗口；2=新视图
//页。输出 pageId/reuseChartId（新页名=面板贡献量分析——模态页名同构换面板）
bool resolveResearchPlacement(QWidget* parent, int layout, int* pageId, int* reuseChartId)
{
    auto* factory = PostCurve::mCurveViewportFactory::getInstance();
    auto* controller = PostCurve::mCurveDocController::getInstance();
    *reuseChartId = -1;
    if (layout == 1) {
        *reuseChartId = factory->currentChartId();
        if (*reuseChartId >= 0) {
            const int choice = MechMainWindow::mFramelessMessageBox::warning(parent,
                QObject::tr("提示"),
                QObject::tr("当前窗口已有内容，此操作将覆盖当前内容\n您希望继续吗?"),
                QObject::tr("取消"), QObject::tr("继续"), QString(), 1, 0, true);
            if (choice != 1) {
                return false;
            }
        }
    }
    if (*reuseChartId >= 0) {
        *pageId = controller->document()->parentNodeId(*reuseChartId);
    } else if (layout == 2) {
        *pageId = controller->addPage(QObject::tr("面板贡献量分析"));
    } else {
        *pageId = resolveCurrentViewPageTarget(factory, controller, QObject::tr("面板贡献量分析"));
    }
    return *pageId >= 0;
}

//§4 红线联动作用域准入（模态 2026-11-19 真机 bug 裁定同构）：仅频域图参与
//——柱状(chartType=1) X=类目索引 0..N-1、极坐标(3) 角域相位，均非频率轴；曾
//因无准入判定，柱状画布点击的类目索引经 nearestFrequency 归一混入频率态、红
//线被下发画进柱丛。节点已删/非图节点一律 false（联动集合只收活图）
bool frequencyDomainChart(int chartId)
{
    auto* controller = PostCurve::mCurveDocController::getInstance();
    const auto* doc = controller ? controller->document() : nullptr;
    const auto* node = doc ? doc->node(chartId) : nullptr;
    if (node == nullptr) {
        return false;
    }
    const int t = node->chart.chartType;
    return t != 1 && t != 3;
}

} // namespace

//单例（堆常驻，无父级，随主窗口生命周期；模态外壳同款）
mPostPanelContributionPanel* mPostPanelContributionPanel::_instance = nullptr;

mPostPanelContributionPanel* mPostPanelContributionPanel::getInstance()
{
    if (_instance == nullptr) {
        _instance = new mPostPanelContributionPanel();
    }
    return _instance;
}

mPostPanelContributionPanel::~mPostPanelContributionPanel()
{
    delete _model;
    _instance = nullptr;
}

mPostPanelContributionPanel::mPostPanelContributionPanel(QWidget* parent)
    : MechMainWindow::mPanelBase(parent)
    , _model(new PanelContributionModel)
{
    //语境置定（design D3，tasks 4.2）：全语境 dB 参考 20e-12（原型大图01 显示
    //选项红框注记「面板贡献量时默认」dB10/dB20 双格 20e-12；2026-11-23 用户
    //裁定勘误 D3 误转录的 2.0e-12；模态保持 1.0 不顺带改）；起步档
    //Load/Research/Show2D=dB20、ShowBar=%Plot、ShowPolar=Linear（spec「显示选项
    //语境规格（面板功能）」节规格表；Show2D 原缺省 Log，2026-11-24 裁定按需求
    //大图 05「默认选项」改 dB20）
    for (int ctx = 0; ctx < NVHCtx_Count; ++ctx) {
        _ctxScale[ctx].db10Ref = 20.0e-12;
        _ctxScale[ctx].db20Ref = 20.0e-12;
    }
    _ctxScale[NVHCtx_Load].scale = NVHScale_dB20;
    _ctxScale[NVHCtx_Research].scale = NVHScale_dB20;
    _ctxScale[NVHCtx_Show2D].scale = NVHScale_dB20;
    _ctxScale[NVHCtx_ShowBar].scale = NVHScale_PercentPlot;
    _ctxScale[NVHCtx_ShowPolar].scale = NVHScale_Linear;
    //语境计权置定（design D12 裁定①，2026-11-20 用户裁定）：其余四语境维持
    //缺省（勾选 A=NVHContextWeighting 缺省值）；仅 ShowPolar 独立默认不勾
    //（非首尾相接档加权默认不勾可勾，spec「显示选项语境规格（面板功能）」
    //极坐标行），mode 保持 1（A）随勾选生效
    _ctxWeighting[NVHCtx_ShowPolar].on = false;
    //公共行 _commonOpts 缺省不动（displayPhase=false/加权勾选 A/layout=0——
    //spec：显示默认不显示相位、加权默认勾选 A、绘图布局默认当前视图页新窗口）
    setObjectName(QStringLiteral("mPostPanelContributionPanel"));
    //面板边距对齐家族（模态外壳同款 2,0,2,0，内缩由折叠框自理）
    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(2, 0, 2, 0);
    mainLayout->setSpacing(0);

    _tabs = new PanelTabWidget(this);
    _tabs->addTab(createLoadPage(), tr("加载结果"));
    _tabs->addTab(createResultDisplayPage(), tr("结果显示"));
    _tabs->addTab(createResearchPage(), tr("结果研究"));
    mainLayout->addWidget(_tabs);

    //§4.3 视图→面板：画布频率拾取经工厂中继（单次连接覆盖全部/晚物化视口，
    //面板按累计联动集合过滤，模态外壳同款）
    connect(PostCurve::mCurveViewportFactory::getInstance(),
        &PostCurve::mCurveViewportFactory::sig_canvasFrequencyPicked,
        this, &mPostPanelContributionPanel::onCanvasFrequencyPicked);

    //三页构建完成后首次设色（图标行/滑条/面板列表/右轨四处 UiPalette QSS；
    //此后切主题经 applyTheme 覆写重发）
    refreshPaletteStyles();
}

// =============================================================================
// 加载结果页（spec「面板贡献量结果加载」节：文件行标签逐字「面板贡献量结果」）
// =============================================================================

QWidget* mPostPanelContributionPanel::createLoadPage()
{
    auto* page = new QWidget(this);
    auto* pageLayout = new QVBoxLayout(page);
    //顶边距=rowGap（页签行基线→首条折叠头气口，模态外壳同款家族令牌）
    pageLayout->setContentsMargins(0, MxFunctions::UiMetrics::rowGap(), 0, 0);
    pageLayout->setSpacing(4);

    //—— 文件选择组 ——
    auto* fileFold = new MechMainWindow::FoldSection(tr("文件选择"), page);
    _filePathEdit = new QLineEdit(page);
    _filePathEdit->setReadOnly(true);
    _filePathEdit->setPlaceholderText(tr("请选择面板贡献量 pch 结果文件"));
    _browseBtn = new QPushButton(page);
    _browseBtn->setFixedHeight(26);   //行控件统一高 26（家族令牌 H）
    _browseBtn->setFixedWidth(26);
    //浏览图标：模态外壳同件（原型 01 浏览钮原样字形入库 Icon/PostCurve）
    _browseBtn->setIcon(QIcon(QStringLiteral(":/mMainWidgets/Icon/PostCurve/nvh_file_browse.png")));
    _browseBtn->setIconSize(QSize(18, 16));   //供图原生 18×16，免缩放畸变
    _loadBtn = new QPushButton(tr("加载"));
    auto* fileLbl = new PanelLabel(tr("面板贡献量结果"));    //spec 逐字（全局命名空间，mFoldSection.h）
    fileFold->addRow(fileLbl, _filePathEdit, _browseBtn);
    //加载钮独立行（模态外壳同款：空标签行落 QFormLayout 字段列，铺满 26 高）
    _loadBtn->setFixedHeight(26);
    _loadBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    fileFold->addRow(QString(), _loadBtn);

    //—— 结果选择组（五项；行序照模态外壳，spec「结果选择」节；矢量分量行已
    //按 2026-11-23 用户裁定整体移除——本格式无分量段，六槽口径同轮勘误）——
    auto* resultFold = new MechMainWindow::FoldSection(tr("结果选择"), page);
    _subcaseCombo = new QComboBox(page);
    _resultTypeCombo = new QComboBox(page);
    //窄参数栏自适应（同 mPost3DResult / mDefine3DCurveDlg 手法）：下拉默认最小宽取
    //最长条目文字宽，显示文本换成分析类型原文（28 字符，约 324px）后会把结果选择
    //组最小宽度顶高约 108px——改为最小内容长度策略，窄栏下收起态文字省略显示，
    //宽度仍随布局伸展（弹出列表仍按条目全文宽展开）
    _resultTypeCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    _resultTypeCombo->setMinimumContentsLength(4);
    _pointIdCombo = new QComboBox(page);
    _pointNameEdit = new QLineEdit(page);       //可编辑，默认空（D10：不自动回显）
    _resultSetsCombo = new QComboBox(page);
    resultFold->addRow(tr("工况"), _subcaseCombo);
    resultFold->addRow(tr("结果类型"), _resultTypeCombo);
    resultFold->addRow(tr("响应点ID"), _pointIdCombo);
    resultFold->addRow(tr("响应点名称"), _pointNameEdit);
    resultFold->addRow(tr("结果集"), _resultSetsCombo);

    //—— 显示选项/应用钮行（模态外壳同款：两钮等宽铺满内容区、缝=rowGap、
    //高 26，左右缘对齐表单内容区；两钮无数据态置灰，加载成功后解禁）——
    _displayOptionsBtn = new QPushButton(tr("显示选项"));
    _displayOptionsBtn->setFixedHeight(26);
    _displayOptionsBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(_displayOptionsBtn, &QPushButton::clicked, this,
        &mPostPanelContributionPanel::onDisplayOptions);
    //未加载态置灰（2026-11-24 裁定按需求大图 01：加载前两钮同灰；原仅「应用」
    //置灰）——语境缩放档构造期已定，加载前无对象可应用
    _displayOptionsBtn->setEnabled(false);
    _applyBtn = new QPushButton(tr("应用"));
    _applyBtn->setFixedHeight(26);
    _applyBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    _applyBtn->setEnabled(false);               //加载成功后解禁
    auto* btnRow = new QHBoxLayout();
    btnRow->setContentsMargins(MxFunctions::UiMetrics::fieldInset(), 0,
        MxFunctions::UiMetrics::fieldInset(), 0);
    btnRow->setSpacing(MxFunctions::UiMetrics::rowGap());
    btnRow->addWidget(_displayOptionsBtn, 1);
    btnRow->addWidget(_applyBtn, 1);

    pageLayout->addWidget(fileFold);
    pageLayout->addWidget(resultFold);
    pageLayout->addLayout(btnRow);
    pageLayout->addStretch();

    //—— 接线 ——
    connect(_browseBtn, &QPushButton::clicked, this, [this]()
        {
            const QString path = QFileDialog::getOpenFileName(this, tr("打开文件"),
                QString(), tr("PFMODE PCH File (*.pch)"));
            if (!path.isEmpty()) {
                _filePathEdit->setText(path);
            }
        });
    connect(_loadBtn, &QPushButton::clicked, this, &mPostPanelContributionPanel::slot_loadFile);
    connect(_applyBtn, &QPushButton::clicked, this, &mPostPanelContributionPanel::slot_apply);
    return page;
}
// =============================================================================
// 结果显示页（spec：柱状/极坐标/2D线图三类型，选项集随类型收敛）
// =============================================================================

//结果显示页：图表类型三选/特定频率（2D线图下替换为频率范围行）/显示最高贡献量
//1~30 默认 10/复数分量/排序依据 + 显示选项/显示钮。选项集随图表类型收敛（spec）；
//图标行用模态外壳同款 nvh_chart_* 供图（既有资源复用，禁自绘约定不触）；行控件
//统一高 26（家族令牌 H），无逐控件 QSS
QWidget* mPostPanelContributionPanel::createResultDisplayPage()
{
    auto* page = new QWidget(this);
    auto* pageLayout = new QVBoxLayout(page);
    //顶边距=rowGap（页签行基线→首行图标气口，模态外壳同款家族令牌）
    pageLayout->setContentsMargins(0, MxFunctions::UiMetrics::rowGap(), 0, 0);
    pageLayout->setSpacing(4);

    //—— 图表类型三选：图标行（模态外壳同件：独立圆角图标钮、选中铺浅蓝底）——
    _iconRow = new QWidget(page);
    auto* iconLay = new QHBoxLayout(_iconRow);
    iconLay->setContentsMargins(0, 0, 0, 0);
    iconLay->setSpacing(4);   //缝 4：家族图标钮 24×24 + 缝 4（§4 家族常数 24×24/18 优先）
    const QStringList chartNames = { tr("柱状图"), tr("极坐标图"), tr("2D线图") };
    const QStringList chartIcons = {
        QStringLiteral(":/mMainWidgets/Icon/post/nvh_chart_bar.svg"),
        QStringLiteral(":/mMainWidgets/Icon/post/nvh_chart_polar.svg"),
        QStringLiteral(":/mMainWidgets/Icon/post/nvh_chart_line.png") };
    for (int i = 0; i < 3; ++i)
    {
        _chartTypeBtns[i] = new QToolButton(_iconRow);
        _chartTypeBtns[i]->setCheckable(true);
        _chartTypeBtns[i]->setFixedSize(24, 24);   //家族图标钮 24×24（ui-spec-mxmech §4）
        _chartTypeBtns[i]->setIcon(QIcon(chartIcons[i]));
        _chartTypeBtns[i]->setIconSize(QSize(18, 18));   //家族图标 18×18
        _chartTypeBtns[i]->setToolTip(chartNames[i]);
        iconLay->addWidget(_chartTypeBtns[i]);
    }
    //贴左防线（模态外壳同款：一行全 Fixed 无 stretch 时 Qt 会把剩余空间均分摊开）
    iconLay->addStretch(1);
    //互斥组：防"再点已选项取消选中"（无组 checkable 钮二次点击会弹起）
    _chartTypeBtnGroup = new QButtonGroup(this);
    _chartTypeBtnGroup->setExclusive(true);
    for (int i = 0; i < 3; ++i)
        _chartTypeBtnGroup->addButton(_chartTypeBtns[i], i);
    pageLayout->addWidget(_iconRow);

    //图表档折叠框（单框动态标题，模态外壳同款）：三图标钮切换时 setTitle 柱状
    //图/极坐标图/2D线图 + setRowVisible 收敛行集；2D 档特定频率+滑条替换为频率
    //范围提示行+起始/终止行
    auto* fileFold = new MechMainWindow::FoldSection(tr("柱状图"), page);
    _rdFold = fileFold;
    {
        //—— 特定频率（不钉宽：随字段列铺满；2D线图档整行摘除）——
        _freqEdit = new QLineEdit();
        _freqEdit->setFixedHeight(26);   //行控件统一高 26（家族令牌 H）
        fileFold->addRow(tr("特定频率"), _freqEdit);
        _freqSlider = new QSlider(Qt::Horizontal);
        _freqSlider->setFixedHeight(26);
        fileFold->addRow(_freqSlider);

        //滑条气泡（2026-11-26 用户裁定，面板、模态两壳一起做）：拖动/点击轨道/键盘
        //调节期间滑块上方显示两位小数频率；位置→频率查模型（未加载/越界不显示）
        _freqBubble = new mPostNVHSliderBubble(this);
        _freqBubble->attach(_freqSlider, [this](int index, double* freqOut) -> bool {
            if (_model == nullptr || !_model->isLoaded()) {
                return false;
            }
            const auto freqs = _model->frequencies(currentSubcaseId(),
                resultTypeKey(_resultTypeCombo).toStdString(),
                _pointIdCombo->currentText().toInt(),
                std::string());   //无分量段（矢量分量控件已移除，2026-11-23 裁定）
            if (freqOut == nullptr || index < 0
                || index >= static_cast<int>(freqs.size())) {
                return false;
            }
            *freqOut = freqs[static_cast<std::size_t>(index)];
            return true;
        });

        //—— 频率范围两行（2D线图档显示，与特定频率/滑条行互斥；提示行在上 +
        //起始/终止行内联标签、行尾 Hz——模态外壳同构）——
        _freqRangeHint = new QLabel(page);
        fileFold->addRow(_freqRangeHint);
        _freqRangeRow = new QWidget(page);
        {
            auto* rangeLayout = new QHBoxLayout(_freqRangeRow);
            rangeLayout->setContentsMargins(0, 0, 0, 0);
            rangeLayout->setSpacing(6);
            rangeLayout->addWidget(new QLabel(tr("起始"), _freqRangeRow));
            _freqStartEdit = new QLineEdit(_freqRangeRow);
            _freqStartEdit->setFixedHeight(26);   //行控件统一高 26（家族令牌 H）
            _freqStartEdit->setFixedWidth(70);
            rangeLayout->addWidget(_freqStartEdit);
            _freqEndEdit = new QLineEdit(_freqRangeRow);
            _freqEndEdit->setFixedHeight(26);
            _freqEndEdit->setFixedWidth(70);
            rangeLayout->addWidget(new QLabel(tr("终止"), _freqRangeRow));
            rangeLayout->addWidget(_freqEndEdit);
            rangeLayout->addStretch();
            rangeLayout->addWidget(new QLabel(QStringLiteral("Hz"), _freqRangeRow));
        }
        fileFold->addRow(_freqRangeRow);

        //—— 显示最高贡献量（1~30，默认 10，spec 柱状图行为节）——
        _topNCombo = new QComboBox(page);
        _topNCombo->setFixedHeight(26);   //行控件统一高 26（家族令牌 H）
        for (int n = 1; n <= 30; ++n) {
            _topNCombo->addItem(QString::number(n));
        }
        _topNCombo->setCurrentIndex(9);
        fileFold->addRow(tr("显示最高贡献量"), _topNCombo);

        //—— 复数分量/排序依据（选项集随图表类型收敛，slot_chartTypeChanged 回填）——
        _complexCombo = new QComboBox(page);
        _complexCombo->setFixedHeight(26);
        fileFold->addRow(tr("复数分量"), _complexCombo);

        _complexSortCombo = new QComboBox(page);
        _complexSortCombo->setFixedHeight(26);
        fileFold->addRow(tr("排序依据"), _complexSortCombo);

        //追加行契约（mFoldSection「追加后需 refreshLayout()」）：内容区高度只在
        //ctor/折叠切换/主题刷新时重算，行追加后不刷新会把内容压进 0 行高度
        fileFold->refreshLayout();
    }
    //裸子件不进布局流（模态外壳真机实锤先例：fold 落自身 sizeHint 与图标行
    //叠画悬空溢出——裸父子件不参与 pageLayout 排布）
    pageLayout->addWidget(fileFold);

    //—— 显示选项/显示钮行（模态外壳同款：两钮等宽铺满内容区、缝=rowGap、高 26）——
    _rdOptionsBtn = new QPushButton(tr("显示选项"));
    _rdOptionsBtn->setFixedHeight(26);
    _rdOptionsBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(_rdOptionsBtn, &QPushButton::clicked, this,
        &mPostPanelContributionPanel::onDisplayOptions);
    _showBtn = new QPushButton(tr("显示"));
    _showBtn->setFixedHeight(26);
    _showBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto* showBtnRow = new QHBoxLayout();
    showBtnRow->setContentsMargins(MxFunctions::UiMetrics::fieldInset(), 0,
        MxFunctions::UiMetrics::fieldInset(), 0);
    showBtnRow->setSpacing(MxFunctions::UiMetrics::rowGap());
    showBtnRow->addWidget(_rdOptionsBtn, 1);
    showBtnRow->addWidget(_showBtn, 1);
    pageLayout->addLayout(showBtnRow);
    pageLayout->addStretch();

    if (_chartTypeBtns[0] != nullptr && !_chartTypeBtns[0]->isChecked())
        _chartTypeBtns[0]->setChecked(true);   //默认柱状图（第 0 档）
    //图表类型三选接线（模态外壳同款：QButtonGroup buttonClicked(int) 仓内
    //Qt 5.13 惯例接法）
    connect(_chartTypeBtnGroup, QOverload<int>::of(&QButtonGroup::buttonClicked),
        this, &mPostPanelContributionPanel::slot_chartTypeChanged);
    //复数分量↔排序依据双向联动（模态外壳同款）：两框档位一一对应（投影族=
    //index 0、幅值族=index 1），任一框切换另一框跟随——实际排序/画线/图例口径
    //单源随复数分量（producer 只读复数分量）。同值 setCurrentIndex 不发信号，
    //双向接法无递归；切类型 refill 在 QSignalBlocker 下重置两框同回首档
    connect(_complexCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
        _complexSortCombo, QOverload<int>::of(&QComboBox::setCurrentIndex));
    connect(_complexSortCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
        _complexCombo, QOverload<int>::of(&QComboBox::setCurrentIndex));
    //切复数分量联动（design D4 细则，tasks 4.3；接线位置=双向联动之后，模态
    //外壳同位）：ShowBar 存量档不在新态可用集 → 重置为新态默认（投影→%Plot、
    //幅值→Linear），在集内保留（resolveBarScaleOnComplexSwitch，mPostNVHDisplay
    //Options.h 现成 constexpr 纯函数，勿复制实现）。类型切换 refill 在
    //QSignalBlocker 下不发信号，本槽仅用户切换触达；三类型复数分量选项集均
    //两档（index 0=投影族恒成立）
    connect(_complexCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
        this, [this](int)
        {
            _ctxScale[NVHCtx_ShowBar].scale =
                PostWindow::resolveBarScaleOnComplexSwitch(
                    _ctxScale[NVHCtx_ShowBar].scale,
                    _complexCombo->currentIndex() == 0);
            //极坐标切档即重置（design D12 裁定②，2026-11-20 用户裁定）：首尾
            //相接↔非首尾相接切换（随复数分量联动，投影=首尾相接）总是重置为
            //新档默认——投影/首尾相接→Linear、幅值-相位/非首尾相接→dB20；
            //不套用 D4「在集内保留」细则（该细则仍仅约束 ShowBar），字面对齐
            //spec 场景「切到非首尾相接后打开显示选项=默认 dB20」
            _ctxScale[NVHCtx_ShowPolar].scale =
                PostWindow::resolvePolarScaleOnComplexSwitch(
                    _complexCombo->currentIndex() == 0);
        });
    connect(_freqSlider, &QSlider::valueChanged, this, [this](int index)
        {
            //滑条步进：索引→频率值进三联动漏斗（§4 输入侧，模态外壳同款）
            if (_model == nullptr || !_model->isLoaded()) {
                return;
            }
            const PointSelection sel = currentSelection();
            const auto freqs = _model->frequencies(sel.subcaseId, sel.resultType,
                sel.gridId, sel.component);
            if (index < 0 || index >= static_cast<int>(freqs.size())) {
                return;
            }
            applyFrequencyState(freqs[static_cast<std::size_t>(index)]);
        });
    connect(_freqEdit, &QLineEdit::editingFinished, this, [this]()
        {
            //数值框输入：原文进三联动漏斗（最近频率点归一在回写内统一做，
            //spec 四舍五入规则）
            if (_model == nullptr || !_model->isLoaded()) {
                return;
            }
            applyFrequencyState(_freqEdit->text().toDouble());
        });
    connect(_showBtn, &QPushButton::clicked, this, &mPostPanelContributionPanel::slot_show);

    slot_chartTypeChanged();   //按默认类型（柱状图）收敛选项集与行显隐
    return page;
}
// =============================================================================
// 结果研究页（spec「结果研究行为」节：控件集同模态贡献量分析研究页；R5「为所有
// 响应点计算部分和」本期不做；差值曲线默认勾选=面板 spec 口径）
// =============================================================================

//结果研究页：响应研究组（频率范围回显/计算类型/去除比例/选择操作）+ 面板列表
//组（多选+全选/清空/反选+右轨工具条）+ 差值行 + 显示选项/显示钮（结构照模态
//外壳研究页，列表语义=面板名）
QWidget* mPostPanelContributionPanel::createResearchPage()
{
    auto* page = new QWidget(this);
    auto* pageLayout = new QVBoxLayout(page);
    //顶边距=rowGap（页签行基线→首条折叠头气口，模态外壳同款家族令牌）
    pageLayout->setContentsMargins(0, MxFunctions::UiMetrics::rowGap(), 0, 0);
    pageLayout->setSpacing(4);

    //—— 响应研究组（行序照模态外壳研究页：频率范围提示 → 起始/终止/Hz →
    //计算类型 → 去除比例(%) → 选择操作；控件规格族一致，文案勿照搬）——
    auto* researchFold = new MechMainWindow::FoldSection(tr("响应研究"), page);

    //频率范围提示行（加载成功后经 refreshResearchFreqRange 回写实际范围，
    //未加载时留空；spec 研究页：频率范围默认随文件）
    _rFreqRangeHint = new QLabel(page);
    researchFold->addRow(_rFreqRangeHint);   //跨列行（行距随表单令牌）

    //起始/终止行（行内短标签 + 行尾 Hz 单位，模态外壳同构）
    _rFreqStartEdit = new QLineEdit(page);
    _rFreqStartEdit->setFixedHeight(26);   //行控件统一高 26（家族令牌 H）
    _rFreqStartEdit->setFixedWidth(70);
    _rFreqEndEdit = new QLineEdit(page);
    _rFreqEndEdit->setFixedHeight(26);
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
        researchFold->addRow(rangeRow);   //跨列行（行距随表单令牌）
    }

    //计算类型/去除比例/选择操作（默认：部分和/100/Exclude，spec 研究页节）
    _calcTypeCombo = new QComboBox(page);
    _calcTypeCombo->setFixedHeight(26);   //行控件统一高 26（家族令牌 H）
    _calcTypeCombo->addItems({ tr("部分和"), tr("贡献量叠加") });
    researchFold->addRow(tr("计算类型"), _calcTypeCombo);
    _excludePctSpin = new QSpinBox(page);
    _excludePctSpin->setRange(0, 100);
    _excludePctSpin->setValue(100);
    _excludePctSpin->setFixedHeight(26);
    researchFold->addRow(tr("去除比例 (%)"), _excludePctSpin);
    _pickOpCombo = new QComboBox(page);
    _pickOpCombo->setFixedHeight(26);
    _pickOpCombo->addItems({ tr("Exclude"), tr("Include") });
    researchFold->addRow(tr("选择操作"), _pickOpCombo);

    //贡献量叠加档置灰簇（模态外壳 research-overlay-gating 同构）：叠加档下
    //"去除比例/差值行两控件"置灰，「…」钮（选择贡献项入口）随档位×选中集经
    //updateSelContribBtnGating 统一判；"选择操作"与第 4 钮不入簇。默认档=
    //部分和（addItems 先于 connect，构造期不触发）
    connect(_calcTypeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
        this, [this](int idx)
    {
        const bool partialSum = (idx == 0);   //部分和=0 档全簇恢复可用
        if (_excludePctSpin != nullptr) {
            _excludePctSpin->setEnabled(partialSum);
        }
        updateSelContribBtnGating();   //「…」钮：档位×选中集双维度统一判
        if (_diffCheck != nullptr) {
            _diffCheck->setEnabled(partialSum);
        }
        if (_diffModeCombo != nullptr) {
            _diffModeCombo->setEnabled(partialSum);
        }
    });

    //—— 面板列表组：多选列表 + 右侧竖排图标轨（模态外壳模态列表组同构：列表
    //可见行数钉 198、右轨块 24×24 缝 10；内容=面板名，多选默认全不选，回填在
    //refreshResearchFreqRange）——
    auto* panelFold = new MechMainWindow::FoldSection(tr("面板列表"), page);
    {
        auto* listWrap = new QWidget(page);
        auto* listLayout = new QHBoxLayout(listWrap);
        //块横边距=fieldInset（模态外壳 2026-11-18 补同款）：addBlock 块挂内容
        //区 VBox 零边距，自补横边距对齐表单内容区（先例 mCurveEditorPages）
        listLayout->setContentsMargins(MxFunctions::UiMetrics::fieldInset(), 0,
            MxFunctions::UiMetrics::fieldInset(), 0);
        listLayout->setSpacing(10);   //列表→右轨缝 10（模态外壳同款）
        _panelList = new QListWidget(page);
        _panelList->setSelectionMode(QAbstractItemView::MultiSelection);
        //取色 QSS 在 refreshPaletteStyles（全局 qss 对 QListWidget::item 的
        //height:26+margin 漏入防线：三态全钉挂 this，切主题重取色）
        _panelList->setFixedHeight(198);   //可见行数对齐模态外壳（复核钉 23 高）
        listLayout->addWidget(_panelList, 1);   //列表吸收余量，右轨贴列表同高
        //右侧竖排图标轨（图标钮 24×24+图标 18 家族常数；QSS 下沉容器级一次，
        //取色在 refreshPaletteStyles）
        _listRail = new QWidget(listWrap);
        auto* railLay = new QVBoxLayout(_listRail);
        railLay->setContentsMargins(0, 0, 0, 0);
        railLay->setSpacing(10);   //块节距 34（块 24+缝 10，模态外壳同款）
        const auto railBtn = [this, railLay](const char* iconRes, const QString& tip)
        {
            auto* btn = new QToolButton(_listRail);
            btn->setFixedSize(24, 24);   //ui-spec-mxmech §4 图标钮 24×24
            btn->setIconSize(QSize(18, 18));
            btn->setIcon(QIcon(QLatin1String(iconRes)));
            btn->setToolTip(tip);
            railLay->addWidget(btn);
            return btn;
        };
        _selAllBtn = railBtn(":/mMainWidgets/Icon/post/nvh_mode_all.svg", tr("全选"));
        _selNoneBtn = railBtn(":/mMainWidgets/Icon/post/nvh_mode_none.svg", tr("清空"));
        _selInvBtn = railBtn(":/mMainWidgets/Icon/post/nvh_mode_invert.svg", tr("反选"));
        //第 4 钮：柱状图成柱后记录成柱面板集并启用本钮（模态外壳 D2 同构，
        //集合键=面板名 QString）；点击=清当前选择→按集合选中命中行。图标挂
        //需求供图入库件 Icon/post/nvh_mode_bar.png（模态外壳同件；2026-11-24 用户
        //纠错：旧挂 zhuzhuangtu.png 粗描边体缩 18 成黑团，与原型三根实心彩柱
        //不符，详注见模态外壳）；构造期 disabled 维持（未成柱时明示不可用），
        //产出链随 §5.2 批重记录/启用
        _selBarBtn = railBtn(":/mMainWidgets/Icon/post/nvh_mode_bar.png",
            tr("选中柱状图显示面板"));
        _selBarBtn->setEnabled(false);
        connect(_selBarBtn, &QToolButton::clicked, this, [this]()
        {
            _panelList->clearSelection();
            for (int i = 0; i < _panelList->count(); ++i)
            {
                auto* it = _panelList->item(i);
                if (_barChartBarPanels.contains(it->text())) {
                    it->setSelected(true);
                }
            }
        });
        //第 5 钮"…"：选择贡献项对话框入口（模态外壳同位同态）。三点是文本
        //字符走文字钮（图标禁自绘约定）；角色=确认集编辑入口（exec 结果不驱动
        //产出，产出仍走"显示"漏斗；§5.3 批接线 D7 QString 键重载），表内容=
        //面板列表当前多选集（模态 2026-11-17 Q1/D1 裁定同构——选中集入表），
        //空选处置=钮置灰不使能（2026-11-20 裁定非警退），此处空表=门控兜底
        //静默返回。初态 disabled=空选置灰，可用性经 updateSelContribBtnGating
        //驱动
        _selContribBtn = new QToolButton(_listRail);
        _selContribBtn->setFixedSize(24, 24);
        _selContribBtn->setText(QStringLiteral("…"));
        _selContribBtn->setToolTip(tr("更多"));
        _selContribBtn->setEnabled(false);
        connect(_selContribBtn, &QToolButton::clicked, this, [this]()
        {
            if (_model == nullptr || !_model->isLoaded()) {
                MechMainWindow::mFramelessMessageBox::warning(this, tr("提示"),
                    tr("请先加载面板贡献量结果文件"));
                return;
            }
            const PointSelection sel = currentSelection();
            if (!sel.valid()) {
                return;
            }
            std::map<QString, double> pickedMap;
            const QStringList pickedPanels = selectedResearchPanels();
            for (const QString& panel : pickedPanels) {
                pickedMap.emplace(panel, 0.0);   //占位值不消费（面板无频率表）
            }
            if (pickedMap.empty()) {
                return;     //门控兜底（正常不可达：钮可用即选中集非空）
            }
            mNVHContributorPickDlg dlg(pickedMap, _excludePctSpin->value(),
                pickedPanels, this);
            dlg.exec();
        });
        railLay->addWidget(_selContribBtn);
        railLay->addStretch(1);   //贴顶防线（全 Fixed 行会被均分摊开）
        listLayout->addWidget(_listRail);

        //全选/清空/反选（列表重建走 QSignalBlocker 防误触，回填在
        //refreshResearchFreqRange）
        connect(_selAllBtn, &QAbstractButton::clicked, this, [this]()
        {
            for (int i = 0; i < _panelList->count(); ++i)
                _panelList->item(i)->setSelected(true);
        });
        connect(_selNoneBtn, &QAbstractButton::clicked, this, [this]()
        {
            _panelList->clearSelection();
        });
        connect(_selInvBtn, &QAbstractButton::clicked, this, [this]()
        {
            for (int i = 0, n = _panelList->count(); i < n; ++i)
            {
                auto* it = _panelList->item(i);
                it->setSelected(!it->isSelected());
            }
        });
        //「…」钮门控随选中集驱动（空选置灰裁定）：用户点选与程序化选中均经
        //itemSelectionChanged 到达；列表重建走 QSignalBlocker（信号不到达），
        //refreshResearchFreqRange 回填后显式刷新
        connect(_panelList, &QListWidget::itemSelectionChanged, this,
            &mPostPanelContributionPanel::updateSelContribBtnGating);
        //内容块走 addBlock（挂 FoldSection 内容布局）+ 追加行契约 refreshLayout
        //（mFoldSection.h「追加后需 refreshLayout()」）
        panelFold->addBlock(listWrap);
        panelFold->refreshLayout();
    }

    //—— 显示差值曲线行（面板列表组下方、钮行之上独立行；默认勾选=面板 spec
    //口径；控件序=勾选框→标签→下拉，模态外壳同构）——
    auto* diffRow = new QWidget(page);
    {
        auto* diffLayout = new QHBoxLayout(diffRow);
        diffLayout->setContentsMargins(
            MxFunctions::UiMetrics::fieldInset(), 0,
            MxFunctions::UiMetrics::fieldInset(), 0);   //与钮行同内容区左缘
        diffLayout->setSpacing(6);
        _diffCheck = new PostCurve::mCurveCheckBox(page);   //通用勾选框（勿裸 QCheckBox）
        _diffCheck->setChecked(true);   //面板 spec：显示差值曲线默认勾选
        diffLayout->addWidget(_diffCheck);
        diffLayout->addWidget(new PanelLabel(tr("显示差值曲线")));
        _diffModeCombo = new QComboBox(page);
        _diffModeCombo->setFixedHeight(26);   //行控件统一高 26（家族令牌 H）
        _diffModeCombo->addItems({ tr("% of Response"), tr("Scale same as Response") });
        diffLayout->addWidget(_diffModeCombo);
    }

    //—— 钮行：显示选项/显示（模态外壳研究页钮行同形态：两钮等宽铺满内容区、
    //缝=rowGap、高 26）——
    _rOptionsBtn = new QPushButton(tr("显示选项"));
    _rOptionsBtn->setFixedHeight(26);
    _rOptionsBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(_rOptionsBtn, &QPushButton::clicked, this,
        &mPostPanelContributionPanel::onDisplayOptions);
    _rShowBtn = new QPushButton(tr("显示"));
    _rShowBtn->setFixedHeight(26);
    _rShowBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    _rShowBtn->setEnabled(false);   //初态禁用=空选置灰（2026-11-23 显示链裁定），经 updateSelContribBtnGating 驱动
    connect(_rShowBtn, &QPushButton::clicked, this,
        &mPostPanelContributionPanel::onResearchShow);
    auto* rBtnRow = new QHBoxLayout();
    rBtnRow->setContentsMargins(MxFunctions::UiMetrics::fieldInset(), 0,
        MxFunctions::UiMetrics::fieldInset(), 0);
    rBtnRow->setSpacing(MxFunctions::UiMetrics::rowGap());
    rBtnRow->addWidget(_rOptionsBtn, 1);
    rBtnRow->addWidget(_rShowBtn, 1);
    pageLayout->addWidget(researchFold);
    pageLayout->addWidget(panelFold);
    pageLayout->addWidget(diffRow);   //页尾行（插入序=可见序，须在两折叠组之后）
    pageLayout->addLayout(rBtnRow);
    pageLayout->addStretch();

    return page;
}
//四处 UiPalette 取色 QSS 统一重发（构造期首次设色 + applyTheme 切主题重取色；
//串内不写解释性注释——QSS 静默失效坑，注释在串外）：
//  ①图标行 QToolButton：透明底/悬停浅蓝/选中蓝底（UiPalette 语义槽三主题成立）；
//  ②特定频率滑条：全工程无 QSlider 样式分支，家族先例=容器级 UiPalette 自绘
//    槽/柄跟主题（groove 灰带/sub-page 主蓝/handle 白芯描边，悬停/按压/禁用
//    三态齐，模态外壳 2026-11-16 用户裁定方案 b 同款）；
//  ③面板列表 item：全局 qss height:26+margin 漏入防线三态全钉（selected 置末）；
//    选中字色 #333333=先例 mTemplateCurveDlg 同款（浅蓝底+深字对比度裁定）；
//  ④右轨 QToolButton：1px 描边透明底/悬停浅蓝
void mPostPanelContributionPanel::refreshPaletteStyles()
{
    if (_iconRow != nullptr)
    {
        _iconRow->setStyleSheet(QStringLiteral(
            "QToolButton { background:transparent; border:none; border-radius:4px; }"
            "QToolButton:hover { background:%1; }"
            "QToolButton:checked { background:%2; }")
            .arg(MxFunctions::UiPalette::hoverHex(), MxFunctions::UiPalette::selectedHex()));
    }
    if (_freqSlider != nullptr)
    {
        _freqSlider->setStyleSheet(QStringLiteral(
            "QSlider::groove:horizontal { height:4px; border:none; border-radius:2px; background:%1; }"
            "QSlider::sub-page:horizontal { height:4px; border-radius:2px; background:%2; }"
            "QSlider::handle:horizontal { width:14px; height:14px; margin:-6px 0px; border-radius:8px; background:%3; border:1px solid %2; }"
            "QSlider::handle:horizontal:hover { background:%4; }"
            "QSlider::handle:horizontal:pressed { background:%5; }"
            "QSlider::groove:horizontal:disabled { background:%6; }"
            "QSlider::sub-page:horizontal:disabled { background:%6; }"
            "QSlider::handle:horizontal:disabled { background:%6; border:1px solid %7; }")
            .arg(MxFunctions::UiPalette::borderHex(),      //%1 槽灰带
                 MxFunctions::UiPalette::primaryHex(),     //%2 已选段/柄描边主蓝
                 MxFunctions::UiPalette::surfaceHex(),     //%3 柄常态白芯
                 MxFunctions::UiPalette::hoverHex(),       //%4 柄悬停
                 MxFunctions::UiPalette::selectedHex(),    //%5 柄按压
                 MxFunctions::UiPalette::panelHex(),       //%6 禁用底
                 MxFunctions::UiPalette::disabledHex()));  //%7 禁用柄描边
    }
    if (_panelList != nullptr)
    {
        _panelList->setStyleSheet(QStringLiteral(
            "QListWidget::item { height:23px; margin:0px; border:none; }"
            "QListWidget::item:hover { height:23px; margin:0px; background:%1; }"
            "QListWidget::item:selected { height:23px; margin:0px; background:%2; color:#333333; }")
            .arg(MxFunctions::UiPalette::hoverHex(), MxFunctions::UiPalette::selectedHex()));
    }
    if (_listRail != nullptr)
    {
        _listRail->setStyleSheet(QStringLiteral(
            "QToolButton { border:1px solid %1; border-radius:4px; background:transparent; }"
            "QToolButton:hover { background:%2; }")
            .arg(MxFunctions::UiPalette::borderHex(), MxFunctions::UiPalette::hoverHex()));
    }
}

//主题/档位重发（mPanelBase 覆写）：基类 applyTheme 非 virtual，同名 slot 遮蔽
//手法——先调基类版本重发参数栏控件态样式，本面板四处 UiPalette 取色 QSS 随后
//同步重取色（此前切主题四处 QSS 停留旧主题色）
void mPostPanelContributionPanel::applyTheme()
{
    MechMainWindow::mPanelBase::applyTheme();
    refreshPaletteStyles();
}
//图表类型三图标钮切换：折叠框标题/行集随类型切换（柱状图/极坐标图/2D线图，
//单框动态标题）、复数分量/排序依据选项集随类型收敛（spec 结果显示页签设置项）；
//特定频率行与频率范围行互斥显隐（2D线图替换，起始/终止默认回显文件全范围）
void mPostPanelContributionPanel::slot_chartTypeChanged()
{
    const int typeIdx = currentChartType();
    //柱状图：投影/幅值；极坐标图：投影/幅值-相位；2D线图：投影绝对值/幅值-相位
    QStringList complexItems;
    //排序依据：柱状/极坐标=投影绝对值/幅值；2D线图=投影绝对值RSS/幅值RSS
    //（2026-11-24 需求大图裁定：RSS 前无空格，原「投影绝对值 RSS」作废——
    //消费方一律 currentIndex，无字符串匹配）
    QStringList sortItems;
    switch (typeIdx) {
    case 1:     //极坐标图
        complexItems = QStringList{ tr("投影"), tr("幅值-相位") };
        sortItems = QStringList{ tr("投影绝对值"), tr("幅值") };
        break;
    case 2:     //2D线图
        complexItems = QStringList{ tr("投影绝对值"), tr("幅值-相位") };
        sortItems = QStringList{ tr("投影绝对值RSS"), tr("幅值RSS") };
        break;
    default:    //柱状图
        complexItems = QStringList{ tr("投影"), tr("幅值") };
        sortItems = QStringList{ tr("投影绝对值"), tr("幅值") };
        break;
    }
    auto refill = [](QComboBox* combo, const QStringList& items)
    {
        const QSignalBlocker blocker(combo);
        combo->clear();
        combo->addItems(items);
    };
    refill(_complexCombo, complexItems);
    refill(_complexSortCombo, sortItems);

    const bool is2D = typeIdx == 2;
    //折叠框标题/行集随类型切换：柱状/极坐标档显示特定频率+滑条行，2D 线图档
    //整行摘除两行、插回频率范围提示行+起始/终止行——行级摘除/插回走
    //setRowVisible（QFormLayout 行隐藏仍占位，机制见 mFoldSection.h），标题
    //复用图标钮 tooltip 文案单源
    if (_rdFold != nullptr) {
        _rdFold->setTitle(_chartTypeBtns[typeIdx]->toolTip());
        _rdFold->setRowVisible(_freqEdit, !is2D);
        _rdFold->setRowVisible(_freqSlider, !is2D);
        _rdFold->setRowVisible(_freqRangeHint, is2D);
        _rdFold->setRowVisible(_freqRangeRow, is2D);
        _rdFold->refreshLayout();
    }
    if (is2D && _model != nullptr && _model->isLoaded()) {
        const PointSelection sel = currentSelection();
        const auto freqs = _model->frequencies(sel.subcaseId, sel.resultType,
            sel.gridId, sel.component);
        if (!freqs.empty()) {
            const QString startText = QString::number(freqs.front(), 'g', 6);
            const QString endText = QString::number(freqs.back(), 'g', 6);
            _freqStartEdit->setText(startText);
            _freqEndEdit->setText(endText);
            _freqRangeHint->setText(tr("频率范围：%1 Hz ~ %2 Hz").arg(startText, endText));
        }
    }
}
//当前图表类型（三图标钮互斥组选中档：0 柱状/1 极坐标/2 2D线图；无选中兜底
//柱状——构造期/编程置态时 checkedId 可能短暂无值）
int mPostPanelContributionPanel::currentChartType() const
{
    const int id = _chartTypeBtnGroup != nullptr ? _chartTypeBtnGroup->checkedId() : -1;
    return (id >= 0 && id < 3) ? id : 0;
}

//显示按钮（结果显示页）：走产出链显示链——只产当前图表类型一张（模态外壳
//2026-11-13 用户裁定同款：旧版顺带重产响应曲线=多生成一张，移除）
void mPostPanelContributionPanel::slot_show()
{
    if (_model == nullptr || !_model->isLoaded()) {
        MechMainWindow::mFramelessMessageBox::warning(this, tr("提示"),
            tr("请先在加载结果页加载结果文件"));
        return;
    }
    produceCharts(true);
}

//当前选择元组解析：下拉选区→模型键。工况号走 item userData（currentSubcaseId）；
//结果类型文本即模型侧原始令牌（回填同源）；响应点ID 直接取整。面板口径：本
//格式无分量段且矢量分量控件已移除（2026-11-23 用户裁定）——component 恒空
//串，空串是合法占位（valid() 已放开 !component.empty() 判断，模型查询接口以
//空串分量工作）
mPostPanelContributionPanel::PointSelection mPostPanelContributionPanel::currentSelection() const
{
    PointSelection sel;
    if (_model == nullptr || !_model->isLoaded()) {
        return sel;
    }
    sel.subcaseId = currentSubcaseId();
    sel.resultType = resultTypeKey(_resultTypeCombo).toStdString();   //级联键（$ITEM 类型名，2026-11-26 裁定甲）
    sel.gridId = _pointIdCombo->currentText().toInt();
    sel.component = std::string();   //无分量段（矢量分量控件已移除 2026-11-23 裁定）
    return sel;
}

//当前工况号：item userData 回取（slot_loadFile 回填时经 addItem 第二参挂号）；
//空下拉/未加载返回 -1（维持 currentSelection 有效性门语义）
int mPostPanelContributionPanel::currentSubcaseId() const
{
    const QVariant data = _subcaseCombo->currentData();
    return data.isValid() ? data.toInt() : -1;
}
//加载：读 pch → 模型聚合 → 五槽回填（工况/结果类型/响应点ID/响应点名称/
//结果集，design D10 数据驱动；矢量分量行 2026-11-23 裁定移除；失败弹窗 spec
//逐字两行文案）
void mPostPanelContributionPanel::slot_loadFile()
{
    const QString path = _filePathEdit->text();
    if (path.isEmpty()) {
        return;
    }
    std::string error;
    //窄字符 CRT API 按本地 8 位编码（Windows ACP）解释路径；toStdString 给 UTF-8，
    //中文路径打不开 → 空流 → 误报"不是面板贡献量文件"。须 toLocal8Bit
    //（模态外壳同款惯例，2026-11-10 真机实锤修复）
    if (!_model->loadFromFile(path.toLocal8Bit().toStdString(), &error)) {
        //加载失败弹窗（spec「面板贡献量结果加载」节逐字两行文案+「知道了」钮；
        //调用形态照模态外壳 family 四参重载+prototypeStyle=true 先例；不区分
        //错误类别、不展示明细（error 仍作出参接住，仅不上屏））
        MechMainWindow::mFramelessMessageBox::warning(this, tr("提示"),
            tr("加载失败，当前选择文件不是面板贡献量结果\n请替换文件后，再尝试重新加载。"),
            tr("知道了"), QString(), QString(), 0, 0, true);
        return;
    }
    //级联选项集回填（首项默认选中；响应点名称不自动回显——design D10：可编辑
    //输入框，默认空，用户输入即用）
    auto fillCombo = [](QComboBox* combo, const QStringList& items)
    {
        combo->clear();
        combo->addItems(items);
        if (combo->count() > 0) {
            combo->setCurrentIndex(0);
        }
    };
    //工况显示文本同源"定义曲线"工况列（mCurveDataSourceStore::subcaseDisplayText：
    //"Subcase <id> (label)"，label=该工况首块非空 $LABEL）；工况号挂 item
    //userData（currentSubcaseId 回取，不从文案剥前缀）
    const auto subcaseIds = _model->subcaseIds();
    const auto file = _model->file();       //加载成功后恒非空
    _subcaseCombo->clear();
    for (int id : subcaseIds) {
        _subcaseCombo->addItem(
            PostCurve::mCurveDataSourceStore::subcaseDisplayText(*file, id), id);
    }
    if (_subcaseCombo->count() > 0) {
        _subcaseCombo->setCurrentIndex(0);
    }

    //结果类型：下拉显示文本=块头分析类型原文（面板文件 "PANEL PARTICIPATION
    //FACTORS"，2026-11-26 用户裁定甲），$ITEM 类型名（如 "MODAL DISPLACEMENT"）挂
    //item userData 作级联键；响应点ID/结果集两槽随当前级联选择回填（矢量分量行已
    //按 2026-11-23 用户裁定移除）
    QStringList typeNames;
    const int subcaseId = _model->subcaseIds().empty() ? -1 : _model->subcaseIds().front();
    for (const auto& name : _model->resultTypeNames(subcaseId)) {
        typeNames << QString::fromStdString(name);
    }
    fillResultTypeCombo(_resultTypeCombo, typeNames, *file);

    QStringList pointIds;
    const auto& type = resultTypeKey(_resultTypeCombo).toStdString();
    for (int id : _model->responsePointIds(subcaseId, type)) {
        pointIds << QString::number(id);
    }
    fillCombo(_pointIdCombo, pointIds);

    //结果集：$PANEL 单一集合，固定项（spec：结果集固定 "Panels"）
    fillCombo(_resultSetsCombo, { QStringLiteral("Panels") });

    //加载成功解禁「显示选项」「应用」两钮（未加载态同灰——2026-11-24 裁定）
    _displayOptionsBtn->setEnabled(true);
    _applyBtn->setEnabled(true);

    //特定频率滑条量程随文件频率集刷新（页签 1，红线三联动的输入侧基座随
    //§5.2 批接线）
    const auto freqsForSlider = _model->frequencies(subcaseId,
        resultTypeKey(_resultTypeCombo).toStdString(),
        _pointIdCombo->currentText().toInt(),
        std::string());   //无分量段（矢量分量控件已移除，2026-11-23 裁定）
    _freqSlider->setRange(0, static_cast<int>(freqsForSlider.size()) - 1);
    if (!freqsForSlider.empty()) {
        _freqEdit->setText(QString::number(freqsForSlider.front(), 'g', 6));
    }

    //D2：换文件后旧柱状图成柱集失效——清空集合并禁用第 4 钮（待下次柱状图
    //产出重新记录/启用；集合键=面板名 QString，producer 成柱重记录随 §5.2 批）
    _barChartBarPanels.clear();
    if (_selBarBtn != nullptr) {
        _selBarBtn->setEnabled(false);
    }

    //换文件重置红线联动作用域（_linkageChartIds 累计的是旧文件的产出图；新
    //文件频率集/响应点已换，随加载重置与 _barChartBarPanels 同款失效语义，
    //模态 2026-11-19 裁定同款）
    _linkageChartIds.clear();

    //研究页随加载刷新：范围回显 + 面板列表回填（§5.1/研究页节，回显文件实际
    //范围）
    refreshResearchFreqRange();
}

//应用链（tasks §5.1，加载结果页）：图表生成（produceCharts 应用链，只产响应
//曲线一张）→ 产出非空才自动切"结果显示"页签（空集不跳页，模态外壳口径）
void mPostPanelContributionPanel::slot_apply()
{
    if (_model == nullptr || !_model->isLoaded()) {
        return;     //未加载数据不动作（按钮常态置灰，防御）
    }
    if (!produceCharts(false).isEmpty()) {
        _tabs->setCurrentIndex(1);
    }
}
// =============================================================================
// 图表产出链（produceCharts → 四类型+研究两 producer，模态外壳 §3/§7 同构手法；
// tasks §5.2 批填充，研究两链 §5.3 批填充）
// =============================================================================

//产出入口（§3.1/3.2 同构）：覆盖确认（布局=当前激活窗口且激活视口有内容时，
//原型 01 提示框）→ 布局映射（0 当前页新窗口[默认] 1 当前激活窗口复用清空重建
//2 新视图页）→ beginMacro 组命令内按链产出 → 收尾 activateChartViewport
//统一切换物化。两链拆分（模态 2026-11-13 用户裁定同款）：showChain=false
//应用链=只产响应曲线一张；showChain=true 显示链=只产当前图表类型一张。
//返回本次产出 chartId 集合（§4 频率联动作用域累计源），取消/失败返回空
//（slot_apply 空集不跳页语义）
QList<int> mPostPanelContributionPanel::produceCharts(bool showChain)
{
    _producedChartIds.clear();
    _producedAuxChartId = -1;
    _producedAuxChartType = -1;
    if (_model == nullptr || !_model->isLoaded()) {
        return _producedChartIds;
    }
    const PointSelection sel = currentSelection();
    if (!sel.valid()) {
        MechMainWindow::mFramelessMessageBox::warning(this, tr("提示"),
            tr("请先选择工况/结果类型/响应点ID"));
        return _producedChartIds;
    }

    auto* factory = PostCurve::mCurveViewportFactory::getInstance();
    auto* controller = PostCurve::mCurveDocController::getInstance();

    //覆盖确认：仅"当前激活窗口打开"布局且激活视口有内容时弹（原型 01 提示框；
    //布局 0/2 落新窗口不覆盖既有内容）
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

    //落点页解析（§3.2 同构）：布局1=当前激活图表所在页；布局0=当前视图页绑定
    //曲线页（A0 修复，见 resolveCurrentViewPageTarget）；布局2=新建视图页
    factory->setDeferCardActivation(true);
    int pageId = -1;
    if (reuseChartId >= 0) {
        pageId = controller->document()->parentNodeId(reuseChartId);
    } else if (_commonOpts.layout == 2) {
        pageId = controller->addPage(tr("面板贡献量分析"));
    } else {
        pageId = resolveCurrentViewPageTarget(factory, controller, tr("面板贡献量分析"));
    }
    if (reuseChartId >= 0) {
        factory->setPlacementOverride(PostCurve::ChartPlacement::ReuseCurrent);
    }
    controller->undoStack()->beginMacro(tr("面板贡献量分析-生成图表"));

    bool produced = false;
    try {
        if (showChain) {
            //显示链：只产当前图表类型一张（模态大图 06 同构——切类型后"显示"
            //仅产出该类型图）。布局1 复用当前窗口：清空后同图重建（kChartType
            //复位在各 producer 内——clearChartContent 只删子树不清节点属性）
            if (reuseChartId >= 0) {
                clearChartContent(controller, reuseChartId);
                //复用窗口自此为柱状/极坐标/2D（均非红线联动对象）：出累计联动集合
                //并摘视图游标——视图对象的游标值跨轮次存活、rebuild 尾部重放，不摘
                //则红线残留到新图（2D=2026-11-23 用户裁定「2D 图不画红线」；柱状/
                //极坐标=2026-11-19 裁定同守卫的复用窗口补漏）。视图未物化=无可
                //摘，再物化时新视图游标本就关闭
                _linkageChartIds.removeAll(reuseChartId);
                if (auto* view = factory->chartView(reuseChartId)) {
                    view->setFrequencyCursor(-1.0);
                }
            }
            switch (currentChartType()) {
            case 1: {
                const int chartId = producePolarChart(pageId, reuseChartId);
                _producedChartIds << chartId;
                _producedAuxChartId = chartId;
                _producedAuxChartType = 1;
                break;
            }
            case 2:
                _producedChartIds << produce2DLineChart(pageId, reuseChartId);
                break;
            default: {
                const int chartId = produceBarChart(pageId, reuseChartId);
                _producedChartIds << chartId;
                _producedAuxChartId = chartId;
                _producedAuxChartType = 0;
                break;
            }
            }
        } else {
            //应用链：只产响应曲线一张（模态大图 01 权威同构——"点击'应用'
            //按照设置显示对应曲线"，产出仅响应曲线，不再顺带产当前类型图）
            if (reuseChartId >= 0) {
                //布局1：复用当前激活窗口——同页同图清空重建
                clearChartContent(controller, reuseChartId);
                _producedChartIds << produceResponseCurve(pageId, reuseChartId);
            } else {
                _producedChartIds << produceResponseCurve(pageId, -1);
            }
        }
        produced = true;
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

    //§4 联动作用域累计（模态 2026-11-19 裁定同款，替原"仅最近一次产出"）：
    //产出的频域图进恒久集合（去重），此后任一轮产出的图（含更早轮的响应曲线）
    //点击拾取/红线下发保持有效——原"仅最近一次"使早轮图点击被静默吞掉（切回
    //旧图红线点不动 bug）；柱状/极坐标不收（类目/角域轴无频率语义）；**2D 线图
    //亦不收（2026-11-23 用户裁定「2D 图不画红线」：显示链产出一律不入集合，
    //不画游标、点击不拾取）**——集合只收应用链响应曲线
    if (produced && !showChain) {
        for (int chartId : _producedChartIds) {
            if (chartId > 0 && frequencyDomainChart(chartId)
                && !_linkageChartIds.contains(chartId)) {
                _linkageChartIds << chartId;
            }
        }
    }

    if (produced && pageId >= 0) {
        if (!_producedChartIds.isEmpty()) {
            //落位收口（chart-viewport-placement 单写者，模态同款）：先按本次
            //产出集合平铺（切页→最小格数布局→呈现集=本次集合→一次 applyLayout，
            //旧图溢出隐藏），再激活本次首图——首图已在格内，激活换位不触发重排
            factory->presentProducedCharts(pageId, _producedChartIds);
            factory->activateChartViewport(_producedChartIds.first());
        } else {
            factory->activatePageFirstChart(pageId);
        }
        if (_producedAuxChartType == 1) {
            applyPolarChainForm(_producedAuxChartId);   //§5.3 形态随物化补发（视图态）
        }
        reassertToolSetDock();   //激活链尾环置前「参数」dock 的回抬（本面板保持前台）
    }
    return _producedChartIds;
}

//§3.3 响应曲线 w1 先行（模态同构；面板口径）：显示相位关=单幅值 XY；开=
//Phase+Magnitude 双面板复数图（chartType=2，引擎 reconcile 补 Y2"Phase"）。
//图表头默认四行（spec），Y 轴标题/刻度随显示选项（NVHCtx_Load 语境档，面板
//起步 dB20——spec 显示选项语境规格表）
int mPostPanelContributionPanel::produceResponseCurve(int pageId, int reuseChartId)
{
    auto* controller = PostCurve::mCurveDocController::getInstance();
    const PointSelection sel = currentSelection();

    const auto freqs = _model->frequencies(sel.subcaseId, sel.resultType,
        sel.gridId, sel.component);
    if (freqs.empty()) {
        return reuseChartId >= 0 ? reuseChartId : -1;
    }
    const auto series = _model->responseSeries(sel.subcaseId, sel.resultType,
        sel.gridId, sel.component, freqs.front(), freqs.back());
    if (!series.has_value() || series->frequencies.empty()) {
        return reuseChartId >= 0 ? reuseChartId : -1;
    }

    const int chartId = reuseChartId >= 0 ? reuseChartId : controller->addChart(pageId);
    //落型按显示相位（复用窗口先清空后须复位类型——上一批可能为柱状/极坐标；
    //kChartType 宏清注释，此刻尚无注释，安全）
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kChartType,
        _commonOpts.displayPhase ? 2 : 0);

    QVector<double> xData;
    xData.reserve(static_cast<int>(series->frequencies.size()));
    for (double freqValue : series->frequencies) {
        xData << freqValue;
    }
    QVector<double> magData;
    QVector<double> phaseData;
    magData.reserve(xData.size());
    phaseData.reserve(xData.size());
    for (const auto& value : series->total) {
        magData << std::abs(value);
        phaseData << ModalContributionModel::phaseDegrees(value);
    }

    const QString gridText = QString::number(sel.gridId);
    //分量 pch 原名（面板格式恒空串占位；来源五元组一致口径——模态 2026-11-16
    //裁定④同构，不走显示名映射）
    const QString compName = QString::fromStdString(sel.component);
    //曲线名（2026-11-24 需求大图裁定 "Node N - Response @ N"，原 "Node N/Panels
    //- Response @ N" 作废；ID 口径不走响应点名称映射——模态 2026-11-16 裁定同款）
    const QString curveName = tr("Node %1 - Response @ %2").arg(gridText, gridText);

    if (_commonOpts.displayPhase) {
        //Phase+Magnitude 双面板复数图（上面板幅值/下面板相位，X 共用）
        const int curveId = controller->addComplexCurve(chartId, curveName);
        applyNvhLineCurveDecor(controller, curveId, curveName);   //图例钉曲线名+线宽 2
        controller->setComplexSeriesData(curveId, xData, magData, phaseData);
        controller->setComplexSeriesSource(curveId, _filePathEdit->text(),
            QStringLiteral("Subcase %1").arg(sel.subcaseId),
            QString::fromStdString(sel.resultType),
            QStringLiteral("Node %1").arg(sel.gridId),
            compName, compName, 0);
    } else {
        //单幅值 XY 曲线（spec：显示相位关闭时）
        const int curveId = controller->addCurve(chartId, curveName);
        applyNvhLineCurveDecor(controller, curveId, curveName);   //图例钉曲线名+线宽 2
        controller->setSeriesData(curveId, xData, magData);
        controller->setSeriesSource(curveId, _filePathEdit->text(),
            QStringLiteral("Subcase %1").arg(sel.subcaseId),
            QString::fromStdString(sel.resultType),
            QStringLiteral("Node %1").arg(sel.gridId), compName);
    }

    //轴标题/刻度随显示选项
    const auto children = controller->document()->childNodeIds(chartId);
    for (int childId : children) {
        const auto type = controller->document()->nodeType(childId);
        if (type == PostCurve::CurveNodeType::XAxis) {
            //X 轴形态（模态 2026-11-16 裁定③④同构）：自动档（kTickCount=0 走
            //引擎内自动档）+ 定点 2 位小数 + 标题 "Frequency"（去 (Hz) 后缀）
            controller->setNodeProperty(childId, PostCurve::CurveProp::kTitle, tr("Frequency"));
            controller->setNodeProperty(childId, PostCurve::CurveProp::kTickCount, 0.0);
            controller->setNodeProperty(childId, PostCurve::CurveProp::kLabelFormat, 2);
            controller->setNodeProperty(childId, PostCurve::CurveProp::kPrecision, 2);
        } else if (type == PostCurve::CurveNodeType::YAxis) {
            controller->setNodeProperty(childId, PostCurve::CurveProp::kTitle, responseAxisTitle());
            controller->setNodeProperty(childId, PostCurve::CurveProp::kScaleMode, _ctxScale[NVHCtx_Load].axisScaleMode());
            controller->setNodeProperty(childId, PostCurve::CurveProp::kDbRef, _ctxScale[NVHCtx_Load].axisDbRef());
            //语境计权（design D12 裁定①）：面板产出链读当语境副本（模态读公
            //共行——外壳不同通道不同源）
            controller->setNodeProperty(childId, PostCurve::CurveProp::kWeightMode, _ctxWeighting[NVHCtx_Load].axisWeightMode());
            //Y 对数档每十倍刻度数 1（模态 2026-11-16 裁定②同构；全局默认 5 不动，
            //极坐标/柱状图 D25 口径不受扰）
            controller->setNodeProperty(childId, PostCurve::CurveProp::kDecadeTickCount, 1);
        } else if (type == PostCurve::CurveNodeType::YAxis2) {
            //Phase 轴钉线性、不计权（2026-11-27，三壳同修）：Phase 副轴由类型切换的
            //骨架协调补建，刻度档/计权抄的是幅值轴切换瞬间的值——复用自 2D 线图
            //（对数档）的窗口会把角度当对数画（数字/网格叠成一团）；相位是角度，
            //不随幅值档位取对数
            controller->setNodeProperty(childId, PostCurve::CurveProp::kScaleMode, 0);
            controller->setNodeProperty(childId, PostCurve::CurveProp::kWeightMode, 0);
        }
    }

    //图表头四行直排（行 2 Response 行加粗——模态 2026-11-18 统一口径同构：前导
    //空行版本把 Subcase 顶到物理行 2 吃加粗强调=图间加粗行漂移根因）。行 1=
    //Subcase 全句（subcaseHeaderLine，无条件——2026-11-24 需求大图裁定，原
    //"仅 MODAL DISPLACEMENT 写系统行"条件分支作废）；行 3="Node <ID> Participation"
    //（ID 令牌按响应点名称替换，pointHeaderToken）；行 4=文件路径
    const QString headerText = QStringLiteral("%1\nResponse @ %2 (Panels)"
        "\nNode %3 Participation\n%4")
        .arg(subcaseHeaderLine(sel.subcaseId), pointHeaderToken(sel),
            pointHeaderToken(sel), _filePathEdit->text());
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderText, headerText);
    //行 3/4 显式三级字体（模态 fix 6.1 同通道收口：响应曲线与其余产出图同一
    //QFont() 判据坑，修法同柱状图）
    QFont headerL3Font = QApplication::font();
    headerL3Font.setPointSizeF(qBound(7.0, headerL3Font.pointSizeF() - 1.0, 12.0));
    //行 1 一级字体显式钉应用默认字体（非粗体）：NVH 产出图行 1 应常规，堵
    //通用建图/复用链残留的 headerDefaultFont 28px 粗体一级字体（行 3/4 显式
    //三级字体 fix 6.1 同通道收口；2026-11-23 表头行 1 加粗残留修复）
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderFont,
        QApplication::font());
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderFont3, headerL3Font);
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderVisible, true);
    //需求02表头形态：居中 + 第 2 行强调（kHeaderAlign 0=居中，与柱状图已验收
    //口径同族；kHeaderEmphLine 1=行 2 Response 行加粗放大）
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderAlign, 0);
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderEmphLine, 1);
    //图表节点名不下发（2026-11-26 裁定，撤 2026-11-24"节点名=行 1"）：工程树图表
    //节点/卡片标题用引擎缺省名——XY 图 "XY Plot"、柱状 "Bar Plot"、极坐标
    //"Polar Plot"，图表类型切换时引擎随类型改名、用户改过名不动
    return chartId;
}

//§3.4 2D线图（模态同构；面板口径）：Response 蓝实线 + 面板贡献量频率曲线族
//（RSS 排序前 N，键=面板名）+ Others 红虚线 + Ranked By 独立粉框
//标签。零线由引擎绘制（mCurveChartView::addZeroCrossLines，2026-11-25 门控
//放宽到 dB 档=0 dB 横线），产出链不再补 Baseline（原 11-23 第二批 #7 的
//"横向 Baseline 钉 0 dB"变通撤销，工程树无 Datum 节点）。Response 入 2D=2026-11-23
//对照商软第二批 #4 用户裁定（推翻模态 11-17
//第六批①"贡献族只产贡献族"在面板 2D 的同构；响应曲线产出链不变）。曲线族命名
//spec 两串（chart2DTitleLine）；曲线名=面板名（无 EIGEN 表，无 "Mode N : freq Hz"
//段——面板口径差异点）；Y 轴随显示选项（NVHCtx_Show2D 语境档，面板起步 dB20
//——2026-11-24 裁定按需求大图 05「默认选项」，原起步 Log 作废）
int mPostPanelContributionPanel::produce2DLineChart(int pageId, int reuseChartId)
{
    auto* controller = PostCurve::mCurveDocController::getInstance();
    const PointSelection sel = currentSelection();
    const bool projected = _complexCombo->currentIndex() == 0;   //投影绝对值 / 幅值-相位

    const auto fileFreqs = _model->frequencies(sel.subcaseId, sel.resultType,
        sel.gridId, sel.component);
    if (fileFreqs.empty()) {
        return reuseChartId >= 0 ? reuseChartId : -1;
    }
    //频率范围（页签输入；非法/空缺回退文件全范围）
    double fMin = fileFreqs.front();
    double fMax = fileFreqs.back();
    const double startInput = _freqStartEdit->text().toDouble();
    const double endInput = _freqEndEdit->text().toDouble();
    if (startInput < endInput) {
        fMin = startInput;
        fMax = endInput;
    }

    const auto series = _model->responseSeries(sel.subcaseId, sel.resultType,
        sel.gridId, sel.component, fMin, fMax);
    if (!series.has_value() || series->frequencies.empty()) {
        return reuseChartId >= 0 ? reuseChartId : -1;
    }
    //RSS 排序（共享模板 QString 实例化，design D6：x=投影档带符号投影/幅值档
    //|复数|，RSS=sqrt(Σx²) 降序平手键升序——模态 rssRanking 同式）
    const auto ranking = contributionRssRanking(series.value(), projected);
    if (ranking.empty()) {
        return reuseChartId >= 0 ? reuseChartId : -1;
    }
    const int topN = clampTopN(_topNCombo->currentIndex() + 1,
        static_cast<int>(ranking.size()));

    //逐面板量值（投影绝对值=|proj|；幅值=|mode|——复数分量选项集 spec）
    auto metricValue = [projected](const std::complex<double>& total,
        const std::complex<double>& mode) -> double
    {
        return projected
            ? std::abs(contributionProjectedValue(total, mode))
            : std::abs(mode);
    };

    const int chartId = reuseChartId >= 0 ? reuseChartId : controller->addChart(pageId);
    if (reuseChartId >= 0) {
        //复用窗口复位 XY 类型（clearChartContent 只删子树不清节点属性——上一批
        //可能为柱状/极坐标；响应曲线"复用先复位类型"同款道理）
        controller->setNodeProperty(chartId, PostCurve::CurveProp::kChartType, 0);
    }
    QVector<double> xData;
    xData.reserve(static_cast<int>(series->frequencies.size()));
    for (double freqValue : series->frequencies) {
        xData << freqValue;
    }
    const auto wheel = PostCurve::curveDefaultColorWheel();

    //Response 蓝实线（2026-11-23 对照商软第二批 #4 用户裁定入 2D；图例序 Response
    //居首=柱状/极坐标/叠加图 2026-11-12 裁定同款；值=|总响应| 逐点，与叠加图
    //总响应曲线同口径）
    {
        QVector<double> yData;
        yData.reserve(xData.size());
        for (const auto& value : series->total) {
            yData << std::abs(value);
        }
        const int curveId = controller->addCurve(chartId, tr("Response"));
        applyNvhLineCurveDecor(controller, curveId, tr("Response"));   //图例钉名+线宽 2
        controller->setSeriesData(curveId, xData, yData);
        controller->setSeriesSource(curveId, _filePathEdit->text(),
            QStringLiteral("Subcase %1").arg(sel.subcaseId),
            QString::fromStdString(sel.resultType),
            QStringLiteral("Node %1").arg(sel.gridId),
            QString::fromStdString(sel.component));
        controller->setNodeProperty(curveId, PostCurve::CurveProp::kColor,
            QColor(0, 0, 255));
    }

    //面板曲线族（RSS 降序前 N；曲线名=面板名——无 EIGEN 表无 Mode/freq 段）
    QSet<QString> topPanels;
    int colorIdx = 0;
    int rank = 0;
    for (const auto& pair : ranking) {
        if (rank++ >= topN) {
            break;
        }
        topPanels.insert(pair.first);
        const auto& values = series->modes.at(pair.first);
        QVector<double> yData;
        yData.reserve(xData.size());
        for (std::size_t i = 0; i < series->frequencies.size(); ++i) {
            yData << metricValue(series->total[i], values[i]);
        }
        const int curveId = controller->addCurve(chartId, pair.first);
        applyNvhLineCurveDecor(controller, curveId, pair.first);   //图例钉面板名+线宽 2
        controller->setSeriesData(curveId, xData, yData);
        controller->setSeriesSource(curveId, _filePathEdit->text(),
            QStringLiteral("Subcase %1").arg(sel.subcaseId),
            QString::fromStdString(sel.resultType),
            QStringLiteral("Node %1").arg(sel.gridId),
            QString::fromStdString(sel.component));
        controller->setNodeProperty(curveId, PostCurve::CurveProp::kColor,
            wheel[colorIdx++ % wheel.size()]);
    }

    //Others 红虚线（未入选面板量值逐点和，模态 §3.4 同式——注意与柱状 Others
    //残差式分档不同，2D 两档均逐点和）
    {
        QVector<double> yData(xData.size(), 0.0);
        for (const auto& entry : series->modes) {
            if (topPanels.contains(entry.first)) {
                continue;
            }
            const auto& values = entry.second;
            for (std::size_t i = 0; i < series->frequencies.size(); ++i) {
                yData[static_cast<int>(i)] += metricValue(series->total[i], values[i]);
            }
        }
        const int curveId = controller->addCurve(chartId, tr("Others"));
        applyNvhLineCurveDecor(controller, curveId, tr("Others"));   //图例钉名+线宽 2
        controller->setSeriesData(curveId, xData, yData);
        controller->setNodeProperty(curveId, PostCurve::CurveProp::kColor, QColor(255, 0, 0));
        controller->setNodeProperty(curveId, PostCurve::CurveProp::kLineStyle, 1);   //虚线
    }

    //轴标题/刻度（X=频率 Hz；Y=参与量随显示选项——NVHCtx_Show2D 语境档）
    const auto children = controller->document()->childNodeIds(chartId);
    for (int childId : children) {
        const auto type = controller->document()->nodeType(childId);
        if (type == PostCurve::CurveNodeType::XAxis) {
            //X 轴形态（模态 2026-11-16 裁定③④定点 2 位 + "Frequency" 维持）。
            //主刻度=自动稀疏档（2026-11-23 对照商软第二批 #5 用户裁定：面板 2D
            //频率轴不走模态 11-17 第六批③列表标注法——300 频点全列表=底部黑带；
            //模态壳少点图保留③不动；复用窗口可能残留上一版 tickGenMode 2/
            //tickValues，显式复位）
            controller->setNodeProperty(childId, PostCurve::CurveProp::kTitle, tr("Frequency"));
            controller->setNodeProperty(childId, PostCurve::CurveProp::kTickGenMode, 0);
            controller->setNodeProperty(childId, PostCurve::CurveProp::kTickValues,
                QVariant::fromValue(QVector<double>()));
            controller->setNodeProperty(childId, PostCurve::CurveProp::kLabelFormat, 2);
            controller->setNodeProperty(childId, PostCurve::CurveProp::kPrecision, 2);
        } else if (type == PostCurve::CurveNodeType::YAxis) {
            controller->setNodeProperty(childId, PostCurve::CurveProp::kTitle, participationAxisTitle(NVHCtx_Show2D));
            controller->setNodeProperty(childId, PostCurve::CurveProp::kScaleMode, _ctxScale[NVHCtx_Show2D].axisScaleMode());
            controller->setNodeProperty(childId, PostCurve::CurveProp::kDbRef, _ctxScale[NVHCtx_Show2D].axisDbRef());
            //语境计权（design D12 裁定①）：面板产出链读当语境副本
            controller->setNodeProperty(childId, PostCurve::CurveProp::kWeightMode, _ctxWeighting[NVHCtx_Show2D].axisWeightMode());
            //Y 对数档每十倍刻度数 1（模态 2026-11-16 裁定②同构；全局默认 5 不动）
            controller->setNodeProperty(childId, PostCurve::CurveProp::kDecadeTickCount, 1);
        } else if (type == PostCurve::CurveNodeType::Legend) {
            //图例白底不透明（2026-11-26 裁定，模态 2D 同批：引擎缺省底色半透明
            //白 alpha 200，曲线从图例底下透出，原型白底实心；色相取引擎缺省值
            //只提不透明度，边框沿用引擎缺省墨色不另钉）
            QColor legendBg = PostCurve::CurveLegendData().bgColor;
            legendBg.setAlpha(255);
            controller->setNodeProperty(childId, PostCurve::CurveProp::kBgColor, legendBg);
        }
    }

    //零线：引擎 addZeroCrossLines 按 Y 刻度档自动绘制（dB 档=0 dB 横线，Linear
    //档=十字），产出链不再补 Baseline——原 2026-11-23 对照商软第二批 #7 的
    //"横向 Baseline 钉 0 dB"变通随 2026-11-25 引擎门控放宽撤销（需求大图：
    //2D 工程树无 Datum 节点）

    //Ranked By 粉框标签（视图类注释；边框色随档位——投影档品红(255,0,255)/
    //幅值档青(0,255,255)，模态 2026-11-17 第六批 C3 裁定同构）
    const int noteId = controller->addAnnotation(chartId);
    controller->setNodeProperty(noteId, PostCurve::CurveProp::kText,
        tr("Ranked By - %1").arg(sortMetricEnglishName(true)));
    controller->setNodeProperty(noteId, PostCurve::CurveProp::kAttachMode, 1);
    controller->setNodeProperty(noteId, PostCurve::CurveProp::kBorderMode, 1);
    controller->setNodeProperty(noteId, PostCurve::CurveProp::kBorderColor,
        projected ? QColor(255, 0, 255) : QColor(0, 255, 255));
    controller->setNodeProperty(noteId, PostCurve::CurveProp::kAutoPos, true);
    controller->setNodeProperty(noteId, PostCurve::CurveProp::kAutoAnchor, 4);

    //图表头四行（2026-11-24 需求大图裁定：行 1=Subcase 全句 subcaseHeaderLine、
    //行 2=标题行 chart2DTitleLine（含 "(Panels)" 尾注，Ranked By 只在图内粉框）、
    //行 3="Node <ID> Participation"；响应点名称框非空时行内 ID 令牌以名称替换，
    //pointHeaderToken）
    const QString pointTok = pointHeaderToken(sel);
    const QString titleLine = chart2DTitleLine(projected, pointTok);
    const QString headerText = QStringLiteral("%1\n%2"
        "\nNode %3 Participation\n%4")
        .arg(subcaseHeaderLine(sel.subcaseId), titleLine, pointTok,
            _filePathEdit->text());
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderText, headerText);
    //行 3/4 显式三级字体（模态 fix 6.1 同通道收口，修法同响应曲线）
    QFont headerL3Font = QApplication::font();
    headerL3Font.setPointSizeF(qBound(7.0, headerL3Font.pointSizeF() - 1.0, 12.0));
    //行 1 一级字体显式钉应用默认字体（非粗体）：NVH 产出图行 1 应常规，堵
    //通用建图/复用链残留的 headerDefaultFont 28px 粗体一级字体（行 3/4 显式
    //三级字体 fix 6.1 同通道收口；2026-11-23 表头行 1 加粗残留修复）
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderFont,
        QApplication::font());
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderFont3, headerL3Font);
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderVisible, true);
    //表头形态：居中 + 第 2 行强调（kHeaderAlign 0=居中，kHeaderEmphLine 1=行 2
    //加粗放大——模态 2026-11-11 晚裁定恢复原型居中形态同构）
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderAlign, 0);
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderEmphLine, 1);
    return chartId;
}

//§3.5/3.6 柱状图（模态同构；面板口径）：单柱曲线 N+2 柱（Response+前 N 面板
//+Others；引擎口径一侧一曲线多柱，类目签挂曲线 setSeriesTickLabels）+ 投影
//组合附加物（4 条 Datum 树节点+Note 贡献列表粉框注释；In-Phase 走 Datum1
//标签通道 kLabelPos 7——模态 2026-11-17 第六批②A 裁定同构）。缩放双态
//(design D4/D5)：投影态档集 {Linear,%Plot}——%Plot=数据级归一化（y=贡献/总
//响应×100，响应恒 100，轴 Linear——design D6）；幅值态档集 {Linear,Log,dB10,
//dB20}——走轴刻度档下发（kScaleMode/kDbRef/kWeightMode 照响应曲线现成模式），
//%Plot 仅投影态可达。Note 行无频率段（无 EIGEN 模态表——面板口径差异点）；
//成柱集记录+第 4 钮启用（D2）
int mPostPanelContributionPanel::produceBarChart(int pageId, int reuseChartId)
{
    auto* controller = PostCurve::mCurveDocController::getInstance();
    const PointSelection sel = currentSelection();
    const bool projected = _complexCombo->currentIndex() == 0;   //投影 / 幅值
    //有效档（design D5 拆双态）：percentPlot 判定改「当档==%Plot」——仅投影态
    //可达（档集随复数分量两态 D4；构造初始 %Plot/切分量重置规则/对话框两态
    //使能集三道保证存量档恒域内）；幅值态 Log/dB 档走轴刻度下发非数据折算
    const int barScale = _ctxScale[NVHCtx_ShowBar].scale;
    const bool percentPlot = barScale == NVHScale_PercentPlot;

    const auto freqs = _model->frequencies(sel.subcaseId, sel.resultType,
        sel.gridId, sel.component);
    if (freqs.empty()) {
        return -1;
    }
    const double targetFreq = nearestFrequency(freqs,
        _freqEdit->text().toDouble());   //PostWindow 自由函数（共享模板头）
    const auto point = _model->pointData(sel.subcaseId, sel.resultType,
        sel.gridId, sel.component, targetFreq);
    if (!point.has_value()) {
        return -1;
    }
    //排序按当档口径（降序平手键升序，共享模板 QString 实例化）；柱值带符号
    //投影——含负值柱（spec 投影档带负贡献场景）
    const auto ranking = contributionRankAtPoint(point->totalResponse,
        point->panelContributions, projected);
    if (ranking.empty()) {
        return -1;
    }
    const int topN = clampTopN(_topNCombo->currentIndex() + 1,
        static_cast<int>(ranking.size()));

    //量值口径（投影=带符号投影；幅值=面板幅值）
    auto metricOf = [projected](const std::complex<double>& total,
        const std::complex<double>& mode) -> double
    {
        return projected
            ? contributionProjectedValue(total, mode)
            : std::abs(mode);
    };
    const double totalAbs = std::abs(point->totalResponse);
    //%Plot=贡献/总响应×100（design D6：与 Note 占比段同分母；响应恒 100%；
    //总响应 0 防除零回退原值——percentPlotValue 单源）
    auto valueOf = [percentPlot, totalAbs](double raw) -> double
    {
        return percentPlot ? percentPlotValue(raw, totalAbs) : raw;
    };
    const double responseValue = valueOf(totalAbs);

    const int chartId = reuseChartId >= 0 ? reuseChartId : controller->addChart(pageId);
    //落型柱状（kChartType 宏清注释——须在基准线/注释创建之前，spec 顺序语义）
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kChartType, 1);

    //标题行（表头行 2 单源，chartBarTitleLine；"(Panels)" 尾注=需求大图锚点
    //"Projected Participation @ 8001 (Frequency = 48Hz) (Panels)"，频率整数去尾零
    //——2026-11-24 裁定）；柱曲线名固定 "Curve 1"（2026-11-24 裁定按新样张——引擎
    //缺省名按全文档计数器递增，非恒 Curve 1）；图表节点名不下发（2026-11-26 裁定，
    //引擎缺省名 "Bar Plot"）
    const QString titleLine = chartBarTitleLine(projected, pointHeaderToken(sel),
        targetFreq);
    const QString barCurveName = QStringLiteral("Curve 1");

    //单柱曲线（类目 Response+前 N 面板+Others；x=0 基索引约定，类目签挂曲线）
    const int curveId = controller->addBarCurve(chartId, barCurveName);
    applyNvhCurveLegend(controller, curveId, barCurveName);   //图例钉名（柱即数据形态，不设线宽）
    QStringList tickLabels;
    QVector<double> xData;
    QVector<double> yData;
    tickLabels << tr("Response");
    xData << 0.0;
    yData << responseValue;
    QSet<QString> topPanels;
    int rank = 0;
    for (const auto& pair : ranking) {
        if (rank++ >= topN) {
            break;
        }
        topPanels.insert(pair.first);
        tickLabels << pair.first;
        xData << static_cast<double>(xData.size());
        yData << valueOf(metricOf(point->totalResponse,
            point->panelContributions.at(pair.first)));
    }
    //Others 聚合分档（模态 2026-11-18 裁定同式，barOthersValue 单源）：幅值=
    //残差复向量 |total − Σ前 N 原始复数|（商软样张逐字命中锚）；投影=其余面板
    //带符号投影直和（%Plot 档"面板+Others 投影占比求和恰 100"恒等式依赖）
    const double othersValue = barOthersValue(projected, point->totalResponse,
        point->panelContributions, topPanels);
    tickLabels << tr("Others");
    xData << static_cast<double>(xData.size());
    yData << valueOf(othersValue);

    controller->setSeriesData(curveId, xData, yData);
    controller->setSeriesTickLabels(curveId, tickLabels);
    controller->setSeriesSource(curveId, _filePathEdit->text(),
        QStringLiteral("Subcase %1").arg(sel.subcaseId),
        QString::fromStdString(sel.resultType),
        QStringLiteral("Node %1").arg(sel.gridId),
        QString::fromStdString(sel.component));

    //Y 自动域（design D2，模态 2026-11-17 裁定商软口径同款；调参件复用模态导出
    //静态 barYAutoDomain——design D6 勿复制实现）：柱值全域恰域 + 固定步长
    //主刻度，Datum 线位与域边重合的视觉基准（域下发仅投影两档+幅值 Linear 档
    //消费——design D5 分叉，Log/dB 档交引擎自动缩放不用此域；幅值档零基线）
    const auto yDomain = ModalContributionModel::barYAutoDomain(yData, projected);

    //轴标题/刻度（X="Contributors"，spec；Y=参与量随显示选项——NVHCtx_ShowBar
    //语境档）
    const auto children = controller->document()->childNodeIds(chartId);
    for (int childId : children) {
        const auto type = controller->document()->nodeType(childId);
        if (type == PostCurve::CurveNodeType::XAxis) {
            controller->setNodeProperty(childId, PostCurve::CurveProp::kTitle, tr("Contributors"));
            //类目标签斜排约 30°（kCategoryLabelAlign 3；模态需求 05 X 轴形态
            //D10 同构。渲染端 applyAxis 下轴消费该档，其余图表/轴自动回退水平）
            controller->setNodeProperty(childId, PostCurve::CurveProp::kCategoryLabelAlign, 3);
        } else if (type == PostCurve::CurveNodeType::YAxis) {
            //轴标题按档（design D5）：%Plot="% Participation"，其余经
            //participationAxisTitle() 出 "Participation (Scale=…)"（Linear/
            //Log/dB 按语境档+公共行计权——后缀由 NVHContextScale::axisScaleSuffix
            //统一供给）
            controller->setNodeProperty(childId, PostCurve::CurveProp::kTitle,
                participationAxisTitle(NVHCtx_ShowBar));
            //缩放三行按档下发（design D5 幅值档照响应曲线现成模式）：%Plot/
            //Linear 经 axisScaleMode() 落 0（数据级换算档轴恒 Linear，投影态
            //语义不变）；Log/dB10/dB20 落 1/3/2，kDbRef 按当次档取值
            controller->setNodeProperty(childId, PostCurve::CurveProp::kScaleMode,
                _ctxScale[NVHCtx_ShowBar].axisScaleMode());
            controller->setNodeProperty(childId, PostCurve::CurveProp::kDbRef,
                _ctxScale[NVHCtx_ShowBar].axisDbRef());
            controller->setNodeProperty(childId, PostCurve::CurveProp::kWeightMode,
                _ctxWeighting[NVHCtx_ShowBar].axisWeightMode());
            if (barScale == NVHScale_Log || barScale == NVHScale_dB10
                || barScale == NVHScale_dB20) {
                //幅值 Log/dB 档（design D5 新行为）：Y 域交引擎自动缩放——
                //barYAutoDomain 数据级线性域对数/dB 轴语义不成立（min=0 对数
                //无定义）；复用窗口清内容不清节点属性，kAutoScale 显式回真压掉
                //投影档残留钉域（kMin/kMax/kTickGenMode/kMajorStep 残值在
                //autoscale 下被引擎忽略）
                controller->setNodeProperty(childId, PostCurve::CurveProp::kAutoScale, true);
            } else {
                //投影两档+幅值 Linear 档（现状维持）：Y 自动域下发（design D2）：
                //轴自动缩放关、域恰为 barYAutoDomain 结果、主刻度固定步长
                //（tickGenMode 1）——Datum 域边线与刻度端点重合
                controller->setNodeProperty(childId, PostCurve::CurveProp::kAutoScale, false);
                controller->setNodeProperty(childId, PostCurve::CurveProp::kMin, yDomain.min);
                controller->setNodeProperty(childId, PostCurve::CurveProp::kMax, yDomain.max);
                controller->setNodeProperty(childId, PostCurve::CurveProp::kTickGenMode, 1);
                controller->setNodeProperty(childId, PostCurve::CurveProp::kMajorStep, yDomain.step);
            }
        } else if (type == PostCurve::CurveNodeType::Legend) {
            //模态需求 05 权威图同构：柱状图绘图区无图例（树节点保留；2026-11-11
            //用户裁定同款）
            controller->setNodeProperty(childId, PostCurve::CurveProp::kVisible, false);
        }
    }

    //—— Datum 基准线（投影专属，spec「Datum 仅投影态」；幅值态 barDatumSpecs
    //返空集不生成——商软幅值档同样无基准线，模态图二实锤同构）——
    //4 条 Datum（Datum 1~4 自顶向下）：1/2=域顶红/灰、3/4=域底蓝/灰（Position
    //绑域边随域缩放联动）；仅 Datum1/3 带标签（In-Phase/Out-of-Phase，需求批注
    //"定位到基准线下方"→ kLabelPos 7=Lower Center——模态 2026-11-17 第六批②A
    //裁定同构），中间两条无标签
    for (const auto& datum : barDatumSpecs(projected, yDomain.min, yDomain.max)) {
        const int baseId = controller->addBaseline(chartId);
        //标签逐条显式下发：引擎新建基准线的标签初值=节点名（"Datum 2/4"），
        //不下发则中间两条恒显灰字（2026-11-26 回归图核对②修复，模态同构；引擎
        //空标签不画）
        controller->setNodeProperty(baseId, PostCurve::CurveProp::kLabel,
            tr(datum.label));
        if (datum.label[0] != '\0') {
            controller->setNodeProperty(baseId, PostCurve::CurveProp::kLabelPos, 7);
        }
        controller->setNodeProperty(baseId, PostCurve::CurveProp::kOrientation, 0);   //横向
        controller->setNodeProperty(baseId, PostCurve::CurveProp::kValue, datum.value);
        controller->setNodeProperty(baseId, PostCurve::CurveProp::kColor, datum.color);
        controller->setNodeProperty(baseId, PostCurve::CurveProp::kVisible, true);
    }

    //Note 贡献列表注释（粉框，两组合生成——模态 2026-11-18 勘误同构：商软幅值
    //档带同款粉框，2026-11-11"幅值组合无"裁定仅 Note 部分作废；Datum 维持投影
    //专属见上）。行 "<±值> : <名称>[ : [<±占比%>]]"——值列=与柱同源显示口径
    //（%Plot=归一化百分比/Linear=原始值，valueOf 同源）；占比段带符号仅 %Plot
    //两位小数；面板行无频率段（无 EIGEN 表——面板口径差异点，模态行含模态频率
    //段）；Response/Others 同无频率段；末行 Ranked By 英文名（幅值档经既有映射
    //出 "Ranked By - Magnitude"，模态图二逐字同构）
    //（旧 In-Phase 独立注解不移植——模态 2026-11-17 第六批②A：In-Phase 改走
    //Datum1 标签通道 kLabelPos 7，见上方 Datum 段）
    {
        //名称列定宽（2026-11-24 需求大图裁定：面板名左对齐补空格到 12 字符宽、
        //第二列冒号对齐——样张 "Response    : ["/"Roof        : ["；仅 %Plot 态
        //有占比列时补宽）；占比列右对齐 6 字符宽（样张 "[26.95 %]"/"[ 3.61 %]"）
        auto nameCell = [percentPlot](const QString& name) -> QString
        {
            return percentPlot ? name.leftJustified(12) : name;
        };
        auto pctSeg = [percentPlot, totalAbs](double rawValue) -> QString
        {
            if (!percentPlot || totalAbs == 0.0) {
                return QString();
            }
            return QStringLiteral(" : [%1 %]")
                .arg(QString::number(rawValue / totalAbs * 100.0, 'f', 2)
                    .rightJustified(6));
        };
        QString noteText = QStringLiteral("%1 : %2%3")
            .arg(formatSci(valueOf(totalAbs)), nameCell(QStringLiteral("Response")),
                pctSeg(totalAbs));
        int noteRank = 0;
        for (const auto& pair : ranking) {
            if (noteRank++ >= topN) {
                break;
            }
            const double rawValue = metricOf(point->totalResponse,
                point->panelContributions.at(pair.first));
            noteText += QStringLiteral("\n%1 : %2%3")
                .arg(formatSci(valueOf(rawValue)), nameCell(pair.first),
                    pctSeg(rawValue));
        }
        noteText += QStringLiteral("\n%1 : %2%3")
            .arg(formatSci(valueOf(othersValue)),
                nameCell(QStringLiteral("Others")), pctSeg(othersValue));
        noteText += QStringLiteral("\nRanked By - %1").arg(sortMetricEnglishName(false));
        const int noteId = controller->addAnnotation(chartId);
        controller->setNodeProperty(noteId, PostCurve::CurveProp::kText, noteText);
        //kAttachMode 1=视图类（0=曲线类会吸附最近柱顶画引出线——模态真机粉色
        //斜线误配同坑；响应图 Note 同参数既有先例）
        controller->setNodeProperty(noteId, PostCurve::CurveProp::kAttachMode, 1);
        controller->setNodeProperty(noteId, PostCurve::CurveProp::kBorderMode, 1);
        controller->setNodeProperty(noteId, PostCurve::CurveProp::kBorderColor, QColor(255, 0, 255));
        //Note 定位：显式数据坐标（x 右缘外半槽+全域中值，钳位兜底——autoPos
        //中心锚不钳画布系 D7 缺陷根因，模态同款显式 kPosX/kPosY，另见 PlotView
        //钳位修复）
        controller->setNodeProperty(noteId, PostCurve::CurveProp::kPosX, xData.last() + 0.5);
        controller->setNodeProperty(noteId, PostCurve::CurveProp::kPosY,
            (yDomain.min + yDomain.max) / 2.0);   //域中值（vMin/vMax 已由 yDomain 取代）
    }

    //图表头四行（2026-11-24 需求大图裁定：行 1=Subcase 全句 "Panel Participation
    //to Fluid Grid (Global)"、行 2=标题行 titleLine、行 3="Node <ID> Participation"
    //（ID 令牌按响应点名称替换，pointHeaderToken）、行 4=文件路径）。对齐=居中+
    //第 2 行强调
    const QString pointTok = pointHeaderToken(sel);
    const QString headerText = QStringLiteral("%1\n%2"
        "\nNode %3 Participation\n%4")
        .arg(subcaseHeaderLine(sel.subcaseId), titleLine, pointTok,
            _filePathEdit->text());
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderText, headerText);
    //行 3/4（Node 行/文件路径）走三级字体：渲染层"未选"判据=chosen==QFont()，
    //而 QFont() 本身解析为应用默认字体——传应用字体与其相等仍被判"未选"按
    //一级-8pt 缩至不可读（模态 2026-11-11 真机插桩实锤同坑）。显式 8pt（≠默认
    //判据成立）+ 与行 1 同族，行 3/4 呈可读小字
    QFont headerL3Font = QApplication::font();
    headerL3Font.setPointSizeF(qBound(7.0, headerL3Font.pointSizeF() - 1.0, 12.0));
    //行 1 一级字体显式钉应用默认字体（非粗体）：NVH 产出图行 1 应常规，堵
    //通用建图/复用链残留的 headerDefaultFont 28px 粗体一级字体（行 3/4 显式
    //三级字体 fix 6.1 同通道收口；2026-11-23 表头行 1 加粗残留修复）
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderFont,
        QApplication::font());
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderFont3, headerL3Font);
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderVisible, true);
    //表头形态：居中 + 第 2 行强调（kHeaderAlign 0=居中，kHeaderEmphLine 1=第 2
    //行加粗放大——模态已验收形态同族）
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderAlign, 0);
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderEmphLine, 1);

    //D2：成柱成功路径记录成柱面板集并启用第 4 钮（点击选中成柱面板行；
    //loadFile 换文件时清空+禁用——slot_loadFile 级联处）
    _barChartBarPanels = topPanels;
    if (_selBarBtn != nullptr) {
        _selBarBtn->setEnabled(true);
    }
    return chartId;
}
//§3.7 极坐标图（模态 Linear 钳制版忠实移植，design 69 产出链钳制与对话框
//置灰口径一致——Log/dB 四档扩档属 tasks §5.4 批勿提前）：面板向量（θ=相位
//r=幅值）复数三壳曲线族（chartType=3，渲染走 mCurvePolarFrameItem/mCurve
//PolarSeriesItem 自管图元）。树/图例显示名=纯名字（Response/面板名/Others，
//2026-11-24 需求大图 04；原"<值> :<面板名>"面板同构口径撤销）；图例
//序=Response 居首（模态 2026-11-12 裁定同款）→排序面板→Others；Ranked By 入
//表头行 3。D27 语义照移植：画线向量恒=原始复向量自身相位（投影锁相在原型零
//存在）、投影档负投影整行剔除、两档零值行不占池；无补位行（模态 Mode 17 补位
//系 EIGEN 模态表专属语义——面板面板块行即全量，无"缺席模态"可补，面板口径
//差异点）
int mPostPanelContributionPanel::producePolarChart(int pageId, int reuseChartId)
{
    auto* controller = PostCurve::mCurveDocController::getInstance();
    const PointSelection sel = currentSelection();

    const auto freqs = _model->frequencies(sel.subcaseId, sel.resultType,
        sel.gridId, sel.component);
    if (freqs.empty()) {
        return -1;
    }
    const double targetFreq = nearestFrequency(freqs,
        _freqEdit->text().toDouble());   //PostWindow 自由函数（共享模板头）
    const auto point = _model->pointData(sel.subcaseId, sel.resultType,
        sel.gridId, sel.component, targetFreq);
    if (!point.has_value()) {
        return -1;
    }
    const bool projected = _complexCombo->currentIndex() == 0;
    const auto ranking = contributionRankAtPoint(point->totalResponse,
        point->panelContributions, projected);
    if (ranking.empty()) {
        return -1;
    }
    const int topN = clampTopN(_topNCombo->currentIndex() + 1,
        static_cast<int>(ranking.size()));

    //量值/向量口径（模态 D27 终审 2026-11-13 用户裁定照移植）：画线向量恒=
    //原始复向量自身相位——大图四图 PCA 无圆心直线拟合终审实证；组合只改排序/
    //入选判据/表头口径。metricVector（相位回装）自此仅余 Others 投影代数残差
    //口径使用
    const double totalAbs = std::abs(point->totalResponse);
    auto metricVector = [projected, totalAbs](const std::complex<double>& total,
        const std::complex<double>& mode) -> std::complex<double>
    {
        if (!projected) {
            return mode;
        }
        if (totalAbs == 0.0) {
            return std::complex<double>(0.0, 0.0);
        }
        return contributionProjectedValue(total, mode) * (total / totalAbs);
    };
    //曲线名=纯名字（Response/面板名/Others——2026-11-24 需求大图 04：极坐标
    //图例与工程树只显示名字；原"<值> :名"数值前缀撤销，模态壳自身产出不变）

    const int chartId = reuseChartId >= 0 ? reuseChartId : controller->addChart(pageId);
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kChartType, 3);

    //复数三壳曲线族（x=目标频率（D25 A/B/C 计权 weightGain 入参，四档扩档随
    //§5.4 接语境）/ ym=幅值 / yp=相位；极坐标渲染 §5 消费）
    auto addPolarCurve = [this, controller, chartId, targetFreq](const QString& name,
        const std::complex<double>& value) -> int
    {
        const int curveId = controller->addComplexCurve(chartId, name);
        QVector<double> xData(1, targetFreq);
        QVector<double> magData(1, std::abs(value));
        QVector<double> phaseData(1, ModalContributionModel::phaseDegrees(value));
        controller->setComplexSeriesData(curveId, xData, magData, phaseData);
        controller->setComplexSeriesSource(curveId, _filePathEdit->text(),
            QStringLiteral("Subcase %1").arg(currentSubcaseId()),
            resultTypeKey(_resultTypeCombo),   //来源五元组记 $ITEM 类型名（级联键）
            QStringLiteral("Node %1").arg(_pointIdCombo->currentText().toInt()),
            QString(), QString(), 0);   //componentA/B 空串（无分量段，控件已移除 2026-11-23）
        return curveId;
    };

    const auto wheel = PostCurve::curveDefaultColorWheel();
    int colorIdx = 0;

    //Response 先入列（模态 2026-11-12 裁定图例序 Response 居首同款；向量=总
    //响应原样，投影组合下同为 |total|）；名恰为 "Response"——视图侧链成员
    //判定 polarChainMemberName 据此判独立射线（名勿加前后缀）
    {
        const int curveId = addPolarCurve(QStringLiteral("Response"), point->totalResponse);
        controller->setNodeProperty(curveId, PostCurve::CurveProp::kColor,
            QColor(0, 0, 255));
        controller->setNodeProperty(curveId, PostCurve::CurveProp::kLineWidth, 2);
    }

    //排序面板向量族（链形态成员——曲线名=面板名，视图侧 applyPolarDecor 经
    //polarChainMemberName 判定：名恰为 Response/Others 才是独立射线）。D27
    //a1+c1 照移植：画线向量恒=原始复向量（组合不再改变画线几何）；投影档负
    //投影整行剔除不占名额；两档零值行不占池
    int shown = 0;
    for (const auto& pair : ranking) {
        if (shown >= topN) {
            break;
        }
        const std::complex<double>& rawPanel = point->panelContributions.at(pair.first);
        //入选值口径随组合（投影=|投影值|；幅值-相位=原始幅值）——仅作负值/
        //零值判据，不再进曲线名；画线向量恒原始（D27 a1 终审同款）
        const double projectedValue = contributionProjectedValue(
            point->totalResponse, rawPanel);
        if (projected && projectedValue < 0.0) {
            continue;
        }
        const double entryValue = projected
            ? std::fabs(projectedValue)
            : std::abs(rawPanel);
        //零值行不占池（模态 2026-11-16 用户裁定同款；面板面板块行即全量，零值=
        //该面板该频点真实零贡献，无"读取端合成零"口径）
        if (entryValue == 0.0) {
            continue;
        }
        const int curveId = addPolarCurve(pair.first, rawPanel);
        controller->setNodeProperty(curveId, PostCurve::CurveProp::kColor,
            wheel[colorIdx++ % wheel.size()]);
        ++shown;
    }
    //无补位行（模态 Mode 17 零值补位系 EIGEN 模态表专属语义——面板面板块面板
    //行即全量无"缺席模态"，剔除后不足最高贡献量即按实际行数产出）

    //Others（模态 2026-11-16 原型钉死口径照移植，证据=模态需求袋
    //others-formula-probe.md）：幅值-相位=总响应减前 N 原始向量代数和的残差
    //复向量；投影=除最大投影面板外全部正投影行的投影向量代数和（topN 无关——
    //原型 top3/top10 双档同值实证）；画线向量=各行 metricVector 代数和（同向
    //Response 相位）；样式=蓝实线（模态 2026-11-16 原型 crop 双帧放大逐字实证
    //推翻红虚线裁定，用户当轮确认同款）
    {
        std::complex<double> othersValue(0.0, 0.0);
        if (projected) {
            //非主导正投影合计：排序池内跳过负投影行（整行剔除语义不变）后，
            //首行（最大投影面板）不计入，其余正投影行累加
            bool firstKept = true;
            for (const auto& pair : ranking) {
                const std::complex<double>& rawPanel =
                    point->panelContributions.at(pair.first);
                const double projectedValue = contributionProjectedValue(
                    point->totalResponse, rawPanel);
                if (projectedValue <= 0.0) {
                    continue;
                }
                if (firstKept) {
                    firstKept = false;
                    continue;
                }
                othersValue += metricVector(point->totalResponse, rawPanel);
            }
        } else {
            othersValue = point->totalResponse;
            int kept = 0;
            for (const auto& pair : ranking) {
                if (kept++ < topN) {
                    othersValue -= point->panelContributions.at(pair.first);
                }
            }
        }
        const int curveId = addPolarCurve(QStringLiteral("Others"), othersValue);
        controller->setNodeProperty(curveId, PostCurve::CurveProp::kColor,
            QColor(0, 0, 255));
        controller->setNodeProperty(curveId, PostCurve::CurveProp::kLineStyle, 0);
    }

    //轴形态（design D11+D12 落地，tasks §5.4 接档）：半径轴四档接档——kScale
    //Mode 语境下发（Linear/Log/dB10/dB20 落 0/1/3/2，不再硬编码 0）、kDbRef
    //当次档取值、kWeightMode 语境计权态（引擎闸：Linear/Log 强制 0、dB 档放
    //行）；Y1 标题随档后缀（participationAxisTitle 经 axisScaleSuffix）。刻度
    //按档分派：Linear 维持模态既验收形态（主刻度 6/minorCount 0）——引擎
    //useTickCount 判 tickCount>=2 需显式下发（切档补发/复用窗口残留 dB 档节点
    //时回 Linear 必须显式回写，否则判据失走 8 等分回退）；Log/dB 档不写
    //kTickCount/kMinorCount（引擎 m!=0 走每十倍环 decade 路径：默认 5 主环/11
    //次环——probe 最小改动清单第 5 项）；辐条 8 根（45° 步长，X1 tickCount）与
    //档无关恒写；图例钉图内右上角（模态 2026-11-12 用户裁定 position=2 同款）
    const auto children = controller->document()->childNodeIds(chartId);
    for (int childId : children) {
        const auto type = controller->document()->nodeType(childId);
        if (type == PostCurve::CurveNodeType::XAxis) {
            controller->setNodeProperty(childId, PostCurve::CurveProp::kTickCount, 8.0);
        } else if (type == PostCurve::CurveNodeType::YAxis) {
            controller->setNodeProperty(childId, PostCurve::CurveProp::kTitle,
                participationAxisTitle(NVHCtx_ShowPolar));
            controller->setNodeProperty(childId, PostCurve::CurveProp::kScaleMode,
                _ctxScale[NVHCtx_ShowPolar].axisScaleMode());
            controller->setNodeProperty(childId, PostCurve::CurveProp::kDbRef,
                _ctxScale[NVHCtx_ShowPolar].axisDbRef());
            controller->setNodeProperty(childId, PostCurve::CurveProp::kWeightMode,
                _ctxWeighting[NVHCtx_ShowPolar].axisWeightMode());
            if (_ctxScale[NVHCtx_ShowPolar].scale == NVHScale_Linear) {
                controller->setNodeProperty(childId, PostCurve::CurveProp::kTickCount, 6.0);
                controller->setNodeProperty(childId, PostCurve::CurveProp::kMinorCount, 0);
            }
        } else if (type == PostCurve::CurveNodeType::Legend) {
            controller->setNodeProperty(childId, PostCurve::CurveProp::kAutoPosition, false);
            controller->setNodeProperty(childId, PostCurve::CurveProp::kPosition, 2);
        }
    }

    //图表头四行（2026-11-24 需求大图裁定：行 1=Subcase 全句 "Panel Participation
    //to Fluid Grid (Global)"、行 2=标题行 chartPolarTitleLine（频率去尾零——模态
    //"417 Hz" 整数形态同款）、行 3="Node <ID> Participation, Ranked By - <metric>"
    //（原图逗号分隔；ID 令牌按响应点名称替换，pointHeaderToken）、行 4=文件
    //路径）。Ranked By 随真实排序口径（模态 2026-11-12 晚裁定同款：极坐标排序/
    //画线/图例全随复数分量组合框，排序依据组合框不参与极坐标排序——表头失配
    //实证同坑）
    const QString pointTok = pointHeaderToken(sel);
    const QString nodeLine = tr("Node %1 Participation, Ranked By - %2")
        .arg(pointTok, sortMetricEnglishText(false, projected));
    const QString titleLine = chartPolarTitleLine(pointTok, targetFreq);
    const QString headerText = QStringLiteral("%1\n%2\n%3\n%4")
        .arg(subcaseHeaderLine(sel.subcaseId), titleLine, nodeLine,
            _filePathEdit->text());
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderText, headerText);
    //行 3/4 显式三级字体（同柱状图口径：QFont() 解析为应用默认 9pt 与"未选"
    //判据恒真 → 缩至不可读；显式 8pt 判据成立呈可读小字）
    QFont headerL3Font = QApplication::font();
    headerL3Font.setPointSizeF(qBound(7.0, headerL3Font.pointSizeF() - 1.0, 12.0));
    //行 1 一级字体显式钉应用默认字体（非粗体）：NVH 产出图行 1 应常规，堵
    //通用建图/复用链残留的 headerDefaultFont 28px 粗体一级字体（行 3/4 显式
    //三级字体 fix 6.1 同通道收口；2026-11-23 表头行 1 加粗残留修复）
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderFont,
        QApplication::font());
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderFont3, headerL3Font);
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderVisible, true);
    //表头形态：居中 + 第 2 行强调（kHeaderAlign 0=居中，kHeaderEmphLine 1=第 2
    //行加粗放大；与柱状图已验收形态同族）
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderAlign, 0);
    controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderEmphLine, 1);
    return chartId;
}

//§4 特定频率红线三联动漏斗（模态同构；spec：任一路变化，输入框/滑条/红线
//一致更新，跨**频域**产出视口同频状态——2026-11-19 裁定收窄，柱状/极坐标不
//下发；2026-11-23 用户裁定「2D 图不画红线」，联动集合只收响应曲线）：最近
//频率点归一 → 三路状态回写 → 红线下发累计联动集合。图表内容不
//随频率重绘（模态 2026-11-11 用户需求澄清同款：辅助图内容随下一次"显示"按
//当期频率再产出）
void mPostPanelContributionPanel::applyFrequencyState(double freq)
{
    if (_model == nullptr || !_model->isLoaded()) {
        return;
    }
    const PointSelection sel = currentSelection();
    if (!sel.valid()) {
        return;
    }
    const auto freqs = _model->frequencies(sel.subcaseId, sel.resultType,
        sel.gridId, sel.component);
    if (freqs.empty()) {
        return;
    }
    //最近频率点归一（spec 四舍五入规则；画布点选已在视图侧吸附数据点，二次
    //归一幂等）
    const double target = nearestFrequency(freqs, freq);

    //三路回写①②：输入框/滑条（信号阻塞防回环）
    {
        const QSignalBlocker blockerEdit(_freqEdit);
        _freqEdit->setText(QString::number(target, 'g', 6));
    }
    for (std::size_t i = 0; i < freqs.size(); ++i) {
        if (freqs[i] == target) {
            const QSignalBlocker blockerSlider(_freqSlider);
            _freqSlider->setValue(static_cast<int>(i));
            break;
        }
    }

    //三路回写③：红线视图态下发（不进命令栈，design D4）——本功能累计产出的
    //频域图同频（_linkageChartIds，2026-11-19 裁定；柱状/极坐标类目/角域轴无
    //频率语义不下发，柱状图红线=模态真机裁定 bug 同守卫）；视图未物化时
    //chartView 返回空跳过（卡片激活物化后由 rebuild 重放/下次下发补齐）
    auto* factory = PostCurve::mCurveViewportFactory::getInstance();
    for (int chartId : _linkageChartIds) {
        auto* view = factory->chartView(chartId);
        if (view != nullptr) {
            view->setFrequencyCursor(target);
        }
    }
}

//§4.3 视图→面板（design D4）：画布左键频率拾取（工厂中继带 chartId，X 已在
//视图侧吸附首条可见曲线最近数据点=文件频率点）；仅处理本功能累计产出的频域
//图事件（2026-11-19 裁定累计口径同款：原"仅最近一次产出"过滤使早轮图点击被
//静默吞掉=切回旧图红线点不动 bug；柱状/极坐标本就不入集合）
void mPostPanelContributionPanel::onCanvasFrequencyPicked(int chartId, double xValue)
{
    if (!_linkageChartIds.contains(chartId)) {
        return;
    }
    applyFrequencyState(xValue);
}

//§5.3 极坐标"首尾相接"形态下发（视图态不进命令栈，模态同构）：把显示选项
//"显示"行（displayPhase）当前态应用到本图视口——仅产出链收尾调用
//（2026-11-26 用户裁定：显示选项确定后已产出的图不动，原 onDisplayOptions
//即时补发通道已撤，模态壳同改）；视图默认值与面板默认对齐（首尾相接=false，
//2026-11-13 D29 同步翻默认；11-12 首版 true，旧视图默认散开+产出链补发时序
//落空曾致首渲染形态错），未物化空跳过后由默认值兜底
void mPostPanelContributionPanel::applyPolarChainForm(int chartId)
{
    if (chartId < 0) {
        return;
    }
    auto* factory = PostCurve::mCurveViewportFactory::getInstance();
    auto* view = factory->chartView(chartId);
    if (view != nullptr) {
        //链形态全组合生效（模态 D27 b1 2026-11-13 裁定拆 D26② 门控同款：链
        //构成语义=面板段按排名首尾续接自身相位向量，两组合同规）
        view->setPolarChainForm(_commonOpts.displayPhase);
    }
}

//§7.3 部分和图（模态外壳 §7.3 逐段移植，键=面板名 QString；tasks §5.3 批填实；
//2026-11-24 需求大图裁定改画法）：图表标题 "Partial Sum Response @ <ID>
//(Panels)"；左轴真实数值随研究页显示选项缩放档（Y1 "Acoustic Response"+缩放
//后缀）——总响应蓝实线=|total|、部分和红虚线=|partial| 同轴原值下发，变换
//（Linear/Log/dB10/dB20）由引擎按轴档完成；%Plot 档保留原 % 归一画法（恒
//100% 平线/|partial|/|total|×100，Y1 "% Acoustic Response"，partialSumPlotValue
//单源分派）；差值绿线（勾选时）挂 Y2 右轴（% of Response 档右轴 "% Difference"
//±100 每 25 一格整数标签、Scale same as Response 档右轴 "Difference" ±10）；
//图注粉框 Contributor(s) Excluded/Included + 频率范围 + 选中面板名行（面板口径
//无频率段——无 EIGEN 表，面板口径差异点）
int mPostPanelContributionPanel::producePartialSumChart(
    const std::map<QString, double>& panelRatiosPercent, bool excludeOp)
{
    auto* factory = PostCurve::mCurveViewportFactory::getInstance();
    auto* controller = PostCurve::mCurveDocController::getInstance();
    const PointSelection sel = currentSelection();

    const auto fileFreqs = _model->frequencies(sel.subcaseId, sel.resultType,
        sel.gridId, sel.component);
    if (fileFreqs.empty()) {
        return -1;
    }
    //频率范围（研究页范围框；非法/空缺回退文件全范围——同 2D 线图口径）
    double fMin = fileFreqs.front();
    double fMax = fileFreqs.back();
    const double startInput = _rFreqStartEdit->text().toDouble();
    const double endInput = _rFreqEndEdit->text().toDouble();
    if (startInput < endInput) {
        fMin = startInput;
        fMax = endInput;
    }
    const auto series = _model->responseSeries(sel.subcaseId, sel.resultType,
        sel.gridId, sel.component, fMin, fMax);
    if (!series.has_value() || series->frequencies.empty()) {
        return -1;
    }
    int pageId = -1;
    int reuseChartId = -1;
    if (!resolveResearchPlacement(this, _commonOpts.layout,
        &pageId, &reuseChartId)) {
        return -1;
    }
    if (reuseChartId >= 0) {
        factory->setPlacementOverride(PostCurve::ChartPlacement::ReuseCurrent);
    }
    //本次产出 chartId（复用=原窗口；新建=addChart 产物）——收尾激活新产出图
    int producedChartId = -1;
    controller->undoStack()->beginMacro(tr("面板贡献量分析-部分和"));
    try {
        factory->setDeferCardActivation(true);
        if (reuseChartId >= 0) {
            clearChartContent(controller, reuseChartId);
        }
        const int chartId = reuseChartId >= 0 ? reuseChartId
            : controller->addChart(pageId);
        producedChartId = chartId;
        controller->setNodeProperty(chartId, PostCurve::CurveProp::kChartType, 0);
        const QString gridText = QString::number(sel.gridId);
        //分量 pch 原名（面板格式恒空串占位；来源五元组一致口径——不走显示名
        //映射，面板口径同响应曲线 producer）
        const QString compDisp = QString::fromStdString(sel.component);
        //左轴画法随研究页缩放档（2026-11-24 裁定）：%Plot 档=原 % 归一画法，
        //其余档=真实数值随轴刻度档变换（partialSumPlotValue 单源分派）
        const bool percentPlot = _ctxScale[NVHCtx_Research].scale
            == NVHScale_PercentPlot;

        QVector<double> xData;
        xData.reserve(static_cast<int>(series->frequencies.size()));
        for (double freqValue : series->frequencies) {
            xData << freqValue;
        }
        //总响应蓝实线（%Plot 档=|total|/|total|×100 恒 100% 平线，模态同款不设
        //独立基准线；其余档=|total| 原值）；曲线名="Node N - Response @ N"（ID
        //口径，2026-11-24 需求大图裁定——与响应曲线/叠加图同名同形）
        {
            QVector<double> yData;
            yData.reserve(xData.size());
            for (const auto& value : series->total) {
                yData << partialSumPlotValue(percentPlot, std::abs(value),
                    std::abs(value));
            }
            const QString curveName = tr("Node %1 - Response @ %2")
                .arg(gridText, gridText);
            const int curveId = controller->addCurve(chartId, curveName);
            applyNvhLineCurveDecor(controller, curveId, curveName);   //图例钉名+线宽 2
            controller->setSeriesData(curveId, xData, yData);
            controller->setSeriesSource(curveId, _filePathEdit->text(),
                QStringLiteral("Subcase %1").arg(sel.subcaseId),
                QString::fromStdString(sel.resultType),
                QStringLiteral("Node %1").arg(sel.gridId), compDisp);
            controller->setNodeProperty(curveId, PostCurve::CurveProp::kColor,
                QColor(0, 0, 255));
        }
        //部分和红虚线（共享模板 QString 实例化，design D6：partialSumSeries 委托
        //mPostNVHContributionSeries.h，勿复制实现）：值=%Plot 档 |partial|/|total|
        //×100，其余档 |partial| 原值
        const auto partial = PanelContributionModel::partialSumSeries(series.value(),
            panelRatiosPercent, excludeOp);
        {
            QVector<double> yData;
            yData.reserve(xData.size());
            for (std::size_t i = 0; i < series->total.size(); ++i) {
                yData << partialSumPlotValue(percentPlot, std::abs(partial[i]),
                    std::abs(series->total[i]));
            }
            //曲线名=Partial sum Response @ <ID>（小写 sum——模态第六批 D5 裁定
            //同款：商软标题大写/图例小写并存，图表标题/页眉大写 Sum 不动）
            const QString curveName = tr("Partial sum Response @ %1").arg(gridText);
            const int curveId = controller->addCurve(chartId, curveName);
            applyNvhLineCurveDecor(controller, curveId, curveName);   //图例钉名+线宽 2
            controller->setSeriesData(curveId, xData, yData);
            controller->setSeriesSource(curveId, _filePathEdit->text(),
                QStringLiteral("Subcase %1").arg(sel.subcaseId),
                QString::fromStdString(sel.resultType),
                QStringLiteral("Node %1").arg(sel.gridId), compDisp);
            controller->setNodeProperty(curveId, PostCurve::CurveProp::kColor,
                QColor(255, 0, 0));
            controller->setNodeProperty(curveId, PostCurve::CurveProp::kLineStyle, 1);
        }

        //轴标题/刻度随研究页显示选项（2026-11-24 裁定：X="Frequency"；Y1 真实
        //数值轴——标题 %Plot 档 "% Acoustic Response"、其余档 acousticAxisTitle
        //(Research)，缩放/参考/计权三项无条件下发（%Plot/Linear 落 Linear 档，
        //压复用窗口残留档）+ 自动缩放开；原恒 "% Structural Response" 不随缩放
        //档下发作废）
        const auto children = controller->document()->childNodeIds(chartId);
        for (int childId : children) {
            const auto type = controller->document()->nodeType(childId);
            if (type == PostCurve::CurveNodeType::XAxis) {
                controller->setNodeProperty(childId, PostCurve::CurveProp::kTitle,
                    tr("Frequency"));
            } else if (type == PostCurve::CurveNodeType::YAxis) {
                controller->setNodeProperty(childId, PostCurve::CurveProp::kTitle,
                    percentPlot ? tr("% Acoustic Response")
                                : acousticAxisTitle(NVHCtx_Research));
                controller->setNodeProperty(childId, PostCurve::CurveProp::kScaleMode,
                    _ctxScale[NVHCtx_Research].axisScaleMode());
                controller->setNodeProperty(childId, PostCurve::CurveProp::kDbRef,
                    _ctxScale[NVHCtx_Research].axisDbRef());
                controller->setNodeProperty(childId, PostCurve::CurveProp::kWeightMode,
                    _ctxWeighting[NVHCtx_Research].axisWeightMode());
                controller->setNodeProperty(childId, PostCurve::CurveProp::kAutoScale,
                    true);
            }
        }

        //差值曲线（勾选时）：绿线挂 Y2 副轴（kAxisAssign=1）——% of Response 档
        //|diff|/|total|×100 右轴 "% Difference"；Scale 档 |diff| 绝对值右轴
        //"Difference"（模态 spec 7.3 同构）；右轴恰域下发表=模态第六批⑤（D3）
        //同款：自动缩放关+±100（% 档）或 ±10（Scale 档）；刻度=2026-11-24 需求
        //大图裁定：% 档每 25 一格共 9 刻度整数标签（-100/-75/…/100，原 8 刻度
        //七等分 %.5f 作废），Scale 档维持 8 刻度七等分定点 %.5f
        if (_diffCheck->isChecked()) {
            const auto diff = PanelContributionModel::differenceSeries(series.value(),
                partial);
            const bool pctMode = _diffModeCombo->currentIndex() == 0;
            QVector<double> yData;
            yData.reserve(xData.size());
            for (std::size_t i = 0; i < series->total.size(); ++i) {
                yData << differenceChartValue(pctMode, std::abs(diff[i]),
                    std::abs(series->total[i]));
            }
            const int y2Id = controller->addYAxis2(chartId);
            controller->setNodeProperty(y2Id, PostCurve::CurveProp::kTitle,
                pctMode ? tr("% Difference") : tr("Difference"));
            //右轴恒 Linear/不计权（2026-11-24 随左轴接档补写：addAxisNode 新副轴
            //初值拷贝同侧主轴刻度档/计权——左轴 dB 档下不显式回写则差值被按
            //dB 变换）
            controller->setNodeProperty(y2Id, PostCurve::CurveProp::kScaleMode, 0);
            controller->setNodeProperty(y2Id, PostCurve::CurveProp::kWeightMode, 0);
            controller->setNodeProperty(y2Id, PostCurve::CurveProp::kAutoScale, false);
            controller->setNodeProperty(y2Id, PostCurve::CurveProp::kMin,
                pctMode ? -100.0 : -10.0);
            controller->setNodeProperty(y2Id, PostCurve::CurveProp::kMax,
                pctMode ? 100.0 : 10.0);
            controller->setNodeProperty(y2Id, PostCurve::CurveProp::kTickGenMode, 0);
            controller->setNodeProperty(y2Id, PostCurve::CurveProp::kTickCount,
                pctMode ? 9.0 : 8.0);
            controller->setNodeProperty(y2Id, PostCurve::CurveProp::kLabelFormat, 2);
            controller->setNodeProperty(y2Id, PostCurve::CurveProp::kPrecision,
                pctMode ? 0 : 5);
            const int curveId = controller->addCurve(chartId, tr("Difference"));
            applyNvhLineCurveDecor(controller, curveId, tr("Difference"));   //图例钉名+线宽 2
            controller->setSeriesData(curveId, xData, yData);
            controller->setSeriesSource(curveId, _filePathEdit->text(),
                QStringLiteral("Subcase %1").arg(sel.subcaseId),
                QString::fromStdString(sel.resultType),
                QStringLiteral("Node %1").arg(sel.gridId), compDisp);
            controller->setNodeProperty(curveId, PostCurve::CurveProp::kColor,
                QColor(0, 128, 0));
            controller->setNodeProperty(curveId, PostCurve::CurveProp::kAxisAssign, 1);
        }

        //图注粉框（模态第六批 D4 三行改版同构）：首行 Contributor(s) Excluded/
        //Included +% 公共值（选中面板 %To Exclude 全等取该值，否则页内去除比例
        //框值，trim 小数——样张 100% 非 100.0%）；次行频率范围 'f'1（series 实际
        //范围）；面板行=面板名原样（无频率段——无 EIGEN 表，面板口径差异点，
        //区别于模态 "Mode %1  :%2 Hz" 行）
        bool pctUniform = !panelRatiosPercent.empty();
        const double commonPct = pctUniform
            ? panelRatiosPercent.begin()->second : 0.0;
        for (const auto& pair : panelRatiosPercent) {
            if (pair.second != commonPct) {
                pctUniform = false;
                break;
            }
        }
        const double notePct = pctUniform ? commonPct
            : static_cast<double>(_excludePctSpin->value());
        QString noteText = excludeOp
            ? tr("Contributor(s) Excluded %1%").arg(formatPctTrim(notePct))
            : tr("Contributor(s) Included %1%").arg(formatPctTrim(notePct));
        //次行（2026-11-24 需求大图裁定 "in frequency range 20.0 to 300.0"，原
        //"Frequency range …" 作废）
        noteText += QStringLiteral("\n") + tr("in frequency range %1 to %2")
            .arg(QString::number(fMin, 'f', 1), QString::number(fMax, 'f', 1));
        for (const auto& pair : panelRatiosPercent) {
            noteText += QStringLiteral("\n") + pair.first;
        }
        const int noteId = controller->addAnnotation(chartId);
        controller->setNodeProperty(noteId, PostCurve::CurveProp::kText, noteText);
        controller->setNodeProperty(noteId, PostCurve::CurveProp::kAttachMode, 1);
        controller->setNodeProperty(noteId, PostCurve::CurveProp::kBorderMode, 1);
        controller->setNodeProperty(noteId, PostCurve::CurveProp::kBorderColor,
            QColor(255, 0, 255));
        controller->setNodeProperty(noteId, PostCurve::CurveProp::kAutoPos, true);
        controller->setNodeProperty(noteId, PostCurve::CurveProp::kAutoAnchor, 4);

        //图表头四行（2026-11-24 需求大图裁定：行 1=Subcase 全句、行 2=图表标题、
        //行 3="Node <ID> Participation"；行内 ID 令牌按响应点名称替换——2026-11-16
        //用户裁定同款）。表头形态：居中 + 第 2 行强调（kHeaderAlign 0 +
        //kHeaderEmphLine 1，模态研究页同族）
        const QString pointTok = pointHeaderToken(sel);
        const QString headerTitle = tr("Partial Sum Response @ %1 (Panels)")
            .arg(pointTok);
        const QString headerText = QStringLiteral("%1\n%2"
            "\nNode %3 Participation\n%4")
            .arg(subcaseHeaderLine(sel.subcaseId), headerTitle, pointTok,
                _filePathEdit->text());
        controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderText, headerText);
        //行 3/4 显式三级字体（QFont() 解析为应用默认 9pt 与"未选"判据恒真 →
        //缩至不可读；显式 8pt 判据成立呈可读小字——模态 fix 6.1 同通道收口）
        QFont headerL3Font = QApplication::font();
        headerL3Font.setPointSizeF(qBound(7.0, headerL3Font.pointSizeF() - 1.0, 12.0));
        //行 1 一级字体显式钉应用默认字体（非粗体），堵复用/样式拷贝残留的
        //headerDefaultFont 28px 粗体（行 3/4 显式三级同通道，2026-11-23 修复）
        controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderFont,
            QApplication::font());
        controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderFont3, headerL3Font);
        controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderVisible, true);
        controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderAlign, 0);
        controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderEmphLine, 1);
        //图表节点名不下发（2026-11-26 裁定：引擎缺省名，见 produceResponseCurve）
    } catch (...) {
        //异常安全：宏闭合防撤销栈卡半开（同 produceCharts 口径）
        controller->undoStack()->endMacro();
        factory->clearPlacementOverride();
        factory->setDeferCardActivation(false);
        throw;
    }
    controller->undoStack()->endMacro();
    factory->clearPlacementOverride();
    factory->setDeferCardActivation(false);
    //激活本次新产出（同 produceCharts 收尾口径——页内既有图时 activatePageFirstChart
    //会激活旧图、新图反不得呈现，2026-11-11 真机缺陷同款修）；无产出时兜底激活页首图
    if (producedChartId >= 0) {
        factory->activateChartViewport(producedChartId);
    } else {
        factory->activatePageFirstChart(pageId);
    }
    reassertToolSetDock();   //同 produceCharts 收尾：回抬被激活链顶掉的本面板
    return producedChartId;
}

//§7.4 贡献量叠加图（模态外壳 §7.4 逐段移植，键=面板名 QStringList；tasks §5.3
//批填实）：图表标题 "Response & Contributor Overlay @ <ID> (Panels)"；总响应
//蓝粗线 + 逐选中面板曲线，图例即曲线名=面板名（无 EIGEN 表无 "Mode N : <频率>
//Hz" 段——面板口径差异点）；Y 轴缩放/计权随显示选项（NVHCtx_Research 语境
//三行下发 kScaleMode/kDbRef/kWeightMode——面板 Research 默认 dB20 已由 ctor
//置定，spec 研究页缩放默认 dB20）；2026-11-24 需求大图裁定：总响应曲线名
//"Node N - Response @ N"（原 "Response"）、X 轴 "Frequency"（去 (Hz)）、Y 轴
//Acoustic Response+缩放后缀（原 Participation）、行 1 Subcase 全句/行 3
//"Node <ID> Participation"
int mPostPanelContributionPanel::produceOverlayChart(const QStringList& selectedPanels)
{
    auto* factory = PostCurve::mCurveViewportFactory::getInstance();
    auto* controller = PostCurve::mCurveDocController::getInstance();
    const PointSelection sel = currentSelection();

    const auto fileFreqs = _model->frequencies(sel.subcaseId, sel.resultType,
        sel.gridId, sel.component);
    if (fileFreqs.empty()) {
        return -1;
    }
    //频率范围（研究页范围框；非法/空缺回退文件全范围——同 2D 线图口径）
    double fMin = fileFreqs.front();
    double fMax = fileFreqs.back();
    const double startInput = _rFreqStartEdit->text().toDouble();
    const double endInput = _rFreqEndEdit->text().toDouble();
    if (startInput < endInput) {
        fMin = startInput;
        fMax = endInput;
    }
    const auto series = _model->responseSeries(sel.subcaseId, sel.resultType,
        sel.gridId, sel.component, fMin, fMax);
    if (!series.has_value() || series->frequencies.empty()) {
        return -1;
    }
    int pageId = -1;
    int reuseChartId = -1;
    if (!resolveResearchPlacement(this, _commonOpts.layout,
        &pageId, &reuseChartId)) {
        return -1;
    }
    if (reuseChartId >= 0) {
        factory->setPlacementOverride(PostCurve::ChartPlacement::ReuseCurrent);
    }
    //本次产出 chartId（复用=原窗口；新建=addChart 产物）——收尾激活新产出图
    int producedChartId = -1;
    controller->undoStack()->beginMacro(tr("面板贡献量分析-叠加"));
    try {
        factory->setDeferCardActivation(true);
        if (reuseChartId >= 0) {
            clearChartContent(controller, reuseChartId);
        }
        const int chartId = reuseChartId >= 0 ? reuseChartId
            : controller->addChart(pageId);
        producedChartId = chartId;
        controller->setNodeProperty(chartId, PostCurve::CurveProp::kChartType, 0);
        const QString gridText = QString::number(sel.gridId);
        const QString compDisp = QString::fromStdString(sel.component);
        const auto wheel = PostCurve::curveDefaultColorWheel();
        QVector<double> xData;
        xData.reserve(static_cast<int>(series->frequencies.size()));
        for (double freqValue : series->frequencies) {
            xData << freqValue;
        }
        //总响应蓝粗线（同 2D 线图 Response 口径）；曲线名="Node N - Response @ N"
        //（2026-11-24 需求大图裁定，原 "Response"——与响应曲线/部分和图同名同形）
        {
            QVector<double> yData;
            yData.reserve(xData.size());
            for (const auto& value : series->total) {
                yData << std::abs(value);
            }
            const QString curveName = tr("Node %1 - Response @ %2")
                .arg(gridText, gridText);
            const int curveId = controller->addCurve(chartId, curveName);
            applyNvhLineCurveDecor(controller, curveId, curveName);   //图例钉名+线宽 2
            controller->setSeriesData(curveId, xData, yData);
            controller->setSeriesSource(curveId, _filePathEdit->text(),
                QStringLiteral("Subcase %1").arg(sel.subcaseId),
                QString::fromStdString(sel.resultType),
                QStringLiteral("Node %1").arg(sel.gridId), compDisp);
            controller->setNodeProperty(curveId, PostCurve::CurveProp::kColor,
                QColor(0, 0, 255));
        }
        //逐选中面板曲线（图例即曲线名=面板名；series 内不存在的键跳过——
        //回退口径同模态逐模态分支）
        int colorIdx = 0;
        for (const QString& panel : selectedPanels) {
            const auto it = series->modes.find(panel);
            if (it == series->modes.end()) {
                continue;
            }
            QVector<double> yData;
            yData.reserve(xData.size());
            for (const auto& value : it->second) {
                yData << std::abs(value);
            }
            const int curveId = controller->addCurve(chartId, panel);
            applyNvhLineCurveDecor(controller, curveId, panel);   //图例钉面板名+线宽 2
            controller->setSeriesData(curveId, xData, yData);
            controller->setSeriesSource(curveId, _filePathEdit->text(),
                QStringLiteral("Subcase %1").arg(sel.subcaseId),
                QString::fromStdString(sel.resultType),
                QStringLiteral("Node %1").arg(sel.gridId),
                QString::fromStdString(sel.component));
            controller->setNodeProperty(curveId, PostCurve::CurveProp::kColor,
                wheel[colorIdx++ % wheel.size()]);
        }

        //轴标题/刻度随显示选项（NVHCtx_Research 语境三行下发——模态 §7.5 全局
        //项生效口径，同 2D 线图轴链；2026-11-24 需求大图裁定 X 轴 "Frequency"、
        //Y 轴 acousticAxisTitle）
        const auto children = controller->document()->childNodeIds(chartId);
        for (int childId : children) {
            const auto type = controller->document()->nodeType(childId);
            if (type == PostCurve::CurveNodeType::XAxis) {
                controller->setNodeProperty(childId, PostCurve::CurveProp::kTitle,
                    tr("Frequency"));
                //横轴从 0 起、止于频率范围上限（2026-11-26 用户裁定按商软叠加图，
                //需求大图 03：0~300 每隔 50 标注；曲线数据仍取研究页频率范围）；
                //刻度=引擎自动档（实测 Qwt 自动步长对 0~300 恰给 50），复用窗口
                //残留（投影档钉域/列表标注法）显式压掉
                if (fMax > 0.0) {
                    controller->setNodeProperty(childId, PostCurve::CurveProp::kAutoScale,
                        false);
                    controller->setNodeProperty(childId, PostCurve::CurveProp::kMin, 0.0);
                    controller->setNodeProperty(childId, PostCurve::CurveProp::kMax, fMax);
                    controller->setNodeProperty(childId, PostCurve::CurveProp::kTickGenMode, 0);
                    controller->setNodeProperty(childId, PostCurve::CurveProp::kTickCount, 0.0);
                    controller->setNodeProperty(childId, PostCurve::CurveProp::kTickValues,
                        QVariant::fromValue(QVector<double>()));
                }
            } else if (type == PostCurve::CurveNodeType::YAxis) {
                controller->setNodeProperty(childId, PostCurve::CurveProp::kTitle,
                    acousticAxisTitle(NVHCtx_Research));
                controller->setNodeProperty(childId, PostCurve::CurveProp::kScaleMode,
                    _ctxScale[NVHCtx_Research].axisScaleMode());
                controller->setNodeProperty(childId, PostCurve::CurveProp::kDbRef,
                    _ctxScale[NVHCtx_Research].axisDbRef());
                //语境计权（design D12 裁定①）：面板产出链读当语境副本
                controller->setNodeProperty(childId, PostCurve::CurveProp::kWeightMode,
                    _ctxWeighting[NVHCtx_Research].axisWeightMode());
            }
        }

        //图表头四行（2026-11-24 需求大图裁定：行 1=Subcase 全句、行 2=图表标题、
        //行 3="Node <ID> Participation"；行内 ID 令牌按响应点名称替换——2026-11-16
        //用户裁定同款）。表头形态：居中 + 第 2 行强调（模态研究页同族）
        const QString pointTok = pointHeaderToken(sel);
        const QString headerTitle = tr("Response & Contributor Overlay @ %1 (Panels)")
            .arg(pointTok);
        const QString headerText = QStringLiteral("%1\n%2"
            "\nNode %3 Participation\n%4")
            .arg(subcaseHeaderLine(sel.subcaseId), headerTitle, pointTok,
                _filePathEdit->text());
        controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderText, headerText);
        //行 3/4 表头三级字体（QFont() 判据坑同柱状图口径）
        QFont headerL3Font = QApplication::font();
        headerL3Font.setPointSizeF(qBound(7.0, headerL3Font.pointSizeF() - 1.0, 12.0));
        //行 1 一级字体显式钉应用默认字体（非粗体），堵复用/样式拷贝残留的
        //headerDefaultFont 28px 粗体（行 3/4 显式三级同通道，2026-11-23 修复）
        controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderFont,
            QApplication::font());
        controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderFont3, headerL3Font);
        controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderVisible, true);
        controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderAlign, 0);
        controller->setNodeProperty(chartId, PostCurve::CurveProp::kHeaderEmphLine, 1);
        //图表节点名不下发（2026-11-26 裁定：引擎缺省名，见 produceResponseCurve）
    } catch (...) {
        //异常安全：宏闭合防撤销栈卡半开（同 produceCharts 口径）
        controller->undoStack()->endMacro();
        factory->clearPlacementOverride();
        factory->setDeferCardActivation(false);
        throw;
    }
    controller->undoStack()->endMacro();
    factory->clearPlacementOverride();
    factory->setDeferCardActivation(false);
    //激活本次新产出（同 produceCharts 收尾口径）；无产出时兜底激活页首图
    if (producedChartId >= 0) {
        factory->activateChartViewport(producedChartId);
    } else {
        factory->activatePageFirstChart(pageId);
    }
    reassertToolSetDock();   //同 produceCharts 收尾：回抬被激活链顶掉的本面板
    return producedChartId;
}

//§7.2 研究页"显示"漏斗（模态外壳 §7.2 逐段移植，tasks §5.3 批填实）：部分和=
//先弹 D7 QString 键贡献项对话框确认排除集合（design D8：先弹框确认 → 数据函数
//合成 → 产出），取消/未勾选不产出；贡献量叠加=面板列表多选集直接产出。
//面板口径差异点：pickedMap 值=0.0 占位（面板无 EIGEN 模态频率表，对话框不消费
//该值——QString 版 ctor 签名同构保留）、预选=传入子集全部键（模态 D1 裁定
//同构）、带出走 selectedPanelRatios（QString 键）
void mPostPanelContributionPanel::onResearchShow()
{
    if (_model == nullptr || !_model->isLoaded()) {
        MechMainWindow::mFramelessMessageBox::warning(this, tr("提示"),
            tr("请先加载面板贡献量结果文件"));
        return;
    }
    const PointSelection sel = currentSelection();
    if (!sel.valid()) {
        MechMainWindow::mFramelessMessageBox::warning(this, tr("提示"),
            tr("请先选择工况/结果类型/响应点ID"));
        return;
    }
    if (_calcTypeCombo->currentIndex() == 0) {
        //部分和：先弹选择贡献项对话框。模态 2026-11-17 第六批 D1 裁定同构：
        //贡献项表=面板列表当前多选集（pickedMap），空选警退同叠加分支——
        //「…」钮置灰已挡主流入口，漏斗内再防御一层（列表在 QSignalBlocker 下
        //重建的程序化选中路径仍可到本漏斗）；对话框整表预选（传入子集全部键）
        std::map<QString, double> pickedMap;
        const QStringList pickedPanels = selectedResearchPanels();
        for (const QString& panel : pickedPanels) {
            pickedMap.emplace(panel, 0.0);   //占位值不消费（面板无频率表）
        }
        if (pickedMap.empty()) {
            return;     //空选静默返回（2026-11-23 显示链置灰裁定：门控兜底，正常不可达）
        }
        mNVHContributorPickDlg dlg(pickedMap, _excludePctSpin->value(),
            pickedPanels, this);
        if (dlg.exec() != QDialog::Accepted) {
            return;     //取消不产出（spec 确认集合语义）
        }
        const auto ratios = dlg.selectedPanelRatios();
        if (ratios.empty()) {
            return;     //未选中任何贡献项不产出（行选中语义）
        }
        producePartialSumChart(ratios, _pickOpCombo->currentIndex() == 0);
    } else {
        //贡献量叠加：面板列表多选集（面板名）
        const QStringList selectedPanels = selectedResearchPanels();
        if (selectedPanels.isEmpty()) {
            return;     //空选静默返回（2026-11-23 显示链置灰裁定：门控兜底，正常不可达）
        }
        produceOverlayChart(selectedPanels);
    }
}

//研究页面板列表当前多选集（面板名，列表序；模态外壳 item data 口径的 QString
//版——面板列表项 text=面板名、无UserRole 档案键）：部分和 pickedMap/叠加选中集
//两分支单源收集；亦为空选守卫判据输入（「…」钮置灰已挡主流入口，漏斗内再
//防御一层）
QStringList mPostPanelContributionPanel::selectedResearchPanels() const
{
    QStringList panels;
    for (auto* item : _panelList->selectedItems()) {
        panels << item->text();
    }
    return panels;
}
//「…」钮（选择贡献项编辑入口）门控：可用=部分和档 && 面板列表选中集非空
//（2026-11-20 空选置灰裁定同款交互语言，非警退）；叠加档置灰簇判据并入统一
//计算。触发点=计算类型切换/列表选中变化（含程序化选中）/列表重建回填后
//研究页「显示」钮同函数驱动（2026-11-23 用户显式裁定：显示链空选也改置灰，
//取代模态 2026-11-17 第六批 D1 空选警退的家族同构口径——两计算档同判）
void mPostPanelContributionPanel::updateSelContribBtnGating()
{
    if (_selContribBtn == nullptr) {
        return;
    }
    const bool partialSum = (_calcTypeCombo != nullptr
        && _calcTypeCombo->currentIndex() == 0);
    _selContribBtn->setEnabled(partialSum
        && !_panelList->selectedItems().isEmpty());
    if (_rShowBtn != nullptr) {
        _rShowBtn->setEnabled(!_panelList->selectedItems().isEmpty());
    }
}

//加载成功后回显（spec 研究页：频率范围默认随文件）：当前级联选择（复用
//currentSelection 口径）的频率集首尾 → 研究页范围框+提示行；并回填面板列表
//（内容=面板名全集，多选默认全不选；面板块面板行即全量，取当前选择首频点
//面板名全集；QSignalBlocker 防工具条误触，重建后显式刷新「…」钮门控）
void mPostPanelContributionPanel::refreshResearchFreqRange()
{
    if (_model == nullptr || !_model->isLoaded()) {
        return;
    }
    const PointSelection sel = currentSelection();
    if (!sel.valid()) {
        return;
    }
    const auto freqs = _model->frequencies(sel.subcaseId, sel.resultType,
        sel.gridId, sel.component);
    if (freqs.empty()) {
        return;
    }
    const QString startText = QString::number(freqs.front(), 'g', 6);
    const QString endText = QString::number(freqs.back(), 'g', 6);
    _rFreqStartEdit->setText(startText);
    _rFreqEndEdit->setText(endText);
    if (_rFreqRangeHint != nullptr) {
        _rFreqRangeHint->setText(tr("频率范围：%1 Hz ~ %2 Hz")
            .arg(startText, endText));
    }
    const auto point = _model->pointData(sel.subcaseId, sel.resultType,
        sel.gridId, sel.component, freqs.front());
    {
        const QSignalBlocker blocker(_panelList);
        _panelList->clear();
        if (point.has_value()) {
            for (const auto& entry : point->panelContributions) {
                new QListWidgetItem(entry.first, _panelList);
            }
        }
        //列表在 QSignalBlocker 下重建（itemSelectionChanged 不到达）且回填
        //默认全不选——重建后显式刷新「…」钮门控（空选置灰裁定）
        updateSelContribBtnGating();
    }
}

//响应类 Y 轴标题（2026-11-24 需求大图裁定词面 "Acoustic Response"，原
//"Structural Response" 作废）+ 缩放后缀（随显示选项联动——ctx 语境档+当语境
//计权：Linear "(Scale: linear)" / Log "(Scale: log)" / dB "(Scale: dB20(A)
//(Ref=20e-12))"——字面对齐商软（2026-11-23 第一批裁定；2026-11-24 裁定维持
//该写法，大图 "(Scale=dB20 Ref=20e-12)" 不采）；面板起步参考 20e-12 工程记法
//字面（2026-11-23 勘误随 D3，同日裁定取消"2e-11"规范化显示共用
//curveSciRefText 一条规则）；design D12 裁定①：面板计权字母取语境副本，
//模态取公共行——同名两通道）
QString mPostPanelContributionPanel::acousticAxisTitle(int ctx) const
{
    return tr("Acoustic Response ")
        + _ctxScale[ctx].axisScaleSuffix(_ctxWeighting[ctx]);
}

//响应曲线 Y 轴标题（Load 语境档便捷入口，见 acousticAxisTitle）
QString mPostPanelContributionPanel::responseAxisTitle() const
{
    return acousticAxisTitle(NVHCtx_Load);
}

//图表标题行 1（2026-11-24 需求大图裁定六图统一全句、无条件——原 "System Panel
//Participation to Structure Grid (Global)" 及仅 MODAL DISPLACEMENT 写系统行的
//条件分支作废）；兼作工程树图表节点名 kName
QString mPostPanelContributionPanel::subcaseHeaderLine(int subcaseId)
{
    return QStringLiteral("Subcase %1 - Panel Participation to Fluid Grid (Global)")
        .arg(subcaseId);
}

//参与量轴标题（模态同构）：%Plot="% Participation"（数据级换算档，轴 Linear
//——design D6），其余 "Participation (Scale=…)"——分隔符字面 "Scale="（2026-11-26
//裁定，模态同批；后缀读各语境档+当语境计权，design D12 裁定①；冒号空格写法仅
//响应曲线族保留，axisScaleSuffix 单源不动）
QString mPostPanelContributionPanel::participationAxisTitle(int ctx) const
{
    if (_ctxScale[ctx].scale == NVHScale_PercentPlot) {
        return tr("% Participation");
    }
    QString suffix = _ctxScale[ctx].axisScaleSuffix(_ctxWeighting[ctx]);
    suffix.replace(QStringLiteral("(Scale: "), QStringLiteral("(Scale="));
    return tr("Participation ") + suffix;
}

//响应点表头令牌（模态同款）：响应点名称框非空→以名称替换表头行内 ID 令牌
//（"Response @/… @/Node <ID>" 各段整体换名，2026-11-16 用户裁定；simplified
//折叠换行防破坏表头行结构）；空→ID 数字。仅表头消费——曲线名/来源五元组/
//Note 维持 ID 口径（面板柱状标题链 chartBarTitleLine 单源例外见其注释）
QString mPostPanelContributionPanel::pointHeaderToken(const PointSelection& sel) const
{
    const QString name = _pointNameEdit->text().simplified();
    return name.isEmpty() ? QString::number(sel.gridId) : name;
}

//排序依据英文名（Note 末行/Ranked By 标签，spec：投影绝对值→Abs of Projected、
//幅值→Magnitude、RSS 档→Abs of Projected RSS / Magnitude RSS；读排序依据
//组合框——柱状/2D 路径口径，模态同款）
QString mPostPanelContributionPanel::sortMetricEnglishName(bool rss) const
{
    return sortMetricEnglishText(rss, _complexSortCombo->currentIndex() == 0);
}

//纯映射（单源字符串；极坐标表头按真实排序口径传值，见 producePolarChart）
QString mPostPanelContributionPanel::sortMetricEnglishText(bool rss, bool projected)
{
    return projected
        ? (rss ? QStringLiteral("Abs of Projected RSS") : QStringLiteral("Abs of Projected"))
        : (rss ? QStringLiteral("Magnitude RSS") : QStringLiteral("Magnitude"));
}

//—— 产出链可测纯逻辑（单测经 friend 接缝直调；语义锚=模态外壳同款实现，
//tasks §5.2 验收要求抽静态可测）——

//2D线图标题行（2026-11-24 需求大图裁定两串："Projected Participation @ <响应
//点> (Panels)" / "Participation Magnitude @ <响应点> (Panels)"——投影绝对值
//RSS/幅值 RSS 两两一一对应；Ranked By 说明只在图内粉框，原 "(Ranked By - …)"
//内嵌段作废）
QString mPostPanelContributionPanel::chart2DTitleLine(bool projected,
    const QString& pointToken)
{
    return projected
        ? QStringLiteral("Projected Participation @ %1 (Panels)").arg(pointToken)
        : QStringLiteral("Participation Magnitude @ %1 (Panels)").arg(pointToken);
}

//柱状图标题行（表头行 2 单源；频率整数去尾零且 Hz 前无空格——2026-11-24 需求
//大图裁定 "(Frequency = 48Hz)"，原 'f' 2 "48.00 Hz" 形态作废；"(Panels)" 尾注）
QString mPostPanelContributionPanel::chartBarTitleLine(bool projected,
    const QString& pointToken, double freq)
{
    const QString freqText = trimFreqText(freq);
    return projected
        ? QStringLiteral("Projected Participation @ %1 (Frequency = %2Hz) (Panels)")
            .arg(pointToken, freqText)
        : QStringLiteral("Participation Magnitude @ %1 (Frequency = %2Hz) (Panels)")
            .arg(pointToken, freqText);
}

//极坐标图标题行（两组合同式恒幅值形态，模态外壳同款；频率去尾零——模态
//"417 Hz" 整数形态同构且 Hz 前保留空格（需求大图 04 既验收写法，与柱状行
//"48Hz" 两种写法并存）；"(Panels)" 尾注）
QString mPostPanelContributionPanel::chartPolarTitleLine(const QString& pointToken,
    double freq)
{
    return QStringLiteral("Participation Magnitude @ %1 (Frequency = %2 Hz) (Panels)")
        .arg(pointToken, trimFreqText(freq));
}

//%Plot 数据级换算（design D6）：贡献/总响应×100；总响应 0 防除零回退原值
//（模态 valueOf 同式）
double mPostPanelContributionPanel::percentPlotValue(double rawValue, double totalAbs)
{
    return totalAbs != 0.0 ? rawValue / totalAbs * 100.0 : rawValue;
}

//部分和红虚线 % 归一值（模态研究页同式，tasks §5.3 抽静态可测）：|partial|/
//|total|×100，总响应 0 防除零回退 0（模态版返回 0 而非原值——% 轴语义恒有界）
double mPostPanelContributionPanel::partialSumPctValue(double partialAbs,
    double totalAbs)
{
    return totalAbs != 0.0 ? partialAbs / totalAbs * 100.0 : 0.0;
}

//部分和图左轴取值（2026-11-24 裁定）：%Plot 档保留 % 归一画法（与
//partialSumPctValue 同式）；其余档原值下发，Linear/Log/dB10/dB20 变换由引擎
//按 Y1 刻度档完成
double mPostPanelContributionPanel::partialSumPlotValue(bool percentPlot,
    double valueAbs, double totalAbs)
{
    return percentPlot ? partialSumPctValue(valueAbs, totalAbs) : valueAbs;
}

//差值曲线值（模态研究页同式）：% of Response 档=|diff|/|total|×100（总响应 0
//回退 0——% 轴语义恒有界）；Scale same as Response 档=|diff| 绝对值（右轴恰域
//±10 下发，量纲随响应）
double mPostPanelContributionPanel::differenceChartValue(bool pctMode,
    double diffAbs, double totalAbs)
{
    if (pctMode) {
        return totalAbs != 0.0 ? diffAbs / totalAbs * 100.0 : 0.0;
    }
    return diffAbs;
}

//柱状 Others 聚合（模态 2026-11-18 裁定同式）：投影=非前 N 带符号投影直和；
//幅值=残差复向量 |total − Σ 前 N 原始复数|
double mPostPanelContributionPanel::barOthersValue(bool projected,
    const std::complex<double>& total,
    const std::map<QString, std::complex<double>>& panelContributions,
    const QSet<QString>& topPanels)
{
    if (projected) {
        double sum = 0.0;
        for (const auto& entry : panelContributions) {
            if (!topPanels.contains(entry.first)) {
                sum += contributionProjectedValue(total, entry.second);
            }
        }
        return sum;
    }
    std::complex<double> residual = total;
    for (const QString& panel : topPanels) {
        const auto it = panelContributions.find(panel);
        if (it != panelContributions.end()) {
            residual -= it->second;
        }
    }
    return std::abs(residual);
}

//最高贡献量截取（请求值 1~30 → 不超池深钳制；池深不足取池深——模态 qBound
//同式）
int mPostPanelContributionPanel::clampTopN(int requestedTopN, int poolSize)
{
    return qBound(1, requestedTopN, poolSize);
}

//柱状 Datum 基准线规格（投影专属四条：1/2=域顶红/灰、3/4=域底蓝/灰，仅 1/3
//带标签 In-Phase/Out-of-Phase——模态 2026-11-17 第六批②A 裁定同构；幅值态
//返回空集=不生成，spec「Datum 仅投影态」）
QVector<mPostPanelContributionPanel::BarDatumSpec>
mPostPanelContributionPanel::barDatumSpecs(bool projected, double yMin, double yMax)
{
    QVector<BarDatumSpec> specs;
    if (!projected) {
        return specs;
    }
    specs << BarDatumSpec{ yMax, QColor(255, 0, 0), "In-Phase" }
          << BarDatumSpec{ yMax, QColor(128, 128, 128), "" }
          << BarDatumSpec{ yMin, QColor(0, 0, 255), "Out-of-Phase" }
          << BarDatumSpec{ yMin, QColor(128, 128, 128), "" };
    return specs;
}

//§6.1 显示选项对话框：五语境路由（加载/研究/结果显示按当前图表类型三档）
//模态 exec 回显本语境存量档；确定经双结果回写语境缩放+公共行（应用到后续
//生成），取消不动。缩放状态按语境独立存取（互不覆盖），公共行（显示/加权/
//单位/绘图布局/设为全局）仍单份项级同步；面板语境另接语境计权通道（design
//D12 裁定①）与极坐标档集运行时联动（D12 裁定②配套）
void mPostPanelContributionPanel::onDisplayOptions()
{
    NVHDisplayCtx ctx = NVHCtx_Load;
    if (sender() == _rdOptionsBtn) {
        const int t = currentChartType();
        ctx = (t == 1) ? NVHCtx_ShowPolar : (t == 2) ? NVHCtx_Show2D
                                                     : NVHCtx_ShowBar;
    } else if (sender() == _rOptionsBtn) {
        ctx = NVHCtx_Research;
    }
    //柱状语境传当档复数分量态、极坐标语境传特征归属（design D4：面板版 true
    //=随显示下拉运行时联动，模态恒 false 静态）；语境计权通道传当语境引用
    //（design D12 裁定①——新参挂 parent 之后第 7 位）
    mNVHDisplayOptionsDlg dlg(ctx, _ctxScale[ctx], _commonOpts,
        _complexCombo->currentIndex() == 0, ctx == NVHCtx_ShowPolar, this,
        &_ctxWeighting[ctx]);
    if (dlg.exec() == QDialog::Accepted) {
        _ctxScale[ctx] = dlg.ctxScaleResult();
        //语境计权回写（design D12 裁定①）：当语境副本取对话框结果；「设为
        //全局」勾选=把当档值同步到五语境+公共行计权字段（spec 项级同步，
        //模态公共行语义兼容）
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
        //确定后一律只存档，已产出的图不动（2026-11-26 用户裁定：两个贡献量
        //外壳同改——结果显示页只有点"显示"才画图，与模态壳同规）。此处原有
        //"极坐标已产出即时补发链形态+缩放档/计权/标题"通道（design D11 接档
        //确定即生效，2026-11-20 加入），按确定即重画已产极坐标图，已撤——
        //applyPolarScaleRepublish 随之无调用方一并删除；新档/新形态随下一次
        //"显示"/"应用"产出（produceCharts 收尾 applyPolarChainForm 同款下发）
    }
}

} // namespace PostWindow

