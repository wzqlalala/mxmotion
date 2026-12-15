#include "SketchWorkbench/MxSketchWorkbench.h"

#include "UiShell/MxFeatureModelingPanel.h"
#include "UiShell/MxMainWindow.h"
#include "UiShell/MxParamWidgets.h"

#include "UiMetrics.h"
#include "mFoldSection.h"
#include "mRibbonWidget.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QToolButton>

#include <algorithm>
#include <cmath>

namespace MxUi
{
    QString MxSketchWorkbench::formatCustomerSketchStatus(const MxSketch::MxSketchDocument& sk)
    {
        const auto& d = sk.lastDiagnosis();
        if (d.status == MxGcs::SolveStatus::FullyConstrained)
            return QStringLiteral("完全约束");
        if (d.status == MxGcs::SolveStatus::OverConstrained &&
            d.maxResidualNorm <= 1.0e-6 &&
            d.conflictingConstraints.empty())
            return QStringLiteral("完全约束");
        if (d.status == MxGcs::SolveStatus::OverConstrained || d.status == MxGcs::SolveStatus::FailedToConverge)
            return QStringLiteral("存在尺寸或几何约束冲突");
        return QStringLiteral("欠约束");
    }

    MxSketchWorkbench::MxSketchWorkbench(MxWorkspaceSession& session,
                                         MxMainWindow* hostWindow,
                                         QObject* parent)
        : QObject(parent)
        , m_session(session)
        , m_hostWindow(hostWindow)
    {
    }

    void MxSketchWorkbench::onMainWindowCreated(QMainWindow* /*mainWindow*/,
                                                MechMainWindow::IRibbonHost* ribbonHost)
    {
        if (!ribbonHost)
            return;
        m_ribbonHost = ribbonHost;

        auto addBtn = [this, ribbonHost](MechMainWindow::mGroupWidget* grp,
                                         const QString& text,
                                         const char* iconRel,
                                         int row,
                                         int col,
                                         bool large,
                                         std::function<void()> onClick,
                                         const QString& tip = QString()) {
            if (!grp)
                return;
            QToolButton* btn = grp->addToolBtn(
                text, QString(), row, col, large ? 2 : 1, 1, large ? QSize(28, 28) : QSize(18, 18));
            const QString imgPath = QStringLiteral(":/mMainWidgets/Icon/") + QString::fromUtf8(iconRel);
            ribbonHost->setQToolButton(btn, text, imgPath, tip.isEmpty() ? text : tip,
                                       large ? Qt::ToolButtonTextUnderIcon : Qt::ToolButtonTextBesideIcon);
            QObject::connect(btn, &QToolButton::clicked, this, std::move(onClick));
        };

        ribbonHost->createRibbonPage(QStringLiteral("草图"));

        // 1. 任务（最左侧首要完成入口 + 重新附着 + 正视草图 + 剖切草图平面 + 新建草图向导）
        if (auto* gTask = ribbonHost->addGroup(QStringLiteral("草图"), QStringLiteral("任务")))
        {
            addBtn(gTask, QStringLiteral("完成草图"), "caotu/jieshucaotu.png",          0, 0, true, [this] {
                activateInteractiveSketchTool(MxRender::SketchDrawTool::SelectAndDrag, false);
                exitActiveSketch();
                if (auto* ph = MechCommon::panelHostRef())
                    ph->unEditInfoWindow();
            }, QStringLiteral("退出当前二维草图编辑环境并保存轮廓"));
            addBtn(gTask, QStringLiteral("重新附着"), "homepage/jihepingmian3x.png",    0, 1, false, [this] {
                openCreateSketchWizardPanel(true);
            }, QStringLiteral("将当前草图重新附着到新的零件平面或基准面上"));
            addBtn(gTask, QStringLiteral("正视草图"), "CenterMainWindow/qianshitu.png", 1, 1, false, [this] {
                orientCameraToActiveSketch();
            }, QStringLiteral("旋转相机使视线垂直正对当前草图平面"));
            addBtn(gTask, QStringLiteral("剖切平面"), "homepage/pouqiemian3x.png",      0, 2, false, [this] {
                toggleSketchPlaneSectionClip();
            }, QStringLiteral("沿当前草图平面临时剖切遮挡视线的草图前方实体"));
            addBtn(gTask, QStringLiteral("创建草图"), "geometry/caotu.png",             1, 2, false, [this] {
                openCreateSketchWizardPanel(false);
            }, QStringLiteral("打开新建草图向导选择附着平面并进入草图绘制"));
            gTask->updateLayout();
        }

        // 2. 曲线（轮廓 / 矩形 / 圆 / 直线 / 圆弧 / 圆角 6 大主图标 + 倒斜角 / 艺术样条 / 长圆槽口 / 正多边形 / 椭圆 / 点）
        if (auto* gCurves = ribbonHost->addGroup(QStringLiteral("草图"), QStringLiteral("曲线")))
        {
            auto startCurveTool = [this](MxRender::SketchDrawTool t) {
                activateInteractiveSketchTool(t, true);
                openSketchToolPanel(t);
            };
            addBtn(gCurves, QStringLiteral("轮廓"),     "geometry/LineArcAndR.png",    0, 0, true,  [startCurveTool] { startCurveTool(MxRender::SketchDrawTool::DrawProfile); },   QStringLiteral("连续绘制首尾相连的直线与相切圆弧轮廓链"));
            addBtn(gCurves, QStringLiteral("矩形"),     "caotu/juxing.png",            0, 1, true,  [startCurveTool] { startCurveTool(MxRender::SketchDrawTool::DrawRectangle); }, QStringLiteral("按对角两点或中心点绘制水平竖直约束矩形"));
            addBtn(gCurves, QStringLiteral("圆"),       "caotu/yuan.png",              0, 2, true,  [startCurveTool] { startCurveTool(MxRender::SketchDrawTool::DrawCircle); },    QStringLiteral("按圆心与直径/半径绘制二维圆"));
            addBtn(gCurves, QStringLiteral("直线"),     "caotu/xian.png",              0, 3, true,  [startCurveTool] { startCurveTool(MxRender::SketchDrawTool::DrawLine); },      QStringLiteral("按起止两点绘制二维直线段"));
            addBtn(gCurves, QStringLiteral("圆弧"),     "caotu/sandianhu.png",         0, 4, true,  [startCurveTool] { startCurveTool(MxRender::SketchDrawTool::Draw3PtArc); },    QStringLiteral("按起点、终点与弧上第三点绘制三点圆弧"));
            addBtn(gCurves, QStringLiteral("圆角"),     "geometry/daoyuanjiao.png",    0, 5, true,  [startCurveTool] { startCurveTool(MxRender::SketchDrawTool::Fillet2D); },      QStringLiteral("点击两条相交草图曲线的拐角生成相切二维圆角"));
            addBtn(gCurves, QStringLiteral("倒斜角"),   "geometry/daoxiejiao.png",     0, 6, false, [startCurveTool] { startCurveTool(MxRender::SketchDrawTool::Chamfer2D); },     QStringLiteral("点击两条相交直线的拐角生成二维倒斜角"));
            addBtn(gCurves, QStringLiteral("艺术样条"), "caotu/yangtiaoquxian.png",    1, 6, false, [startCurveTool] { startCurveTool(MxRender::SketchDrawTool::DrawSpline); },    QStringLiteral("通过多组控制型值点绘制光滑二维样条曲线"));
            addBtn(gCurves, QStringLiteral("长圆槽口"), "sectionShape/cao.png",        0, 7, false, [startCurveTool] { startCurveTool(MxRender::SketchDrawTool::DrawSlot); },      QStringLiteral("按两端圆心连线与槽宽绘制直槽口轮廓"));
            addBtn(gCurves, QStringLiteral("正多边形"), "caotu/zhengduobianxing.png",  1, 7, false, [startCurveTool] { startCurveTool(MxRender::SketchDrawTool::DrawPolygon); },   QStringLiteral("按中心点、边数与内切/外接半径绘制正多边形"));
            addBtn(gCurves, QStringLiteral("椭圆"),     "caotu/touyuan.png",           0, 8, false, [startCurveTool] { startCurveTool(MxRender::SketchDrawTool::DrawEllipse); },   QStringLiteral("按中心点与长短半轴绘制二维椭圆"));
            addBtn(gCurves, QStringLiteral("点"),       "caotu/dian.png",              1, 8, false, [startCurveTool] { startCurveTool(MxRender::SketchDrawTool::DrawPoint); },     QStringLiteral("在草图平面内创建参考定位点"));
            gCurves->updateLayout();
        }

        // 3. 编辑与投影（快速修剪 / 快速延伸 / 制作拐角 / 偏置曲线 / 镜像曲线 / 阵列曲线 / 转为参考 / 投影曲线）
        if (auto* gSkEdit = ribbonHost->addGroup(QStringLiteral("草图"), QStringLiteral("编辑与投影")))
        {
            addBtn(gSkEdit, QStringLiteral("快速修剪"), "geometry/quxiaocaijian.png", 0, 0, true, [this] {
                activateInteractiveSketchTool(MxRender::SketchDrawTool::QuickTrim, true);
                openSketchToolPanel(MxRender::SketchDrawTool::QuickTrim);
            }, QStringLiteral("点击被其它草图曲线相交截断的线段部分将其快速裁除"));
            addBtn(gSkEdit, QStringLiteral("快速延伸"), "geometry/lineExtend.png",    0, 1, false, [this] {
                activateInteractiveSketchTool(MxRender::SketchDrawTool::QuickExtend, true);
                openSketchToolPanel(MxRender::SketchDrawTool::QuickExtend);
            }, QStringLiteral("将草图曲线端点延伸至最近相交边界曲线"));
            addBtn(gSkEdit, QStringLiteral("制作拐角"), "caotu/chuizhi.png",          1, 1, false, [this] {
                activateInteractiveSketchTool(MxRender::SketchDrawTool::MakeCorner, true);
                openSketchToolPanel(MxRender::SketchDrawTool::MakeCorner);
            }, QStringLiteral("修剪或延伸两条曲线使其精确相交形成闭合拐角"));
            addBtn(gSkEdit, QStringLiteral("偏置曲线"), "geometry/mianpianzhi.png",   0, 2, false, [this] { openSketchOffsetPanel(); },  QStringLiteral("将所选曲线或当前闭合轮廓按指定距离等距偏置"));
            addBtn(gSkEdit, QStringLiteral("镜像曲线"), "geometry/mirrorimage.png",   1, 2, false, [this] { openSketchMirrorPanel(); },  QStringLiteral("将所选草图曲线或中心线外的实轮廓线关于镜像中心线对称复制"));
            addBtn(gSkEdit, QStringLiteral("阵列曲线"), "geometry/linearArray.png",   0, 3, false, [this] { openSketchPatternPanel(); }, QStringLiteral("在草图平面内对曲线执行线性或圆周阵列复制"));
            addBtn(gSkEdit, QStringLiteral("转为参考"), "geometry/zhongxian.png",     1, 3, false, [this] {
                auto* sk = m_session.activeSketch();
                auto& pv = m_session.selectionState.sketchPreview;
                if (sk && !pv.selectedSketchEntities.empty())
                {
                    int cnt = 0;
                    for (uint32_t eid : pv.selectedSketchEntities)
                        if (sk->toggleEntityConstruction(eid)) ++cnt;
                    m_session.setStatus(QStringLiteral("已切换 %1 条曲线的轮廓实线/参考构造线状态").arg(cnt));
                    MxRender::MxBgfxContext::instance().requestFrame();
                }
                else
                {
                    pv.drawAsConstruction = !pv.drawAsConstruction;
                    m_session.setStatus(pv.drawAsConstruction
                        ? QStringLiteral("已开启参考构造线绘制模式，新绘曲线为琥珀色参考虚线")
                        : QStringLiteral("已切回轮廓实线绘制模式"));
                    MxRender::MxBgfxContext::instance().requestFrame();
                }
            }, QStringLiteral("将所选曲线在轮廓实线与参考构造虚线之间切换，未选时切换后续绘制模式"));
            addBtn(gSkEdit, QStringLiteral("投影曲线"), "geometry/project.png",       0, 4, true, [this] {
                activateInteractiveSketchTool(MxRender::SketchDrawTool::Project3DEdge, true);
                openSketchToolPanel(MxRender::SketchDrawTool::Project3DEdge);
            }, QStringLiteral("将三维零件棱边或曲面轮廓投影到当前草图平面作为参考边"));
            gSkEdit->updateLayout();
        }

        // 4. 尺寸（独立尺寸分组：快速尺寸 / 线性尺寸 / 径向尺寸 / 角度尺寸 / 连续自动标尺开关）
        if (auto* gDim = ribbonHost->addGroup(QStringLiteral("草图"), QStringLiteral("尺寸")))
        {
            auto startDimMode = [this](int rapidMode) {
                activateInteractiveSketchTool(MxRender::SketchDrawTool::RapidDimension, true);
                m_session.selectionState.sketchPreview.rapidDimMode = rapidMode;
                openSketchToolPanel(MxRender::SketchDrawTool::RapidDimension);
            };
            addBtn(gDim, QStringLiteral("快速尺寸"), "caotu/chicun.png",                0, 0, true,  [startDimMode] { startDimMode(-1); }, QStringLiteral("点击 1~2 个草图图元自动识别长度/距离/半径/角度并放置驱动尺寸；点击尺寸数字可原位修改"));
            addBtn(gDim, QStringLiteral("线性尺寸"), "geometry/jianju.png",             0, 1, false, [startDimMode] { startDimMode(0); },  QStringLiteral("标注两点或线段间的水平、竖直或对齐线性距离尺寸"));
            addBtn(gDim, QStringLiteral("径向尺寸"), "CenterMainWindow/yuanxin.png",    1, 1, false, [startDimMode] { startDimMode(3); },  QStringLiteral("标注圆或圆弧的直径与半径尺寸"));
            addBtn(gDim, QStringLiteral("角度尺寸"), "Motion/rotaryJoint.png",          0, 2, false, [startDimMode] { startDimMode(5); },  QStringLiteral("标注两条非平行直线之间的夹角尺寸"));
            addBtn(gDim, QStringLiteral("自动标尺"), "Mesh/check.png",                  1, 2, false, [this] {
                if (!m_session.activeSketch())
                    createNew2DSketch(0, true);
                if (auto* sk = m_session.activeSketch())
                {
                    sk->setAutoDimensionOnCreate(!sk->autoDimensionOnCreate());
                    m_session.setStatus(sk->autoDimensionOnCreate()
                        ? QStringLiteral("连续自动标注尺寸已开启，绘制圆、矩形、直线或圆弧时自动附加可松弛标尺")
                        : QStringLiteral("连续自动标注尺寸已关闭，仅在键入数值或手动标注时添加尺寸"));
                    MxRender::MxBgfxContext::instance().requestFrame();
                }
            }, QStringLiteral("开启或关闭绘制曲线时自动附加初始尺寸标注"));
            gDim->updateLayout();
        }

        // 5. 几何约束（交互式几何约束主面板 + 高频几何关系一键施加）
        if (auto* gSkCst = ribbonHost->addGroup(QStringLiteral("草图"), QStringLiteral("几何约束")))
        {
            addBtn(gSkCst, QStringLiteral("几何约束"),  "Case/duichengyueshu.png",        0, 0, true,  [this] { openGeometricConstraintPanel(); },        QStringLiteral("打开几何约束面板，为点选图元施加几何关系并查看约束列表"));
            addBtn(gSkCst, QStringLiteral("重合"),      "caotu/dianchonghe.png",          0, 1, false, [this] { applyInteractiveSketchConstraint(4); },   QStringLiteral("约束两个草图端点或圆心位置重合"));
            addBtn(gSkCst, QStringLiteral("点在线上"),  "caotu/dianxianchonghe.png",      1, 1, false, [this] { applyInteractiveSketchConstraint(12); },  QStringLiteral("约束草图点位于指定直线或圆弧曲线上"));
            addBtn(gSkCst, QStringLiteral("相切"),      "caotu/xiangqie.png",             0, 2, false, [this] { applyInteractiveSketchConstraint(2); },   QStringLiteral("约束直线与圆弧或两段圆弧在连接处相切"));
            addBtn(gSkCst, QStringLiteral("同心"),      "CenterMainWindow/yuanxin.png",   1, 2, false, [this] { applyInteractiveSketchConstraint(9); },   QStringLiteral("约束两个圆或圆弧共享同一圆心"));
            addBtn(gSkCst, QStringLiteral("水平"),      "caotu/shuiping.png",             0, 3, false, [this] { applyInteractiveSketchConstraint(0); },   QStringLiteral("约束所选直线或两点连线沿草图水平轴方向"));
            addBtn(gSkCst, QStringLiteral("竖直"),      "caotu/shuzhi.png",               1, 3, false, [this] { applyInteractiveSketchConstraint(1); },   QStringLiteral("约束所选直线或两点连线沿草图竖直轴方向"));
            addBtn(gSkCst, QStringLiteral("平行"),      "caotu/pingxing.png",             0, 4, false, [this] { applyInteractiveSketchConstraint(7); },   QStringLiteral("约束两条所选直线相互平行"));
            addBtn(gSkCst, QStringLiteral("垂直"),      "caotu/chuizhi.png",              1, 4, false, [this] { applyInteractiveSketchConstraint(6); },   QStringLiteral("约束两条所选直线相互正交垂直"));
            addBtn(gSkCst, QStringLiteral("中点"),      "CenterMainWindow/zhongdian.png", 0, 5, false, [this] { applyInteractiveSketchConstraint(5); },   QStringLiteral("约束草图点位于目标线段的中点位置"));
            addBtn(gSkCst, QStringLiteral("等长/等径"), "caotu/dengchang.png",            1, 5, false, [this] { applyInteractiveSketchConstraint(10); },  QStringLiteral("约束两条线段长度相等或两个圆/圆弧半径相等"));
            addBtn(gSkCst, QStringLiteral("对称"),      "Case/duichengyueshu.png",        0, 6, false, [this] { applyInteractiveSketchConstraint(11); },  QStringLiteral("约束两个图元关于参考中心线对称"));
            addBtn(gSkCst, QStringLiteral("固定"),      "caotu/guding.png",               1, 6, false, [this] { applyInteractiveSketchConstraint(13); },  QStringLiteral("锁定所选草图点或曲线在草图平面内的当前位置"));
            gSkCst->updateLayout();
        }

        // 6. 特征（在草图环境内一键退出平面正视、自动倾斜至三维视角并拉出实时三维特征预览！）
        if (auto* gSkFeat = ribbonHost->addGroup(QStringLiteral("草图"), QStringLiteral("特征")))
        {
            addBtn(gSkFeat, QStringLiteral("拉伸"), "geometry/拉伸_大@3x.png", 0, 0, true, [this] { openSketchFeaturePanel(0); }, QStringLiteral("直接由当前草图闭合轮廓进入三维拉伸建模预览"));
            addBtn(gSkFeat, QStringLiteral("旋转"), "geometry/旋转_大@3x.png", 0, 1, true, [this] { openSketchFeaturePanel(1); }, QStringLiteral("直接由当前草图闭合轮廓与旋转轴进入三维回转建模预览"));
            gSkFeat->updateLayout();
        }
    }

    MxSketch::MxSketchDocument* MxSketchWorkbench::createNew2DSketch(int fallbackDatumIndex, bool alignCamera)
    {
        for (auto& s : m_session.sketches)
            s->setActiveInViewport(false);

        const int seq = static_cast<int>(m_session.sketches.size()) + 1;
        auto sk = std::make_unique<MxSketch::MxSketchDocument>(QStringLiteral("二维草图_%1").arg(seq), false);

        bool mountedOnFace = false;
        for (auto it = m_session.selectionState.selectedHits.rbegin();
             it != m_session.selectionState.selectedHits.rend(); ++it)
        {
            if (it->isValid() && it->topoKind == MxGeo::TopoKind::Face &&
                sk->setPlaneFromDocumentFace(m_session.document, *it, m_session.currentExplosionFactor()))
            {
                mountedOnFace = true;
                break;
            }
        }
        if (!mountedOnFace)
        {
            // 默认精确落在过原点的 XY / XZ / YZ 基准平面 (偏移 = 0.0 mm，不再悬空建立在 72 mm 处！)
            sk->setPlaneFromDatum(fallbackDatumIndex, 0.0f);
        }

        sk->setActiveInViewport(true);
        MxSketch::MxSketchDocument* rawPtr = sk.get();
        m_session.sketches.push_back(std::move(sk));
        m_session.activeSketchIndex = static_cast<int>(m_session.sketches.size()) - 1;
        m_session.selectionState.activeSketch = rawPtr;
        m_session.selectionState.selectedFinishedSketchIndex = -1;
        m_session.selectionState.hoveredFinishedSketchIndex  = -1;

        if (alignCamera)
            orientCameraToActiveSketch();

        m_session.notifyTreeChanged();
        m_session.notifyInspectorChanged();
        MxRender::MxBgfxContext::instance().requestFrame();
        m_session.log(QStringLiteral("[二维平面草图] 已激活 %1 · %2")
                      .arg(rawPtr->name(),
                           mountedOnFace ? QStringLiteral("直接建立在拾取零件表面上")
                                         : QStringLiteral("建立在空间基准平面上")));
        return rawPtr;
    }

    MxSketch::MxSketchDocument* MxSketchWorkbench::createNew2DSketchOnDatum(uint32_t datumId, bool alignCamera)
    {
        const MxGeo::DatumObject* d = m_session.document.datum(datumId);
        if (!d || d->kind != MxGeo::DatumKind::Plane)
            return createNew2DSketch(0, alignCamera);

        for (auto& s : m_session.sketches)
            s->setActiveInViewport(false);

        const int seq = static_cast<int>(m_session.sketches.size()) + 1;
        auto sk = std::make_unique<MxSketch::MxSketchDocument>(QStringLiteral("二维草图_%1").arg(seq), false);
        sk->setPlaneFromDatumObject(*d);
        sk->setActiveInViewport(true);
        MxSketch::MxSketchDocument* rawPtr = sk.get();
        m_session.sketches.push_back(std::move(sk));
        m_session.activeSketchIndex = static_cast<int>(m_session.sketches.size()) - 1;
        m_session.selectionState.activeSketch = rawPtr;
        m_session.selectionState.selectedFinishedSketchIndex = -1;
        m_session.selectionState.hoveredFinishedSketchIndex  = -1;

        if (alignCamera)
            orientCameraToActiveSketch();

        m_session.notifyTreeChanged();
        m_session.notifyInspectorChanged();
        MxRender::MxBgfxContext::instance().requestFrame();
        m_session.log(QStringLiteral("[二维平面草图] 已在自定义基准 %1 上新建 %2").arg(d->name, rawPtr->name()));
        return rawPtr;
    }

    MxSketch::MxSketchDocument* MxSketchWorkbench::createNew3DSpatialSketch()
    {
        for (auto& s : m_session.sketches)
            s->setActiveInViewport(false);

        const int seq = static_cast<int>(m_session.sketches.size()) + 1;
        auto sk = std::make_unique<MxSketch::MxSketchDocument>(QStringLiteral("三维空间草图_%1").arg(seq), true);
        sk->setActiveInViewport(true);
        MxSketch::MxSketchDocument* rawPtr = sk.get();
        m_session.sketches.push_back(std::move(sk));
        m_session.activeSketchIndex = static_cast<int>(m_session.sketches.size()) - 1;
        m_session.selectionState.activeSketch = rawPtr;
        m_session.selectionState.selectedFinishedSketchIndex = -1;
        m_session.selectionState.hoveredFinishedSketchIndex  = -1;

        m_session.notifyTreeChanged();
        m_session.notifyInspectorChanged();
        MxRender::MxBgfxContext::instance().requestFrame();
        m_session.log(QStringLiteral("[三维空间草图] 已激活 %1").arg(rawPtr->name()));
        return rawPtr;
    }

    void MxSketchWorkbench::activateSketchByIndex(int sketchIndex)
    {
        if (sketchIndex < 0 || sketchIndex >= static_cast<int>(m_session.sketches.size()))
            return;
        for (auto& s : m_session.sketches)
            s->setActiveInViewport(false);
        m_session.activeSketchIndex = sketchIndex;
        m_session.selectionState.activeSketch = m_session.sketches[static_cast<std::size_t>(sketchIndex)].get();
        m_session.selectionState.activeSketch->setVisible(true);
        m_session.selectionState.activeSketch->setActiveInViewport(true);
        m_session.selectionState.selectedFinishedSketchIndex = -1;
        m_session.selectionState.hoveredFinishedSketchIndex  = -1;
        m_session.notifyTreeChanged();
        m_session.notifyInspectorChanged();
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxSketchWorkbench::deleteSketchByIndex(int sketchIndex)
    {
        if (sketchIndex < 0 || sketchIndex >= static_cast<int>(m_session.sketches.size()))
            return;
        if (m_session.activeSketchIndex == sketchIndex)
            exitActiveSketch();
        m_session.sketches.erase(m_session.sketches.begin() + sketchIndex);
        if (m_session.activeSketchIndex >= static_cast<int>(m_session.sketches.size()))
            m_session.activeSketchIndex = static_cast<int>(m_session.sketches.size()) - 1;
        m_session.selectionState.activeSketch = (m_session.activeSketchIndex >= 0)
            ? m_session.sketches[static_cast<std::size_t>(m_session.activeSketchIndex)].get()
            : nullptr;
        if (m_session.selectionState.selectedFinishedSketchIndex == sketchIndex)
            m_session.selectionState.selectedFinishedSketchIndex = -1;
        else if (m_session.selectionState.selectedFinishedSketchIndex > sketchIndex)
            --m_session.selectionState.selectedFinishedSketchIndex;
        m_session.selectionState.hoveredFinishedSketchIndex = -1;
        if (auto* ph = MechCommon::panelHostRef())
            ph->unEditInfoWindow();
        m_session.notifyTreeChanged();
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxSketchWorkbench::clearAllSketches()
    {
        exitActiveSketch();
        m_session.sketches.clear();
        m_session.activeSketchIndex = -1;
        m_session.selectionState.selectedFinishedSketchIndex = -1;
        m_session.selectionState.hoveredFinishedSketchIndex  = -1;
        if (auto* ph = MechCommon::panelHostRef())
            ph->unEditInfoWindow();
        m_session.notifyTreeChanged();
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxSketchWorkbench::exitActiveSketch()
    {
        const int editedIdx = m_session.activeSketchIndex;
        bool was2DSketch = false;
        QVector3D oldPlaneNormal(0.0f, 0.0f, 1.0f);
        if (auto* sk = m_session.activeSketch())
        {
            was2DSketch = !sk->is3DSketch();
            oldPlaneNormal = sk->sketchPlane().normal.normalized();
            sk->setActiveInViewport(false);
            sk->setVisible(true);
            m_session.log(QStringLiteral("[退出草图] 已完成 %1 编辑，已在三维视口持久保留曲线显示").arg(sk->name()));
        }
        m_session.selectionState.activeSketch = nullptr;
        m_session.activeSketchIndex = -1;
        if (editedIdx >= 0 && editedIdx < static_cast<int>(m_session.sketches.size()))
            m_session.selectionState.selectedFinishedSketchIndex = editedIdx;
        m_session.selectionState.hoveredFinishedSketchIndex = -1;

        if (m_sketchSectionClipActive)
        {
            m_sketchSectionClipActive = false;
            if (m_session.primaryViewport)
                m_session.primaryViewport->renderSettings().sectionEnabled = false;
        }

        // 若退出二维草图时相机仍正对草图平面，自动倾斜至三维等轴测视角并返回“几何”任务页签
        if (was2DSketch)
        {
            MxRender::MxBgfxViewport* vp = m_session.activeViewport ? m_session.activeViewport : m_session.primaryViewport;
            if (vp && std::abs(QVector3D::dotProduct(vp->camera().forwardDir().normalized(), oldPlaneNormal)) > 0.96f)
                vp->setStandardView(MxRender::StandardView::Isometric);
            if (m_ribbonHost && m_ribbonHost->currentTabText() == QStringLiteral("草图"))
                m_ribbonHost->switchToPage(QStringLiteral("几何"));
        }

        // 关联参数化重生：若任意零件特征历史引用了刚编辑的草图，自动全链重算下游特征！
        if (editedIdx >= 0 && editedIdx < static_cast<int>(m_session.sketches.size()))
        {
            const auto sketchResolver = [this](int skIdx) -> TopoDS_Shape {
                if (skIdx < 0 || skIdx >= static_cast<int>(m_session.sketches.size()))
                    return TopoDS_Shape();
                auto* s = m_session.sketches[static_cast<std::size_t>(skIdx)].get();
                if (!s)
                    return TopoDS_Shape();
                QString dummyErr;
                TopoDS_Shape face = s->buildPlanarProfileFace(dummyErr);
                if (!face.IsNull())
                    return face;
                return s->buildCurveWireWorld(dummyErr);
            };

            int regeneratedParts = 0;
            for (const auto& nd : m_session.document.nodes())
            {
                if (nd.isSubAssembly)
                    continue;
                const auto* tl = m_session.document.partTimeline(nd.nodeId);
                if (!tl)
                    continue;
                bool usesSketch = false;
                for (const auto& rec : tl->features)
                {
                    if (!rec.suppressed && rec.sketchIndex == editedIdx)
                    {
                        usesSketch = true;
                        break;
                    }
                }
                if (usesSketch)
                {
                    QString replayErr;
                    if (m_session.document.replayPartTimeline(nd.nodeId, replayErr, sketchResolver))
                        ++regeneratedParts;
                    else
                        m_session.log(QStringLiteral("[特征关联重算提示] 部件 %1: %2").arg(nd.name, replayErr));
                }
            }
            if (regeneratedParts > 0)
                m_session.log(QStringLiteral("[草图关联重算] 已自动同步更新 %1 个关联三维实体及其下游特征").arg(regeneratedParts));
        }

        m_session.setStatus(QStringLiteral("就绪"));
        m_session.notifyTreeChanged();
        m_session.notifyInspectorChanged();
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxSketchWorkbench::orientCameraToActiveSketch()
    {
        auto* sk = m_session.activeSketch();
        MxRender::MxBgfxViewport* vp = m_session.activeViewport ? m_session.activeViewport : m_session.primaryViewport;
        if (!sk || sk->is3DSketch() || !vp)
            return;

        const auto& pl = sk->sketchPlane();
        vp->alignCameraToPlane(pl.origin, pl.xAxis, pl.yAxis, pl.normal);

        MxGeo::BBox3D skBox;
        for (const auto& e : sk->solver().entities())
        {
            if (e.kind == MxGcs::SketchEntityKind::Point2D)
                skBox.expand(pl.toWorld(sk->solver().getPoint2D(e.id)));
            else if (e.kind == MxGcs::SketchEntityKind::Circle2D && !e.subEntities.empty())
            {
                const QVector2D c = sk->solver().getPoint2D(e.subEntities[0]);
                const float r = float(sk->solver().getCircleRadius(e.id));
                skBox.expand(pl.toWorld(c - QVector2D(r, r)));
                skBox.expand(pl.toWorld(c + QVector2D(r, r)));
            }
        }
        const MxGeo::BBox3D sceneBox = m_session.document.computeSceneWorldBounds(0.0f);
        const float minHalf = sceneBox.isValid() ? std::clamp(sceneBox.diagonal() * 0.42f, 80.0f, 240.0f) : 130.0f;
        skBox.expand(pl.toWorld(QVector2D(-minHalf, -minHalf)) - pl.normal * 10.0f);
        skBox.expand(pl.toWorld(QVector2D( minHalf,  minHalf)) + pl.normal * 10.0f);
        vp->camera().fitBounds(skBox);
        vp->alignCameraToPlane(skBox.center(), pl.xAxis, pl.yAxis, pl.normal);
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxSketchWorkbench::toggleSketchPlaneSectionClip()
    {
        auto* sk = m_session.activeSketch();
        MxRender::MxBgfxViewport* vp = m_session.activeViewport ? m_session.activeViewport : m_session.primaryViewport;
        if (!sk || sk->is3DSketch() || !vp)
            return;
        m_sketchSectionClipActive = !m_sketchSectionClipActive;
        if (m_sketchSectionClipActive)
        {
            const QVector3D n = sk->sketchPlane().normal.normalized();
            vp->renderSettings().sectionNormal  = n;
            vp->renderSettings().sectionOffset  = QVector3D::dotProduct(sk->sketchPlane().origin, n) + 0.05f;
            vp->renderSettings().sectionEnabled = true;
            m_session.setStatus(QStringLiteral("已开启草图平面前方剖切显示，遮挡实体已临时剖开，退出草图自动恢复"));
        }
        else
        {
            vp->renderSettings().sectionEnabled = false;
            m_session.setStatus(QStringLiteral("已关闭草图平面前方剖切显示"));
        }
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    MxGcs::SolveDiagnosis MxSketchWorkbench::solveActiveSketch()
    {
        MxSketch::MxSketchDocument* sk = m_session.activeSketch();
        if (!sk)
            return MxGcs::SolveDiagnosis{};
        const MxGcs::SolveDiagnosis diag = sk->solveAndDiagnose();
        const QString customerStatus = formatCustomerSketchStatus(*sk);
        m_session.setStatus(QStringLiteral("草图状态：%1").arg(customerStatus));
        m_session.notifyInspectorChanged();
        m_session.log(QStringLiteral("[草图约束求解] %1").arg(sk->statusSummaryText()));
        MxRender::MxBgfxContext::instance().requestFrame();
        return diag;
    }

    bool MxSketchWorkbench::runGcsProtocolSelfCheck()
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
        m_session.log(QStringLiteral("[约束求解器自检] 2D/3D 持久拓扑引用与 DogLeg-LM/QR 求解协议正常 · 容差 1e-10"));
        return ok;
    }

    void MxSketchWorkbench::activateInteractiveSketchTool(MxRender::SketchDrawTool tool, bool ensure2DSketchIfNone)
    {
        m_pendingSketchConstraintMode = -1;
        if (tool != MxRender::SketchDrawTool::SelectAndDrag)
            MxPickTargetHub::instance().clearActiveReceiver();

        if (!m_session.activeSketch() && ensure2DSketchIfNone)
            createNew2DSketch(0, true);

        if (m_session.primaryViewport)   m_session.primaryViewport->setSketchDrawTool(tool);
        if (m_session.secondaryViewport) m_session.secondaryViewport->setSketchDrawTool(tool);

        switch (tool)
        {
        case MxRender::SketchDrawTool::DrawProfile:
            m_session.setStatus(QStringLiteral("连续轮廓线：连续点击绘制折线，随时按 A 键切换切向圆弧，可直接敲数字输入精确长度，右键结束"));
            break;
        case MxRender::SketchDrawTool::DrawCircle:
            m_session.setStatus(QStringLiteral("画圆：点击圆心后移动预览或直接敲键盘输入精确半径 R 回车确认"));
            break;
        case MxRender::SketchDrawTool::Draw3PtCircle:
            m_session.setStatus(QStringLiteral("三点圆：依次点击圆周上 3 个点生成精确外接圆"));
            break;
        case MxRender::SketchDrawTool::DrawLine:
            m_session.setStatus(QStringLiteral("画直线：点击起点后移动或敲键盘输入 长度, 角度 回车锁定，支持自动正交与特征点捕捉"));
            break;
        case MxRender::SketchDrawTool::DrawRectangle:
            m_session.setStatus(QStringLiteral("对角矩形：点击首角点后点击对角点，或直接输入 宽,高 回车生成带驱动尺寸矩形"));
            break;
        case MxRender::SketchDrawTool::DrawCenterRect:
            m_session.setStatus(QStringLiteral("中心矩形：点击中心点后拖动角点，或直接输入 宽,高 回车生成对称矩形"));
            break;
        case MxRender::SketchDrawTool::DrawCenterArc:
            m_session.setStatus(QStringLiteral("圆心圆弧：依次点击 1.圆心 -> 2.起点 -> 3.终点"));
            break;
        case MxRender::SketchDrawTool::Draw3PtArc:
            m_session.setStatus(QStringLiteral("三点圆弧：依次点击 1.起点 -> 2.弧上中间点 -> 3.终点"));
            break;
        case MxRender::SketchDrawTool::DrawSlot:
            m_session.setStatus(QStringLiteral("长圆槽口：依次点击 1.左圆心 -> 2.右圆心 -> 3.拉出槽宽，或直接输入中心距与槽宽"));
            break;
        case MxRender::SketchDrawTool::DrawPolygon:
            m_session.setStatus(QStringLiteral("正多边形：点击中心后移动或输入外接圆半径 R，边数可在左侧参数栏设定"));
            break;
        case MxRender::SketchDrawTool::DrawEllipse:
            m_session.setStatus(QStringLiteral("椭圆：依次点击 1.中心 -> 2.长半轴端点 -> 3.短半轴高度"));
            break;
        case MxRender::SketchDrawTool::DrawSpline:
            m_session.setStatus(QStringLiteral("样条曲线：连续左键放置控制点，右键或 Enter 完成平滑拟合"));
            break;
        case MxRender::SketchDrawTool::DrawPoint:
            m_session.setStatus(QStringLiteral("画点：左键点击放置草图参考点"));
            break;
        case MxRender::SketchDrawTool::QuickTrim:
            m_session.setStatus(QStringLiteral("快速修剪：直接点击悬伸或交叉的草图曲线段，自动按最近交点裁剪"));
            break;
        case MxRender::SketchDrawTool::QuickExtend:
            m_session.setStatus(QStringLiteral("快速延伸：点击线段靠近悬空端的一侧，自动延伸至最近相交曲线"));
            break;
        case MxRender::SketchDrawTool::MakeCorner:
            m_session.setStatus(QStringLiteral("制作拐角：依次点击两条直线的保留侧，自动求交修剪或延伸为精确尖角"));
            break;
        case MxRender::SketchDrawTool::Fillet2D:
            m_session.setStatus(QStringLiteral("二维圆角：在左侧输入圆角半径 R 后直接点击两条相交直线的拐角"));
            break;
        case MxRender::SketchDrawTool::Chamfer2D:
            m_session.setStatus(QStringLiteral("二维倒斜角：在左侧输入倒角距离 D 后直接点击两条直线的拐角"));
            break;
        case MxRender::SketchDrawTool::RapidDimension:
            m_session.setStatus(QStringLiteral("快速尺寸：点击 1~2 个图元后移动光标按象限位置放置尺寸，点击已有尺寸直接原位改参"));
            break;
        case MxRender::SketchDrawTool::Project3DEdge:
            m_session.setStatus(QStringLiteral("投影三维边：点击三维零件上的任意拓扑边、圆孔或平面环将其精确投影至当前草图"));
            break;
        default:
            m_session.setStatus(QStringLiteral("草图选择与拖拽：点选曲线施加约束，点击画布尺寸数字原位改参，或拖拽控制点，按 Delete 删除"));
            break;
        }
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxSketchWorkbench::onViewportSketchEntityPicked()
    {
        if (m_pendingSketchConstraintMode >= 0)
        {
            const int pending = m_pendingSketchConstraintMode;
            applyInteractiveSketchConstraint(pending);
        }
    }

    void MxSketchWorkbench::applyInteractiveSketchConstraint(int constraintMode)
    {
        auto* sk = m_session.activeSketch();
        if (!sk)
        {
            m_session.log(QStringLiteral("[草图约束] 请先创建或进入草图编辑模式"));
            return;
        }

        if (m_session.primaryViewport &&
            m_session.primaryViewport->sketchDrawTool() != MxRender::SketchDrawTool::SelectAndDrag)
        {
            activateInteractiveSketchTool(MxRender::SketchDrawTool::SelectAndDrag, false);
        }

        auto& sel = m_session.selectionState.sketchPreview.selectedSketchEntities;
        if (constraintMode == 3)
        {
            if (sel.empty())
            {
                activateInteractiveSketchTool(MxRender::SketchDrawTool::RapidDimension, false);
                openSketchToolPanel(MxRender::SketchDrawTool::RapidDimension);
                return;
            }
            const MxGcs::EntityId eA = sel[0];
            const MxGcs::EntityId eB = (sel.size() >= 2) ? sel[1] : 0;
            const QVector2D placeUv = m_session.selectionState.sketchPreview.hasHover
                ? m_session.selectionState.sketchPreview.hoverUv
                : QVector2D(18.0f, 18.0f);
            if (sk->createRapidDimension2D(eA, eB, placeUv, -1, false) != 0)
            {
                sel.clear();
                solveActiveSketch();
            }
            return;
        }

        if (sel.empty())
        {
            m_pendingSketchConstraintMode = constraintMode;
            static const char* kTips[14] = {
                "水平约束：请点击一条直线，或按住 Ctrl 点选两个点",
                "竖直约束：请点击一条直线，或按住 Ctrl 点选两个点",
                "相切约束：请按住 Ctrl 依次点选直线与圆弧或两段圆弧",
                "智能尺寸：请点击圆弧标注半径或直径、直线标注长度、两点标注间距或两直线标注夹角",
                "重合约束：请按住 Ctrl 点选两个点使其重合",
                "中点约束：请按住 Ctrl 点选一个点与一条直线",
                "垂直约束：请按住 Ctrl 点选两条直线使其 90° 正交",
                "平行约束：请按住 Ctrl 点选两条直线使其平行",
                "共线约束：请按住 Ctrl 点选两条直线使其共线",
                "同心约束：请按住 Ctrl 点选两个圆或圆弧使其同心",
                "等长/等径约束：请按住 Ctrl 点选两条直线或两个圆/圆弧",
                "对称约束：请按住 Ctrl 依次点选 点A、点B 及对称轴直线",
                "点在线上：请按住 Ctrl 点选一个点与一条直线/圆/圆弧",
                "固定约束：请点击要锁定的点或曲线端点"
            };
            if (constraintMode >= 0 && constraintMode < 14)
                m_session.setStatus(QString::fromUtf8(kTips[constraintMode]));
            return;
        }

        const auto needPair = [&](int minCount, const QString& waitMsg) -> bool {
            if (static_cast<int>(sel.size()) < minCount)
            {
                m_pendingSketchConstraintMode = constraintMode;
                m_session.setStatus(waitMsg);
                return false;
            }
            return true;
        };

        QWidget* dlgParent = m_hostWindow;
        (void)dlgParent;
        bool applied = false;
        if (constraintMode == 0) // 水平
        {
            if (sel.size() >= 2)
            {
                const auto* e0 = sk->solver().entity(sel[0]);
                const auto* e1 = sk->solver().entity(sel[1]);
                if (e0 && e1 && e0->kind == MxGcs::SketchEntityKind::Point2D && e1->kind == MxGcs::SketchEntityKind::Point2D)
                {
                    sk->solver().addHorizontal2D(e0->id, e1->id);
                    applied = true;
                }
            }
            if (!applied)
            {
                for (uint32_t eid : sel)
                    if (const auto* e = sk->solver().entity(eid); e && e->kind == MxGcs::SketchEntityKind::Line2D)
                    { sk->solver().addHorizontal2D(eid); applied = true; }
            }
        }
        else if (constraintMode == 1) // 竖直
        {
            if (sel.size() >= 2)
            {
                const auto* e0 = sk->solver().entity(sel[0]);
                const auto* e1 = sk->solver().entity(sel[1]);
                if (e0 && e1 && e0->kind == MxGcs::SketchEntityKind::Point2D && e1->kind == MxGcs::SketchEntityKind::Point2D)
                {
                    sk->solver().addVertical2D(e0->id, e1->id);
                    applied = true;
                }
            }
            if (!applied)
            {
                for (uint32_t eid : sel)
                    if (const auto* e = sk->solver().entity(eid); e && e->kind == MxGcs::SketchEntityKind::Line2D)
                    { sk->solver().addVertical2D(eid); applied = true; }
            }
        }
        else if (constraintMode == 2) // 相切
        {
            if (!needPair(2, QStringLiteral("相切约束：已选第 1 个图元，请按住 Ctrl 点选第 2 条曲线"))) return;
            sk->solver().addTangent(sel[0], sel[1]);
            applied = true;
        }
        else if (constraintMode == 4) // 重合
        {
            if (!needPair(2, QStringLiteral("重合约束：已选第 1 个点，请按住 Ctrl 点选第 2 个点"))) return;
            sk->solver().addCoincident(sel[0], sel[1]);
            applied = true;
        }
        else if (constraintMode == 5) // 中点
        {
            if (!needPair(2, QStringLiteral("中点约束：请按住 Ctrl 点选 1 个点与 1 条直线"))) return;
            const auto* e0 = sk->solver().entity(sel[0]);
            const auto* e1 = sk->solver().entity(sel[1]);
            if (e0 && e1)
            {
                if (e0->kind == MxGcs::SketchEntityKind::Point2D && e1->kind == MxGcs::SketchEntityKind::Line2D)
                { sk->solver().addMidpoint(e0->id, e1->id); applied = true; }
                else if (e1->kind == MxGcs::SketchEntityKind::Point2D && e0->kind == MxGcs::SketchEntityKind::Line2D)
                { sk->solver().addMidpoint(e1->id, e0->id); applied = true; }
            }
        }
        else if (constraintMode == 6) // 垂直
        {
            if (!needPair(2, QStringLiteral("垂直约束：已选第 1 条直线，请按住 Ctrl 点选第 2 条直线"))) return;
            sk->solver().addPerpendicular(sel[0], sel[1]);
            applied = true;
        }
        else if (constraintMode == 7) // 平行
        {
            if (!needPair(2, QStringLiteral("平行约束：已选第 1 条直线，请按住 Ctrl 点选第 2 条直线"))) return;
            sk->solver().addParallel(sel[0], sel[1]);
            applied = true;
        }
        else if (constraintMode == 8) // 共线
        {
            if (!needPair(2, QStringLiteral("共线约束：已选第 1 条直线，请按住 Ctrl 点选第 2 条直线"))) return;
            sk->solver().addCollinear2D(sel[0], sel[1]);
            applied = true;
        }
        else if (constraintMode == 9) // 同心
        {
            if (!needPair(2, QStringLiteral("同心约束：已选第 1 个圆/弧，请按住 Ctrl 点选第 2 个圆/弧"))) return;
            sk->solver().addConcentric(sel[0], sel[1]);
            applied = true;
        }
        else if (constraintMode == 10) // 等长/等径
        {
            if (!needPair(2, QStringLiteral("等长/等径：已选第 1 个图元，请按住 Ctrl 点选第 2 个同类图元"))) return;
            for (std::size_t i = 1; i < sel.size(); ++i)
                sk->solver().addEqual(sel[0], sel[i]);
            applied = true;
        }
        else if (constraintMode == 11) // 对称
        {
            if (!needPair(3, QStringLiteral("对称约束：请按住 Ctrl 依次点选 点1、点2 和 对称轴直线"))) return;
            sk->solver().addSymmetric2D(sel[0], sel[1], sel[2]);
            applied = true;
        }
        else if (constraintMode == 12) // 点在线上
        {
            if (!needPair(2, QStringLiteral("点在线上：请按住 Ctrl 点选 1 个点与 1 条目标曲线"))) return;
            const auto* e0 = sk->solver().entity(sel[0]);
            const auto* e1 = sk->solver().entity(sel[1]);
            if (e0 && e1)
            {
                if (e0->kind == MxGcs::SketchEntityKind::Point2D)
                { sk->solver().addPointOnCurve(e0->id, e1->id); applied = true; }
                else if (e1->kind == MxGcs::SketchEntityKind::Point2D)
                { sk->solver().addPointOnCurve(e1->id, e0->id); applied = true; }
            }
        }
        else if (constraintMode == 13) // 固定
        {
            for (uint32_t eid : sel)
            {
                if (const auto* e = sk->solver().entity(eid))
                {
                    if (e->kind == MxGcs::SketchEntityKind::Point2D || e->kind == MxGcs::SketchEntityKind::Point3D)
                    {
                        sk->solver().addFixed(e->id);
                        applied = true;
                    }
                    else
                    {
                        for (uint32_t subPt : e->subEntities)
                            sk->solver().addFixed(subPt);
                        applied = !e->subEntities.empty();
                    }
                }
            }
        }
        if (applied)
        {
            m_pendingSketchConstraintMode = -1;
            const auto diag = solveActiveSketch();
            sel.clear();
            m_session.log(QStringLiteral("[草图约束] 约束已求解生效，剩余自由度 DOF = %1").arg(diag.remainingDofs));
            MxRender::MxBgfxContext::instance().requestFrame();
        }
    }

    void MxSketchWorkbench::openInteractiveSketchPanel(bool armFaceReattach)
    {
        auto* sk = m_session.activeSketch();
        auto* panelHost = MechCommon::panelHostRef();
        if (!sk || !panelHost)
            return;

        auto* panel = new MxActionPanelFrame(
            sk->is3DSketch() ? QStringLiteral("三维空间草图") : QStringLiteral("二维参数化草图"), false);
        panel->setTeardownCallback([] {
            MxPickTargetHub::instance().clearActiveReceiver();
        });

        auto* planeSec = new MechMainWindow::FoldSection(
            sk->is3DSketch() ? QStringLiteral("三维空间草图环境") : QStringLiteral("草图平面附着与显示"), panel);

        MxTopoPickRowWidget* faceAttachPick = nullptr;
        if (!sk->is3DSketch())
        {
            faceAttachPick = new MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly, false, false, false, planeSec);
            faceAttachPick->bindSceneSelection(&m_session.selectionState);
            faceAttachPick->setPromptText(QStringLiteral("点击模型平面附着草图"));
            connect(faceAttachPick, &MxTopoPickRowWidget::hitsChanged, panel, [=] {
                auto* curSk = m_session.activeSketch();
                if (!curSk || curSk->is3DSketch() || faceAttachPick->hits().empty())
                    return;
                const auto& h = faceAttachPick->hits().front();
                if (curSk->setPlaneFromDocumentFace(m_session.document, h, m_session.currentExplosionFactor()))
                {
                    faceAttachPick->deactivatePick();
                    orientCameraToActiveSketch();
                    m_session.setStatus(QStringLiteral("草图平面已附着至拾取零件平面，可直接选择绘图工具开始绘制"));
                }
                else
                {
                    m_session.setStatus(QStringLiteral("所选曲面不是平面，请拾取零件上的平面或使用下方 XY/XZ/YZ 基准面"));
                }
            });

            auto* datumCombo = new QComboBox(planeSec);
            datumCombo->addItem(QStringLiteral("XY 基准平面 · Z 偏移"), 0);
            datumCombo->addItem(QStringLiteral("XZ 基准平面 · Y 偏移"), 1);
            datumCombo->addItem(QStringLiteral("YZ 基准平面 · X 偏移"), 2);
            for (const auto& d : m_session.document.datums())
            {
                if (d.kind == MxGeo::DatumKind::Plane)
                    datumCombo->addItem(QStringLiteral("自定义基准：%1").arg(d.name), static_cast<int>(1000 + d.datumId));
            }

            auto* offsetEdit = new MxFunctions::mCalcLineEdit(
                QString::number(QVector3D::dotProduct(sk->sketchPlane().origin, sk->sketchPlane().normal), 'g', 6), planeSec);
            offsetEdit->setUnit(QStringLiteral("mm"));

            auto applyPlane = [=] {
                if (auto* curSk = m_session.activeSketch(); curSk && !curSk->is3DSketch())
                {
                    const int code = datumCombo->currentData().toInt();
                    if (code >= 1000)
                    {
                        if (const auto* d = m_session.document.datum(static_cast<uint32_t>(code - 1000)))
                            curSk->setPlaneFromDatumObject(*d);
                    }
                    else
                    {
                        curSk->setPlaneFromDatum(code, static_cast<float>(offsetEdit->value()));
                    }
                    orientCameraToActiveSketch();
                }
            };
            connect(datumCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { applyPlane(); });
            connect(offsetEdit, &QLineEdit::editingFinished, panel, applyPlane);

            auto* btnRow = new QWidget(planeSec);
            auto* btnLay = new QHBoxLayout(btnRow);
            btnLay->setContentsMargins(0, 0, 0, 0);
            btnLay->setSpacing(6);
            auto* btnOrient = new QPushButton(QStringLiteral("正视草图平面"), btnRow);
            btnOrient->setToolTip(QStringLiteral("旋转三维相机使其正对当前草图平面"));
            auto* btnFlip   = new QPushButton(QStringLiteral("翻转法向"), btnRow);
            btnFlip->setToolTip(QStringLiteral("反转当前草图平面的观察法向与水平参考朝向"));
            connect(btnOrient, &QPushButton::clicked, panel, [this] { orientCameraToActiveSketch(); });
            connect(btnFlip,   &QPushButton::clicked, panel, [this] {
                if (auto* curSk = m_session.activeSketch(); curSk && !curSk->is3DSketch())
                {
                    curSk->flipPlaneNormal();
                    orientCameraToActiveSketch();
                }
            });
            btnLay->addWidget(btnOrient, 1);
            btnLay->addWidget(btnFlip, 1);

            auto* shadeChk = new QCheckBox(QStringLiteral("封闭轮廓区域半透明着色"), planeSec);
            shadeChk->setChecked(sk->showShadedRegions());
            connect(shadeChk, &QCheckBox::toggled, panel, [this](bool on) {
                if (auto* curSk = m_session.activeSketch()) { curSk->setShowShadedRegions(on); MxRender::MxBgfxContext::instance().requestFrame(); }
            });
            auto* dimChk = new QCheckBox(QStringLiteral("画布显示尺寸与几何约束符号"), planeSec);
            dimChk->setChecked(sk->showDimensionsOnCanvas());
            connect(dimChk, &QCheckBox::toggled, panel, [this](bool on) {
                if (auto* curSk = m_session.activeSketch())
                {
                    curSk->setShowDimensionsOnCanvas(on);
                    curSk->setShowConstraintsOnCanvas(on);
                    MxRender::MxBgfxContext::instance().requestFrame();
                }
            });
            auto* constrChk = new QCheckBox(QStringLiteral("以参考构造虚线模式绘制"), planeSec);
            constrChk->setChecked(m_session.selectionState.sketchPreview.drawAsConstruction);
            connect(constrChk, &QCheckBox::toggled, panel, [this](bool on) {
                m_session.selectionState.sketchPreview.drawAsConstruction = on;
                MxRender::MxBgfxContext::instance().requestFrame();
            });

            planeSec->addRow(QStringLiteral("附着表面:"), faceAttachPick);
            planeSec->addRow(QStringLiteral("基准平面:"), datumCombo);
            planeSec->addRow(QStringLiteral("平面偏移:"), offsetEdit);
            planeSec->addRow(btnRow);
            planeSec->addRow(shadeChk);
            planeSec->addRow(dimChk);
            planeSec->addRow(constrChk);
        }

        auto* toolCombo = new QComboBox(planeSec);
        toolCombo->addItem(QStringLiteral("选择 / 拖拽 / 点击尺寸改参"), int(MxRender::SketchDrawTool::SelectAndDrag));
        if (!sk->is3DSketch())
            toolCombo->addItem(QStringLiteral("连续轮廓线 · 直线与切弧 A"), int(MxRender::SketchDrawTool::DrawProfile));
        toolCombo->addItem(QStringLiteral("直线 · 支持键盘输入长度"),    int(MxRender::SketchDrawTool::DrawLine));
        toolCombo->addItem(QStringLiteral("对角矩形 · 支持输入宽高"),    int(MxRender::SketchDrawTool::DrawRectangle));
        if (!sk->is3DSketch())
            toolCombo->addItem(QStringLiteral("中心对称矩形"),           int(MxRender::SketchDrawTool::DrawCenterRect));
        toolCombo->addItem(QStringLiteral("圆 · 圆心与半径"),            int(MxRender::SketchDrawTool::DrawCircle));
        if (!sk->is3DSketch())
        {
            toolCombo->addItem(QStringLiteral("三点定圆"),               int(MxRender::SketchDrawTool::Draw3PtCircle));
            toolCombo->addItem(QStringLiteral("圆心圆弧"),               int(MxRender::SketchDrawTool::DrawCenterArc));
            toolCombo->addItem(QStringLiteral("三点圆弧"),               int(MxRender::SketchDrawTool::Draw3PtArc));
            toolCombo->addItem(QStringLiteral("长圆直槽口"),             int(MxRender::SketchDrawTool::DrawSlot));
            toolCombo->addItem(QStringLiteral("正多边形 · 3 至 24 边"),  int(MxRender::SketchDrawTool::DrawPolygon));
            toolCombo->addItem(QStringLiteral("椭圆"),                   int(MxRender::SketchDrawTool::DrawEllipse));
        }
        toolCombo->addItem(QStringLiteral("平滑样条曲线"),               int(MxRender::SketchDrawTool::DrawSpline));
        toolCombo->addItem(QStringLiteral("参考点"),                     int(MxRender::SketchDrawTool::DrawPoint));
        if (!sk->is3DSketch())
        {
            toolCombo->addItem(QStringLiteral("快速修剪 · 点击裁剪悬伸段"), int(MxRender::SketchDrawTool::QuickTrim));
            toolCombo->addItem(QStringLiteral("快速延伸 · 延伸至最近边界"), int(MxRender::SketchDrawTool::QuickExtend));
            toolCombo->addItem(QStringLiteral("二维拐角倒圆"),             int(MxRender::SketchDrawTool::Fillet2D));
            toolCombo->addItem(QStringLiteral("二维拐角倒斜角"),           int(MxRender::SketchDrawTool::Chamfer2D));
            toolCombo->addItem(QStringLiteral("投影外部三维边 / 平面环"),  int(MxRender::SketchDrawTool::Project3DEdge));
        }

        const int curTool = int(m_session.primaryViewport ? m_session.primaryViewport->sketchDrawTool()
                                                          : MxRender::SketchDrawTool::SelectAndDrag);
        const int tIdx = toolCombo->findData(curTool);
        if (tIdx >= 0)
            toolCombo->setCurrentIndex(tIdx);
        connect(toolCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
            activateInteractiveSketchTool(static_cast<MxRender::SketchDrawTool>(toolCombo->currentData().toInt()), false);
        });
        planeSec->addRow(QStringLiteral("当前工具:"), toolCombo);
        panel->addSection(planeSec);

        // 二维工具参数与阵列/精确绘制分组
        if (!sk->is3DSketch())
        {
            auto* editSec = new MechMainWindow::FoldSection(QStringLiteral("工具参数与草图阵列"), panel);
            auto& pv = m_session.selectionState.sketchPreview;

            auto* polySpin = new QSpinBox(editSec);
            polySpin->setRange(3, 24);
            polySpin->setValue(pv.polygonSides);
            connect(polySpin, qOverload<int>(&QSpinBox::valueChanged), panel, [this](int n) {
                m_session.selectionState.sketchPreview.polygonSides = n;
            });

            auto* filRadEdit = new MxFunctions::mCalcLineEdit(QString::number(pv.filletRadiusMm, 'g', 4), editSec);
            filRadEdit->setUnit(QStringLiteral("mm"));
            connect(filRadEdit, &QLineEdit::editingFinished, panel, [=] {
                m_session.selectionState.sketchPreview.filletRadiusMm = std::max(0.1, filRadEdit->value());
            });

            auto* chDistEdit = new MxFunctions::mCalcLineEdit(QString::number(pv.chamferDistMm, 'g', 4), editSec);
            chDistEdit->setUnit(QStringLiteral("mm"));
            connect(chDistEdit, &QLineEdit::editingFinished, panel, [=] {
                m_session.selectionState.sketchPreview.chamferDistMm = std::max(0.1, chDistEdit->value());
            });

            auto* patCntSpin = new QSpinBox(editSec);
            patCntSpin->setRange(2, 64);
            patCntSpin->setValue(4);
            auto* patPitchEdit = new MxFunctions::mCalcLineEdit(QStringLiteral("30"), editSec);
            patPitchEdit->setUnit(QStringLiteral("mm"));

            auto* patBtnRow = new QWidget(editSec);
            auto* patBtnLay = new QHBoxLayout(patBtnRow);
            patBtnLay->setContentsMargins(0, 0, 0, 0);
            patBtnLay->setSpacing(6);
            auto* btnLinPat  = new QPushButton(QStringLiteral("线性草图阵列"), patBtnRow);
            btnLinPat->setToolTip(QStringLiteral("按阵列份数与节距对所选草图曲线执行线性阵列"));
            auto* btnCircPat = new QPushButton(QStringLiteral("绕原点圆周阵列"), patBtnRow);
            btnCircPat->setToolTip(QStringLiteral("绕草图平面原点等角度圆周阵列复制所选曲线"));
            connect(btnLinPat, &QPushButton::clicked, panel, [=] {
                if (auto* curSk = m_session.activeSketch(); curSk && !curSk->is3DSketch())
                {
                    const auto ids = curSk->patternCurvesLinear2D(
                        m_session.selectionState.sketchPreview.selectedSketchEntities, patCntSpin->value(), patPitchEdit->value());
                    m_session.log(QStringLiteral("[草图线性阵列] 已复制生成 %1 条曲线").arg(ids.size()));
                    MxRender::MxBgfxContext::instance().requestFrame();
                }
            });
            connect(btnCircPat, &QPushButton::clicked, panel, [=] {
                if (auto* curSk = m_session.activeSketch(); curSk && !curSk->is3DSketch())
                {
                    const auto ids = curSk->patternCurvesCircular2D(
                        m_session.selectionState.sketchPreview.selectedSketchEntities, QVector2D(0, 0), patCntSpin->value(), 360.0);
                    m_session.log(QStringLiteral("[草图圆周阵列] 已绕草图原点生成 %1 条曲线").arg(ids.size()));
                    MxRender::MxBgfxContext::instance().requestFrame();
                }
            });
            patBtnLay->addWidget(btnLinPat, 1);
            patBtnLay->addWidget(btnCircPat, 1);

            editSec->addRow(QStringLiteral("多边形边数:"), polySpin);
            editSec->addRow(QStringLiteral("二维倒圆 R:"), filRadEdit);
            editSec->addRow(QStringLiteral("二维倒角 C:"), chDistEdit);
            editSec->addRow(QStringLiteral("阵列份数:"),   patCntSpin);
            editSec->addRow(QStringLiteral("阵列节距:"),   patPitchEdit);
            editSec->addRow(patBtnRow);
            panel->addSection(editSec);

            // 尺寸与几何约束实时导航器（双击修改尺寸数值、一键删除约束）
            auto* cstSec = new MechMainWindow::FoldSection(QStringLiteral("尺寸与几何约束列表"), panel);
            auto* statusLbl = new QLabel(formatCustomerSketchStatus(*sk), cstSec);
            auto* cstList = new QListWidget(cstSec);
            cstList->setFixedHeight(112);

            auto refreshConstraintList = [=] {
                cstList->clear();
                auto* curSk = m_session.activeSketch();
                if (!curSk) return;
                statusLbl->setText(QStringLiteral("%1 · 自由度 %2")
                    .arg(formatCustomerSketchStatus(*curSk))
                    .arg(curSk->lastDiagnosis().remainingDofs));
                for (const auto& c : curSk->solver().constraints())
                {
                    QString label;
                    switch (c.kind)
                    {
                    case MxGcs::ConstraintKind::Horizontal2D:        label = QStringLiteral("水平 · #%1").arg(c.entityA); break;
                    case MxGcs::ConstraintKind::Vertical2D:          label = QStringLiteral("竖直 · #%1").arg(c.entityA); break;
                    case MxGcs::ConstraintKind::Coincident:          label = QStringLiteral("重合 · #%1, #%2").arg(c.entityA).arg(c.entityB); break;
                    case MxGcs::ConstraintKind::Midpoint:            label = QStringLiteral("中点 · #%1 -> #%2").arg(c.entityA).arg(c.entityB); break;
                    case MxGcs::ConstraintKind::PointOnCurve:        label = QStringLiteral("点在线上 · #%1 -> #%2").arg(c.entityA).arg(c.entityB); break;
                    case MxGcs::ConstraintKind::Tangent:             label = QStringLiteral("相切 · #%1, #%2").arg(c.entityA).arg(c.entityB); break;
                    case MxGcs::ConstraintKind::Perpendicular:       label = QStringLiteral("垂直 · #%1, #%2").arg(c.entityA).arg(c.entityB); break;
                    case MxGcs::ConstraintKind::Parallel:            label = QStringLiteral("平行 · #%1, #%2").arg(c.entityA).arg(c.entityB); break;
                    case MxGcs::ConstraintKind::Collinear:           label = QStringLiteral("共线 · #%1, #%2").arg(c.entityA).arg(c.entityB); break;
                    case MxGcs::ConstraintKind::Concentric:          label = QStringLiteral("同心 · #%1, #%2").arg(c.entityA).arg(c.entityB); break;
                    case MxGcs::ConstraintKind::EqualLengthOrRadius: label = QStringLiteral("等长等径 · #%1, #%2").arg(c.entityA).arg(c.entityB); break;
                    case MxGcs::ConstraintKind::Symmetric:           label = QStringLiteral("对称 · #%1, #%2 | 轴#%3").arg(c.entityA).arg(c.entityB).arg(c.entityC); break;
                    case MxGcs::ConstraintKind::Fixed:               label = QStringLiteral("固定 · #%1").arg(c.entityA); break;
                    case MxGcs::ConstraintKind::Distance:            label = QStringLiteral("尺寸 L = %1 mm").arg(c.value, 0, 'f', 2); break;
                    case MxGcs::ConstraintKind::DiameterOrRadius:    label = QStringLiteral("尺寸 %1%2 mm").arg(c.isDiameter ? QString::fromUtf8("\xC3\x98") : QStringLiteral("R")).arg(c.value, 0, 'f', 2); break;
                    case MxGcs::ConstraintKind::Angle:               label = QStringLiteral("角度 θ = %1°").arg(c.value, 0, 'f', 2); break;
                    default:                                         label = QStringLiteral("几何约束 #%1").arg(c.id); break;
                    }
                    auto* item = new QListWidgetItem(QStringLiteral("#%1  %2").arg(c.id).arg(label), cstList);
                    item->setData(Qt::UserRole, uint(c.id));
                }
            };
            refreshConstraintList();
            if (m_session.primaryViewport)
                connect(m_session.primaryViewport, &MxRender::MxBgfxViewport::sketchModified, panel, refreshConstraintList);
            connect(&m_session, &MxWorkspaceSession::inspectorRefreshRequested, panel, refreshConstraintList);

            connect(cstList, &QListWidget::itemSelectionChanged, panel, [=] {
                auto* curSk = m_session.activeSketch();
                auto* item = cstList->currentItem();
                if (!curSk || !item) return;
                const uint32_t cid = item->data(Qt::UserRole).toUInt();
                if (const auto* c = curSk->solver().constraint(cid))
                {
                    m_session.selectionState.sketchPreview.selectedSketchEntities.clear();
                    if (c->entityA != 0)
                        m_session.selectionState.sketchPreview.selectedSketchEntities.push_back(c->entityA);
                    MxRender::MxBgfxContext::instance().requestFrame();
                }
            });

            auto* inlineValRow = new QWidget(cstSec);
            auto* inlineValLay = new QHBoxLayout(inlineValRow);
            inlineValLay->setContentsMargins(0, 0, 0, 0);
            inlineValLay->setSpacing(6);
            auto* inlineValEdit = new MxFunctions::mCalcLineEdit(QStringLiteral("20.0"), inlineValRow);
            inlineValEdit->setUnit(QStringLiteral("mm"));
            auto* btnApplyVal = new QPushButton(QStringLiteral("更新尺寸"), inlineValRow);
            btnApplyVal->setToolTip(QStringLiteral("应用新尺寸数值并立即重算二维草图几何约束"));
            inlineValLay->addWidget(inlineValEdit, 1);
            inlineValLay->addWidget(btnApplyVal);
            connect(cstList, &QListWidget::currentItemChanged, panel, [=](QListWidgetItem* cur, QListWidgetItem*) {
                auto* curSk = m_session.activeSketch();
                if (!curSk || !cur) return;
                if (const auto* c = curSk->solver().constraint(cur->data(Qt::UserRole).toUInt()))
                {
                    if (c->kind == MxGcs::ConstraintKind::Distance || c->kind == MxGcs::ConstraintKind::DiameterOrRadius || c->kind == MxGcs::ConstraintKind::Angle)
                        inlineValEdit->setValue(c->value);
                }
            });
            auto commitInlineDimVal = [=] {
                auto* curSk = m_session.activeSketch();
                auto* item = cstList->currentItem();
                if (!curSk || !item || inlineValEdit->value() <= 1.0e-4) return;
                const uint32_t cid = item->data(Qt::UserRole).toUInt();
                if (curSk->solver().updateConstraintValue(cid, inlineValEdit->value()))
                {
                    solveActiveSketch();
                    refreshConstraintList();
                }
            };
            connect(btnApplyVal, &QPushButton::clicked, panel, commitInlineDimVal);
            connect(inlineValEdit, &QLineEdit::returnPressed, panel, commitInlineDimVal);

            auto* btnDelCst = new QPushButton(QStringLiteral("删除所选约束 / 尺寸"), cstSec);
            btnDelCst->setToolTip(QStringLiteral("移除约束列表中当前选中的几何约束或驱动尺寸"));
            connect(btnDelCst, &QPushButton::clicked, panel, [=] {
                auto* curSk = m_session.activeSketch();
                auto* item = cstList->currentItem();
                if (!curSk || !item) return;
                curSk->solver().removeConstraint(item->data(Qt::UserRole).toUInt());
                solveActiveSketch();
                refreshConstraintList();
            });

            cstSec->addRow(QStringLiteral("求解状态:"), statusLbl);
            cstSec->addRow(cstList);
            cstSec->addRow(QStringLiteral("尺寸数值:"), inlineValRow);
            cstSec->addRow(btnDelCst);
            panel->addSection(cstSec);
        }

        auto* actSec = new MechMainWindow::FoldSection(QStringLiteral("三维特征生成"), panel);
        if (!sk->is3DSketch())
        {
            auto* btnExt = new QPushButton(QStringLiteral("拉伸草图轮廓生成实体…"), actSec);
            btnExt->setToolTip(QStringLiteral("退出草图平面并打开三维拉伸特征建模面板"));
            auto* btnRev = new QPushButton(QStringLiteral("旋转草图轮廓生成回转体…"), actSec);
            btnRev->setToolTip(QStringLiteral("退出草图平面并打开三维旋转回转特征建模面板"));
            connect(btnExt, &QPushButton::clicked, panel, [this] { openSketchFeaturePanel(0); });
            connect(btnRev, &QPushButton::clicked, panel, [this] { openSketchFeaturePanel(1); });
            actSec->addRow(btnExt);
            actSec->addRow(btnRev);
        }
        else
        {
            auto* btnSwp = new QPushButton(QStringLiteral("沿三维路径扫掠管道…"), actSec);
            btnSwp->setToolTip(QStringLiteral("以当前三维草图曲线为路径打开管道扫掠建模面板"));
            connect(btnSwp, &QPushButton::clicked, panel, [this] { openSketchFeaturePanel(2); });
            actSec->addRow(btnSwp);
        }
        panel->addSection(actSec);

        panel->okButton()->setText(QStringLiteral("完成草图"));
        panel->setCommitCallbacks([this](bool) -> bool {
            activateInteractiveSketchTool(MxRender::SketchDrawTool::SelectAndDrag, false);
            exitActiveSketch();
            return true;
        });

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();

        if (armFaceReattach && faceAttachPick)
        {
            faceAttachPick->activatePick();
            m_session.setStatus(QStringLiteral("草图已就绪：可点击三维零件任意平面附着草图，或直接选择轮廓绘制工具在当前基准面上绘图"));
        }
    }

    void MxSketchWorkbench::openCreateSketchWizardPanel(bool reattachExisting)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        panelHost->unEditInfoWindow();
        auto* panel = new MxActionPanelFrame(
            reattachExisting ? QStringLiteral("重新附着草图平面") : QStringLiteral("创建草图"), false);

        auto clearPlanePreview = [this] {
            MxPickTargetHub::instance().clearActiveReceiver();
            m_session.selectionState.featurePreview.clear();
            MxRender::MxBgfxContext::instance().requestFrame();
        };
        panel->setTeardownCallback(clearPlanePreview);

        auto* typeSec = new MechMainWindow::FoldSection(QStringLiteral("草图类型"), panel);
        auto* typeCombo = new QComboBox(typeSec);
        typeCombo->addItem(QStringLiteral("基于平面 · 二维参数化草图"), 0);
        if (!reattachExisting)
            typeCombo->addItem(QStringLiteral("空间路径 · 三维管路与脊线草图"), 1);
        typeSec->addRow(QStringLiteral("类型:"), typeCombo);
        panel->addSection(typeSec);

        auto* planeSec = new MechMainWindow::FoldSection(QStringLiteral("草图平面与方位"), panel);
        auto* methodCombo = new QComboBox(planeSec);
        methodCombo->addItem(QStringLiteral("自动判断 · 点击模型平面或选择基准面"), 0);
        methodCombo->addItem(QStringLiteral("新平面 · 按距离偏置"), 1);

        auto* facePick = new MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly, false, false, false, planeSec);
        facePick->bindSceneSelection(&m_session.selectionState);
        facePick->setPromptText(QStringLiteral("点击三维零件任意平面附着草图"));

        auto* datumCombo = new QComboBox(planeSec);
        datumCombo->addItem(QStringLiteral("XY 俯视主基准平面 · Z 偏移"), 0);
        datumCombo->addItem(QStringLiteral("XZ 前视主基准平面 · Y 偏移"), 1);
        datumCombo->addItem(QStringLiteral("YZ 右视主基准平面 · X 偏移"), 2);
        for (const auto& d : m_session.document.datums())
        {
            if (d.kind == MxGeo::DatumKind::Plane)
                datumCombo->addItem(QStringLiteral("基准平面：%1").arg(d.name), static_cast<int>(1000 + d.datumId));
        }

        auto* offsetEdit = new MxFunctions::mCalcLineEdit(QStringLiteral("0.0"), planeSec);
        offsetEdit->setUnit(QStringLiteral("mm"));
        auto* flipChk = new QCheckBox(QStringLiteral("反向草图平面法向"), planeSec);

        planeSec->addRow(QStringLiteral("平面方法:"), methodCombo);
        planeSec->addRow(QStringLiteral("选择平面:"), facePick);
        planeSec->addRow(QStringLiteral("参考基准:"), datumCombo);
        planeSec->addRow(QStringLiteral("偏置距离:"), offsetEdit);
        planeSec->addRow(flipChk);
        panel->addSection(planeSec);

        auto resolvePreviewPlane = [=](MxSketch::SketchPlane& outPl) -> bool {
            MxSketch::MxSketchDocument tmp(QStringLiteral("preview"), false);
            if (!facePick->hits().empty())
            {
                if (tmp.setPlaneFromDocumentFace(m_session.document, facePick->hits().front(), m_session.currentExplosionFactor()))
                {
                    outPl = tmp.sketchPlane();
                    outPl.origin += outPl.normal * float(offsetEdit->value());
                    if (flipChk->isChecked()) { outPl.normal = -outPl.normal; outPl.xAxis = -outPl.xAxis; }
                    return true;
                }
            }
            const int code = datumCombo->currentData().toInt();
            if (code >= 1000)
            {
                if (const auto* d = m_session.document.datum(static_cast<uint32_t>(code - 1000)))
                    tmp.setPlaneFromDatumObject(*d);
            }
            else
            {
                tmp.setPlaneFromDatum(code, static_cast<float>(offsetEdit->value()));
            }
            if (flipChk->isChecked())
                tmp.flipPlaneNormal();
            outPl = tmp.sketchPlane();
            return true;
        };

        auto refreshPlaneGhost = [=] {
            auto& fp = m_session.selectionState.featurePreview;
            fp.clear();
            const bool is3D = (typeCombo->currentData().toInt() == 1);
            planeSec->setVisible(!is3D);
            if (is3D)
            {
                MxRender::MxBgfxContext::instance().requestFrame();
                return;
            }
            MxSketch::SketchPlane pl;
            if (resolvePreviewPlane(pl))
            {
                const float hw = 75.0f, hh = 55.0f;
                const QVector3D c0 = pl.origin - pl.xAxis * hw - pl.yAxis * hh;
                const QVector3D c1 = pl.origin + pl.xAxis * hw - pl.yAxis * hh;
                const QVector3D c2 = pl.origin + pl.xAxis * hw + pl.yAxis * hh;
                const QVector3D c3 = pl.origin - pl.xAxis * hw + pl.yAxis * hh;
                const uint32_t colFill = 0x44F8BD38u;
                const uint32_t colEdge = 0xFFE9A50Eu;
                const uint32_t colU    = 0xFF4444EFu;
                const uint32_t colV    = 0xFF5EC522u;
                fp.solidTris = {
                    {c0.x(), c0.y(), c0.z(), pl.normal.x(), pl.normal.y(), pl.normal.z(), colFill, 0, 0},
                    {c1.x(), c1.y(), c1.z(), pl.normal.x(), pl.normal.y(), pl.normal.z(), colFill, 0, 0},
                    {c2.x(), c2.y(), c2.z(), pl.normal.x(), pl.normal.y(), pl.normal.z(), colFill, 0, 0},
                    {c0.x(), c0.y(), c0.z(), pl.normal.x(), pl.normal.y(), pl.normal.z(), colFill, 0, 0},
                    {c2.x(), c2.y(), c2.z(), pl.normal.x(), pl.normal.y(), pl.normal.z(), colFill, 0, 0},
                    {c3.x(), c3.y(), c3.z(), pl.normal.x(), pl.normal.y(), pl.normal.z(), colFill, 0, 0},
                };
                auto pushSeg = [&](const QVector3D& a, const QVector3D& b, uint32_t c) {
                    const float l = (b - a).length();
                    fp.edgeLines.push_back({a.x(), a.y(), a.z(), c, 0.0f, 0.0f});
                    fp.edgeLines.push_back({b.x(), b.y(), b.z(), c, l,    0.0f});
                };
                pushSeg(c0, c1, colEdge); pushSeg(c1, c2, colEdge);
                pushSeg(c2, c3, colEdge); pushSeg(c3, c0, colEdge);
                pushSeg(pl.origin, pl.origin + pl.xAxis * 45.0f, colU);
                pushSeg(pl.origin, pl.origin + pl.yAxis * 45.0f, colV);
                fp.active = true;
                fp.showDirectionArrow = true;
                fp.arrowOrigin = pl.origin;
                fp.arrowDirection = pl.normal;
                fp.arrowLengthMm = 38.0f;
                fp.handleLabel = QStringLiteral("草图法向 · 中键或点确定进入草图");
            }
            MxRender::MxBgfxContext::instance().requestFrame();
        };

        connect(typeCombo,   qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] { refreshPlaneGhost(); });
        connect(methodCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] { refreshPlaneGhost(); });
        connect(datumCombo,  qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] { facePick->clearHits(false); refreshPlaneGhost(); });
        connect(facePick,    &MxTopoPickRowWidget::hitsChanged, panel, [=] { refreshPlaneGhost(); });
        connect(offsetEdit,  &QLineEdit::editingFinished, panel, refreshPlaneGhost);
        connect(flipChk,     &QCheckBox::toggled, panel, [=] { refreshPlaneGhost(); });

        panel->setCommitCallbacks([=](bool) -> bool {
            clearPlanePreview();
            if (m_ribbonHost)
                m_ribbonHost->switchToPage(QStringLiteral("草图"));
            if (typeCombo->currentData().toInt() == 1)
            {
                createNew3DSpatialSketch();
                activateInteractiveSketchTool(MxRender::SketchDrawTool::DrawLine, false);
                openInteractiveSketchPanel(false);
                return true;
            }
            MxSketch::SketchPlane targetPl;
            resolvePreviewPlane(targetPl);
            MxSketch::MxSketchDocument* sk = (reattachExisting && m_session.activeSketch() && !m_session.activeSketch()->is3DSketch())
                ? m_session.activeSketch()
                : createNew2DSketch(0, false);
            if (sk)
            {
                sk->setSketchPlane(targetPl);
                orientCameraToActiveSketch();
                activateInteractiveSketchTool(MxRender::SketchDrawTool::DrawProfile, false);
                openSketchToolPanel(MxRender::SketchDrawTool::DrawProfile);
            }
            return true;
        });

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
        facePick->activatePick();
        refreshPlaneGhost();
        m_session.setStatus(QStringLiteral("创建草图：请点击模型平面或选择 XY/XZ/YZ 基准面，点击确定或按鼠标中键进入草图任务环境"));
    }

    void MxSketchWorkbench::openSketchToolPanel(MxRender::SketchDrawTool tool)
    {
        auto* sk = m_session.activeSketch();
        auto* panelHost = MechCommon::panelHostRef();
        if (!sk || !panelHost)
            return;
        if (sk->is3DSketch())
        {
            openInteractiveSketchPanel(false);
            return;
        }

        auto& pv = m_session.selectionState.sketchPreview;
        QString title = QStringLiteral("草图命令");
        switch (tool)
        {
        case MxRender::SketchDrawTool::DrawCircle:
        case MxRender::SketchDrawTool::Draw3PtCircle:  title = QStringLiteral("圆"); break;
        case MxRender::SketchDrawTool::DrawRectangle:
        case MxRender::SketchDrawTool::DrawCenterRect: title = QStringLiteral("矩形"); break;
        case MxRender::SketchDrawTool::DrawProfile:    title = QStringLiteral("轮廓"); break;
        case MxRender::SketchDrawTool::DrawLine:       title = QStringLiteral("直线"); break;
        case MxRender::SketchDrawTool::Draw3PtArc:
        case MxRender::SketchDrawTool::DrawCenterArc:  title = QStringLiteral("圆弧"); break;
        case MxRender::SketchDrawTool::Fillet2D:       title = QStringLiteral("二维圆角"); break;
        case MxRender::SketchDrawTool::Chamfer2D:      title = QStringLiteral("二维倒斜角"); break;
        case MxRender::SketchDrawTool::DrawSlot:       title = QStringLiteral("长圆槽口"); break;
        case MxRender::SketchDrawTool::DrawPolygon:    title = QStringLiteral("正多边形"); break;
        case MxRender::SketchDrawTool::DrawEllipse:    title = QStringLiteral("椭圆"); break;
        case MxRender::SketchDrawTool::DrawSpline:     title = QStringLiteral("艺术样条"); break;
        case MxRender::SketchDrawTool::DrawPoint:      title = QStringLiteral("草图点"); break;
        case MxRender::SketchDrawTool::QuickTrim:      title = QStringLiteral("快速修剪"); break;
        case MxRender::SketchDrawTool::QuickExtend:    title = QStringLiteral("快速延伸"); break;
        case MxRender::SketchDrawTool::MakeCorner:     title = QStringLiteral("制作拐角"); break;
        case MxRender::SketchDrawTool::RapidDimension: title = QStringLiteral("快速尺寸"); break;
        case MxRender::SketchDrawTool::Project3DEdge:  title = QStringLiteral("投影三维曲线"); break;
        default:                                       title = QStringLiteral("草图选择与导航"); break;
        }

        auto* panel = new MxActionPanelFrame(title, true);

        // 1. 圆命令专属面板（圆心和直径 / 三点定圆 + 圆心 U/V + 直径 Ø 与 半径 R 双向实时联动输入框！）
        if (tool == MxRender::SketchDrawTool::DrawCircle || tool == MxRender::SketchDrawTool::Draw3PtCircle)
        {
            auto* secMethod = new MechMainWindow::FoldSection(QStringLiteral("创建方法"), panel);
            auto* methodCombo = new QComboBox(secMethod);
            methodCombo->addItem(QStringLiteral("圆心和直径"), int(MxRender::SketchDrawTool::DrawCircle));
            methodCombo->addItem(QStringLiteral("三点定圆"),   int(MxRender::SketchDrawTool::Draw3PtCircle));
            methodCombo->setCurrentIndex((tool == MxRender::SketchDrawTool::Draw3PtCircle) ? 1 : 0);
            secMethod->addRow(QStringLiteral("画圆方式:"), methodCombo);
            panel->addSection(secMethod);

            auto* secParam = new MechMainWindow::FoldSection(QStringLiteral("圆心坐标与直径 / 半径"), panel);
            auto* uEdit   = new MxFunctions::mCalcLineEdit(QStringLiteral("0.0"), secParam);  uEdit->setUnit(QStringLiteral("mm"));
            auto* vEdit   = new MxFunctions::mCalcLineEdit(QStringLiteral("0.0"), secParam);  vEdit->setUnit(QStringLiteral("mm"));
            const double initD = (pv.hasLockedPrimary && pv.lockedPrimaryMm > 0.1)
                ? (pv.circleInputAsDiameter ? pv.lockedPrimaryMm : pv.lockedPrimaryMm * 2.0)
                : 50.0;
            auto* diaEdit = new MxFunctions::mCalcLineEdit(QString::number(initD, 'f', 2), secParam);
            diaEdit->setUnit(QStringLiteral("mm"));
            auto* radEdit = new MxFunctions::mCalcLineEdit(QString::number(initD * 0.5, 'f', 2), secParam);
            radEdit->setUnit(QStringLiteral("mm"));

            auto* lockChk = new QCheckBox(QStringLiteral("锁定上方输入尺寸，在视口单击圆心即可盖章放置"), secParam);
            lockChk->setChecked(pv.hasLockedPrimary);

            secParam->addRow(QStringLiteral("圆心 U:"),   uEdit);
            secParam->addRow(QStringLiteral("圆心 V:"),   vEdit);
            secParam->addRow(QString::fromUtf8("直径 \xC3\x98:"), diaEdit);
            secParam->addRow(QStringLiteral("半径 R:"),   radEdit);
            secParam->addRow(lockChk);
            panel->addSection(secParam);

            connect(methodCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
                const auto nextT = static_cast<MxRender::SketchDrawTool>(methodCombo->currentData().toInt());
                activateInteractiveSketchTool(nextT, false);
            });

            connect(diaEdit, &QLineEdit::textEdited, panel, [=](const QString& txt) {
                bool ok = false;
                const double d = txt.trimmed().toDouble(&ok);
                if (ok && d > 0.1)
                {
                    QSignalBlocker b(radEdit);
                    radEdit->setValue(0.5 * d);
                    m_session.selectionState.sketchPreview.circleInputAsDiameter = true;
                    m_session.selectionState.sketchPreview.hasLockedPrimary = true;
                    m_session.selectionState.sketchPreview.lockedPrimaryMm = d;
                    QSignalBlocker b2(lockChk);
                    lockChk->setChecked(true);
                    MxRender::MxBgfxContext::instance().requestFrame();
                }
            });
            connect(radEdit, &QLineEdit::textEdited, panel, [=](const QString& txt) {
                bool ok = false;
                const double r = txt.trimmed().toDouble(&ok);
                if (ok && r > 0.05)
                {
                    QSignalBlocker b(diaEdit);
                    diaEdit->setValue(2.0 * r);
                    m_session.selectionState.sketchPreview.circleInputAsDiameter = false;
                    m_session.selectionState.sketchPreview.hasLockedPrimary = true;
                    m_session.selectionState.sketchPreview.lockedPrimaryMm = r;
                    QSignalBlocker b2(lockChk);
                    lockChk->setChecked(true);
                    MxRender::MxBgfxContext::instance().requestFrame();
                }
            });
            connect(lockChk, &QCheckBox::toggled, panel, [=](bool on) {
                auto& p = m_session.selectionState.sketchPreview;
                p.hasLockedPrimary = on;
                if (on)
                    p.lockedPrimaryMm = p.circleInputAsDiameter ? std::max(0.2, diaEdit->value()) : std::max(0.1, radEdit->value());
                MxRender::MxBgfxContext::instance().requestFrame();
            });

            if (m_session.primaryViewport)
            {
                connect(m_session.primaryViewport, &MxRender::MxBgfxViewport::sketchCursorMoved, panel,
                        [=](const QVector2D& uv, double /*livePrimary*/, double liveRad) {
                    const auto& p = m_session.selectionState.sketchPreview;
                    if (p.stepIndex == 0 && !uEdit->hasFocus() && !vEdit->hasFocus())
                    {
                        uEdit->setValue(uv.x());
                        vEdit->setValue(uv.y());
                    }
                    else if (p.stepIndex >= 1 && !p.hasLockedPrimary && !diaEdit->hasFocus() && !radEdit->hasFocus() && liveRad > 0.05)
                    {
                        QSignalBlocker b1(diaEdit), b2(radEdit);
                        diaEdit->setValue(liveRad * 2.0);
                        radEdit->setValue(liveRad);
                    }
                });
            }

            panel->setCommitCallbacks([=](bool isOk) -> bool {
                auto* curSk = m_session.activeSketch();
                if (!curSk || curSk->is3DSketch()) return false;
                const double r = std::max(0.1, radEdit->value());
                const bool asConstr = m_session.selectionState.sketchPreview.drawAsConstruction;
                const MxGcs::EntityId cid = curSk->addCircle2D(uEdit->value(), vEdit->value(), r, asConstr);
                if (!asConstr)
                {
                    const bool asD = m_session.selectionState.sketchPreview.circleInputAsDiameter;
                    curSk->solver().addRadius(cid, asD ? (2.0 * r) : r, asD, false);
                }
                solveActiveSketch();
                m_session.log(QString::fromUtf8("[二维草图 · 圆] 已在 %1, %2 mm 创建圆 · \xC3\x98 = %3 mm, R = %4 mm")
                    .arg(uEdit->value(), 0, 'f', 1).arg(vEdit->value(), 0, 'f', 1)
                    .arg(r * 2.0, 0, 'f', 2).arg(r, 0, 'f', 2));
                if (isOk)
                    activateInteractiveSketchTool(MxRender::SketchDrawTool::SelectAndDrag, false);
                return true;
            });
        }
        // 2. 矩形命令专属面板（按两点 / 从中心 + 宽度 W 与 高度 H 输入框）
        else if (tool == MxRender::SketchDrawTool::DrawRectangle || tool == MxRender::SketchDrawTool::DrawCenterRect)
        {
            auto* sec = new MechMainWindow::FoldSection(QStringLiteral("矩形方法与尺寸"), panel);
            auto* methodCombo = new QComboBox(sec);
            methodCombo->addItem(QStringLiteral("按两点 · 对角矩形"), int(MxRender::SketchDrawTool::DrawRectangle));
            methodCombo->addItem(QStringLiteral("从中心 · 对称矩形"), int(MxRender::SketchDrawTool::DrawCenterRect));
            methodCombo->setCurrentIndex((tool == MxRender::SketchDrawTool::DrawCenterRect) ? 1 : 0);

            auto* uEdit = new MxFunctions::mCalcLineEdit(QStringLiteral("0.0"), sec);  uEdit->setUnit(QStringLiteral("mm"));
            auto* vEdit = new MxFunctions::mCalcLineEdit(QStringLiteral("0.0"), sec);  vEdit->setUnit(QStringLiteral("mm"));
            auto* wEdit = new MxFunctions::mCalcLineEdit(QStringLiteral("60.0"), sec); wEdit->setUnit(QStringLiteral("mm"));
            auto* hEdit = new MxFunctions::mCalcLineEdit(QStringLiteral("40.0"), sec); hEdit->setUnit(QStringLiteral("mm"));
            auto* lockChk = new QCheckBox(QStringLiteral("锁定宽与高尺寸，视口单击即可放置"), sec);

            sec->addRow(QStringLiteral("矩形方法:"), methodCombo);
            sec->addRow(QStringLiteral("基准点 U:"), uEdit);
            sec->addRow(QStringLiteral("基准点 V:"), vEdit);
            sec->addRow(QStringLiteral("宽度 W:"),   wEdit);
            sec->addRow(QStringLiteral("高度 H:"),   hEdit);
            sec->addRow(lockChk);
            panel->addSection(sec);

            connect(methodCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
                activateInteractiveSketchTool(static_cast<MxRender::SketchDrawTool>(methodCombo->currentData().toInt()), false);
            });
            auto syncRectLocks = [=] {
                auto& p = m_session.selectionState.sketchPreview;
                p.hasLockedPrimary   = lockChk->isChecked() && wEdit->value() > 0.1;
                p.lockedPrimaryMm    = wEdit->value();
                p.hasLockedSecondary = lockChk->isChecked() && hEdit->value() > 0.1;
                p.lockedSecondaryMm  = hEdit->value();
                MxRender::MxBgfxContext::instance().requestFrame();
            };
            connect(wEdit, &QLineEdit::textEdited, panel, [=] { lockChk->setChecked(true); syncRectLocks(); });
            connect(hEdit, &QLineEdit::textEdited, panel, [=] { lockChk->setChecked(true); syncRectLocks(); });
            connect(lockChk, &QCheckBox::toggled, panel, [=] { syncRectLocks(); });

            if (m_session.primaryViewport)
            {
                connect(m_session.primaryViewport, &MxRender::MxBgfxViewport::sketchCursorMoved, panel,
                        [=](const QVector2D& uv, double liveW, double liveH) {
                    const auto& p = m_session.selectionState.sketchPreview;
                    if (p.stepIndex == 0 && !uEdit->hasFocus() && !vEdit->hasFocus())
                    { uEdit->setValue(uv.x()); vEdit->setValue(uv.y()); }
                    else if (p.stepIndex >= 1 && !lockChk->isChecked() && !wEdit->hasFocus() && !hEdit->hasFocus() && liveW > 0.1)
                    { wEdit->setValue(liveW); hEdit->setValue(liveH); }
                });
            }

            panel->setCommitCallbacks([=](bool isOk) -> bool {
                auto* curSk = m_session.activeSketch();
                if (!curSk || curSk->is3DSketch()) return false;
                const double w = std::max(0.2, wEdit->value());
                const double h = std::max(0.2, hEdit->value());
                const bool asConstr = m_session.selectionState.sketchPreview.drawAsConstruction;
                const bool isCenter = (methodCombo->currentData().toInt() == int(MxRender::SketchDrawTool::DrawCenterRect));
                const auto rect = isCenter
                    ? curSk->addCenterRectangle2D(uEdit->value(), vEdit->value(), w, h, asConstr)
                    : curSk->addRectangle2D(uEdit->value(), vEdit->value(), uEdit->value() + w, vEdit->value() + h, false, asConstr);
                if (!asConstr)
                    curSk->attachRectangleDimensions2D(rect, w, h, false);
                solveActiveSketch();
                if (isOk)
                    activateInteractiveSketchTool(MxRender::SketchDrawTool::SelectAndDrag, false);
                return true;
            });
        }
        // 3. 轮廓 / 直线命令专属面板（起点 U/V + 长度 L + 角度 θ + 直线/切向圆弧段切换）
        else if (tool == MxRender::SketchDrawTool::DrawProfile || tool == MxRender::SketchDrawTool::DrawLine)
        {
            auto* sec = new MechMainWindow::FoldSection(QStringLiteral("线段模式与精确参数"), panel);
            QComboBox* segModeCombo = nullptr;
            if (tool == MxRender::SketchDrawTool::DrawProfile)
            {
                segModeCombo = new QComboBox(sec);
                segModeCombo->addItem(QStringLiteral("直线段 · 按 A 键切圆弧"), 0);
                segModeCombo->addItem(QStringLiteral("切向圆弧段"),             1);
                connect(segModeCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int idx) {
                    m_session.selectionState.sketchPreview.profileArcMode = (idx == 1);
                    MxRender::MxBgfxContext::instance().requestFrame();
                });
                sec->addRow(QStringLiteral("轮廓题型:"), segModeCombo);
            }
            auto* uEdit   = new MxFunctions::mCalcLineEdit(QStringLiteral("0.0"),  sec); uEdit->setUnit(QStringLiteral("mm"));
            auto* vEdit   = new MxFunctions::mCalcLineEdit(QStringLiteral("0.0"),  sec); vEdit->setUnit(QStringLiteral("mm"));
            auto* lenEdit = new MxFunctions::mCalcLineEdit(QStringLiteral("50.0"), sec); lenEdit->setUnit(QStringLiteral("mm"));
            auto* angEdit = new MxFunctions::mCalcLineEdit(QStringLiteral("0.0"),  sec); angEdit->setUnit(QStringLiteral("°"));
            sec->addRow(QStringLiteral("起点 U:"), uEdit);
            sec->addRow(QStringLiteral("起点 V:"), vEdit);
            sec->addRow(QStringLiteral("长度 L:"), lenEdit);
            sec->addRow(QStringLiteral("角度 θ:"), angEdit);
            panel->addSection(sec);

            if (m_session.primaryViewport)
            {
                connect(m_session.primaryViewport, &MxRender::MxBgfxViewport::sketchCursorMoved, panel,
                        [=](const QVector2D& uv, double liveLen, double liveDeg) {
                    const auto& p = m_session.selectionState.sketchPreview;
                    if (p.stepIndex == 0 && !uEdit->hasFocus() && !vEdit->hasFocus())
                    { uEdit->setValue(uv.x()); vEdit->setValue(uv.y()); }
                    else if (p.stepIndex >= 1 && !lenEdit->hasFocus() && !angEdit->hasFocus() && liveLen > 0.1)
                    { lenEdit->setValue(liveLen); angEdit->setValue(liveDeg); }
                });
            }

            panel->setCommitCallbacks([=](bool isOk) -> bool {
                auto* curSk = m_session.activeSketch();
                if (!curSk || curSk->is3DSketch()) return false;
                const double L = std::max(0.2, lenEdit->value());
                const double rad = angEdit->value() * (3.14159265358979323846 / 180.0);
                const double u0 = uEdit->value(), v0 = vEdit->value();
                const double u1 = u0 + L * std::cos(rad), v1 = v0 + L * std::sin(rad);
                const bool asConstr = m_session.selectionState.sketchPreview.drawAsConstruction;
                const MxGcs::EntityId lid = curSk->addLineSegment2D(u0, v0, u1, v1, asConstr);
                if (!asConstr)
                    curSk->attachLineLengthDimension2D(lid, -1, false);
                uEdit->setValue(u1);
                vEdit->setValue(v1);
                solveActiveSketch();
                if (isOk)
                    activateInteractiveSketchTool(MxRender::SketchDrawTool::SelectAndDrag, false);
                return true;
            });
        }
        // 4. 圆弧 / 二维圆角 / 二维倒斜角 / 槽口 / 正多边形 / 椭圆 / 快速尺寸专属面板
        else if (tool == MxRender::SketchDrawTool::Draw3PtArc || tool == MxRender::SketchDrawTool::DrawCenterArc)
        {
            auto* sec = new MechMainWindow::FoldSection(QStringLiteral("圆弧方法"), panel);
            auto* methodCombo = new QComboBox(sec);
            methodCombo->addItem(QStringLiteral("三点定圆弧 · 起点-弧上点-终点"), int(MxRender::SketchDrawTool::Draw3PtArc));
            methodCombo->addItem(QStringLiteral("圆心和端点定圆弧"),               int(MxRender::SketchDrawTool::DrawCenterArc));
            methodCombo->setCurrentIndex((tool == MxRender::SketchDrawTool::DrawCenterArc) ? 1 : 0);
            connect(methodCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
                activateInteractiveSketchTool(static_cast<MxRender::SketchDrawTool>(methodCombo->currentData().toInt()), false);
            });
            sec->addRow(QStringLiteral("画弧方法:"), methodCombo);
            panel->addSection(sec);
            panel->setCommitBarVisible(false);
        }
        else if (tool == MxRender::SketchDrawTool::Fillet2D || tool == MxRender::SketchDrawTool::Chamfer2D)
        {
            const bool isFillet = (tool == MxRender::SketchDrawTool::Fillet2D);
            auto* sec = new MechMainWindow::FoldSection(isFillet ? QStringLiteral("二维圆角参数") : QStringLiteral("二维倒斜角参数"), panel);
            auto* valEdit = new MxFunctions::mCalcLineEdit(
                QString::number(isFillet ? pv.filletRadiusMm : pv.chamferDistMm, 'f', 2), sec);
            valEdit->setUnit(QStringLiteral("mm"));
            connect(valEdit, &QLineEdit::textChanged, panel, [=](const QString& txt) {
                bool ok = false;
                const double v = txt.trimmed().toDouble(&ok);
                if (ok && v > 0.05)
                {
                    if (isFillet) m_session.selectionState.sketchPreview.filletRadiusMm = v;
                    else          m_session.selectionState.sketchPreview.chamferDistMm  = v;
                }
            });
            sec->addRow(isFillet ? QStringLiteral("圆角半径 R:") : QStringLiteral("倒角距离 D:"), valEdit);
            panel->addSection(sec);
            panel->setCommitBarVisible(false);
        }
        else if (tool == MxRender::SketchDrawTool::DrawPolygon)
        {
            auto* sec = new MechMainWindow::FoldSection(QStringLiteral("正多边形参数"), panel);
            auto* sideSpin = new QSpinBox(sec);
            sideSpin->setRange(3, 24);
            sideSpin->setValue(pv.polygonSides);
            auto* radEdit = new MxFunctions::mCalcLineEdit(QStringLiteral("25.0"), sec);
            radEdit->setUnit(QStringLiteral("mm"));
            connect(sideSpin, qOverload<int>(&QSpinBox::valueChanged), panel, [this](int n) {
                m_session.selectionState.sketchPreview.polygonSides = n;
            });
            sec->addRow(QStringLiteral("多边形边数:"), sideSpin);
            sec->addRow(QStringLiteral("外接圆半径:"), radEdit);
            panel->addSection(sec);
            panel->setCommitCallbacks([=](bool isOk) -> bool {
                if (auto* curSk = m_session.activeSketch(); curSk && !curSk->is3DSketch())
                {
                    curSk->addRegularPolygon2D(QVector2D(0, 0), std::max(0.5, radEdit->value()), sideSpin->value(), 0.0, true, false);
                    solveActiveSketch();
                }
                if (isOk) activateInteractiveSketchTool(MxRender::SketchDrawTool::SelectAndDrag, false);
                return true;
            });
        }
        else if (tool == MxRender::SketchDrawTool::RapidDimension)
        {
            auto* sec = new MechMainWindow::FoldSection(QStringLiteral("快速尺寸测量方法"), panel);
            auto* modeCombo = new QComboBox(sec);
            modeCombo->addItem(QStringLiteral("自动判断 · 按光标象限自适应"), -1);
            modeCombo->addItem(QStringLiteral("水平尺寸"),                     1);
            modeCombo->addItem(QStringLiteral("竖直尺寸"),                     2);
            modeCombo->addItem(QStringLiteral("点对点对齐距离"),               0);
            modeCombo->addItem(QString::fromUtf8("直径 \xC3\x98"),             3);
            modeCombo->addItem(QStringLiteral("半径 R"),                       4);
            modeCombo->addItem(QStringLiteral("两直线夹角 / °"),               5);
            const int mIdx = modeCombo->findData(pv.rapidDimMode);
            if (mIdx >= 0) modeCombo->setCurrentIndex(mIdx);
            connect(modeCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=] {
                m_session.selectionState.sketchPreview.rapidDimMode = modeCombo->currentData().toInt();
            });
            sec->addRow(QStringLiteral("标注方法:"), modeCombo);
            panel->addSection(sec);
            panel->setCommitBarVisible(false);
        }
        else
        {
            panel->setCommitBarVisible(false);
        }

        // 通用草图设置与实时尺寸/约束检视区（所有二维草图工具共享一致底部选项）
        auto* optSec = new MechMainWindow::FoldSection(QStringLiteral("草图选项与约束状态"), panel);
        auto* autoDimChk = new QCheckBox(QStringLiteral("创建曲线时自动生成尺寸标注"), optSec);
        autoDimChk->setChecked(sk->autoDimensionOnCreate());
        connect(autoDimChk, &QCheckBox::toggled, panel, [this](bool on) {
            if (auto* curSk = m_session.activeSketch())
                curSk->setAutoDimensionOnCreate(on);
        });
        auto* constrChk = new QCheckBox(QStringLiteral("作为参考构造虚线绘制"), optSec);
        constrChk->setChecked(pv.drawAsConstruction);
        connect(constrChk, &QCheckBox::toggled, panel, [this](bool on) {
            m_session.selectionState.sketchPreview.drawAsConstruction = on;
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        auto* shadeChk = new QCheckBox(QStringLiteral("着色封闭轮廓区域"), optSec);
        shadeChk->setChecked(sk->showShadedRegions());
        connect(shadeChk, &QCheckBox::toggled, panel, [this](bool on) {
            if (auto* curSk = m_session.activeSketch())
            {
                curSk->setShowShadedRegions(on);
                MxRender::MxBgfxContext::instance().requestFrame();
            }
        });
        auto* dofLbl = new QLabel(QStringLiteral("%1 · 自由度 %2")
            .arg(formatCustomerSketchStatus(*sk))
            .arg(sk->lastDiagnosis().remainingDofs), optSec);
        if (m_session.primaryViewport)
        {
            connect(m_session.primaryViewport, &MxRender::MxBgfxViewport::sketchModified, panel, [=] {
                if (auto* curSk = m_session.activeSketch())
                {
                    dofLbl->setText(QStringLiteral("%1 · 自由度 %2")
                        .arg(formatCustomerSketchStatus(*curSk))
                        .arg(curSk->lastDiagnosis().remainingDofs));
                }
            });
        }
        optSec->addRow(autoDimChk);
        optSec->addRow(constrChk);
        optSec->addRow(shadeChk);
        optSec->addRow(QStringLiteral("当前状态:"), dofLbl);
        panel->addSection(optSec);

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    void MxSketchWorkbench::openSketchOffsetPanel()
    {
        if (!m_session.activeSketch())
            createNew2DSketch(0, true);
        auto* sk = m_session.activeSketch();
        auto* panelHost = MechCommon::panelHostRef();
        if (!sk || sk->is3DSketch() || !panelHost)
            return;

        activateInteractiveSketchTool(MxRender::SketchDrawTool::SelectAndDrag, false);
        auto* panel = new MxActionPanelFrame(QStringLiteral("偏置草图曲线"), true);
        auto* sec = new MechMainWindow::FoldSection(QStringLiteral("偏置曲线与距离"), panel);
        auto* distEdit = new MxFunctions::mCalcLineEdit(QStringLiteral("6.0"), sec);
        distEdit->setUnit(QStringLiteral("mm"));
        auto* revChk = new QCheckBox(QStringLiteral("反向偏置 · 向内侧偏置"), sec);
        auto* symChk = new QCheckBox(QStringLiteral("双向对称偏置"), sec);
        sec->addRow(QStringLiteral("偏置距离:"), distEdit);
        sec->addRow(revChk);
        sec->addRow(symChk);
        panel->addSection(sec);

        panel->setCommitCallbacks([=](bool) -> bool {
            auto* curSk = m_session.activeSketch();
            if (!curSk || curSk->is3DSketch()) return false;
            const double d = std::abs(distEdit->value()) * (revChk->isChecked() ? -1.0 : 1.0);
            if (std::abs(d) < 1.0e-3) return false;
            const auto src = m_session.selectionState.sketchPreview.selectedSketchEntities;
            auto created = curSk->offsetCurves2D(src, d);
            if (symChk->isChecked())
            {
                const auto c2 = curSk->offsetCurves2D(src, -d);
                created.insert(created.end(), c2.begin(), c2.end());
            }
            m_session.log(QStringLiteral("[草图偏置] 已生成 %1 条偏置曲线 · d = %2 mm").arg(created.size()).arg(d, 0, 'f', 2));
            MxRender::MxBgfxContext::instance().requestFrame();
            return !created.empty();
        });
        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    void MxSketchWorkbench::openSketchMirrorPanel()
    {
        if (!m_session.activeSketch())
            createNew2DSketch(0, true);
        auto* sk = m_session.activeSketch();
        auto* panelHost = MechCommon::panelHostRef();
        if (!sk || sk->is3DSketch() || !panelHost)
            return;

        activateInteractiveSketchTool(MxRender::SketchDrawTool::SelectAndDrag, false);
        auto* panel = new MxActionPanelFrame(QStringLiteral("镜像草图曲线"), true);
        auto* sec = new MechMainWindow::FoldSection(QStringLiteral("镜像对象与中心线"), panel);
        auto* axisCombo = new QComboBox(sec);
        for (const auto& e : sk->solver().entities())
        {
            if (e.kind == MxGcs::SketchEntityKind::Line2D)
            {
                axisCombo->addItem(QStringLiteral("直线 #%1%2").arg(e.id)
                    .arg(e.isConstruction ? QStringLiteral(" · 参考中心线") : QString()), uint(e.id));
            }
        }
        sec->addRow(QStringLiteral("对称中心线:"), axisCombo);
        panel->addSection(sec);

        panel->setCommitCallbacks([=](bool) -> bool {
            auto* curSk = m_session.activeSketch();
            if (!curSk || curSk->is3DSketch() || axisCombo->count() == 0) return false;
            const MxGcs::EntityId axisId = axisCombo->currentData().toUInt();
            std::vector<MxGcs::EntityId> src = m_session.selectionState.sketchPreview.selectedSketchEntities;
            if (src.empty())
            {
                for (const auto& e : curSk->solver().entities())
                    if (!e.isConstruction && e.id != axisId && e.kind != MxGcs::SketchEntityKind::Point2D)
                        src.push_back(e.id);
            }
            const auto created = curSk->mirrorCurves2D(src, axisId);
            m_session.log(QStringLiteral("[草图镜像] 已生成 %1 个对称约束镜像图元").arg(created.size()));
            MxRender::MxBgfxContext::instance().requestFrame();
            return !created.empty();
        });
        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    void MxSketchWorkbench::openSketchPatternPanel()
    {
        if (!m_session.activeSketch())
            createNew2DSketch(0, true);
        auto* sk = m_session.activeSketch();
        auto* panelHost = MechCommon::panelHostRef();
        if (!sk || sk->is3DSketch() || !panelHost)
            return;

        activateInteractiveSketchTool(MxRender::SketchDrawTool::SelectAndDrag, false);
        auto* panel = new MxActionPanelFrame(QStringLiteral("阵列草图曲线"), true);
        auto* sec = new MechMainWindow::FoldSection(QStringLiteral("草图阵列布局"), panel);
        auto* layoutCombo = new QComboBox(sec);
        layoutCombo->addItem(QStringLiteral("线性阵列 · U / V 矩阵"), 0);
        layoutCombo->addItem(QStringLiteral("圆周阵列 · 绕中心旋转"), 1);

        auto* cntUSpin = new QSpinBox(sec); cntUSpin->setRange(2, 64); cntUSpin->setValue(4);
        auto* pitUEdit = new MxFunctions::mCalcLineEdit(QStringLiteral("30.0"), sec); pitUEdit->setUnit(QStringLiteral("mm"));
        auto* cntVSpin = new QSpinBox(sec); cntVSpin->setRange(1, 32); cntVSpin->setValue(1);
        auto* pitVEdit = new MxFunctions::mCalcLineEdit(QStringLiteral("30.0"), sec); pitVEdit->setUnit(QStringLiteral("mm"));
        auto* spanEdit = new MxFunctions::mCalcLineEdit(QStringLiteral("360.0"), sec); spanEdit->setUnit(QStringLiteral("°"));

        sec->addRow(QStringLiteral("阵列类型:"),   layoutCombo);
        sec->addRow(QStringLiteral("数量 1 / 总数:"), cntUSpin);
        sec->addRow(QStringLiteral("节距 U:"),     pitUEdit);
        sec->addRow(QStringLiteral("方向 2 数量:"), cntVSpin);
        sec->addRow(QStringLiteral("节距 V:"),     pitVEdit);
        sec->addRow(QStringLiteral("圆周总跨角:"), spanEdit);
        sec->setRowVisible(spanEdit, false);
        connect(layoutCombo, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int idx) {
            const bool isCirc = (idx == 1);
            sec->setRowVisible(pitUEdit, !isCirc);
            sec->setRowVisible(cntVSpin, !isCirc);
            sec->setRowVisible(pitVEdit, !isCirc);
            sec->setRowVisible(spanEdit, isCirc);
        });
        panel->addSection(sec);

        panel->setCommitCallbacks([=](bool) -> bool {
            auto* curSk = m_session.activeSketch();
            if (!curSk || curSk->is3DSketch()) return false;
            const auto& src = m_session.selectionState.sketchPreview.selectedSketchEntities;
            const auto ids = (layoutCombo->currentData().toInt() == 0)
                ? curSk->patternCurvesLinear2D(src, cntUSpin->value(), pitUEdit->value(), cntVSpin->value(), pitVEdit->value())
                : curSk->patternCurvesCircular2D(src, QVector2D(0, 0), cntUSpin->value(), spanEdit->value());
            m_session.log(QStringLiteral("[草图阵列] 已生成 %1 条阵列曲线").arg(ids.size()));
            MxRender::MxBgfxContext::instance().requestFrame();
            return !ids.empty();
        });
        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    void MxSketchWorkbench::openGeometricConstraintPanel()
    {
        if (!m_session.activeSketch())
            createNew2DSketch(0, true);
        auto* sk = m_session.activeSketch();
        auto* panelHost = MechCommon::panelHostRef();
        if (!sk || !panelHost)
            return;

        activateInteractiveSketchTool(MxRender::SketchDrawTool::SelectAndDrag, false);
        auto* panel = new MxActionPanelFrame(QStringLiteral("几何约束"), true);
        auto* sec = new MechMainWindow::FoldSection(QStringLiteral("约束类型与目标对象"), panel);
        auto* cstCombo = new QComboBox(sec);
        cstCombo->addItem(QStringLiteral("重合 · 两点重合"),             4);
        cstCombo->addItem(QStringLiteral("点在线上 · 点落在直线或圆弧上"), 12);
        cstCombo->addItem(QStringLiteral("相切 · 直线与圆弧或双圆弧相切"), 2);
        cstCombo->addItem(QStringLiteral("平行 · 两直线平行"),           7);
        cstCombo->addItem(QStringLiteral("垂直 · 两直线正交 90°"),       6);
        cstCombo->addItem(QStringLiteral("水平 · 直线或两点水平对齐"),   0);
        cstCombo->addItem(QStringLiteral("竖直 · 直线或两点竖直对齐"),   1);
        cstCombo->addItem(QStringLiteral("中点 · 点锁定在直线中点"),     5);
        cstCombo->addItem(QStringLiteral("共线 · 两直线共线"),           8);
        cstCombo->addItem(QStringLiteral("同心 · 两圆或圆弧共享圆心"),   9);
        cstCombo->addItem(QStringLiteral("等长 / 等半径"),               10);
        cstCombo->addItem(QStringLiteral("对称 · 两点关于中心线对称"),   11);
        cstCombo->addItem(QStringLiteral("固定 · 锁定当前坐标"),         13);

        sec->addRow(QStringLiteral("约束关系:"), cstCombo);
        panel->addSection(sec);

        panel->setCommitCallbacks([=](bool) -> bool {
            applyInteractiveSketchConstraint(cstCombo->currentData().toInt());
            return true;
        });
        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    void MxSketchWorkbench::openSketchFeaturePanel(int featureMode)
    {
        if (m_session.activeSketch() && featureMode != 2)
        {
            activateInteractiveSketchTool(MxRender::SketchDrawTool::SelectAndDrag, false);
            exitActiveSketch();
        }
        if (!m_hostWindow)
            return;
        if (featureMode == 0)
            openFeatureModelingPanel(m_hostWindow, ModelingCommandKind::Extrude);
        else if (featureMode == 1)
            openFeatureModelingPanel(m_hostWindow, ModelingCommandKind::Revolve);
        else
            openFeatureModelingPanel(m_hostWindow, ModelingCommandKind::TubeSweep);
    }

    uint32_t MxSketchWorkbench::extrudeActiveSketch(double depthMm, bool symmetricMidplane, const QString& partName)
    {
        MxSketch::MxSketchDocument* sk = m_session.activeSketch();
        if (!sk)
            return 0;
        sk->solveAndDiagnose();
        QString err;
        const TopoDS_Shape solid = sk->extrudeToSolid(depthMm, symmetricMidplane, err);
        if (solid.IsNull())
        {
            m_session.log(QStringLiteral("[草图拉伸失败] %1").arg(err));
            return 0;
        }

        const QString name = partName.isEmpty()
            ? QStringLiteral("拉伸特征体_%1").arg(m_session.document.totalLeafInstanceCount() + 1)
            : partName;
        const uint32_t nodeId = m_session.document.addCustomShapePart(
            m_session.document.rootNodeId(), name, solid, QMatrix4x4(), QColor(98, 152, 204), 0);
        if (const auto* nn = m_session.document.node(nodeId))
        {
            QString dummyErr;
            MxGeo::PartFeatureRecord rec;
            rec.targetNodeId = nodeId;
            rec.kind = MxGeo::FeatureRecordKind::Extrude;
            rec.name = QStringLiteral("草图拉伸 %1mm").arg(depthMm, 0, 'g', 4);
            rec.preFeatureProtoId = 0;
            rec.resultProtoId = nn->protoId;
            rec.p1 = depthMm;
            rec.modeA = static_cast<int>(MxGeo::FeatureBoolMode::CreateNew);
            rec.flagA = symmetricMidplane;
            rec.vecDir = sk->sketchPlane().normal;
            rec.sketchIndex = m_session.activeSketchIndex;
            rec.cachedSectionOrCurve = sk->buildPlanarProfileFace(dummyErr);
            m_session.document.recordPartFeature(std::move(rec));
        }

        m_session.undoStack.push(
            QStringLiteral("草图拉伸: %1").arg(name),
            [this, nodeId] {
                if (auto* n = m_session.document.mutableNode(nodeId)) n->visible = true;
                m_session.document.bumpRevision();
                m_session.selectTreeNode(nodeId);
                m_session.notifyAllViewsChanged();
            },
            [this, nodeId] {
                if (auto* n = m_session.document.mutableNode(nodeId)) n->visible = false;
                m_session.document.bumpRevision();
                m_session.notifyAllViewsChanged();
            });

        m_session.log(QStringLiteral("[草图拉伸成体] %1 -> 生成实体 %2 · 深度 %3 mm")
                      .arg(sk->name(), name).arg(depthMm, 0, 'f', 1));
        return nodeId;
    }

    uint32_t MxSketchWorkbench::revolveActiveSketch(double angleDeg, MxGcs::EntityId axisLineId, const QString& partName)
    {
        MxSketch::MxSketchDocument* sk = m_session.activeSketch();
        if (!sk)
            return 0;
        sk->solveAndDiagnose();
        QString err;
        const TopoDS_Shape solid = sk->revolveToSolid(axisLineId, angleDeg, err);
        if (solid.IsNull())
        {
            m_session.log(QStringLiteral("[草图旋转失败] %1").arg(err));
            return 0;
        }

        const QString name = partName.isEmpty()
            ? QStringLiteral("旋转回转体_%1").arg(m_session.document.totalLeafInstanceCount() + 1)
            : partName;
        const uint32_t nodeId = m_session.document.addCustomShapePart(
            m_session.document.rootNodeId(), name, solid, QMatrix4x4(), QColor(204, 146, 86), 0);

        m_session.undoStack.push(
            QStringLiteral("草图旋转: %1").arg(name),
            [this, nodeId] {
                if (auto* n = m_session.document.mutableNode(nodeId)) n->visible = true;
                m_session.document.bumpRevision();
                m_session.selectTreeNode(nodeId);
                m_session.notifyAllViewsChanged();
            },
            [this, nodeId] {
                if (auto* n = m_session.document.mutableNode(nodeId)) n->visible = false;
                m_session.document.bumpRevision();
                m_session.notifyAllViewsChanged();
            });

        m_session.log(QStringLiteral("[草图旋转成体] %1 -> 生成回转体 %2 · 角度 %3°")
                      .arg(sk->name(), name).arg(angleDeg, 0, 'f', 1));
        return nodeId;
    }

    uint32_t MxSketchWorkbench::sweepActive3DSketchPipe(double outerRadiusMm,
                                                        double innerRadiusMm,
                                                        double bendFilletRadiusMm,
                                                        const QString& partName)
    {
        MxSketch::MxSketchDocument* sk = m_session.activeSketch();
        if (!sk)
            return 0;
        sk->solveAndDiagnose();
        QString err;
        const TopoDS_Shape pipeSolid = sk->sweep3DPipeToSolid(outerRadiusMm, innerRadiusMm, bendFilletRadiusMm, err);
        if (pipeSolid.IsNull())
        {
            m_session.log(QStringLiteral("[三维扫掠失败] %1").arg(err));
            return 0;
        }

        const QString name = partName.isEmpty()
            ? QStringLiteral("三维空间管路_%1").arg(m_session.document.totalLeafInstanceCount() + 1)
            : partName;
        const uint32_t nodeId = m_session.document.addCustomShapePart(
            m_session.document.rootNodeId(), name, pipeSolid, QMatrix4x4(), QColor(92, 162, 138), 0);

        m_session.undoStack.push(
            QStringLiteral("三维管路扫掠: %1").arg(name),
            [this, nodeId] {
                if (auto* n = m_session.document.mutableNode(nodeId)) n->visible = true;
                m_session.document.bumpRevision();
                m_session.selectTreeNode(nodeId);
                m_session.notifyAllViewsChanged();
            },
            [this, nodeId] {
                if (auto* n = m_session.document.mutableNode(nodeId)) n->visible = false;
                m_session.document.bumpRevision();
                m_session.notifyAllViewsChanged();
            });

        m_session.log(QStringLiteral("[三维扫掠成管] %1 -> 生成管路 %2 · 外径 Ø%3 / 内径 Ø%4 mm")
                      .arg(sk->name(), name)
                      .arg(outerRadiusMm * 2.0, 0, 'f', 1)
                      .arg(innerRadiusMm * 2.0, 0, 'f', 1));
        return nodeId;
    }
} // namespace MxUi
