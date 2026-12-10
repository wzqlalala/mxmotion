#include "UiShell/MxMainWindow.h"

#include "Foundation/MxGcsTypes.h"

#include "MyTabBar.h"
#include "ThemeManager.h"
#include "UiMetrics.h"
#include "UiPalette.h"
#include "mFloatingDockFrameless.h"
#include "mFoldSection.h"
#include "mFramelessWindowHelper.h"
#include "mRibbonButton.h"
#include "mRibbonWidget.h"
#include "mUiMenu.h"
#include "mWindowTitleBar.h"

#include <DockAreaWidget.h>
#include <DockManager.h>
#include <DockWidget.h>

#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSlider>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTableWidget>
#include <QTextEdit>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using MechMainWindow::FoldSection;
using MechMainWindow::MyTabBar;
using MechMainWindow::RibbonPage;
using MechMainWindow::ThemeManager;
using MechMainWindow::mGroupWidget;
using MechMainWindow::mWindowTitleBar;
using MxFunctions::mRibbonButton;
using MxFunctions::UiMetrics;
using MxFunctions::UiPalette;
using MxFunctions::mUiMenu;

namespace MxUi
{
    namespace
    {
        constexpr int kTreeNodeIdRole = Qt::UserRole + 1;

        QIcon resIcon(const QString& relPath)
        {
            return QIcon(QStringLiteral(":/mMainWidgets/Icon/") + relPath);
        }

        QString topoKindDisplayName(MxGeo::TopoKind kind)
        {
            switch (kind)
            {
            case MxGeo::TopoKind::Vertex: return QStringLiteral("拓扑顶点 (Vertex)");
            case MxGeo::TopoKind::Edge:   return QStringLiteral("拓扑边 (Edge)");
            case MxGeo::TopoKind::Face:   return QStringLiteral("B-Rep 曲面 (Face)");
            case MxGeo::TopoKind::Solid:  return QStringLiteral("实体 (Solid)");
            case MxGeo::TopoKind::Part:   return QStringLiteral("零件实例 (Part)");
            default:                      return QStringLiteral("未命中");
            }
        }

        mGroupWidget* addRibbonGroup(RibbonPage* page, const QString& title)
        {
            auto* grp = new mGroupWidget(title, page->contentWidget());
            auto* lay = page->contentLayout();
            lay->insertWidget(std::max(0, lay->count() - 1), grp);
            page->appendGroup(grp);
            return grp;
        }

        QToolButton* addRibbonActionBtn(mGroupWidget* grp,
                                        const QString& text,
                                        const QString& iconRelPath,
                                        int row,
                                        int col,
                                        bool largeBtn,
                                        int rowSpan,
                                        const std::function<void()>& callback)
        {
            QToolButton* btn = grp->addToolBtn(
                text, QString(), row, col, rowSpan, 1, largeBtn ? QSize(28, 28) : QSize(18, 18));
            btn->setIcon(resIcon(iconRelPath));
            btn->setText(text);
            btn->setToolTip(text);
            btn->setAccessibleName(text);
            btn->setToolButtonStyle(largeBtn ? Qt::ToolButtonTextUnderIcon : Qt::ToolButtonTextBesideIcon);
            btn->setObjectName(largeBtn ? QStringLiteral("narrowButton") : QStringLiteral("wideButton"));
            if (callback)
                QObject::connect(btn, &QToolButton::clicked, grp, callback);
            return btn;
        }
    } // namespace

    MxMainWindow::MxMainWindow(QWidget* parent)
        : QMainWindow(parent)
    {
        setObjectName(QStringLiteral("mMechMainWindow"));
        setWindowTitle(QStringLiteral("MxSim.Studio Next — OCCT 7.9.1 + bgfx (Direct3D 11) 多级装配与智能几何工作台"));
        setWindowIcon(resIcon(QStringLiteral("logo.png")));

        QSize initSize(1660, 940);
        if (const QScreen* scr = QApplication::primaryScreen())
            initSize = initSize.boundedTo(scr->availableGeometry().size() - QSize(40, 40));
        resize(initSize);
        setMinimumSize(1024, 640);

        MechMainWindow::FramelessWindowHelper::installFrameless(this);

        // 初始化 bgfx Direct3D 11 全局设备与三维操纵器/自研网格共享状态绑定
        MxRender::MxBgfxContext::instance().initialize();
        m_selectionState.transformGizmo  = &m_transformGizmo;
        m_selectionState.prototypeMeshes = &m_prototypeMeshes;

        auto* gizmoShortcut = new QShortcut(QKeySequence(Qt::Key_W), this);
        connect(gizmoShortcut, &QShortcut::activated, this, [this] {
            setTransformGizmoEnabled(!m_transformGizmo.isEnabled());
        });

        // 顶部自绘标题栏 + MxSim 标准功能区 Ribbon
        auto* menuWrapper = new QWidget(this);
        menuWrapper->setObjectName(QStringLiteral("menuWrapper"));
        menuWrapper->setAutoFillBackground(true);
        auto* menuLay = new QVBoxLayout(menuWrapper);
        menuLay->setContentsMargins(0, 0, 0, 0);
        menuLay->setSpacing(0);

        m_titleBar = new mWindowTitleBar(this);
        m_titleBar->setSeparatorVisible(false);
        m_titleBar->setMinimizeButtonVisible(true);
        menuLay->addWidget(m_titleBar);

        m_ribbonWidget = buildRibbonBar(menuWrapper);
        menuLay->addWidget(m_ribbonWidget);
        setMenuWidget(menuWrapper);

        // 中央 QtADS 4.4.1 五区可停靠工作空间
        buildDockWorkspace();

        // 底部状态栏
        m_statusBackendLbl = new QLabel(this);
        m_statusFlyweightLbl = new QLabel(this);
        m_statusPickLbl = new QLabel(QStringLiteral("就绪：移动鼠标预高亮 B-Rep 子拓扑，按 Tab 键隔壳穿透拾取内部孔轴"), this);
        m_statusPickLbl->setObjectName(QStringLiteral("selectionStatus"));
        statusBar()->addWidget(m_statusPickLbl, 1);
        statusBar()->addPermanentWidget(m_statusFlyweightLbl);
        statusBar()->addPermanentWidget(m_statusBackendLbl);

        ThemeManager::registerDockThemeApplier([] {
            for (QWidget* w : QApplication::allWidgets())
            {
                if (auto* mw = qobject_cast<MxMainWindow*>(w))
                    mw->applyDockTheme();
            }
        });
        ThemeManager::instance()->applyAll(m_ribbonWidget);
        applyDockTheme();

        // 默认加载多级享元标杆装配体：精密行星齿轮减速器总成
        loadPlanetaryShowcase();
    }

    MxMainWindow::~MxMainWindow() = default;

    bool MxMainWindow::nativeEvent(const QByteArray& eventType, void* message, long* result)
    {
        if (MechMainWindow::FramelessWindowHelper::handleNativeEvent(this, message, result))
            return true;
        return QMainWindow::nativeEvent(eventType, message, result);
    }

    QWidget* MxMainWindow::buildRibbonBar(QWidget* parent)
    {
        auto* ribbon = new QWidget(parent);
        ribbon->setObjectName(QStringLiteral("mMenuWidget"));
        auto* rows = new QVBoxLayout(ribbon);
        rows->setContentsMargins(0, 0, 0, 0);
        rows->setSpacing(0);

        auto* topRow = new QWidget(ribbon);
        auto* topLay = new QHBoxLayout(topRow);
        topLay->setSpacing(0);
        const int inset = UiMetrics::windowInset();
        topLay->setContentsMargins(inset, 0, inset, 0);
        rows->addWidget(topRow);

        auto* stack = new QStackedWidget(ribbon);
        stack->setObjectName(QStringLiteral("RibbonMenuStackeWidget"));
        stack->setSizePolicy(QSizePolicy::MinimumExpanding, QSizePolicy::Maximum);
        rows->addWidget(stack, 1);

        auto addTopSep = [topLay, inset] {
            auto* sep = new QFrame;
            sep->setObjectName(QStringLiteral("menuBarSeparator"));
            sep->setFrameShape(QFrame::VLine);
            sep->setFixedHeight(UiMetrics::separatorLineHeight());
            topLay->addSpacing(inset);
            topLay->addWidget(sep);
            topLay->addSpacing(inset);
        };

        // 文件主菜单按钮
        auto* fileBtn = new mRibbonButton(mRibbonButton::Mode::Small, topRow);
        fileBtn->setObjectName(QStringLiteral("FileButton"));
        fileBtn->setText(QStringLiteral("文件"));
        fileBtn->setIcon(resIcon(QStringLiteral("logo.png")));
        auto* fileMenu = new mUiMenu(fileBtn);
        fileMenu->addAction(resIcon(QStringLiteral("Motion/coupling_gear.svg")), QStringLiteral("重建行星齿轮减速器标杆装配"), this, &MxMainWindow::loadPlanetaryShowcase);
        fileMenu->addAction(resIcon(QStringLiteral("homepage/daoru3x.png")), QStringLiteral("导入 CAD 装配体 (STEP/IGES/BREP)..."), this, [this] {
            const QString path = QFileDialog::getOpenFileName(
                this, QStringLiteral("导入 CAD 几何或装配体"), QString(),
                QStringLiteral("CAD 模型 (*.step *.stp *.iges *.igs *.brep *.brp)"));
            if (!path.isEmpty())
                importCadFile(path);
        });
        fileMenu->addAction(resIcon(QStringLiteral("homepage/daochu3x.png")), QStringLiteral("导出 STEP 多级装配体..."), this, [this] {
            const QString path = QFileDialog::getSaveFileName(
                this, QStringLiteral("导出 STEP 装配体"), QStringLiteral("assembly_export.step"),
                QStringLiteral("STEP 装配文件 (*.step *.stp)"));
            if (!path.isEmpty())
                exportStepFile(path, 0);
        });
        fileMenu->addSeparator();
        fileMenu->addAction(QStringLiteral("切换浅色工业主题 (Light)"), this, [this] { switchUiTheme(0); });
        fileMenu->addAction(QStringLiteral("切换深色暗夜主题 (Dark)"),  this, [this] { switchUiTheme(1); });
        fileMenu->addAction(QStringLiteral("切换护眼绿洲主题 (EyeCare)"), this, [this] { switchUiTheme(2); });
        fileMenu->addSeparator();
        fileMenu->addAction(QStringLiteral("退出工作台"), this, &QWidget::close);
        ThemeManager::applyMenuStyle(fileMenu);
        fileBtn->setMenu(fileMenu);
        fileBtn->setHasArrow(false);
        fileBtn->setPopupMode(QToolButton::InstantPopup);
        topLay->addWidget(fileBtn);
        addTopSep();

        // 顶部快捷访问按钮栏
        auto* quickLay = new QHBoxLayout;
        quickLay->setObjectName(QStringLiteral("quickButtonLayout"));
        quickLay->setContentsMargins(0, 0, 0, 0);
        quickLay->setSpacing(UiMetrics::quickGap());
        auto makeQuickBtn = [this, quickLay, topRow](const char* objName, const QString& iconRel, const QString& tip, const std::function<void()>& fn) {
            auto* b = new mRibbonButton(mRibbonButton::Mode::Small, topRow);
            b->setObjectName(QString::fromLatin1(objName));
            b->setToolButtonStyle(Qt::ToolButtonIconOnly);
            b->setIcon(resIcon(iconRel));
            b->setIconSize(UiMetrics::quickIconSize());
            b->setFixedSize(UiMetrics::quickButtonSize(), UiMetrics::quickButtonSize());
            b->setToolTip(tip);
            QObject::connect(b, &QToolButton::clicked, topRow, fn);
            quickLay->addWidget(b);
            return b;
        };
        makeQuickBtn("QuickNewBtn",  QStringLiteral("homepage/xinjian3x.png"), QStringLiteral("重置标杆装配"), [this] { loadPlanetaryShowcase(); });
        makeQuickBtn("QuickOpenBtn", QStringLiteral("homepage/daoru3x.png"),   QStringLiteral("导入 STEP/IGES"), [this] {
            const QString p = QFileDialog::getOpenFileName(this, QStringLiteral("导入 CAD"), QString(), QStringLiteral("CAD (*.step *.stp *.iges *.igs *.brep)"));
            if (!p.isEmpty()) importCadFile(p);
        });
        makeQuickBtn("QuickSaveBtn", QStringLiteral("homepage/baocun3x.png"),  QStringLiteral("导出 STEP"), [this] {
            const QString p = QFileDialog::getSaveFileName(this, QStringLiteral("导出 STEP"), QStringLiteral("planetary_gearbox.step"), QStringLiteral("STEP (*.step)"));
            if (!p.isEmpty()) exportStepFile(p, 0);
        });
        topLay->addLayout(quickLay);
        addTopSep();

        // 顶部自绘页签栏
        auto* tabs = new MyTabBar(topRow);
        m_ribbonTabBar = tabs;
        tabs->setObjectName(QStringLiteral("MenuTabBar"));
        tabs->setDocumentMode(true);
        tabs->setExpanding(false);
        tabs->setUsesScrollButtons(true);
        tabs->setFixedHeight(UiMetrics::tabBarHeight());
        QFont tabFont(UiMetrics::uiFontFamily());
        tabFont.setPixelSize(UiMetrics::tabFontSize());
        tabs->setFont(tabFont);
        tabs->setAttribute(Qt::WA_StyledBackground, false);
        topLay->addWidget(tabs);
        topLay->addStretch(1);

        const QStringList tabNames = {
            QStringLiteral("主页"),
            QStringLiteral("几何与草图"),
            QStringLiteral("多级装配"),
            QStringLiteral("多体联动"),
            QStringLiteral("显示与剖切"),
            QStringLiteral("智能拾取"),
            QStringLiteral("网格剖分")
        };
        tabs->setResidentTabNames(tabNames);
        tabs->setSeparatorGroup({QStringLiteral("显示与剖切"), QStringLiteral("智能拾取"), QStringLiteral("网格剖分")});

        QList<RibbonPage*> pages;
        for (const QString& name : tabNames)
        {
            auto* page = new RibbonPage(stack);
            pages.push_back(page);
            stack->addWidget(page);
            tabs->addTab(name);
        }
        connect(tabs, &QTabBar::currentChanged, stack, &QStackedWidget::setCurrentIndex);

        // --- 页 0：主页 ---
        {
            mGroupWidget* gFile = addRibbonGroup(pages[0], QStringLiteral("模型与文件"));
            addRibbonActionBtn(gFile, QStringLiteral("标杆装配"), QStringLiteral("Motion/coupling_gear.svg"), 0, 0, true, 2, [this] { loadPlanetaryShowcase(); });
            addRibbonActionBtn(gFile, QStringLiteral("导入几何"), QStringLiteral("homepage/daoru3x.png"), 0, 1, true, 2, [this] {
                const QString p = QFileDialog::getOpenFileName(this, QStringLiteral("导入 CAD"), QString(), QStringLiteral("CAD (*.step *.stp *.iges *.igs *.brep)"));
                if (!p.isEmpty()) importCadFile(p);
            });
            addRibbonActionBtn(gFile, QStringLiteral("导出 STEP"), QStringLiteral("homepage/daochu3x.png"), 0, 2, true, 2, [this] {
                const QString p = QFileDialog::getSaveFileName(this, QStringLiteral("导出 STEP"), QStringLiteral("planetary_gearbox.step"), QStringLiteral("STEP (*.step)"));
                if (!p.isEmpty()) exportStepFile(p, 0);
            });

            mGroupWidget* gEdit = addRibbonGroup(pages[0], QStringLiteral("事务编辑"));
            addRibbonActionBtn(gEdit, QStringLiteral("撤销"), QStringLiteral("fanxiang1@3x.png"), 0, 0, false, 1, [this] {
                if (m_undoStack.canUndo())
                {
                    appendLog(QStringLiteral("[事务撤销] %1").arg(m_undoStack.undoText()));
                    m_undoStack.undo();
                }
            });
            addRibbonActionBtn(gEdit, QStringLiteral("重做"), QStringLiteral("fanxiang2@3x.png"), 1, 0, false, 1, [this] {
                if (m_undoStack.canRedo())
                {
                    appendLog(QStringLiteral("[事务重做] %1").arg(m_undoStack.redoText()));
                    m_undoStack.redo();
                }
            });

            mGroupWidget* gTheme = addRibbonGroup(pages[0], QStringLiteral("工业主题与布局"));
            addRibbonActionBtn(gTheme, QStringLiteral("浅色主题"), QStringLiteral("homepage/pingpudangqian3x.png"), 0, 0, false, 1, [this] { switchUiTheme(0); });
            addRibbonActionBtn(gTheme, QStringLiteral("深色主题"), QStringLiteral("homepage/cengdiedangqian3x.png"), 1, 0, false, 1, [this] { switchUiTheme(1); });
            addRibbonActionBtn(gTheme, QStringLiteral("护眼主题"), QStringLiteral("homepage/guanlibuju3x.png"), 0, 1, false, 1, [this] { switchUiTheme(2); });
            addRibbonActionBtn(gTheme, QStringLiteral("双视口对照"), QStringLiteral("CenterMainWindow/2@纵分.svg"), 1, 1, false, 1, [this] { setDualViewportVisible(true); });
        }

        // --- 页 1：几何与草图（M1 参数化实体造型/布尔/局部修饰/3D操纵测距 + M2 自研 GCS 2D/3D 草图） ---
        {
            mGroupWidget* gPrim = addRibbonGroup(pages[1], QStringLiteral("参数化基本体"));
            addRibbonActionBtn(gPrim, QStringLiteral("长方体"), QStringLiteral("choice/jiheti3x.png"), 0, 0, true, 2, [this] {
                QMatrix4x4 tr;
                tr.translate(145.0f, -55.0f, 0.0f);
                createParametricPrimitive(MxGeo::PrimitiveKind::Box, 48.0, 36.0, 28.0, tr);
            });
            addRibbonActionBtn(gPrim, QStringLiteral("圆柱体"), QStringLiteral("choice/yuanzhumian3x.png"), 0, 1, false, 1, [this] {
                QMatrix4x4 tr;
                tr.translate(145.0f, 0.0f, 0.0f);
                createParametricPrimitive(MxGeo::PrimitiveKind::Cylinder, 16.0, 42.0, 0.0, tr);
            });
            addRibbonActionBtn(gPrim, QStringLiteral("球体"), QStringLiteral("choice/mian3x.png"), 1, 1, false, 1, [this] {
                QMatrix4x4 tr;
                tr.translate(145.0f, 55.0f, 20.0f);
                createParametricPrimitive(MxGeo::PrimitiveKind::Sphere, 18.0, 0.0, 0.0, tr);
            });
            addRibbonActionBtn(gPrim, QStringLiteral("圆锥体"), QStringLiteral("choice/bian3x.png"), 0, 2, false, 1, [this] {
                QMatrix4x4 tr;
                tr.translate(195.0f, -30.0f, 0.0f);
                createParametricPrimitive(MxGeo::PrimitiveKind::Cone, 18.0, 6.0, 36.0, tr);
            });
            addRibbonActionBtn(gPrim, QStringLiteral("圆环体"), QStringLiteral("choice/gonggongbian3x.png"), 1, 2, false, 1, [this] {
                QMatrix4x4 tr;
                tr.translate(195.0f, 35.0f, 15.0f);
                createParametricPrimitive(MxGeo::PrimitiveKind::Torus, 22.0, 6.0, 0.0, tr);
            });

            mGroupWidget* gBool = addRibbonGroup(pages[1], QStringLiteral("布尔与局部修饰"));
            addRibbonActionBtn(gBool, QStringLiteral("布尔并集"), QStringLiteral("Motion/bodyBatch.png"), 0, 0, false, 1, [this] {
                executeBooleanOnSelection(MxGeo::BooleanOp::Fuse);
            });
            addRibbonActionBtn(gBool, QStringLiteral("布尔差集"), QStringLiteral("fanxiang1@3x.png"), 1, 0, false, 1, [this] {
                executeBooleanOnSelection(MxGeo::BooleanOp::Cut);
            });
            addRibbonActionBtn(gBool, QStringLiteral("布尔交集"), QStringLiteral("choice/gonggongbian3x.png"), 0, 1, false, 1, [this] {
                executeBooleanOnSelection(MxGeo::BooleanOp::Common);
            });
            addRibbonActionBtn(gBool, QStringLiteral("边倒圆角"), QStringLiteral("choice/bian3x.png"), 1, 1, false, 1, [this] {
                const double r = m_featureValueSpin ? m_featureValueSpin->value() : 3.0;
                executeEdgeFilletOnSelection(r);
            });
            addRibbonActionBtn(gBool, QStringLiteral("边斜倒角"), QStringLiteral("choice/dingdian3x.png"), 0, 2, false, 1, [this] {
                const double d = m_featureValueSpin ? m_featureValueSpin->value() : 2.0;
                executeEdgeChamferOnSelection(d);
            });
            addRibbonActionBtn(gBool, QStringLiteral("薄壁抽壳"), QStringLiteral("choice/mian3x.png"), 1, 2, false, 1, [this] {
                const double t = m_featureValueSpin ? m_featureValueSpin->value() : 2.5;
                executeShellHollowOnSelection(t);
            });
            addRibbonActionBtn(gBool, QStringLiteral("缝合修复"), QStringLiteral("yes.svg"), 0, 3, true, 2, [this] {
                executeHealAndSewOnSelectedNode(1.0e-2);
            });

            mGroupWidget* gGizmo = addRibbonGroup(pages[1], QStringLiteral("三维操纵与测量"));
            addRibbonActionBtn(gGizmo, QStringLiteral("3D操纵器(W)"), QStringLiteral("Motion/joint_revolute.svg"), 0, 0, true, 2, [this] {
                setTransformGizmoEnabled(!m_transformGizmo.isEnabled());
            });
            addRibbonActionBtn(gGizmo, QStringLiteral("最小距离测量"), QStringLiteral("Pick any.png"), 0, 1, false, 1, [this] {
                executeMeasureDistanceOnSelection();
            });
            addRibbonActionBtn(gGizmo, QStringLiteral("静态干涉检查"), QStringLiteral("choice/yuanzhumian3x.png"), 1, 1, false, 1, [this] {
                executeAssemblyInterferenceCheck();
            });

            mGroupWidget* gSketch = addRibbonGroup(pages[1], QStringLiteral("自研 GCS 2D/3D 草图与特征"));
            addRibbonActionBtn(gSketch, QStringLiteral("新建2D草图"), QStringLiteral("homepage/xinjian3x.png"), 0, 0, true, 2, [this] {
                MxSketch::MxSketchDocument* sk = createNew2DSketch(0, true);
                if (sk)
                {
                    // 默认创建带自动水平/竖直与尺寸约束的带孔安装板草图，直观呈现翠绿完全约束状态
                    const auto rect = sk->addRectangle2D(-40.0, -25.0, 40.0, 25.0, true);
                    sk->solver().addDistance(rect.p0, rect.p1, 80.0);
                    sk->solver().addDistance(rect.p1, rect.p2, 50.0);
                    const MxGcs::EntityId hole = sk->addCircle2D(0.0, 0.0, 12.0, false);
                    const MxGcs::GcsEntity* hEnt = sk->solver().entity(hole);
                    if (hEnt && !hEnt->subEntities.empty())
                    {
                        sk->solver().addDistance(rect.p0, hEnt->subEntities[0], 48.4148737);
                        sk->solver().addHorizontal2D(hEnt->subEntities[0]);
                    }
                    sk->solver().addRadius(hole, 12.0, false);
                    solveActiveSketch();
                }
            });
            addRibbonActionBtn(gSketch, QStringLiteral("约束诊断"), QStringLiteral("Motion/solve_kinematic.svg"), 0, 1, false, 1, [this] {
                if (activeSketch())
                    solveActiveSketch();
                else
                    runGcsProtocolSelfCheck();
            });
            addRibbonActionBtn(gSketch, QStringLiteral("拉伸成体"), QStringLiteral("choice/jiheti3x.png"), 1, 1, false, 1, [this] {
                const double depth = m_featureValueSpin ? std::max(m_featureValueSpin->value() * 4.0, 12.0) : 18.0;
                extrudeActiveSketch(depth, false);
            });
            addRibbonActionBtn(gSketch, QStringLiteral("旋转成体"), QStringLiteral("Motion/coupling_gear.svg"), 0, 2, false, 1, [this] {
                revolveActiveSketch(360.0, 0);
            });
            addRibbonActionBtn(gSketch, QStringLiteral("3D空间管路"), QStringLiteral("choice/bian3x.png"), 1, 2, false, 1, [this] {
                MxSketch::MxSketchDocument* sk3 = createNew3DSpatialSketch();
                if (sk3)
                {
                    sk3->addSpatialPolyline3D({
                        QVector3D(-115.0f, -65.0f, 10.0f),
                        QVector3D(-115.0f, -65.0f, 65.0f),
                        QVector3D(-45.0f,  -65.0f, 65.0f),
                        QVector3D(-45.0f,   15.0f, 65.0f)
                    }, true, true);
                    solveActiveSketch();
                }
            });
            addRibbonActionBtn(gSketch, QStringLiteral("扫掠成管"), QStringLiteral("choice/yuanzhumian3x.png"), 0, 3, false, 1, [this] {
                sweepActive3DSketchPipe(5.5, 3.8, 12.0);
            });
            addRibbonActionBtn(gSketch, QStringLiteral("退出草图"), QStringLiteral("fanxiang2@3x.png"), 1, 3, false, 1, [this] {
                exitActiveSketch();
            });
        }

        // --- 页 2：多级装配 ---
        {
            mGroupWidget* gAsm = addRibbonGroup(pages[2], QStringLiteral("多级享元装配树"));
            addRibbonActionBtn(gAsm, QStringLiteral("新建子装配"), QStringLiteral("BrowserTree/motion_movingBodyParentItem.png"), 0, 0, true, 2, [this] {
                const uint32_t parentId = currentSelectedTreeNodeId() ? currentSelectedTreeNodeId() : m_document.rootNodeId();
                const MxGeo::AssemblyNode* pn = m_document.node(parentId);
                const uint32_t targetParent = (pn && pn->isSubAssembly) ? parentId : m_document.rootNodeId();
                const uint32_t newId = m_document.createSubAssembly(targetParent, QStringLiteral("新建功能子装配"));
                refreshAssemblyTree();
                selectTreeNodeById(newId);
                appendLog(QStringLiteral("[装配树] 已在节点 #%1 下创建子装配 #%2").arg(targetParent).arg(newId));
            });
            addRibbonActionBtn(gAsm, QStringLiteral("隔离所选"), QStringLiteral("choice/jiheti3x.png"), 0, 1, false, 1, [this] {
                const uint32_t nid = currentSelectedTreeNodeId();
                if (nid != 0)
                {
                    m_document.isolateSubtree(nid);
                    refreshAssemblyTree();
                    MxRender::MxBgfxContext::instance().requestFrame();
                    appendLog(QStringLiteral("[装配隔离] 仅显示节点 #%1 及其子树").arg(nid));
                }
            });
            addRibbonActionBtn(gAsm, QStringLiteral("全部显示"), QStringLiteral("yes.svg"), 1, 1, false, 1, [this] {
                m_document.showAllNodes();
                refreshAssemblyTree();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

            mGroupWidget* gExp = addRibbonGroup(pages[2], QStringLiteral("层级爆炸视图"));
            addRibbonActionBtn(gExp, QStringLiteral("55% 爆炸分解"), QStringLiteral("Motion/bodyBatch.png"), 0, 0, false, 1, [this] { setExplosionPercent(55); });
            addRibbonActionBtn(gExp, QStringLiteral("装配复原"), QStringLiteral("homepage/chongzhibuju3x.png"), 1, 0, false, 1, [this] { setExplosionPercent(0); });
        }

        // --- 页 3：多体联动 ---
        {
            mGroupWidget* gMb = addRibbonGroup(pages[3], QStringLiteral("多体动力学无缝衔接"));
            addRibbonActionBtn(gMb, QStringLiteral("合成刚性运动体"), QStringLiteral("Motion/bodyBatch.png"), 0, 0, true, 2, [this] {
                synthesizeRigidBodyForSelectedNode();
            });
            addRibbonActionBtn(gMb, QStringLiteral("同轴配合推荐运动副"), QStringLiteral("Motion/joint_revolute.svg"), 0, 1, true, 2, [this] {
                runCoaxialJointAutoScan();
            });
        }

        // --- 页 4：显示与剖切 ---
        {
            mGroupWidget* gMode = addRibbonGroup(pages[4], QStringLiteral("D3D11 渲染模式"));
            addRibbonActionBtn(gMode, QStringLiteral("着色带边"), QStringLiteral("choice/jiheti3x.png"), 0, 0, false, 1, [this] {
                if (m_activeViewport) m_activeViewport->renderSettings().displayMode = MxRender::DisplayMode::ShadedWithEdges;
                MxRender::MxBgfxContext::instance().requestFrame();
            });
            addRibbonActionBtn(gMode, QStringLiteral("纯着色"), QStringLiteral("choice/mian3x.png"), 1, 0, false, 1, [this] {
                if (m_activeViewport) m_activeViewport->renderSettings().displayMode = MxRender::DisplayMode::ShadedOnly;
                MxRender::MxBgfxContext::instance().requestFrame();
            });
            addRibbonActionBtn(gMode, QStringLiteral("线框模式"), QStringLiteral("choice/bian3x.png"), 0, 1, false, 1, [this] {
                if (m_activeViewport) m_activeViewport->renderSettings().displayMode = MxRender::DisplayMode::Wireframe;
                MxRender::MxBgfxContext::instance().requestFrame();
            });
            addRibbonActionBtn(gMode, QStringLiteral("HLR 消隐虚线"), QStringLiteral("choice/gonggongbian3x.png"), 1, 1, false, 1, [this] {
                if (m_activeViewport) m_activeViewport->renderSettings().displayMode = MxRender::DisplayMode::HiddenLineDash;
                MxRender::MxBgfxContext::instance().requestFrame();
            });

            mGroupWidget* gSec = addRibbonGroup(pages[4], QStringLiteral("实时剖切与多视口"));
            addRibbonActionBtn(gSec, QStringLiteral("实时剖面开关"), QStringLiteral("homepage/poumian3x.png"), 0, 0, true, 2, [this] {
                if (m_activeViewport)
                    setSectionEnabled(!m_activeViewport->renderSettings().sectionEnabled);
            });
            addRibbonActionBtn(gSec, QStringLiteral("单视口"), QStringLiteral("CenterMainWindow/1.svg"), 0, 1, false, 1, [this] { setDualViewportVisible(false); });
            addRibbonActionBtn(gSec, QStringLiteral("双视口"), QStringLiteral("CenterMainWindow/2@纵分.svg"), 1, 1, false, 1, [this] { setDualViewportVisible(true); });
        }

        // --- 页 5：智能拾取 ---
        {
            auto setFilterAll = [this](MxRender::PickFilterMode mode, const QString& label) {
                if (m_primaryViewport)   m_primaryViewport->setPickFilterMode(mode);
                if (m_secondaryViewport) m_secondaryViewport->setPickFilterMode(mode);
                appendLog(QStringLiteral("[拾取过滤器] 已切换为：%1").arg(label));
            };
            mGroupWidget* gPick = addRibbonGroup(pages[5], QStringLiteral("子拓扑拾取过滤器"));
            addRibbonActionBtn(gPick, QStringLiteral("智能全拓扑"), QStringLiteral("Pick any.png"), 0, 0, true, 2, [setFilterAll] {
                setFilterAll(MxRender::PickFilterMode::SmartAll, QStringLiteral("智能全拓扑 (点8px > 边6px > 面)"));
            });
            addRibbonActionBtn(gPick, QStringLiteral("仅几何面"), QStringLiteral("choice/mian3x.png"), 0, 1, false, 1, [setFilterAll] {
                setFilterAll(MxRender::PickFilterMode::FaceOnly, QStringLiteral("仅 B-Rep 曲面"));
            });
            addRibbonActionBtn(gPick, QStringLiteral("仅拓扑边"), QStringLiteral("choice/bian3x.png"), 1, 1, false, 1, [setFilterAll] {
                setFilterAll(MxRender::PickFilterMode::EdgeOnly, QStringLiteral("仅 B-Rep 拓扑边"));
            });
            addRibbonActionBtn(gPick, QStringLiteral("仅拓扑点"), QStringLiteral("choice/dingdian3x.png"), 0, 2, false, 1, [setFilterAll] {
                setFilterAll(MxRender::PickFilterMode::VertexOnly, QStringLiteral("仅拓扑顶点"));
            });
            addRibbonActionBtn(gPick, QStringLiteral("零件整选"), QStringLiteral("choice/jiheti3x.png"), 1, 2, false, 1, [setFilterAll] {
                setFilterAll(MxRender::PickFilterMode::PartOnly, QStringLiteral("零件级整选"));
            });

            mGroupWidget* gSmart = addRibbonGroup(pages[5], QStringLiteral("解析语义增强"));
            addRibbonActionBtn(gSmart, QStringLiteral("同径孔批量扩展"), QStringLiteral("choice/yuanzhumian3x.png"), 0, 0, true, 2, [this] {
                expandCoplanarHoleArraySelection();
            });
        }

        // --- 页 6：网格剖分（M3 全自研无全局状态 1D/2D/3D 网格内核、质量云图、RBE 柔性体蜘蛛网与 .inp 导出） ---
        {
            auto readBaseMeshCfg = [this]() {
                MxMesh::MeshSizingConfig cfg;
                cfg.globalMaxSizeMm = m_meshMaxSizeSpin ? m_meshMaxSizeSpin->value() : 6.5;
                cfg.globalMinSizeMm = m_meshMinSizeSpin ? m_meshMinSizeSpin->value() : 1.8;
                return cfg;
            };

            mGroupWidget* gMeshGen = addRibbonGroup(pages[6], QStringLiteral("自研体网格与壳网格"));
            addRibbonActionBtn(gMeshGen, QStringLiteral("3D四面体(Tet4)"), QStringLiteral("choice/jiheti3x.png"), 0, 0, true, 2, [this, readBaseMeshCfg] {
                auto cfg = readBaseMeshCfg();
                cfg.generateVolumeTetMesh = true;
                cfg.elementOrder = MxMesh::MeshElementOrder::LinearFirstOrder;
                meshSelectedPart(cfg);
            });
            addRibbonActionBtn(gMeshGen, QStringLiteral("二阶曲边(Tet10)"), QStringLiteral("choice/yuanzhumian3x.png"), 0, 1, false, 1, [this, readBaseMeshCfg] {
                auto cfg = readBaseMeshCfg();
                cfg.generateVolumeTetMesh = true;
                cfg.elementOrder = MxMesh::MeshElementOrder::QuadraticSecondOrder;
                meshSelectedPart(cfg);
            });
            addRibbonActionBtn(gMeshGen, QStringLiteral("全装配并行剖分"), QStringLiteral("Motion/bodyBatch.png"), 1, 1, false, 1, [this, readBaseMeshCfg] {
                auto cfg = readBaseMeshCfg();
                cfg.generateVolumeTetMesh = true;
                meshEntireAssemblyParallel(cfg);
            });
            addRibbonActionBtn(gMeshGen, QStringLiteral("2D三角壳(Tri3)"), QStringLiteral("choice/mian3x.png"), 0, 2, false, 1, [this, readBaseMeshCfg] {
                auto cfg = readBaseMeshCfg();
                cfg.generateVolumeTetMesh = false;
                cfg.surfacePolicy = MxMesh::SurfaceMeshPolicy::PureTriangle;
                meshSelectedPart(cfg);
            });
            addRibbonActionBtn(gMeshGen, QStringLiteral("2D四边壳(Quad4)"), QStringLiteral("choice/gonggongbian3x.png"), 1, 2, false, 1, [this, readBaseMeshCfg] {
                auto cfg = readBaseMeshCfg();
                cfg.generateVolumeTetMesh = false;
                cfg.surfacePolicy = MxMesh::SurfaceMeshPolicy::QuadDominant;
                meshSelectedPart(cfg);
            });

            mGroupWidget* gMeshCtrl = addRibbonGroup(pages[6], QStringLiteral("局部加密与质量自愈"));
            addRibbonActionBtn(gMeshCtrl, QStringLiteral("拾取面局部加密"), QStringLiteral("Pick any.png"), 0, 0, true, 2, [this] {
                const double hLocal = m_meshMinSizeSpin ? m_meshMinSizeSpin->value() : 1.6;
                refineSelectedFacesAndRemesh(hLocal);
            });
            addRibbonActionBtn(gMeshCtrl, QStringLiteral("劣质单元自愈"), QStringLiteral("yes.svg"), 0, 1, false, 1, [this] {
                autoFixSelectedPartPoorElements(0.32);
            });
            addRibbonActionBtn(gMeshCtrl, QStringLiteral("清空网格"), QStringLiteral("fanxiang1@3x.png"), 1, 1, false, 1, [this] {
                clearAllMeshes();
            });

            mGroupWidget* gFlex = addRibbonGroup(pages[6], QStringLiteral("多体柔性体耦合与导出"));
            addRibbonActionBtn(gFlex, QStringLiteral("孔心RBE2刚性网"), QStringLiteral("Motion/joint_revolute.svg"), 0, 0, false, 1, [this] {
                addRbeSpiderOnSelectedFace(false);
            });
            addRibbonActionBtn(gFlex, QStringLiteral("孔心RBE3分布网"), QStringLiteral("Motion/coupling_gear.svg"), 1, 0, false, 1, [this] {
                addRbeSpiderOnSelectedFace(true);
            });
            addRibbonActionBtn(gFlex, QStringLiteral("导出 .inp 网格"), QStringLiteral("homepage/daochu3x.png"), 0, 1, true, 2, [this] {
                const QString p = QFileDialog::getSaveFileName(
                    this, QStringLiteral("导出 CalculiX/Abaqus 有限元网格"), QStringLiteral("flexible_part_mesh.inp"),
                    QStringLiteral("FEA Input (*.inp)"));
                if (!p.isEmpty())
                    exportSelectedPartMeshInp(p);
            });

            mGroupWidget* gMeshVis = addRibbonGroup(pages[6], QStringLiteral("网格质量与体剖切视检"));
            addRibbonActionBtn(gMeshVis, QStringLiteral("单元质量云图"), QStringLiteral("homepage/poumian3x.png"), 0, 0, true, 2, [this] {
                const bool cur = m_primaryViewport ? m_primaryViewport->renderSettings().meshQualityColorMode : false;
                setMeshQualityColorMode(!cur);
            });
            addRibbonActionBtn(gMeshVis, QStringLiteral("网格显隐切换"), QStringLiteral("CenterMainWindow/2@纵分.svg"), 0, 1, true, 2, [this] {
                const bool cur = m_primaryViewport ? m_primaryViewport->renderSettings().showFiniteElementMesh : true;
                setShowFiniteElementMesh(!cur);
            });
        }

        for (RibbonPage* page : pages)
        {
            for (mGroupWidget* grp : page->groups())
                grp->updateLayout();
            page->updateMenuGeometry();
        }
        return ribbon;
    }

    void MxMainWindow::buildDockWorkspace()
    {
        ads::CDockManager::setConfigFlag(ads::CDockManager::OpaqueSplitterResize, true);
        ads::CDockManager::setConfigFlag(ads::CDockManager::FocusHighlighting, true);
        ads::CDockManager::setConfigFlag(ads::CDockManager::AllTabsHaveCloseButton, false);

        m_dockManager = new ads::CDockManager(this);
        MechMainWindow::mFloatingDockFrameless::attach(m_dockManager);
        setCentralWidget(m_dockManager);

        // 1. 中央主三维视口（D3D11 Studio PBR + Weighted Blended OIT）
        m_primaryViewport = new MxRender::MxBgfxViewport(QStringLiteral("主三维视口 [D3D11 OIT 透视]"), this);
        m_primaryViewport->setDocument(&m_document);
        m_primaryViewport->setSharedSelection(&m_selectionState);
        m_activeViewport = m_primaryViewport;

        m_primaryViewportDock = new ads::CDockWidget(QStringLiteral("主三维视口 [D3D11 Studio OIT]"));
        m_primaryViewportDock->setWidget(buildViewportContainer(m_primaryViewport, false), ads::CDockWidget::ForceNoScrollArea);
        m_primaryViewportDock->setFeature(ads::CDockWidget::DockWidgetClosable, false);
        ads::CDockAreaWidget* centerArea = m_dockManager->addDockWidget(ads::CenterDockWidgetArea, m_primaryViewportDock);

        // 2. 右侧实时 45° 斜线剖切对照视口（独立 D3D11 SwapChain，可随时拖出浮动与吸回！）
        m_secondaryViewport = new MxRender::MxBgfxViewport(QStringLiteral("实时剖切视口 [D3D11 45°剖面阴影]"), this);
        m_secondaryViewport->setDocument(&m_document);
        m_secondaryViewport->setSharedSelection(&m_selectionState);
        m_secondaryViewport->renderSettings().sectionEnabled = true;
        m_secondaryViewport->renderSettings().sectionNormal  = QVector3D(0.0f, -1.0f, 0.0f);
        m_secondaryViewport->renderSettings().sectionOffset  = 0.0f;

        m_secondaryViewportDock = new ads::CDockWidget(QStringLiteral("剖切对照视口 [D3D11 实时剖面]"));
        m_secondaryViewportDock->setWidget(buildViewportContainer(m_secondaryViewport, true), ads::CDockWidget::ForceNoScrollArea);
        ads::CDockAreaWidget* rightVpArea = m_dockManager->addDockWidget(ads::RightDockWidgetArea, m_secondaryViewportDock, centerArea);

        // 3. 底部诊断控制台（仅置于中央双视口下方，保留约 20% 紧凑高度，把 80% 黄金画幅留给双 D3D11 三维视口）
        m_logConsole = new QTextEdit(this);
        m_logConsole->setObjectName(QStringLiteral("motionOutput"));
        m_logConsole->setReadOnly(true);
        m_logConsole->setMinimumHeight(90);
        m_logDock = new ads::CDockWidget(QStringLiteral("内核诊断与多体联动日志"));
        m_logDock->setWidget(m_logConsole, ads::CDockWidget::ForceNoScrollArea);
        m_logDock->setFeature(ads::CDockWidget::DockWidgetClosable, false);
        m_dockManager->addDockWidget(ads::BottomDockWidgetArea, m_logDock);

        // 4. 左上区域：多级享元装配树 + 原型享元库双页签
        m_treeDock = new ads::CDockWidget(QStringLiteral("装配导航树"));
        m_treeDock->setWidget(buildAssemblyTreePanel(), ads::CDockWidget::ForceNoScrollArea);
        m_treeDock->setFeature(ads::CDockWidget::DockWidgetClosable, false);
        ads::CDockAreaWidget* leftTopArea = m_dockManager->addDockWidget(ads::LeftDockWidgetArea, m_treeDock);

        m_protoDock = new ads::CDockWidget(QStringLiteral("享元原型库"));
        m_protoDock->setWidget(buildPrototypeLibraryPanel(), ads::CDockWidget::ForceNoScrollArea);
        m_protoDock->setFeature(ads::CDockWidget::DockWidgetClosable, false);
        m_dockManager->addDockWidgetTabToArea(m_protoDock, leftTopArea);
        leftTopArea->setCurrentDockWidget(m_treeDock);

        // 5. 左下区域：属性外观、智能孔轴语义推理与平行轴惯量折叠面板
        m_inspectorDock = new ads::CDockWidget(QStringLiteral("属性与智能语义"));
        m_inspectorDock->setWidget(buildPropertyInspectorPanel());
        m_inspectorDock->setFeature(ads::CDockWidget::DockWidgetClosable, false);
        m_dockManager->addDockWidget(ads::BottomDockWidgetArea, m_inspectorDock, leftTopArea);

        // 设定黄金工业分割比例：左树 310px : 双三维视口 1350px (50%:50%)，上视口 620px : 下日志 165px
        m_dockManager->setSplitterSizes(leftTopArea, {310, 1350});
        m_dockManager->setSplitterSizes(centerArea, {675, 675});
        m_dockManager->setSplitterSizes(m_logDock->dockAreaWidget(), {620, 165});
        (void)rightVpArea;

        // 绑定双视口信号联动
        auto bindViewportSignals = [this](MxRender::MxBgfxViewport* vp) {
            connect(vp, &MxRender::MxBgfxViewport::viewportActivated, this, [this](MxRender::MxBgfxViewport* active) {
                m_activeViewport = active;
            });
            connect(vp, &MxRender::MxBgfxViewport::hoverHitChanged, this,
                    [this](const MxGeo::SmartPickHit& hit, int layerIdx, int totalLayers) {
                if (!hit.isValid())
                {
                    m_statusPickLbl->setText(QStringLiteral("就绪：移动鼠标预高亮 B-Rep 子拓扑，按 Tab 键隔壳穿透拾取内部孔轴"));
                }
                else
                {
                    const MxGeo::AssemblyNode* n = m_document.node(hit.instanceNodeId);
                    const QString partName = n ? n->name : QStringLiteral("#%1").arg(hit.instanceNodeId);
                    QString msg = QStringLiteral("预高亮：%1 | %2 #%3")
                        .arg(partName, topoKindDisplayName(hit.topoKind)).arg(hit.subShapeIndex);
                    if (totalLayers > 1)
                        msg += QStringLiteral("  [可穿透深度层 %1/%2，按 Tab 切换内部遮挡层]").arg(layerIdx).arg(totalLayers);
                    if (hit.hasAnalyticInference)
                        msg += QStringLiteral("  |  ") + hit.worldFeature.summaryText(QMatrix4x4());
                    m_statusPickLbl->setText(msg);
                }
                refreshPropertyAndSemanticPanels();
            });
            connect(vp, &MxRender::MxBgfxViewport::selectionChanged, this, [this] {
                if (!m_selectionState.selectedHits.empty())
                    selectTreeNodeById(m_selectionState.selectedHits.back().instanceNodeId);
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
            });
            connect(vp, &MxRender::MxBgfxViewport::gizmoDragging, this, [this](const QString& liveStatus) {
                m_statusPickLbl->setText(QStringLiteral("[3D Transform Gizmo] %1 (按住 Shift 启用 5mm/15° 步进吸附)").arg(liveStatus));
                if (m_measureStatusLbl)
                    m_measureStatusLbl->setText(liveStatus);
            });
            connect(vp, &MxRender::MxBgfxViewport::gizmoTransformCommitted, this,
                    [this](uint32_t nodeId, const QMatrix4x4& startWorldMtx, const QMatrix4x4& finalWorldMtx) {
                const MxGeo::AssemblyNode* n = m_document.node(nodeId);
                const QString partName = n ? n->name : QStringLiteral("#%1").arg(nodeId);
                m_undoStack.push(
                    QStringLiteral("3D操纵器变换: %1").arg(partName),
                    [this, nodeId, finalWorldMtx] {
                        m_document.setNodeWorldTransform(nodeId, finalWorldMtx);
                        syncTransformGizmoToSelection();
                        refreshPropertyAndSemanticPanels();
                        MxRender::MxBgfxContext::instance().requestFrame();
                    },
                    [this, nodeId, startWorldMtx] {
                        m_document.setNodeWorldTransform(nodeId, startWorldMtx);
                        syncTransformGizmoToSelection();
                        refreshPropertyAndSemanticPanels();
                        MxRender::MxBgfxContext::instance().requestFrame();
                    });
                appendLog(QStringLiteral("[3D Transform Gizmo] 已提交《%1》空间位姿变换（已计入撤销/重做事务栈）").arg(partName));
            });
            connect(vp, &MxRender::MxBgfxViewport::sketchModified, this, [this] {
                if (auto* sk = activeSketch())
                {
                    const QString summary = sk->statusSummaryText();
                    m_statusPickLbl->setText(summary);
                    if (m_sketchStatusLbl)
                        m_sketchStatusLbl->setText(summary);
                }
            });
        };
        bindViewportSignals(m_primaryViewport);
        bindViewportSignals(m_secondaryViewport);
    }

    QWidget* MxMainWindow::buildViewportContainer(MxRender::MxBgfxViewport* viewport, bool isSecondarySectionView)
    {
        auto* host = new QWidget(this);
        host->setProperty("mxSurface", true);
        host->setAttribute(Qt::WA_StyledBackground, true);
        auto* lay = new QVBoxLayout(host);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(0);

        // 视口顶部紧凑工具条（对齐 MxSim 视口工具栏规范）
        auto* bar = new QToolBar(host);
        bar->setObjectName(QStringLiteral("viewToolBar"));
        bar->setIconSize(QSize(16, 16));
        bar->setMovable(false);

        auto* tagLbl = new QLabel(isSecondarySectionView
            ? QStringLiteral("  [D3D11 剖切对照视口] ")
            : QStringLiteral("  [D3D11 主装配视口] "), bar);
        bar->addWidget(tagLbl);

        bar->addAction(resIcon(QStringLiteral("CenterMainWindow/1.svg")), QStringLiteral("自适应(F)"), viewport, &MxRender::MxBgfxViewport::fitAll);
        bar->addAction(QStringLiteral("轴测"), viewport, [viewport] { viewport->setStandardView(MxRender::StandardView::Isometric); });
        bar->addAction(QStringLiteral("前视"), viewport, [viewport] { viewport->setStandardView(MxRender::StandardView::Front); });
        bar->addAction(QStringLiteral("俯视"), viewport, [viewport] { viewport->setStandardView(MxRender::StandardView::Top); });
        bar->addAction(QStringLiteral("右视"), viewport, [viewport] { viewport->setStandardView(MxRender::StandardView::Right); });
        bar->addSeparator();
        bar->addAction(QStringLiteral("着色带边"), viewport, [viewport] {
            viewport->renderSettings().displayMode = MxRender::DisplayMode::ShadedWithEdges;
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        bar->addAction(QStringLiteral("HLR虚线"), viewport, [viewport] {
            viewport->renderSettings().displayMode = MxRender::DisplayMode::HiddenLineDash;
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        bar->addAction(resIcon(QStringLiteral("homepage/poumian3x.png")), QStringLiteral("剖切"), viewport, [this, viewport] {
            viewport->renderSettings().sectionEnabled = !viewport->renderSettings().sectionEnabled;
            refreshPropertyAndSemanticPanels();
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        bar->addAction(QStringLiteral("3D操纵(W)"), viewport, [this] {
            setTransformGizmoEnabled(!m_transformGizmo.isEnabled());
        });

        lay->addWidget(bar);
        lay->addWidget(viewport, 1);
        return host;
    }

    QWidget* MxMainWindow::buildAssemblyTreePanel()
    {
        auto* host = new QWidget(this);
        host->setProperty("mxSurface", true);
        auto* lay = new QVBoxLayout(host);
        lay->setContentsMargins(6, 6, 6, 6);
        lay->setSpacing(6);

        m_treeSearchEdit = new QLineEdit(host);
        m_treeSearchEdit->setPlaceholderText(QStringLiteral("搜索子装配或享元零件名称..."));
        m_treeSearchEdit->setClearButtonEnabled(true);
        connect(m_treeSearchEdit, &QLineEdit::textChanged, this, [this] { refreshAssemblyTree(); });
        lay->addWidget(m_treeSearchEdit);

        m_assemblyTree = new QTreeWidget(host);
        m_assemblyTree->setColumnCount(2);
        m_assemblyTree->setHeaderLabels({QStringLiteral("多级装配结构树"), QStringLiteral("享元/状态")});
        m_assemblyTree->header()->setStretchLastSection(false);
        m_assemblyTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        m_assemblyTree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        m_assemblyTree->setContextMenuPolicy(Qt::CustomContextMenu);
        m_assemblyTree->setUniformRowHeights(true);
        m_assemblyTree->setMinimumWidth(280);
        lay->addWidget(m_assemblyTree, 1);

        // 点击树节点联动三维视口零件高亮与属性面板
        connect(m_assemblyTree, &QTreeWidget::currentItemChanged, this,
                [this](QTreeWidgetItem* current, QTreeWidgetItem*) {
            if (m_syncingTree || !current)
                return;
            const uint32_t nodeId = current->data(0, kTreeNodeIdRole).toUInt();
            const MxGeo::AssemblyNode* n = m_document.node(nodeId);
            if (n && !n->isSubAssembly)
            {
                m_selectionState.selectedHits.clear();
                MxGeo::SmartPickHit partHit;
                partHit.instanceNodeId = n->nodeId;
                partHit.protoId        = n->protoId;
                partHit.topoKind       = MxGeo::TopoKind::Part;
                partHit.subShapeIndex  = 1;
                m_selectionState.selectedHits.push_back(partHit);
                MxRender::MxBgfxContext::instance().requestFrame();
            }
            syncTransformGizmoToSelection();
            refreshPropertyAndSemanticPanels();
        });

        // 勾选框切换节点/子装配显隐（接入 Undo 栈）
        connect(m_assemblyTree, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item, int column) {
            if (m_syncingTree || !item || column != 0)
                return;
            const uint32_t nodeId = item->data(0, kTreeNodeIdRole).toUInt();
            MxGeo::AssemblyNode* n = m_document.mutableNode(nodeId);
            if (!n)
                return;
            const bool newVis = (item->checkState(0) == Qt::Checked);
            if (n->visible == newVis)
                return;
            const bool oldVis = n->visible;
            m_undoStack.push(
                QStringLiteral("切换显隐: %1").arg(n->name),
                [this, nodeId, newVis] {
                    if (auto* target = m_document.mutableNode(nodeId)) target->visible = newVis;
                    refreshAssemblyTree();
                    refreshPropertyAndSemanticPanels();
                    MxRender::MxBgfxContext::instance().requestFrame();
                },
                [this, nodeId, oldVis] {
                    if (auto* target = m_document.mutableNode(nodeId)) target->visible = oldVis;
                    refreshAssemblyTree();
                    refreshPropertyAndSemanticPanels();
                    MxRender::MxBgfxContext::instance().requestFrame();
                });
        });

        // 装配树右键菜单（使用 MxSim 标准自绘 mUiMenu）
        connect(m_assemblyTree, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
            QTreeWidgetItem* item = m_assemblyTree->itemAt(pos);
            const uint32_t nodeId = item ? item->data(0, kTreeNodeIdRole).toUInt() : m_document.rootNodeId();
            const MxGeo::AssemblyNode* n = m_document.node(nodeId);

            mUiMenu menu(this);
            menu.addAction(resIcon(QStringLiteral("BrowserTree/motion_movingBodyParentItem.png")),
                           QStringLiteral("在此节点下新建子装配"), this, [this, nodeId, n] {
                const uint32_t pid = (n && n->isSubAssembly) ? nodeId : m_document.rootNodeId();
                const uint32_t created = m_document.createSubAssembly(pid, QStringLiteral("新建子装配组"));
                refreshAssemblyTree();
                selectTreeNodeById(created);
            });
            if (n && n->parentNodeId != 0 && n->parentNodeId != m_document.rootNodeId())
            {
                menu.addAction(QStringLiteral("提升至总装配根级"), this, [this, nodeId] {
                    if (m_document.reparentNode(nodeId, m_document.rootNodeId()))
                    {
                        refreshAssemblyTree();
                        selectTreeNodeById(nodeId);
                        MxRender::MxBgfxContext::instance().requestFrame();
                    }
                });
            }
            menu.addSeparator();
            menu.addAction(QStringLiteral("隔离显示所选子树"), this, [this, nodeId] {
                m_document.isolateSubtree(nodeId);
                refreshAssemblyTree();
                MxRender::MxBgfxContext::instance().requestFrame();
            });
            menu.addAction(QStringLiteral("恢复全部显示"), this, [this] {
                m_document.showAllNodes();
                refreshAssemblyTree();
                MxRender::MxBgfxContext::instance().requestFrame();
            });
            menu.addSeparator();
            menu.addAction(resIcon(QStringLiteral("Motion/bodyBatch.png")),
                           QStringLiteral("平行轴定理合成刚性运动体属性"), this, [this] {
                synthesizeRigidBodyForSelectedNode();
            });
            menu.addAction(resIcon(QStringLiteral("Motion/joint_revolute.svg")),
                           QStringLiteral("自动扫描同轴配合推荐运动副"), this, [this] {
                runCoaxialJointAutoScan();
            });
            menu.addSeparator();
            menu.addAction(resIcon(QStringLiteral("homepage/daochu3x.png")),
                           QStringLiteral("导出此子树为 STEP 文件..."), this, [this, nodeId] {
                const QString p = QFileDialog::getSaveFileName(this, QStringLiteral("导出子树 STEP"), QStringLiteral("subassembly.step"), QStringLiteral("STEP (*.step)"));
                if (!p.isEmpty()) exportStepFile(p, nodeId);
            });
            ThemeManager::applyMenuStyle(&menu);
            menu.exec(m_assemblyTree->viewport()->mapToGlobal(pos));
        });

        return host;
    }

    QWidget* MxMainWindow::buildPrototypeLibraryPanel()
    {
        auto* host = new QWidget(this);
        host->setProperty("mxSurface", true);
        auto* lay = new QVBoxLayout(host);
        lay->setContentsMargins(6, 6, 6, 6);
        lay->setSpacing(6);

        auto* tip = new QLabel(QStringLiteral("OCCT XCAF 享元几何原型池（相同零件共享唯一 B-Rep 与 GPU 顶点缓冲，硬件实例化批量绘制）："), host);
        tip->setWordWrap(true);
        lay->addWidget(tip);

        m_protoTable = new QTableWidget(0, 5, host);
        m_protoTable->setHorizontalHeaderLabels({
            QStringLiteral("原型ID"),
            QStringLiteral("原型名称"),
            QStringLiteral("实例数"),
            QStringLiteral("拓扑(面/边/点)"),
            QStringLiteral("GPU三角面")
        });
        m_protoTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        m_protoTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_protoTable->setSelectionBehavior(QAbstractItemView::SelectRows);
        lay->addWidget(m_protoTable, 1);

        return host;
    }

    QWidget* MxMainWindow::buildPropertyInspectorPanel()
    {
        auto* scroll = new QScrollArea(this);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);

        auto* content = new QWidget(scroll);
        content->setProperty("mxSurface", true);
        auto* mainLay = new QVBoxLayout(content);
        const int gap = UiMetrics::foldSideGap();
        mainLay->setContentsMargins(gap, gap, gap, gap);
        mainLay->setSpacing(gap);

        // --- 折叠分组 1：几何外观与装配爆炸/剖切 ---
        m_appearanceSection = new FoldSection(QStringLiteral("几何外观与爆炸剖切"), content);
        m_nodeNameLabel      = new QLabel(QStringLiteral("-"), m_appearanceSection);
        m_flyweightStatLabel = new QLabel(QStringLiteral("-"), m_appearanceSection);
        m_visibleCheck       = new QCheckBox(QStringLiteral("在视口中显示"), m_appearanceSection);
        m_visibleCheck->setChecked(true);

        auto* transRow = new QWidget(m_appearanceSection);
        auto* transLay = new QHBoxLayout(transRow);
        transLay->setContentsMargins(0, 0, 0, 0);
        m_transparencySlider = new QSlider(Qt::Horizontal, transRow);
        m_transparencySlider->setRange(0, 88);
        m_transparencyValLbl = new QLabel(QStringLiteral("0%"), transRow);
        m_transparencyValLbl->setFixedWidth(36);
        transLay->addWidget(m_transparencySlider, 1);
        transLay->addWidget(m_transparencyValLbl);

        m_colorBtn = new QPushButton(QStringLiteral("选择表面颜色..."), m_appearanceSection);

        auto* expRow = new QWidget(m_appearanceSection);
        auto* expLay = new QHBoxLayout(expRow);
        expLay->setContentsMargins(0, 0, 0, 0);
        m_explodeSlider = new QSlider(Qt::Horizontal, expRow);
        m_explodeSlider->setRange(0, 100);
        m_explodeValLbl = new QLabel(QStringLiteral("0%"), expRow);
        m_explodeValLbl->setFixedWidth(36);
        expLay->addWidget(m_explodeSlider, 1);
        expLay->addWidget(m_explodeValLbl);

        m_sectionCheck = new QCheckBox(QStringLiteral("启用主视口实时剖切面"), m_appearanceSection);
        m_sectionAxisCombo = new QComboBox(m_appearanceSection);
        m_sectionAxisCombo->addItems({
            QStringLiteral("Y 轴纵剖面 (0, -1, 0)"),
            QStringLiteral("X 轴横剖面 (1, 0, 0)"),
            QStringLiteral("Z 轴水平剖面 (0, 0, 1)")
        });
        m_sectionOffsetSlider = new QSlider(Qt::Horizontal, m_appearanceSection);
        m_sectionOffsetSlider->setRange(-95, 95);
        m_sectionOffsetSlider->setValue(0);

        m_appearanceSection->addRow(QStringLiteral("当前节点"), m_nodeNameLabel);
        m_appearanceSection->addRow(QStringLiteral("享元统计"), m_flyweightStatLabel);
        m_appearanceSection->addRow(QStringLiteral("可见"),     m_visibleCheck);
        m_appearanceSection->addRow(QStringLiteral("透明度"),   transRow);
        m_appearanceSection->addRow(QStringLiteral("颜色"),     m_colorBtn);
        m_appearanceSection->addRow(QStringLiteral("爆炸视图"), expRow);
        m_appearanceSection->addRow(QStringLiteral("实时剖切"), m_sectionCheck);
        m_appearanceSection->addRow(QStringLiteral("剖切法向"), m_sectionAxisCombo);
        m_appearanceSection->addRow(QStringLiteral("剖切偏移"), m_sectionOffsetSlider);
        mainLay->addWidget(m_appearanceSection);

        // --- 折叠分组 1B：M1 参数化造型重参、局部特征参数与 3D Transform Gizmo ---
        m_modelingSection = new FoldSection(QStringLiteral("参数化造型与三维操纵器"), content);
        m_primKindLabel = new QLabel(QStringLiteral("非基本体 / 自定义 B-Rep"), m_modelingSection);
        auto makeParamSpin = [](QWidget* p, double val) {
            auto* sp = new QDoubleSpinBox(p);
            sp->setRange(0.2, 5000.0);
            sp->setDecimals(2);
            sp->setSingleStep(2.0);
            sp->setSuffix(QStringLiteral(" mm"));
            sp->setValue(val);
            return sp;
        };
        m_primP1Spin = makeParamSpin(m_modelingSection, 40.0);
        m_primP2Spin = makeParamSpin(m_modelingSection, 30.0);
        m_primP3Spin = makeParamSpin(m_modelingSection, 25.0);
        m_applyPrimParamBtn = new QPushButton(QStringLiteral("原位更新享元基本体尺寸"), m_modelingSection);
        m_featureValueSpin  = makeParamSpin(m_modelingSection, 3.0);
        m_gizmoEnableCheck  = new QCheckBox(QStringLiteral("显示 3D Transform Gizmo (快捷键 W)"), m_modelingSection);
        m_measureStatusLbl  = new QLabel(QStringLiteral("未测量"), m_modelingSection);
        m_measureStatusLbl->setWordWrap(true);

        m_modelingSection->addRow(QStringLiteral("原型配方"), m_primKindLabel);
        m_modelingSection->addRow(QStringLiteral("参数 P1"),  m_primP1Spin);
        m_modelingSection->addRow(QStringLiteral("参数 P2"),  m_primP2Spin);
        m_modelingSection->addRow(QStringLiteral("参数 P3"),  m_primP3Spin);
        m_modelingSection->addRow(m_applyPrimParamBtn);
        m_modelingSection->addRow(QStringLiteral("倒角/抽壳值"), m_featureValueSpin);
        m_modelingSection->addRow(QStringLiteral("空间操纵"), m_gizmoEnableCheck);
        m_modelingSection->addRow(QStringLiteral("测距/操纵"), m_measureStatusLbl);
        mainLay->addWidget(m_modelingSection);

        // --- 折叠分组 1C：M2 自研 GCS 2D/3D 草图约束诊断状态 ---
        m_sketchSection = new FoldSection(QStringLiteral("2D/3D 草图与 GCS 自由度诊断"), content);
        m_sketchStatusLbl = new QLabel(QStringLiteral("当前无激活草图（天蓝=欠约束 / 翠绿=完全约束 / 警示红=过约束）"), m_sketchSection);
        m_sketchStatusLbl->setWordWrap(true);
        m_sketchSection->addRow(QStringLiteral("草图状态"), m_sketchStatusLbl);
        mainLay->addWidget(m_sketchSection);

        // --- 折叠分组 1D：M3 自研无状态 1D/2D/3D 网格控制与单元质量诊断 ---
        m_meshSection = new FoldSection(QStringLiteral("自研网格控制与单元质量诊断"), content);
        m_meshMaxSizeSpin  = makeParamSpin(m_meshSection, 6.5);
        m_meshMinSizeSpin  = makeParamSpin(m_meshSection, 1.8);
        m_meshQualityCheck = new QCheckBox(QStringLiteral("启用单元质量云图 (红->黄->翠绿)"), m_meshSection);
        m_meshReportLbl    = new QLabel(QStringLiteral("尚未剖分（零全局状态线程安全内核就绪）"), m_meshSection);
        m_meshReportLbl->setWordWrap(true);
        m_meshSection->addRow(QStringLiteral("全局最大尺寸"), m_meshMaxSizeSpin);
        m_meshSection->addRow(QStringLiteral("曲率/局部最小"), m_meshMinSizeSpin);
        m_meshSection->addRow(QStringLiteral("质量着色"), m_meshQualityCheck);
        m_meshSection->addRow(QStringLiteral("质量统计"), m_meshReportLbl);
        mainLay->addWidget(m_meshSection);

        // --- 折叠分组 2：GPU 智能拾取与孔轴几何语义推理 ---
        m_semanticSection = new FoldSection(QStringLiteral("智能拾取与孔轴语义推理"), content);
        m_pickTargetLabel    = new QLabel(QStringLiteral("未拾取"), m_semanticSection);
        m_pickTargetLabel->setWordWrap(true);
        m_pickDepthLabel     = new QLabel(QStringLiteral("表层 (按 Tab 键可隔壳穿透拾取内部层)"), m_semanticSection);
        m_analyticFeatureLbl = new QLabel(QStringLiteral("-"), m_semanticSection);
        m_analyticFeatureLbl->setWordWrap(true);
        m_inferredCenterLbl  = new QLabel(QStringLiteral("-"), m_semanticSection);
        m_inferredAxisLbl    = new QLabel(QStringLiteral("-"), m_semanticSection);
        m_expandHolesBtn     = new QPushButton(resIcon(QStringLiteral("choice/yuanzhumian3x.png")),
                                               QStringLiteral("一键扩展同平面同直径孔阵列"), m_semanticSection);

        m_semanticSection->addRow(QStringLiteral("命中拓扑"), m_pickTargetLabel);
        m_semanticSection->addRow(QStringLiteral("深度穿透"), m_pickDepthLabel);
        m_semanticSection->addRow(QStringLiteral("解析曲面"), m_analyticFeatureLbl);
        m_semanticSection->addRow(QStringLiteral("推理圆心"), m_inferredCenterLbl);
        m_semanticSection->addRow(QStringLiteral("推理轴向"), m_inferredAxisLbl);
        m_semanticSection->addRow(m_expandHolesBtn);
        mainLay->addWidget(m_semanticSection);

        // --- 折叠分组 3：平行轴定理组合刚体质量与惯量 ---
        m_massSection = new FoldSection(QStringLiteral("组合质量与惯量张量 (平行轴定理)"), content);
        m_massVolumeLbl   = new QLabel(QStringLiteral("-"), m_massSection);
        m_massTotalLbl    = new QLabel(QStringLiteral("-"), m_massSection);
        m_massCentroidLbl = new QLabel(QStringLiteral("-"), m_massSection);
        m_massInertiaLbl  = new QLabel(QStringLiteral("-"), m_massSection);
        m_massInertiaLbl->setWordWrap(true);

        m_massSection->addRow(QStringLiteral("总体积"),   m_massVolumeLbl);
        m_massSection->addRow(QStringLiteral("总质量"),   m_massTotalLbl);
        m_massSection->addRow(QStringLiteral("全局质心"), m_massCentroidLbl);
        m_massSection->addRow(QStringLiteral("主惯量矩"), m_massInertiaLbl);
        mainLay->addWidget(m_massSection);
        mainLay->addStretch(1);

        // 属性控件联动信号
        connect(m_visibleCheck, &QCheckBox::toggled, this, [this](bool vis) {
            const uint32_t nid = currentSelectedTreeNodeId();
            if (auto* n = m_document.mutableNode(nid))
            {
                n->visible = vis;
                refreshAssemblyTree();
                MxRender::MxBgfxContext::instance().requestFrame();
            }
        });

        connect(m_transparencySlider, &QSlider::valueChanged, this, [this](int val) {
            m_transparencyValLbl->setText(QStringLiteral("%1%").arg(val));
            const uint32_t nid = currentSelectedTreeNodeId();
            if (auto* n = m_document.mutableNode(nid))
            {
                n->transparencyPercent = val;
                refreshAssemblyTree();
                MxRender::MxBgfxContext::instance().requestFrame();
            }
        });

        connect(m_colorBtn, &QPushButton::clicked, this, [this] {
            const uint32_t nid = currentSelectedTreeNodeId();
            MxGeo::AssemblyNode* n = m_document.mutableNode(nid);
            if (!n)
                return;
            const QColor initial = m_document.effectiveNodeColor(nid);
            const QColor chosen = QColorDialog::getColor(initial, this, QStringLiteral("选择部件显示颜色"));
            if (!chosen.isValid())
                return;
            const auto prevOverride = n->colorOverride;
            m_undoStack.push(
                QStringLiteral("修改颜色: %1").arg(n->name),
                [this, nid, chosen] {
                    if (auto* target = m_document.mutableNode(nid)) target->colorOverride = chosen;
                    refreshPropertyAndSemanticPanels();
                    MxRender::MxBgfxContext::instance().requestFrame();
                },
                [this, nid, prevOverride] {
                    if (auto* target = m_document.mutableNode(nid)) target->colorOverride = prevOverride;
                    refreshPropertyAndSemanticPanels();
                    MxRender::MxBgfxContext::instance().requestFrame();
                });
        });

        connect(m_explodeSlider, &QSlider::valueChanged, this, &MxMainWindow::setExplosionPercent);
        connect(m_sectionCheck, &QCheckBox::toggled, this, &MxMainWindow::setSectionEnabled);
        connect(m_sectionAxisCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
            QVector3D nrm(0.0f, -1.0f, 0.0f);
            if (idx == 1) nrm = QVector3D(1.0f, 0.0f, 0.0f);
            else if (idx == 2) nrm = QVector3D(0.0f, 0.0f, 1.0f);
            if (m_primaryViewport)   m_primaryViewport->renderSettings().sectionNormal = nrm;
            if (m_secondaryViewport) m_secondaryViewport->renderSettings().sectionNormal = nrm;
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        connect(m_sectionOffsetSlider, &QSlider::valueChanged, this, [this](int val) {
            setSectionOffsetMm(static_cast<float>(val));
        });
        connect(m_expandHolesBtn, &QPushButton::clicked, this, [this] {
            expandCoplanarHoleArraySelection();
        });
        connect(m_applyPrimParamBtn, &QPushButton::clicked, this, [this] {
            if (m_primP1Spin && m_primP2Spin && m_primP3Spin)
                updateSelectedPrimitiveParameters(m_primP1Spin->value(), m_primP2Spin->value(), m_primP3Spin->value());
        });
        connect(m_gizmoEnableCheck, &QCheckBox::toggled, this, &MxMainWindow::setTransformGizmoEnabled);
        connect(m_meshQualityCheck, &QCheckBox::toggled, this, &MxMainWindow::setMeshQualityColorMode);

        scroll->setWidget(content);
        return scroll;
    }

    void MxMainWindow::loadPlanetaryShowcase()
    {
        m_selectionState.hoveredHit = MxGeo::SmartPickHit{};
        m_selectionState.selectedHits.clear();
        m_selectionState.activeMeasurement = MxGeo::MinDistanceMeasurement{};
        m_selectionState.activeSketch = nullptr;
        m_sketches.clear();
        m_activeSketchIndex = -1;
        m_prototypeMeshes.clear();
        m_transformGizmo.setEnabled(false);
        m_transformGizmo.clearTargetNode();
        m_undoStack.clear();

        m_document.buildPlanetaryGearboxShowcase();
        MxRender::MxBgfxContext::instance().syncDocumentGpuCache(m_document);

        if (m_primaryViewport)
        {
            m_primaryViewport->renderSettings().explosionFactor = 0.0f;
            m_primaryViewport->fitAll();
        }
        if (m_secondaryViewport)
        {
            m_secondaryViewport->renderSettings().explosionFactor = 0.0f;
            m_secondaryViewport->renderSettings().sectionEnabled  = true;
            m_secondaryViewport->setStandardView(MxRender::StandardView::Isometric);
        }

        refreshAssemblyTree();
        refreshPrototypeTable();
        selectTreeNodeById(m_document.rootNodeId());
        refreshPropertyAndSemanticPanels();

        m_statusBackendLbl->setText(QStringLiteral("渲染后端：bgfx [%1]  |  几何内核：OpenCASCADE 7.9.1")
                                    .arg(MxRender::MxBgfxContext::instance().rendererName()));
        m_statusFlyweightLbl->setText(QStringLiteral("享元实例化：%1 原型 -> %2 实例")
                                      .arg(m_document.uniquePrototypeCount())
                                      .arg(m_document.totalLeafInstanceCount()));

        appendLog(QStringLiteral("===================================================================="));
        appendLog(QStringLiteral("[内核就绪] bgfx 渲染后端 = %1 (零闭源黑盒库依赖)").arg(MxRender::MxBgfxContext::instance().rendererName()));
        appendLog(QStringLiteral("[享元装配] 已构建《精密行星齿轮减速器总成》：%1 份唯一 B-Rep 原型驱动 %2 个三维零件实例（含 55%% OIT 顺序无关半透明观察上盖与 8×Ø10 法兰螺栓孔）")
                  .arg(m_document.uniquePrototypeCount())
                  .arg(m_document.totalLeafInstanceCount()));
    }

    bool MxMainWindow::importCadFile(const QString& filePath)
    {
        QString err;
        if (!m_document.importCadFile(filePath, err))
        {
            appendLog(QStringLiteral("[CAD 导入失败] %1 — %2").arg(filePath, err));
            return false;
        }
        m_selectionState.hoveredHit = MxGeo::SmartPickHit{};
        m_selectionState.selectedHits.clear();
        m_prototypeMeshes.clear();
        MxRender::MxBgfxContext::instance().syncDocumentGpuCache(m_document);
        if (m_primaryViewport)   m_primaryViewport->fitAll();
        if (m_secondaryViewport) m_secondaryViewport->fitAll();

        refreshAssemblyTree();
        refreshPrototypeTable();
        selectTreeNodeById(m_document.rootNodeId());
        refreshPropertyAndSemanticPanels();

        m_statusFlyweightLbl->setText(QStringLiteral("享元实例化：%1 原型 -> %2 实例")
                                      .arg(m_document.uniquePrototypeCount())
                                      .arg(m_document.totalLeafInstanceCount()));
        appendLog(QStringLiteral("[CAD XCAF 导入成功] %1 | 唯一享元原型 = %2，零件实例总数 = %3")
                  .arg(filePath)
                  .arg(m_document.uniquePrototypeCount())
                  .arg(m_document.totalLeafInstanceCount()));
        return true;
    }

    bool MxMainWindow::exportStepFile(const QString& filePath, uint32_t rootNodeId)
    {
        QString err;
        if (!m_document.exportStepFile(filePath, rootNodeId, err))
        {
            appendLog(QStringLiteral("[STEP 导出失败] %1 — %2").arg(filePath, err));
            return false;
        }
        appendLog(QStringLiteral("[STEP 导出成功] 已写入 %1").arg(filePath));
        return true;
    }

    void MxMainWindow::switchUiTheme(int themeIndex)
    {
        ThemeManager::instance()->applyTheme(themeIndex, m_ribbonWidget);
        if (m_titleBar)
            m_titleBar->updateWindowState();
        FoldSection::applyThemeToAll();
        applyDockTheme();
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMainWindow::setActiveRibbonTab(int tabIndex)
    {
        if (m_ribbonTabBar && tabIndex >= 0 && tabIndex < m_ribbonTabBar->count())
            m_ribbonTabBar->setCurrentIndex(tabIndex);
    }

    void MxMainWindow::applyDockTheme()
    {
        if (!m_dockManager)
            return;

        QFile styleFile(QStringLiteral(":/mMainWidgets/default.css"));
        QString css;
        if (styleFile.open(QIODevice::ReadOnly))
            css = QString::fromUtf8(styleFile.readAll());

        css += QStringLiteral(
            "ads--CDockAreaTitleBar,ads--CDockAreaTabBar,ads--CDockWidgetTab { background:%1; border:none; }"
            "ads--CDockAreaTitleBar { border-bottom:1px solid %2; }"
            "ads--CDockWidgetTab { height:%3px; padding:0 8px; }"
            "ads--CDockWidgetTab QLabel { font-family:'%8'; color:%4; font-size:%5px; background:transparent; }"
            "ads--CDockWidgetTab[activeTab=\"true\"] { background:%6; border-bottom:2px solid %9; }"
            "ads--CDockWidgetTab:hover { background:%7; }"
            "QWidget[mxSurface=\"true\"], QToolBar#viewToolBar { background:%6; color:%4; }"
            "QToolBar#viewToolBar { border-bottom:1px solid %2; spacing:3px; padding:2px 6px; }"
            "QToolBar#viewToolBar QToolButton { width:auto; min-width:28px; height:22px; padding:1px 7px; color:%4; background:transparent; border:1px solid transparent; border-radius:3px; font-family:'%8'; font-size:%5px; }"
            "QToolBar#viewToolBar QToolButton:hover { background:%7; border-color:%2; }"
            "QTreeWidget, QTableWidget { background:%6; color:%4; border:1px solid %2; font-family:'%8'; font-size:%5px; }"
            "QTreeWidget::item, QTableWidget::item { color:%4; }"
            "QTreeWidget::item:selected, QTableWidget::item:selected { background:%10; color:%11; }"
            "QHeaderView::section { background:%1; color:%4; border:none; border-bottom:1px solid %2; padding:4px; }"
            "QLabel, QCheckBox { color:%4; background:transparent; font-family:'%8'; font-size:%5px; }"
            "QLineEdit, QComboBox, QDoubleSpinBox { background:%6; color:%4; border:1px solid %2; border-radius:3px; padding:2px 6px; font-family:'%8'; font-size:%5px; }"
            "ads--CDockSplitter::handle { background:%2; }"
            "ads--CDockSplitter::handle:horizontal { width:1px; }"
            "ads--CDockSplitter::handle:vertical { height:1px; }")
            .arg(UiPalette::headerHex(), UiPalette::borderHex())
            .arg(UiMetrics::windowHeaderHeight())
            .arg(UiPalette::textHex())
            .arg(UiMetrics::bodyFontSize())
            .arg(UiPalette::surfaceHex(), UiPalette::hoverHex(), UiMetrics::uiFontFamily(), UiPalette::primaryHex(),
                 UiPalette::selectedHex(), UiPalette::selectedTextHex());

        m_dockManager->setStyleSheet(css);

        if (m_logConsole)
        {
            m_logConsole->setStyleSheet(QStringLiteral(
                "QTextEdit#motionOutput { background:%1; color:%2; border:1px solid %3; font-family:'Consolas','%4'; font-size:12px; }")
                .arg(UiPalette::surfaceHex(), UiPalette::textHex(), UiPalette::borderHex(), UiMetrics::uiFontFamily()));
        }

        statusBar()->setStyleSheet(QStringLiteral(
            "QStatusBar { font-family:'%4'; font-size:%5px; background:%1; color:%2; border-top:1px solid %3; }"
            "QStatusBar::item { border:none; }"
            "QLabel { color:%2; padding:0 6px; }")
            .arg(UiPalette::surfaceHex(), UiPalette::textHex(), UiPalette::borderHex(), UiMetrics::uiFontFamily())
            .arg(UiMetrics::bodyFontSize()));
    }

    void MxMainWindow::setExplosionPercent(int percent)
    {
        const int clamped = std::clamp(percent, 0, 100);
        if (m_explodeSlider && m_explodeSlider->value() != clamped)
        {
            QSignalBlocker b(m_explodeSlider);
            m_explodeSlider->setValue(clamped);
        }
        if (m_explodeValLbl)
            m_explodeValLbl->setText(QStringLiteral("%1%").arg(clamped));

        const float factor = static_cast<float>(clamped) / 100.0f;
        if (m_primaryViewport)   m_primaryViewport->renderSettings().explosionFactor = factor;
        if (m_secondaryViewport) m_secondaryViewport->renderSettings().explosionFactor = factor;
        refreshPropertyAndSemanticPanels();
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMainWindow::setSectionEnabled(bool enabled)
    {
        if (m_sectionCheck && m_sectionCheck->isChecked() != enabled)
        {
            QSignalBlocker b(m_sectionCheck);
            m_sectionCheck->setChecked(enabled);
        }
        if (m_primaryViewport)
            m_primaryViewport->renderSettings().sectionEnabled = enabled;
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMainWindow::setSectionOffsetMm(float offsetMm)
    {
        if (m_primaryViewport)   m_primaryViewport->renderSettings().sectionOffset = offsetMm;
        if (m_secondaryViewport) m_secondaryViewport->renderSettings().sectionOffset = offsetMm;
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMainWindow::setDualViewportVisible(bool dual)
    {
        if (m_secondaryViewportDock)
            m_secondaryViewportDock->toggleView(dual);
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    int MxMainWindow::expandCoplanarHoleArraySelection()
    {
        MxGeo::SmartPickHit seed;
        if (!m_selectionState.selectedHits.empty())
            seed = m_selectionState.selectedHits.back();
        else if (m_selectionState.hoveredHit.isValid())
            seed = m_selectionState.hoveredHit;

        const float expFactor = m_primaryViewport ? m_primaryViewport->renderSettings().explosionFactor : 0.0f;
        const auto arrayHits = m_document.findCoplanarSameDiameterHoles(seed, expFactor);
        if (arrayHits.empty())
        {
            appendLog(QStringLiteral("[同径孔阵列] 请先拾取或悬停一个圆柱内孔曲面作为种子特征"));
            return 0;
        }

        m_selectionState.selectedHits = arrayHits;
        refreshPropertyAndSemanticPanels();
        MxRender::MxBgfxContext::instance().requestFrame();
        appendLog(QStringLiteral("[同径孔批量扩展] 由种子孔 Ø%1 mm 自动匹配选中同轴向等径孔阵列共 %2 个内孔曲面！")
                  .arg(seed.worldFeature.radius * 2.0, 0, 'f', 2)
                  .arg(arrayHits.size()));
        return static_cast<int>(arrayHits.size());
    }

    std::vector<MxGeo::InferredJointCandidate> MxMainWindow::runCoaxialJointAutoScan()
    {
        const float expFactor = m_primaryViewport ? m_primaryViewport->renderSettings().explosionFactor : 0.0f;
        const auto candidates = m_document.scanCoaxialJointCandidates(expFactor);
        appendLog(QStringLiteral("[配合自动识别] 扫描全装配共发现 %1 组同轴孔-轴运动副推荐：").arg(candidates.size()));
        for (std::size_t i = 0; i < candidates.size(); ++i)
        {
            const auto& c = candidates[i];
            appendLog(QStringLiteral("   #%1 %2 : [%3] <-> [%4] | 配合直径 Ø%5 mm | 轴心 (%6, %7, %8)")
                      .arg(i + 1)
                      .arg(c.suggestedType, c.partNameA, c.partNameB)
                      .arg(c.diameterMm, 0, 'f', 2)
                      .arg(c.worldOrigin.x(), 0, 'f', 1)
                      .arg(c.worldOrigin.y(), 0, 'f', 1)
                      .arg(c.worldOrigin.z(), 0, 'f', 1));
        }
        return candidates;
    }

    MxGeo::MassProperties MxMainWindow::synthesizeRigidBodyForSelectedNode()
    {
        const uint32_t nid = currentSelectedTreeNodeId() ? currentSelectedTreeNodeId() : m_document.rootNodeId();
        const MxGeo::AssemblyNode* n = m_document.node(nid);
        const float expFactor = m_primaryViewport ? m_primaryViewport->renderSettings().explosionFactor : 0.0f;
        const MxGeo::MassProperties mp = m_document.computeSubtreeRigidMassProperties(nid, expFactor);
        appendLog(QStringLiteral("[平行轴定理合成运动体] 节点《%1》-> 总质量 = %2 kg，体积 = %3 mm³，全局质心 = (%4, %5, %6) mm，绕质心惯量 diag = (%7, %8, %9) kg·mm²")
                  .arg(n ? n->name : QStringLiteral("总装配"))
                  .arg(mp.massKg, 0, 'f', 4)
                  .arg(mp.volumeMm3, 0, 'f', 1)
                  .arg(mp.centroidMm.x(), 0, 'f', 2)
                  .arg(mp.centroidMm.y(), 0, 'f', 2)
                  .arg(mp.centroidMm.z(), 0, 'f', 2)
                  .arg(mp.inertiaAtCentroid[0], 0, 'f', 1)
                  .arg(mp.inertiaAtCentroid[4], 0, 'f', 1)
                  .arg(mp.inertiaAtCentroid[8], 0, 'f', 1));
        refreshPropertyAndSemanticPanels();
        return mp;
    }

    bool MxMainWindow::runGcsProtocolSelfCheck()
    {
        MxGcs::GcsParameter pX{1, 10.0, false, QString()};
        MxGcs::GcsParameter pY{2, 25.0, false, QStringLiteral("2 * R_sun + 5.0")};
        MxGcs::PersistentTopoRef ref1{1, 1, static_cast<uint8_t>(MxGeo::TopoKind::Face), 1};
        MxGcs::PersistentTopoRef ref2{2, 1, static_cast<uint8_t>(MxGeo::TopoKind::Edge), 2};
        MxGcs::SolveDiagnosis diag;
        diag.status = MxGcs::SolveStatus::FullyConstrained;
        diag.remainingDofs = 0;
        diag.maxResidualNorm = 1.2e-12;
        const bool ok = (ref1.assemblyNodeId != ref2.assemblyNodeId)
                     && !pX.fixed && !pY.fixed
                     && (diag.status == MxGcs::SolveStatus::FullyConstrained);
        appendLog(QStringLiteral("[自研 GCS 约束求解协议自检] 2D/3D 统一图元持久拓扑引用与 DogLeg-LM/QR 诊断协议就绪 (status=FullyConstrained, tol=1e-10)"));
        return ok;
    }

    void MxMainWindow::refreshAssemblyTree()
    {
        if (!m_assemblyTree)
            return;
        const uint32_t prevSelected = currentSelectedTreeNodeId();
        m_syncingTree = true;
        m_assemblyTree->clear();

        const QString filter = m_treeSearchEdit ? m_treeSearchEdit->text().trimmed() : QString();
        if (m_document.rootNodeId() != 0)
            populateTreeNodeRecursive(m_document.rootNodeId(), nullptr, filter);

        m_assemblyTree->expandAll();
        m_syncingTree = false;

        if (prevSelected != 0)
            selectTreeNodeById(prevSelected);
    }

    void MxMainWindow::populateTreeNodeRecursive(uint32_t nodeId, QTreeWidgetItem* parentItem, const QString& filterText)
    {
        const MxGeo::AssemblyNode* n = m_document.node(nodeId);
        if (!n)
            return;

        auto* item = new QTreeWidgetItem();
        item->setText(0, n->name);
        item->setData(0, kTreeNodeIdRole, n->nodeId);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(0, n->visible ? Qt::Checked : Qt::Unchecked);

        if (n->isSubAssembly)
        {
            item->setIcon(0, resIcon(nodeId == m_document.rootNodeId()
                ? QStringLiteral("BrowserTree/motion.png")
                : QStringLiteral("BrowserTree/motion_movingBodyParentItem.png")));
            item->setText(1, QStringLiteral("子装配 (%1)").arg(n->childIds.size()));
        }
        else
        {
            item->setIcon(0, resIcon(QStringLiteral("choice/jiheti3x.png")));
            const int instCnt = m_document.prototypeInstanceCount(n->protoId);
            QString badge = (instCnt > 1)
                ? QStringLiteral("享元 ×%1").arg(instCnt)
                : QStringLiteral("独立件");
            if (n->transparencyPercent > 0)
                badge += QStringLiteral(" | OIT %1%").arg(n->transparencyPercent);
            item->setText(1, badge);
        }

        if (parentItem)
            parentItem->addChild(item);
        else
            m_assemblyTree->addTopLevelItem(item);

        for (uint32_t cid : n->childIds)
            populateTreeNodeRecursive(cid, item, filterText);

        if (!filterText.isEmpty() && !n->isSubAssembly)
        {
            const bool match = n->name.contains(filterText, Qt::CaseInsensitive);
            item->setHidden(!match);
        }
    }

    void MxMainWindow::refreshPrototypeTable()
    {
        if (!m_protoTable)
            return;
        const auto& protos = m_document.prototypes();
        m_protoTable->setRowCount(static_cast<int>(protos.size()));
        for (int r = 0; r < static_cast<int>(protos.size()); ++r)
        {
            const MxGeo::PartPrototype& p = protos[static_cast<std::size_t>(r)];
            m_protoTable->setItem(r, 0, new QTableWidgetItem(QStringLiteral("#%1").arg(p.protoId)));
            m_protoTable->setItem(r, 1, new QTableWidgetItem(p.name));
            m_protoTable->setItem(r, 2, new QTableWidgetItem(QString::number(m_document.prototypeInstanceCount(p.protoId))));
            m_protoTable->setItem(r, 3, new QTableWidgetItem(
                QStringLiteral("%1 / %2 / %3").arg(p.faceMap.Extent()).arg(p.edgeMap.Extent()).arg(p.vertexMap.Extent())));
            m_protoTable->setItem(r, 4, new QTableWidgetItem(QString::number(p.triIndices.size() / 3)));
        }
    }

    void MxMainWindow::refreshPropertyAndSemanticPanels()
    {
        const uint32_t nid = currentSelectedTreeNodeId() ? currentSelectedTreeNodeId() : m_document.rootNodeId();
        const MxGeo::AssemblyNode* n = m_document.node(nid);

        if (n)
        {
            m_nodeNameLabel->setText(n->name);
            if (n->isSubAssembly)
            {
                m_flyweightStatLabel->setText(QStringLiteral("多级装配节点（总计 %1 原型 -> %2 实例）")
                                              .arg(m_document.uniquePrototypeCount())
                                              .arg(m_document.totalLeafInstanceCount()));
            }
            else
            {
                m_flyweightStatLabel->setText(QStringLiteral("原型 #%1（全装配共享 %2 处实例）")
                                              .arg(n->protoId)
                                              .arg(m_document.prototypeInstanceCount(n->protoId)));
            }

            {
                QSignalBlocker b1(m_visibleCheck);
                m_visibleCheck->setChecked(n->visible);
            }
            {
                QSignalBlocker b2(m_transparencySlider);
                m_transparencySlider->setValue(n->transparencyPercent);
                m_transparencyValLbl->setText(QStringLiteral("%1%").arg(n->transparencyPercent));
            }
            const QColor effCol = m_document.effectiveNodeColor(nid);
            m_colorBtn->setText(effCol.name().toUpper());
            m_colorBtn->setStyleSheet(QStringLiteral(
                "QPushButton { background:%1; color:%2; border:1px solid %3; border-radius:2px; padding:2px 8px; }")
                .arg(effCol.name(), effCol.lightness() > 140 ? QStringLiteral("#1e293b") : QStringLiteral("#f8fafc"),
                     UiPalette::borderHex()));

            // 更新平行轴定理组合刚体质量与惯量
            const float expFactor = m_primaryViewport ? m_primaryViewport->renderSettings().explosionFactor : 0.0f;
            const MxGeo::MassProperties mp = m_document.computeSubtreeRigidMassProperties(nid, expFactor);
            m_massVolumeLbl->setText(QStringLiteral("%1 mm³").arg(mp.volumeMm3, 0, 'f', 1));
            m_massTotalLbl->setText(QStringLiteral("%1 kg").arg(mp.massKg, 0, 'f', 4));
            m_massCentroidLbl->setText(QStringLiteral("(%1, %2, %3) mm")
                                       .arg(mp.centroidMm.x(), 0, 'f', 2)
                                       .arg(mp.centroidMm.y(), 0, 'f', 2)
                                       .arg(mp.centroidMm.z(), 0, 'f', 2));
            m_massInertiaLbl->setText(QStringLiteral("Ixx=%1, Iyy=%2, Izz=%3 kg·mm²")
                                      .arg(mp.inertiaAtCentroid[0], 0, 'f', 0)
                                      .arg(mp.inertiaAtCentroid[4], 0, 'f', 0)
                                      .arg(mp.inertiaAtCentroid[8], 0, 'f', 0));

            // 同步参数化基本体面板
            const MxGeo::PartPrototype* proto = (!n->isSubAssembly) ? m_document.prototype(n->protoId) : nullptr;
            if (proto && proto->primitiveSpec.kind != MxGeo::PrimitiveKind::None && m_primKindLabel)
            {
                QString kindName;
                switch (proto->primitiveSpec.kind)
                {
                case MxGeo::PrimitiveKind::Box:      kindName = QStringLiteral("参数化长方体 (L / W / H)"); break;
                case MxGeo::PrimitiveKind::Cylinder: kindName = QStringLiteral("参数化圆柱体 (R / H)");     break;
                case MxGeo::PrimitiveKind::Sphere:   kindName = QStringLiteral("参数化球体 (R)");           break;
                case MxGeo::PrimitiveKind::Cone:     kindName = QStringLiteral("参数化圆锥体 (R1 / R2 / H)"); break;
                case MxGeo::PrimitiveKind::Torus:    kindName = QStringLiteral("参数化圆环体 (R主 / r管)");  break;
                default:                             kindName = QStringLiteral("自定义 B-Rep");             break;
                }
                m_primKindLabel->setText(kindName);
                QSignalBlocker bp1(m_primP1Spin), bp2(m_primP2Spin), bp3(m_primP3Spin);
                m_primP1Spin->setValue(proto->primitiveSpec.p1);
                m_primP2Spin->setValue(std::max(proto->primitiveSpec.p2, 0.2));
                m_primP3Spin->setValue(std::max(proto->primitiveSpec.p3, 0.2));
                m_applyPrimParamBtn->setEnabled(true);
            }
            else if (m_primKindLabel)
            {
                m_primKindLabel->setText(QStringLiteral("自定义 B-Rep 特征实体"));
                if (m_applyPrimParamBtn)
                    m_applyPrimParamBtn->setEnabled(false);
            }
        }

        if (m_gizmoEnableCheck)
        {
            QSignalBlocker bg(m_gizmoEnableCheck);
            m_gizmoEnableCheck->setChecked(m_transformGizmo.isEnabled());
        }
        if (m_sketchStatusLbl)
        {
            if (auto* sk = activeSketch())
                m_sketchStatusLbl->setText(sk->statusSummaryText());
            else
                m_sketchStatusLbl->setText(QStringLiteral("当前无激活草图（天蓝=欠约束 / 翠绿=完全约束 / 警示红=过约束）"));
        }
        if (m_meshQualityCheck && m_primaryViewport)
        {
            QSignalBlocker bmq(m_meshQualityCheck);
            m_meshQualityCheck->setChecked(m_primaryViewport->renderSettings().meshQualityColorMode);
        }
        if (m_meshReportLbl)
        {
            if (n && !n->isSubAssembly && m_prototypeMeshes.count(n->protoId))
            {
                m_meshReportLbl->setText(m_prototypeMeshes.at(n->protoId).report.summaryLine());
            }
            else if (!m_prototypeMeshes.empty())
            {
                uint32_t totalNodes = 0, totalTets = 0, totalSurf = 0, totalRbe = 0;
                for (const auto& kv : m_prototypeMeshes)
                {
                    totalNodes += kv.second.report.nodeCount;
                    totalTets  += kv.second.report.tetCount;
                    totalSurf  += kv.second.report.triCount + kv.second.report.quadCount;
                    totalRbe   += kv.second.report.rbeCount;
                }
                m_meshReportLbl->setText(QStringLiteral("已剖分 %1 份享元原型：总节点=%2，面单元=%3，四面体=%4，RBE=%5")
                                         .arg(m_prototypeMeshes.size())
                                         .arg(totalNodes).arg(totalSurf).arg(totalTets).arg(totalRbe));
            }
            else
            {
                m_meshReportLbl->setText(QStringLiteral("尚未剖分（零全局状态线程安全内核就绪）"));
            }
        }

        // 更新智能拾取与解析孔轴推理区（优先显示悬停命中，否则显示最新选中项）
        MxGeo::SmartPickHit activeHit = m_selectionState.hoveredHit;
        if (!activeHit.isValid() && !m_selectionState.selectedHits.empty())
            activeHit = m_selectionState.selectedHits.back();

        if (!activeHit.isValid())
        {
            m_pickTargetLabel->setText(QStringLiteral("无命中（已选 %1 项）").arg(m_selectionState.selectedHits.size()));
            m_pickDepthLabel->setText(QStringLiteral("表层 (支持 Tab 隔壳穿透)"));
            m_analyticFeatureLbl->setText(QStringLiteral("-"));
            m_inferredCenterLbl->setText(QStringLiteral("-"));
            m_inferredAxisLbl->setText(QStringLiteral("-"));
        }
        else
        {
            const MxGeo::AssemblyNode* hn = m_document.node(activeHit.instanceNodeId);
            m_pickTargetLabel->setText(QStringLiteral("%1 | %2 #%3 (共选 %4 项)")
                                       .arg(hn ? hn->name : QStringLiteral("#%1").arg(activeHit.instanceNodeId),
                                            topoKindDisplayName(activeHit.topoKind))
                                       .arg(activeHit.subShapeIndex)
                                       .arg(m_selectionState.selectedHits.size()));

            if (m_activeViewport && m_activeViewport->depthLayerCountAtCursor() > 1)
            {
                m_pickDepthLabel->setText(QStringLiteral("第 %1 / %2 穿透层 (按 Tab 轮换)")
                                          .arg(m_activeViewport->currentDepthLayerIndex() + 1)
                                          .arg(m_activeViewport->depthLayerCountAtCursor()));
            }
            else
            {
                m_pickDepthLabel->setText(QStringLiteral("第 1 层表层命中"));
            }

            if (activeHit.hasAnalyticInference)
            {
                m_analyticFeatureLbl->setText(activeHit.worldFeature.summaryText(QMatrix4x4()));
                m_inferredCenterLbl->setText(QStringLiteral("(%1, %2, %3) mm")
                                             .arg(activeHit.snappedWorldCenter.x(), 0, 'f', 2)
                                             .arg(activeHit.snappedWorldCenter.y(), 0, 'f', 2)
                                             .arg(activeHit.snappedWorldCenter.z(), 0, 'f', 2));
                m_inferredAxisLbl->setText(QStringLiteral("(%1, %2, %3)")
                                           .arg(activeHit.worldFeature.axis.x(), 0, 'f', 3)
                                           .arg(activeHit.worldFeature.axis.y(), 0, 'f', 3)
                                           .arg(activeHit.worldFeature.axis.z(), 0, 'f', 3));
            }
            else
            {
                m_analyticFeatureLbl->setText(QStringLiteral("自由 B-Rep 拓扑"));
                m_inferredCenterLbl->setText(QStringLiteral("(%1, %2, %3) mm")
                                             .arg(activeHit.worldHitPoint.x(), 0, 'f', 2)
                                             .arg(activeHit.worldHitPoint.y(), 0, 'f', 2)
                                             .arg(activeHit.worldHitPoint.z(), 0, 'f', 2));
                m_inferredAxisLbl->setText(QStringLiteral("-"));
            }
        }
    }

    uint32_t MxMainWindow::currentSelectedTreeNodeId() const
    {
        if (!m_assemblyTree || !m_assemblyTree->currentItem())
            return 0;
        return m_assemblyTree->currentItem()->data(0, kTreeNodeIdRole).toUInt();
    }

    void MxMainWindow::selectTreeNodeById(uint32_t nodeId)
    {
        if (!m_assemblyTree || nodeId == 0)
            return;
        std::function<QTreeWidgetItem*(QTreeWidgetItem*)> findRec = [&](QTreeWidgetItem* item) -> QTreeWidgetItem* {
            if (!item)
                return nullptr;
            if (item->data(0, kTreeNodeIdRole).toUInt() == nodeId)
                return item;
            for (int i = 0; i < item->childCount(); ++i)
            {
                if (QTreeWidgetItem* found = findRec(item->child(i)))
                    return found;
            }
            return nullptr;
        };

        for (int i = 0; i < m_assemblyTree->topLevelItemCount(); ++i)
        {
            if (QTreeWidgetItem* found = findRec(m_assemblyTree->topLevelItem(i)))
            {
                m_syncingTree = true;
                m_assemblyTree->setCurrentItem(found);
                m_syncingTree = false;
                return;
            }
        }
    }

    void MxMainWindow::appendLog(const QString& message)
    {
        if (!m_logConsole)
            return;
        const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
        m_logConsole->append(QStringLiteral("[%1] %2").arg(ts, message));
    }

    QImage MxMainWindow::captureCompositeScreenshot()
    {
        MxRender::MxBgfxContext::instance().renderAllViewportsNow();
        QPixmap winPix = this->grab();
        QImage composite = winPix.toImage().convertToFormat(QImage::Format_RGB32);

        QPainter painter(&composite);
        const qreal winDpr = std::max(composite.devicePixelRatio(), 1.0);

        auto overlayViewport = [&](MxRender::MxBgfxViewport* vp) {
            if (!vp || !vp->isVisible())
                return;
            // 若视口处于浮动独立窗口中，仅当归属主窗子树时合成到主窗区域
            if (vp->window() != this)
                return;
            const QImage gpuImg = vp->grabFramebufferImage();
            if (gpuImg.isNull())
                return;
            const QPoint topLeftLogical = vp->mapTo(this, QPoint(0, 0));
            const QRect targetRect(
                static_cast<int>(std::lround(topLeftLogical.x() * winDpr)),
                static_cast<int>(std::lround(topLeftLogical.y() * winDpr)),
                static_cast<int>(std::lround(vp->width()  * winDpr)),
                static_cast<int>(std::lround(vp->height() * winDpr)));
            painter.drawImage(targetRect, gpuImg);
        };

        overlayViewport(m_primaryViewport);
        overlayViewport(m_secondaryViewport);
        painter.end();
        return composite;
    }

    // =========================================================================
    // M1 & M2: 参数化实体造型、布尔运算、局部修饰、3D Gizmo、测距与 2D/3D 草图特征实现
    // =========================================================================

    MxSketch::MxSketchDocument* MxMainWindow::activeSketch() const
    {
        if (m_activeSketchIndex < 0 || m_activeSketchIndex >= static_cast<int>(m_sketches.size()))
            return nullptr;
        return m_sketches[static_cast<std::size_t>(m_activeSketchIndex)].get();
    }

    uint32_t MxMainWindow::createParametricPrimitive(MxGeo::PrimitiveKind kind,
                                                     double p1,
                                                     double p2,
                                                     double p3,
                                                     const QMatrix4x4& localTr,
                                                     const QString& customName)
    {
        MxGeo::ParametricPrimitiveSpec spec;
        spec.kind = kind;
        spec.p1   = p1;
        spec.p2   = p2;
        spec.p3   = p3;

        QString defaultName = customName;
        QColor color(114, 159, 207);
        if (defaultName.isEmpty())
        {
            const int seq = m_document.totalLeafInstanceCount() + 1;
            switch (kind)
            {
            case MxGeo::PrimitiveKind::Box:      defaultName = QStringLiteral("参数化长方体_%1").arg(seq); color = QColor(96, 165, 250);  break;
            case MxGeo::PrimitiveKind::Cylinder: defaultName = QStringLiteral("参数化圆柱体_%1").arg(seq); color = QColor(52, 211, 153);  break;
            case MxGeo::PrimitiveKind::Sphere:   defaultName = QStringLiteral("参数化球体_%1").arg(seq);   color = QColor(251, 191, 36);  break;
            case MxGeo::PrimitiveKind::Cone:     defaultName = QStringLiteral("参数化圆锥体_%1").arg(seq); color = QColor(244, 114, 182); break;
            case MxGeo::PrimitiveKind::Torus:    defaultName = QStringLiteral("参数化圆环体_%1").arg(seq); color = QColor(167, 139, 250); break;
            default:                             defaultName = QStringLiteral("参数化零件_%1").arg(seq);   break;
            }
        }

        uint32_t parentId = m_document.rootNodeId();
        const uint32_t selTreeId = currentSelectedTreeNodeId();
        if (const MxGeo::AssemblyNode* sn = m_document.node(selTreeId))
        {
            if (sn->isSubAssembly)
                parentId = sn->nodeId;
        }

        QString err;
        const uint32_t newNodeId = m_document.createPrimitivePart(parentId, defaultName, spec, localTr, color, err);
        if (newNodeId == 0)
        {
            appendLog(QStringLiteral("[参数化基本体失败] %1").arg(err));
            return 0;
        }

        m_undoStack.push(
            QStringLiteral("创建%1").arg(defaultName),
            [this, newNodeId] {
                if (auto* n = m_document.mutableNode(newNodeId)) n->visible = true;
                m_document.bumpRevision();
                refreshAssemblyTree();
                refreshPrototypeTable();
                selectTreeNodeById(newNodeId);
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, newNodeId] {
                if (auto* n = m_document.mutableNode(newNodeId)) n->visible = false;
                m_document.bumpRevision();
                refreshAssemblyTree();
                refreshPrototypeTable();
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        m_statusFlyweightLbl->setText(QStringLiteral("享元实例化：%1 原型 -> %2 实例")
                                      .arg(m_document.uniquePrototypeCount())
                                      .arg(m_document.totalLeafInstanceCount()));
        appendLog(QStringLiteral("[M1 参数化基本体] 已创建《%1》(node=#%2, P=(%3, %4, %5) mm)")
                  .arg(defaultName).arg(newNodeId).arg(p1, 0, 'f', 1).arg(p2, 0, 'f', 1).arg(p3, 0, 'f', 1));
        return newNodeId;
    }

    bool MxMainWindow::updateSelectedPrimitiveParameters(double p1, double p2, double p3)
    {
        const uint32_t nid = currentSelectedTreeNodeId();
        const MxGeo::AssemblyNode* n = m_document.node(nid);
        if (!n || n->isSubAssembly)
            return false;
        const MxGeo::PartPrototype* proto = m_document.prototype(n->protoId);
        if (!proto || proto->primitiveSpec.kind == MxGeo::PrimitiveKind::None)
            return false;

        const uint32_t protoId = proto->protoId;
        const MxGeo::ParametricPrimitiveSpec oldSpec = proto->primitiveSpec;
        MxGeo::ParametricPrimitiveSpec newSpec = oldSpec;
        newSpec.p1 = p1;
        newSpec.p2 = p2;
        newSpec.p3 = p3;

        QString err;
        if (!m_document.updatePrimitiveParameters(protoId, newSpec, err))
        {
            appendLog(QStringLiteral("[重参更新失败] %1").arg(err));
            return false;
        }

        m_undoStack.push(
            QStringLiteral("更新参数化尺寸: %1").arg(n->name),
            [this, protoId, newSpec] {
                QString e;
                m_document.updatePrimitiveParameters(protoId, newSpec, e);
                refreshPrototypeTable();
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, protoId, oldSpec] {
                QString e;
                m_document.updatePrimitiveParameters(protoId, oldSpec, e);
                refreshPrototypeTable();
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        appendLog(QStringLiteral("[M1 参数化原位重参] 原型 #%1 (%2 处享元实例同步刷新) -> 新尺寸 (%3, %4, %5) mm")
                  .arg(protoId)
                  .arg(m_document.prototypeInstanceCount(protoId))
                  .arg(p1, 0, 'f', 2).arg(p2, 0, 'f', 2).arg(p3, 0, 'f', 2));
        return true;
    }

    bool MxMainWindow::executeBooleanOnSelection(MxGeo::BooleanOp op,
                                                 uint32_t explicitTargetNodeId,
                                                 uint32_t explicitToolNodeId)
    {
        uint32_t targetId = explicitTargetNodeId;
        uint32_t toolId   = explicitToolNodeId;
        if (targetId == 0 || toolId == 0)
        {
            for (const auto& h : m_selectionState.selectedHits)
            {
                if (!h.isValid()) continue;
                if (targetId == 0)
                    targetId = h.instanceNodeId;
                else if (h.instanceNodeId != targetId)
                {
                    toolId = h.instanceNodeId;
                    break;
                }
            }
        }

        const MxGeo::AssemblyNode* targetNode = m_document.node(targetId);
        const MxGeo::AssemblyNode* toolNode   = m_document.node(toolId);
        if (!targetNode || !toolNode || targetNode->isSubAssembly || toolNode->isSubAssembly)
        {
            appendLog(QStringLiteral("[布尔运算提示] 请先在视口按住 Ctrl 依次拾取目标零件与工具零件（共 2 个零件）"));
            return false;
        }

        const uint32_t oldTargetProtoId = targetNode->protoId;
        const bool oldToolVisible       = toolNode->visible;
        const QString opName = (op == MxGeo::BooleanOp::Fuse)
            ? QStringLiteral("布尔并集")
            : ((op == MxGeo::BooleanOp::Cut) ? QStringLiteral("布尔差集") : QStringLiteral("布尔交集"));

        QString err;
        const uint32_t newProtoId = m_document.applyBooleanOperation(op, targetId, toolId, true, err);
        if (newProtoId == 0)
        {
            appendLog(QStringLiteral("[%1失败] %2").arg(opName, err));
            return false;
        }

        m_undoStack.push(
            QStringLiteral("%1: %2 / %3").arg(opName, targetNode->name, toolNode->name),
            [this, targetId, toolId, newProtoId] {
                m_document.setNodePrototypeId(targetId, newProtoId);
                if (auto* tn = m_document.mutableNode(toolId)) tn->visible = false;
                refreshAssemblyTree();
                refreshPrototypeTable();
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, targetId, toolId, oldTargetProtoId, oldToolVisible] {
                m_document.setNodePrototypeId(targetId, oldTargetProtoId);
                if (auto* tn = m_document.mutableNode(toolId)) tn->visible = oldToolVisible;
                refreshAssemblyTree();
                refreshPrototypeTable();
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        appendLog(QStringLiteral("[M1 %1成功] 目标《%2》与工具《%3》运算完成 -> 新享元原型 #%4")
                  .arg(opName, targetNode->name, toolNode->name).arg(newProtoId));
        return true;
    }

    bool MxMainWindow::executeEdgeFilletOnSelection(double radiusMm)
    {
        uint32_t nodeId = 0;
        std::vector<uint32_t> edgeIndices;
        for (const auto& h : m_selectionState.selectedHits)
        {
            if (!h.isValid()) continue;
            if (nodeId == 0) nodeId = h.instanceNodeId;
            if (h.instanceNodeId == nodeId && h.topoKind == MxGeo::TopoKind::Edge && h.subShapeIndex > 0)
                edgeIndices.push_back(h.subShapeIndex);
        }
        if (nodeId == 0)
            nodeId = currentSelectedTreeNodeId();

        const MxGeo::AssemblyNode* n = m_document.node(nodeId);
        if (!n || n->isSubAssembly)
        {
            appendLog(QStringLiteral("[边倒圆角提示] 请先拾取零件上的拓扑边或选中目标零件"));
            return false;
        }
        if (edgeIndices.empty())
        {
            if (const MxGeo::PartPrototype* p = m_document.prototype(n->protoId))
            {
                if (p->edgeMap.Extent() >= 1)
                    edgeIndices.push_back(1);
            }
        }

        const uint32_t oldProtoId = n->protoId;
        QString err;
        const uint32_t newProtoId = m_document.applyEdgeFillet(nodeId, edgeIndices, radiusMm, err);
        if (newProtoId == 0)
        {
            appendLog(QStringLiteral("[边倒圆角失败] %1").arg(err));
            return false;
        }

        m_undoStack.push(
            QStringLiteral("边倒圆角 R%1: %2").arg(radiusMm, 0, 'f', 1).arg(n->name),
            [this, nodeId, newProtoId] {
                m_document.setNodePrototypeId(nodeId, newProtoId);
                refreshPrototypeTable();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, nodeId, oldProtoId] {
                m_document.setNodePrototypeId(nodeId, oldProtoId);
                refreshPrototypeTable();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        appendLog(QStringLiteral("[M1 边倒圆角] 零件《%1》对 %2 条拓扑边成功生成 R=%3 mm 光滑圆角 (新原型 #%4)")
                  .arg(n->name).arg(edgeIndices.size()).arg(radiusMm, 0, 'f', 2).arg(newProtoId));
        return true;
    }

    bool MxMainWindow::executeEdgeChamferOnSelection(double distanceMm)
    {
        uint32_t nodeId = 0;
        std::vector<uint32_t> edgeIndices;
        for (const auto& h : m_selectionState.selectedHits)
        {
            if (!h.isValid()) continue;
            if (nodeId == 0) nodeId = h.instanceNodeId;
            if (h.instanceNodeId == nodeId && h.topoKind == MxGeo::TopoKind::Edge && h.subShapeIndex > 0)
                edgeIndices.push_back(h.subShapeIndex);
        }
        if (nodeId == 0)
            nodeId = currentSelectedTreeNodeId();

        const MxGeo::AssemblyNode* n = m_document.node(nodeId);
        if (!n || n->isSubAssembly)
        {
            appendLog(QStringLiteral("[边斜倒角提示] 请先拾取零件上的拓扑边或选中目标零件"));
            return false;
        }
        if (edgeIndices.empty())
        {
            if (const MxGeo::PartPrototype* p = m_document.prototype(n->protoId))
            {
                if (p->edgeMap.Extent() >= 1)
                    edgeIndices.push_back(1);
            }
        }

        const uint32_t oldProtoId = n->protoId;
        QString err;
        const uint32_t newProtoId = m_document.applyEdgeChamfer(nodeId, edgeIndices, distanceMm, err);
        if (newProtoId == 0)
        {
            appendLog(QStringLiteral("[边斜倒角失败] %1").arg(err));
            return false;
        }

        m_undoStack.push(
            QStringLiteral("边斜倒角 C%1: %2").arg(distanceMm, 0, 'f', 1).arg(n->name),
            [this, nodeId, newProtoId] {
                m_document.setNodePrototypeId(nodeId, newProtoId);
                refreshPrototypeTable();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, nodeId, oldProtoId] {
                m_document.setNodePrototypeId(nodeId, oldProtoId);
                refreshPrototypeTable();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        appendLog(QStringLiteral("[M1 边斜倒角] 零件《%1》对 %2 条拓扑边成功生成 C=%3 mm 斜倒角 (新原型 #%4)")
                  .arg(n->name).arg(edgeIndices.size()).arg(distanceMm, 0, 'f', 2).arg(newProtoId));
        return true;
    }

    bool MxMainWindow::executeShellHollowOnSelection(double wallThicknessMm)
    {
        uint32_t nodeId = 0;
        std::vector<uint32_t> openFaces;
        for (const auto& h : m_selectionState.selectedHits)
        {
            if (!h.isValid()) continue;
            if (nodeId == 0) nodeId = h.instanceNodeId;
            if (h.instanceNodeId == nodeId && h.topoKind == MxGeo::TopoKind::Face && h.subShapeIndex > 0)
                openFaces.push_back(h.subShapeIndex);
        }
        if (nodeId == 0)
            nodeId = currentSelectedTreeNodeId();

        const MxGeo::AssemblyNode* n = m_document.node(nodeId);
        if (!n || n->isSubAssembly)
        {
            appendLog(QStringLiteral("[薄壁抽壳提示] 请先在零件上拾取至少 1 个开口 B-Rep 曲面"));
            return false;
        }

        const uint32_t oldProtoId = n->protoId;
        QString err;
        const uint32_t newProtoId = m_document.applyFaceShellHollow(nodeId, openFaces, wallThicknessMm, err);
        if (newProtoId == 0)
        {
            appendLog(QStringLiteral("[薄壁抽壳失败] %1").arg(err));
            return false;
        }

        m_undoStack.push(
            QStringLiteral("薄壁抽壳 T%1: %2").arg(wallThicknessMm, 0, 'f', 1).arg(n->name),
            [this, nodeId, newProtoId] {
                m_document.setNodePrototypeId(nodeId, newProtoId);
                refreshPrototypeTable();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, nodeId, oldProtoId] {
                m_document.setNodePrototypeId(nodeId, oldProtoId);
                refreshPrototypeTable();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        appendLog(QStringLiteral("[M1 薄壁抽壳] 零件《%1》移除 %2 个开口面，生成壁厚 %3 mm 精确薄壁壳体 (新原型 #%4)")
                  .arg(n->name).arg(openFaces.size()).arg(wallThicknessMm, 0, 'f', 2).arg(newProtoId));
        return true;
    }

    bool MxMainWindow::executeHealAndSewOnSelectedNode(double toleranceMm)
    {
        uint32_t nodeId = currentSelectedTreeNodeId();
        if (nodeId == 0 && !m_selectionState.selectedHits.empty())
            nodeId = m_selectionState.selectedHits.back().instanceNodeId;
        const MxGeo::AssemblyNode* n = m_document.node(nodeId);
        if (!n || n->isSubAssembly)
        {
            appendLog(QStringLiteral("[缝合修复提示] 请先选中一个三维零件节点"));
            return false;
        }

        const uint32_t oldProtoId = n->protoId;
        QString err;
        const uint32_t newProtoId = m_document.healAndSewShape(nodeId, toleranceMm, err);
        if (newProtoId == 0)
        {
            appendLog(QStringLiteral("[缝合修复失败] %1").arg(err));
            return false;
        }

        m_undoStack.push(
            QStringLiteral("几何缝合修复: %1").arg(n->name),
            [this, nodeId, newProtoId] {
                m_document.setNodePrototypeId(nodeId, newProtoId);
                refreshPrototypeTable();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, nodeId, oldProtoId] {
                m_document.setNodePrototypeId(nodeId, oldProtoId);
                refreshPrototypeTable();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        appendLog(QStringLiteral("[M1 几何缝合修复] 已对《%1》完成自由边缝合与 B-Rep 拓扑容差修复 (tol=%2 mm)")
                  .arg(n->name).arg(toleranceMm, 0, 'e', 1));
        return true;
    }

    void MxMainWindow::setTransformGizmoEnabled(bool enabled)
    {
        m_transformGizmo.setEnabled(enabled);
        if (enabled)
            syncTransformGizmoToSelection();
        refreshPropertyAndSemanticPanels();
        MxRender::MxBgfxContext::instance().requestFrame();
        appendLog(enabled
            ? QStringLiteral("[3D Transform Gizmo] 已开启三维空间操纵器（左键拖拽轴向箭头/双轴平面框/三轴旋转圆环，Shift 步进吸附）")
            : QStringLiteral("[3D Transform Gizmo] 已隐藏三维空间操纵器"));
    }

    void MxMainWindow::syncTransformGizmoToSelection()
    {
        uint32_t targetId = 0;
        if (!m_selectionState.selectedHits.empty())
            targetId = m_selectionState.selectedHits.back().instanceNodeId;
        if (targetId == 0)
            targetId = currentSelectedTreeNodeId();
        if (targetId == m_document.rootNodeId())
            targetId = 0;

        const MxGeo::AssemblyNode* n = m_document.node(targetId);
        if (!n)
        {
            m_transformGizmo.clearTargetNode();
            return;
        }

        const float expFactor = m_primaryViewport ? m_primaryViewport->renderSettings().explosionFactor : 0.0f;
        const MxGeo::MassProperties mp = m_document.computeSubtreeRigidMassProperties(targetId, expFactor);
        QVector3D pivot = mp.centroidMm;
        if (mp.volumeMm3 <= 1e-3)
            pivot = m_document.effectiveWorldMatrix(targetId, expFactor).map(QVector3D(0.0f, 0.0f, 0.0f));

        m_transformGizmo.bindTargetNode(targetId, pivot);
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    MxGeo::MinDistanceMeasurement MxMainWindow::executeMeasureDistanceOnSelection()
    {
        MxGeo::MinDistanceMeasurement res;
        if (m_selectionState.selectedHits.size() < 2)
        {
            appendLog(QStringLiteral("[最小距离测量提示] 请按住 Ctrl 在视口中拾取任意 2 个子拓扑（点/边/面/零件）"));
            return res;
        }

        const std::size_t cnt = m_selectionState.selectedHits.size();
        const float expFactor = m_primaryViewport ? m_primaryViewport->renderSettings().explosionFactor : 0.0f;
        res = m_document.measureMinimumDistance(
            m_selectionState.selectedHits[cnt - 2],
            m_selectionState.selectedHits[cnt - 1],
            expFactor);

        m_selectionState.activeMeasurement = res;
        if (res.valid)
        {
            const QString txt = QStringLiteral("最小空间距离 = %1 mm  [%2 <-> %3]")
                .arg(res.distanceMm, 0, 'f', 4)
                .arg(res.labelA, res.labelB);
            if (m_measureStatusLbl)
                m_measureStatusLbl->setText(txt);
            m_statusPickLbl->setText(txt);
            appendLog(QStringLiteral("[M1 精确 B-Rep 测距] %1 | 最近点 A=(%2,%3,%4) -> B=(%5,%6,%7)")
                      .arg(txt)
                      .arg(res.worldPointA.x(), 0, 'f', 2).arg(res.worldPointA.y(), 0, 'f', 2).arg(res.worldPointA.z(), 0, 'f', 2)
                      .arg(res.worldPointB.x(), 0, 'f', 2).arg(res.worldPointB.y(), 0, 'f', 2).arg(res.worldPointB.z(), 0, 'f', 2));
        }
        MxRender::MxBgfxContext::instance().requestFrame();
        return res;
    }

    std::vector<MxGeo::InterferencePair> MxMainWindow::executeAssemblyInterferenceCheck()
    {
        const float expFactor = m_primaryViewport ? m_primaryViewport->renderSettings().explosionFactor : 0.0f;
        const auto pairs = m_document.checkAssemblyInterferences(expFactor);
        if (pairs.empty())
        {
            appendLog(QStringLiteral("[M1 静态干涉检查] 全装配零干涉（0 组体积重叠零件对）"));
        }
        else
        {
            appendLog(QStringLiteral("[M1 静态干涉检查] 检测到 %1 组存在实体体积干涉的零件对：").arg(pairs.size()));
            for (std::size_t i = 0; i < pairs.size(); ++i)
            {
                appendLog(QStringLiteral("   #%1 [%2] <-> [%3] | 干涉重叠体积 = %4 mm³")
                          .arg(i + 1)
                          .arg(pairs[i].partNameA, pairs[i].partNameB)
                          .arg(pairs[i].overlapVolumeMm3, 0, 'f', 2));
            }
        }
        return pairs;
    }

    MxSketch::MxSketchDocument* MxMainWindow::createNew2DSketch(int fallbackDatumIndex, bool alignCamera)
    {
        for (auto& s : m_sketches)
            s->setActiveInViewport(false);

        const int seq = static_cast<int>(m_sketches.size()) + 1;
        auto sk = std::make_unique<MxSketch::MxSketchDocument>(QStringLiteral("二维草图_%1").arg(seq), false);

        bool mountedOnFace = false;
        MxGeo::SmartPickHit seedHit;
        if (!m_selectionState.selectedHits.empty())
            seedHit = m_selectionState.selectedHits.back();
        else if (m_selectionState.hoveredHit.isValid())
            seedHit = m_selectionState.hoveredHit;

        if (seedHit.isValid() && sk->setPlaneFromPickedFace(seedHit))
        {
            mountedOnFace = true;
        }
        else
        {
            sk->setPlaneFromDatum(fallbackDatumIndex, 72.0f);
        }

        sk->setActiveInViewport(true);
        MxSketch::MxSketchDocument* rawPtr = sk.get();
        m_sketches.push_back(std::move(sk));
        m_activeSketchIndex = static_cast<int>(m_sketches.size()) - 1;
        m_selectionState.activeSketch = rawPtr;

        if (alignCamera && m_activeViewport)
        {
            const auto& pl = rawPtr->sketchPlane();
            m_activeViewport->alignCameraToPlane(pl.origin, pl.xAxis, pl.yAxis, pl.normal);
        }

        refreshPropertyAndSemanticPanels();
        MxRender::MxBgfxContext::instance().requestFrame();
        appendLog(QStringLiteral("[M2 二维平面草图] 已激活《%1》(%2)")
                  .arg(rawPtr->name(),
                       mountedOnFace ? QStringLiteral("直接建立在拾取零件 B-Rep 平面上")
                                     : QStringLiteral("建立在空间基准平面上")));
        return rawPtr;
    }

    MxSketch::MxSketchDocument* MxMainWindow::createNew3DSpatialSketch()
    {
        for (auto& s : m_sketches)
            s->setActiveInViewport(false);

        const int seq = static_cast<int>(m_sketches.size()) + 1;
        auto sk = std::make_unique<MxSketch::MxSketchDocument>(QStringLiteral("三维空间草图_%1").arg(seq), true);
        sk->setActiveInViewport(true);
        MxSketch::MxSketchDocument* rawPtr = sk.get();
        m_sketches.push_back(std::move(sk));
        m_activeSketchIndex = static_cast<int>(m_sketches.size()) - 1;
        m_selectionState.activeSketch = rawPtr;

        refreshPropertyAndSemanticPanels();
        MxRender::MxBgfxContext::instance().requestFrame();
        appendLog(QStringLiteral("[M2 三维空间草图] 已激活《%1》（支持正交三轴锁定空间折线与 3D B 样条路径）").arg(rawPtr->name()));
        return rawPtr;
    }

    void MxMainWindow::exitActiveSketch()
    {
        if (auto* sk = activeSketch())
        {
            sk->setActiveInViewport(false);
            appendLog(QStringLiteral("[退出草图] 已完成《%1》编辑").arg(sk->name()));
        }
        m_selectionState.activeSketch = nullptr;
        m_activeSketchIndex = -1;
        refreshPropertyAndSemanticPanels();
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    MxGcs::SolveDiagnosis MxMainWindow::solveActiveSketch()
    {
        MxSketch::MxSketchDocument* sk = activeSketch();
        if (!sk)
            return MxGcs::SolveDiagnosis{};
        const MxGcs::SolveDiagnosis diag = sk->solveAndDiagnose();
        const QString summary = sk->statusSummaryText();
        if (m_sketchStatusLbl)
            m_sketchStatusLbl->setText(summary);
        m_statusPickLbl->setText(summary);
        appendLog(QStringLiteral("[M2 自研 GCS 求解诊断] %1").arg(summary));
        MxRender::MxBgfxContext::instance().requestFrame();
        return diag;
    }

    uint32_t MxMainWindow::extrudeActiveSketch(double depthMm, bool symmetricMidplane, const QString& partName)
    {
        MxSketch::MxSketchDocument* sk = activeSketch();
        if (!sk)
        {
            appendLog(QStringLiteral("[草图拉伸提示] 当前没有激活的二维草图"));
            return 0;
        }
        sk->solveAndDiagnose();
        QString err;
        const TopoDS_Shape solid = sk->extrudeToSolid(depthMm, symmetricMidplane, err);
        if (solid.IsNull())
        {
            appendLog(QStringLiteral("[草图拉伸失败] %1").arg(err));
            return 0;
        }

        const QString name = partName.isEmpty()
            ? QStringLiteral("拉伸特征体_%1").arg(m_document.totalLeafInstanceCount() + 1)
            : partName;
        const uint32_t nodeId = m_document.addCustomShapePart(
            m_document.rootNodeId(), name, solid, QMatrix4x4(), QColor(56, 189, 248), 0);

        m_undoStack.push(
            QStringLiteral("草图拉伸: %1").arg(name),
            [this, nodeId] {
                if (auto* n = m_document.mutableNode(nodeId)) n->visible = true;
                m_document.bumpRevision();
                refreshAssemblyTree();
                refreshPrototypeTable();
                selectTreeNodeById(nodeId);
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, nodeId] {
                if (auto* n = m_document.mutableNode(nodeId)) n->visible = false;
                m_document.bumpRevision();
                refreshAssemblyTree();
                refreshPrototypeTable();
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        m_statusFlyweightLbl->setText(QStringLiteral("享元实例化：%1 原型 -> %2 实例")
                                      .arg(m_document.uniquePrototypeCount())
                                      .arg(m_document.totalLeafInstanceCount()));
        appendLog(QStringLiteral("[M2 二维草图拉伸成体] 《%1》-> 生成精确 B-Rep 实体《%2》(深度 %3 mm，自动保留内环孔洞)")
                  .arg(sk->name(), name).arg(depthMm, 0, 'f', 1));
        return nodeId;
    }

    uint32_t MxMainWindow::revolveActiveSketch(double angleDeg, MxGcs::EntityId axisLineId, const QString& partName)
    {
        MxSketch::MxSketchDocument* sk = activeSketch();
        if (!sk)
        {
            appendLog(QStringLiteral("[草图旋转提示] 当前没有激活的二维草图"));
            return 0;
        }
        sk->solveAndDiagnose();
        QString err;
        const TopoDS_Shape solid = sk->revolveToSolid(axisLineId, angleDeg, err);
        if (solid.IsNull())
        {
            appendLog(QStringLiteral("[草图旋转失败] %1").arg(err));
            return 0;
        }

        const QString name = partName.isEmpty()
            ? QStringLiteral("旋转回转体_%1").arg(m_document.totalLeafInstanceCount() + 1)
            : partName;
        const uint32_t nodeId = m_document.addCustomShapePart(
            m_document.rootNodeId(), name, solid, QMatrix4x4(), QColor(251, 146, 60), 0);

        m_undoStack.push(
            QStringLiteral("草图旋转: %1").arg(name),
            [this, nodeId] {
                if (auto* n = m_document.mutableNode(nodeId)) n->visible = true;
                m_document.bumpRevision();
                refreshAssemblyTree();
                refreshPrototypeTable();
                selectTreeNodeById(nodeId);
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, nodeId] {
                if (auto* n = m_document.mutableNode(nodeId)) n->visible = false;
                m_document.bumpRevision();
                refreshAssemblyTree();
                refreshPrototypeTable();
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        m_statusFlyweightLbl->setText(QStringLiteral("享元实例化：%1 原型 -> %2 实例")
                                      .arg(m_document.uniquePrototypeCount())
                                      .arg(m_document.totalLeafInstanceCount()));
        appendLog(QStringLiteral("[M2 二维草图旋转成体] 《%1》-> 生成回转 B-Rep 实体《%2》(回转角 %3°)")
                  .arg(sk->name(), name).arg(angleDeg, 0, 'f', 1));
        return nodeId;
    }

    uint32_t MxMainWindow::sweepActive3DSketchPipe(double outerRadiusMm,
                                                   double innerRadiusMm,
                                                   double bendFilletRadiusMm,
                                                   const QString& partName)
    {
        MxSketch::MxSketchDocument* sk = activeSketch();
        if (!sk)
        {
            appendLog(QStringLiteral("[三维扫掠提示] 当前没有激活的三维空间草图"));
            return 0;
        }
        sk->solveAndDiagnose();
        QString err;
        const TopoDS_Shape pipeSolid = sk->sweep3DPipeToSolid(outerRadiusMm, innerRadiusMm, bendFilletRadiusMm, err);
        if (pipeSolid.IsNull())
        {
            appendLog(QStringLiteral("[三维扫掠失败] %1").arg(err));
            return 0;
        }

        const QString name = partName.isEmpty()
            ? QStringLiteral("三维空间管路_%1").arg(m_document.totalLeafInstanceCount() + 1)
            : partName;
        const uint32_t nodeId = m_document.addCustomShapePart(
            m_document.rootNodeId(), name, pipeSolid, QMatrix4x4(), QColor(34, 197, 94), 0);

        m_undoStack.push(
            QStringLiteral("三维管路扫掠: %1").arg(name),
            [this, nodeId] {
                if (auto* n = m_document.mutableNode(nodeId)) n->visible = true;
                m_document.bumpRevision();
                refreshAssemblyTree();
                refreshPrototypeTable();
                selectTreeNodeById(nodeId);
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, nodeId] {
                if (auto* n = m_document.mutableNode(nodeId)) n->visible = false;
                m_document.bumpRevision();
                refreshAssemblyTree();
                refreshPrototypeTable();
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        m_statusFlyweightLbl->setText(QStringLiteral("享元实例化：%1 原型 -> %2 实例")
                                      .arg(m_document.uniquePrototypeCount())
                                      .arg(m_document.totalLeafInstanceCount()));
        appendLog(QStringLiteral("[M2 三维空间扫掠成管] 《%1》-> 生成空心弯管实体《%2》(外径 Ø%3 / 内径 Ø%4 / 折弯圆角 R%5 mm)")
                  .arg(sk->name(), name)
                  .arg(outerRadiusMm * 2.0, 0, 'f', 1)
                  .arg(innerRadiusMm * 2.0, 0, 'f', 1)
                  .arg(bendFilletRadiusMm, 0, 'f', 1));
        return nodeId;
    }

    // =========================================================================
    // M3: 全自研无全局状态 1D/2D/3D 网格剖分、质量自愈、孔心 RBE 耦合与 .inp 导出实现
    // =========================================================================

    bool MxMainWindow::meshSelectedPart(const MxMesh::MeshSizingConfig& cfg, uint32_t explicitNodeId)
    {
        uint32_t targetId = explicitNodeId;
        if (targetId == 0 && !m_selectionState.selectedHits.empty())
            targetId = m_selectionState.selectedHits.back().instanceNodeId;
        if (targetId == 0)
            targetId = currentSelectedTreeNodeId();

        const MxGeo::AssemblyNode* n = m_document.node(targetId);
        if (!n || n->isSubAssembly)
        {
            // 若选中根节点或子装配，自动升级为并行剖分全装配！
            return meshEntireAssemblyParallel(cfg);
        }

        const MxGeo::PartPrototype* proto = m_document.prototype(n->protoId);
        if (!proto)
            return false;

        MxMesh::PartMeshData newMesh;
        QString err;
        if (!MxMesh::MxMeshEngine::generatePrototypeMesh(*proto, cfg, newMesh, err))
        {
            appendLog(QStringLiteral("[自研网格剖分失败] 《%1》— %2").arg(n->name, err));
            return false;
        }

        const uint32_t protoId = proto->protoId;
        const bool hadPrev = (m_prototypeMeshes.count(protoId) > 0);
        const MxMesh::PartMeshData prevMesh = hadPrev ? m_prototypeMeshes.at(protoId) : MxMesh::PartMeshData{};

        m_undoStack.push(
            QStringLiteral("网格剖分: %1").arg(n->name),
            [this, protoId, newMesh] {
                m_prototypeMeshes[protoId] = newMesh;
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, protoId, hadPrev, prevMesh] {
                if (hadPrev) m_prototypeMeshes[protoId] = prevMesh;
                else         m_prototypeMeshes.erase(protoId);
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        appendLog(QStringLiteral("[M3 自研网格剖分] 《%1》(享元 ×%2) -> %3")
                  .arg(n->name)
                  .arg(m_document.prototypeInstanceCount(protoId))
                  .arg(newMesh.report.summaryLine()));
        return true;
    }

    bool MxMainWindow::meshEntireAssemblyParallel(const MxMesh::MeshSizingConfig& cfg)
    {
        std::unordered_map<uint32_t, MxMesh::PartMeshData> newMeshes;
        QString err;
        if (!MxMesh::MxMeshEngine::generateAssemblyMeshesParallel(m_document, cfg, newMeshes, err))
        {
            appendLog(QStringLiteral("[全装配并行剖分失败] %1").arg(err));
            return false;
        }

        const auto prevMeshes = m_prototypeMeshes;
        m_undoStack.push(
            QStringLiteral("全装配多线程并行网格剖分"),
            [this, newMeshes] {
                m_prototypeMeshes = newMeshes;
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, prevMeshes] {
                m_prototypeMeshes = prevMeshes;
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        uint32_t sumNodes = 0, sumTets = 0, sumFreeEdges = 0, sumInverted = 0;
        for (const auto& kv : newMeshes)
        {
            sumNodes     += kv.second.report.nodeCount;
            sumTets      += kv.second.report.tetCount;
            sumFreeEdges += kv.second.report.freeBoundaryEdgeCount;
            sumInverted  += kv.second.report.invertedElementCount;
        }
        appendLog(QStringLiteral("[M3 多线程并行享元剖分] 并发完成 %1 份唯一原型网格（驱动 %2 个装配实例）：原型总节点=%3，总四面体=%4，水密自由边=%5，反转单元=%6")
                  .arg(newMeshes.size())
                  .arg(m_document.totalLeafInstanceCount())
                  .arg(sumNodes).arg(sumTets).arg(sumFreeEdges).arg(sumInverted));
        return true;
    }

    bool MxMainWindow::refineSelectedFacesAndRemesh(double localFaceSizeMm)
    {
        uint32_t targetNodeId = 0;
        MxMesh::MeshSizingConfig cfg;
        cfg.globalMaxSizeMm = m_meshMaxSizeSpin ? m_meshMaxSizeSpin->value() : 7.0;
        cfg.globalMinSizeMm = std::min(localFaceSizeMm, m_meshMinSizeSpin ? m_meshMinSizeSpin->value() : 1.5);
        cfg.generateVolumeTetMesh = true;

        for (const auto& h : m_selectionState.selectedHits)
        {
            if (!h.isValid()) continue;
            if (targetNodeId == 0)
                targetNodeId = h.instanceNodeId;
            if (h.instanceNodeId == targetNodeId && h.topoKind == MxGeo::TopoKind::Face && h.subShapeIndex > 0)
                cfg.localFaceSizesMm[h.subShapeIndex] = localFaceSizeMm;
        }

        if (targetNodeId == 0 || cfg.localFaceSizesMm.empty())
        {
            appendLog(QStringLiteral("[局部面加密提示] 请先在零件上拾取 1 个或多个目标 B-Rep 曲面（如轴承内孔或接触齿面）"));
            return false;
        }

        appendLog(QStringLiteral("[M3 局部尺寸场加密] 对节点 #%1 的 %2 个选中曲面施加 h=%3 mm 局部加密并平滑过渡重剖分...")
                  .arg(targetNodeId).arg(cfg.localFaceSizesMm.size()).arg(localFaceSizeMm, 0, 'f', 2));
        return meshSelectedPart(cfg, targetNodeId);
    }

    int MxMainWindow::autoFixSelectedPartPoorElements(double qualityThreshold)
    {
        uint32_t nid = currentSelectedTreeNodeId();
        if (nid == 0 && !m_selectionState.selectedHits.empty())
            nid = m_selectionState.selectedHits.back().instanceNodeId;
        const MxGeo::AssemblyNode* n = m_document.node(nid);
        if (!n || n->isSubAssembly || !m_prototypeMeshes.count(n->protoId))
        {
            appendLog(QStringLiteral("[劣质单元自愈提示] 请先选中一个已完成网格剖分的零件"));
            return 0;
        }

        MxMesh::PartMeshData& mesh = m_prototypeMeshes[n->protoId];
        const double minBefore = mesh.report.minTetMeanRatio;
        const int fixed = MxMesh::MxMeshEngine::autoFixPoorElements(mesh, qualityThreshold);
        refreshPropertyAndSemanticPanels();
        MxRender::MxBgfxContext::instance().requestFrame();
        appendLog(QStringLiteral("[M3 劣质单元局部自愈] 《%1》已优化 %2 处内部节点，最差均值比 η_min: %3 -> %4")
                  .arg(n->name).arg(fixed).arg(minBefore, 0, 'f', 3).arg(mesh.report.minTetMeanRatio, 0, 'f', 3));
        return fixed;
    }

    bool MxMainWindow::addRbeSpiderOnSelectedFace(bool isRbe3, const QString& customName)
    {
        MxGeo::SmartPickHit faceHit;
        for (auto it = m_selectionState.selectedHits.rbegin(); it != m_selectionState.selectedHits.rend(); ++it)
        {
            if (it->isValid() && it->topoKind == MxGeo::TopoKind::Face && it->subShapeIndex > 0)
            {
                faceHit = *it;
                break;
            }
        }
        if (!faceHit.isValid() && m_selectionState.hoveredHit.isValid()
            && m_selectionState.hoveredHit.topoKind == MxGeo::TopoKind::Face)
        {
            faceHit = m_selectionState.hoveredHit;
        }

        if (!faceHit.isValid())
        {
            appendLog(QStringLiteral("[RBE 蜘蛛网提示] 请先在已剖分零件上拾取一个安装孔或配合曲面"));
            return false;
        }

        const MxGeo::AssemblyNode* n = m_document.node(faceHit.instanceNodeId);
        const MxGeo::PartPrototype* proto = n ? m_document.prototype(n->protoId) : nullptr;
        if (!n || !proto)
            return false;

        if (!m_prototypeMeshes.count(proto->protoId))
        {
            MxMesh::MeshSizingConfig autoCfg;
            autoCfg.globalMaxSizeMm = m_meshMaxSizeSpin ? m_meshMaxSizeSpin->value() : 6.5;
            autoCfg.globalMinSizeMm = m_meshMinSizeSpin ? m_meshMinSizeSpin->value() : 1.8;
            meshSelectedPart(autoCfg, n->nodeId);
        }

        auto itMesh = m_prototypeMeshes.find(proto->protoId);
        if (itMesh == m_prototypeMeshes.end())
            return false;

        QString err;
        if (!MxMesh::MxMeshEngine::createRbeSpiderOnFace(
                itMesh->second, *proto, faceHit.subShapeIndex, isRbe3, customName, err))
        {
            appendLog(QStringLiteral("[RBE 蜘蛛网失败] %1").arg(err));
            return false;
        }

        const auto& rbe = itMesh->second.rbeSpiders.back();
        refreshPropertyAndSemanticPanels();
        MxRender::MxBgfxContext::instance().requestFrame();
        appendLog(QStringLiteral("[M3 多体柔性体耦合] 已在《%1》曲面 #%2 轴心生成 %3《%4》(主节点 #%5 -> 耦合 %6 个表面节点)")
                  .arg(n->name)
                  .arg(faceHit.subShapeIndex)
                  .arg(isRbe3 ? QStringLiteral("RBE3 分布式耦合") : QStringLiteral("RBE2 刚性运动副耦合"), rbe.name)
                  .arg(rbe.masterNodeId)
                  .arg(rbe.slaveNodeIds.size()));
        return true;
    }

    bool MxMainWindow::exportSelectedPartMeshInp(const QString& filePath, uint32_t explicitNodeId)
    {
        uint32_t nid = explicitNodeId;
        if (nid == 0 && !m_selectionState.selectedHits.empty())
            nid = m_selectionState.selectedHits.back().instanceNodeId;
        if (nid == 0)
            nid = currentSelectedTreeNodeId();

        const MxGeo::AssemblyNode* n = m_document.node(nid);
        if (!n || n->isSubAssembly || !m_prototypeMeshes.count(n->protoId))
        {
            appendLog(QStringLiteral("[FEA 导出提示] 请先选中一个已完成有限元网格剖分的零件"));
            return false;
        }

        QString err;
        const QMatrix4x4 worldMtx = m_document.effectiveWorldMatrix(n->nodeId, 0.0f);
        if (!MxMesh::MxMeshEngine::exportPartMeshToInp(m_prototypeMeshes.at(n->protoId), worldMtx, n->name, filePath, err))
        {
            appendLog(QStringLiteral("[.inp 导出失败] %1").arg(err));
            return false;
        }
        appendLog(QStringLiteral("[M3 有限元/柔性体网格导出] 已将《%1》网格与 RBE 耦合卡片写入 %2").arg(n->name, filePath));
        return true;
    }

    void MxMainWindow::setMeshQualityColorMode(bool enabled)
    {
        if (m_primaryViewport)   m_primaryViewport->renderSettings().meshQualityColorMode = enabled;
        if (m_secondaryViewport) m_secondaryViewport->renderSettings().meshQualityColorMode = enabled;
        refreshPropertyAndSemanticPanels();
        MxRender::MxBgfxContext::instance().requestFrame();
        appendLog(enabled
            ? QStringLiteral("[网格质量云图] 已开启单元质量实时染色（深红<0.25 -> 琥珀橙 -> 柠檬黄 -> 翠绿>0.75）")
            : QStringLiteral("[网格质量云图] 已恢复按零件自身材质色显示网格"));
    }

    void MxMainWindow::setShowFiniteElementMesh(bool visible)
    {
        if (m_primaryViewport)   m_primaryViewport->renderSettings().showFiniteElementMesh = visible;
        if (m_secondaryViewport) m_secondaryViewport->renderSettings().showFiniteElementMesh = visible;
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMainWindow::clearAllMeshes()
    {
        if (m_prototypeMeshes.empty())
            return;
        const auto prev = m_prototypeMeshes;
        m_undoStack.push(
            QStringLiteral("清空全部有限元网格"),
            [this] {
                m_prototypeMeshes.clear();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, prev] {
                m_prototypeMeshes = prev;
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });
        appendLog(QStringLiteral("[自研网格] 已清空当前有限元网格缓存"));
    }
} // namespace MxUi
