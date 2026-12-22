#include "GeometryWorkbench/MxComponentPlacement.h"
#include "GeometryWorkbench/MxAssemblyScope.h"
#include "GeometryWorkbench/MxMateRecognitionDialog.h"
#include "MotionWorkbench/MxMotionWorkbench.h"
#include "GeometryWorkbench/MxGeometryWorkbench.h"

#include "UiShell/MxAsyncTaskRunner.h"
#include "UiShell/MxMainWindow.h"
#include "mRibbonWidget.h"

#include "UiShell/MxFeatureModelingPanel.h"
#include "UiShell/MxParamWidgets.h"
#include <QToolButton>
#include <QMenu>
#include <QComboBox>

#include <algorithm>

namespace MxUi
{
    MxGeometryWorkbench::MxGeometryWorkbench(MxWorkspaceSession& session,
                                             MxMainWindow* hostWindow,
                                             QObject* parent)
        : QObject(parent)
        , m_session(session)
        , m_hostWindow(hostWindow)
    {
    }

    void MxGeometryWorkbench::onMainWindowCreated(QMainWindow* /*mainWindow*/,
                                                  MechMainWindow::IRibbonHost* ribbonHost)
    {
        if (!ribbonHost)
            return;

        auto addBtn = [this, ribbonHost](MechMainWindow::mGroupWidget* grp,
                                         const QString& text,
                                         const char* iconRel,
                                         int row,
                                         int col,
                                         bool large,
                                         std::function<void()> onClick,
                                         const QString& tip = QString()) -> QToolButton* {
            if (!grp)
                return nullptr;
            QToolButton* btn = grp->addToolBtn(
                text, QString(), row, col, large ? 2 : 1, 1, large ? QSize(28, 28) : QSize(18, 18));
            const QString imgPath = QStringLiteral(":/mMainWidgets/Icon/") + QString::fromUtf8(iconRel);
            ribbonHost->setQToolButton(btn, text, imgPath, tip.isEmpty() ? text : tip,
                                       large ? Qt::ToolButtonTextUnderIcon : Qt::ToolButtonTextBesideIcon);
            QObject::connect(btn, &QToolButton::clicked, this, std::move(onClick));
            return btn;
        };

        ribbonHost->createRibbonPage(QStringLiteral("几何"));

        if (auto* gXform = ribbonHost->addGroup(QStringLiteral("几何"), QStringLiteral("装配定位")))
        {
            auto* mate = addBtn(gXform, QStringLiteral("装配配合"), "Connector/duiqi.png", 0, 0, true,
                [this] { openModelingCommandPanel(ModelingCommandKind::AssemblyMate); },
                QStringLiteral("先选移动件，再选参考面或边。展开可编辑已有配合。"));
            if (mate)
            {
                auto* menu = new QMenu(mate);
                mate->setObjectName("mxAssemblyMateCommand");
                mate->setPopupMode(QToolButton::MenuButtonPopup);
                mate->setMenu(menu);
                connect(menu, &QMenu::aboutToShow, this, [this, menu] {
                    menu->clear();
                    menu->addAction("新建配合…", this, [this] { openModelingCommandPanel(ModelingCommandKind::AssemblyMate); });
                    menu->addAction("智能识别配合…",this,[this]{MateRecognition::open(m_hostWindow);});
                    if (!m_hostWindow || m_hostWindow->assemblyDocument().assemblyMates().empty()) return;
                    if(auto* workbench=m_hostWindow->motionWorkbench()) {
                        auto* convert=menu->addAction("配合转运动副",workbench,[workbench] {workbench->openMateJointRecommendations();});
                        convert->setToolTip("按已保存的装配配合推荐运动副，勾选后创建");
                    }
                    menu->addSeparator();
                    for (const auto& constraint : m_hostWindow->assemblyDocument().assemblyMates())
                    {
                        const auto id = constraint.mateId;
                        QString name = constraint.name;
                        name.replace("&","&&");
                        if (constraint.suppressed) name += QStringLiteral("（已抑制）");
                        else if (!constraint.satisfied) name += QStringLiteral("（未满足）");
                        const auto label = QStringLiteral("编辑 %1").arg(name);
                        menu->addAction(label, this, [this, id] { openEditAssemblyMatePanel(m_hostWindow, id); });
                    }
                });
            }
            addBtn(gXform, QStringLiteral("精确移动"), "geometry/移动_大@3x.png", 0, 1, true,
                   [this] { openComponentPlacement(m_hostWindow); },
                   QStringLiteral("按世界或局部坐标移动多个零件，可指定旋转中心"));
            addBtn(gXform, QStringLiteral("移动与旋转"), "geometry/移动_大@3x.png",         0, 2, true,  [this] { setTransformGizmoEnabled(!m_session.transformGizmo.isEnabled()); },          QStringLiteral("开启或关闭三维平移与旋转变换操纵器"));
            gXform->updateLayout();
        }

        if (auto* gDatum = ribbonHost->addGroup(QStringLiteral("几何"), QStringLiteral("基准构造")))
        {
            addBtn(gDatum, QStringLiteral("基准平面"), "homepage/jihepingmian3x.png", 0, 0, true,  [this] { openModelingCommandPanel(ModelingCommandKind::DatumPlane); }, QStringLiteral("按偏移、三点或面法向创建参考基准平面"));
            addBtn(gDatum, QStringLiteral("基准轴"),   "geometry/zhongxian.png",      0, 1, false, [this] { openModelingCommandPanel(ModelingCommandKind::DatumAxis); },  QStringLiteral("按两点、圆柱面轴线或两面交线创建基准轴"));
            addBtn(gDatum, QStringLiteral("基准坐标"), "homepage/zuobiaoxi3x.png",    1, 1, false, [this] { openModelingCommandPanel(ModelingCommandKind::DatumCsys); },  QStringLiteral("创建局部参考笛卡尔基准坐标系"));
            addBtn(gDatum, QStringLiteral("二维草图"), "geometry/caotu.png",          0, 2, true,  [this] {
                if (m_onEnter2DSketch)
                    m_onEnter2DSketch();
            }, QStringLiteral("在所选平面或基准面上进入二维参数化草图环境"));
            gDatum->updateLayout();
        }

        if (auto* gDesign = ribbonHost->addGroup(QStringLiteral("几何"), QStringLiteral("设计特征")))
        {
            addBtn(gDesign, QStringLiteral("拉伸"),   "geometry/拉伸_大@3x.png",   0, 0, true,  [this] { openModelingCommandPanel(ModelingCommandKind::Extrude); },           QStringLiteral("将二维草图或平面轮廓沿指定方向拉伸生成实体或布尔切除"));
            addBtn(gDesign, QStringLiteral("旋转"),   "geometry/旋转_大@3x.png",   0, 1, true,  [this] { openModelingCommandPanel(ModelingCommandKind::Revolve); },           QStringLiteral("将二维草图轮廓绕指定轴线旋转生成回转特征"));
            addBtn(gDesign, QStringLiteral("孔特征"), "choice/yuanzhumian3x.png",  0, 2, true,  [this] { openModelingCommandPanel(ModelingCommandKind::Hole); },              QStringLiteral("在选定平面或圆柱定位点创建直孔、沉头孔或埋头孔"));
            addBtn(gDesign, QStringLiteral("立方体"), "geometry/立方体_大@3x.png", 0, 3, true,  [this] { openModelingCommandPanel(ModelingCommandKind::PrimitiveBox); },      QStringLiteral("创建参数化长方体零件"));
            addBtn(gDesign, QStringLiteral("圆柱体"), "geometry/圆柱体_大@3x.png", 0, 4, false, [this] { openModelingCommandPanel(ModelingCommandKind::PrimitiveCylinder); }, QStringLiteral("创建参数化圆柱体零件"));
            addBtn(gDesign, QStringLiteral("圆锥体"), "geometry/圆锥_小@3x.png",   1, 4, false, [this] { openModelingCommandPanel(ModelingCommandKind::PrimitiveCone); },     QStringLiteral("创建参数化圆锥或圆台零件"));
            addBtn(gDesign, QStringLiteral("球体"),   "geometry/球体_小@3x.png",   0, 5, false, [this] { openModelingCommandPanel(ModelingCommandKind::PrimitiveSphere); },   QStringLiteral("创建参数化球体零件"));
            addBtn(gDesign, QStringLiteral("圆环体"), "geometry/圆环_小@3x.png",   1, 5, false, [this] { openModelingCommandPanel(ModelingCommandKind::PrimitiveTorus); },    QStringLiteral("创建参数化圆环体零件"));
            gDesign->updateLayout();
        }

        if (auto* gSweep = ribbonHost->addGroup(QStringLiteral("几何"), QStringLiteral("扫掠与曲面")))
        {
            addBtn(gSweep, QStringLiteral("引导扫掠"), "geometry/sweep.png",          0, 0, true,  [this] { openModelingCommandPanel(ModelingCommandKind::SweptSection); },    QStringLiteral("将截面轮廓沿三维引导路径扫掠生成实体或曲面"));
            addBtn(gSweep, QStringLiteral("管道扫掠"), "geometry/扫掠_大@3x.png",     0, 1, false, [this] { openModelingCommandPanel(ModelingCommandKind::TubeSweep); },       QStringLiteral("沿所选三维空间曲线按内外径生成圆管实体"));
            addBtn(gSweep, QStringLiteral("截面放样"), "geometry/loft.png",           1, 1, false, [this] { openModelingCommandPanel(ModelingCommandKind::LoftSections); },    QStringLiteral("通过多组有序截面轮廓平滑过渡放样生成实体或片体"));
            addBtn(gSweep, QStringLiteral("有界补片"), "geometry/surface.png",        0, 2, false, [this] { openModelingCommandPanel(ModelingCommandKind::BoundedPatch); },    QStringLiteral("由闭合边界边环填充生成有界曲面片体"));
            addBtn(gSweep, QStringLiteral("桥接曲面"), "geometry/共享拓扑_小@3x.png", 1, 2, false, [this] { openModelingCommandPanel(ModelingCommandKind::BridgeSurface); },   QStringLiteral("在两条边界边之间构造相切连续桥接过渡曲面"));
            addBtn(gSweep, QStringLiteral("延伸片体"), "geometry/xiubufengxi.png",    0, 3, false, [this] { openModelingCommandPanel(ModelingCommandKind::ExtendSheet); },     QStringLiteral("将曲面片体边界沿切向自然延伸指定长度"));
            addBtn(gSweep, QStringLiteral("修剪体"),   "geometry/quxiaocaijian.png",  1, 3, false, [this] { openModelingCommandPanel(ModelingCommandKind::TrimBodyOrSheet); }, QStringLiteral("使用基准面或相交片体修剪目标实体或曲面"));
            gSweep->updateLayout();
        }

        if (auto* gMod = ribbonHost->addGroup(QStringLiteral("几何"), QStringLiteral("细节特征")))
        {
            addBtn(gMod, QStringLiteral("边倒圆"),   "geometry/调整圆角_大@3x.png",    0, 0, true,  [this] { openModelingCommandPanel(ModelingCommandKind::EdgeBlend); },      QStringLiteral("对所选实体棱边创建等半径圆角过渡"));
            addBtn(gMod, QStringLiteral("变半径圆"), "geometry/round.png",             0, 1, false, [this] { openModelingCommandPanel(ModelingCommandKind::VarRadiusBlend); }, QStringLiteral("对所选棱边按起止不同半径创建变半径圆角"));
            addBtn(gMod, QStringLiteral("双面倒圆"), "geometry/daoyuanjiao.png",       1, 1, false, [this] { openModelingCommandPanel(ModelingCommandKind::FaceBlend); },      QStringLiteral("在两组相邻曲面之间创建面间滚球圆角"));
            addBtn(gMod, QStringLiteral("倒斜角"),   "geometry/倒角_大@3x.png",        0, 2, false, [this] { openModelingCommandPanel(ModelingCommandKind::EdgeChamfer); },    QStringLiteral("对所选实体棱边创建对称或非对称倒斜角"));
            addBtn(gMod, QStringLiteral("抽壳"),     "geometry/抽壳_大@3x.png",        1, 2, false, [this] { openModelingCommandPanel(ModelingCommandKind::ShellHollow); },    QStringLiteral("移除指定开口面并按给定壁厚将实体抽壳为薄壁件"));
            addBtn(gMod, QStringLiteral("加强筋"),   "geometry/withdrawingPattern.png",0, 3, true,  [this] { openModelingCommandPanel(ModelingCommandKind::RibFeature); },     QStringLiteral("由草图腹板线向目标实体延伸生成指定厚度的加强筋"));
            addBtn(gMod, QStringLiteral("螺旋螺纹"), "geometry/luowen.png",            0, 4, true,  [this] { openModelingCommandPanel(ModelingCommandKind::ThreadFeature); },  QStringLiteral("在圆柱孔或外圆柱面上识别规格并生成真实螺旋螺纹特征"));
            addBtn(gMod, QStringLiteral("拔模"),     "geometry/移动_大@3x.png",        0, 5, false, [this] { openModelingCommandPanel(ModelingCommandKind::DraftFaces); },     QStringLiteral("绕脱模方向与中性面对所选侧面施加拔模斜度"));
            addBtn(gMod, QStringLiteral("偏置加厚"), "geometry/布尔求和_大@3x.png",    1, 5, false, [this] { openModelingCommandPanel(ModelingCommandKind::OffsetThicken); },  QStringLiteral("将所选曲面或片体沿法向偏置加厚为三维实体"));
            gMod->updateLayout();
        }

        if (auto* gAssoc = ribbonHost->addGroup(QStringLiteral("几何"), QStringLiteral("关联复制与组合")))
        {
            addBtn(gAssoc, QStringLiteral("线性阵列"), "Mesh/04.png",                 0, 0, false, [this] { openModelingCommandPanel(ModelingCommandKind::LinearPattern); },    QStringLiteral("沿一个或两个线性方向按间距批量阵列复制特征或部件"));
            addBtn(gAssoc, QStringLiteral("圆周阵列"), "Motion/rotaryJoint.png",      1, 0, false, [this] { openModelingCommandPanel(ModelingCommandKind::CircularPattern); },  QStringLiteral("绕指定旋转轴按角度或总数圆周阵列复制特征或部件"));
            addBtn(gAssoc, QStringLiteral("镜像体"),   "homepage/bujuer3x.png",       0, 1, false, [this] { openModelingCommandPanel(ModelingCommandKind::MirrorBody); },       QStringLiteral("关于基准平面或平面镜像复制目标实体"));
            addBtn(gAssoc, QStringLiteral("拆分体"),   "homepage/poumian3x.png",      1, 1, false, [this] { openModelingCommandPanel(ModelingCommandKind::SplitBody); },        QStringLiteral("使用基准平面或切割面将目标实体拆分为独立部件"));
            addBtn(gAssoc, QStringLiteral("布尔求和"), "geometry/布尔求和_大@3x.png", 0, 2, false, [this] { openModelingCommandPanel(ModelingCommandKind::BooleanUnite); },     QStringLiteral("将目标实体与工具实体合并为单一布尔并集实体"));
            addBtn(gAssoc, QStringLiteral("布尔求差"), "geometry/布尔求差_大@3x.png", 1, 2, false, [this] { openModelingCommandPanel(ModelingCommandKind::BooleanSubtract); },  QStringLiteral("从目标实体中切除与工具实体相交的体积"));
            addBtn(gAssoc, QStringLiteral("布尔求交"), "geometry/布尔求交_大@3x.png", 0, 3, false, [this] { openModelingCommandPanel(ModelingCommandKind::BooleanIntersect); }, QStringLiteral("保留目标实体与工具实体的公共相交体积"));
            addBtn(gAssoc, QStringLiteral("缝合修复"), "geometry/修补缝隙_小@3x.png", 1, 3, false, [this] { openHealAndSewPanel(); },                                           QStringLiteral("检查自由边缝隙并将相邻片体缝合修复为封闭水密实体"));
            gAssoc->updateLayout();
        }

        if (auto* gSync = ribbonHost->addGroup(QStringLiteral("几何"), QStringLiteral("同步建模")))
        {
            addBtn(gSync, QStringLiteral("移动/拉出面"), "geometry/移动面_大@3x.png", 0, 0, true,  [this] { openModelingCommandPanel(ModelingCommandKind::SyncPullFace); },   QStringLiteral("直接沿法向或指定方向推拉平移所选表面并自动重算邻面，无需特征历史"));
            addBtn(gSync, QStringLiteral("删除面愈合"), "BrowserTree/shanchu.png",   0, 1, false, [this] { openModelingCommandPanel(ModelingCommandKind::SyncDeleteFace); }, QStringLiteral("删除所选圆角、孔或凹槽表面并自动延伸相邻解析面或自由曲面求交愈合封闭"));
            addBtn(gSync, QStringLiteral("调整孔径"),   "choice/yuanzhumian3x.png",  1, 1, false, [this] { openModelingCommandPanel(ModelingCommandKind::SyncResizeHole); }, QStringLiteral("直接识别无历史圆柱孔面并原位修改其孔径尺寸"));
            gSync->updateLayout();
        }

        if (auto* gXform = ribbonHost->addGroup(QStringLiteral("几何"), QStringLiteral("部件与检查")))
        {
            addBtn(gXform, QStringLiteral("材料管理"),     "BrowserTree/cailiao3x.png",        0, 0, true,  [this] { if (m_hostWindow) m_hostWindow->openMaterialManagerPanel(0); },              QStringLiteral("打开工程材料管理与标准材料库面板，创建、修改或批量指派部件材料"));
            addBtn(gXform, QStringLiteral("空间测量"),     "geometry/jianju.png",             0, 1, false, [this] { openSpatialMeasurementPanel(); },                                            QStringLiteral("打开空间最小距离、夹角与拓扑几何属性测量面板"));
            addBtn(gXform, QStringLiteral("干涉检查"),     "geometry/几何干涉检查_小@3x.png", 1, 1, false, [this] { openInterferenceCheckPanel(); },                                             QStringLiteral("扫描全装配体零件间的静态体积干涉并双色高亮定位"));
            addBtn(gXform, QStringLiteral("删除部件"),     "BrowserTree/shanchu.png",         0, 2, false, [this] { if (m_hostWindow) m_hostWindow->deleteSelectedModels(); },                   QStringLiteral("删除当前选中的装配零件或子装配节点"));
            addBtn(gXform, QStringLiteral("清空部件"),     "BrowserTree/shanchusuoyou.png",   1, 2, false, [this] { if (m_hostWindow) m_hostWindow->clearAllGeometryModelsWithUndo(); },         QStringLiteral("清空当前装配中的全部几何零件"));
            gXform->updateLayout();
        }

        ribbonHost->createRibbonPage("装配");
        if(auto* group=ribbonHost->addGroup("装配","装配配合")) {
            auto openMate=[this](bool temporary) {
                if(!m_hostWindow)return;
                auto* panel=openAdvancedCadModelingPanel(m_hostWindow,ModelingCommandKind::AssemblyMate);
                if(panel && temporary)
                    if(auto* mode=panel->findChild<QComboBox*>("mate_mode"))mode->setCurrentIndex(1);
            };
            auto* mate=addBtn(group,"装配配合","Connector/duiqi.png",0,0,true,[=]{openMate(false);},
                "自动识别轴线、平面和球心。任意一端可先选。");
            if(mate)mate->setObjectName("mxAssemblyCreateMate");
            auto* advanced=addBtn(group,"高级配合","geometry/定位_大@3x.png",0,1,true,[this]{
                auto* panel=openAdvancedCadModelingPanel(m_hostWindow,ModelingCommandKind::AssemblyMate);
                if(panel)if(auto* k=panel->findChild<QComboBox*>("mate_kind"))
                    k->setCurrentIndex(k->findData(int(MxGeo::AssemblyMateKind::Width)));
            },"居中、对称、相切、限位及多件配合。");
            if(advanced)advanced->setObjectName("mxAssemblyAdvancedMates");
            auto* recognize=addBtn(group,"智能识别配合","geometry/几何干涉检查_小@3x.png",0,2,true,
                [this]{MateRecognition::open(m_hostWindow);},"查找已在位的同轴、贴合、距离、居中、对称和相切配合。");
            if(recognize)recognize->setObjectName("mxAssemblyRecognizeMates");
            addBtn(group,"临时吸附","geometry/定位_大@3x.png",0,3,true,[=]{openMate(true);},
                "一次对齐，保留已有配合，不新增约束。");
            auto fix=[this](bool on) {
                if(!m_hostWindow)return;
                const auto& hits=m_session.selectionState.selectedHits;
                const auto id=hits.empty()?m_session.selectedTreeNodeId():hits.back().instanceNodeId;
                const auto* n=m_session.document.node(id);
                if((!n || n->isSubAssembly) && on) {
                    auto* p=openAdvancedCadModelingPanel(m_hostWindow,ModelingCommandKind::AssemblyMate);
                    if(p)if(auto* k=p->findChild<QComboBox*>("mate_kind"))
                        k->setCurrentIndex(k->findData(int(MxGeo::AssemblyMateKind::FixComponent)));
                    return;
                }
                if(!n || n->isSubAssembly){m_session.log("请先选择需要解除固定的零件。");return;}
                if(bool(AssemblyScope::fixation(m_session.document,id))==on) {
                    m_session.log(on?"所选零件已固定。":"所选零件未固定。");return;
                }
                m_hostWindow->modelBrowser()->toggleAssemblyFixation(id);
            };
            addBtn(group,"固定零件","caotu/guding.png",0,4,false,[=]{fix(true);},
                "固定零件在装配中的位置和方向");
            addBtn(group,"解除固定","choice/fanxiang3x.png",1,4,false,[=]{fix(false);},
                "解除所选零件的固定，保留其他配合");
            group->updateLayout();
        }
        if(auto* group=ribbonHost->addGroup("装配","装配定位")) {
            addBtn(group,"移动与旋转","geometry/移动_大@3x.png",0,0,true,
                [this]{setTransformGizmoEnabled(!m_session.transformGizmo.isEnabled());},
                "沿约束拖动，拖动中心至几何可改变操纵轴。快捷键 W。");
            addBtn(group,"精确移动","geometry/移动面_大@3x.png",0,1,true,[this]{openComponentPlacement(m_hostWindow);},
                "按世界或局部坐标移动多个零件，可指定旋转中心");
            addBtn(group,"空间测量","geometry/jianju.png",0,2,false,[this]{openSpatialMeasurementPanel();},
                "测量最小距离、夹角和几何属性");
            addBtn(group,"干涉检查","geometry/几何干涉检查_小@3x.png",1,2,false,[this]{openInterferenceCheckPanel();},
                "检查零件间的体积干涉并高亮显示干涉区域");
            group->updateLayout();
        }
        if(auto* group=ribbonHost->addGroup("装配","基准与引用")) {
            addBtn(group,"基准平面","homepage/jihepingmian3x.png",0,0,true,[this]{openModelingCommandPanel(ModelingCommandKind::DatumPlane);},
                "按偏移、三点或面法向创建基准平面");
            addBtn(group,"基准轴","geometry/zhongxian.png",0,1,false,[this]{openModelingCommandPanel(ModelingCommandKind::DatumAxis);},
                "按两点、圆柱面轴线或两面交线创建基准轴");
            addBtn(group,"基准坐标","homepage/zuobiaoxi3x.png",1,1,false,[this]{openModelingCommandPanel(ModelingCommandKind::DatumCsys);},
                "创建局部直角坐标系");
            group->updateLayout();
        }
        if(auto* group=ribbonHost->addGroup("装配","运动副")) {
            addBtn(group,"配合转运动副","Motion/joint_revolute.svg",0,0,true,[this] {
                if(m_hostWindow && m_hostWindow->motionWorkbench())m_hostWindow->motionWorkbench()->openMateJointRecommendations();
            },"按已保存的装配配合推荐运动副，勾选后创建");
            addBtn(group,"快速建模向导","Motion/aircraftReport.png",0,1,true,[this] {
                if(m_hostWindow && m_hostWindow->motionWorkbench())m_hostWindow->motionWorkbench()->openQuickModelingWizardPanel();
            },"依次创建运动体和运动副，检查接触并试算");
            group->updateLayout();
        }
        if(auto* group=ribbonHost->addGroup("装配","编辑")) {
            auto step=[this](bool redo) {
                if(m_hostWindow)m_hostWindow->unEditInfoWindow();
                if(redo)m_session.undoStack.redo();else m_session.undoStack.undo();
            };
            addBtn(group,"撤销编辑","homepage/gengxin.png",0,0,false,[=]{step(false);},
                "撤销上一次编辑操作");
            addBtn(group,"重做编辑","shuaxin3x.png",1,0,false,[=]{step(true);},
                "重新执行上一次撤销的编辑操作");
            group->updateLayout();
        }
    }

    void MxGeometryWorkbench::openModelingCommandPanel(ModelingCommandKind kind)
    {
        if (m_hostWindow)
            openFeatureModelingPanel(m_hostWindow, kind);
    }

    void MxGeometryWorkbench::openPrimitivePanel(MxGeo::PrimitiveKind kind)
    {
        switch (kind)
        {
        case MxGeo::PrimitiveKind::Cylinder: openModelingCommandPanel(ModelingCommandKind::PrimitiveCylinder); break;
        case MxGeo::PrimitiveKind::Sphere:   openModelingCommandPanel(ModelingCommandKind::PrimitiveSphere);   break;
        case MxGeo::PrimitiveKind::Cone:     openModelingCommandPanel(ModelingCommandKind::PrimitiveCone);     break;
        case MxGeo::PrimitiveKind::Torus:    openModelingCommandPanel(ModelingCommandKind::PrimitiveTorus);    break;
        case MxGeo::PrimitiveKind::Box:
        default:                             openModelingCommandPanel(ModelingCommandKind::PrimitiveBox);      break;
        }
    }

    uint32_t MxGeometryWorkbench::createParametricPrimitive(MxGeo::PrimitiveKind kind,
                                                            double p1,
                                                            double p2,
                                                            double p3,
                                                            const QMatrix4x4& localTr,
                                                            const QString& customName)
    {
        MxGeo::ParametricPrimitiveSpec spec{kind, p1, p2, p3};
        QString defaultName = customName;
        QColor color(114, 159, 207);
        if (defaultName.isEmpty())
        {
            const int seq = m_session.document.totalLeafInstanceCount() + 1;
            switch (kind)
            {
            case MxGeo::PrimitiveKind::Box:      defaultName = QStringLiteral("参数化长方体_%1").arg(seq); color = QColor(92, 136, 188);  break;
            case MxGeo::PrimitiveKind::Cylinder: defaultName = QStringLiteral("参数化圆柱体_%1").arg(seq); color = QColor(96, 158, 144);  break;
            case MxGeo::PrimitiveKind::Sphere:   defaultName = QStringLiteral("参数化球体_%1").arg(seq);   color = QColor(204, 156, 84);  break;
            case MxGeo::PrimitiveKind::Cone:     defaultName = QStringLiteral("参数化圆锥体_%1").arg(seq); color = QColor(142, 128, 178); break;
            case MxGeo::PrimitiveKind::Torus:    defaultName = QStringLiteral("参数化圆环体_%1").arg(seq); color = QColor(126, 152, 178); break;
            default:                             defaultName = QStringLiteral("参数化零件_%1").arg(seq);   break;
            }
        }

        uint32_t parentId = m_session.document.rootNodeId();
        if(const auto* active=m_session.document.node(m_session.selectionState.activeAssemblyId);
            active && active->isSubAssembly)parentId=active->nodeId;
        const uint32_t selTreeId = m_session.selectedTreeNodeId();
        if (const MxGeo::AssemblyNode* sn = m_session.document.node(selTreeId))
        {
            if (sn->isSubAssembly && AssemblyScope::contains(m_session.document,parentId,sn->nodeId))
                parentId = sn->nodeId;
        }

        QString err;
        const uint32_t newNodeId = m_session.document.createPrimitivePart(parentId, defaultName, spec, localTr, color, err);
        if (newNodeId == 0)
        {
            m_session.log(QStringLiteral("[参数化基本体失败] %1").arg(err));
            return 0;
        }

        m_session.undoStack.push(
            QStringLiteral("创建%1").arg(defaultName),
            [this, newNodeId] {
                if (auto* n = m_session.document.mutableNode(newNodeId)) n->visible = true;
                m_session.document.bumpRevision();
                m_session.notifyTreeChanged();
                m_session.notifyPrototypesChanged();
                m_session.selectTreeNode(newNodeId);
                syncTransformGizmoToSelection();
                m_session.notifyInspectorChanged();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, newNodeId] {
                if (auto* n = m_session.document.mutableNode(newNodeId)) n->visible = false;
                m_session.document.bumpRevision();
                m_session.notifyTreeChanged();
                m_session.notifyPrototypesChanged();
                syncTransformGizmoToSelection();
                m_session.notifyInspectorChanged();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        m_session.log(QStringLiteral("[参数化基本体] 已创建 %1 · 尺寸 %2, %3, %4 mm")
                      .arg(defaultName).arg(p1, 0, 'f', 1).arg(p2, 0, 'f', 1).arg(p3, 0, 'f', 1));
        return newNodeId;
    }

    bool MxGeometryWorkbench::updateSelectedPrimitiveParameters(double p1, double p2, double p3)
    {
        const uint32_t nid = m_session.selectedTreeNodeId();
        const MxGeo::AssemblyNode* n = m_session.document.node(nid);
        if (!n || n->isSubAssembly)
            return false;
        const MxGeo::PartPrototype* proto = m_session.document.prototype(n->protoId);
        if (!proto || proto->primitiveSpec.kind == MxGeo::PrimitiveKind::None)
            return false;

        const uint32_t protoId = proto->protoId;
        const MxGeo::ParametricPrimitiveSpec oldSpec = proto->primitiveSpec;
        MxGeo::ParametricPrimitiveSpec newSpec = oldSpec;
        newSpec.p1 = p1; newSpec.p2 = p2; newSpec.p3 = p3;

        QString err;
        if (!m_session.document.updatePrimitiveParameters(protoId, newSpec, err))
        {
            m_session.log(QStringLiteral("[重参更新失败] %1").arg(err));
            return false;
        }

        m_session.undoStack.push(
            QStringLiteral("更新参数化尺寸: %1").arg(n->name),
            [this, protoId, newSpec] {
                QString e;
                m_session.document.updatePrimitiveParameters(protoId, newSpec, e);
                syncTransformGizmoToSelection();
                m_session.notifyAllViewsChanged();
            },
            [this, protoId, oldSpec] {
                QString e;
                m_session.document.updatePrimitiveParameters(protoId, oldSpec, e);
                syncTransformGizmoToSelection();
                m_session.notifyAllViewsChanged();
            });

        m_session.log(QStringLiteral("[几何] %1 个零件同步更新，尺寸 %2, %3, %4 mm")
                      .arg(m_session.document.prototypeInstanceCount(protoId))
                      .arg(p1, 0, 'f', 2).arg(p2, 0, 'f', 2).arg(p3, 0, 'f', 2));
        return true;
    }

    bool MxGeometryWorkbench::executeBooleanOnSelection(MxGeo::BooleanOp op,
                                                        uint32_t explicitTargetNodeId,
                                                        uint32_t explicitToolNodeId)
    {
        uint32_t targetId = explicitTargetNodeId;
        uint32_t toolId   = explicitToolNodeId;
        if (targetId == 0 || toolId == 0)
        {
            for (const auto& h : m_session.selectionState.selectedHits)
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

        const MxGeo::AssemblyNode* targetNode = m_session.document.node(targetId);
        const MxGeo::AssemblyNode* toolNode   = m_session.document.node(toolId);
        if (!targetNode || !toolNode || targetNode->isSubAssembly || toolNode->isSubAssembly)
        {
            m_session.log(QStringLiteral("[布尔运算提示] 请先在视口按住 Ctrl 依次拾取目标零件与工具零件"));
            return false;
        }

        const uint32_t oldTargetProtoId = targetNode->protoId;
        const bool oldToolVisible       = toolNode->visible;
        const QString targetName        = targetNode->name;
        const QString toolName          = toolNode->name;
        const QString opName = (op == MxGeo::BooleanOp::Fuse) ? QStringLiteral("布尔并集")
                             : (op == MxGeo::BooleanOp::Cut)  ? QStringLiteral("布尔差集")
                                                              : QStringLiteral("布尔交集");

        MxGeo::MxAssemblyDocument scratchDoc = m_session.document;
        uint32_t newProtoId = 0;
        QString err;

        AsyncTaskOptions boolOpts;
        boolOpts.title = QStringLiteral("三维实体%1运算").arg(opName);
        boolOpts.initialStage = QStringLiteral("正在后台对目标 %1 与工具 %2 执行精确 B-Rep %3...")
            .arg(targetName, toolName, opName);
        boolOpts.cancellable = false;
        boolOpts.indeterminate = true;
        boolOpts.parent = m_hostWindow;

        runAsyncWithProgress(boolOpts, [&](AsyncTaskContext&) -> bool {
            newProtoId = scratchDoc.applyBooleanOperation(op, targetId, toolId, true, err);
            return newProtoId != 0;
        });
        if (newProtoId == 0)
        {
            m_session.log(QStringLiteral("[%1失败] %2").arg(opName, err));
            return false;
        }
        m_session.document = std::move(scratchDoc);

        m_session.undoStack.push(
            QStringLiteral("%1: %2 / %3").arg(opName, targetName, toolName),
            [this, targetId, toolId, newProtoId] {
                m_session.document.setNodePrototypeId(targetId, newProtoId);
                if (auto* tn = m_session.document.mutableNode(toolId)) tn->visible = false;
                syncTransformGizmoToSelection();
                m_session.notifyAllViewsChanged();
            },
            [this, targetId, toolId, oldTargetProtoId, oldToolVisible] {
                m_session.document.setNodePrototypeId(targetId, oldTargetProtoId);
                if (auto* tn = m_session.document.mutableNode(toolId)) tn->visible = oldToolVisible;
                syncTransformGizmoToSelection();
                m_session.notifyAllViewsChanged();
            });

        m_session.log(QStringLiteral("[%1成功] 目标 %2 与工具 %3 运算完成")
                      .arg(opName, targetName, toolName));
        return true;
    }

    bool MxGeometryWorkbench::executeEdgeFilletOnSelection(double radiusMm)
    {
        uint32_t nodeId = 0;
        std::vector<uint32_t> edgeIndices;
        for (const auto& h : m_session.selectionState.selectedHits)
        {
            if (!h.isValid()) continue;
            if (nodeId == 0) nodeId = h.instanceNodeId;
            if (h.instanceNodeId == nodeId && h.topoKind == MxGeo::TopoKind::Edge && h.subShapeIndex > 0)
                edgeIndices.push_back(h.subShapeIndex);
        }
        if (nodeId == 0)
            nodeId = m_session.selectedTreeNodeId();

        const MxGeo::AssemblyNode* n = m_session.document.node(nodeId);
        if (!n || n->isSubAssembly)
        {
            m_session.log(QStringLiteral("[边倒圆角提示] 请先拾取零件上的拓扑边或选中目标零件"));
            return false;
        }
        if (edgeIndices.empty())
        {
            if (const MxGeo::PartPrototype* p = m_session.document.prototype(n->protoId))
            {
                if (p->edgeMap.Extent() >= 1)
                    edgeIndices.push_back(1);
            }
        }

        const uint32_t oldProtoId = n->protoId;
        const QString partName = n->name;
        MxGeo::MxAssemblyDocument scratchDoc = m_session.document;
        uint32_t newProtoId = 0;
        QString err;

        AsyncTaskOptions filOpts;
        filOpts.title = QStringLiteral("三维边倒圆角");
        filOpts.initialStage = QStringLiteral("正在后台对 %1 执行 B-Rep 边倒圆角 · R=%2 mm...").arg(partName).arg(radiusMm, 0, 'f', 2);
        filOpts.cancellable = false;
        filOpts.indeterminate = true;
        filOpts.parent = m_hostWindow;

        runAsyncWithProgress(filOpts, [&](AsyncTaskContext&) -> bool {
            newProtoId = scratchDoc.applyEdgeFillet(nodeId, edgeIndices, radiusMm, err);
            return newProtoId != 0;
        });
        if (newProtoId == 0)
        {
            m_session.log(QStringLiteral("[边倒圆角失败] %1").arg(err));
            return false;
        }
        m_session.document = std::move(scratchDoc);

        m_session.undoStack.push(
            QStringLiteral("边倒圆角 R%1: %2").arg(radiusMm, 0, 'f', 1).arg(partName),
            [this, nodeId, newProtoId] {
                m_session.document.setNodePrototypeId(nodeId, newProtoId);
                m_session.notifyAllViewsChanged();
            },
            [this, nodeId, oldProtoId] {
                m_session.document.setNodePrototypeId(nodeId, oldProtoId);
                m_session.notifyAllViewsChanged();
            });

        m_session.log(QStringLiteral("[边倒圆角] 零件 %1 对 %2 条边生成 R=%3 mm 圆角")
                      .arg(partName).arg(edgeIndices.size()).arg(radiusMm, 0, 'f', 2));
        return true;
    }

    bool MxGeometryWorkbench::executeEdgeChamferOnSelection(double distanceMm)
    {
        uint32_t nodeId = 0;
        std::vector<uint32_t> edgeIndices;
        for (const auto& h : m_session.selectionState.selectedHits)
        {
            if (!h.isValid()) continue;
            if (nodeId == 0) nodeId = h.instanceNodeId;
            if (h.instanceNodeId == nodeId && h.topoKind == MxGeo::TopoKind::Edge && h.subShapeIndex > 0)
                edgeIndices.push_back(h.subShapeIndex);
        }
        if (nodeId == 0)
            nodeId = m_session.selectedTreeNodeId();

        const MxGeo::AssemblyNode* n = m_session.document.node(nodeId);
        if (!n || n->isSubAssembly)
        {
            m_session.log(QStringLiteral("[边倒斜角提示] 请先拾取零件上的拓扑边或选中目标零件"));
            return false;
        }
        if (edgeIndices.empty())
        {
            if (const MxGeo::PartPrototype* p = m_session.document.prototype(n->protoId))
            {
                if (p->edgeMap.Extent() >= 1)
                    edgeIndices.push_back(1);
            }
        }

        const uint32_t oldProtoId = n->protoId;
        const QString partName = n->name;
        MxGeo::MxAssemblyDocument scratchDoc = m_session.document;
        uint32_t newProtoId = 0;
        QString err;

        AsyncTaskOptions chfOpts;
        chfOpts.title = QStringLiteral("三维边倒斜角");
        chfOpts.initialStage = QStringLiteral("正在后台对 %1 执行 B-Rep 边倒斜角 · C=%2 mm...").arg(partName).arg(distanceMm, 0, 'f', 2);
        chfOpts.cancellable = false;
        chfOpts.indeterminate = true;
        chfOpts.parent = m_hostWindow;

        runAsyncWithProgress(chfOpts, [&](AsyncTaskContext&) -> bool {
            newProtoId = scratchDoc.applyEdgeChamfer(nodeId, edgeIndices, distanceMm, err);
            return newProtoId != 0;
        });
        if (newProtoId == 0)
        {
            m_session.log(QStringLiteral("[边倒斜角失败] %1").arg(err));
            return false;
        }
        m_session.document = std::move(scratchDoc);

        m_session.undoStack.push(
            QStringLiteral("边倒斜角 C%1: %2").arg(distanceMm, 0, 'f', 1).arg(partName),
            [this, nodeId, newProtoId] {
                m_session.document.setNodePrototypeId(nodeId, newProtoId);
                m_session.notifyAllViewsChanged();
            },
            [this, nodeId, oldProtoId] {
                m_session.document.setNodePrototypeId(nodeId, oldProtoId);
                m_session.notifyAllViewsChanged();
            });

        m_session.log(QStringLiteral("[边倒斜角] 零件 %1 对 %2 条边生成 C=%3 mm 斜倒角")
                      .arg(partName).arg(edgeIndices.size()).arg(distanceMm, 0, 'f', 2));
        return true;
    }

    bool MxGeometryWorkbench::executeShellHollowOnSelection(double wallThicknessMm)
    {
        uint32_t nodeId = 0;
        std::vector<uint32_t> openFaces;
        for (const auto& h : m_session.selectionState.selectedHits)
        {
            if (!h.isValid()) continue;
            if (nodeId == 0) nodeId = h.instanceNodeId;
            if (h.instanceNodeId == nodeId && h.topoKind == MxGeo::TopoKind::Face && h.subShapeIndex > 0)
                openFaces.push_back(h.subShapeIndex);
        }
        if (nodeId == 0)
            nodeId = m_session.selectedTreeNodeId();

        const MxGeo::AssemblyNode* n = m_session.document.node(nodeId);
        if (!n || n->isSubAssembly)
        {
            m_session.log(QStringLiteral("[薄壁抽壳提示] 请先在零件上拾取至少 1 个开口曲面"));
            return false;
        }

        const uint32_t oldProtoId = n->protoId;
        const QString partName = n->name;
        MxGeo::MxAssemblyDocument scratchDoc = m_session.document;
        uint32_t newProtoId = 0;
        QString err;

        AsyncTaskOptions shlOpts;
        shlOpts.title = QStringLiteral("三维实体薄壁抽壳");
        shlOpts.initialStage = QStringLiteral("正在后台对 %1 执行 B-Rep 薄壁偏置抽壳 · T=%2 mm...").arg(partName).arg(wallThicknessMm, 0, 'f', 2);
        shlOpts.cancellable = false;
        shlOpts.indeterminate = true;
        shlOpts.parent = m_hostWindow;

        runAsyncWithProgress(shlOpts, [&](AsyncTaskContext&) -> bool {
            newProtoId = scratchDoc.applyFaceShellHollow(nodeId, openFaces, wallThicknessMm, err);
            return newProtoId != 0;
        });
        if (newProtoId == 0)
        {
            m_session.log(QStringLiteral("[薄壁抽壳失败] %1").arg(err));
            return false;
        }
        m_session.document = std::move(scratchDoc);

        m_session.undoStack.push(
            QStringLiteral("薄壁抽壳 T%1: %2").arg(wallThicknessMm, 0, 'f', 1).arg(partName),
            [this, nodeId, newProtoId] {
                m_session.document.setNodePrototypeId(nodeId, newProtoId);
                m_session.notifyAllViewsChanged();
            },
            [this, nodeId, oldProtoId] {
                m_session.document.setNodePrototypeId(nodeId, oldProtoId);
                m_session.notifyAllViewsChanged();
            });

        m_session.log(QStringLiteral("[薄壁抽壳] 零件 %1 生成壁厚 %2 mm 薄壁壳体")
                      .arg(partName).arg(wallThicknessMm, 0, 'f', 2));
        return true;
    }

    bool MxGeometryWorkbench::executeHealAndSewOnSelectedNode(double toleranceMm)
    {
        uint32_t nodeId = m_session.selectedTreeNodeId();
        if (nodeId == 0 && !m_session.selectionState.selectedHits.empty())
            nodeId = m_session.selectionState.selectedHits.back().instanceNodeId;
        const MxGeo::AssemblyNode* n = m_session.document.node(nodeId);
        if (!n || n->isSubAssembly)
        {
            m_session.log(QStringLiteral("[缝合修复提示] 请先选中一个三维零件节点"));
            return false;
        }

        const uint32_t oldProtoId = n->protoId;
        const QString partName = n->name;
        MxGeo::MxAssemblyDocument scratchDoc = m_session.document;
        uint32_t newProtoId = 0;
        QString err;

        AsyncTaskOptions healOpts;
        healOpts.title = QStringLiteral("三维几何拓扑缝合与修复");
        healOpts.initialStage = QStringLiteral("正在后台对 %1 执行 B-Rep 容差缝合与几何修复...").arg(partName);
        healOpts.cancellable = false;
        healOpts.indeterminate = true;
        healOpts.parent = m_hostWindow;

        runAsyncWithProgress(healOpts, [&](AsyncTaskContext&) -> bool {
            newProtoId = scratchDoc.healAndSewShape(nodeId, toleranceMm, err);
            return newProtoId != 0;
        });
        if (newProtoId == 0)
        {
            m_session.log(QStringLiteral("[缝合修复失败] %1").arg(err));
            return false;
        }
        m_session.document = std::move(scratchDoc);

        m_session.undoStack.push(
            QStringLiteral("几何缝合修复: %1").arg(partName),
            [this, nodeId, newProtoId] {
                m_session.document.setNodePrototypeId(nodeId, newProtoId);
                m_session.notifyAllViewsChanged();
            },
            [this, nodeId, oldProtoId] {
                m_session.document.setNodePrototypeId(nodeId, oldProtoId);
                m_session.notifyAllViewsChanged();
            });

        m_session.log(QStringLiteral("[几何缝合修复] 已对 %1 完成拓扑缝合与修复 · 公差 %2 mm")
                      .arg(partName).arg(toleranceMm, 0, 'e', 1));
        return true;
    }

    void MxGeometryWorkbench::setTransformGizmoEnabled(bool enabled)
    {
        if(enabled && m_hostWindow) {
            auto* active=m_hostWindow->mainWidget();
            if(active && (active->objectName()=="mxComponentPlacement" || active->objectName()=="mate_create" ||
                          active->objectName()=="mate_edit"))m_hostWindow->unEditInfoWindow();
        }
        m_session.transformGizmo.setEnabled(enabled);
        if (enabled)
            syncTransformGizmoToSelection();
        m_session.notifyInspectorChanged();
        MxRender::MxBgfxContext::instance().requestFrame();
        m_session.log(enabled
            ? QStringLiteral("[空间操纵器] 已开启三维移动与旋转操纵器，按住 Shift 步进吸附")
            : QStringLiteral("[空间操纵器] 已隐藏三维移动与旋转操纵器"));
    }

    void MxGeometryWorkbench::syncTransformGizmoToSelection()
    {
        uint32_t targetId = 0;
        if (!m_session.selectionState.selectedHits.empty())
            targetId = m_session.selectionState.selectedHits.back().instanceNodeId;
        if (targetId == 0)
            targetId = m_session.selectedTreeNodeId();
        if (targetId == m_session.document.rootNodeId())
            targetId = 0;

        const MxGeo::AssemblyNode* n = m_session.document.node(targetId);
        if (!n)
        {
            m_session.transformGizmo.clearTargetNode();
            return;
        }

        const float expFactor = m_session.currentExplosionFactor();
        const MxGeo::MassProperties mp = m_session.document.computeSubtreeRigidMassProperties(targetId, expFactor);
        QVector3D pivot = mp.centroidMm;
        if (mp.volumeMm3 <= 1e-3)
            pivot = m_session.document.effectiveWorldMatrix(targetId, expFactor).map(QVector3D(0.0f, 0.0f, 0.0f));

        m_session.transformGizmo.bindTargetNode(targetId, pivot,n->worldTransform);
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    MxGeo::MinDistanceMeasurement MxGeometryWorkbench::executeMeasureDistanceOnSelection()
    {
        MxGeo::MinDistanceMeasurement res;
        if (m_session.selectionState.selectedHits.size() < 2)
        {
            m_session.log(QStringLiteral("[最小距离测量提示] 请按住 Ctrl 在视口中拾取任意 2 个几何对象"));
            return res;
        }

        const std::size_t cnt = m_session.selectionState.selectedHits.size();
        res = m_session.document.measureMinimumDistance(
            m_session.selectionState.selectedHits[cnt - 2],
            m_session.selectionState.selectedHits[cnt - 1],
            m_session.currentExplosionFactor());

        m_session.selectionState.activeMeasurement = res;
        if (res.valid)
        {
            m_session.setStatus(QStringLiteral("最小距离：%1 mm").arg(res.distanceMm, 0, 'f', 3));
            m_session.notifyInspectorChanged();
            m_session.log(QStringLiteral("[精确 B-Rep 测距] %1 mm | A %2, %3, %4 -> B %5, %6, %7")
                          .arg(res.distanceMm, 0, 'f', 3)
                          .arg(res.worldPointA.x(), 0, 'f', 2).arg(res.worldPointA.y(), 0, 'f', 2).arg(res.worldPointA.z(), 0, 'f', 2)
                          .arg(res.worldPointB.x(), 0, 'f', 2).arg(res.worldPointB.y(), 0, 'f', 2).arg(res.worldPointB.z(), 0, 'f', 2));
        }
        MxRender::MxBgfxContext::instance().requestFrame();
        return res;
    }

    std::vector<MxGeo::InterferencePair> MxGeometryWorkbench::executeAssemblyInterferenceCheck()
    {
        const MxGeo::MxAssemblyDocument docSnap = m_session.document;
        const float expFactor = m_session.currentExplosionFactor();
        std::vector<MxGeo::InterferencePair> pairs;

        AsyncTaskOptions intOpts;
        intOpts.title = QStringLiteral("全装配静态体积干涉检查");
        intOpts.initialStage = QStringLiteral("正在后台两两检测 %1 个实体部件间的精确 B-Rep 布尔交集体积...")
            .arg(docSnap.totalLeafInstanceCount());
        intOpts.cancellable = false;
        intOpts.indeterminate = true;
        intOpts.parent = m_hostWindow;

        runAsyncWithProgress(intOpts, [&](AsyncTaskContext&) -> bool {
            pairs = docSnap.checkAssemblyInterferences(expFactor);
            return true;
        });

        if (pairs.empty())
        {
            m_session.log(QStringLiteral("[静态干涉检查] 全装配零干涉 · 0 组体积重叠零件对"));
        }
        else
        {
            m_session.log(QStringLiteral("[静态干涉检查] 检测到 %1 组存在实体体积干涉的零件对：").arg(pairs.size()));
            for (std::size_t i = 0; i < pairs.size(); ++i)
            {
                m_session.log(QStringLiteral("   [%1] <-> [%2] | 干涉重叠体积 = %3 mm³")
                              .arg(pairs[i].partNameA, pairs[i].partNameB)
                              .arg(pairs[i].overlapVolumeMm3, 0, 'f', 2));
            }
        }
        return pairs;
    }

    int MxGeometryWorkbench::expandCoplanarHoleArraySelection()
    {
        MxGeo::SmartPickHit seed;
        if (!m_session.selectionState.selectedHits.empty())
            seed = m_session.selectionState.selectedHits.back();
        else if (m_session.selectionState.hoveredHit.isValid())
            seed = m_session.selectionState.hoveredHit;

        const auto arrayHits = m_session.document.findCoplanarSameDiameterHoles(seed, m_session.currentExplosionFactor());
        if (arrayHits.empty())
        {
            m_session.log(QStringLiteral("[同径孔阵列] 请先拾取或悬停一个圆柱内孔曲面作为种子特征"));
            return 0;
        }

        m_session.selectionState.selectedHits = arrayHits;
        m_session.notifyInspectorChanged();
        MxRender::MxBgfxContext::instance().requestFrame();
        m_session.log(QStringLiteral("[同径孔批量扩展] 由种子孔 Ø%1 mm 自动匹配选中同轴向等径孔阵列共 %2 个孔面")
                      .arg(seed.worldFeature.radius * 2.0, 0, 'f', 2)
                      .arg(arrayHits.size()));
        return static_cast<int>(arrayHits.size());
    }

    std::vector<MxGeo::InferredJointCandidate> MxGeometryWorkbench::runCoaxialJointAutoScan()
    {
        const auto candidates = m_session.document.scanCoaxialJointCandidates(m_session.currentExplosionFactor());
        m_session.notifyTreeChanged();
        m_session.log(QStringLiteral("[配合自动识别] 扫描全装配共发现 %1 组同轴孔-轴运动副推荐：").arg(candidates.size()));
        for (std::size_t i = 0; i < candidates.size(); ++i)
        {
            const auto& c = candidates[i];
            m_session.log(QStringLiteral("   %1  %2 <-> %3 | Ø%4 mm | 轴心 %5, %6, %7")
                          .arg(c.suggestedType, c.partNameA, c.partNameB)
                          .arg(c.diameterMm, 0, 'f', 2)
                          .arg(c.worldOrigin.x(), 0, 'f', 1)
                          .arg(c.worldOrigin.y(), 0, 'f', 1)
                          .arg(c.worldOrigin.z(), 0, 'f', 1));
        }
        return candidates;
    }

    MxGeo::MassProperties MxGeometryWorkbench::synthesizeRigidBodyForSelectedNode()
    {
        const uint32_t nid = m_session.selectedTreeNodeId() ? m_session.selectedTreeNodeId() : m_session.document.rootNodeId();
        const MxGeo::AssemblyNode* n = m_session.document.node(nid);
        const MxGeo::MassProperties mp = m_session.document.computeSubtreeRigidMassProperties(nid, m_session.currentExplosionFactor());
        m_session.log(QStringLiteral("[平行轴定理合成] 节点 %1 -> 总质量 = %2 kg，体积 = %3 mm³，全局质心 = %4, %5, %6 mm，主惯量 = %7, %8, %9 kg·mm²")
                      .arg(n ? n->name : QStringLiteral("总装配"))
                      .arg(mp.massKg, 0, 'f', 4)
                      .arg(mp.volumeMm3, 0, 'f', 1)
                      .arg(mp.centroidMm.x(), 0, 'f', 2)
                      .arg(mp.centroidMm.y(), 0, 'f', 2)
                      .arg(mp.centroidMm.z(), 0, 'f', 2)
                      .arg(mp.inertiaAtCentroid[0], 0, 'f', 1)
                      .arg(mp.inertiaAtCentroid[4], 0, 'f', 1)
                      .arg(mp.inertiaAtCentroid[8], 0, 'f', 1));
        m_session.notifyInspectorChanged();
        return mp;
    }
} // namespace MxUi
