#include "DemoMainWindow.h"

#include "MeshKernel/MxMeshEngine.h"
#include "RenderBgfx/MxBgfxViewport.h"
#include "UiShell/MxAsyncTaskRunner.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QStatusBar>
#include <QTextStream>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

using MxRender::DisplayMode;
using MxRender::FemEdgeDisplayMode;
using MxRender::MxBgfxContext;
using MxRender::StandardView;

namespace
{
    constexpr int kNodeIdRole = Qt::UserRole + 1;

    QString topoKindName(MxGeo::TopoKind kind)
    {
        switch (kind)
        {
        case MxGeo::TopoKind::Vertex: return QStringLiteral("顶点");
        case MxGeo::TopoKind::Edge:   return QStringLiteral("边");
        case MxGeo::TopoKind::Face:   return QStringLiteral("面");
        case MxGeo::TopoKind::Solid:  return QStringLiteral("实体");
        case MxGeo::TopoKind::Part:   return QStringLiteral("零件");
        default:                      return QStringLiteral("无");
        }
    }

    void pumpFrames(int rounds)
    {
        for (int i = 0; i < rounds; ++i)
        {
            QApplication::processEvents(QEventLoop::AllEvents, 30);
            MxBgfxContext::instance().renderAllViewportsNow();
        }
    }
} // namespace

DemoMainWindow::DemoMainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("MxGeoMeshViewer 几何网格渲染演示"));

    // bgfx 全局上下文必须在第一个视口创建前完成初始化
    if (!MxBgfxContext::instance().initialize())
    {
        QMessageBox::critical(nullptr, windowTitle(),
                              QStringLiteral("图形渲染初始化失败，请确认显卡驱动支持 Direct3D 11。"));
    }

    // 网格数据由宿主持有，视口只读取指针
    m_selection.instanceMeshes = &m_instanceMeshes;
    m_selection.prototypeMeshes = &m_protoMeshes;
    m_selection.protoMeshExcludedNodes = &m_protoMeshExcluded;

    m_doc.resetToEmptyAssembly(QStringLiteral("新建装配"));
    buildUi();

    MxUi::MxAsyncTaskRunner::setGlobalDefaultParent(this);
    MxUi::MxAsyncTaskRunner::setGlobalLogSink([this](const QString& line) { appendLog(line); });

    m_rendererLabel->setText(QStringLiteral("渲染后端 %1").arg(MxBgfxContext::instance().rendererName()));
    appendLog(QStringLiteral("渲染后端 %1 | %2")
                  .arg(MxBgfxContext::instance().rendererName(),
                       MxBgfxContext::instance().adapterSummary()));
    onDocumentReplaced(true);
}

DemoMainWindow::~DemoMainWindow()
{
    MxUi::MxAsyncTaskRunner::setGlobalLogSink(nullptr);
    MxUi::MxAsyncTaskRunner::setGlobalDefaultParent(nullptr);
}

// ============================================================================
// 界面
// ============================================================================
void DemoMainWindow::buildUi()
{
    m_viewport = new MxRender::MxBgfxViewport(QStringLiteral("主视图"), this);
    m_viewport->setDocument(&m_doc);
    m_viewport->setSharedSelection(&m_selection);
    setCentralWidget(m_viewport);

    connect(m_viewport, &MxRender::MxBgfxViewport::hoverHitChanged, this, &DemoMainWindow::onHoverChanged);
    connect(m_viewport, &MxRender::MxBgfxViewport::selectionChanged, this, &DemoMainWindow::onSelectionChanged);
    connect(m_viewport, &MxRender::MxBgfxViewport::statusHintRequested, this,
            [this](const QString& msg) { statusBar()->showMessage(msg, 4000); });
    connect(m_viewport, &MxRender::MxBgfxViewport::deleteSelectionRequested, this, [this] {
        std::vector<uint32_t> ids;
        for (const auto& h : m_selection.selectedHits)
            if (h.instanceNodeId != 0)
                ids.push_back(h.instanceNodeId);
        if (ids.empty())
            return;
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        if (m_doc.removeNodesAndSubtrees(ids))
        {
            for (uint32_t id : ids)
                m_instanceMeshes.erase(id);
            appendLog(QStringLiteral("已删除 %1 个零件").arg(ids.size()));
            onDocumentReplaced(false);
        }
    });

    buildToolBar();
    buildTreeDock();
    buildDisplayDock();
    buildLogDock();

    m_hoverLabel = new QLabel(this);
    m_rendererLabel = new QLabel(this);
    statusBar()->addWidget(m_hoverLabel, 1);
    statusBar()->addPermanentWidget(m_rendererLabel);
}

void DemoMainWindow::buildToolBar()
{
    auto* tb = addToolBar(QStringLiteral("常用"));
    tb->setMovable(false);
    tb->setToolButtonStyle(Qt::ToolButtonTextOnly);

    auto addAct = [&](const QString& text, const QString& tip, std::function<void()> fn) {
        QAction* a = tb->addAction(text);
        a->setToolTip(tip);
        connect(a, &QAction::triggered, this, [fn] { fn(); });
        return a;
    };

    addAct(QStringLiteral("新建"), QStringLiteral("清空当前装配"), [this] { newEmptyAssembly(); });
    addAct(QStringLiteral("打开模型"), QStringLiteral("导入 STEP / IGES / STL / OBJ / glTF / BREP 模型"),
           [this] { openModelDialog(); });
    addAct(QStringLiteral("示例装配"), QStringLiteral("加载内置行星齿轮减速器装配，含半透明观察盖"),
           [this] { loadShowcaseAssembly(); });

    auto* primBtn = new QToolButton(tb);
    primBtn->setText(QStringLiteral("基本体"));
    primBtn->setToolTip(QStringLiteral("在装配根节点下新建参数化基本体"));
    primBtn->setPopupMode(QToolButton::InstantPopup);
    auto* primMenu = new QMenu(primBtn);
    const std::pair<QString, MxGeo::PrimitiveKind> prims[] = {
        {QStringLiteral("长方体"), MxGeo::PrimitiveKind::Box},
        {QStringLiteral("圆柱体"), MxGeo::PrimitiveKind::Cylinder},
        {QStringLiteral("球体"),   MxGeo::PrimitiveKind::Sphere},
        {QStringLiteral("圆锥体"), MxGeo::PrimitiveKind::Cone},
        {QStringLiteral("圆环体"), MxGeo::PrimitiveKind::Torus},
    };
    for (const auto& p : prims)
    {
        const MxGeo::PrimitiveKind kind = p.second;
        primMenu->addAction(p.first, this, [this, kind] { addPrimitive(kind); });
    }
    primBtn->setMenu(primMenu);
    tb->addWidget(primBtn);

    tb->addSeparator();
    addAct(QStringLiteral("生成网格"), QStringLiteral("对全部可见零件并行剖分有限元网格"),
           [this] { generateMeshForAll(true); });
    addAct(QStringLiteral("清除网格"), QStringLiteral("删除当前全部网格"), [this] { clearMeshes(); });

    tb->addSeparator();
    addAct(QStringLiteral("适配"), QStringLiteral("缩放视图显示全部模型"), [this] { m_viewport->fitAll(); });
    addAct(QStringLiteral("等轴测"), QStringLiteral("切换到等轴测视图"),
           [this] { m_viewport->setStandardView(StandardView::Isometric); });
    addAct(QStringLiteral("前视"), QStringLiteral("切换到前视图"),
           [this] { m_viewport->setStandardView(StandardView::Front); });
    addAct(QStringLiteral("俯视"), QStringLiteral("切换到俯视图"),
           [this] { m_viewport->setStandardView(StandardView::Top); });
    addAct(QStringLiteral("右视"), QStringLiteral("切换到右视图"),
           [this] { m_viewport->setStandardView(StandardView::Right); });

    tb->addSeparator();
    addAct(QStringLiteral("导出 STEP"), QStringLiteral("将当前装配导出为 STEP 文件"), [this] { exportStepDialog(); });
    addAct(QStringLiteral("导出网格"), QStringLiteral("按零件导出 Abaqus / CalculiX INP 网格文件"),
           [this] { exportMeshInpDialog(); });
}

void DemoMainWindow::buildTreeDock()
{
    auto* dock = new QDockWidget(QStringLiteral("装配树"), this);
    dock->setObjectName(QStringLiteral("dockTree"));
    m_tree = new QTreeWidget(dock);
    m_tree->setHeaderLabels({QStringLiteral("名称"), QStringLiteral("网格")});
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    connect(m_tree, &QTreeWidget::itemChanged, this, &DemoMainWindow::onTreeItemChanged);
    connect(m_tree, &QTreeWidget::itemSelectionChanged, this, &DemoMainWindow::onTreeSelectionChanged);
    dock->setWidget(m_tree);
    addDockWidget(Qt::LeftDockWidgetArea, dock);
    dock->setMinimumWidth(260);
}

void DemoMainWindow::buildDisplayDock()
{
    auto* dock = new QDockWidget(QStringLiteral("显示与网格"), this);
    dock->setObjectName(QStringLiteral("dockDisplay"));
    auto* host = new QWidget(dock);
    auto* form = new QFormLayout(host);
    form->setLabelAlignment(Qt::AlignRight);

    auto& rs = m_viewport->renderSettings();

    m_displayModeCombo = new QComboBox(host);
    m_displayModeCombo->addItem(QStringLiteral("着色带边"), int(DisplayMode::ShadedWithEdges));
    m_displayModeCombo->addItem(QStringLiteral("纯着色"),   int(DisplayMode::ShadedOnly));
    m_displayModeCombo->addItem(QStringLiteral("线框"),     int(DisplayMode::Wireframe));
    m_displayModeCombo->addItem(QStringLiteral("消隐虚线"), int(DisplayMode::HiddenLineDash));
    connect(m_displayModeCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        m_viewport->renderSettings().displayMode = DisplayMode(m_displayModeCombo->currentData().toInt());
        requestRedraw();
    });
    form->addRow(QStringLiteral("几何显示"), m_displayModeCombo);

    m_orthoCheck = new QCheckBox(QStringLiteral("正交投影"), host);
    m_orthoCheck->setChecked(m_viewport->camera().isOrthographic());
    connect(m_orthoCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_viewport->camera().setOrthographic(on);
        requestRedraw();
    });
    form->addRow(QString(), m_orthoCheck);

    m_navCombo = new QComboBox(host);
    for (int i = 0; i <= int(MxRender::ViewportNavigationPreset::MiddleChordStyle); ++i)
    {
        const auto preset = MxRender::ViewportNavigationPreset(i);
        m_navCombo->addItem(MxRender::MxBgfxViewport::navigationPresetDisplayName(preset), i);
    }
    connect(m_navCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        m_viewport->setNavigationPreset(MxRender::ViewportNavigationPreset(m_navCombo->currentData().toInt()));
    });
    form->addRow(QStringLiteral("鼠标操作"), m_navCombo);

    m_pickFilterCombo = new QComboBox(host);
    m_pickFilterCombo->addItem(QStringLiteral("智能拾取"), int(MxRender::PickFilterMode::SmartAll));
    m_pickFilterCombo->addItem(QStringLiteral("仅面"),     int(MxRender::PickFilterMode::FaceOnly));
    m_pickFilterCombo->addItem(QStringLiteral("仅边"),     int(MxRender::PickFilterMode::EdgeOnly));
    m_pickFilterCombo->addItem(QStringLiteral("仅顶点"),   int(MxRender::PickFilterMode::VertexOnly));
    m_pickFilterCombo->addItem(QStringLiteral("整个零件"), int(MxRender::PickFilterMode::PartOnly));
    connect(m_pickFilterCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        m_viewport->setPickFilterMode(MxRender::PickFilterMode(m_pickFilterCombo->currentData().toInt()));
    });
    form->addRow(QStringLiteral("拾取过滤"), m_pickFilterCombo);

    m_sectionCheck = new QCheckBox(QStringLiteral("剖切显示"), host);
    connect(m_sectionCheck, &QCheckBox::toggled, this, &DemoMainWindow::applySectionPlane);
    form->addRow(QString(), m_sectionCheck);

    // ---- 网格参数 ----
    auto* meshTitle = new QLabel(QStringLiteral("网格剖分"), host);
    QFont tf = meshTitle->font();
    tf.setBold(true);
    meshTitle->setFont(tf);
    form->addRow(meshTitle);

    m_meshSizeSpin = new QDoubleSpinBox(host);
    m_meshSizeSpin->setRange(0.0, 1000.0);
    m_meshSizeSpin->setDecimals(2);
    m_meshSizeSpin->setSuffix(QStringLiteral(" mm"));
    m_meshSizeSpin->setSpecialValueText(QStringLiteral("自动"));
    m_meshSizeSpin->setValue(0.0);
    m_meshSizeSpin->setToolTip(QStringLiteral("全局最大单元尺寸，设为 0 时按每个零件尺度自动推荐"));
    form->addRow(QStringLiteral("单元尺寸"), m_meshSizeSpin);

    m_orderCombo = new QComboBox(host);
    m_orderCombo->addItem(QStringLiteral("一阶单元"), int(MxMesh::MeshElementOrder::LinearFirstOrder));
    m_orderCombo->addItem(QStringLiteral("二阶单元"), int(MxMesh::MeshElementOrder::QuadraticSecondOrder));
    form->addRow(QStringLiteral("单元阶次"), m_orderCombo);

    m_surfacePolicyCombo = new QComboBox(host);
    m_surfacePolicyCombo->addItem(QStringLiteral("全三角形"),   int(MxMesh::SurfaceMeshPolicy::PureTriangle));
    m_surfacePolicyCombo->addItem(QStringLiteral("四边形为主"), int(MxMesh::SurfaceMeshPolicy::QuadDominant));
    form->addRow(QStringLiteral("表面网格"), m_surfacePolicyCombo);

    m_volumeMeshCheck = new QCheckBox(QStringLiteral("生成四面体体网格"), host);
    m_volumeMeshCheck->setChecked(true);
    form->addRow(QString(), m_volumeMeshCheck);

    m_femEdgeCombo = new QComboBox(host);
    m_femEdgeCombo->addItem(QStringLiteral("单元边与特征边"), int(FemEdgeDisplayMode::ElementAndFeatureEdges));
    m_femEdgeCombo->addItem(QStringLiteral("仅特征边"),       int(FemEdgeDisplayMode::FeatureEdgesOnly));
    m_femEdgeCombo->addItem(QStringLiteral("不显示网格边"),   int(FemEdgeDisplayMode::NoMeshEdges));
    connect(m_femEdgeCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        m_viewport->renderSettings().femEdgeMode = FemEdgeDisplayMode(m_femEdgeCombo->currentData().toInt());
        requestRedraw();
    });
    form->addRow(QStringLiteral("网格边"), m_femEdgeCombo);

    m_showMeshCheck = new QCheckBox(QStringLiteral("显示网格"), host);
    m_showMeshCheck->setChecked(rs.showFiniteElementMesh);
    connect(m_showMeshCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_viewport->renderSettings().showFiniteElementMesh = on;
        requestRedraw();
    });
    form->addRow(QString(), m_showMeshCheck);

    m_qualityColorCheck = new QCheckBox(QStringLiteral("单元质量云图"), host);
    connect(m_qualityColorCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_viewport->renderSettings().meshQualityColorMode = on;
        requestRedraw();
    });
    form->addRow(QString(), m_qualityColorCheck);

    m_shrinkCheck = new QCheckBox(QStringLiteral("单元内缩"), host);
    connect(m_shrinkCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_viewport->renderSettings().meshShrinkEnabled = on;
        requestRedraw();
    });
    form->addRow(QString(), m_shrinkCheck);

    dock->setWidget(host);
    addDockWidget(Qt::RightDockWidgetArea, dock);
    dock->setMinimumWidth(240);
}

void DemoMainWindow::buildLogDock()
{
    auto* dock = new QDockWidget(QStringLiteral("日志"), this);
    dock->setObjectName(QStringLiteral("dockLog"));
    m_log = new QPlainTextEdit(dock);
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(2000);
    dock->setWidget(m_log);
    addDockWidget(Qt::BottomDockWidgetArea, dock);
}

// ============================================================================
// 文档操作
// ============================================================================
void DemoMainWindow::newEmptyAssembly()
{
    m_doc.resetToEmptyAssembly(QStringLiteral("新建装配"));
    clearMeshes();
    onDocumentReplaced(true);
    appendLog(QStringLiteral("已新建空装配"));
}

void DemoMainWindow::openModelDialog()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("打开模型"), QString(), MxGeo::MxAssemblyDocument::supportedCadOpenDialogFilter());
    if (!path.isEmpty())
        openModelFile(path);
}

bool DemoMainWindow::openModelFile(const QString& filePath)
{
    QString err;
    bool ok = false;
    QElapsedTimer timer;
    timer.start();

    MxUi::AsyncTaskOptions opts;
    opts.title = QStringLiteral("导入模型");
    opts.initialStage = QStringLiteral("正在读取 %1").arg(QFileInfo(filePath).fileName());
    opts.indeterminate = true;
    opts.cancellable = false;
    opts.parent = this;

    // 导入在后台线程进行，完成后再整体替换文档，界面不会卡住
    MxGeo::MxAssemblyDocument loaded;
    MxUi::runAsyncWithProgress(opts, [&](MxUi::AsyncTaskContext&) {
        ok = loaded.importCadFile(filePath, err);
        return ok;
    });

    if (!ok)
    {
        appendLog(QStringLiteral("导入失败 %1").arg(err));
        QMessageBox::warning(this, windowTitle(), QStringLiteral("导入失败\n%1").arg(err));
        return false;
    }
    m_doc = std::move(loaded);
    m_doc.bumpRevision();
    clearMeshes();
    onDocumentReplaced(true);
    appendLog(QStringLiteral("已导入 %1，共 %2 个零件实例，%3 个唯一几何原型，用时 %4 ms")
                  .arg(QFileInfo(filePath).fileName())
                  .arg(m_doc.totalLeafInstanceCount())
                  .arg(m_doc.uniquePrototypeCount())
                  .arg(timer.elapsed()));
    return true;
}

void DemoMainWindow::loadShowcaseAssembly()
{
    m_doc.buildPlanetaryGearboxShowcase();
    clearMeshes();
    onDocumentReplaced(true);
    appendLog(QStringLiteral("已加载示例装配，共 %1 个零件实例，%2 个唯一几何原型")
                  .arg(m_doc.totalLeafInstanceCount())
                  .arg(m_doc.uniquePrototypeCount()));
}

void DemoMainWindow::addPrimitive(MxGeo::PrimitiveKind kind)
{
    MxGeo::ParametricPrimitiveSpec spec;
    spec.kind = kind;
    switch (kind)
    {
    case MxGeo::PrimitiveKind::Box:      spec.p1 = 60.0; spec.p2 = 40.0; spec.p3 = 30.0; break;
    case MxGeo::PrimitiveKind::Cylinder: spec.p1 = 20.0; spec.p2 = 60.0; break;
    case MxGeo::PrimitiveKind::Sphere:   spec.p1 = 25.0; break;
    case MxGeo::PrimitiveKind::Cone:     spec.p1 = 25.0; spec.p2 = 8.0;  spec.p3 = 50.0; break;
    case MxGeo::PrimitiveKind::Torus:    spec.p1 = 35.0; spec.p2 = 8.0;  break;
    default: break;
    }

    // 新零件沿 X 方向排开，避免与已有模型重叠
    QMatrix4x4 tr;
    const MxGeo::BBox3D box = m_doc.computeSceneWorldBounds();
    if (box.isValid() && m_doc.totalLeafInstanceCount() > 0)
        tr.translate(box.maxPt.x() + 50.0f, box.center().y(), box.minPt.z());

    const int seq = m_doc.totalLeafInstanceCount() + 1;
    QString err;
    const uint32_t nodeId = m_doc.createPrimitivePart(
        m_doc.rootNodeId(), QStringLiteral("基本体_%1").arg(seq), spec, tr,
        MxGeo::MxAssemblyDocument::partColorFromLoop(static_cast<std::size_t>(seq - 1)), err);
    if (nodeId == 0)
    {
        appendLog(QStringLiteral("创建基本体失败 %1").arg(err));
        return;
    }
    onDocumentReplaced(true);
    appendLog(QStringLiteral("已创建基本体，节点编号 %1").arg(nodeId));
}

MxMesh::MeshSizingConfig DemoMainWindow::currentMeshConfig() const
{
    MxMesh::MeshSizingConfig cfg;
    const double size = m_meshSizeSpin ? m_meshSizeSpin->value() : 0.0;
    if (size <= 0.0)
    {
        cfg.autoScalePerPrototype = true;
    }
    else
    {
        cfg.globalMaxSizeMm = size;
        cfg.globalMinSizeMm = std::max(0.05, size * 0.2);
    }
    if (m_orderCombo)
        cfg.elementOrder = MxMesh::MeshElementOrder(m_orderCombo->currentData().toInt());
    if (m_surfacePolicyCombo)
        cfg.surfacePolicy = MxMesh::SurfaceMeshPolicy(m_surfacePolicyCombo->currentData().toInt());
    if (m_volumeMeshCheck)
        cfg.generateVolumeTetMesh = m_volumeMeshCheck->isChecked();
    return cfg;
}

bool DemoMainWindow::generateMeshForAll(bool showProgressDialog)
{
    if (m_doc.totalLeafInstanceCount() == 0)
    {
        appendLog(QStringLiteral("当前没有可剖分的零件"));
        return false;
    }

    const MxMesh::MeshSizingConfig cfg = currentMeshConfig();
    const MxGeo::MxAssemblyDocument docSnap = m_doc;
    std::unordered_map<uint32_t, MxMesh::PartMeshData> newMeshes;
    QString err;
    bool cancelled = false;
    QElapsedTimer timer;
    timer.start();

    MxUi::AsyncTaskOptions opts;
    opts.title = QStringLiteral("网格剖分");
    opts.initialStage = QStringLiteral("正在并行剖分 %1 个几何原型").arg(docSnap.uniquePrototypeCount());
    opts.indeterminate = true;
    opts.cancellable = true;
    opts.parent = this;
    opts.showDialogDelayMs = showProgressDialog ? 25 : 1000000;

    const bool ok = MxUi::runAsyncWithProgress(opts, [&](MxUi::AsyncTaskContext& ctx) {
        return MxMesh::MxMeshEngine::generateAssemblyMeshesParallel(docSnap, cfg, newMeshes, err, ctx.cancelFlag);
    }, &cancelled);

    if (!ok)
    {
        appendLog(cancelled ? QStringLiteral("网格剖分已取消") : QStringLiteral("网格剖分失败 %1").arg(err));
        return false;
    }

    m_instanceMeshes.clear();
    m_protoMeshExcluded.clear();
    m_protoMeshes = std::move(newMeshes);

    uint64_t nodes = 0, tris = 0, quads = 0, tets = 0;
    for (const auto& kv : m_protoMeshes)
    {
        nodes += kv.second.report.nodeCount;
        tris  += kv.second.report.triCount;
        quads += kv.second.report.quadCount;
        tets  += kv.second.report.tetCount;
    }
    appendLog(QStringLiteral("网格剖分完成，%1 个原型，节点 %2，三角形 %3，四边形 %4，四面体 %5，用时 %6 ms")
                  .arg(m_protoMeshes.size()).arg(nodes).arg(tris).arg(quads).arg(tets).arg(timer.elapsed()));
    for (const auto& kv : m_protoMeshes)
        appendLog(QStringLiteral("  原型 %1  %2").arg(kv.first).arg(kv.second.report.summaryLine()));

    m_viewport->renderSettings().showFiniteElementMesh = true;
    if (m_showMeshCheck)
        m_showMeshCheck->setChecked(true);
    refreshTree();
    requestRedraw();
    return true;
}

void DemoMainWindow::clearMeshes()
{
    m_protoMeshes.clear();
    m_instanceMeshes.clear();
    m_protoMeshExcluded.clear();
    refreshTree();
    requestRedraw();
}

void DemoMainWindow::exportStepDialog()
{
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("导出 STEP"), QStringLiteral("assembly.step"),
                                                      QStringLiteral("STEP 文件 (*.step *.stp)"));
    if (path.isEmpty())
        return;
    QString err;
    if (m_doc.exportStepFile(path, m_doc.rootNodeId(), err))
        appendLog(QStringLiteral("已导出 %1").arg(path));
    else
        appendLog(QStringLiteral("导出失败 %1").arg(err));
}

void DemoMainWindow::exportMeshInpDialog()
{
    if (m_protoMeshes.empty() && m_instanceMeshes.empty())
    {
        appendLog(QStringLiteral("请先生成网格"));
        return;
    }
    const QString dir = QFileDialog::getExistingDirectory(this, QStringLiteral("选择网格导出目录"));
    if (dir.isEmpty())
        return;

    int written = 0;
    for (const auto& nd : m_doc.nodes())
    {
        if (nd.isSubAssembly || !m_doc.isNodeEffectivelyVisible(nd.nodeId))
            continue;
        const MxMesh::PartMeshData* mesh = m_selection.resolveMeshForNode(nd.nodeId, nd.protoId);
        if (!mesh)
            continue;
        QString safeName = nd.name;
        safeName.replace(QRegularExpression(QStringLiteral(R"([\\/:*?"<>|\s])")), QStringLiteral("_"));
        const QString file = QDir(dir).filePath(QStringLiteral("%1_%2.inp").arg(safeName).arg(nd.nodeId));
        QString err;
        if (MxMesh::MxMeshEngine::exportPartMeshToInp(*mesh, m_doc.effectiveWorldMatrix(nd.nodeId), nd.name, file, err))
            ++written;
        else
            appendLog(QStringLiteral("导出 %1 失败 %2").arg(nd.name, err));
    }
    appendLog(QStringLiteral("已导出 %1 个零件网格到 %2").arg(written).arg(dir));
}

// ============================================================================
// 刷新与交互
// ============================================================================
void DemoMainWindow::onDocumentReplaced(bool fitView)
{
    m_selection.hoveredHit = MxGeo::SmartPickHit{};
    m_selection.selectedHits.clear();
    m_viewport->setDocument(&m_doc);
    MxBgfxContext::instance().syncDocumentGpuCache(m_doc);
    MxBgfxContext::instance().invalidatePickCache();
    refreshTree();
    if (fitView)
        m_viewport->fitAll();
    if (m_sectionCheck && m_sectionCheck->isChecked())
        applySectionPlane(true);
    requestRedraw();
}

void DemoMainWindow::requestRedraw()
{
    MxBgfxContext::instance().invalidatePickCache();
    MxBgfxContext::instance().requestFrame();
    m_viewport->update();
}

void DemoMainWindow::refreshTree()
{
    if (!m_tree)
        return;
    m_treeUpdating = true;
    m_tree->clear();

    std::function<void(uint32_t, QTreeWidgetItem*)> addNode = [&](uint32_t nodeId, QTreeWidgetItem* parentItem) {
        const MxGeo::AssemblyNode* nd = m_doc.node(nodeId);
        if (!nd)
            return;
        auto* item = parentItem ? new QTreeWidgetItem(parentItem) : new QTreeWidgetItem(m_tree);
        item->setText(0, nd->name);
        item->setData(0, kNodeIdRole, nd->nodeId);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(0, nd->visible ? Qt::Checked : Qt::Unchecked);
        if (!nd->isSubAssembly)
        {
            const MxMesh::PartMeshData* mesh = m_selection.resolveMeshForNode(nd->nodeId, nd->protoId);
            if (mesh)
                item->setText(1, mesh->report.tetCount > 0
                                     ? QStringLiteral("%1 四面体").arg(mesh->report.tetCount)
                                     : QStringLiteral("%1 面单元").arg(mesh->report.triCount + mesh->report.quadCount));
        }
        for (uint32_t cid : nd->childIds)
            addNode(cid, item);
    };
    addNode(m_doc.rootNodeId(), nullptr);
    m_tree->expandToDepth(1);
    m_treeUpdating = false;
}

void DemoMainWindow::onTreeItemChanged(QTreeWidgetItem* item, int column)
{
    if (m_treeUpdating || column != 0 || !item)
        return;
    const uint32_t nodeId = item->data(0, kNodeIdRole).toUInt();
    if (MxGeo::AssemblyNode* nd = m_doc.mutableNode(nodeId))
    {
        nd->visible = (item->checkState(0) == Qt::Checked);
        m_doc.bumpRevision();
        requestRedraw();
    }
}

void DemoMainWindow::onTreeSelectionChanged()
{
    if (m_treeUpdating)
        return;
    m_selection.selectedHits.clear();
    for (QTreeWidgetItem* item : m_tree->selectedItems())
    {
        const uint32_t nodeId = item->data(0, kNodeIdRole).toUInt();
        for (uint32_t id : m_doc.collectSubtreeNodeIds(nodeId))
        {
            const MxGeo::AssemblyNode* nd = m_doc.node(id);
            if (!nd || nd->isSubAssembly)
                continue;
            MxGeo::SmartPickHit hit;
            hit.instanceNodeId = nd->nodeId;
            hit.protoId = nd->protoId;
            hit.topoKind = MxGeo::TopoKind::Part;
            m_selection.selectedHits.push_back(hit);
        }
    }
    onSelectionChanged();
    requestRedraw();
}

void DemoMainWindow::onHoverChanged(const MxGeo::SmartPickHit& hit, int layer, int total)
{
    if (!hit.isValid())
    {
        m_hoverLabel->clear();
        return;
    }
    QString text = describeHit(hit);
    if (total > 1)
        text += QStringLiteral("  穿透层 %1 / %2").arg(layer + 1).arg(total);
    m_hoverLabel->setText(text);
}

void DemoMainWindow::onSelectionChanged()
{
    if (m_selection.selectedHits.empty())
        return;
    const auto& h = m_selection.selectedHits.back();
    QString msg = QStringLiteral("已选 %1 项，最后一项 %2").arg(m_selection.selectedHits.size()).arg(describeHit(h));
    if (h.topoKind == MxGeo::TopoKind::Part || h.topoKind == MxGeo::TopoKind::Solid)
    {
        const MxGeo::MassProperties mp = m_doc.computeSubtreeRigidMassProperties(h.instanceNodeId);
        msg += QStringLiteral("  体积 %1 mm³  质量 %2 kg")
                   .arg(mp.volumeMm3, 0, 'f', 1)
                   .arg(mp.massKg, 0, 'g', 5);
    }
    statusBar()->showMessage(msg, 6000);
}

QString DemoMainWindow::describeHit(const MxGeo::SmartPickHit& hit) const
{
    const MxGeo::AssemblyNode* nd = m_doc.node(hit.instanceNodeId);
    QString text = QStringLiteral("%1  %2 %3  坐标 %4, %5, %6")
                       .arg(nd ? nd->name : QStringLiteral("未知"))
                       .arg(topoKindName(hit.topoKind))
                       .arg(hit.subShapeIndex)
                       .arg(hit.worldHitPoint.x(), 0, 'f', 2)
                       .arg(hit.worldHitPoint.y(), 0, 'f', 2)
                       .arg(hit.worldHitPoint.z(), 0, 'f', 2);
    if (hit.hasAnalyticInference)
        text += QStringLiteral("  特征中心 %1, %2, %3")
                    .arg(hit.snappedWorldCenter.x(), 0, 'f', 2)
                    .arg(hit.snappedWorldCenter.y(), 0, 'f', 2)
                    .arg(hit.snappedWorldCenter.z(), 0, 'f', 2);
    return text;
}

void DemoMainWindow::applySectionPlane(bool enabled)
{
    auto& rs = m_viewport->renderSettings();
    rs.sectionEnabled = enabled;
    if (enabled)
    {
        // 法向指向被裁掉的一侧：取最接近视线方向的坐标轴，切掉靠近相机的一半，切面正对观察者
        const QVector3D toCamera = -m_viewport->camera().forwardDir();
        const float ax = std::abs(toCamera.x()), ay = std::abs(toCamera.y()), az = std::abs(toCamera.z());
        QVector3D n(0.0f, 0.0f, toCamera.z() >= 0.0f ? 1.0f : -1.0f);
        if (ax >= ay && ax >= az)
            n = QVector3D(toCamera.x() >= 0.0f ? 1.0f : -1.0f, 0.0f, 0.0f);
        else if (ay >= ax && ay >= az)
            n = QVector3D(0.0f, toCamera.y() >= 0.0f ? 1.0f : -1.0f, 0.0f);
        const MxGeo::BBox3D box = m_doc.computeSceneWorldBounds();
        rs.sectionNormal = n;
        rs.sectionOffset = box.isValid() ? QVector3D::dotProduct(n, box.center()) : 0.0f;
    }
    requestRedraw();
}

void DemoMainWindow::appendLog(const QString& text)
{
    if (!m_log)
        return;
    m_log->appendPlainText(QStringLiteral("[%1] %2").arg(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")), text));
}

// ============================================================================
// 命令行自检：加载示例、截图、剖分网格、再截图，输出报告
// ============================================================================
int DemoMainWindow::runSelfTest(const QString& outDir)
{
    QDir().mkpath(outDir);
    QStringList report;
    int failures = 0;
    auto check = [&](const QString& name, bool ok, const QString& detail) {
        report << QStringLiteral("[%1] %2  %3").arg(ok ? QStringLiteral("PASS") : QStringLiteral("FAIL"), name, detail);
        if (!ok)
            ++failures;
    };

    pumpFrames(6);
    check(QStringLiteral("渲染初始化"), MxBgfxContext::instance().isInitialized(),
          MxBgfxContext::instance().rendererName());

    loadShowcaseAssembly();
    m_viewport->setStandardView(StandardView::Isometric);
    m_viewport->fitAll();
    pumpFrames(10);
    const QImage geoImg = m_viewport->grabFramebufferImage();
    const bool geoSaved = !geoImg.isNull() && geoImg.save(QDir(outDir).filePath(QStringLiteral("01_geometry.png")));
    check(QStringLiteral("几何渲染截图"), geoSaved,
          QStringLiteral("%1x%2，零件 %3，原型 %4")
              .arg(geoImg.width()).arg(geoImg.height())
              .arg(m_doc.totalLeafInstanceCount()).arg(m_doc.uniquePrototypeCount()));

    const bool meshOk = generateMeshForAll(false);
    uint64_t tets = 0, inverted = 0;
    for (const auto& kv : m_protoMeshes)
    {
        tets += kv.second.report.tetCount;
        inverted += kv.second.report.invertedElementCount;
    }
    check(QStringLiteral("网格剖分"), meshOk && tets > 0 && inverted == 0,
          QStringLiteral("原型 %1，四面体 %2，翻转单元 %3").arg(m_protoMeshes.size()).arg(tets).arg(inverted));

    pumpFrames(10);
    const QImage meshImg = m_viewport->grabFramebufferImage();
    const bool meshSaved = !meshImg.isNull() && meshImg.save(QDir(outDir).filePath(QStringLiteral("02_mesh.png")));
    check(QStringLiteral("网格渲染截图"), meshSaved, QStringLiteral("%1x%2").arg(meshImg.width()).arg(meshImg.height()));

    m_sectionCheck->setChecked(true);
    m_qualityColorCheck->setChecked(true);
    pumpFrames(10);
    const QImage secImg = m_viewport->grabFramebufferImage();
    const bool secSaved = !secImg.isNull() && secImg.save(QDir(outDir).filePath(QStringLiteral("03_section_quality.png")));
    check(QStringLiteral("剖切与质量云图截图"), secSaved, QStringLiteral("%1x%2").arg(secImg.width()).arg(secImg.height()));

    const QPoint center(m_viewport->width() / 2, m_viewport->height() / 2);
    const MxGeo::SmartPickHit hit = m_viewport->performSmartPickAt(center);
    check(QStringLiteral("视口中心拾取"), hit.isValid(), hit.isValid() ? describeHit(hit) : QStringLiteral("未命中"));

    const QString stepPath = QDir(outDir).filePath(QStringLiteral("showcase_roundtrip.step"));
    QString stepErr;
    const bool stepOk = m_doc.exportStepFile(stepPath, m_doc.rootNodeId(), stepErr);
    MxGeo::MxAssemblyDocument reread;
    QString readErr;
    const bool rereadOk = stepOk && reread.importCadFile(stepPath, readErr);
    check(QStringLiteral("STEP 导出再导入"), rereadOk && reread.totalLeafInstanceCount() == m_doc.totalLeafInstanceCount(),
          QStringLiteral("导出零件 %1，回读零件 %2 %3")
              .arg(m_doc.totalLeafInstanceCount()).arg(reread.totalLeafInstanceCount()).arg(stepErr + readErr));

    report << QStringLiteral("SUMMARY: %1 FAIL").arg(failures);
    QFile f(QDir(outDir).filePath(QStringLiteral("self_test_report.txt")));
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
    {
        QTextStream ts(&f);
        ts.setCodec("UTF-8");
        for (const QString& line : report)
            ts << line << '\n';
    }
    return failures == 0 ? 0 : 1;
}
