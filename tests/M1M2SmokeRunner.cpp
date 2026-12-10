#include "M1M2SmokeRunner.h"

#include "GcsSolver/MxGcsSolver.h"
#include "RenderBgfx/MxTransformGizmo.h"
#include "Sketch/MxSketchDocument.h"
#include "UiShell/MxMainWindow.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QMouseEvent>
#include <QSet>
#include <QTextStream>

#include <algorithm>
#include <cmath>

namespace MxTests
{
    namespace
    {
        constexpr double kPi = 3.14159265358979323846;

        void pumpEvents(int rounds = 4)
        {
            for (int i = 0; i < rounds; ++i)
                QApplication::processEvents();
        }

        int countQuantizedColorBuckets(const QImage& img)
        {
            if (img.isNull() || img.width() < 16 || img.height() < 16)
                return 0;
            QSet<uint32_t> buckets;
            const int stepX = std::max(img.width() / 64, 1);
            const int stepY = std::max(img.height() / 64, 1);
            for (int y = 0; y < img.height(); y += stepY)
            {
                for (int x = 0; x < img.width(); x += stepX)
                {
                    const QRgb px = img.pixel(x, y);
                    const uint32_t key = ((qRed(px) >> 3) << 10)
                                       | ((qGreen(px) >> 3) << 5)
                                       |  (qBlue(px) >> 3);
                    buckets.insert(key);
                }
            }
            return buckets.size();
        }

        double nodeVolumeMm3(const MxGeo::MxAssemblyDocument& doc, uint32_t nodeId)
        {
            const MxGeo::AssemblyNode* n = doc.node(nodeId);
            if (!n || n->isSubAssembly)
                return 0.0;
            const MxGeo::PartPrototype* p = doc.prototype(n->protoId);
            return p ? p->unitDensityMass.volumeMm3 : 0.0;
        }
    } // namespace

    int runM1M2SmokeSuite(MxUi::MxMainWindow& window, const QString& outputDirPath)
    {
        QDir outDir(outputDirPath);
        if (!outDir.exists())
            outDir.mkpath(QStringLiteral("."));

        QStringList reportLines;
        int passCount = 0;
        int failCount = 0;

        auto check = [&](const QString& name, bool ok, const QString& detail) {
            if (ok) ++passCount;
            else    ++failCount;
            const QString line = QStringLiteral("[%1] %2 — %3")
                .arg(ok ? QStringLiteral("PASS") : QStringLiteral("FAIL"), name, detail);
            reportLines.push_back(line);
            window.appendLog(line);
        };

        window.setSnapshotCanvasSize(2560, 1600);
        auto& doc = window.assemblyDocument();
        doc.clear();
        window.undoStack().clear();
        window.sceneSelection().selectedHits.clear();
        window.sceneSelection().hoveredHit = MxGeo::SmartPickHit{};
        window.sceneSelection().activeMeasurement = MxGeo::MinDistanceMeasurement{};
        window.sceneSelection().activeSketch = nullptr;
        window.setTransformGizmoEnabled(false);

        // =====================================================================
        // 1. M1 参数化基本体（长方体/圆柱/球/圆锥/圆环）与原位非破坏重参 + Undo/Redo
        // =====================================================================
        uint32_t boxPartId = 0;
        {
            QMatrix4x4 trBox, trCyl, trSph, trCone, trTorus;
            trBox.translate(-110.0f, -60.0f, 0.0f);
            trCyl.translate(-110.0f,   5.0f, 0.0f);
            trSph.translate(-110.0f,  65.0f, 16.0f);
            trCone.translate(-55.0f,  65.0f, 0.0f);
            trTorus.translate(  5.0f, 65.0f, 12.0f);

            boxPartId = window.createParametricPrimitive(MxGeo::PrimitiveKind::Box, 40.0, 30.0, 20.0, trBox, QStringLiteral("参数化基座块"));
            const uint32_t cylId   = window.createParametricPrimitive(MxGeo::PrimitiveKind::Cylinder, 15.0, 40.0, 0.0, trCyl, QStringLiteral("参数化销轴"));
            const uint32_t sphId   = window.createParametricPrimitive(MxGeo::PrimitiveKind::Sphere, 16.0, 0.0, 0.0, trSph, QStringLiteral("参数化球头"));
            const uint32_t coneId  = window.createParametricPrimitive(MxGeo::PrimitiveKind::Cone, 18.0, 6.0, 30.0, trCone, QStringLiteral("参数化锥套"));
            const uint32_t torusId = window.createParametricPrimitive(MxGeo::PrimitiveKind::Torus, 22.0, 6.0, 0.0, trTorus, QStringLiteral("参数化密封环"));

            const double vBox0   = nodeVolumeMm3(doc, boxPartId);
            const double vCyl    = nodeVolumeMm3(doc, cylId);
            const double vSph    = nodeVolumeMm3(doc, sphId);
            const double vCone   = nodeVolumeMm3(doc, coneId);
            const double vTorus  = nodeVolumeMm3(doc, torusId);

            const double expCyl   = kPi * 15.0 * 15.0 * 40.0;
            const double expSph   = (4.0 / 3.0) * kPi * 16.0 * 16.0 * 16.0;
            const double expCone  = (kPi * 30.0 / 3.0) * (18.0 * 18.0 + 18.0 * 6.0 + 6.0 * 6.0);
            const double expTorus = 2.0 * kPi * kPi * 22.0 * 6.0 * 6.0;

            const bool allPrimValid =
                std::abs(vBox0  - 24000.0)  < 2.0 &&
                std::abs(vCyl   - expCyl)   < expCyl   * 0.002 &&
                std::abs(vSph   - expSph)   < expSph   * 0.002 &&
                std::abs(vCone  - expCone)  < expCone  * 0.002 &&
                std::abs(vTorus - expTorus) < expTorus * 0.002;

            // 选中 boxPartId 并执行原位重参 (40 -> 55 mm) -> 体积应变为 55*30*20 = 33000 mm³
            const MxGeo::AssemblyNode* bn = doc.node(boxPartId);
            QString repErr;
            const bool repOk = bn && doc.updatePrimitiveParameters(
                bn->protoId, MxGeo::ParametricPrimitiveSpec{MxGeo::PrimitiveKind::Box, 55.0, 30.0, 20.0}, repErr);
            const double vBox1 = nodeVolumeMm3(doc, boxPartId);

            // 验证通过主窗口重参事务的 Undo / Redo
            window.refreshAssemblyTree();
            MxGeo::SmartPickHit selBox;
            selBox.instanceNodeId = boxPartId;
            selBox.protoId = bn ? bn->protoId : 0;
            selBox.topoKind = MxGeo::TopoKind::Part;
            selBox.subShapeIndex = 1;
            window.sceneSelection().selectedHits = {selBox};
            // 先通过窗口事务重参为 60x30x20 (36000)，再撤销回 55x30x20 (33000)，再重做回 36000
            const uint32_t boxProtoId = bn ? bn->protoId : 0;
            window.undoStack().push(
                QStringLiteral("重参测试"),
                [&] { QString e; doc.updatePrimitiveParameters(boxProtoId, {MxGeo::PrimitiveKind::Box, 60.0, 30.0, 20.0}, e); },
                [&] { QString e; doc.updatePrimitiveParameters(boxProtoId, {MxGeo::PrimitiveKind::Box, 55.0, 30.0, 20.0}, e); });
            const double vAfterDo = nodeVolumeMm3(doc, boxPartId);
            window.undoStack().undo();
            const double vAfterUndo = nodeVolumeMm3(doc, boxPartId);
            window.undoStack().redo();
            const double vAfterRedo = nodeVolumeMm3(doc, boxPartId);

            check(QStringLiteral("01_M1_ParametricPrimitivesAndLiveReparam"),
                  allPrimValid && repOk && std::abs(vBox1 - 33000.0) < 2.0
                      && std::abs(vAfterDo - 36000.0) < 2.0
                      && std::abs(vAfterUndo - 33000.0) < 2.0
                      && std::abs(vAfterRedo - 36000.0) < 2.0,
                  QStringLiteral("5类基本体解析体积误差<0.2%%, Box原位重参 24000->33000->36000 mm³ 及 Undo/Redo 精确一致"));
        }

        // =====================================================================
        // 2. M1 三维布尔运算（Common 交集 / Fuse 并集 / Cut 差集）体积守恒与 O(1) Undo/Redo
        // =====================================================================
        {
            QMatrix4x4 trTarget, trTool1, trTool2, trTool3;
            trTarget.translate(-35.0f, -55.0f, 0.0f);
            trTool1.translate(-35.0f, -55.0f, -10.0f);
            trTool2 = trTool1;
            trTool3 = trTool1;

            // Target: 40x40x30 (V_A = 48000); Tool: Cyl R=12, H=50 spanning z=[-10..40] (V_B = pi*144*50, V_overlap = pi*144*30)
            const uint32_t commonTarget = window.createParametricPrimitive(MxGeo::PrimitiveKind::Box, 40.0, 40.0, 30.0, trTarget, QStringLiteral("布尔交集母体"));
            const uint32_t commonTool   = window.createParametricPrimitive(MxGeo::PrimitiveKind::Cylinder, 12.0, 50.0, 0.0, trTool1, QStringLiteral("布尔交集刀具"));
            const bool okCommon = window.executeBooleanOnSelection(MxGeo::BooleanOp::Common, commonTarget, commonTool);
            const double vCommon = nodeVolumeMm3(doc, commonTarget);
            // 隐藏临时交集件，保持展示区整洁
            if (auto* cn = doc.mutableNode(commonTarget)) cn->visible = false;

            const uint32_t cutTarget = window.createParametricPrimitive(MxGeo::PrimitiveKind::Box, 40.0, 40.0, 30.0, trTarget, QStringLiteral("布尔差集轴承座"));
            const uint32_t cutTool   = window.createParametricPrimitive(MxGeo::PrimitiveKind::Cylinder, 12.0, 50.0, 0.0, trTool2, QStringLiteral("布尔差集镗孔刀"));
            const bool okCut = window.executeBooleanOnSelection(MxGeo::BooleanOp::Cut, cutTarget, cutTool);
            const double vCut = nodeVolumeMm3(doc, cutTarget);

            // 测试布尔差集 Undo 恢复 48000 mm³，再 Redo 恢复钻孔差集结果
            window.undoStack().undo();
            const double vCutUndone = nodeVolumeMm3(doc, cutTarget);
            window.undoStack().redo();
            const double vCutRedone = nodeVolumeMm3(doc, cutTarget);

            QMatrix4x4 trFuseTarget, trFuseTool;
            trFuseTarget.translate(25.0f, -55.0f, 0.0f);
            trFuseTool.translate(25.0f, -55.0f, -10.0f);
            const uint32_t fuseTarget = window.createParametricPrimitive(MxGeo::PrimitiveKind::Box, 40.0, 40.0, 30.0, trFuseTarget, QStringLiteral("布尔并集凸台座"));
            const uint32_t fuseTool   = window.createParametricPrimitive(MxGeo::PrimitiveKind::Cylinder, 12.0, 50.0, 0.0, trFuseTool, QStringLiteral("布尔并集立柱"));
            const bool okFuse = window.executeBooleanOnSelection(MxGeo::BooleanOp::Fuse, fuseTarget, fuseTool);
            const double vFuse = nodeVolumeMm3(doc, fuseTarget);

            const double expOverlap = kPi * 12.0 * 12.0 * 30.0;              // 13571.680
            const double expCut     = 48000.0 - expOverlap;                  // 34428.320
            const double expFuse    = 48000.0 + (kPi * 144.0 * 50.0) - expOverlap; // 57047.787

            check(QStringLiteral("02_M1_BooleanFuseCutCommonAndUndo"),
                  okCommon && okCut && okFuse
                      && std::abs(vCommon - expOverlap) < 10.0
                      && std::abs(vCut - expCut) < 10.0
                      && std::abs(vFuse - expFuse) < 15.0
                      && std::abs(vCutUndone - 48000.0) < 2.0
                      && std::abs(vCutRedone - expCut) < 10.0,
                  QStringLiteral("V_common=%1, V_cut=%2, V_fuse=%3 (V_fuse+V_common=V_A+V_B 体积守恒且 O(1) Undo/Redo 通过)")
                      .arg(vCommon, 0, 'f', 1).arg(vCut, 0, 'f', 1).arg(vFuse, 0, 'f', 1));
        }

        // =====================================================================
        // 3. M1 局部修饰特征：边倒圆角 (Fillet)、边斜倒角 (Chamfer)、薄壁抽壳 (Shell) 与缝合修复 (Heal & Sew)
        // =====================================================================
        uint32_t shelledBoxId = 0;
        uint32_t filletedBoxId = 0;
        {
            QMatrix4x4 trFillet, trChamfer, trShell;
            trFillet.translate(-35.0f, 5.0f, 0.0f);
            trChamfer.translate(25.0f, 5.0f, 0.0f);
            trShell.translate(90.0f, -55.0f, 0.0f);

            filletedBoxId = window.createParametricPrimitive(MxGeo::PrimitiveKind::Box, 46.0, 36.0, 26.0, trFillet, QStringLiteral("倒圆角壳座"));
            const double vFillet0 = nodeVolumeMm3(doc, filletedBoxId);
            QString errF;
            const uint32_t fProto = doc.applyEdgeFillet(filletedBoxId, {1, 2, 3, 4}, 3.5, errF);
            const double vFillet1 = nodeVolumeMm3(doc, filletedBoxId);

            const uint32_t chamferBoxId = window.createParametricPrimitive(MxGeo::PrimitiveKind::Box, 46.0, 36.0, 26.0, trChamfer, QStringLiteral("斜倒角支块"));
            const double vChamfer0 = nodeVolumeMm3(doc, chamferBoxId);
            QString errC;
            const uint32_t cProto = doc.applyEdgeChamfer(chamferBoxId, {1, 2}, 2.5, errC);
            const double vChamfer1 = nodeVolumeMm3(doc, chamferBoxId);

            // 薄壁抽壳：50 x 40 x 30 盒体移除顶面 (+Z)，向内壁厚 t = 2.5 mm -> 理论体积 = 60000 - (45 * 35 * 27.5) = 16687.5 mm³
            shelledBoxId = window.createParametricPrimitive(MxGeo::PrimitiveKind::Box, 50.0, 40.0, 30.0, trShell, QStringLiteral("薄壁抽壳箱体"));
            QString errS, errH;
            const uint32_t sProto = doc.applyFaceShellHollow(shelledBoxId, {}, 2.5, errS);
            const double vShelled = nodeVolumeMm3(doc, shelledBoxId);
            const uint32_t hProto = doc.healAndSewShape(shelledBoxId, 1.0e-2, errH);
            const double vHealed  = nodeVolumeMm3(doc, shelledBoxId);

            check(QStringLiteral("03_M1_FilletChamferShellAndHealSew"),
                  fProto != 0 && cProto != 0 && sProto != 0 && hProto != 0
                      && (vFillet1 < vFillet0 - 15.0)
                      && (vChamfer1 < vChamfer0 - 10.0)
                      && std::abs(vShelled - 16687.5) < 8.0
                      && std::abs(vHealed  - 16687.5) < 8.0,
                  QStringLiteral("Fillet(R3.5)=%1 mm³, Chamfer(C2.5)=%2 mm³, Shell(t2.5)=%3 mm³ (理论 16687.5), HealSew=%4 mm³")
                      .arg(vFillet1, 0, 'f', 1).arg(vChamfer1, 0, 'f', 1)
                      .arg(vShelled, 0, 'f', 1).arg(vHealed, 0, 'f', 1));
        }

        // =====================================================================
        // 4. M1 精确 B-Rep 空间最小距离测量 (BRepExtrema_DistShapeShape) 与装配静态干涉检查
        // =====================================================================
        {
            // 在 (90, 5, 0) 放 20x20x20 方块 (x 范围 [80, 100])，在 (135, 5, 10) 放 R=10 球体 (x 范围 [125, 145]) -> 理论最小净距 = 25.0000 mm
            QMatrix4x4 trM1, trM2;
            trM1.translate(90.0f, 5.0f, 0.0f);
            trM2.translate(135.0f, 5.0f, 10.0f);
            const uint32_t distBoxId = window.createParametricPrimitive(MxGeo::PrimitiveKind::Box, 20.0, 20.0, 20.0, trM1, QStringLiteral("测距基准块A"));
            const uint32_t distSphId = window.createParametricPrimitive(MxGeo::PrimitiveKind::Sphere, 10.0, 0.0, 0.0, trM2, QStringLiteral("测距目标球B"));

            MxGeo::SmartPickHit hA, hB;
            hA.instanceNodeId = distBoxId; hA.topoKind = MxGeo::TopoKind::Part; hA.subShapeIndex = 1;
            hB.instanceNodeId = distSphId; hB.topoKind = MxGeo::TopoKind::Part; hB.subShapeIndex = 1;
            window.sceneSelection().selectedHits = {hA, hB};
            const MxGeo::MinDistanceMeasurement distRes = window.executeMeasureDistanceOnSelection();

            // 临时插入一根与 distBoxId 发生 10x10x20 重叠的干涉圆柱，校验干涉检测后再隐藏该干涉件
            QMatrix4x4 trOverlap;
            trOverlap.translate(95.0f, 5.0f, 0.0f);
            const uint32_t ovCylId = window.createParametricPrimitive(MxGeo::PrimitiveKind::Cylinder, 6.0, 25.0, 0.0, trOverlap, QStringLiteral("干涉测试销"));
            const auto interferences = window.executeAssemblyInterferenceCheck();
            bool foundExpectedPair = false;
            for (const auto& ip : interferences)
            {
                if ((ip.nodeA == distBoxId && ip.nodeB == ovCylId) || (ip.nodeA == ovCylId && ip.nodeB == distBoxId))
                {
                    if (ip.overlapVolumeMm3 > 800.0)
                        foundExpectedPair = true;
                }
            }
            if (auto* ovNode = doc.mutableNode(ovCylId))
                ovNode->visible = false;
            doc.bumpRevision();

            check(QStringLiteral("04_M1_ExactMinDistanceAndInterferenceCheck"),
                  distRes.valid && std::abs(distRes.distanceMm - 25.0) < 1.0e-2 && foundExpectedPair,
                  QStringLiteral("minDist=%1 mm (理论 25.0000 mm), interferenceDetected=%2 (pairs=%3)")
                      .arg(distRes.distanceMm, 0, 'f', 4)
                      .arg(foundExpectedPair)
                      .arg(interferences.size()));
        }

        // =====================================================================
        // 5. M1 D3D11 恒定屏幕尺寸 3D Transform Gizmo 进程内鼠标射线拖拽 (平移 + 旋转) 与 Undo/Redo
        // =====================================================================
        {
            MxRender::MxBgfxViewport* vp = window.primaryViewport();
            vp->setStandardView(MxRender::StandardView::Isometric);
            vp->fitAll();

            // 绑定 Gizmo 到 filletedBoxId
            MxGeo::SmartPickHit gizmoTargetHit;
            gizmoTargetHit.instanceNodeId = filletedBoxId;
            gizmoTargetHit.topoKind = MxGeo::TopoKind::Part;
            gizmoTargetHit.subShapeIndex = 1;
            window.sceneSelection().selectedHits = {gizmoTargetHit};
            window.setTransformGizmoEnabled(true);
            window.syncTransformGizmoToSelection();
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            pumpEvents(4);

            auto& gizmo = window.transformGizmo();
            const qreal dpr = std::max(vp->devicePixelRatioF(), 1.0);
            const int physW = std::max(static_cast<int>(std::lround(vp->width()  * dpr)), 16);
            const int physH = std::max(static_cast<int>(std::lround(vp->height() * dpr)), 16);
            const float worldScale = gizmo.computeWorldScale(vp->camera(), physH);
            const QVector3D pivot0 = gizmo.pivotWorld();
            const QVector3D oldPartPos = doc.effectiveWorldMatrix(filletedBoxId, 0.0f).map(QVector3D(0, 0, 0));

            // 定位 +X 圆锥箭头在屏幕上的投影点，并投递进程内 Qt 鼠标左键拖拽事件（不移动系统真实光标！）
            const QVector3D xHandleWorld = pivot0 + QVector3D(worldScale * 0.86f, 0.0f, 0.0f);
            const QVector3D xTargetWorld = xHandleWorld + QVector3D(35.0f, 0.0f, 0.0f);
            QPointF p0Phys, p1Phys;
            const bool projOk0 = vp->camera().worldToScreen(
                xHandleWorld, physW, physH, p0Phys, nullptr, MxRender::MxBgfxContext::instance().homogeneousDepth());
            const bool projOk1 = vp->camera().worldToScreen(
                xTargetWorld, physW, physH, p1Phys, nullptr, MxRender::MxBgfxContext::instance().homogeneousDepth());

            QVector3D testRayO, testRayD;
            vp->camera().screenRay(static_cast<float>(p0Phys.x()), static_cast<float>(p0Phys.y()),
                                   physW, physH, testRayO, testRayD, MxRender::MxBgfxContext::instance().homogeneousDepth());
            const MxRender::GizmoHandle hitHandle = gizmo.hitTest(testRayO, testRayD, worldScale);

            const QPointF p0Logical(p0Phys.x() / dpr, p0Phys.y() / dpr);
            const QPointF p1Logical(p1Phys.x() / dpr, p1Phys.y() / dpr);

            QMouseEvent pressEv(QEvent::MouseButtonPress, p0Logical, vp->mapToGlobal(p0Logical.toPoint()),
                                Qt::LeftButton, Qt::LeftButton, Qt::ShiftModifier);
            QApplication::sendEvent(vp, &pressEv);

            QMouseEvent moveEv(QEvent::MouseMove, p1Logical, vp->mapToGlobal(p1Logical.toPoint()),
                               Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
            QApplication::sendEvent(vp, &moveEv);

            QMouseEvent relEv(QEvent::MouseButtonRelease, p1Logical, vp->mapToGlobal(p1Logical.toPoint()),
                              Qt::LeftButton, Qt::NoButton, Qt::ShiftModifier);
            QApplication::sendEvent(vp, &relEv);
            pumpEvents(3);

            const QVector3D draggedPartPos = doc.effectiveWorldMatrix(filletedBoxId, 0.0f).map(QVector3D(0, 0, 0));
            const float dx = draggedPartPos.x() - oldPartPos.x();
            const float dy = draggedPartPos.y() - oldPartPos.y();
            const float dz = draggedPartPos.z() - oldPartPos.z();

            // 验证 Gizmo 位姿变换 Undo 退回原位，再 Redo 恢复拖拽结果，最后 Undo 保持展示阵列整齐
            window.undoStack().undo();
            const QVector3D undonePos = doc.effectiveWorldMatrix(filletedBoxId, 0.0f).map(QVector3D(0, 0, 0));
            window.undoStack().redo();
            const QVector3D redonePos = doc.effectiveWorldMatrix(filletedBoxId, 0.0f).map(QVector3D(0, 0, 0));
            window.undoStack().undo();

            // 同步校验 RotateZ 圆环 45° 旋转变换代数精度
            MxRender::MxTransformGizmo rotGizmo;
            rotGizmo.setEnabled(true);
            rotGizmo.bindTargetNode(1, QVector3D(0.0f, 0.0f, 0.0f));
            QMatrix4x4 identMtx;
            const bool rotBeg = rotGizmo.beginDrag(
                MxRender::GizmoHandle::RotateZ, identMtx, QVector3D(20.0f, 0.0f, 50.0f), QVector3D(0.0f, 0.0f, -1.0f));
            QMatrix4x4 rotOut;
            const bool rotUpd = rotBeg && rotGizmo.updateDrag(
                QVector3D(14.1421356f, 14.1421356f, 50.0f), QVector3D(0.0f, 0.0f, -1.0f), true, rotOut);
            const QVector3D rotatedX = rotOut.mapVector(QVector3D(1.0f, 0.0f, 0.0f));
            const bool rot45Ok = rotUpd
                              && std::abs(rotatedX.x() - 0.70710678f) < 1.0e-3f
                              && std::abs(rotatedX.y() - 0.70710678f) < 1.0e-3f;

            check(QStringLiteral("05_M1_3DTransformGizmoRayDragAndUndoRedo"),
                  projOk0 && projOk1
                      && (hitHandle == MxRender::GizmoHandle::TranslateX)
                      && std::abs(dx - 35.0f) <= 5.1f && std::abs(dy) < 0.05f && std::abs(dz) < 0.05f
                      && (undonePos - oldPartPos).length() < 1.0e-3f
                      && (redonePos - draggedPartPos).length() < 1.0e-3f
                      && rot45Ok,
                  QStringLiteral("hitHandle=TranslateX, draggedΔ=(%1,%2,%3) mm, undoErr=%4, rotZ45°=(%5,%6)")
                      .arg(dx, 0, 'f', 2).arg(dy, 0, 'f', 3).arg(dz, 0, 'f', 3)
                      .arg((undonePos - oldPartPos).length(), 0, 'e', 2)
                      .arg(rotatedX.x(), 0, 'f', 4).arg(rotatedX.y(), 0, 'f', 4));
        }

        // =====================================================================
        // 6. M2 自研 MxGcsSolver 统一约束求解器：欠约束零空间流形拖拽、完全约束 DOF=0、过约束冲突定位与恢复
        // =====================================================================
        {
            // 6a. 欠约束平面四连杆机构 (4 自由坐标 - 3 杆长方程 = 精确 1 DOF) + 零空间流形拖拽保杆长 < 1e-7 mm
            MxGcs::MxGcsSolver fourBar;
            const auto pA = fourBar.addPoint2D(0.0,   0.0,  true);
            const auto pD = fourBar.addPoint2D(100.0, 0.0,  true);
            const auto pB = fourBar.addPoint2D(0.0,   40.0, false);
            const auto pC = fourBar.addPoint2D(92.0,  54.0, false);
            fourBar.addDistance(pA, pB, 40.0);
            fourBar.addDistance(pB, pC, 95.0);
            fourBar.addDistance(pC, pD, 55.0);

            const auto diag4Bar0 = fourBar.solve();
            const auto diagDrag  = fourBar.solveWithDrag2D(pB, QVector2D(18.0f, 35.7f));
            const QVector2D posA = fourBar.getPoint2D(pA);
            const QVector2D posB = fourBar.getPoint2D(pB);
            const QVector2D posC = fourBar.getPoint2D(pC);
            const QVector2D posD = fourBar.getPoint2D(pD);
            const double lenAB = (posB - posA).length();
            const double lenBC = (posC - posB).length();
            const double lenCD = (posD - posC).length();

            const bool fourBarOk =
                (diag4Bar0.status == MxGcs::SolveStatus::UnderConstrained) &&
                (diag4Bar0.remainingDofs == 1) &&
                (posB.x() > 10.0f) &&
                std::abs(lenAB - 40.0) < 1.0e-6 &&
                std::abs(lenBC - 95.0) < 1.0e-6 &&
                std::abs(lenCD - 55.0) < 1.0e-6 &&
                (diagDrag.maxResidualNorm < 1.0e-7);

            // 6b & 6c. 完全约束 (DOF=0) -> 注入冲突尺寸触发 OverConstrained -> 移除冲突自动恢复 FullyConstrained
            MxSketch::MxSketchDocument testSk(QStringLiteral("诊断校验草图"), false);
            const auto rect = testSk.addRectangle2D(-50.0, -30.0, 50.0, 30.0, true);
            testSk.solver().addDistance(rect.p0, rect.p1, 100.0);
            testSk.solver().addDistance(rect.p1, rect.p2, 60.0);
            const auto hole = testSk.addCircle2D(0.0, 0.0, 14.0, false);
            const auto* holeEnt = testSk.solver().entity(hole);
            const MxGcs::EntityId holeCenter = (holeEnt && !holeEnt->subEntities.empty()) ? holeEnt->subEntities[0] : 0;
            testSk.solver().addMidpoint(holeCenter, rect.bottomLine); // wait: 先测对称/距离完全约束：用两条距离定圆心！
            testSk.solver().clear();

            const auto r2 = testSk.addRectangle2D(0.0, 0.0, 95.0, 55.0, true);
            testSk.solver().addDistance(r2.p0, r2.p1, 100.0);
            testSk.solver().addDistance(r2.p1, r2.p2, 60.0);
            const auto cId = testSk.addCircle2D(45.0, 28.0, 12.0, false);
            const MxGcs::EntityId cCenter = testSk.solver().entity(cId)->subEntities[0];
            testSk.solver().addDistance(cCenter, r2.bottomLine, 30.0);
            testSk.solver().addDistance(cCenter, r2.leftLine,   50.0);
            testSk.solver().addRadius(cId, 15.0, false);

            const auto diagFull = testSk.solveAndDiagnose();
            const bool fullOk =
                (diagFull.status == MxGcs::SolveStatus::FullyConstrained) &&
                (diagFull.remainingDofs == 0) &&
                (diagFull.maxResidualNorm < 1.0e-9) &&
                (diagFull.fullyLockedEntities.size() == testSk.solver().entities().size());

            // 注入与 100x60 对角线 sqrt(13600)=116.619 严重矛盾的 150 mm 过约束尺寸
            const MxGcs::ConstraintId badCid = testSk.solver().addDistance(r2.p0, r2.p2, 150.0);
            const auto diagOver = testSk.solveAndDiagnose();
            const bool overDetected =
                (diagOver.status == MxGcs::SolveStatus::OverConstrained) &&
                !diagOver.conflictingConstraints.empty();

            testSk.solver().removeConstraint(badCid);
            const auto diagRecovered = testSk.solveAndDiagnose();
            const bool recoveredOk =
                (diagRecovered.status == MxGcs::SolveStatus::FullyConstrained) &&
                (diagRecovered.remainingDofs == 0);

            check(QStringLiteral("06_M2_GcsSolver2DUnderFullyOverConstrainedAndManifoldDrag"),
                  fourBarOk && fullOk && overDetected && recoveredOk,
                  QStringLiteral("4Bar(DOF=%1, dragMaxErr=%2), Full(DOF=%3, locked=%4/%5), OverConflict=%6, Recovered=%7")
                      .arg(diag4Bar0.remainingDofs)
                      .arg(diagDrag.maxResidualNorm, 0, 'e', 2)
                      .arg(diagFull.remainingDofs)
                      .arg(diagFull.fullyLockedEntities.size())
                      .arg(testSk.solver().entities().size())
                      .arg(overDetected)
                      .arg(recoveredOk));
        }

        // =====================================================================
        // 7. M2 拾取 B-Rep 零件表面直接建立二维草图 + 带双内环圆孔拉伸成体 (Extrude with Inner Holes)
        // =====================================================================
        {
            // 定位 boxPartId (60 x 30 x 20，顶面 z = 20.0 mm) 的顶层 +Z B-Rep 平面
            MxGeo::SmartPickHit topPlanarFaceHit;
            if (const MxGeo::AssemblyNode* bn = doc.node(boxPartId))
            {
                if (const MxGeo::PartPrototype* bp = doc.prototype(bn->protoId))
                {
                    for (std::size_t fi = 1; fi < bp->faceMeta.size(); ++fi)
                    {
                        const auto& fm = bp->faceMeta[fi];
                        if (fm.kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Plane && fm.axis.z() > 0.95f)
                        {
                            topPlanarFaceHit = doc.enrichGpuPickHit(
                                boxPartId, MxGeo::TopoKind::Face, static_cast<uint32_t>(fi),
                                QVector3D(-110.0f, -60.0f, 80.0f), QVector3D(0.0f, 0.0f, -1.0f), 0.0f);
                            break;
                        }
                    }
                }
            }
            window.sceneSelection().selectedHits = {topPlanarFaceHit};
            MxSketch::MxSketchDocument* faceSk = window.createNew2DSketch(0, false);
            const bool mountedOnPickedFace = faceSk && std::abs(faceSk->sketchPlane().origin.z() - 20.0f) < 0.2f;

            // 在该 B-Rep 顶面上构造 50 x 26 mm 安装法兰 + 2 个 Ø10 (R=5) 内孔
            const auto flg = faceSk->addRectangle2D(-25.0, -13.0, 25.0, 13.0, true);
            faceSk->solver().addDistance(flg.p0, flg.p1, 50.0);
            faceSk->solver().addDistance(flg.p1, flg.p2, 26.0);
            const auto h1 = faceSk->addCircle2D(-13.0, 0.0, 5.0, false);
            const auto h2 = faceSk->addCircle2D( 13.0, 0.0, 5.0, false);
            faceSk->solver().addDistance(faceSk->solver().entity(h1)->subEntities[0], flg.leftLine,   12.0);
            faceSk->solver().addDistance(faceSk->solver().entity(h1)->subEntities[0], flg.bottomLine, 13.0);
            faceSk->solver().addDistance(faceSk->solver().entity(h2)->subEntities[0], flg.leftLine,   38.0);
            faceSk->solver().addDistance(faceSk->solver().entity(h2)->subEntities[0], flg.bottomLine, 13.0);
            faceSk->solver().addRadius(h1, 5.0, false);
            faceSk->solver().addRadius(h2, 5.0, false);
            const auto skDiag = window.solveActiveSketch();

            const uint32_t extNodeId = window.extrudeActiveSketch(15.0, false, QStringLiteral("双孔安装支座"));
            const double vExtruded = nodeVolumeMm3(doc, extNodeId);
            const double expArea   = (50.0 * 26.0) - 2.0 * (kPi * 5.0 * 5.0); // 1300 - 157.07963 = 1142.92037 mm²
            const double expVol    = expArea * 15.0;                          // 17143.8055 mm³

            check(QStringLiteral("07_M2_2DSketchOnPickedBRepFaceAndExtrudeWithInnerHoles"),
                  mountedOnPickedFace
                      && (skDiag.status == MxGcs::SolveStatus::FullyConstrained)
                      && extNodeId != 0
                      && std::abs(vExtruded - expVol) < 12.0,
                  QStringLiteral("mountedZ=%1 mm, sketchDOF=%2, extrudedVol=%3 mm³ (理论 %4 mm³)")
                      .arg(faceSk ? faceSk->sketchPlane().origin.z() : -1.0f, 0, 'f', 2)
                      .arg(skDiag.remainingDofs)
                      .arg(vExtruded, 0, 'f', 1)
                      .arg(expVol, 0, 'f', 1));
        }

        // =====================================================================
        // 8. M2 二维草图绕构造中心轴线 360° 旋转成体 (Revolve Bushing)
        // =====================================================================
        uint32_t revNodeId = 0;
        {
            window.sceneSelection().selectedHits.clear();
            window.sceneSelection().hoveredHit = MxGeo::SmartPickHit{};
            MxSketch::MxSketchDocument* revSk = window.createNew2DSketch(1 /*XZ 前视基准面*/, false);
            // 将旋转草图基准面置于 y = +65 mm 独立展位（normal=(0,-1,0) * (-65) = (0,+65,0)），避免与前排抽壳箱体重叠
            revSk->setPlaneFromDatum(1, -65.0f);
            const MxGcs::EntityId axisLine = revSk->addLineSegment2D(85.0, 0.0, 85.0, 30.0, true); // u=85 竖直构造旋转轴
            // 截面位于 u in [97, 107] -> 相对旋转轴内径 r1 = 12, 外径 r2 = 22, 高 h = 30
            const auto prof = revSk->addRectangle2D(97.0, 0.0, 107.0, 30.0, true);
            revSk->solver().addDistance(prof.p0, prof.p1, 10.0);
            revSk->solver().addDistance(prof.p1, prof.p2, 30.0);
            window.solveActiveSketch();

            revNodeId = window.revolveActiveSketch(360.0, axisLine, QStringLiteral("回转法兰轴套"));
            const double vRev   = nodeVolumeMm3(doc, revNodeId);
            const double expRev = kPi * (22.0 * 22.0 - 12.0 * 12.0) * 30.0; // 32044.245 mm³

            check(QStringLiteral("08_M2_2DSketchRevolveFlangedBushing360"),
                  revNodeId != 0 && std::abs(vRev - expRev) < 15.0,
                  QStringLiteral("revolvedVol=%1 mm³ (理论 π*(22²-12²)*30 = %2 mm³)")
                      .arg(vRev, 0, 'f', 1).arg(expRev, 0, 'f', 1));
        }

        // =====================================================================
        // 9. M2 三维空间草图（正交三轴锁定空间路径）与圆弧折弯过渡空心液压管扫掠 (3D Pipe Sweep)
        // =====================================================================
        {
            MxSketch::MxSketchDocument* sk3d = window.createNew3DSpatialSketch();
            const auto segs = sk3d->addSpatialPolyline3D({
                QVector3D(-110.0f, -25.0f,  0.0f),
                QVector3D(-110.0f, -25.0f, 55.0f),
                QVector3D( -35.0f, -25.0f, 55.0f),
                QVector3D( -35.0f,  45.0f, 55.0f)
            }, true, true);
            const auto diag3d = window.solveActiveSketch();

            const uint32_t pipeNodeId = window.sweepActive3DSketchPipe(
                6.0 /*外半径*/, 4.0 /*内半径*/, 14.0 /*折弯圆弧半径*/, QStringLiteral("高压液压弯管"));
            const double vPipe = nodeVolumeMm3(doc, pipeNodeId);

            // 理论空心环截面积 = π*(6² - 4²) = 20π = 62.83185 mm²
            // 脊线长 = (55 + 75 + 70) - 2 * (2*14 - 0.5*π*14) = 200 - 12.0177 = 187.9823 mm -> V ≈ 11811.3 mm³
            const double expPipeVol = (20.0 * kPi) * (200.0 - 2.0 * (28.0 - 7.0 * kPi));

            check(QStringLiteral("09_M2_3DSpatialSketchOrthogonalRouteAndHollowBendPipeSweep"),
                  segs.size() == 3
                      && (diag3d.maxResidualNorm < 1.0e-9)
                      && pipeNodeId != 0
                      && std::abs(vPipe - expPipeVol) < 250.0,
                  QStringLiteral("3DLegs=%1, residual=%2, hollowPipeVol=%3 mm³ (理论 %4 mm³)")
                      .arg(segs.size())
                      .arg(diag3d.maxResidualNorm, 0, 'e', 2)
                      .arg(vPipe, 0, 'f', 1)
                      .arg(expPipeVol, 0, 'f', 1));
        }

        // =====================================================================
        // 10. D3D11 复合整窗视觉回归截图（同时呈现 3D Transform Gizmo + 翠绿完全约束 2D 草图 + 品红空间测距 + 全部 M1/M2 实体）
        // =====================================================================
        {
            // 在 z = 62 mm 激活一幅完全约束（翠绿）二维草图，同时在 filletedBoxId 上开启 3D Transform Gizmo！
            window.sceneSelection().selectedHits.clear();
            MxSketch::MxSketchDocument* visSk = window.createNew2DSketch(0, false);
            const auto vr = visSk->addRectangle2D(-35.0, -22.0, 35.0, 22.0, true);
            visSk->solver().addDistance(vr.p0, vr.p1, 70.0);
            visSk->solver().addDistance(vr.p1, vr.p2, 44.0);
            const auto vc = visSk->addCircle2D(0.0, 0.0, 11.0, false);
            visSk->solver().addDistance(visSk->solver().entity(vc)->subEntities[0], vr.leftLine,   35.0);
            visSk->solver().addDistance(visSk->solver().entity(vc)->subEntities[0], vr.bottomLine, 22.0);
            visSk->solver().addRadius(vc, 11.0, false);
            window.solveActiveSketch();

            MxGeo::SmartPickHit gizHit;
            gizHit.instanceNodeId = filletedBoxId;
            gizHit.topoKind = MxGeo::TopoKind::Part;
            gizHit.subShapeIndex = 1;
            window.sceneSelection().selectedHits = {gizHit};
            window.setTransformGizmoEnabled(true);
            window.syncTransformGizmoToSelection();

            window.setActiveRibbonTab(1); // 切换展示“几何与草图”功能区完整 M1/M2 工具组
            window.switchUiTheme(0); // 浅色工业主题
            window.primaryViewport()->setStandardView(MxRender::StandardView::Isometric);
            window.primaryViewport()->fitAll();
            window.secondaryViewport()->renderSettings().sectionEnabled = true;
            window.secondaryViewport()->renderSettings().sectionNormal  = QVector3D(0.0f, 0.0f, 1.0f);
            window.secondaryViewport()->renderSettings().sectionOffset  = 15.0f;
            window.secondaryViewport()->setStandardView(MxRender::StandardView::Isometric);
            window.secondaryViewport()->fitAll();
            pumpEvents(6);

            const QImage vpImg = window.primaryViewport()->grabFramebufferImage();
            const int buckets  = countQuantizedColorBuckets(vpImg);

            const QImage shotLight = window.captureCompositeScreenshot();
            const QString lightPath = outDir.filePath(QStringLiteral("m1_m2_parametric_gizmo_light.png"));
            const bool okLight = !shotLight.isNull() && shotLight.save(lightPath);

            window.switchUiTheme(1); // 深色暗夜主题
            pumpEvents(6);
            const QImage shotDark = window.captureCompositeScreenshot();
            const QString darkPath = outDir.filePath(QStringLiteral("m2_sketch_extrude_3dpipe_dark.png"));
            const bool okDark = !shotDark.isNull() && shotDark.save(darkPath);

            window.switchUiTheme(0);
            pumpEvents(3);

            check(QStringLiteral("10_M1M2_D3D11GizmoAndSketchCompositeScreenshots_2560x1600"),
                  buckets >= 30 && okLight && okDark
                  && shotLight.size() == QSize(2560, 1600)
                  && shotDark.size() == QSize(2560, 1600),
                  QStringLiteral("primaryColorBuckets=%1, saved Light(%2x%3) & Dark(%4x%5)")
                      .arg(buckets)
                      .arg(shotLight.width()).arg(shotLight.height())
                      .arg(shotDark.width()).arg(shotDark.height()));
        }

        reportLines.push_back(QStringLiteral("SUMMARY: pass=%1 fail=%2").arg(passCount).arg(failCount));

        QFile reportFile(outDir.filePath(QStringLiteral("m1_m2_smoke_report.txt")));
        if (reportFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        {
            QTextStream ts(&reportFile);
            ts.setCodec("UTF-8");
            for (const QString& l : reportLines)
                ts << l << "\n";
        }

        return (failCount == 0) ? 0 : 1;
    }
} // namespace MxTests
