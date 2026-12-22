#include "M1M2SmokeRunner.h"

#include "GcsSolver/MxGcsSolver.h"
#include "RenderBgfx/MxTransformGizmo.h"
#include "Sketch/MxSketchDocument.h"
#include "UiShell/MxMainWindow.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QLineEdit>
#include <QMouseEvent>
#include <QSet>
#include <QTextStream>
#include <QTimer>
#include <QTreeWidget>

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

        void sendMiddleClick(MxRender::MxBgfxViewport* vp, const QPoint& pos, bool doubleClick)
        {
            auto send = [&](QEvent::Type type) {
                QMouseEvent event(type, pos, vp->mapToGlobal(pos), Qt::MiddleButton,
                                  type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::MiddleButton, Qt::NoModifier);
                QApplication::sendEvent(vp, &event);
            };
            send(QEvent::MouseButtonPress);
            send(QEvent::MouseButtonRelease);
            if (doubleClick)
            {
                send(QEvent::MouseButtonDblClick);
                send(QEvent::MouseButtonRelease);
            }
        }

        void waitForMiddleClick()
        {
            QEventLoop loop;
            QTimer::singleShot(QApplication::doubleClickInterval() + 50, Qt::PreciseTimer, &loop, &QEventLoop::quit);
            loop.exec(QEventLoop::ExcludeUserInputEvents);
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

            // 在真实零件表面双击适屏，第一次释放不得提前设置中心，第二次也不得延迟设置。
            QPointF projectedPivot;
            const bool projected = vp->camera().worldToScreen(pivot0, physW, physH, projectedPivot, nullptr,
                                                              MxRender::MxBgfxContext::instance().homogeneousDepth());
            const QPoint surfacePos = (projectedPivot / dpr).toPoint();
            QVector3D surfacePoint;
            const bool hitSurface = projected && vp->pickSurfaceWorldPointAt(surfacePos, surfacePoint);
            const auto originalMode = vp->navigationPreset();
            const auto originalCenter = vp->rotationCenterMode();
            vp->setNavigationPreset(MxRender::ViewportNavigationPreset::MiddleChordStyle);
            sendMiddleClick(vp, surfacePos, true);
            waitForMiddleClick();
            vp->setNavigationPreset(originalMode);
            check(QStringLiteral("05A_MiddleDoubleClickPreservesPivot"), hitSurface && vp->rotationCenterMode() == originalCenter,
                  QStringLiteral("surface=%1, center=%2").arg(hitSurface).arg(int(vp->rotationCenterMode())));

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

            window.switchToPage(QStringLiteral("几何")); // 展示解耦后的“几何”独立工作台 6 大特征分组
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

        // =====================================================================
        // 11. 自研高级设计特征（直接拾取面带拔模布尔拉伸、沉头工程孔、非对称双距倒角、圆周享元阵列）
        //     与无历史同步直接建模（SyncResizeHole 改孔径 + SyncDeleteFacesAndHeal 删孔自愈合）+ 实时半透明三维预览截图
        // =====================================================================
        {
            window.exitActiveSketch();
            window.setTransformGizmoEnabled(false);
            window.sceneSelection().selectedHits.clear();

            // 11A. 无历史同步直接建模体积精确验证：60x60x20 钢块 (72000 mm³) -> 钻 Ø10 通孔 -> 无历史改孔径 Ø14 -> 删孔自动愈合恢复 72000 mm³
            QMatrix4x4 trSync;
            trSync.translate(155.0f, -45.0f, 0.0f);
            const uint32_t syncBlockId = window.createParametricPrimitive(
                MxGeo::PrimitiveKind::Box, 60.0, 60.0, 20.0, trSync, QStringLiteral("同步建模测试座"));
            const double vSolid0 = nodeVolumeMm3(doc, syncBlockId);

            MxGeo::HoleFeatureSpec simpleHole;
            simpleHole.form          = MxGeo::HoleFormKind::Simple;
            simpleHole.positionWorld = QVector3D(155.0f, -45.0f, 20.0f);
            simpleHole.drillDirWorld = QVector3D(0.0f, 0.0f, -1.0f);
            simpleHole.diameterMm    = 10.0;
            simpleHole.throughAll    = true;
            simpleHole.targetNodeId  = syncBlockId;
            QString featErr;
            const uint32_t holeProto = doc.applyHoleFeature(simpleHole, featErr);
            const double vHole10 = nodeVolumeMm3(doc, syncBlockId);

            // 查找刚钻出的圆柱孔内壁 faceId
            std::vector<uint32_t> cylFaceIds;
            auto collectCylinderFaces = [&](uint32_t nid) {
                cylFaceIds.clear();
                if (const auto* nd = doc.node(nid))
                {
                    if (const auto* pr = doc.prototype(nd->protoId))
                    {
                        for (std::size_t fi = 1; fi < pr->faceMeta.size(); ++fi)
                        {
                            if (pr->faceMeta[fi].kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Cylinder)
                                cylFaceIds.push_back(static_cast<uint32_t>(fi));
                        }
                    }
                }
            };
            collectCylinderFaces(syncBlockId);
            const uint32_t resizedProto = !cylFaceIds.empty()
                ? doc.applySyncResizeHole(syncBlockId, cylFaceIds, 14.0, featErr) : 0u;
            const double vHole14 = nodeVolumeMm3(doc, syncBlockId);

            collectCylinderFaces(syncBlockId);
            const uint32_t healedProto = !cylFaceIds.empty()
                ? doc.applySyncDeleteFacesAndHeal(syncBlockId, cylFaceIds, featErr) : 0u;
            const double vHealedBack = nodeVolumeMm3(doc, syncBlockId);

            // 11B. 在愈合后的实体顶面钻沉头孔 (Counterbored: d=10, cboreD=18, cboreH=5, throughAll) + 双距非对称倒斜角 (3.0 x 1.5)
            MxGeo::HoleFeatureSpec cbHole;
            cbHole.form            = MxGeo::HoleFormKind::Counterbored;
            cbHole.positionWorld   = QVector3D(155.0f, -45.0f, 20.0f);
            cbHole.drillDirWorld   = QVector3D(0.0f, 0.0f, -1.0f);
            cbHole.diameterMm      = 10.0;
            cbHole.cboreDiameterMm = 18.0;
            cbHole.cboreDepthMm    = 5.0;
            cbHole.throughAll      = true;
            cbHole.targetNodeId    = syncBlockId;
            const uint32_t cbProto = doc.applyHoleFeature(cbHole, featErr);
            const double vCounterbored = nodeVolumeMm3(doc, syncBlockId);
            const double expCbRemoved  = (kPi * 9.0 * 9.0 * 5.0) + (kPi * 5.0 * 5.0 * 15.0); // 1272.345 + 1178.097 = 2450.442 mm³

            const auto patNodes = doc.applyCircularPattern(
                revNodeId, QVector3D(85.0f, 65.0f, 0.0f), QVector3D(0.0f, 0.0f, 1.0f), 4, 360.0, false, featErr);
            const uint32_t asymChamferProto = doc.applyAdvancedChamfer(
                syncBlockId, {1}, MxGeo::ChamferMode::TwoDistances, 3.0, 1.5, featErr);

            // 11C. 选中 syncBlockId 的 +Z 顶面并打开“拉伸特征”交互面板，校验 D3D11 实时半透明翡翠青预览体 + 方向圆锥手柄渲染！
            MxGeo::SmartPickHit topFaceHit;
            if (const auto* nd = doc.node(syncBlockId))
            {
                if (const auto* pr = doc.prototype(nd->protoId))
                {
                    for (std::size_t fi = 1; fi < pr->faceMeta.size(); ++fi)
                    {
                        if (pr->faceMeta[fi].kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Plane &&
                            pr->faceMeta[fi].axis.z() > 0.95f && pr->faceMeta[fi].origin.z() > 18.0f)
                        {
                            topFaceHit = doc.enrichGpuPickHit(
                                syncBlockId, MxGeo::TopoKind::Face, static_cast<uint32_t>(fi),
                                QVector3D(175.0f, -45.0f, 80.0f), QVector3D(0.0f, 0.0f, -1.0f), 0.0f);
                            break;
                        }
                    }
                }
            }
            window.sceneSelection().selectedHits = {topFaceHit};
            MxRender::MxBgfxContext::instance().syncDocumentGpuCache(doc);
            window.switchToPage(QStringLiteral("几何"));
            window.openModelingCommandPanel(MxUi::ModelingCommandKind::Extrude);
            window.primaryViewport()->setStandardView(MxRender::StandardView::Isometric);
            window.primaryViewport()->fitAll();
            pumpEvents(6);
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();

            const bool previewActive = window.sceneSelection().featurePreview.active &&
                                       !window.sceneSelection().featurePreview.solidTris.empty() &&
                                       window.sceneSelection().featurePreview.showDirectionArrow;
            const QImage nxPrevShot = window.captureCompositeScreenshot();
            const QString nxPrevPath = outDir.filePath(QStringLiteral("m1_nx_live_feature_preview_2560x1600.png"));
            const bool savedNxPrev = !nxPrevShot.isNull() && nxPrevShot.save(nxPrevPath);

            const double expV10 = 72000.0 - kPi * 25.0 * 20.0; // 70429.204
            const double expV14 = 72000.0 - kPi * 49.0 * 20.0; // 68921.239

            check(QStringLiteral("11_NxFeatures_CounterborePatternSyncModelingAndLivePreview"),
                  holeProto != 0 && resizedProto != 0 && healedProto != 0 && cbProto != 0 && asymChamferProto != 0
                      && std::abs(vSolid0 - 72000.0) < 2.0
                      && std::abs(vHole10 - expV10) < 12.0
                      && std::abs(vHole14 - expV14) < 15.0
                      && std::abs(vHealedBack - 72000.0) < 2.0
                      && std::abs((72000.0 - vCounterbored) - expCbRemoved) < 80.0
                      && patNodes.size() == 3
                      && previewActive && savedNxPrev && nxPrevShot.size() == QSize(2560, 1600),
                  QStringLiteral("SyncHole(Ø10=%1 -> Ø14=%2 -> DeleteHeal=%3 mm³), Counterbore=%4 mm³, CircPat=+%5, LiveGhostTris=%6")
                      .arg(vHole10, 0, 'f', 1)
                      .arg(vHole14, 0, 'f', 1)
                      .arg(vHealedBack, 0, 'f', 1)
                      .arg(vCounterbored, 0, 'f', 1)
                      .arg(patNodes.size())
                      .arg(window.sceneSelection().featurePreview.solidTris.size() / 3));

            window.unEditInfoWindow();
        }

        // =====================================================================
        // 12. 零卡顿帧缓存智能拾取性能基准：200 次悬停拓扑+解析孔轴拾取命中帧缓存、平均耗时 < 0.05 ms/次
        // =====================================================================
        {
            auto* vp = window.primaryViewport();
            auto& ctx = MxRender::MxBgfxContext::instance();
            const int vpW = std::max(vp->width(), 320);
            const int vpH = std::max(vp->height(), 240);

            // 首帧预热生成当前视口 MRT ID 拾取缓存纹理
            ctx.invalidatePickCache();
            (void)ctx.pickAtPixel(doc, vp->camera(), vp->renderSettings(),
                                  MxRender::PickFilterMode::SmartAll, vpW / 2, vpH / 2, vpW, vpH);

            const uint64_t hitsBefore   = ctx.pickCacheHitCount();
            const uint64_t missesBefore = ctx.pickCacheMissCount();

            QElapsedTimer timer;
            timer.start();
            int validHits = 0;
            constexpr int kPickSamples = 200;
            for (int i = 0; i < kPickSamples; ++i)
            {
                const int px = (vpW / 4) + ((i * 17) % (vpW / 2));
                const int py = (vpH / 4) + ((i * 13) % (vpH / 2));
                const auto hit = ctx.pickAtPixel(
                    doc, vp->camera(), vp->renderSettings(),
                    MxRender::PickFilterMode::SmartAll, px, py, vpW, vpH);
                if (hit.isValid())
                    ++validHits;
            }
            const double elapsedMs = static_cast<double>(timer.nsecsElapsed()) / 1.0e6;
            const double avgMsPerPick = elapsedMs / static_cast<double>(kPickSamples);
            const uint64_t cacheHitsDelta   = ctx.pickCacheHitCount() - hitsBefore;
            const uint64_t cacheMissesDelta = ctx.pickCacheMissCount() - missesBefore;

            check(QStringLiteral("12_ZeroStutterFrameCachedHoverSmartPickBenchmark"),
                  cacheHitsDelta == kPickSamples && cacheMissesDelta == 0
                      && validHits > 20 && avgMsPerPick < 0.05,
                  QStringLiteral("200 hover picks total=%1 ms (avg=%2 ms/pick < 0.05 ms), cacheHits=%3/200, gpuFlushes=%4, validTopoHits=%5")
                      .arg(elapsedMs, 0, 'f', 3)
                      .arg(avgMsPerPick, 0, 'f', 4)
                      .arg(cacheHitsDelta)
                      .arg(cacheMissesDelta)
                      .arg(validHits));
        }

        // =====================================================================
        // 13. 商用级草图全能力校验：0mm 基准面、曲线族（中心矩形/长圆槽/正六边形/椭圆/切向弧）、
        //     曲线编辑（快速修剪/二维倒圆/偏置/镜像/三维边投影）、多岛屿带内孔着色域与画布尺寸拾取 + 2560x1600 截图
        // =====================================================================
        {
            // 13A. 曲线编辑与三维投影独立算例验证
            MxSketch::MxSketchDocument editSk(QStringLiteral("曲线编辑校验草图"), false);
            editSk.setPlaneFromDatum(0, 0.0f);
            const auto baseL = editSk.addLineSegment2D(-20.0, 0.0, 20.0, 0.0, false);
            const auto crossL = editSk.addLineSegment2D(0.0, -18.0, 0.0, 18.0, false);
            const bool trimOk = editSk.quickTrimAt2D(QVector2D(0.0f, 12.0f), 4.0); // 剪去上半悬伸段 -> 剩余 [-18, 0]
            const auto tanArc = editSk.addTangentArcFromEndpoint2D(QVector2D(20.0f, 0.0f), QVector2D(1.0f, 0.0f), QVector2D(30.0f, 10.0f), false);
            const auto mirAxis = editSk.addLineSegment2D(-35.0, -25.0, -35.0, 25.0, true);
            const auto mirRes  = editSk.mirrorCurves2D({baseL}, mirAxis);
            const auto offCirc = editSk.addCircle2D(55.0, 0.0, 10.0, false);
            const auto offRes  = editSk.offsetCurves2D({offCirc}, 4.0);

            // 三维实体正交棱边（投影为点）与顶面边界环（投影为闭合四边）投影到草图平面
            MxGeo::SmartPickHit edgeHitForProj;
            edgeHitForProj.instanceNodeId = boxPartId;
            edgeHitForProj.topoKind = MxGeo::TopoKind::Edge;
            edgeHitForProj.subShapeIndex = 1;
            const auto projEdgeRes = editSk.projectExternalBRepTo2D(doc, edgeHitForProj, false, 0.0f);

            MxGeo::SmartPickHit faceHitForProj;
            faceHitForProj.instanceNodeId = boxPartId;
            faceHitForProj.topoKind = MxGeo::TopoKind::Face;
            faceHitForProj.subShapeIndex = 6;
            const auto projFaceRes = editSk.projectExternalBRepTo2D(doc, faceHitForProj, true, 0.0f);

            // 共线约束 Collinear 求解验证（锚定 colA 首端点 y=30，验证 colB 两端点精确共线拉齐至 y=30）
            const auto colA = editSk.addLineSegment2D(-20.0, 30.0, -5.0, 30.0, false);
            const auto colB = editSk.addLineSegment2D(5.0, 34.0, 22.0, 37.0, false);
            editSk.solver().addFixed(editSk.solver().entity(colA)->subEntities[0]);
            editSk.solver().addHorizontal2D(colA);
            editSk.solver().addCollinear2D(colA, colB);
            const auto colDiag = editSk.solveAndDiagnose();
            const QVector2D colB0 = editSk.solver().getPoint2D(editSk.solver().entity(colB)->subEntities[0]);
            const QVector2D colB1 = editSk.solver().getPoint2D(editSk.solver().entity(colB)->subEntities[1]);
            const bool collinearSolved = (colDiag.maxResidualNorm < 1.0e-7)
                                      && std::abs(colB0.y() - 30.0f) < 1.0e-3f
                                      && std::abs(colB1.y() - 30.0f) < 1.0e-3f;

            // 13B. 主视口激活多外岛 + 内孔（圆角中心矩形含长圆槽内孔 + 正六边形含椭圆内孔）草图并校验 0.0 mm 默认基准面
            window.sceneSelection().selectedHits.clear();
            MxSketch::MxSketchDocument* proSk = window.createNew2DSketch(0, true);
            const bool datumZeroOffsetOk = proSk && std::abs(proSk->sketchPlane().origin.z()) < 1.0e-4f;

            // 外岛 1：中心在 (-52, 0) 的 68 x 44 中心矩形 + 四角 R6 二维倒圆 + 内部 22 x 10 长圆直槽孔
            const auto cRect = proSk->addCenterRectangle2D(-52.0, 0.0, 68.0, 44.0, false);
            const auto fArc1 = proSk->filletAtPoint2D(QVector2D(-86.0f,  22.0f), 6.0, 6.0);
            const auto fArc2 = proSk->filletAtPoint2D(QVector2D(-18.0f,  22.0f), 6.0, 6.0);
            const auto slot  = proSk->addStraightSlot2D(QVector2D(-63.0f, 0.0f), QVector2D(-41.0f, 0.0f), 10.0, false);

            // 外岛 2：中心在 (44, 0) 的外接 R=26 正六边形 + 内部 11 x 7 椭圆孔
            const auto hexLines = proSk->addRegularPolygon2D(QVector2D(44.0f, 0.0f), 26.0, 6, 0.0, true, false);
            const auto ellHole  = proSk->addEllipse2D(QVector2D(44.0f, 0.0f), 11.0, 7.0, 0.0, false);

            // 添加画布驱动尺寸标注（水平距离、槽半圆半径、正六边形边长；两处倒圆 R6.0 已由 filletAtPoint2D 自动注入）
            const auto cidSpanH = proSk->solver().addDistance(slot.centerA, slot.centerB, 22.0, 1 /*水平距离*/);
            proSk->solver().setConstraintLabelOffset(cidSpanH, 0.0, -29.0);
            proSk->solver().addRadius(slot.arcB, 5.0, false);
            if (!hexLines.empty())
            {
                const auto* hEnt = proSk->solver().entity(hexLines[0]);
                if (hEnt && hEnt->subEntities.size() >= 2)
                    proSk->solver().addDistance(hEnt->subEntities[0], hEnt->subEntities[1], 26.0, 0);
            }
            (void)cRect;
            (void)ellHole;
            const auto proDiag = proSk->solveAndDiagnose();
            const bool zeroConflictOk = (proDiag.status != MxGcs::SolveStatus::OverConstrained)
                                     && proDiag.conflictingConstraints.empty()
                                     && (proDiag.maxResidualNorm < 1.0e-7);

            std::vector<MxGeo::RenderSolidVertex> shadedTris;
            proSk->buildShadedProfileTriangles(shadedTris);
            const auto callouts = proSk->collectDimensionCallouts(0.25f);
            MxGcs::ConstraintId pickedDimCid = 0;
            if (!callouts.empty())
            {
                const QVector3D rayO = callouts.front().labelWorld + proSk->sketchPlane().normal * 100.0f;
                const QVector3D rayD = -proSk->sketchPlane().normal;
                pickedDimCid = proSk->pickDimensionCallout(rayO, rayD, 0.25f);
            }

            // 验证多外岛 + 嵌套内孔闭合面可无损生成精确 B-Rep 面
            QString profFaceErr;
            const TopoDS_Shape multiIslandFace = proSk->buildPlanarProfileFace(profFaceErr);

            // 切换到新版 5 分组“草图”功能区并打开右侧草图交互与约束导航面板，正视草图平面截取 2560x1600 高清图
            window.switchToPage(QStringLiteral("草图"));
            window.openInteractiveSketchPanel();
            if (window.sketchWorkbench())
                window.sketchWorkbench()->orientCameraToActiveSketch();
            pumpEvents(6);
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();

            const QImage skShot = window.captureCompositeScreenshot();
            const QString skShotPath = outDir.filePath(QStringLiteral("m2_commercial_sketcher_shaded_dims_2560x1600.png"));
            const bool savedSkShot = !skShot.isNull() && skShot.save(skShotPath);

            check(QStringLiteral("13_CommercialSketcher_CurvesEditProjectShadedRegionsAndDimensions"),
                  datumZeroOffsetOk && zeroConflictOk && trimOk && tanArc != 0 && !mirRes.empty() && !offRes.empty()
                      && !projEdgeRes.empty() && projFaceRes.size() >= 2
                      && collinearSolved && fArc1 != 0 && fArc2 != 0 && hexLines.size() == 6
                      && !multiIslandFace.IsNull() && shadedTris.size() >= 36
                      && callouts.size() >= 3 && pickedDimCid != 0
                      && savedSkShot && skShot.size() == QSize(2560, 1600),
                  QStringLiteral("datumZ=0.0, zeroConflict(DOF=%1), trim/fillet/offset/mirror/proj3D(%2+%3)/collinear=OK, multiIslandShadedTris=%4, dimCallouts=%5")
                      .arg(proDiag.remainingDofs)
                      .arg(projEdgeRes.size())
                      .arg(projFaceRes.size())
                      .arg(shadedTris.size() / 3)
                      .arg(callouts.size()));
        }

        // =====================================================================
        // 14. 退出草图后选已保存草图拉伸预览 + 全系非破坏性实时三维几何预览（含源部件自动半透明透视与无损还原）
        // =====================================================================
        {
            // 14A. 点击“完成草图”退出草图环境 (activeSketch == nullptr)，再打开“拉伸特征”验证下拉框自动选中刚保存的多岛草图并生成实时预览！
            window.exitActiveSketch();
            const bool exitedCleanly = (window.activeSketch() == nullptr);
            window.sceneSelection().selectedHits.clear();
            window.switchToPage(QStringLiteral("几何"));
            window.openModelingCommandPanel(MxUi::ModelingCommandKind::Extrude);
            pumpEvents(4);
            const bool postSketchExtrudePreviewOk =
                window.sceneSelection().featurePreview.active &&
                window.sceneSelection().featurePreview.solidTris.size() >= 60 &&
                window.sceneSelection().featurePreview.onArrowDragged != nullptr;
            window.unEditInfoWindow();

            // 14B. 非破坏性世界空间预览构建器逐一校验（不修改原原型体积）
            const double vBeforePrev = nodeVolumeMm3(doc, boxPartId);
            QString pErr;
            const TopoDS_Shape prevFillet = doc.buildEdgeFilletPreviewWorldShape(boxPartId, {1, 2}, 4.0, pErr);
            const TopoDS_Shape prevShell  = doc.buildShellHollowPreviewWorldShape(boxPartId, {1}, 2.0, pErr);
            const TopoDS_Shape prevLinPat = doc.buildLinearPatternPreviewWorldShape(
                boxPartId, QVector3D(1, 0, 0), 3, 75.0, QVector3D(0, 1, 0), 2, 45.0, pErr);
            const double vAfterPrev = nodeVolumeMm3(doc, boxPartId);

            // 14C. 打开“边倒圆特征”面板并预选 boxPartId 的两条顶边，校验源部件临时 74% 半透明透视 + 实时倒圆实体预览 + 关闭面板自动还原 0% 不透明！
            MxGeo::SmartPickHit eHit1, eHit2;
            eHit1.instanceNodeId = boxPartId; eHit1.topoKind = MxGeo::TopoKind::Edge; eHit1.subShapeIndex = 1;
            eHit2.instanceNodeId = boxPartId; eHit2.topoKind = MxGeo::TopoKind::Edge; eHit2.subShapeIndex = 2;
            window.sceneSelection().selectedHits = {eHit1, eHit2};
            const int origTransp = doc.node(boxPartId) ? doc.node(boxPartId)->transparencyPercent : -1;

            window.openModelingCommandPanel(MxUi::ModelingCommandKind::EdgeBlend);
            window.primaryViewport()->setStandardView(MxRender::StandardView::Isometric);
            window.primaryViewport()->fitAll();
            pumpEvents(6);
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();

            const int previewTransp = doc.node(boxPartId) ? doc.node(boxPartId)->transparencyPercent : -1;
            const std::size_t filletPreviewTriCount = window.sceneSelection().featurePreview.solidTris.size() / 3;
            const bool filletGhostOk = window.sceneSelection().featurePreview.active &&
                                       filletPreviewTriCount > 0;

            const QImage filletPrevShot = window.captureCompositeScreenshot();
            const QString filletPrevPath = outDir.filePath(QStringLiteral("m1_detail_fillet_seethrough_preview_2560x1600.png"));
            const bool savedFilletShot = !filletPrevShot.isNull() && filletPrevShot.save(filletPrevPath);

            window.unEditInfoWindow();
            pumpEvents(3);
            const int restoredTransp = doc.node(boxPartId) ? doc.node(boxPartId)->transparencyPercent : -1;

            check(QStringLiteral("14_SavedSketchExtrudeAndNonDestructiveSeeThroughFeaturePreviews"),
                  exitedCleanly && postSketchExtrudePreviewOk
                      && !prevFillet.IsNull() && !prevShell.IsNull() && !prevLinPat.IsNull()
                      && std::abs(vAfterPrev - vBeforePrev) < 1.0e-3
                      && origTransp == 0 && previewTransp >= 70 && restoredTransp == 0
                      && filletGhostOk && savedFilletShot && filletPrevShot.size() == QSize(2560, 1600),
                  QStringLiteral("exitedSketchExtrudePreview=OK, nonDestructive(ΔV=%1), seeThrough(0%%->%2%%->%3%%), filletPreviewTris=%4")
                      .arg(vAfterPrev - vBeforePrev, 0, 'f', 4)
                      .arg(previewTransp)
                      .arg(restoredTransp)
                      .arg(filletPreviewTriCount));
        }

        // =====================================================================
        // 15. Phase 2 独立基准构造图元（偏置/二等分/成角度基准平面、交线基准轴、基准坐标系 + 自定义倾斜基准面建草图拉伸）
        // =====================================================================
        uint32_t tiltedDatumId = 0;
        {
            QString dErr;
            MxGeo::DatumObject dOffset, dBisect, dTilted, dAxis;
            const bool okOff = MxGeo::MxAssemblyDocument::computeDatumPlane(
                MxGeo::DatumPlaneMethod::OffsetFromPlane,
                QVector3D(0, 0, 0), QVector3D(0, 0, 1), QVector3D(), QVector3D(),
                68.0, 0.0, dOffset, dErr);
            dOffset.name = QStringLiteral("顶层偏置基准面_Z68");
            const uint32_t offDid = okOff ? doc.addDatumObject(dOffset) : 0;

            // 对向平行双壁 X = -30 (外法向 -X) 与 X = +30 (外法向 +X) 的对称二等分中面 -> 必严格过 X = 0！
            const bool okBis = MxGeo::MxAssemblyDocument::computeDatumPlane(
                MxGeo::DatumPlaneMethod::BisectorTwoFaces,
                QVector3D(-30.0f, 10.0f, 15.0f), QVector3D(-1.0f, 0.0f, 0.0f),
                QVector3D( 30.0f, 10.0f, 15.0f), QVector3D( 1.0f, 0.0f, 0.0f),
                0.0, 0.0, dBisect, dErr);
            const bool bisectExactMid = okBis && std::abs(dBisect.originWorld.x()) < 1.0e-4f
                                              && std::abs(std::abs(dBisect.normalOrAxis.x()) - 1.0f) < 1.0e-4f;

            // 绕 Y 轴成 30° 倾斜基准平面并在此倾斜基准面上直接新建二维草图拉伸圆柱台
            const bool okTilt = MxGeo::MxAssemblyDocument::computeDatumPlane(
                MxGeo::DatumPlaneMethod::AngleAroundEdge,
                QVector3D(145.0f, 75.0f, 20.0f), QVector3D(0.0f, 0.0f, 1.0f),
                QVector3D(145.0f, 75.0f, 20.0f), QVector3D(0.0f, 1.0f, 0.0f),
                0.0, 30.0, dTilted, dErr);
            dTilted.name = QStringLiteral("30度倾斜草图基准面");
            dTilted.halfWidthMm = 48.0f;
            dTilted.halfHeightMm = 36.0f;
            tiltedDatumId = okTilt ? doc.addDatumObject(dTilted) : 0;

            const bool okAx = MxGeo::MxAssemblyDocument::computeDatumAxis(
                MxGeo::DatumAxisMethod::TwoPlanesIntersection,
                QVector3D(145.0f, 75.0f, 0.0f), QVector3D(1.0f, 0.0f, 0.0f),
                QVector3D(145.0f, 75.0f, 0.0f), QVector3D(0.0f, 1.0f, 0.0f),
                dAxis, dErr);
            dAxis.name = QStringLiteral("交线基准中心轴");
            const uint32_t axDid = okAx ? doc.addDatumObject(dAxis) : 0;

            const MxGeo::DatumObject csysObj = MxGeo::MxAssemblyDocument::makeDatumCsys(
                QVector3D(145.0f, 75.0f, 20.0f), QVector3D(1.0f, 0.0f, 0.0f), dTilted.normalOrAxis,
                QStringLiteral("倾斜局部基准坐标系"));
            const uint32_t csysDid = doc.addDatumObject(csysObj);

            MxSketch::MxSketchDocument* tiltSk = window.sketchWorkbench()
                ? window.sketchWorkbench()->createNew2DSketchOnDatum(tiltedDatumId, false) : nullptr;
            uint32_t tiltBossId = 0;
            double vTiltBoss = 0.0;
            const double expTiltVol = kPi * 12.0 * 12.0 * 18.0;
            if (tiltSk)
            {
                const auto cid = tiltSk->addCircle2D(0.0, 0.0, 12.0, false);
                tiltSk->solver().addRadius(cid, 12.0, false);
                window.solveActiveSketch();
                tiltBossId = window.extrudeActiveSketch(18.0, false, QStringLiteral("倾斜基准特征台"));
                window.exitActiveSketch();
                vTiltBoss = nodeVolumeMm3(doc, tiltBossId);
            }

            check(QStringLiteral("15_Phase2_DatumPlaneAxisCsysAndCustomDatumSketch"),
                  offDid != 0 && bisectExactMid && tiltedDatumId != 0 && axDid != 0 && csysDid != 0
                      && tiltBossId != 0 && std::abs(vTiltBoss - expTiltVol) < 15.0,
                  QStringLiteral("datums=%1, bisectX=%2, tiltedDatumExtrudeVol=%3 mm³ (理论 %4 mm³)")
                      .arg(doc.datums().size())
                      .arg(dBisect.originWorld.x(), 0, 'f', 4)
                      .arg(vTiltBoss, 0, 'f', 1)
                      .arg(expTiltVol, 0, 'f', 1));
        }

        // =====================================================================
        // 16. Phase 2 参数化特征历史树 (PartFeatureTimeline + 持久拓扑命名重匹配 + 上游改参重放 + 抑制/回滚)
        // =====================================================================
        uint32_t histPartId = 0;
        {
            window.sceneSelection().selectedHits.clear();
            MxSketch::MxSketchDocument* hSk = window.createNew2DSketch(0, false);
            MxSketch::SketchPlane hPl = hSk->sketchPlane();
            hPl.origin = QVector3D(145.0f, 0.0f, 0.0f);
            hSk->setSketchPlane(hPl);
            const auto hr = hSk->addCenterRectangle2D(0.0, 0.0, 40.0, 30.0, false);
            hSk->solver().addDistance(hr.p0, hr.p1, 40.0);
            hSk->solver().addDistance(hr.p1, hr.p2, 30.0);
            window.solveActiveSketch();

            // 特征 #1：基座拉伸 H = 20 mm (理论体积 24000 mm³)
            histPartId = window.extrudeActiveSketch(20.0, false, QStringLiteral("参数化历史基座"));
            window.exitActiveSketch();

            const auto* tl0 = doc.partTimeline(histPartId);
            const uint32_t feat1Id = (tl0 && !tl0->features.empty()) ? tl0->features.front().featureId : 0;

            // 定位顶面 (z = 20, normal = +Z) 并施加特征 #2：盲孔 Ø10 × 12 mm
            uint32_t topFaceIdx = 0;
            if (const auto* hn = doc.node(histPartId))
            {
                if (const auto* hp = doc.prototype(hn->protoId))
                {
                    for (std::size_t fi = 1; fi < hp->faceMeta.size(); ++fi)
                        if (hp->faceMeta[fi].kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Plane && hp->faceMeta[fi].axis.z() > 0.95f)
                        { topFaceIdx = static_cast<uint32_t>(fi); break; }
                }
            }
            const uint32_t protoAfterF1 = doc.node(histPartId)->protoId;
            const auto topFaceRef = doc.capturePersistentTopoRefs(histPartId, MxGeo::TopoKind::Face, {topFaceIdx});

            MxGeo::HoleFeatureSpec holeSp;
            holeSp.form = MxGeo::HoleFormKind::Simple;
            holeSp.positionWorld = QVector3D(145.0f, 0.0f, 20.0f);
            holeSp.drillDirWorld = QVector3D(0.0f, 0.0f, -1.0f);
            holeSp.diameterMm = 10.0;
            holeSp.depthMm = 12.0;
            holeSp.tipAngleDeg = 118.0;
            holeSp.targetNodeId = histPartId;
            QString hErr;
            const uint32_t protoAfterF2 = doc.applyHoleFeature(holeSp, hErr);

            MxGeo::PartFeatureRecord recHole;
            recHole.targetNodeId = histPartId;
            recHole.kind = MxGeo::FeatureRecordKind::Hole;
            recHole.name = QStringLiteral("顶面定位盲孔 (Ø10)");
            recHole.preFeatureProtoId = protoAfterF1;
            recHole.resultProtoId = protoAfterF2;
            recHole.p1 = 10.0; recHole.p2 = 12.0;
            recHole.modeA = int(MxGeo::HoleFormKind::Simple); recHole.modeB = 118;
            recHole.vecOrigin = holeSp.positionWorld; recHole.vecDir = holeSp.drillDirWorld;
            recHole.topoRefs = topFaceRef;
            const uint32_t feat2Id = doc.recordPartFeature(std::move(recHole));

            // 定位顶面一条水平棱边并施加特征 #3：变半径倒圆 R1=1.5 -> R2=3.5 mm
            uint32_t topEdgeIdx = 1;
            if (const auto* hp = doc.prototype(doc.node(histPartId)->protoId))
            {
                for (int ei = 1; ei <= hp->edgeMap.Extent(); ++ei)
                {
                    if (ei < static_cast<int>(hp->edgeMeta.size()) &&
                        hp->edgeMeta[ei].kind == MxGeo::AnalyticFeatureMeta::FeatureKind::LineEdge &&
                        hp->edgeMeta[ei].origin.z() > 18.0f)
                    {
                        topEdgeIdx = static_cast<uint32_t>(ei);
                        break;
                    }
                }
            }
            const auto topEdgeRef = doc.capturePersistentTopoRefs(histPartId, MxGeo::TopoKind::Edge, {topEdgeIdx});
            MxGeo::VarRadiusFilletSpec vfSp;
            vfSp.targetNodeId = histPartId;
            vfSp.edgeSubIndices = {topEdgeIdx};
            vfSp.startRadiusMm = 1.5;
            vfSp.endRadiusMm = 3.5;
            const uint32_t protoAfterF3 = doc.applyVarRadiusFilletFeature(vfSp, hErr);

            MxGeo::PartFeatureRecord recVf;
            recVf.targetNodeId = histPartId;
            recVf.kind = MxGeo::FeatureRecordKind::VarRadiusFillet;
            recVf.name = QStringLiteral("顶边变半径倒圆 (R1.5~3.5)");
            recVf.preFeatureProtoId = protoAfterF2;
            recVf.resultProtoId = protoAfterF3;
            recVf.p1 = 1.5; recVf.p2 = 3.5;
            recVf.topoRefs = topEdgeRef;
            const uint32_t feat3Id = doc.recordPartFeature(std::move(recVf));
            (void)feat3Id;

            const double volH20 = nodeVolumeMm3(doc, histPartId);

            // 核心测试：双击回溯修改上游特征 #1 拉伸高度从 20 mm -> 35 mm (+18000 mm³)，全链自动重放下游盲孔与顶边变半径倒圆！
            const auto skResolver = [&window](int si) -> TopoDS_Shape {
                if (si < 0 || static_cast<std::size_t>(si) >= window.sketches().size()) return TopoDS_Shape();
                QString de;
                return window.sketches()[static_cast<std::size_t>(si)]->buildPlanarProfileFace(de);
            };
            MxGeo::PartFeatureRecord updF1 = *doc.findFeatureRecord(feat1Id);
            updF1.p1 = 35.0;
            updF1.name = QStringLiteral("草图拉伸 (35mm)");
            const bool replayEditOk = doc.updateFeatureRecordAndReplay(feat1Id, updF1, hErr, skResolver);
            const double volH35 = nodeVolumeMm3(doc, histPartId);

            // 抑制特征 #2（盲孔），保留特征 #3（变半径倒圆）
            const bool suppressOk = doc.setFeatureSuppressedAndReplay(feat2Id, true, hErr, skResolver);
            const double volHoleSuppressed = nodeVolumeMm3(doc, histPartId);
            const bool unsuppressOk = doc.setFeatureSuppressedAndReplay(feat2Id, false, hErr, skResolver);
            const double volHoleRestored = nodeVolumeMm3(doc, histPartId);

            // 历史回滚至第 1 个特征（纯 40x30x35 = 42000 mm³），再恢复至末尾
            const bool rbOk = doc.rollbackPartToFeatureCount(histPartId, 1, hErr, skResolver);
            const double volRollback1 = nodeVolumeMm3(doc, histPartId);
            const bool rbRestoreOk = doc.rollbackPartToFeatureCount(histPartId, -1, hErr, skResolver);
            const double volRollbackEnd = nodeVolumeMm3(doc, histPartId);

            check(QStringLiteral("16_Phase2_FeatureHistoryNavigatorReplaySuppressAndRollback"),
                  replayEditOk && std::abs((volH35 - volH20) - 18000.0) < 25.0
                      && (volH35 < 42000.0 - 800.0)
                      && suppressOk && (volHoleSuppressed > volH35 + 750.0)
                      && unsuppressOk && std::abs(volHoleRestored - volH35) < 2.0
                      && rbOk && std::abs(volRollback1 - 42000.0) < 5.0
                      && rbRestoreOk && std::abs(volRollbackEnd - volH35) < 2.0,
                  QStringLiteral("H20=%1 -> H35=%2 (Δ=%3), HoleSuppressed=%4, Rollback#1=%5")
                      .arg(volH20, 0, 'f', 1)
                      .arg(volH35, 0, 'f', 1)
                      .arg(volH35 - volH20, 0, 'f', 1)
                      .arg(volHoleSuppressed, 0, 'f', 1)
                      .arg(volRollback1, 0, 'f', 1));
        }

        // =====================================================================
        // 17. Phase 2 引导扫掠(扭转+缩放)、自由曲面(桥接/补片/延伸/修剪)、加强筋与三维螺旋真螺纹
        // =====================================================================
        uint32_t threadedShaftId = 0;
        {
            QString fErr;
            // 17A. 扭转 90° + 末端 0.65 缩放的空间样条引导扫掠实体
            MxSketch::MxSketchDocument secSk(QStringLiteral("扫掠矩形截面"), false);
            secSk.addCenterRectangle2D(0.0, 0.0, 16.0, 10.0, false);
            secSk.solveAndDiagnose();
            MxSketch::MxSketchDocument spnSk(QStringLiteral("三维扫掠引导样条"), true);
            spnSk.addSpatialSpline3D({
                QVector3D(195.0f, -15.0f,  0.0f),
                QVector3D(205.0f,   5.0f, 22.0f),
                QVector3D(192.0f,  28.0f, 46.0f),
                QVector3D(208.0f,  48.0f, 68.0f)
            });
            MxGeo::SweptSectionSpec swSp;
            swSp.sectionWorldShape = secSk.buildCurveWireWorld(fErr);
            swSp.spineWorldWire    = spnSk.buildCurveWireWorld(fErr);
            swSp.twistAngleDeg     = 90.0;
            swSp.endScaleFactor    = 0.65;
            swSp.makeSolid         = true;
            swSp.frenetMode        = true;
            swSp.featureName       = QStringLiteral("扭转锥化引导扫掠体");
            uint32_t sweptNodeId = 0;
            const uint32_t swProto = doc.applySweptSectionFeature(swSp, fErr, &sweptNodeId);
            const double vSwept = nodeVolumeMm3(doc, sweptNodeId);

            // 17B. 桥接过渡曲面 + 延伸片体 + 修剪体
            MxGeo::BridgeSurfaceSpec brSp;
            brSp.edgeWorldA = doc.extractSubShapeInWorld(boxPartId, MxGeo::TopoKind::Edge, 1, 0.0f);
            brSp.edgeWorldB = doc.extractSubShapeInWorld(sweptNodeId, MxGeo::TopoKind::Edge, 1, 0.0f);
            brSp.tangentG1  = true;
            uint32_t bridgeNodeId = 0;
            const uint32_t brProto = doc.applyBridgeSurfaceFeature(brSp, fErr, &bridgeNodeId);

            MxGeo::ExtendSheetSpec extSp;
            extSp.targetNodeId = bridgeNodeId;
            extSp.extensionLengthMm = 8.0;
            const uint32_t extProto = (bridgeNodeId != 0) ? doc.applyExtendSheetFeature(extSp, fErr) : 0;

            QMatrix4x4 trimTr;
            trimTr.translate(195.0f, -65.0f, 0.0f);
            const uint32_t trimBoxId = window.createParametricPrimitive(
                MxGeo::PrimitiveKind::Box, 30.0, 24.0, 20.0, trimTr, QStringLiteral("待修剪毛坯"));
            const double vBeforeTrim = nodeVolumeMm3(doc, trimBoxId);
            MxGeo::TrimBodySpec trmSp;
            trmSp.targetNodeId = trimBoxId;
            trmSp.planeOriginWorld = QVector3D(195.0f, -65.0f, 10.0f); // Box 以 X=195 为中心 [-15,+15]，X=195 严格对称平分！
            trmSp.planeNormalWorld = QVector3D(1.0f, 0.0f, 0.0f);
            const uint32_t trmProto = doc.applyTrimBodyOrSheetFeature(trmSp, fErr);
            const double vAfterTrim = nodeVolumeMm3(doc, trimBoxId);

            // 17C. L 型角支座 + 开放斜线草图加强筋（验证严丝合缝融合且背面零穿刺！）
            // lBaseId: 中心 (80,-85)，宽 36 -> X ∈ [62..98], Y ∈ [-99..-71], Z ∈ [0..8]
            // lWallId: 中心 (66,-85)，宽 8  -> X ∈ [62..70], Y ∈ [-99..-71], Z ∈ [0..36] (左侧立壁！)
            QMatrix4x4 lTr1, lTr2;
            lTr1.translate(80.0f, -85.0f, 0.0f);
            lTr2.translate(66.0f, -85.0f, 0.0f);
            const uint32_t lBaseId = window.createParametricPrimitive(
                MxGeo::PrimitiveKind::Box, 36.0, 28.0, 8.0, lTr1, QStringLiteral("角支座带加强筋"));
            const uint32_t lWallId = window.createParametricPrimitive(
                MxGeo::PrimitiveKind::Box, 8.0, 28.0, 36.0, lTr2, QStringLiteral("角支座立壁"));
            doc.applyBooleanOperation(MxGeo::BooleanOp::Fuse, lBaseId, lWallId, true, fErr);
            const double vLBeforeRib = nodeVolumeMm3(doc, lBaseId);
            const MxGeo::BBox3D lBoundsBefore = doc.prototype(doc.node(lBaseId)->protoId)->localBounds;

            MxSketch::MxSketchDocument ribSk(QStringLiteral("加强筋斜撑轮廓"), false);
            MxSketch::SketchPlane ribPl;
            ribPl.origin = QVector3D(80.0f, -85.0f, 0.0f); // L 支座对称中面 Y = -85
            ribPl.xAxis  = QVector3D(1.0f, 0.0f, 0.0f);
            ribPl.yAxis  = QVector3D(0.0f, 0.0f, 1.0f);
            ribPl.normal = QVector3D(0.0f, 1.0f, 0.0f);
            ribSk.setSketchPlane(ribPl);
            // 从立壁内侧面 (world X=70 => u=-10, Z=30) 到水平底板顶面 (world X=92 => u=+12, Z=8) 的单条开放斜线！
            ribSk.addLineSegment2D(-10.0, 30.0, 12.0, 8.0, false);

            MxGeo::RibFeatureSpec ribSp;
            ribSp.profileCurveWorld = ribSk.buildCurveWireWorld(fErr);
            ribSp.sketchOriginWorld = ribPl.origin;
            ribSp.sketchNormalWorld = ribPl.normal;
            ribSp.intoBodyDirWorld  = QVector3D(-1.0f, 0.0f, -1.0f).normalized();
            ribSp.thicknessMm       = 5.0;
            ribSp.parallelToSketchPlane = true;
            ribSp.targetNodeId      = lBaseId;
            const uint32_t ribProto = doc.applyRibFeature(ribSp, fErr);
            const double vLAfterRib = nodeVolumeMm3(doc, lBaseId);
            const auto* lProtoAfter = doc.prototype(ribProto);
            const bool ribNoBackProtrusion = lProtoAfter &&
                (lProtoAfter->localBounds.minPt.x() >= lBoundsBefore.minPt.x() - 0.05f) &&
                (lProtoAfter->localBounds.minPt.z() >= lBoundsBefore.minPt.z() - 0.05f);

            // 17D. 三维螺旋实体真螺纹 (M16×2.0 外螺纹螺栓轴)
            QMatrix4x4 shTr;
            shTr.translate(135.0f, -71.0f, 0.0f);
            threadedShaftId = window.createParametricPrimitive(
                MxGeo::PrimitiveKind::Cylinder, 8.0 /*Ø16 => R=8*/, 26.0, 0.0, shTr, QStringLiteral("M16三维真螺纹轴"));
            const double vShaftBefore = nodeVolumeMm3(doc, threadedShaftId);
            uint32_t cylFaceIdx = 1;
            if (const auto* sp = doc.prototype(doc.node(threadedShaftId)->protoId))
            {
                for (std::size_t fi = 1; fi < sp->faceMeta.size(); ++fi)
                    if (sp->faceMeta[fi].kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Cylinder)
                    { cylFaceIdx = static_cast<uint32_t>(fi); break; }
            }
            MxGeo::ThreadFeatureSpec thSp;
            thSp.targetNodeId = threadedShaftId;
            thSp.cylinderFaceSubIndex = cylFaceIdx;
            thSp.pitchMm = 2.0;
            thSp.threadLengthMm = 18.0;
            thSp.designation = QStringLiteral("螺旋螺纹 M16×2.0");
            const uint32_t oldShP = doc.node(threadedShaftId)->protoId;
            const auto shRefs = doc.capturePersistentTopoRefs(threadedShaftId, MxGeo::TopoKind::Face, {cylFaceIdx});
            const uint32_t thProto = doc.applyThreadFeature(thSp, fErr);
            if (thProto != 0)
            {
                MxGeo::PartFeatureRecord thRec;
                thRec.targetNodeId = threadedShaftId;
                thRec.kind = MxGeo::FeatureRecordKind::Thread;
                thRec.name = thSp.designation;
                thRec.preFeatureProtoId = oldShP;
                thRec.resultProtoId = thProto;
                thRec.p1 = thSp.pitchMm;
                thRec.p2 = thSp.threadLengthMm;
                thRec.topoRefs = shRefs;
                doc.recordPartFeature(std::move(thRec));
            }
            const double vShaftAfter = nodeVolumeMm3(doc, threadedShaftId);
            const double threadCutVol = vShaftBefore - vShaftAfter;

            check(QStringLiteral("17_Phase2_SweptTwistRibHelicalThreadFreeformBridgeExtendAndTrim"),
                  swProto != 0 && vSwept > 1500.0
                      && brProto != 0 && extProto != 0
                      && trmProto != 0 && std::abs(vAfterTrim - 0.5 * vBeforeTrim) < 5.0
                      && ribProto != 0 && (vLAfterRib - vLBeforeRib) > 900.0 && ribNoBackProtrusion
                      && thProto != 0 && threadCutVol > 180.0 && threadCutVol < 2600.0,
                  QStringLiteral("sweptVol=%1, bridge+extend=OK, trimHalf(%2/%3), ribAdd=%4(noProtrude=%5), M16ThreadCut=%6 mm³")
                      .arg(vSwept, 0, 'f', 1)
                      .arg(vAfterTrim, 0, 'f', 1).arg(vBeforeTrim, 0, 'f', 1)
                      .arg(vLAfterRib - vLBeforeRib, 0, 'f', 1)
                      .arg(ribNoBackProtrusion)
                      .arg(threadCutVol, 0, 'f', 1));
        }

        // =====================================================================
        // 18. Phase 2 三维装配配合定位网络 (Concentric 同轴 + DistanceOffset 轴向偏置复合定位 + 2560x1600 全景截图)
        // =====================================================================
        {
            QString mErr;
            // 基准轴承座：中心位于 (182, 59, 0)，尺寸 34x34x20，正中心带 Ø14 通孔 (圆心 182, 59, z∈[0,20])
            QMatrix4x4 hsgTr;
            hsgTr.translate(182.0f, 59.0f, 0.0f);
            const uint32_t mateHsgId = window.createParametricPrimitive(
                MxGeo::PrimitiveKind::Box, 34.0, 34.0, 20.0, hsgTr, QStringLiteral("配合基准轴承座"));
            MxGeo::HoleFeatureSpec boreSp;
            boreSp.form = MxGeo::HoleFormKind::Simple;
            boreSp.positionWorld = QVector3D(182.0f, 59.0f, 20.0f);
            boreSp.drillDirWorld = QVector3D(0.0f, 0.0f, -1.0f);
            boreSp.diameterMm = 14.0;
            boreSp.throughAll = true;
            boreSp.targetNodeId = mateHsgId;
            doc.applyHoleFeature(boreSp, mErr);

            // 待装配定位销轴：初始故意倾斜 35° 并远离轴承座置于 (235, 115, 62)！
            QMatrix4x4 pinTr;
            pinTr.translate(235.0f, 115.0f, 62.0f);
            pinTr.rotate(35.0f, QVector3D(1.0f, -1.0f, 0.2f));
            const uint32_t matePinId = window.createParametricPrimitive(
                MxGeo::PrimitiveKind::Cylinder, 7.0 /*Ø14 配合轴*/, 28.0, 0.0, pinTr, QStringLiteral("配合从动定位销"));

            // 提取轴承座内孔圆柱面 & 顶面 (+Z)，以及销轴外圆柱面 & 底端面 (-Z)
            MxGeo::SmartPickHit hsgBoreHit, hsgTopHit, pinCylHit, pinBotHit;
            if (const auto* hp = doc.prototype(doc.node(mateHsgId)->protoId))
            {
                for (std::size_t fi = 1; fi < hp->faceMeta.size(); ++fi)
                {
                    if (hp->faceMeta[fi].kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Cylinder)
                        hsgBoreHit = doc.enrichGpuPickHit(mateHsgId, MxGeo::TopoKind::Face, uint32_t(fi), {182, 59, 50}, {0, 0, -1});
                    else if (hp->faceMeta[fi].kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Plane && hp->faceMeta[fi].axis.z() > 0.95f)
                        hsgTopHit = doc.enrichGpuPickHit(mateHsgId, MxGeo::TopoKind::Face, uint32_t(fi), {170, 50, 50}, {0, 0, -1});
                }
            }
            if (const auto* pp = doc.prototype(doc.node(matePinId)->protoId))
            {
                for (std::size_t fi = 1; fi < pp->faceMeta.size(); ++fi)
                {
                    if (pp->faceMeta[fi].kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Cylinder)
                        pinCylHit = doc.enrichGpuPickHit(matePinId, MxGeo::TopoKind::Face, uint32_t(fi), {235, 115, 90}, {0, 0, -1});
                    else if (pp->faceMeta[fi].kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Plane && pp->faceMeta[fi].origin.z() < 1.0f)
                        pinBotHit = doc.enrichGpuPickHit(matePinId, MxGeo::TopoKind::Face, uint32_t(fi), {235, 115, 90}, {0, 0, -1});
                }
            }

            // 配合 #1：同轴配合 (Concentric)
            MxGeo::AssemblyMateConstraint m1 = doc.makeMateFromPicks(
                MxGeo::AssemblyMateKind::Concentric, pinCylHit, hsgBoreHit, 0, 0.0, false);
            m1.name = QStringLiteral("同轴配合_销轴与轴承孔");
            const uint32_t mid1 = doc.addAssemblyMate(m1, mErr);

            // 重新获取同轴旋转后的销轴底面拾取命中，叠加配合 #2：距离偏置配合 (底面距轴承座顶面 z=20 保持 +6.0 mm 间隙 => 底面 z = 26.0 mm！)
            if (const auto* pp = doc.prototype(doc.node(matePinId)->protoId))
            {
                for (std::size_t fi = 1; fi < pp->faceMeta.size(); ++fi)
                {
                    const QVector3D wn = doc.node(matePinId)->worldTransform.mapVector(pp->faceMeta[fi].axis);
                    if (pp->faceMeta[fi].kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Plane && wn.z() < -0.95f)
                    {
                        pinBotHit = doc.enrichGpuPickHit(matePinId, MxGeo::TopoKind::Face, uint32_t(fi), {182, 59, 90}, {0, 0, -1});
                        break;
                    }
                }
            }
            MxGeo::AssemblyMateConstraint m2 = doc.makeMateFromPicks(
                MxGeo::AssemblyMateKind::DistanceOffset, pinBotHit, hsgTopHit, 0, 6.0, false);
            m2.name = QStringLiteral("距离配合_轴端间隙6mm");
            const uint32_t mid2 = doc.addAssemblyMate(m2, mErr);

            // 验证销轴局部原点 (0,0,0) 被精确装配至世界坐标 (182.0, 59.0, 26.0)，且局部 +Z 轴严格对齐世界 +Z！
            const QMatrix4x4 finalPinW = doc.node(matePinId)->worldTransform;
            const QVector3D pinWorldBase = finalPinW.map(QVector3D(0.0f, 0.0f, 0.0f));
            const QVector3D pinWorldAxis = finalPinW.mapVector(QVector3D(0.0f, 0.0f, 1.0f)).normalized();
            const float radialErr = QVector2D(pinWorldBase.x() - 182.0f, pinWorldBase.y() - 59.0f).length();
            const float axialErr  = std::abs(pinWorldBase.z() - 26.0f);
            const float axisDot   = std::abs(QVector3D::dotProduct(pinWorldAxis, QVector3D(0.0f, 0.0f, 1.0f)));

            // 打开“三维螺旋螺纹”面板并刷新模型树（同时呈现 7 分组“几何”功能区、模型树特征历史子节点/基准/装配配合、三维基准平面、螺旋真螺纹、加强筋与扭转扫掠体）
            window.refreshAssemblyTree();
            window.switchToPage(QStringLiteral("几何"));
            MxGeo::SmartPickHit thSel;
            thSel.instanceNodeId = threadedShaftId;
            thSel.topoKind = MxGeo::TopoKind::Face;
            thSel.subShapeIndex = 1;
            window.sceneSelection().selectedHits = {thSel};
            window.openModelingCommandPanel(MxUi::ModelingCommandKind::AssemblyMate);
            window.primaryViewport()->setStandardView(MxRender::StandardView::Isometric);
            window.primaryViewport()->fitAll();
            if (QTreeWidget* tw = window.assemblyTreeWidget())
                tw->scrollToBottom();
            pumpEvents(6);
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();

            const QImage p2Shot = window.captureCompositeScreenshot();
            const QString p2ShotPath = outDir.filePath(QStringLiteral("m1_phase2_cad_helical_thread_rib_swept_datum_2560x1600.png"));
            const bool savedP2Shot = !p2Shot.isNull() && p2Shot.save(p2ShotPath);
            window.unEditInfoWindow();

            check(QStringLiteral("18_Phase2_3DAssemblyMatesConcentricOffsetAndVisualAudit_2560x1600"),
                  mid1 != 0 && mid2 != 0
                      && radialErr < 1.0e-3f && axialErr < 1.0e-3f && axisDot > 0.9999f
                      && savedP2Shot && p2Shot.size() == QSize(2560, 1600),
                  QStringLiteral("mates=%1, pinBase=(%2,%3,%4) [expect (182,59,26)], radialErr=%5 mm, axialErr=%6 mm, axisDot=%7")
                      .arg(doc.assemblyMates().size())
                      .arg(pinWorldBase.x(), 0, 'f', 3)
                      .arg(pinWorldBase.y(), 0, 'f', 3)
                      .arg(pinWorldBase.z(), 0, 'f', 3)
                      .arg(radialErr, 0, 'e', 2)
                      .arg(axialErr, 0, 'e', 2)
                      .arg(axisDot, 0, 'f', 5));
        }

        // =====================================================================
        // 19. 草图与三维交互深度对齐全链路验证：
        //     创建草图向导 + 中键确认 -> 任务环境 6 分组顶栏 -> 画圆专属面板(直径Ø/半径R双向联动)
        //     -> 自动预览尺寸生成/圆周拖拽松弛/点击锁定转正 -> 制作拐角 MakeCorner & 快速尺寸 RapidDimension
        //     -> 草图直达三维拉伸自动倾角 + 三维圆锥手柄旁实时数值胶丸 + 双 2560x1600 高清截图
        // =====================================================================
        {
            window.exitActiveSketch();
            window.unEditInfoWindow();
            window.sceneSelection().selectedHits.clear();

            // 19A. 打开“创建草图”平面向导，验证三维草图平面预览激活，随后在视口发送鼠标中键单击直接确认进入草图任务环境！
            window.sketchWorkbench()->openCreateSketchWizardPanel(false);
            pumpEvents(4);
            const bool wizardPreviewOk = window.sceneSelection().featurePreview.active
                && window.sceneSelection().featurePreview.showDirectionArrow;

            auto* vp = window.primaryViewport();
            const QPoint centerPt(vp->width() / 2, vp->height() / 2);
            int confirmations = 0;
            const auto confirmHook = QObject::connect(vp, &MxRender::MxBgfxViewport::middleClickConfirmRequested,
                                                      &window, [&] { ++confirmations; });
            auto* originalPanel = window.mainWidget();
            sendMiddleClick(vp, centerPt, true);
            waitForMiddleClick();
            const bool doubleClickSafe = confirmations == 0 && originalPanel && window.mainWidget() == originalPanel;

            // 旧面板的延迟单击不允许提交随后打开的面板。
            sendMiddleClick(vp, centerPt, false);
            window.unEditInfoWindow();
            window.sketchWorkbench()->openCreateSketchWizardPanel(false);
            waitForMiddleClick();
            const bool replacementSafe = confirmations == 0;

            sendMiddleClick(vp, centerPt, false);
            waitForMiddleClick();
            pumpEvents(5);
            QObject::disconnect(confirmHook);
            check(QStringLiteral("19A_MiddleClickConfirmOnlyOriginalPanel"),
                  doubleClickSafe && replacementSafe && confirmations == 1,
                  QStringLiteral("doubleClickSafe=%1, replacementSafe=%2, confirmations=%3")
                      .arg(doubleClickSafe).arg(replacementSafe).arg(confirmations));

            MxSketch::MxSketchDocument* uxSk = window.activeSketch();
            const bool mmbEnteredSketchOk = (uxSk != nullptr)
                && !uxSk->is3DSketch()
                && (window.currentTabText() == QStringLiteral("草图"));

            // 19B. 激活“圆”工具并打开专属“圆”参数面板，核验左侧存在圆心 U/V 与 直径 Ø / 半径 R 输入框！
            window.sketchWorkbench()->activateInteractiveSketchTool(MxRender::SketchDrawTool::DrawCircle, false);
            window.sketchWorkbench()->openSketchToolPanel(MxRender::SketchDrawTool::DrawCircle);
            pumpEvents(4);
            int circleLineEditCount = 0;
            if (QWidget* mwPanel = window.mainWidget())
                circleLineEditCount = mwPanel->findChildren<QLineEdit*>().size();

            // 在视口模拟鼠标点击圆心 (-28, 8) -> 移动至 (-6, 8) (R=22, Ø=44) -> 点击落笔，校验自动生成可松弛直径标尺！
            bool autoDimCreatedOk = false;
            bool autoDimRelaxDragOk = false;
            bool autoDimPromoteHardOk = false;
            bool makeCornerOk = false;
            bool rapidDimOk = false;
            if (uxSk)
            {
                uxSk->clear(false);
                uxSk->setPlaneFromDatum(0, 88.0f); // 置于上方清爽平面便于 2560x1600 全景高清审阅
                window.sketchWorkbench()->orientCameraToActiveSketch();
                pumpEvents(4);

                const int physW = std::max(int(std::lround(vp->width() * vp->devicePixelRatioF())), 64);
                const int physH = std::max(int(std::lround(vp->height() * vp->devicePixelRatioF())), 64);
                const qreal dpr = std::max(vp->devicePixelRatioF(), 1.0);
                QPointF spCenter, spRim;
                vp->camera().worldToScreen(uxSk->sketchPlane().toWorld(QVector2D(-28.0f, 8.0f)), physW, physH, spCenter, nullptr,
                                           MxRender::MxBgfxContext::instance().homogeneousDepth());
                vp->camera().worldToScreen(uxSk->sketchPlane().toWorld(QVector2D(-6.0f, 8.0f)), physW, physH, spRim, nullptr,
                                           MxRender::MxBgfxContext::instance().homogeneousDepth());
                const QPoint p0(int(std::lround(spCenter.x() / dpr)), int(std::lround(spCenter.y() / dpr)));
                const QPoint p1(int(std::lround(spRim.x() / dpr)),    int(std::lround(spRim.y() / dpr)));

                QMouseEvent cPress0(QEvent::MouseButtonPress, p0, vp->mapToGlobal(p0), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                QMouseEvent cRel0(QEvent::MouseButtonRelease, p0, vp->mapToGlobal(p0), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                QMouseEvent cMove1(QEvent::MouseMove, p1, vp->mapToGlobal(p1), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
                QMouseEvent cPress1(QEvent::MouseButtonPress, p1, vp->mapToGlobal(p1), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                QMouseEvent cRel1(QEvent::MouseButtonRelease, p1, vp->mapToGlobal(p1), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(vp, &cPress0);
                QApplication::sendEvent(vp, &cRel0);
                QApplication::sendEvent(vp, &cMove1);
                QApplication::sendEvent(vp, &cPress1);
                QApplication::sendEvent(vp, &cRel1);
                pumpEvents(4);

                MxGcs::EntityId drawnCircleId = 0;
                for (const auto& e : uxSk->solver().entities())
                    if (e.kind == MxGcs::SketchEntityKind::Circle2D)
                        drawnCircleId = e.id;

                MxGcs::ConstraintId autoCid = 0;
                for (const auto& c : uxSk->solver().constraints())
                {
                    if (c.kind == MxGcs::ConstraintKind::DiameterOrRadius && c.entityA == drawnCircleId && c.isAutoPreview)
                        autoCid = c.id;
                }
                autoDimCreatedOk = (drawnCircleId != 0 && autoCid != 0);

                // 验证圆周半径拖拽：自动预览尺寸自动松弛并同步刷新为新直径 Ø56.0 (R=28.0)！
                if (autoDimCreatedOk)
                {
                    uxSk->solver().solveWithCircleRadiusDrag2D(drawnCircleId, 28.0);
                    uxSk->solveAndDiagnose();
                    const auto* cAfterDrag = uxSk->solver().constraint(autoCid);
                    autoDimRelaxDragOk = cAfterDrag && cAfterDrag->isAutoPreview
                        && std::abs(uxSk->solver().getCircleRadius(drawnCircleId) - 28.0) < 0.05
                        && std::abs(cAfterDrag->value - 56.0) < 0.1;

                    // 点击改值为精确 Ø50.0 -> 自动升级为硬驱动尺寸 (isAutoPreview == false)
                    uxSk->solver().updateConstraintValue(autoCid, 50.0);
                    uxSk->solveAndDiagnose();
                    const auto* cHard = uxSk->solver().constraint(autoCid);
                    autoDimPromoteHardOk = cHard && !cHard->isAutoPreview
                        && std::abs(uxSk->solver().getCircleRadius(drawnCircleId) - 25.0) < 1.0e-4;
                }

                // 验证“制作拐角 (makeCorner2D)”：两条十字交叉悬伸直线求交修剪为精确 L 形尖角 (-85, -35) -> (-60, -35) -> (-60, -12)
                const auto lnH = uxSk->addLineSegment2D(-85.0, -35.0, -42.0, -35.0, false);
                const auto lnV = uxSk->addLineSegment2D(-60.0, -52.0, -60.0, -12.0, false);
                makeCornerOk = uxSk->makeCorner2D(lnH, QVector2D(-78.0f, -35.0f), lnV, QVector2D(-60.0f, -18.0f));

                // 添加带自动宽/高标尺的外框矩形与交互式快速尺寸 (RapidDimension 测量圆心至底边距离)
                const auto outerR = uxSk->addCenterRectangle2D(0.0, 0.0, 145.0, 96.0, false);
                uxSk->attachRectangleDimensions2D(outerR, 145.0, 96.0, true);
                const MxGcs::ConstraintId rapidCid = uxSk->createRapidDimension2D(
                    drawnCircleId, outerR.bottomLine, QVector2D(-28.0f, -24.0f), -1, false);
                rapidDimOk = (rapidCid != 0);

                // 摆出正在绘制第二个圆的实时橡皮筋与光标跟随动态输入框状态，截取 2560x1600 草图全貌审计图！
                auto& pv = window.sceneSelection().sketchPreview;
                pv.activeTool = MxRender::SketchDrawTool::DrawCircle;
                pv.circleInputAsDiameter = true;
                pv.stepIndex = 1;
                pv.anchor0Uv = QVector2D(36.0f, 8.0f);
                pv.hoverUv   = QVector2D(54.0f, 20.0f);
                pv.hasHover  = true;
                pv.snapLabel.clear();
            }

            window.switchToPage(QStringLiteral("草图"));
            window.sketchWorkbench()->orientCameraToActiveSketch();
            pumpEvents(6);
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();

            const QImage skUxShot = window.captureCompositeScreenshot();
            const QString skUxPath = outDir.filePath(QStringLiteral("m2_nx_aligned_sketch_circle_autodim_hud_2560x1600.png"));
            const bool savedSkUx = !skUxShot.isNull() && skUxShot.save(skUxPath);

            // 19C. 从二维草图直接点击“拉伸 (openSketchFeaturePanel(0))”：验证自动退出平面正视、倾斜至三维等轴测视角，并显示三维手柄数值胶丸！
            window.sceneSelection().sketchPreview.resetStroke();
            window.sketchWorkbench()->openSketchFeaturePanel(0);
            vp->fitAll();
            pumpEvents(6);
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();

            const float camDotZ = std::abs(vp->camera().forwardDir().normalized().z());
            const auto& fp = window.sceneSelection().featurePreview;
            QRect pillScreenRect;
            const bool has3DPillRect = MxRender::MxBgfxContext::instance().computeFeatureHandleLabelScreenRect(
                vp->camera(), fp,
                std::max(int(std::lround(vp->width() * vp->devicePixelRatioF())), 64),
                std::max(int(std::lround(vp->height() * vp->devicePixelRatioF())), 64),
                pillScreenRect);
            const bool extrudeTransitionOk = (window.activeSketch() == nullptr)
                && (window.currentTabText() == QStringLiteral("几何"))
                && (camDotZ < 0.85f)
                && fp.active && fp.showDirectionArrow && fp.handleLabel.contains(QStringLiteral("距离:"))
                && has3DPillRect && pillScreenRect.width() > 40;

            const QImage extPillShot = window.captureCompositeScreenshot();
            const QString extPillPath = outDir.filePath(QStringLiteral("m1_nx_aligned_3d_extrude_handle_pill_2560x1600.png"));
            const bool savedExtPill = !extPillShot.isNull() && extPillShot.save(extPillPath);
            window.unEditInfoWindow();

            check(QStringLiteral("19_SketchAnd3DUxAlignment_AutoDimCirclePanelRapidDimAndHandlePill"),
                  wizardPreviewOk && mmbEnteredSketchOk && circleLineEditCount >= 4
                      && autoDimCreatedOk && autoDimRelaxDragOk && autoDimPromoteHardOk
                      && makeCornerOk && rapidDimOk && extrudeTransitionOk
                      && savedSkUx && skUxShot.size() == QSize(2560, 1600)
                      && savedExtPill && extPillShot.size() == QSize(2560, 1600),
                  QStringLiteral("wizardMMB=OK, circlePanelEdits=%1, autoDim(create->drag56->lock50)=OK, makeCorner=OK, rapidDim=OK, 2Dto3DTilt(dotZ=%2)&3DPill(%3x%4)=OK")
                      .arg(circleLineEditCount)
                      .arg(camDotZ, 0, 'f', 3)
                      .arg(pillScreenRect.width())
                      .arg(pillScreenRect.height()));
        }

        // =====================================================================
        // 20. 草图 SDF 亚像素抗锯齿 + 完成草图后三维持久可见/拾取/双击重编/显隐控制 + 半透明壳体共面零三角伪影验证
        // =====================================================================
        {
            window.sketchWorkbench()->clearAllSketches();
            window.loadPlanetaryShowcase();
            window.unEditInfoWindow();
            pumpEvents(5);

            auto* vp = window.primaryViewport();

            // 20A. 在行星减速器上盖顶面高度 (z = 56 mm) 创建高精度二维草图（大圆 + 斜角六边形 + 内孔圆），检验 160 段高密细分与 SDF 亚像素抗锯齿
            MxSketch::MxSketchDocument* aaSk = window.sketchWorkbench()->createNew2DSketch(0, false);
            aaSk->setPlaneFromDatum(0, 56.0f);
            const MxGcs::EntityId outerCirc = aaSk->addCircle2D(0.0, 0.0, 88.0, false);
            aaSk->attachCircleDimension2D(outerCirc, true, false);
            aaSk->addRegularPolygon2D(QVector2D(0.0f, 0.0f), 68.0, 6, 0.32, true, false);
            const MxGcs::EntityId sideBossCirc = aaSk->addCircle2D(112.0, 0.0, 24.0, false);
            aaSk->attachCircleDimension2D(sideBossCirc, true, true);
            aaSk->solveAndDiagnose();

            std::vector<MxGeo::RenderEdgeVertex> finCurveLines;
            aaSk->buildFinished3DOverlayLines(finCurveLines, false, false, 0.25f);
            const bool highSegTessOk = (finCurveLines.size() >= (160 + 160 + 6) * 2);

            window.switchToPage(QStringLiteral("草图"));
            window.sketchWorkbench()->orientCameraToActiveSketch();
            vp->fitAll();
            pumpEvents(5);
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            const QImage aaSkShot = window.captureCompositeScreenshot();
            const bool savedAaSkShot = !aaSkShot.isNull()
                && aaSkShot.save(outDir.filePath(QStringLiteral("m2_smooth_aa_sketch_curves_2560x1600.png")));

            // 20B. 点击“完成草图”退出编辑态：验证三维等轴测视图中草图曲线持久清晰可见、支持显隐切换、支持三维射线单击选中与双击重返编辑！
            window.exitActiveSketch();
            vp->setStandardView(MxRender::StandardView::Isometric);
            vp->fitAll();
            window.refreshAssemblyTree();
            pumpEvents(6);
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();

            const bool exitedAndSelectedOk = (window.activeSketch() == nullptr)
                && (window.sceneSelection().selectedFinishedSketchIndex == 0)
                && aaSk->isVisible();

            const QImage fin3DCompositeShot = window.captureCompositeScreenshot();
            const bool savedFin3DShot = !fin3DCompositeShot.isNull()
                && fin3DCompositeShot.save(outDir.filePath(QStringLiteral("m2_finished_sketch_3d_visible_2560x1600.png")));

            const QImage vpImgVisible = vp->grabFramebufferImage();
            aaSk->setVisible(false);
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            const QImage vpImgHidden = vp->grabFramebufferImage();

            int sketchPixelDiff = 0;
            if (!vpImgVisible.isNull() && vpImgVisible.size() == vpImgHidden.size())
            {
                for (int y = 0; y < vpImgVisible.height(); y += 2)
                {
                    for (int x = 0; x < vpImgVisible.width(); x += 2)
                    {
                        const QRgb cA = vpImgVisible.pixel(x, y);
                        const QRgb cB = vpImgHidden.pixel(x, y);
                        if (std::abs(qRed(cA) - qRed(cB)) + std::abs(qGreen(cA) - qGreen(cB)) + std::abs(qBlue(cA) - qBlue(cB)) > 24)
                            ++sketchPixelDiff;
                    }
                }
            }

            // 恢复草图可见，清空选中后在三维视口单击草图外圆 (136, 0, 56) 验证三维直接拾取选中，再双击验证重返草图编辑！
            aaSk->setVisible(true);
            window.sceneSelection().selectedFinishedSketchIndex = -1;
            const int physW = std::max(int(std::lround(vp->width() * vp->devicePixelRatioF())), 64);
            const int physH = std::max(int(std::lround(vp->height() * vp->devicePixelRatioF())), 64);
            const qreal dpr = std::max(vp->devicePixelRatioF(), 1.0);
            QPointF spRim3D;
            vp->camera().worldToScreen(QVector3D(136.0f, 0.0f, 56.0f), physW, physH, spRim3D, nullptr,
                                       MxRender::MxBgfxContext::instance().homogeneousDepth());
            const QPoint rimPt(int(std::lround(spRim3D.x() / dpr)), int(std::lround(spRim3D.y() / dpr)));

            QMouseEvent clickP(QEvent::MouseButtonPress, rimPt, vp->mapToGlobal(rimPt), Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier);
            QMouseEvent clickR(QEvent::MouseButtonRelease, rimPt, vp->mapToGlobal(rimPt), Qt::LeftButton, Qt::NoButton, Qt::ControlModifier);
            const QPoint away = rimPt + QPoint(35, 15);
            QMouseEvent dragAway(QEvent::MouseMove, away, vp->mapToGlobal(away), Qt::NoButton, Qt::LeftButton, Qt::ControlModifier);
            QApplication::sendEvent(vp, &clickP);
            QApplication::sendEvent(vp, &dragAway);
            QApplication::sendEvent(vp, &clickR);
            check(QStringLiteral("20B_CtrlDragBackDoesNotPick"), window.sceneSelection().selectedFinishedSketchIndex == -1,
                  QStringLiteral("finishedSketch=%1").arg(window.sceneSelection().selectedFinishedSketchIndex));
            QApplication::sendEvent(vp, &clickP);
            QApplication::sendEvent(vp, &clickR);
            pumpEvents(4);
            const bool picked3DFinishedOk = (window.sceneSelection().selectedFinishedSketchIndex == 0);

            QMouseEvent dblEv(QEvent::MouseButtonDblClick, rimPt, vp->mapToGlobal(rimPt), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(vp, &dblEv);
            pumpEvents(4);
            const bool dblClickReenteredOk = (window.activeSketch() == aaSk)
                && (window.currentTabText() == QStringLiteral("草图"));

            // 20C. 隐藏测试草图，将相机推近至与用户反馈截图一致的俯视斜向特写角度，抓取 2560x1600 半透明行星齿轮上盖特写图！
            window.exitActiveSketch();
            aaSk->setVisible(false);
            window.sceneSelection().selectedFinishedSketchIndex = -1;
            window.sceneSelection().selectedHits.clear();
            window.unEditInfoWindow();
            vp->setStandardView(MxRender::StandardView::Isometric);
            vp->fitAll();
            vp->camera().orbit(-18.0f, 22.0f);
            vp->camera().zoomAtPixel(5.5f, vp->width() * 0.5f, vp->height() * 0.5f, vp->width(), vp->height());
            pumpEvents(5);
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();

            const QImage oitCloseup = MxRender::MxBgfxContext::instance().renderOffscreenImage(
                window.assemblyDocument(),
                vp->camera(),
                vp->renderSettings(),
                window.sceneSelection(),
                2560,
                1600);
            const bool savedOitCloseup = !oitCloseup.isNull()
                && oitCloseup.save(outDir.filePath(QStringLiteral("m1_oit_transparent_gearbox_closeup_2560x1600.png")));

            check(QStringLiteral("20_SketchSdfAA_Finished3DPersistentVisibility_And_CleanOitTransparency"),
                  highSegTessOk && exitedAndSelectedOk && (sketchPixelDiff >= 400)
                      && picked3DFinishedOk && dblClickReenteredOk
                      && savedAaSkShot && savedFin3DShot && savedOitCloseup,
                  QStringLiteral("curveVerts=%1, 3DPixelDiff=%2, 3DPick=%3, 3DDblClickReenter=%4, 2560x1600Shots=OK")
                      .arg(finCurveLines.size())
                      .arg(sketchPixelDiff)
                      .arg(picked3DFinishedOk ? 1 : 0)
                      .arg(dblClickReenteredOk ? 1 : 0));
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
