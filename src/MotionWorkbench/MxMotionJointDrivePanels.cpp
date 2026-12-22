#include "NativeJointFriction.h"
#include "NativePhysicalInput.h"
#include "MotionWorkbench/MxMotionPanelHelpers.h"
#include "MxMotionCadPicking.h"

#include "mFramelessDialog.h"

#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVector>

#include <algorithm>
#include <cmath>

namespace MxMotionUi
{
    using namespace Detail;

    // =========================================================================
    // 1. 运动副与几何约束参数面板（1:1 完整还原原版 mMotionJointPanel + 黏性摩擦扩展）
    //    涵盖全部 17 种运动副/几何约束、11 个动态显隐分组、原点方式切换、
    //    万向节 4 矢量 / 垂直与恒速副 2 矢量、上下限独立刚度阻尼缓冲，
    //    以及动作体(1)鲜红 PartAABB + 基本体(2)鲜蓝 PartAABB + 橙色连接原点实时高亮
    // =========================================================================
    void MxMotionWorkbench::openJointEditorPanel(int jointId)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        QJsonObject row = m_motionDoc.entity(QStringLiteral("joints"), jointId);
        if (row.isEmpty())
            return;

        panelHost->unEditInfoWindow();
        m_activeEditCollection = QStringLiteral("joints");
        m_activeEditEntityId = jointId;
        MotionOcc::completeNativeTypedRecord(row, QStringLiteral("joints"), m_motionDoc);
        syncViewportSymbolsAndPostFrame();

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("创建/编辑运动副"), false);
        panel->setObjectName(QStringLiteral("mMotionJointPanel"));
        panel->setHeaderBarVisible(false);
        panel->setCommitBarVisible(false);

        // 1) 类型（17 项严格按原版顺序与中文术语排列）
        auto* foldType = new MechMainWindow::FoldSection(QStringLiteral("类型"), panel->bodyWidget());
        auto* cmbType = new QComboBox(foldType);
        cmbType->setObjectName(QStringLiteral("mxJointTypeCombo"));

        struct JointMeta { const char* code; const char* title; const char* iconRel; };
        static const JointMeta kJointTypes[] = {
            {"Revolute",         "旋转副",     "Motion/joint_revolute.svg"},
            {"Translational",    "移动副",     "Motion/joint_prismatic.svg"},
            {"Cylindrical",      "柱面副",     "Motion/joint_cylindrical.svg"},
            {"Spherical",        "球面副",     "Motion/joint_spherical.svg"},
            {"Fixed",            "固定副",     "Motion/joint_fixed.svg"},
            {"Universal",        "万向节",     "Motion/joint_universal.svg"},
            {"PointPlane",       "点面副",     "Motion/joint_pointPlane.svg"},
            {"Parallel",         "平行约束",   "Motion/joint_parallel.svg"},
            {"Perpendicular",    "垂直约束",   "Motion/joint_perpendicular.svg"},
            {"Direction",        "方向约束",   "Motion/joint_direction.svg"},
            {"ConstantVelocity", "恒速副",     "Motion/joint_cv.svg"},
            {"Screw",            "螺纹副",     "Motion/joint_screw.svg"},
            {"Planar",           "平面副",     "Motion/joint_planar.svg"},
            {"PointLine",        "点线副",     "Motion/joint_pointLine.svg"},
            {"PointOnCurve",     "点在线上副", "Motion/joint_pointOnCurve.svg"},
            {"PointOnSurface",   "点在面上副", "Motion/joint_pointOnSurface.svg"},
            {"CurveOnCurve",     "线在线上副", "Motion/joint_curveOnCurve.svg"}
        };
        for (const auto& jm : kJointTypes)
            cmbType->addItem(iconRes(jm.iconRel), QString::fromUtf8(jm.title), QString::fromLatin1(jm.code));
        const int initJtIdx = cmbType->findData(row.value(QStringLiteral("jointType")).toString(QStringLiteral("Revolute")));
        if (initJtIdx >= 0) cmbType->setCurrentIndex(initJtIdx);

        foldType->addRow(QStringLiteral("连接类型:"), cmbType);
        panel->addSection(foldType);

        // 2) 动作（动作体(1)、原点方式、指定原点、指定矢量 / 自旋矢量+十字销矢量 / 运动体矢量）
        auto* foldAction = new MechMainWindow::FoldSection(QStringLiteral("动作"), panel->bodyWidget());
        auto* cmbActionBody = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::ActionPrimary, QStringLiteral("未选择"),
            row.value(QStringLiteral("actionBodyId")).toInt(-1), false, foldAction);
        foldAction->addRow(cmbActionBody->withRowLabel(QStringLiteral("动作体 1:")));

        auto* cmbOriginMode = new QComboBox(foldAction);
        cmbOriginMode->addItem(QStringLiteral("圆心/回转轴心"), 0);
        cmbOriginMode->addItem(QStringLiteral("几何中心"),      1);
        cmbOriginMode->setCurrentIndex(row.value(QStringLiteral("originSnapMode")).toInt(0) == 1 ? 1 : 0);
        foldAction->addRow(QStringLiteral("原点方式:"), cmbOriginMode);

        auto* ptOrigin = new MxUi::MxPointPickerWidget(
            QStringLiteral("指定原点"), QStringLiteral("模型拾取"), foldAction);
        ptOrigin->setApplyButtonVisible(false);
        ptOrigin->setOriginSnapMode(cmbOriginMode->currentIndex() == 1
            ? MxUi::MxPointPickerWidget::OriginSnapMode::GeometricCenter
            : MxUi::MxPointPickerWidget::OriginSnapMode::ArcOrAxisCenter);
        ptOrigin->setCoordinate(readVec3Json(row.value(QStringLiteral("origin"))));
        foldAction->addRow(ptOrigin);

        const QVector3D initAxis   = readVec3Json(row.value(QStringLiteral("axis")), QVector3D(0, 0, 1));
        const QVector3D initAxis2  = readVec3Json(row.value(QStringLiteral("secondAxis")), QVector3D(1, 0, 0));
        const QVector3D initBSpan  = readVec3Json(row.value(QStringLiteral("baseSpinAxis")), initAxis2);
        const QVector3D initBCross = readVec3Json(row.value(QStringLiteral("baseCrossAxis")), QVector3D(0, 1, 0));

        auto* dirBasic = new MxUi::MxDirectionPickerWidget(QStringLiteral("指定矢量"), false, QString(), QString(), foldAction);
        dirBasic->setObjectColorBlock(MxUi::MxDirectionPickerWidget::CBRed);
        dirBasic->setDirectionVectorMode(initAxis);
        foldAction->addRow(dirBasic);

        auto* dirUnivSpinA = new MxUi::MxDirectionPickerWidget(QStringLiteral("自旋矢量"), false, QString(), QString(), foldAction);
        dirUnivSpinA->setObjectColorBlock(MxUi::MxDirectionPickerWidget::CBRed);
        dirUnivSpinA->setDirectionVectorMode(initAxis);
        foldAction->addRow(dirUnivSpinA);

        auto* dirUnivCrossA = new MxUi::MxDirectionPickerWidget(QStringLiteral("十字销矢量"), false, QString(), QString(), foldAction);
        dirUnivCrossA->setObjectColorBlock(MxUi::MxDirectionPickerWidget::CBBlue);
        dirUnivCrossA->setDirectionVectorMode(initAxis2);
        foldAction->addRow(dirUnivCrossA);

        auto* dirBodyVecA = new MxUi::MxDirectionPickerWidget(QStringLiteral("运动体矢量"), false, QString(), QString(), foldAction);
        dirBodyVecA->setObjectColorBlock(MxUi::MxDirectionPickerWidget::CBRed);
        dirBodyVecA->setDirectionVectorMode(initAxis);
        foldAction->addRow(dirBodyVecA);
        panel->addSection(foldAction);

        // 3) 基本（基本体(2) + 万向节基本端自旋/十字销双矢量 + 垂直/恒速副基本体矢量）
        auto* foldBase = new MechMainWindow::FoldSection(QStringLiteral("基本"), panel->bodyWidget());
        auto* cmbBaseBody = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::BaseSecondary, QStringLiteral("大地"),
            row.value(QStringLiteral("baseBodyId")).toInt(-1), false, foldBase);
        MxMotionBodyPickerWidget::pairActionAndBase(cmbActionBody, cmbBaseBody);
        foldBase->addRow(cmbBaseBody->withRowLabel(QStringLiteral("基本体 2:")));

        auto* dirUnivSpinB = new MxUi::MxDirectionPickerWidget(QStringLiteral("自旋矢量"), false, QString(), QString(), foldBase);
        dirUnivSpinB->setObjectColorBlock(MxUi::MxDirectionPickerWidget::CBGreen);
        dirUnivSpinB->setDirectionVectorMode(initBSpan);
        foldBase->addRow(dirUnivSpinB);

        auto* dirUnivCrossB = new MxUi::MxDirectionPickerWidget(QStringLiteral("十字销矢量"), false, QString(), QString(), foldBase);
        dirUnivCrossB->setObjectColorBlock(MxUi::MxDirectionPickerWidget::CBYellow);
        dirUnivCrossB->setDirectionVectorMode(initBCross);
        foldBase->addRow(dirUnivCrossB);

        auto* dirBodyVecB = new MxUi::MxDirectionPickerWidget(QStringLiteral("基本体矢量"), false, QString(), QString(), foldBase);
        dirBodyVecB->setObjectColorBlock(MxUi::MxDirectionPickerWidget::CBGreen);
        dirBodyVecB->setDirectionVectorMode(initAxis2);
        foldBase->addRow(dirBodyVecB);
        panel->addSection(foldBase);

        // 4) 约束曲面（仅点在面上副）
        auto* foldSurf = new MechMainWindow::FoldSection(QStringLiteral("约束曲面"), panel->bodyWidget());
        auto* pickSurface = new MxUi::MxTopoPickRowWidget(MxRender::PickFilterMode::FaceOnly, true, false, false, foldSurf);
        pickSurface->bindSceneSelection(m_host.selectionState);
        pickSurface->setPromptText(QStringLiteral("请选择"));
        const int initSurfCnt = row.value(QStringLiteral("surfaceFaceIds")).toArray().size();
        auto* lblSurfCount = new QLabel(initSurfCnt > 0
            ? QStringLiteral("已选 %1 个面").arg(initSurfCnt)
            : QStringLiteral("未选择面，使用基本体整体网格"), foldSurf);
        foldSurf->addRow(QStringLiteral("约束曲面:"), pickSurface);
        foldSurf->addRow(QStringLiteral("已选约束面:"), lblSurfCount);
        panel->addSection(foldSurf);

        // 5) 约束曲线（仅点在线上副）
        auto* foldCurve = new MechMainWindow::FoldSection(QStringLiteral("约束曲线"), panel->bodyWidget());
        auto* pickCurve = new MxUi::MxTopoPickRowWidget(MxRender::PickFilterMode::EdgeOnly, true, true, false, foldCurve);
        pickCurve->bindSceneSelection(m_host.selectionState);
        pickCurve->setPromptText(QStringLiteral("请选择"));
        const int initCurvCnt = row.value(QStringLiteral("curveEdgeIds")).toArray().size();
        auto* lblCurveCount = new QLabel(initCurvCnt > 0
            ? QStringLiteral("已选 %1 条边").arg(initCurvCnt)
            : QStringLiteral("未选择边"), foldCurve);
        foldCurve->addRow(QStringLiteral("约束曲线:"), pickCurve);
        foldCurve->addRow(QStringLiteral("已选约束边:"), lblCurveCount);
        panel->addSection(foldCurve);

        // 6) 约束曲线（动作体） & 7) 约束曲线（基本体）（仅线在线上副）
        auto* foldCcAct = new MechMainWindow::FoldSection(QStringLiteral("约束曲线 · 动作体"), panel->bodyWidget());
        auto* pickCcAct = new MxUi::MxTopoPickRowWidget(MxRender::PickFilterMode::EdgeOnly, true, true, false, foldCcAct);
        pickCcAct->bindSceneSelection(m_host.selectionState);
        pickCcAct->setPromptText(QStringLiteral("请选择"));
        auto* lblCcActCount = new QLabel(initCurvCnt > 0
            ? QStringLiteral("已选 %1 条边").arg(initCurvCnt)
            : QStringLiteral("未选择边"), foldCcAct);
        foldCcAct->addRow(QStringLiteral("约束曲线:"), pickCcAct);
        foldCcAct->addRow(QStringLiteral("已选约束边:"), lblCcActCount);
        panel->addSection(foldCcAct);

        auto* foldCcBase = new MechMainWindow::FoldSection(QStringLiteral("约束曲线 · 基本体"), panel->bodyWidget());
        auto* pickCcBase = new MxUi::MxTopoPickRowWidget(MxRender::PickFilterMode::EdgeOnly, true, true, false, foldCcBase);
        pickCcBase->bindSceneSelection(m_host.selectionState);
        pickCcBase->setPromptText(QStringLiteral("请选择"));
        const int initCurvJCnt = row.value(QStringLiteral("curveJEdgeIds")).toArray().size();
        auto* lblCcBaseCount = new QLabel(initCurvJCnt > 0
            ? QStringLiteral("已选 %1 条边").arg(initCurvJCnt)
            : QStringLiteral("未选择边"), foldCcBase);
        auto* chkAllowSliding = new QCheckBox(QStringLiteral("允许滑动"), foldCcBase);
        chkAllowSliding->setChecked(row.value(QStringLiteral("allowSliding")).toBool(false));
        foldCcBase->addRow(QStringLiteral("约束曲线:"), pickCcBase);
        foldCcBase->addRow(QStringLiteral("已选约束边:"), lblCcBaseCount);
        foldCcBase->addRow(chkAllowSliding);
        panel->addSection(foldCcBase);

        // 8) 运动副参数（仅螺纹副）
        auto* foldScrew = new MechMainWindow::FoldSection(QStringLiteral("运动副参数"), panel->bodyWidget());
        const double initLead = row.contains(QStringLiteral("lead"))
            ? row.value(QStringLiteral("lead")).toDouble(1.0)
            : row.value(QStringLiteral("pitch")).toDouble(1.0);
        auto* leLead = makeCalcEdit(std::max(1.0e-6, initLead), QStringLiteral("mm"), true, foldScrew);
        foldScrew->addRow(QStringLiteral("螺纹导程:"), leLead);
        panel->addSection(foldScrew);

        // 9) 摩擦（默认展开，旋转/移动/柱面副可用）
        auto* foldFric = new MechMainWindow::FoldSection(QStringLiteral("摩擦"), panel->bodyWidget());
        const QJsonObject fricObj = row.value(QStringLiteral("friction")).toObject();
        auto* chkFriction = new QCheckBox(QStringLiteral("启用摩擦"), foldFric);
        chkFriction->setChecked(fricObj.value(QStringLiteral("enabled")).toBool(false));
        auto* leMuStatic = makeCalcEdit(fricObj.value(QStringLiteral("staticCoefficient")).toDouble(0.3),  QString(), true, foldFric);
        auto* leMuDyn    = makeCalcEdit(fricObj.value(QStringLiteral("kineticCoefficient")).toDouble(0.1), QString(), true, foldFric);
        auto* leFricRad  = makeCalcEdit(fricObj.value(QStringLiteral("effectiveRadius")).toDouble(0.0),    QStringLiteral("mm"), true, foldFric);
        foldFric->addRow(chkFriction);
        foldFric->addRow(QStringLiteral("静摩擦系数:"), leMuStatic);
        foldFric->addRow(QStringLiteral("动摩擦系数:"), leMuDyn);
        foldFric->addRow(QStringLiteral("摩擦半径:"),   leFricRad);
        const auto visc=MotionOcc::jointDamping(row);
        auto* leTransition=new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::NoEmptyAndPositive,foldFric);
        leTransition->setUnit("mm/s");
        leTransition->setValue(fricObj.value("transitionSpeed").toDouble(1.));
        auto* leViscTrans=makeCalcEdit(visc.translation,"N·s/mm",true,foldFric);
        auto* leViscRot=makeCalcEdit(visc.rotation,"N·mm·s/rad",true,foldFric);
        chkFriction->setObjectName("mxJointFrictionEnabled");
        leMuStatic->setObjectName("mxJointStaticFriction");
        leMuDyn->setObjectName("mxJointKineticFriction");
        leFricRad->setObjectName("mxJointFrictionRadius");
        leTransition->setObjectName("mxJointTransitionSpeed");
        leViscTrans->setObjectName("mxJointTranslationDamping");
        leViscRot->setObjectName("mxJointRotationDamping");
        leMuStatic->setToolTip("静摩擦约束需选用投影逐次超松弛求解器和线性化隐式欧拉。其他组合使用连续滑动摩擦。");
        leFricRad->setToolTip("用于将摩擦力换算为绕基本体局部 Z 轴的摩擦力矩。");
        leTransition->setToolTip("干摩擦从低速过渡到滑动时的特征速度。转动按摩擦半径处的线速度计算。使用静摩擦约束时不生效。");
        leViscTrans->setToolTip("轴向相对速度每增加 1 mm/s，黏性阻力增加的牛顿数。");
        leViscRot->setToolTip("相对角速度每增加 1 rad/s，黏性阻力矩增加的牛顿毫米数。");
        foldFric->addRow("过渡速度:",leTransition);
        foldFric->addRow("平动阻尼:",leViscTrans);
        foldFric->addRow("转动阻尼:",leViscRot);
        panel->addSection(foldFric);

        // 10) 限位（默认展开，仅旋转副/移动副显示；上下限缓冲区、刚度、阻尼全部独立成行）
        auto* foldLimit = new MechMainWindow::FoldSection(QStringLiteral("限位"), panel->bodyWidget());
        const QJsonObject limObj = row.value(QStringLiteral("limit")).toObject();
        auto* chkLimit    = new QCheckBox(QStringLiteral("启用限位"), foldLimit);
        chkLimit->setChecked(limObj.value(QStringLiteral("enabled")).toBool(false));
        auto* chkLowEn    = new QCheckBox(QStringLiteral("启用下限"), foldLimit);
        chkLowEn->setChecked(limObj.value(QStringLiteral("lowerEnabled")).toBool(false));
        auto* leLimLow    = makeCalcEdit(limObj.value(QStringLiteral("lowerValue")).toDouble(0.0), QStringLiteral("°"), false, foldLimit);
        auto* chkHighEn   = new QCheckBox(QStringLiteral("启用上限"), foldLimit);
        chkHighEn->setChecked(limObj.value(QStringLiteral("upperEnabled")).toBool(false));
        auto* leLimHigh   = makeCalcEdit(limObj.value(QStringLiteral("upperValue")).toDouble(0.0), QStringLiteral("°"), false, foldLimit);
        auto* chkSoftOnly = new QCheckBox(QStringLiteral("仅使用软限位"), foldLimit);
        chkSoftOnly->setChecked(limObj.value(QStringLiteral("penaltyOnly")).toBool(false));

        auto* leLowCush   = makeCalcEdit(limObj.value(QStringLiteral("lowerCushion")).toDouble(0.0),      QStringLiteral("°"), true, foldLimit);
        auto* leHighCush  = makeCalcEdit(limObj.value(QStringLiteral("upperCushion")).toDouble(0.0),      QStringLiteral("°"), true, foldLimit);
        auto* leLowK      = makeCalcEdit(limObj.value(QStringLiteral("lowerStiffness")).toDouble(1000.0), QStringLiteral("N·mm/°"), true, foldLimit);
        auto* leHighK     = makeCalcEdit(limObj.value(QStringLiteral("upperStiffness")).toDouble(1000.0), QStringLiteral("N·mm/°"), true, foldLimit);
        auto* leLowC      = makeCalcEdit(limObj.value(QStringLiteral("lowerDamping")).toDouble(10.0),     QStringLiteral("N·mm·s/°"), true, foldLimit);
        auto* leHighC     = makeCalcEdit(limObj.value(QStringLiteral("upperDamping")).toDouble(10.0),     QStringLiteral("N·mm·s/°"), true, foldLimit);

        foldLimit->addRow(chkLimit);
        foldLimit->addRow(chkLowEn);
        foldLimit->addRow(QStringLiteral("下限:"),       leLimLow);
        foldLimit->addRow(chkHighEn);
        foldLimit->addRow(QStringLiteral("上限:"),       leLimHigh);
        foldLimit->addRow(chkSoftOnly);
        foldLimit->addRow(QStringLiteral("下限缓冲区:"), leLowCush);
        foldLimit->addRow(QStringLiteral("上限缓冲区:"), leHighCush);
        foldLimit->addRow(QStringLiteral("下限刚度:"),   leLowK);
        foldLimit->addRow(QStringLiteral("上限刚度:"),   leHighK);
        foldLimit->addRow(QStringLiteral("下限阻尼:"),   leLowC);
        foldLimit->addRow(QStringLiteral("上限阻尼:"),   leHighC);
        panel->addSection(foldLimit);

        auto setAlarmText = attachDynamicAlarmSection(panel);

        auto refreshJoint3DHighlights = [=] {
            const int aId = comboInt(cmbActionBody, -1);
            const int bId = comboInt(cmbBaseBody, -1);
            highlightDualBodiesInViewport(aId, bId);
            // 1:1 对齐原版 mMotionJointPanel ("jointPoint" size=10.0 px, pointA=RGB(255,128,0))：
            // 面板编辑期间连接原点圆盘始终与三维运动副符号同步叠加显示，并在 ptOrigin 激活时自动切换为 #1890FF 拾取高亮圆点
            if (cmbType->currentData().toString() != QLatin1String("CurveOnCurve"))
                setPanelTransientMarkers({MxRender::TransientPointMarker3D{ptOrigin->coordinate(), QColor(255, 128, 0), 5.0f}});
            else
                setPanelTransientMarkers({});
        };

        auto syncJointDynamicUi = [=] {
            const QString jt = cmbType->currentData().toString();
            const bool isUniv     = (jt == QLatin1String("Universal"));
            const bool isPerpOrCv = (jt == QLatin1String("Perpendicular") || jt == QLatin1String("ConstantVelocity"));
            const bool isPtSurf   = (jt == QLatin1String("PointOnSurface"));
            const bool isPtCurv   = (jt == QLatin1String("PointOnCurve"));
            const bool isCurvCurv = (jt == QLatin1String("CurveOnCurve"));
            const bool isHighPair = (isPtSurf || isPtCurv || isCurvCurv);
            const bool isBasic    = (!isUniv && !isPerpOrCv && !isHighPair);
            const bool isScrew    = (jt == QLatin1String("Screw"));
            const bool isTrans    = (jt == QLatin1String("Translational"));
            const bool isRev      = (jt == QLatin1String("Revolute"));
            const bool isCyl      = (jt == QLatin1String("Cylindrical"));

            foldAction->setRowVisible(cmbOriginMode, !isCurvCurv);
            ptOrigin->setVisible(!isCurvCurv);
            dirBasic->setVisible(isBasic);
            dirUnivSpinA->setVisible(isUniv);
            dirUnivCrossA->setVisible(isUniv);
            dirBodyVecA->setVisible(isPerpOrCv);
            foldAction->refreshLayout();

            dirUnivSpinB->setVisible(isUniv);
            dirUnivCrossB->setVisible(isUniv);
            dirBodyVecB->setVisible(isPerpOrCv);
            foldBase->refreshLayout();

            foldSurf->setVisible(isPtSurf);
            foldCurve->setVisible(isPtCurv);
            foldCcAct->setVisible(isCurvCurv);
            foldCcBase->setVisible(isCurvCurv);
            foldScrew->setVisible(isScrew);

            const bool hasFric=isRev || isTrans || isCyl;
            foldFric->setVisible(hasFric);
            foldFric->setRowVisible(chkFriction,hasFric);
            foldFric->setRowVisible(leMuStatic,hasFric);
            foldFric->setRowVisible(leMuDyn,hasFric);
            foldFric->setRowVisible(leFricRad,isRev || isCyl);
            const bool fricOn=hasFric && chkFriction->isChecked();
            leMuStatic->setEnabled(fricOn);
            leMuDyn->setEnabled(fricOn);
            leFricRad->setEnabled(fricOn);
            leTransition->setEnabled(fricOn);
            foldFric->setRowVisible(leViscTrans,isTrans || isCyl);
            foldFric->setRowVisible(leViscRot,isRev || isCyl);
            leViscTrans->setEnabled(fricOn && (isTrans || isCyl));
            leViscRot->setEnabled(fricOn && (isRev || isCyl));
            foldFric->refreshLayout();

            const bool hasLim = (isRev || isTrans);
            foldLimit->setVisible(hasLim);
            const QString posUnit = isTrans ? QStringLiteral("mm")     : QStringLiteral("°");
            const QString kUnit   = isTrans ? QStringLiteral("N/mm")   : QStringLiteral("N·mm/°");
            const QString cUnit   = isTrans ? QStringLiteral("N·s/mm") : QStringLiteral("N·mm·s/°");
            leLimLow->setUnit(posUnit);
            leLimHigh->setUnit(posUnit);
            leLowCush->setUnit(posUnit);
            leHighCush->setUnit(posUnit);
            leLowK->setUnit(kUnit);
            leHighK->setUnit(kUnit);
            leLowC->setUnit(cUnit);
            leHighC->setUnit(cUnit);

            const bool limOn = chkLimit->isChecked();
            chkLowEn->setEnabled(limOn);
            leLimLow->setEnabled(limOn && chkLowEn->isChecked());
            chkHighEn->setEnabled(limOn);
            leLimHigh->setEnabled(limOn && chkHighEn->isChecked());
            chkSoftOnly->setEnabled(limOn);
            for (auto* w : {leLowCush, leHighCush, leLowK, leHighK, leLowC, leHighC})
                w->setEnabled(limOn);

        };

        auto commitJointLive = [=] {
            const QString jt   = cmbType->currentData().toString();
            const int actionId = comboInt(cmbActionBody, -1);
            const int baseId   = comboInt(cmbBaseBody, -1);
            refreshJoint3DHighlights();

            QVector3D primaryAxis = dirBasic->direction();
            QVector3D secondAxis  = initAxis2;
            if (jt == QLatin1String("Universal"))
            {
                primaryAxis = dirUnivSpinA->direction();
                secondAxis  = dirUnivCrossA->direction();
            }
            else if (jt == QLatin1String("Perpendicular") || jt == QLatin1String("ConstantVelocity"))
            {
                primaryAxis = dirBodyVecA->direction();
                secondAxis  = dirBodyVecB->direction();
            }

            QJsonObject updated = m_motionDoc.entity(QStringLiteral("joints"), jointId);
            if (updated.isEmpty()) updated = row;
            if (updated.value(QStringLiteral("name")).toString().trimmed().isEmpty())
                updated[QStringLiteral("name")] = QStringLiteral("运动副_%1").arg(jointId + 1);
            updated[QStringLiteral("jointType")]      = jt;
            updated[QStringLiteral("actionBodyId")]   = actionId;
            updated[QStringLiteral("baseBodyId")]     = baseId;
            updated[QStringLiteral("originSnapMode")] = cmbOriginMode->currentIndex();
            updated[QStringLiteral("origin")]         = makeVec3Json(ptOrigin->coordinate());
            updated[QStringLiteral("axis")]           = makeVec3Json(primaryAxis);
            rememberPickedPoint(updated,"origin",m_host.assemblyDoc,m_motionDoc,ptOrigin,primaryAxis);
            if (jt=="PointOnSurface") rememberPickedFeatures(updated,"surfaceFaceIds",m_host.assemblyDoc,m_motionDoc,pickSurface);
            if (jt=="PointOnCurve") rememberPickedFeatures(updated,"curveEdgeIds",m_host.assemblyDoc,m_motionDoc,pickCurve);
            if (jt=="CurveOnCurve") {
                rememberPickedFeatures(updated,"curveEdgeIds",m_host.assemblyDoc,m_motionDoc,pickCcAct);
                rememberPickedFeatures(updated,"curveJEdgeIds",m_host.assemblyDoc,m_motionDoc,pickCcBase);
            }
            auto refs=updated.value("cadReferences").toObject();
            if (jt!="PointOnSurface") refs.remove("surfaceFaceIds");
            if (jt!="PointOnCurve" && jt!="CurveOnCurve") refs.remove("curveEdgeIds");
            if (jt!="CurveOnCurve") refs.remove("curveJEdgeIds");
            if (refs.isEmpty()) updated.remove("cadReferences"); else updated["cadReferences"]=refs;
            updated[QStringLiteral("secondAxis")]     = makeVec3Json(secondAxis);
            if (jt == QLatin1String("Universal"))
            {
                updated[QStringLiteral("baseSpinAxis")]  = makeVec3Json(dirUnivSpinB->direction());
                updated[QStringLiteral("baseCrossAxis")] = makeVec3Json(dirUnivCrossB->direction());
            }
            updated[QStringLiteral("lead")]           = leLead->value();
            updated[QStringLiteral("allowSliding")]   = chkAllowSliding->isChecked();
            auto friction=updated.value("friction").toObject();
            if (!friction.contains("id")) friction["id"]=jointId;
            if (!friction.contains("name")) friction["name"]=QStringLiteral("摩擦_%1").arg(jointId+1);
            friction["enabled"]=chkFriction->isChecked() && (jt=="Revolute" || jt=="Translational" || jt=="Cylindrical");
            const auto storeValue=[](QJsonObject& dst,const QString& key,double value) {
                const auto old=dst.value(key);
                if (!old.isDouble() || !qFuzzyCompare(old.toDouble(),value)) dst[key]=value;
            };
            storeValue(friction,"staticCoefficient",leMuStatic->value());
            storeValue(friction,"kineticCoefficient",leMuDyn->value());
            storeValue(friction,"effectiveRadius",leFricRad->value());
            storeValue(friction,"transitionSpeed",leTransition->value());
            storeValue(friction,"translationDamping",leViscTrans->value());
            storeValue(friction,"rotationDamping",leViscRot->value());
            updated["friction"]=friction;
            updated[QStringLiteral("limit")] = QJsonObject{
                {QStringLiteral("id"),             jointId},
                {QStringLiteral("name"),           QStringLiteral("限位_%1").arg(jointId + 1)},
                {QStringLiteral("enabled"),        chkLimit->isChecked()},
                {QStringLiteral("lowerEnabled"),   chkLowEn->isChecked()},
                {QStringLiteral("lowerValue"),     leLimLow->value()},
                {QStringLiteral("upperEnabled"),   chkHighEn->isChecked()},
                {QStringLiteral("upperValue"),     leLimHigh->value()},
                {QStringLiteral("lowerStiffness"), leLowK->value()},
                {QStringLiteral("upperStiffness"), leHighK->value()},
                {QStringLiteral("lowerDamping"),   leLowC->value()},
                {QStringLiteral("upperDamping"),   leHighC->value()},
                {QStringLiteral("lowerCushion"),   leLowCush->value()},
                {QStringLiteral("upperCushion"),   leHighCush->value()},
                {QStringLiteral("penaltyOnly"),    chkSoftOnly->isChecked()}
            };
            updated.remove(QStringLiteral("limits"));
            updated.remove(QStringLiteral("pitch"));

            if (!pickSurface->hits().empty())
            {
                QJsonArray fArr;
                for (uint32_t fi : pickSurface->subIndicesForPrimaryNode())
                    fArr.append(static_cast<int>(fi));
                updated[QStringLiteral("surfaceFaceIds")] = fArr;
                lblSurfCount->setText(QStringLiteral("已选 %1 个面").arg(fArr.size()));
            }
            if (!pickCurve->hits().empty())
            {
                QJsonArray eArr;
                for (uint32_t ei : pickCurve->subIndicesForPrimaryNode())
                    eArr.append(static_cast<int>(ei));
                updated[QStringLiteral("curveEdgeIds")] = eArr;
                lblCurveCount->setText(QStringLiteral("已选 %1 条边").arg(eArr.size()));
            }
            if (!pickCcAct->hits().empty())
            {
                QJsonArray eArr;
                for (uint32_t ei : pickCcAct->subIndicesForPrimaryNode())
                    eArr.append(static_cast<int>(ei));
                updated[QStringLiteral("curveEdgeIds")] = eArr;
                lblCcActCount->setText(QStringLiteral("已选 %1 条边").arg(eArr.size()));
            }
            if (!pickCcBase->hits().empty())
            {
                QJsonArray eArrJ;
                for (uint32_t ei : pickCcBase->subIndicesForPrimaryNode())
                    eArrJ.append(static_cast<int>(ei));
                updated[QStringLiteral("curveJEdgeIds")] = eArrJ;
                lblCcBaseCount->setText(QStringLiteral("已选 %1 条边").arg(eArrJ.size()));
            }

            setAlarmText(computeEntityValidationIssue(QStringLiteral("joints"), updated));
            upsertMotionEntityLive(QStringLiteral("joints"), updated);
            refreshJoint3DHighlights();
        };

        connect(cmbOriginMode, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int idx) {
            ptOrigin->setOriginSnapMode(idx == 1
                ? MxUi::MxPointPickerWidget::OriginSnapMode::GeometricCenter
                : MxUi::MxPointPickerWidget::OriginSnapMode::ArcOrAxisCenter);
            commitJointLive();
        });

        connect(cmbType, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            syncJointDynamicUi();
            commitJointLive();
            const QString jt = cmbType->currentData().toString();
            if (jt == QLatin1String("PointOnSurface"))      pickSurface->activatePick();
            else if (jt == QLatin1String("PointOnCurve"))   pickCurve->activatePick();
            else if (jt == QLatin1String("CurveOnCurve"))   pickCcAct->activatePick();
            else                                            ptOrigin->activatePick();
        });

        connect(cmbActionBody, &MxMotionBodyPickerWidget::bodyIdChanged, panel, [=](int) { commitJointLive(); });
        connect(cmbBaseBody,   &MxMotionBodyPickerWidget::bodyIdChanged, panel, [=](int) { commitJointLive(); });
        connect(ptOrigin,      &MxUi::MxPointPickerWidget::coordinateChanged, panel, [=](const QVector3D&) { commitJointLive(); });
        connect(ptOrigin,      &MxUi::MxPointPickerWidget::pointPicked, panel, [=](const MxGeo::SmartPickHit& hit, const QVector3D&) {
            if (m_host.assemblyDoc)
            {
                const auto seed = MxMotionCore::MxNextMotionBridge::resolvePickToMotionSeed(*m_host.assemblyDoc, m_motionDoc, hit);
                if (seed.valid)
                {
                    if (comboInt(cmbActionBody, -1) < 0 && seed.bodyId >= 0)
                        cmbActionBody->setBodyId(seed.bodyId, false);
                    if (seed.axisDir.lengthSquared() > 0.1f)
                    {
                        dirBasic->setDirectionVectorMode(seed.axisDir);
                        dirUnivSpinA->setDirectionVectorMode(seed.axisDir);
                        dirBodyVecA->setDirectionVectorMode(seed.axisDir);
                    }
                }
            }
            commitJointLive();
        });

        for (auto* dp : {dirBasic, dirUnivSpinA, dirUnivCrossA, dirBodyVecA, dirUnivSpinB, dirUnivCrossB, dirBodyVecB})
            connect(dp, &MxUi::MxDirectionPickerWidget::directionChanged, panel, [=](const QVector3D&) { commitJointLive(); });

        connect(leLead,          &QLineEdit::editingFinished, panel, commitJointLive);
        connect(pickSurface,     &MxUi::MxTopoPickRowWidget::hitsChanged, panel, commitJointLive);
        connect(pickCurve,       &MxUi::MxTopoPickRowWidget::hitsChanged, panel, commitJointLive);
        connect(pickCcAct,       &MxUi::MxTopoPickRowWidget::hitsChanged, panel, [=] {
            commitJointLive();
            if (!pickCcAct->hits().empty() && pickCcBase->hits().empty())
                pickCcBase->activatePick();
        });
        connect(pickCcBase,      &MxUi::MxTopoPickRowWidget::hitsChanged, panel, commitJointLive);
        connect(chkAllowSliding, &QCheckBox::toggled, panel, [=](bool) { commitJointLive(); });

        for (auto* chk : {chkFriction, chkLimit, chkLowEn, chkHighEn, chkSoftOnly})
        {
            connect(chk, &QCheckBox::toggled, panel, [=](bool) {
                syncJointDynamicUi();
                commitJointLive();
            });
        }
        for (auto* ed : {leMuStatic, leMuDyn, leFricRad, leLimLow, leLimHigh, leLowCush, leHighCush, leLowK, leHighK, leLowC, leHighC, leTransition, leViscTrans, leViscRot})
            connect(ed, &QLineEdit::editingFinished, panel, commitJointLive);

        panel->setTeardownCallback([this, panel] {
            MxUi::MxPickTargetHub::instance().deactivateReceiver(panel);
            clearPanelTransientHighlights();
            m_activeEditCollection.clear();
            m_activeEditEntityId = -1;
            m_activePanelPickReceiver = nullptr;
            syncViewportSymbolsAndPostFrame();
        });

        syncJointDynamicUi();
        setAlarmText(computeEntityValidationIssue(QStringLiteral("joints"), row));
        refreshJoint3DHighlights();
        {
            const QString initJt = cmbType->currentData().toString();
            if (initJt == QLatin1String("PointOnSurface"))      pickSurface->activatePick();
            else if (initJt == QLatin1String("PointOnCurve"))   pickCurve->activatePick();
            else if (initJt == QLatin1String("CurveOnCurve"))   pickCcAct->activatePick();
            else                                                ptOrigin->activatePick();
        }
        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    // =========================================================================
    // 2. 齿轮 / 齿轮齿条 / 绳索耦合副面板（1:1 还原原版 mMotionCouplingPanel + 啮合相位扩展）
    //    5 个分组：基本属性 -> 运动副 1 -> 运动副 2 -> 参数 -> 三维啮合与相位
    // =========================================================================
    void MxMotionWorkbench::openCouplingEditorPanel(int couplingId)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        QJsonObject row = m_motionDoc.entity(QStringLiteral("couplings"), couplingId);
        if (row.isEmpty())
            return;

        panelHost->unEditInfoWindow();
        m_activeTreeFolderKey.clear();
        m_activeEditCollection = QStringLiteral("couplings");
        m_activeEditEntityId = couplingId;
        MotionOcc::completeNativeTypedRecord(row, QStringLiteral("couplings"), m_motionDoc);
        syncViewportSymbolsAndPostFrame();

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("创建/编辑耦合副"), false);
        panel->setObjectName(QStringLiteral("mMotionCouplingPanel"));
        panel->setHeaderBarVisible(false);
        panel->setCommitBarVisible(false);

        const QString cType = row.value(QStringLiteral("couplingType")).toString(QStringLiteral("Gear"));
        const bool isRack  = (cType == QLatin1String("GearRack"));
        const bool isCable = (cType == QLatin1String("Cable"));
        const QString cTypeCn = isRack ? QStringLiteral("齿轮齿条")
                              : (isCable ? QStringLiteral("绳索耦合") : QStringLiteral("齿轮副"));

        // 1) 基本属性（只读耦合类型标签）
        auto* foldBasic = new MechMainWindow::FoldSection(QStringLiteral("基本属性"), panel->bodyWidget());
        auto* lblType = new QLabel(cTypeCn, foldBasic);
        foldBasic->addRow(QStringLiteral("耦合类型:"), lblType);
        panel->addSection(foldBasic);

        auto populateFilteredJointCombo = [&](QComboBox* cmb, const QString& allowedJt, int selectedId) {
            cmb->clear();
            cmb->addItem(QStringLiteral("未选择"), -1);
            for (const auto& v : m_motionDoc.collection(QStringLiteral("joints")))
            {
                const QJsonObject jo = v.toObject();
                const int jid = jo.value(QStringLiteral("id")).toInt(-1);
                const QString jt = jo.value(QStringLiteral("jointType")).toString(QStringLiteral("Revolute"));
                if (jt != allowedJt && jid != selectedId)
                    continue;
                const QString nm = jo.value(QStringLiteral("name")).toString(QStringLiteral("运动副_%1").arg(jid + 1));
                cmb->addItem(nm, jid);
            }
            const int idx = cmb->findData(selectedId);
            cmb->setCurrentIndex(idx >= 0 ? idx : 0);
        };

        // 2) 运动副 1（按耦合类型严格过滤：齿轮/齿条仅旋转副，绳索仅移动副）
        auto* foldJ1 = new MechMainWindow::FoldSection(QStringLiteral("运动副 1"), panel->bodyWidget());
        auto* cmbJoint1 = new QComboBox(foldJ1);
        populateFilteredJointCombo(cmbJoint1,
                                   isCable ? QStringLiteral("Translational") : QStringLiteral("Revolute"),
                                   row.value(QStringLiteral("firstJointId")).toInt(-1));
        foldJ1->addRow(QStringLiteral("选择运动副:"), cmbJoint1);
        panel->addSection(foldJ1);

        // 3) 运动副 2（齿轮副仅旋转副，齿轮齿条/绳索仅移动副）
        auto* foldJ2 = new MechMainWindow::FoldSection(QStringLiteral("运动副 2"), panel->bodyWidget());
        auto* cmbJoint2 = new QComboBox(foldJ2);
        populateFilteredJointCombo(cmbJoint2,
                                   (isRack || isCable) ? QStringLiteral("Translational") : QStringLiteral("Revolute"),
                                   row.value(QStringLiteral("secondJointId")).toInt(-1));
        foldJ2->addRow(QStringLiteral("选择运动副:"), cmbJoint2);
        panel->addSection(foldJ2);

        // 4) 参数（按类型呈现专属字段）
        auto* foldParam = new MechMainWindow::FoldSection(QStringLiteral("参数"), panel->bodyWidget());
        const double initRatio = row.contains(QStringLiteral("gearRatio"))
            ? row.value(QStringLiteral("gearRatio")).toDouble(1.0)
            : row.value(QStringLiteral("ratio")).toDouble(1.0);

        auto* leRackRadius = makeCalcEdit(std::max(1.0e-3, row.value(QStringLiteral("radius")).toDouble(20.0)),
                                          QStringLiteral("mm"), true, foldParam);
        auto* spGearRatio = new QDoubleSpinBox(foldParam);
        spGearRatio->setRange(-1.0e6, 1.0e6);
        spGearRatio->setDecimals(4);
        spGearRatio->setSingleStep(0.1);
        spGearRatio->setValue(std::abs(initRatio) < 1.0e-9 ? 1.0 : initRatio);

        auto* spCableRatio = new QDoubleSpinBox(foldParam);
        spCableRatio->setRange(-1.0e6, 1.0e6);
        spCableRatio->setDecimals(6);
        spCableRatio->setSingleStep(0.1);
        spCableRatio->setValue(std::abs(initRatio) < 1.0e-9 ? 1.0 : std::abs(initRatio));
        auto* chkCableRev = new QCheckBox(QStringLiteral("反向传动"), foldParam);
        chkCableRev->setChecked(row.value(QStringLiteral("reverseDirection")).toBool(initRatio < 0.0));

        if (isRack)
        {
            foldParam->addRow(QStringLiteral("齿轮半径:"), leRackRadius);
            spGearRatio->setVisible(false);
            spCableRatio->setVisible(false);
            chkCableRev->setVisible(false);
        }
        else if (isCable)
        {
            foldParam->addRow(QStringLiteral("位移比:"), spCableRatio);
            foldParam->addRow(QStringLiteral("反向:"),   chkCableRev);
            leRackRadius->setVisible(false);
            spGearRatio->setVisible(false);
        }
        else
        {
            foldParam->addRow(QStringLiteral("传动比:"), spGearRatio);
            leRackRadius->setVisible(false);
            spCableRatio->setVisible(false);
            chkCableRev->setVisible(false);
        }
        panel->addSection(foldParam);

        // 5) 三维啮合与相位（仅齿轮副与齿轮齿条显示，绳索耦合隐藏）
        auto* foldMesh = new MechMainWindow::FoldSection(QStringLiteral("三维啮合与相位"), panel->bodyWidget());
        auto* leAlpha = makeCalcEdit(row.value(QStringLiteral("pressureAngleDeg")).toDouble(20.0), QStringLiteral("°"), true, foldMesh);
        auto* leBeta  = makeCalcEdit(row.value(QStringLiteral("helixAngleDeg")).toDouble(0.0),     QStringLiteral("°"), false, foldMesh);
        auto* lePhase = makeCalcEdit(row.value(QStringLiteral("phaseDeg")).toDouble(0.0),          QStringLiteral("°"), false, foldMesh);
        auto* chkEnforcePhase = new QCheckBox(QStringLiteral("强制保持啮合相位"), foldMesh);
        chkEnforcePhase->setChecked(row.value(QStringLiteral("checkPhase")).toBool(false));
        foldMesh->addRow(QStringLiteral("压力角 α:"), leAlpha);
        foldMesh->addRow(QStringLiteral("螺旋角 β:"), leBeta);
        foldMesh->addRow(QStringLiteral("啮合相位:"), lePhase);
        foldMesh->addRow(chkEnforcePhase);
        foldMesh->setVisible(!isCable);
        panel->addSection(foldMesh);

        auto setAlarmText = attachDynamicAlarmSection(panel);

        auto refreshCoupling3DHighlight = [=] {
            const int j1 = comboInt(cmbJoint1, -1);
            const int j2 = comboInt(cmbJoint2, -1);
            const QJsonObject jo1 = (j1 >= 0) ? m_motionDoc.entity(QStringLiteral("joints"), j1) : QJsonObject{};
            const QJsonObject jo2 = (j2 >= 0) ? m_motionDoc.entity(QStringLiteral("joints"), j2) : QJsonObject{};
            const int b1 = jo1.value(QStringLiteral("actionBodyId")).toInt(-1);
            const int b2 = jo2.value(QStringLiteral("actionBodyId")).toInt(-1);
            highlightDualBodiesInViewport(b1, b2);
            std::vector<MxRender::TransientPointMarker3D> pts;
            if (!jo1.isEmpty())
                pts.push_back({readVec3Json(jo1.value(QStringLiteral("origin"))), QColor(255, 128, 0), 4.6f});
            if (!jo2.isEmpty())
                pts.push_back({readVec3Json(jo2.value(QStringLiteral("origin"))), QColor(255, 0, 255), 4.6f});
            setPanelTransientMarkers(pts);
        };

        auto commitCouplingLive = [=] {
            const int j1 = comboInt(cmbJoint1, -1);
            const int j2 = comboInt(cmbJoint2, -1);
            refreshCoupling3DHighlight();

            double rVal = spGearRatio->value();
            if (isCable)
                rVal = chkCableRev->isChecked() ? -std::abs(spCableRatio->value()) : std::abs(spCableRatio->value());
            if (std::abs(rVal) < 1.0e-9)
                rVal = 1.0;

            QJsonObject updated = m_motionDoc.entity(QStringLiteral("couplings"), couplingId);
            if (updated.isEmpty()) updated = row;
            if (updated.value(QStringLiteral("name")).toString().trimmed().isEmpty())
                updated[QStringLiteral("name")] = QStringLiteral("%1_%2").arg(cTypeCn).arg(couplingId + 1);
            updated[QStringLiteral("couplingType")]     = cType;
            updated[QStringLiteral("firstJointId")]     = j1;
            updated[QStringLiteral("secondJointId")]    = j2;
            updated[QStringLiteral("gearRatio")]        = rVal;
            updated[QStringLiteral("ratio")]            = rVal;
            updated[QStringLiteral("radius")]           = leRackRadius->value();
            updated[QStringLiteral("reverseDirection")] = isCable ? chkCableRev->isChecked() : (rVal < 0.0);
            updated[QStringLiteral("pressureAngleDeg")] = leAlpha->value();
            updated[QStringLiteral("helixAngleDeg")]    = leBeta->value();
            updated[QStringLiteral("phaseDeg")]         = lePhase->value();
            updated[QStringLiteral("checkPhase")]       = chkEnforcePhase->isChecked();

            setAlarmText(computeEntityValidationIssue(QStringLiteral("couplings"), updated));
            if (j1 < 0 || j2 < 0)
                return;
            upsertMotionEntityLive(QStringLiteral("couplings"), updated);
        };

        connect(cmbJoint1, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { commitCouplingLive(); });
        connect(cmbJoint2, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) { commitCouplingLive(); });
        connect(leRackRadius, &QLineEdit::editingFinished, panel, commitCouplingLive);
        connect(spGearRatio,  qOverload<double>(&QDoubleSpinBox::valueChanged), panel, [=](double) { commitCouplingLive(); });
        connect(spCableRatio, qOverload<double>(&QDoubleSpinBox::valueChanged), panel, [=](double) { commitCouplingLive(); });
        connect(chkCableRev,  &QCheckBox::toggled, panel, [=](bool) { commitCouplingLive(); });
        for (auto* ed : {leAlpha, leBeta, lePhase})
            connect(ed, &QLineEdit::editingFinished, panel, commitCouplingLive);
        connect(chkEnforcePhase, &QCheckBox::toggled, panel, [=](bool) { commitCouplingLive(); });

        panel->setTeardownCallback([this] {
            clearPanelTransientHighlights();
            m_activeEditCollection.clear();
            m_activeEditEntityId = -1;
        });

        setAlarmText(computeEntityValidationIssue(QStringLiteral("couplings"), row));
        refreshCoupling3DHighlight();
        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    // =========================================================================
    // 3. 运动副驱动面板（1:1 还原原版 mMotionDrivePanel + 执行器限制扩展）
    //    4 个分组：驱动目标 -> 驱动属性 -> 驱动激励（常数值 / 函数表达式 / 函数模板 / 表格） -> 执行器限制
    // =========================================================================
    void MxMotionWorkbench::openDriveEditorPanel(int driveId)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        QJsonObject row = m_motionDoc.entity(QStringLiteral("drives"), driveId);
        if (row.isEmpty())
            return;

        panelHost->unEditInfoWindow();
        m_activeEditCollection = QStringLiteral("drives");
        m_activeEditEntityId = driveId;
        MotionOcc::completeNativeTypedRecord(row, QStringLiteral("drives"), m_motionDoc);

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("创建/编辑驱动"), false);
        panel->setObjectName(QStringLiteral("mMotionDrivePanel"));
        panel->setHeaderBarVisible(false);
        panel->setCommitBarVisible(false);

        // 1) 驱动目标
        auto* foldTarget = new MechMainWindow::FoldSection(QStringLiteral("驱动目标"), panel->bodyWidget());
        auto* cmbTargetType = new QComboBox(foldTarget);
        cmbTargetType->addItem(QStringLiteral("运动副"));
        cmbTargetType->setEnabled(false);

        auto* cmbJoint = new QComboBox(foldTarget);
        cmbJoint->addItem(QStringLiteral("未选择"), -1);
        const int savedJointId = row.value(QStringLiteral("targetJointId")).toInt(-1);
        for (const auto& v : m_motionDoc.collection(QStringLiteral("joints")))
        {
            const QJsonObject jo = v.toObject();
            const int jid = jo.value(QStringLiteral("id")).toInt(-1);
            const QString jt = jo.value(QStringLiteral("jointType")).toString(QStringLiteral("Revolute"));
            if (jt != QLatin1String("Revolute") && jt != QLatin1String("Translational") &&
                jt != QLatin1String("Cylindrical") && jt != QLatin1String("Screw") && jid != savedJointId)
            {
                continue;
            }
            cmbJoint->addItem(jo.value(QStringLiteral("name")).toString(QStringLiteral("运动副_%1").arg(jid + 1)), jid);
        }
        const int jIdx = cmbJoint->findData(savedJointId);
        cmbJoint->setCurrentIndex(jIdx >= 0 ? jIdx : 0);

        foldTarget->addRow(QStringLiteral("目标类型:"), cmbTargetType);
        foldTarget->addRow(QStringLiteral("选择目标:"), cmbJoint);
        panel->addSection(foldTarget);

        // 2) 驱动属性（运动方向 + 4 项控制模式：位置/速度/力/力矩）
        auto* foldAttr = new MechMainWindow::FoldSection(QStringLiteral("驱动属性"), panel->bodyWidget());
        auto* cmbMotionDir = new QComboBox(foldAttr);
        cmbMotionDir->addItem(QStringLiteral("平动"), QStringLiteral("Translation"));
        cmbMotionDir->addItem(QStringLiteral("转动"), QStringLiteral("Rotation"));
        const int mdIdx = cmbMotionDir->findData(row.value(QStringLiteral("motionType")).toString(QStringLiteral("Rotation")));
        if (mdIdx >= 0) cmbMotionDir->setCurrentIndex(mdIdx);

        auto* cmbCtrlMode = new QComboBox(foldAttr);
        cmbCtrlMode->addItem(QStringLiteral("位置"), QStringLiteral("Position"));
        cmbCtrlMode->addItem(QStringLiteral("速度"), QStringLiteral("Velocity"));
        cmbCtrlMode->addItem(QStringLiteral("力"),   QStringLiteral("Force"));
        cmbCtrlMode->addItem(QStringLiteral("力矩"), QStringLiteral("Torque"));
        const QString savedCtrl = row.value(QStringLiteral("controlMode")).toString(QStringLiteral("Velocity"));
        const int cmIdx = cmbCtrlMode->findData(savedCtrl);
        if (cmIdx >= 0) cmbCtrlMode->setCurrentIndex(cmIdx);

        foldAttr->addRow(QStringLiteral("运动方向:"), cmbMotionDir);
        foldAttr->addRow(QStringLiteral("控制模式:"), cmbCtrlMode);
        panel->addSection(foldAttr);

        // 3) 驱动激励（常数值 / 函数表达式 / 函数模板 / 表格）
        auto* foldExcite = new MechMainWindow::FoldSection(QStringLiteral("驱动激励"), panel->bodyWidget());
        auto* cmbInputMode = new QComboBox(foldExcite);
        cmbInputMode->addItem(QStringLiteral("常数值"),     QStringLiteral("Constant"));
        cmbInputMode->addItem(QStringLiteral("函数表达式"), QStringLiteral("Expression"));
        cmbInputMode->addItem(QStringLiteral("函数模板"),   QStringLiteral("Template"));
        cmbInputMode->addItem(QStringLiteral("表格"),       QStringLiteral("Table"));

        const QString initExpr = row.value(QStringLiteral("expression")).toString(QStringLiteral("0"));
        const QString savedFuncType = row.value(QStringLiteral("functionType")).toString();
        bool isPureNumber = false;
        const double parsedNum = initExpr.toDouble(&isPureNumber);
        if (savedFuncType == QLatin1String("Table") || !row.value(QStringLiteral("tableX")).toArray().isEmpty())
            cmbInputMode->setCurrentIndex(3);
        else if (savedFuncType == QLatin1String("Template"))
            cmbInputMode->setCurrentIndex(2);
        else if (savedFuncType == QLatin1String("Constant") || isPureNumber)
            cmbInputMode->setCurrentIndex(0);
        else
            cmbInputMode->setCurrentIndex(1);

        auto* leConstVal = makeCalcEdit(isPureNumber ? parsedNum : row.value(QStringLiteral("constantValue")).toDouble(0.0),
                                        QString(), false, foldExcite);
        auto* exprBuilder = new MxUi::MxExprBuilderWidget(initExpr, foldExcite);
        attachModelFunctionEditor(exprBuilder, false, true);

        // 函数模板子面板（正弦/余弦/斜坡/阶跃/多项式）
        auto* tplHost = new QWidget(foldExcite);
        auto* tplLay = new QVBoxLayout(tplHost);
        tplLay->setContentsMargins(0, 0, 0, 0);
        tplLay->setSpacing(4);
        auto* tplGridWrap = new QWidget(tplHost);
        auto* tplGrid = new QGridLayout(tplGridWrap);
        tplGrid->setContentsMargins(0, 0, 0, 0);
        tplGrid->setHorizontalSpacing(6);
        tplGrid->setVerticalSpacing(4);

        auto* cmbTplKind = new QComboBox(tplGridWrap);
        cmbTplKind->addItem(QStringLiteral("正弦"),   0);
        cmbTplKind->addItem(QStringLiteral("余弦"),   1);
        cmbTplKind->addItem(QStringLiteral("斜坡"),   2);
        cmbTplKind->addItem(QStringLiteral("阶跃"),   3);
        cmbTplKind->addItem(QStringLiteral("多项式"), 4);

        QLabel* lblTplP[4] = {};
        MxFunctions::mCalcLineEdit* leTplP[4] = {};
        const double defTplVals[4] = {10.0, 1.0, 0.0, 0.0};
        tplGrid->addWidget(new QLabel(QStringLiteral("函数模板:"), tplGridWrap), 0, 0);
        tplGrid->addWidget(cmbTplKind, 0, 1);
        for (int i = 0; i < 4; ++i)
        {
            lblTplP[i] = new QLabel(QStringLiteral("参数:"), tplGridWrap);
            leTplP[i]  = makeCalcEdit(defTplVals[i], QString(), false, tplGridWrap);
            tplGrid->addWidget(lblTplP[i], i + 1, 0);
            tplGrid->addWidget(leTplP[i],  i + 1, 1);
        }
        tplGrid->setColumnStretch(1, 1);
        tplLay->addWidget(tplGridWrap);

        auto* lblTplFormula = new QLabel(tplHost);
        lblTplFormula->setWordWrap(true);
        lblTplFormula->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::textHex()));
        tplLay->addWidget(lblTplFormula);

        auto* btnPreviewTpl = new QPushButton(QStringLiteral("预览曲线"), tplHost);
        btnPreviewTpl->setFixedHeight(24);
        btnPreviewTpl->setToolTip(QStringLiteral("在底部函数与曲线停靠窗中预览当前驱动运动规律波形"));
        tplLay->addWidget(btnPreviewTpl, 0, Qt::AlignRight);

        // 表格子面板
        auto* tblHost = new QWidget(foldExcite);
        auto* tblLay  = new QVBoxLayout(tblHost);
        tblLay->setContentsMargins(0, 0, 0, 0);
        tblLay->setSpacing(4);
        auto* tblCurve = new MxTwoColumnCurveWidget(QStringLiteral("时间 t / s"), QStringLiteral("激励值"), tblHost);
        tblCurve->setFromJsonArrays(row.value(QStringLiteral("tableX")).toArray(),
                                    row.value(QStringLiteral("tableY")).toArray(),
                                    {0.0, 0.5, 1.0}, {0.0, 90.0, 180.0});
        auto* lblTblStatus = new QLabel(tblHost);
        lblTblStatus->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::successHex()));
        auto* btnPreviewTbl = new QPushButton(QStringLiteral("预览曲线"), tblHost);
        btnPreviewTbl->setFixedHeight(24);
        btnPreviewTbl->setToolTip(QStringLiteral("在底部函数与曲线停靠窗中预览当前离散采样驱动波形"));
        tblLay->addWidget(tblCurve);
        tblLay->addWidget(lblTblStatus);
        tblLay->addWidget(btnPreviewTbl, 0, Qt::AlignRight);

        foldExcite->addRow(QStringLiteral("输入模式:"), cmbInputMode);
        foldExcite->addRow(QStringLiteral("激励数值:"), leConstVal);
        foldExcite->addRow(exprBuilder);
        foldExcite->addRow(tplHost);
        foldExcite->addRow(tblHost);
        panel->addSection(foldExcite);

        // 4) 执行器限制（appendMotionEngineExtensions("drives")：仅力/力矩控制模式启用）
        auto* foldLimit = new MechMainWindow::FoldSection(QStringLiteral("执行器限制"), panel->bodyWidget());
        auto* leEffortLim = makeCalcEdit(row.value(QStringLiteral("effortLimit")).toDouble(0.0), QStringLiteral("N·mm"), true, foldLimit);
        auto* lePowerLim  = makeCalcEdit(row.value(QStringLiteral("powerLimit")).toDouble(0.0),  QStringLiteral("W"),    true, foldLimit);
        auto* leNoLoadSpd = makeCalcEdit(row.value(QStringLiteral("noLoadSpeed")).toDouble(0.0), QStringLiteral("°/s"),  true, foldLimit);
        foldLimit->addRow(QStringLiteral("额定输出:"), leEffortLim);
        foldLimit->addRow(QStringLiteral("功率限制:"), lePowerLim);
        foldLimit->addRow(QStringLiteral("空载速度:"), leNoLoadSpd);
        panel->addSection(foldLimit);

        auto setAlarmText = attachDynamicAlarmSection(panel);

        auto computeDriveUnit = [=]() -> QString {
            const bool isRot = (cmbMotionDir->currentData().toString() == QLatin1String("Rotation"));
            const QString cm = cmbCtrlMode->currentData().toString();
            if (cm == QLatin1String("Force"))    return QStringLiteral("N");
            if (cm == QLatin1String("Torque"))   return QStringLiteral("N·mm");
            if (cm == QLatin1String("Velocity")) return isRot ? QStringLiteral("°/s") : QStringLiteral("mm/s");
            return isRot ? QStringLiteral("°") : QStringLiteral("mm");
        };

        auto buildTemplateExpr = [=]() -> QString {
            const int tk = cmbTplKind->currentData().toInt();
            const double p0 = leTplP[0]->value();
            const double p1 = leTplP[1]->value();
            const double p2 = leTplP[2]->value();
            const double p3 = leTplP[3]->value();
            if (tk == 0) return QStringLiteral("%1*sin(2*pi*%2*t + %3)").arg(p0, 0, 'g', 8).arg(p1, 0, 'g', 8).arg(p2, 0, 'g', 8);
            if (tk == 1) return QStringLiteral("%1*cos(2*pi*%2*t + %3)").arg(p0, 0, 'g', 8).arg(p1, 0, 'g', 8).arg(p2, 0, 'g', 8);
            if (tk == 2) return QStringLiteral("%1*t + %2").arg(p0, 0, 'g', 8).arg(p1, 0, 'g', 8);
            if (tk == 3) return QStringLiteral("step(t, %1, 0, %2, %3)").arg(p1, 0, 'g', 8).arg(p1 + std::max(1.0e-4, p2), 0, 'g', 8).arg(p0, 0, 'g', 8);
            return QStringLiteral("%1 + %2*t + %3*t^2 + %4*t^3").arg(p0, 0, 'g', 8).arg(p1, 0, 'g', 8).arg(p2, 0, 'g', 8).arg(p3, 0, 'g', 8);
        };

        auto buildPiecewiseTableExpr = [tblCurve, lblTblStatus]() -> QString {
            QVector<double> xs, ys;
            tblCurve->points(xs, ys);
            if (xs.size() < 2)
            {
                lblTblStatus->setText(QStringLiteral("表格至少需要 2 行有效时间采样点"));
                lblTblStatus->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::errorHex()));
                return xs.isEmpty() ? QStringLiteral("0.0") : QString::number(ys.front(), 'g', 10);
            }
            lblTblStatus->setText(QStringLiteral("表格有效：%1 行，区间 [%2, %3] s")
                .arg(xs.size()).arg(xs.front(), 0, 'g', 4).arg(xs.back(), 0, 'g', 4));
            lblTblStatus->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::successHex()));

            QString expr = QString::number(ys.back(), 'g', 10);
            for (int i = xs.size() - 2; i >= 0; --i)
            {
                const double x0 = xs[i], x1 = xs[i + 1];
                const double y0 = ys[i], y1 = ys[i + 1];
                if (std::abs(x1 - x0) < 1.0e-12)
                    continue;
                const double slope = (y1 - y0) / (x1 - x0);
                const QString seg = QStringLiteral("(%1 + (%2)*(TIME-(%3)))")
                    .arg(QString::number(y0, 'g', 10), QString::number(slope, 'g', 10), QString::number(x0, 'g', 10));
                if (i == 0)
                    expr = QStringLiteral("((TIME <= %1) ? (%2) : ((TIME < %3) ? %4 : (%5)))")
                        .arg(QString::number(x0, 'g', 10), QString::number(y0, 'g', 10),
                             QString::number(x1, 'g', 10), seg, expr);
                else
                    expr = QStringLiteral("((TIME < %1) ? %2 : (%3))")
                        .arg(QString::number(x1, 'g', 10), seg, expr);
            }
            return expr;
        };

        auto refreshDrive3DHighlight = [=] {
            const int jid = comboInt(cmbJoint, -1);
            if (jid >= 0)
            {
                const QJsonObject jo = m_motionDoc.entity(QStringLiteral("joints"), jid);
                highlightDualBodiesInViewport(jo.value(QStringLiteral("actionBodyId")).toInt(-1),
                                              jo.value(QStringLiteral("baseBodyId")).toInt(-1));
                setPanelTransientMarkers({MxRender::TransientPointMarker3D{
                    readVec3Json(jo.value(QStringLiteral("origin"))), QColor(255, 128, 0), 4.8f}});
            }
            else
            {
                clearPanelTransientHighlights();
            }
        };

        auto syncDriveDynamicUi = [=] {
            const int jid = comboInt(cmbJoint, -1);
            if (jid >= 0)
            {
                const QString jt = m_motionDoc.entity(QStringLiteral("joints"), jid)
                    .value(QStringLiteral("jointType")).toString(QStringLiteral("Revolute"));
                if (jt == QLatin1String("Revolute"))
                {
                    QSignalBlocker bm(cmbMotionDir);
                    cmbMotionDir->setCurrentIndex(1); // 转动
                    cmbMotionDir->setEnabled(false);
                    if (cmbCtrlMode->currentData().toString() == QLatin1String("Force"))
                    {
                        QSignalBlocker bc(cmbCtrlMode);
                        cmbCtrlMode->setCurrentIndex(3); // 力矩
                    }
                }
                else if (jt == QLatin1String("Translational"))
                {
                    QSignalBlocker bm(cmbMotionDir);
                    cmbMotionDir->setCurrentIndex(0); // 平动
                    cmbMotionDir->setEnabled(false);
                    if (cmbCtrlMode->currentData().toString() == QLatin1String("Torque"))
                    {
                        QSignalBlocker bc(cmbCtrlMode);
                        cmbCtrlMode->setCurrentIndex(2); // 力
                    }
                }
                else
                {
                    cmbMotionDir->setEnabled(true);
                }
            }

            const QString unit = computeDriveUnit();
            const bool isRot = (cmbMotionDir->currentData().toString() == QLatin1String("Rotation"));
            leConstVal->setUnit(unit);
            exprBuilder->setUnitText(unit);
            tblCurve->setHeaders("时间 t / s","激励值 / "+unit);

            const int tk = cmbTplKind->currentData().toInt();
            auto cfgRow = [&](int idx, bool vis, const QString& lbl, const QString& u) {
                lblTplP[idx]->setText(lbl);
                lblTplP[idx]->setVisible(vis);
                leTplP[idx]->setVisible(vis);
                leTplP[idx]->setUnit(u);
            };
            if (tk == 0 || tk == 1)
            {
                cfgRow(0, true,  QStringLiteral("幅值 A:"), unit);
                cfgRow(1, true,  QStringLiteral("频率 f:"), QStringLiteral("Hz"));
                cfgRow(2, true,  QStringLiteral("相位 p:"), QStringLiteral("rad"));
                cfgRow(3, false, QString(), QString());
            }
            else if (tk == 2)
            {
                cfgRow(0, true,  QStringLiteral("斜率 k:"), unit + QStringLiteral("/s"));
                cfgRow(1, true,  QStringLiteral("截距 b:"), unit);
                cfgRow(2, false, QString(), QString());
                cfgRow(3, false, QString(), QString());
            }
            else if (tk == 3)
            {
                cfgRow(0, true,  QStringLiteral("幅值 A:"),   unit);
                cfgRow(1, true,  QStringLiteral("时刻 t0:"),  QStringLiteral("s"));
                cfgRow(2, true,  QStringLiteral("过渡时长:"), QStringLiteral("s"));
                cfgRow(3, false, QString(), QString());
            }
            else
            {
                cfgRow(0, true, QStringLiteral("常数项 a:"), unit);
                cfgRow(1, true, QStringLiteral("一次项 b:"), QString());
                cfgRow(2, true, QStringLiteral("二次项 c:"), QString());
                cfgRow(3, true, QStringLiteral("三次项 d:"), QString());
            }
            lblTplFormula->setText(QStringLiteral("表达式: %1 · 单位: %2").arg(buildTemplateExpr(), unit));

            const QString im = cmbInputMode->currentData().toString();
            foldExcite->setRowVisible(leConstVal, im == QLatin1String("Constant"));
            exprBuilder->setVisible(im == QLatin1String("Expression"));
            tplHost->setVisible(im == QLatin1String("Template"));
            tblHost->setVisible(im == QLatin1String("Table"));
            foldExcite->refreshLayout();
            (void)buildPiecewiseTableExpr();

            const QString cm = cmbCtrlMode->currentData().toString();
            const bool isEffortCtrl = (cm == QLatin1String("Force") || cm == QLatin1String("Torque"));
            leEffortLim->setUnit(isRot ? QStringLiteral("N·mm") : QStringLiteral("N"));
            leNoLoadSpd->setUnit(isRot ? QStringLiteral("°/s")  : QStringLiteral("mm/s"));
            for (auto* w : {leEffortLim, lePowerLim, leNoLoadSpd})
                w->setEnabled(isEffortCtrl);
        };

        auto commitDriveLive = [=] {
            const int targetJoint = comboInt(cmbJoint, -1);
            refreshDrive3DHighlight();
            const QString im = cmbInputMode->currentData().toString();
            QString finalExpr = exprBuilder->expression();
            if (im == QLatin1String("Constant"))
                finalExpr = QString::number(leConstVal->value(), 'g', 12);
            else if (im == QLatin1String("Template"))
                finalExpr = buildTemplateExpr();
            else if (im == QLatin1String("Table"))
                finalExpr = buildPiecewiseTableExpr();

            QJsonObject updated = m_motionDoc.entity(QStringLiteral("drives"), driveId);
            if (updated.isEmpty()) updated = row;
            if (updated.value(QStringLiteral("name")).toString().trimmed().isEmpty())
                updated[QStringLiteral("name")] = QStringLiteral("关节驱动_%1").arg(driveId + 1);
            updated[QStringLiteral("targetJointId")] = targetJoint;
            updated[QStringLiteral("motionType")]    = cmbMotionDir->currentData().toString();
            updated[QStringLiteral("controlMode")]   = cmbCtrlMode->currentData().toString();
            updated[QStringLiteral("functionType")]  = (im == QLatin1String("Table")) ? QStringLiteral("Table")
                                                     : ((im == QLatin1String("Constant")) ? QStringLiteral("Constant")
                                                                                          : QStringLiteral("Expression"));
            updated[QStringLiteral("constantValue")] = leConstVal->value();
            updated[QStringLiteral("expression")]    = finalExpr;
            updated[QStringLiteral("effortLimit")]   = leEffortLim->value();
            updated[QStringLiteral("powerLimit")]    = lePowerLim->value();
            updated[QStringLiteral("noLoadSpeed")]   = leNoLoadSpd->value();
            if (im == QLatin1String("Table"))
                if(!tblCurve->writeToJsonArrays(updated,"tableX","tableY")) return;

            setAlarmText(computeEntityValidationIssue(QStringLiteral("drives"), updated));
            if (targetJoint < 0)
                return;
            upsertMotionEntityLive(QStringLiteral("drives"), updated);
        };

        auto previewExprToDock = [=](const QString& ex) {
            ensurePlotDockCreated();
            if (!m_plotWidget)
                return;
            const double dur = activeScenarioEndTimeSec(10.0);
            QVector<double> ts, ys;
            ts.reserve(401);
            ys.reserve(401);
            for (int i = 0; i <= 400; ++i)
            {
                const double t = dur * (static_cast<double>(i) / 400.0);
                ts.push_back(t);
                ys.push_back(MxUi::MxExprBuilderWidget::evaluateAtTime(ex, t));
            }
            m_plotWidget->clearOverlayCurves();
            m_plotWidget->setSignalProcessMode(SignalProcessMode::TimeDomain);
            m_plotWidget->addCustomOverlaySeries(
                QStringLiteral("驱动激励 · %1").arg(computeDriveUnit()), computeDriveUnit(), ts, ys, QColor(37, 99, 235));
            showCurvePlotDock(false);
        };

        connect(cmbJoint, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            syncDriveDynamicUi();
            commitDriveLive();
        });
        connect(cmbMotionDir, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            syncDriveDynamicUi();
            commitDriveLive();
        });
        connect(cmbCtrlMode, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            syncDriveDynamicUi();
            commitDriveLive();
        });
        connect(cmbInputMode, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            syncDriveDynamicUi();
            commitDriveLive();
        });
        connect(cmbTplKind, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            syncDriveDynamicUi();
            commitDriveLive();
        });
        for (int i = 0; i < 4; ++i)
        {
            connect(leTplP[i], &QLineEdit::editingFinished, panel, [=] {
                syncDriveDynamicUi();
                commitDriveLive();
            });
        }
        connect(leConstVal, &QLineEdit::editingFinished, panel, commitDriveLive);
        connect(exprBuilder, &MxUi::MxExprBuilderWidget::expressionChanged, panel, [=](const QString&) {
            if (exprBuilder->isValidSyntax())
                commitDriveLive();
        });
        tblCurve->onPointsMutated = commitDriveLive;
        for (auto* limEd : {leEffortLim, lePowerLim, leNoLoadSpd})
            connect(limEd, &QLineEdit::editingFinished, panel, commitDriveLive);

        connect(btnPreviewTpl, &QPushButton::clicked, panel, [=] { previewExprToDock(buildTemplateExpr()); });
        connect(btnPreviewTbl, &QPushButton::clicked, panel, [=] { previewExprToDock(buildPiecewiseTableExpr()); });

        panel->setTeardownCallback([this] {
            clearPanelTransientHighlights();
            m_activeEditCollection.clear();
            m_activeEditEntityId = -1;
        });

        syncDriveDynamicUi();
        setAlarmText(computeEntityValidationIssue(QStringLiteral("drives"), row));
        refreshDrive3DHighlight();
        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    // =========================================================================
    // 4. 运动体驱动面板（1:1 还原 MotionExtendedEntityPanel("bodyDrives")）
    //    4 个分组：基本信息 -> 驱动类型与目标 -> 坐标系与作用轴（含六自由度初始转角 A/B/C）
    //            -> 单轴驱动激励 / 六自由度位姿激励（紧凑单行 + 弹出函数与采样表对话框）
    // =========================================================================
    void MxMotionWorkbench::openBodyDriveEditorPanel(int bodyDriveId)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        QJsonObject row = m_motionDoc.entity(QStringLiteral("bodyDrives"), bodyDriveId);
        if (row.isEmpty())
            return;

        panelHost->unEditInfoWindow();
        m_activeEditCollection = QStringLiteral("bodyDrives");
        m_activeEditEntityId = bodyDriveId;
        MotionOcc::completeNativeTypedRecord(row, QStringLiteral("bodyDrives"), m_motionDoc);

        auto* panel = new MxUi::MxActionPanelFrame(QStringLiteral("创建/编辑运动体驱动"), false);
        panel->setObjectName(QStringLiteral("mMotionBodyDrivePanel"));
        panel->setHeaderBarVisible(false);
        panel->setCommitBarVisible(false);

        // 1) 基本信息
        auto* foldBasic = new MechMainWindow::FoldSection(QStringLiteral("基本信息"), panel->bodyWidget());
        auto* chkEnabled = new QCheckBox(QStringLiteral("参与求解计算"), foldBasic);
        chkEnabled->setChecked(row.value(QStringLiteral("enabled")).toBool(true));
        foldBasic->addRow(chkEnabled);
        panel->addSection(foldBasic);

        // 2) 驱动类型与目标
        auto* foldTarget = new MechMainWindow::FoldSection(QStringLiteral("驱动类型与目标"), panel->bodyWidget());
        auto* cmbMode = new QComboBox(foldTarget);
        cmbMode->addItem(QStringLiteral("平移位移"),     QStringLiteral("LinearPosition"));
        cmbMode->addItem(QStringLiteral("线速度"),       QStringLiteral("LinearSpeed"));
        cmbMode->addItem(QStringLiteral("转角"),         QStringLiteral("RotationAngle"));
        cmbMode->addItem(QStringLiteral("角速度"),       QStringLiteral("RotationSpeed"));
        cmbMode->addItem(QStringLiteral("六自由度位姿"), QStringLiteral("Pose"));
        const int bmIdx = cmbMode->findData(row.value(QStringLiteral("bodyDriveMode")).toString(QStringLiteral("RotationSpeed")));
        if (bmIdx >= 0) cmbMode->setCurrentIndex(bmIdx);

        auto* cmbTargetBody = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::ActionPrimary, QStringLiteral("请选择运动体"),
            row.value(QStringLiteral("targetBodyId")).toInt(-1), false, foldTarget);
        auto* cmbRefBody    = new MxMotionBodyPickerWidget(
            this, BodyPickerRole::BaseSecondary, QStringLiteral("大地"),
            row.value(QStringLiteral("referenceBodyId")).toInt(-1), false, foldTarget);
        MxMotionBodyPickerWidget::pairActionAndBase(cmbTargetBody, cmbRefBody);

        foldTarget->addRow(QStringLiteral("驱动类型:"),   cmbMode);
        foldTarget->addRow(QStringLiteral("被驱动体 1:"), cmbTargetBody);
        foldTarget->addRow(QStringLiteral("参考体 2:"),   cmbRefBody);
        panel->addSection(foldTarget);

        // 3) 坐标系与作用轴
        auto* foldFrame = new MechMainWindow::FoldSection(QStringLiteral("坐标系与作用轴"), panel->bodyWidget());
        auto* ptOrigin = new MxUi::MxPointPickerWidget(QStringLiteral("作用原点 · mm"), QStringLiteral("点拾取"), foldFrame);
        ptOrigin->setApplyButtonVisible(false);
        ptOrigin->setCoordinate(readVec3Json(row.value(QStringLiteral("origin"))));
        foldFrame->addRow(ptOrigin);

        const QVector3D initAng = readVec3Json(row.value(QStringLiteral("frameAngles")));
        auto* leAngA = makeCalcEdit(initAng.x(), QStringLiteral("°"), false, foldFrame);
        auto* leAngB = makeCalcEdit(initAng.y(), QStringLiteral("°"), false, foldFrame);
        auto* leAngC = makeCalcEdit(initAng.z(), QStringLiteral("°"), false, foldFrame);
        foldFrame->addRow(QStringLiteral("初始转角 A:"), leAngA);
        foldFrame->addRow(QStringLiteral("初始转角 B:"), leAngB);
        foldFrame->addRow(QStringLiteral("初始转角 C:"), leAngC);

        auto* dirAxis = new MxUi::MxDirectionPickerWidget(QStringLiteral("驱动轴方向"), false, QString(), QString(), foldFrame);
        dirAxis->setDirection(readVec3Json(row.value(QStringLiteral("axis")), QVector3D(0, 0, 1)));
        auto* chkGuide = new QCheckBox(QStringLiteral("锁定正交自由度 · 导轨与转轴约束"), foldFrame);
        chkGuide->setChecked(row.value(QStringLiteral("guide")).toBool(true));
        foldFrame->addRow(dirAxis);
        foldFrame->addRow(chkGuide);
        panel->addSection(foldFrame);

        // 4) 单轴驱动激励 / 六自由度位姿激励（紧凑单行表达式 + 函数与采样表弹窗，避免 6 个巨大编辑器撑爆宽度）
        auto* foldExcite = new MechMainWindow::FoldSection(QStringLiteral("单轴驱动激励"), panel->bodyWidget());
        const QJsonObject initCh = row.value(QStringLiteral("channels")).toObject();

        struct ChannelRowUi
        {
            QWidget* rowHost = nullptr;
            QLabel* label = nullptr;
            QLineEdit* exprEdit = nullptr;
            QToolButton* fnBtn = nullptr;
            QJsonArray tableX;
            QJsonArray tableY;
        };
        static const char* kPoseKeys[6]   = {"X", "Y", "Z", "A", "B", "C"};
        static const char* kPoseLabels[6] = {"X:", "Y:", "Z:", "A:", "B:", "C:"};
        auto channelUis = std::make_shared<std::array<ChannelRowUi, 6>>();

        for (int i = 0; i < 6; ++i)
        {
            const QString key = QString::fromLatin1(kPoseKeys[i]);
            const QJsonObject chObj = initCh.value(key).toObject();
            QString defEx = chObj.value(QStringLiteral("expression")).toString(QStringLiteral("0"));
            if (i == 0 && defEx.isEmpty() && !initCh.isEmpty())
                defEx = initCh.begin().value().toObject().value(QStringLiteral("expression")).toString(QStringLiteral("0"));

            auto* rw = new QWidget(foldExcite);
            auto* rl = new QHBoxLayout(rw);
            rl->setContentsMargins(0, 0, 0, 0);
            rl->setSpacing(4);

            auto* lbl = new QLabel(QString::fromLatin1(kPoseLabels[i]), rw);
            lbl->setMinimumWidth(42);
            auto* ed = new QLineEdit(rw);
            ed->setMaxLength(2*1024*1024);
            ed->setText(defEx);
            ed->setCursorPosition(0);
            ed->setObjectName(QStringLiteral("mxBodyDriveChannelEdit_%1").arg(key));
            ed->setMinimumWidth(40);
            ed->setFixedHeight(MxFunctions::UiMetrics::controlHeight());

            auto* fnBtn = new QToolButton(rw);
            fnBtn->setObjectName(QStringLiteral("mxBodyDriveChannelFnBtn_%1").arg(key));
            fnBtn->setIcon(iconRes("hanshu3x.png"));
            if (fnBtn->icon().isNull())
                fnBtn->setText(QStringLiteral("函数"));
            fnBtn->setToolTip(QStringLiteral("编辑时间函数表达式与采样查表"));
            fnBtn->setFixedSize(MxFunctions::UiMetrics::controlHeight(), MxFunctions::UiMetrics::controlHeight());

            rl->addWidget(lbl);
            rl->addWidget(ed, 1);
            rl->addWidget(fnBtn);
            foldExcite->addRow(rw);

            (*channelUis)[i] = ChannelRowUi{rw, lbl, ed, fnBtn,
                                            chObj.value(QStringLiteral("driveTableX")).toArray(),
                                            chObj.value(QStringLiteral("driveTableY")).toArray()};
        }
        panel->addSection(foldExcite);

        auto setAlarmText = attachDynamicAlarmSection(panel);

        auto refreshBodyDrive3DHighlight = [=] {
            highlightDualBodiesInViewport(comboInt(cmbTargetBody, -1), comboInt(cmbRefBody, -1));
            setPanelTransientMarkers({MxRender::TransientPointMarker3D{ptOrigin->coordinate(), QColor(255, 128, 0), 4.8f}});
        };

        auto channelUnit=[cmbMode](int axis) {
            const auto mode=cmbMode->currentData().toString();
            const bool angle=mode.startsWith("Rotation") || (mode=="Pose" && axis>=3);
            return QString(angle?"°":"mm")+(mode.endsWith("Speed")?"/s":"");
        };

        auto syncBodyDriveUi = [=] {
            const QString bMode = cmbMode->currentData().toString();
            const bool isPose = (bMode == QLatin1String("Pose"));
            foldFrame->setRowVisible(leAngA, isPose);
            foldFrame->setRowVisible(leAngB, isPose);
            foldFrame->setRowVisible(leAngC, isPose);
            dirAxis->setVisible(!isPose);
            chkGuide->setVisible(!isPose);
            foldFrame->refreshLayout();

            foldExcite->setTitle(isPose
                ? QStringLiteral("六自由度位姿激励 · XYZ 平动与 ABC 转动")
                : QStringLiteral("单轴驱动激励"));
            for(int i=0;i<6;++i) {
                auto& field=(*channelUis)[i];
                const auto label=isPose?QString::fromLatin1(kPoseKeys[i]):cmbMode->currentText();
                field.label->setText(label+" "+channelUnit(i));
                field.rowHost->setVisible(i==0 || isPose);
                const bool table=!field.tableX.isEmpty();
                field.exprEdit->setReadOnly(table);
                field.exprEdit->setToolTip(table?QString("当前使用 %1 点时间表，点击函数按钮切换。").arg(field.tableX.size()):
                    QString("规定运动仅使用时间和全局参数，输出单位为 %1。").arg(channelUnit(i)));
            }
            foldExcite->refreshLayout();
        };

        auto commitBodyDriveLive = [=] {
            refreshBodyDrive3DHighlight();
            QJsonObject updated = m_motionDoc.entity(QStringLiteral("bodyDrives"), bodyDriveId);
            if (updated.isEmpty()) updated = row;
            if (updated.value(QStringLiteral("name")).toString().trimmed().isEmpty())
                updated[QStringLiteral("name")] = QStringLiteral("运动体驱动_%1").arg(bodyDriveId + 1);

            const QString bMode = cmbMode->currentData().toString();
            updated[QStringLiteral("enabled")]         = chkEnabled->isChecked();
            updated[QStringLiteral("bodyDriveMode")]   = bMode;
            updated[QStringLiteral("targetBodyId")]    = comboInt(cmbTargetBody, -1);
            updated[QStringLiteral("referenceBodyId")] = comboInt(cmbRefBody, -1);
            updated[QStringLiteral("origin")]          = makeVec3Json(ptOrigin->coordinate());
            rememberPickedPoint(updated,"origin",m_host.assemblyDoc,m_motionDoc,ptOrigin);
            updated[QStringLiteral("axis")]            = makeVec3Json(dirAxis->direction());
            updated[QStringLiteral("guide")]           = chkGuide->isChecked();
            updated[QStringLiteral("frameAngles")]     = makeVec3Json(leAngA->value(), leAngB->value(), leAngC->value());

            QJsonObject ch;
            const int nCh = (bMode == QLatin1String("Pose")) ? 6 : 1;
            for (int i = 0; i < nCh; ++i)
            {
                const QString key = QString::fromLatin1(kPoseKeys[i]);
                const QString rawEx = (*channelUis)[i].exprEdit->text().trimmed();
                QJsonObject cObj{{QStringLiteral("expression"), rawEx.isEmpty() ? QStringLiteral("0") : rawEx}};
                if (!(*channelUis)[i].tableX.isEmpty() && (*channelUis)[i].tableX.size() == (*channelUis)[i].tableY.size())
                {
                    cObj[QStringLiteral("driveTableX")] = (*channelUis)[i].tableX;
                    cObj[QStringLiteral("driveTableY")] = (*channelUis)[i].tableY;
                }
                ch[key] = cObj;
            }
            updated[QStringLiteral("channels")] = ch;
            auto issue=computeEntityValidationIssue(QStringLiteral("bodyDrives"),updated);
            for(int i=0;issue.isEmpty() && i<(bMode=="Pose"?6:1);++i) {
                const auto& field=(*channelUis)[i];
                const auto expr=field.exprEdit->text();
                if(field.tableX.isEmpty() && MotionOcc::usesPhysicalInput(expr) &&
                    !MotionOcc::checkPhysicalInput(expr,channelUnit(i),m_motionDoc,&issue,nullptr,false)) {
                    issue=field.label->text()+" · "+issue;
                }
            }
            setAlarmText(issue);
            if (comboInt(cmbTargetBody, -1) < 0)
                return;
            upsertMotionEntityLive(QStringLiteral("bodyDrives"), updated);
        };

        for (int i = 0; i < 6; ++i)
        {
            connect((*channelUis)[i].exprEdit, &QLineEdit::editingFinished, panel, commitBodyDriveLive);
            connect((*channelUis)[i].fnBtn, &QToolButton::clicked, panel, [=] {
                MechMainWindow::mFramelessDialog dlg(m_host.mainWindow);
                dlg.setObjectName("mxBodyTrajectory");
                dlg.setWindowTitle("规定运动 · "+(*channelUis)[i].label->text());
                dlg.resize(540,440);
                auto* content = new QWidget(&dlg);
                auto* lay = new QVBoxLayout(content);
                lay->setContentsMargins(10, 8, 10, 10);
                lay->setSpacing(6);

                auto* tabs = new QTabWidget(content);
                auto* exprW=new MxUi::MxExprBuilderWidget((*channelUis)[i].exprEdit->text(),tabs,channelUnit(i));
                attachModelFunctionEditor(exprW,false,true);
                auto* tblW = new MxTwoColumnCurveWidget(QStringLiteral("时间 t / s"), "驱动量 / "+channelUnit(i), tabs);
                tblW->setFromJsonArrays((*channelUis)[i].tableX, (*channelUis)[i].tableY, {0.0, 0.5, 1.0}, {0.0, 15.0, 30.0});
                tabs->addTab(exprW, QStringLiteral("函数表达式"));
                tabs->addTab(tblW,  QStringLiteral("离散采样查表"));
                if (!(*channelUis)[i].tableX.isEmpty())
                    tabs->setCurrentIndex(1);
                lay->addWidget(tabs, 1);

                auto* btnRow = new QHBoxLayout();
                btnRow->addStretch(1);
                auto* bOk  = new QPushButton(QStringLiteral("确定"), content);
                auto* bCan = new QPushButton(QStringLiteral("取消"), content);
                bOk->setToolTip(QStringLiteral("确认并将表达式或采样表写入当前自由度分量"));
                bCan->setToolTip(QStringLiteral("取消编辑并关闭函数窗口"));
                bOk->setFixedSize(64, 26);
                bCan->setFixedSize(64, 26);
                btnRow->addWidget(bOk);
                btnRow->addWidget(bCan);
                lay->addLayout(btnRow);
                dlg.setContentWidget(content);

                bOk->setObjectName("mxAcceptTrajectory");
                connect(bOk,&QPushButton::clicked,&dlg,[=,&dlg] {
                    if(tabs->currentIndex()==1 && !tblW->valid()) return;
                    if(tabs->currentIndex()==0 && !exprW->isValidSyntax()) {
                        exprW->setFocus();
                        return;
                    }
                    dlg.accept();
                });
                connect(bCan, &QPushButton::clicked, &dlg, &QDialog::reject);
                if (dlg.exec() == QDialog::Accepted)
                {
                    if (tabs->currentIndex() == 1)
                    {
                        QJsonObject tmp;
                        tblW->writeToJsonArrays(tmp, QStringLiteral("x"), QStringLiteral("y"));
                        (*channelUis)[i].tableX = tmp.value(QStringLiteral("x")).toArray();
                        (*channelUis)[i].tableY = tmp.value(QStringLiteral("y")).toArray();
                    }
                    else
                    {
                        (*channelUis)[i].tableX = QJsonArray{};
                        (*channelUis)[i].tableY = QJsonArray{};
                        (*channelUis)[i].exprEdit->setText(exprW->expression());
                    }
                    syncBodyDriveUi();
                    commitBodyDriveLive();
                }
            });
        }

        connect(chkEnabled, &QCheckBox::toggled, panel, [=](bool) { commitBodyDriveLive(); });
        connect(cmbMode, qOverload<int>(&QComboBox::currentIndexChanged), panel, [=](int) {
            syncBodyDriveUi();
            commitBodyDriveLive();
        });
        connect(cmbTargetBody, &MxMotionBodyPickerWidget::bodyIdChanged, panel, [=](int) { commitBodyDriveLive(); });
        connect(cmbRefBody,    &MxMotionBodyPickerWidget::bodyIdChanged, panel, [=](int) { commitBodyDriveLive(); });
        connect(ptOrigin,      &MxUi::MxPointPickerWidget::coordinateChanged, panel, [=](const QVector3D&) { commitBodyDriveLive(); });
        connect(ptOrigin,      &MxUi::MxPointPickerWidget::pointPicked, panel, [=](const MxGeo::SmartPickHit& hit, const QVector3D&) {
            if (m_host.assemblyDoc)
            {
                const auto seed = MxMotionCore::MxNextMotionBridge::resolvePickToMotionSeed(*m_host.assemblyDoc, m_motionDoc, hit);
                if (seed.valid && seed.bodyId >= 0)
                    cmbTargetBody->setBodyId(seed.bodyId, false);
            }
            commitBodyDriveLive();
        });
        for (auto* aEd : {leAngA, leAngB, leAngC})
            connect(aEd, &QLineEdit::editingFinished, panel, commitBodyDriveLive);
        connect(dirAxis,  &MxUi::MxDirectionPickerWidget::directionChanged, panel, [=](const QVector3D&) { commitBodyDriveLive(); });
        connect(chkGuide, &QCheckBox::toggled, panel, [=](bool) { commitBodyDriveLive(); });

        panel->setTeardownCallback([this] {
            clearPanelTransientHighlights();
            m_activeEditCollection.clear();
            m_activeEditEntityId = -1;
        });

        syncBodyDriveUi();
        setAlarmText(computeEntityValidationIssue(QStringLiteral("bodyDrives"), row));
        refreshBodyDrive3DHighlight();
        ptOrigin->activatePick();

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }
} // namespace MxMotionUi
