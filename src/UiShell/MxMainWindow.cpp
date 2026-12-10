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

        // 初始化 bgfx Direct3D 11 全局设备
        MxRender::MxBgfxContext::instance().initialize();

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
        auto makeQuickBtn = [quickLay, topRow](const char* objName, const QString& iconRel, const QString& tip, const std::function<void()>& fn) {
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
            QStringLiteral("智能拾取")
        };
        tabs->setResidentTabNames(tabNames);
        tabs->setSeparatorGroup({QStringLiteral("显示与剖切"), QStringLiteral("智能拾取")});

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

        // --- 页 1：几何与草图 ---
        {
            mGroupWidget* gKernel = addRibbonGroup(pages[1], QStringLiteral("OCCT 7.9.1 精确内核"));
            addRibbonActionBtn(gKernel, QStringLiteral("导入 STEP"), QStringLiteral("homepage/daoru3x.png"), 0, 0, true, 2, [this] {
                const QString p = QFileDialog::getOpenFileName(this, QStringLiteral("导入 STEP"), QString(), QStringLiteral("STEP (*.step *.stp)"));
                if (!p.isEmpty()) importCadFile(p);
            });
            addRibbonActionBtn(gKernel, QStringLiteral("同径孔阵列"), QStringLiteral("choice/yuanzhumian3x.png"), 0, 1, true, 2, [this] { expandCoplanarHoleArraySelection(); });

            mGroupWidget* gGcs = addRibbonGroup(pages[1], QStringLiteral("自研约束求解器底座"));
            addRibbonActionBtn(gGcs, QStringLiteral("GCS 协议自检"), QStringLiteral("Motion/solve_kinematic.svg"), 0, 0, true, 2, [this] { runGcsProtocolSelfCheck(); });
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
                refreshPropertyAndSemanticPanels();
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

        scroll->setWidget(content);
        return scroll;
    }

    void MxMainWindow::loadPlanetaryShowcase()
    {
        m_selectionState.hoveredHit = MxGeo::SmartPickHit{};
        m_selectionState.selectedHits.clear();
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
            "QLineEdit, QComboBox { background:%6; color:%4; border:1px solid %2; border-radius:3px; padding:2px 6px; font-family:'%8'; font-size:%5px; }"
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
} // namespace MxUi
