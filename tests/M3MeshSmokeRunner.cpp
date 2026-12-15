#include "M3MeshSmokeRunner.h"

#include "MeshKernel/MxMeshEngine.h"
#include "Sketch/MxSketchDocument.h"
#include "UiShell/MxMainWindow.h"

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QTextStream>
#include <QTreeWidget>
#include <QTreeWidgetItem>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#endif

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

        QStringList scanForbiddenMeshBlackboxes()
        {
            QStringList hits;
#ifdef _WIN32
            HMODULE mods[1024]{};
            DWORD cbNeeded = 0;
            if (EnumProcessModules(GetCurrentProcess(), mods, sizeof(mods), &cbNeeded))
            {
                const DWORD count = cbNeeded / sizeof(HMODULE);
                for (DWORD i = 0; i < count; ++i)
                {
                    wchar_t pathBuf[MAX_PATH]{};
                    if (GetModuleFileNameW(mods[i], pathBuf, MAX_PATH) > 0)
                    {
                        const QString name = QFileInfo(QString::fromWCharArray(pathBuf)).fileName();
                        if (name.startsWith(QStringLiteral("Rebuild"), Qt::CaseInsensitive)
                            || name.startsWith(QStringLiteral("MeGrid"), Qt::CaseInsensitive)
                            || name.startsWith(QStringLiteral("SpatialPick"), Qt::CaseInsensitive)
                            || name.startsWith(QStringLiteral("osg"), Qt::CaseInsensitive))
                        {
                            hits.push_back(name);
                        }
                    }
                }
            }
#endif
            return hits;
        }
    } // namespace

    int runM3MeshSmokeSuite(MxUi::MxMainWindow& window, const QString& outputDirPath)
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
        // =====================================================================
        // 1. 零黑盒网格模块审计 + 9 原型 -> 22 实例行星齿轮减速器全装配多线程并行无状态剖分
        // =====================================================================
        {
            window.loadPlanetaryShowcase();
            pumpEvents(3);

            const QStringList badDlls = scanForbiddenMeshBlackboxes();
            MxMesh::MeshSizingConfig asmCfg;
            asmCfg.globalMaxSizeMm = 9.5;
            asmCfg.globalMinSizeMm = 2.4;
            asmCfg.generateVolumeTetMesh = true;
            asmCfg.elementOrder = MxMesh::MeshElementOrder::LinearFirstOrder;

            const bool parallelOk = window.meshEntireAssemblyParallel(asmCfg);
            const auto& meshes = window.prototypeMeshes();

            uint32_t totalFreeEdges = 0;
            uint32_t totalInverted  = 0;
            uint32_t totalTets      = 0;
            for (const auto& kv : meshes)
            {
                totalFreeEdges += kv.second.report.freeBoundaryEdgeCount;
                totalInverted  += kv.second.report.invertedElementCount;
                totalTets      += kv.second.report.tetCount;
            }

            check(QStringLiteral("01_M3_ZeroBlackboxAndStatelessParallelAssemblyMeshing"),
                  badDlls.isEmpty() && parallelOk && meshes.size() == 9
                      && totalTets >= 1200 && totalFreeEdges == 0 && totalInverted == 0,
                  QStringLiteral("blackboxDlls=%1, parallelProtos=%2/9 (->22 instances), totalTets=%3, freeEdges=%4, inverted=%5")
                      .arg(badDlls.size()).arg(meshes.size()).arg(totalTets).arg(totalFreeEdges).arg(totalInverted));
        }

        // 构建专门用于 M3 CAE 定量精度测试与双视口体剖切云图展示的工业机械零件组
        auto& doc = window.assemblyDocument();
        doc.clear();
        window.undoStack().clear();
        window.workspaceSession().clearAllMeshesDirect();
        window.sceneSelection().selectedHits.clear();
        window.sceneSelection().hoveredHit = MxGeo::SmartPickHit{};
        window.sceneSelection().activeMeasurement = MxGeo::MinDistanceMeasurement{};
        window.sceneSelection().activeSketch = nullptr;
        window.setTransformGizmoEnabled(false);

        // =====================================================================
        // 2. 2D 水密共形四边形占优重组壳网格 (Blossom / Q-Morph Quad4-Dominant Shell)
        // =====================================================================
        uint32_t quadShellPartId = 0;
        {
            QMatrix4x4 trQ;
            trQ.translate(-85.0f, -45.0f, 0.0f);
            quadShellPartId = window.createParametricPrimitive(
                MxGeo::PrimitiveKind::Box, 56.0, 42.0, 26.0, trQ, QStringLiteral("薄壁加强壳体"));

            MxMesh::MeshSizingConfig qCfg;
            qCfg.globalMaxSizeMm = 6.2;
            qCfg.globalMinSizeMm = 3.0;
            qCfg.generateVolumeTetMesh = false;
            qCfg.surfacePolicy = MxMesh::SurfaceMeshPolicy::QuadDominant;

            const bool ok = window.meshSelectedPart(qCfg, quadShellPartId);
            const auto* qMeshPtr = window.resolveNodeMesh(quadShellPartId);
            const auto& qMesh = qMeshPtr ? *qMeshPtr : MxMesh::PartMeshData{};
            const double quadElemRatio = double(qMesh.report.quadCount * 2)
                                       / std::max(1.0, double(qMesh.report.quadCount * 2 + qMesh.report.triCount));

            check(QStringLiteral("02_M3_Watertight2DQuadDominantRecombination"),
                  ok && qMesh.report.quadCount >= 80
                      && quadElemRatio >= 0.65
                      && qMesh.report.freeBoundaryEdgeCount == 0
                      && qMesh.report.avgSurfaceQuality >= 0.70,
                  QStringLiteral("quads=%1, tris=%2 (quadAreaShare=%3%%), freeEdges=%4, avgSurfQuality=%5")
                      .arg(qMesh.report.quadCount)
                      .arg(qMesh.report.triCount)
                      .arg(quadElemRatio * 100.0, 0, 'f', 1)
                      .arg(qMesh.report.freeBoundaryEdgeCount)
                      .arg(qMesh.report.avgSurfaceQuality, 0, 'f', 3));
        }

        // =====================================================================
        // 3. 3D Shewchuk Delaunay 四面体剖分 (Tet4)：带通孔轴承座体积守恒与凹腔零跨弦校验
        // =====================================================================
        uint32_t bearingBlockId = 0;
        uint32_t boreFaceSubIdx = 0;
        uint32_t baselineBoreSlaveCount = 0;
        uint32_t baselineNodeCount = 0;
        const double exactBearingVol = (54.0 * 50.0 * 32.0) - (kPi * 11.0 * 11.0 * 32.0); // 86400 - 12164.247 = 74235.753 mm³
        {
            QMatrix4x4 trBase, trBore;
            trBase.translate(-10.0f, -45.0f, 0.0f);
            trBore.translate(-10.0f, -45.0f, -5.0f);
            bearingBlockId = window.createParametricPrimitive(
                MxGeo::PrimitiveKind::Box, 54.0, 50.0, 32.0, trBase, QStringLiteral("主轴承安装座"));
            const uint32_t toolCyl = window.createParametricPrimitive(
                MxGeo::PrimitiveKind::Cylinder, 11.0, 44.0, 0.0, trBore, QStringLiteral("内孔成形芯轴"));
            window.executeBooleanOnSelection(MxGeo::BooleanOp::Cut, bearingBlockId, toolCyl);

            // 查找 Ø22 (R=11 mm) 圆柱内孔面 subShapeIndex
            const uint32_t bProtoId = doc.node(bearingBlockId)->protoId;
            const MxGeo::PartPrototype* bProto = doc.prototype(bProtoId);
            for (std::size_t fi = 1; bProto && fi < bProto->faceMeta.size(); ++fi)
            {
                if (bProto->faceMeta[fi].kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Cylinder
                    && std::abs(bProto->faceMeta[fi].radius - 11.0) < 0.3)
                {
                    boreFaceSubIdx = static_cast<uint32_t>(fi);
                    break;
                }
            }

            MxMesh::MeshSizingConfig tetCfg;
            tetCfg.globalMaxSizeMm = 7.0;
            tetCfg.globalMinSizeMm = 4.2;
            tetCfg.curvatureAngleDeg = 26.0;
            tetCfg.generateVolumeTetMesh = true;
            tetCfg.elementOrder = MxMesh::MeshElementOrder::LinearFirstOrder;

            const bool ok = window.meshSelectedPart(tetCfg, bearingBlockId);
            const auto* m0Ptr = window.resolveNodeMesh(bearingBlockId);
            const auto& m0 = m0Ptr ? *m0Ptr : MxMesh::PartMeshData{};
            baselineNodeCount = m0.report.nodeCount;
            for (const auto& t : m0.tris)
                if (t.geomFaceId == boreFaceSubIdx)
                    ++baselineBoreSlaveCount;

            const double relVolErr = std::abs(m0.report.totalTetVolumeMm3 - exactBearingVol) / exactBearingVol;

            check(QStringLiteral("03_M3_3DTet4VolumeConservationOnPerforatedBooleanBlock"),
                  ok && boreFaceSubIdx > 0
                      && m0.report.tetCount >= 300
                      && m0.report.freeBoundaryEdgeCount == 0
                      && m0.report.invertedElementCount == 0
                      && relVolErr < 0.035,
                  QStringLiteral("tets=%1, tetVol=%2 mm³ (理论 %3 mm³, 误差=%4%%), avgMeanRatio=%5, freeEdges=%6, inverted=%7")
                      .arg(m0.report.tetCount)
                      .arg(m0.report.totalTetVolumeMm3, 0, 'f', 1)
                      .arg(exactBearingVol, 0, 'f', 1)
                      .arg(relVolErr * 100.0, 0, 'f', 2)
                      .arg(m0.report.avgTetMeanRatio, 0, 'f', 3)
                      .arg(m0.report.freeBoundaryEdgeCount)
                      .arg(m0.report.invertedElementCount));
        }

        // =====================================================================
        // 4. 局部 B-Rep 孔面尺寸场加密与距离分级平滑过渡 (Local Face Sizing Grading)
        // =====================================================================
        {
            MxGeo::SmartPickHit boreHit;
            boreHit.instanceNodeId = bearingBlockId;
            boreHit.protoId = doc.node(bearingBlockId)->protoId;
            boreHit.topoKind = MxGeo::TopoKind::Face;
            boreHit.subShapeIndex = boreFaceSubIdx;
            window.sceneSelection().selectedHits = {boreHit};

            const bool refOk = window.refineSelectedFacesAndRemesh(2.1);
            const auto* mRefPtr = window.resolveNodeMesh(bearingBlockId);
            const auto& mRef = mRefPtr ? *mRefPtr : MxMesh::PartMeshData{};
            uint32_t refinedBoreTris = 0;
            for (const auto& t : mRef.tris)
                if (t.geomFaceId == boreFaceSubIdx)
                    ++refinedBoreTris;

            check(QStringLiteral("04_M3_LocalFaceSizingFieldGrading"),
                  refOk && (refinedBoreTris >= baselineBoreSlaveCount * 2)
                      && (mRef.report.nodeCount > baselineNodeCount + 40)
                      && mRef.report.freeBoundaryEdgeCount == 0
                      && mRef.report.invertedElementCount == 0,
                  QStringLiteral("boreFaceTris: %1 -> %2, nodes: %3 -> %4, freeEdges=%5, inverted=%6")
                      .arg(baselineBoreSlaveCount).arg(refinedBoreTris)
                      .arg(baselineNodeCount).arg(mRef.report.nodeCount)
                      .arg(mRef.report.freeBoundaryEdgeCount)
                      .arg(mRef.report.invertedElementCount));
        }

        // =====================================================================
        // 5. 二阶曲边四面体 (Tet10 / C3D10) 真实圆柱孔壁几何投影与 11 点雅可比正定自动解缠
        // =====================================================================
        {
            MxMesh::MeshSizingConfig tet10Cfg;
            tet10Cfg.globalMaxSizeMm = 6.8;
            tet10Cfg.globalMinSizeMm = 2.4;
            tet10Cfg.localFaceSizesMm[boreFaceSubIdx] = 2.6;
            tet10Cfg.generateVolumeTetMesh = true;
            tet10Cfg.elementOrder = MxMesh::MeshElementOrder::QuadraticSecondOrder;

            const bool ok10 = window.meshSelectedPart(tet10Cfg, bearingBlockId);
            const auto* m10Ptr = window.resolveNodeMesh(bearingBlockId);
            const auto& m10 = m10Ptr ? *m10Ptr : MxMesh::PartMeshData{};

            // 核验内孔面上的二阶边中点贴合到真实 R = 11.000 mm 圆柱曲面（平均误差 < 0.005 mm，而少数凹边界薄单元允许解缠器微调 <= 0.15 mm 以确保 100% 正雅可比！）
            int curvedMidChecked = 0;
            double sumRadialErrMm = 0.0;
            double maxRadialErrMm = 0.0;
            for (const auto& t : m10.tris)
            {
                if (t.geomFaceId != boreFaceSubIdx || t.nodes[3] == 0)
                    continue;
                for (int midSlot = 3; midSlot < 6; ++midSlot)
                {
                    const auto& nd = m10.nodes[t.nodes[midSlot] - 1];
                    if (nd.topoDim == 2 && nd.topoSubId == boreFaceSubIdx)
                    {
                        const double r = std::hypot(double(nd.pos.x()), double(nd.pos.y()));
                        const double err = std::abs(r - 11.0);
                        sumRadialErrMm += err;
                        maxRadialErrMm = std::max(maxRadialErrMm, err);
                        ++curvedMidChecked;
                    }
                }
            }
            const double avgRadialErrMm = (curvedMidChecked > 0) ? (sumRadialErrMm / double(curvedMidChecked)) : 1.0;

            check(QStringLiteral("05_M3_QuadraticTet10CurvedBoreProjectionAndPositiveJacobian"),
                  ok10 && (m10.order == MxMesh::MeshElementOrder::QuadraticSecondOrder)
                      && curvedMidChecked >= 20
                      && avgRadialErrMm < 0.005
                      && maxRadialErrMm < 0.15
                      && m10.report.invertedElementCount == 0
                      && m10.report.minScaledJacobian > 0.0,
                  QStringLiteral("Tet10Count=%1, nodes=%2, curvedBoreMids=%3 (avgRadialErr=%4 mm, maxUntangled=%5 mm), minTet10ScaledJac=%6, inverted=%7")
                      .arg(m10.report.tetCount)
                      .arg(m10.report.nodeCount)
                      .arg(curvedMidChecked)
                      .arg(avgRadialErrMm, 0, 'e', 2)
                      .arg(maxRadialErrMm, 0, 'e', 2)
                      .arg(m10.report.minScaledJacobian, 0, 'f', 4)
                      .arg(m10.report.invertedElementCount));
        }

        // =====================================================================
        // 6. RCM 稀疏刚度矩阵带宽压缩与劣质单元局部自愈 (RCM & Auto-Fix Bad Elements)
        // =====================================================================
        {
            const auto* m10PrePtr = window.resolveNodeMesh(bearingBlockId);
            const auto& m10 = m10PrePtr ? *m10PrePtr : MxMesh::PartMeshData{};
            const uint32_t bwBefore = m10.report.rcmBandwidthBefore;
            const uint32_t bwAfter  = m10.report.rcmBandwidthAfter;
            const double minBefore  = m10.report.minTetMeanRatio;

            window.autoFixSelectedPartPoorElements(0.35);
            const auto* m10PostPtr = window.resolveNodeMesh(bearingBlockId);
            const double minAfter = m10PostPtr ? m10PostPtr->report.minTetMeanRatio : 0.0;
            const uint32_t invAfter = m10PostPtr ? m10PostPtr->report.invertedElementCount : 999u;

            check(QStringLiteral("06_M3_RcmSparseBandwidthCompressionAndPoorElementAutoFix"),
                  bwBefore > 0 && bwAfter <= bwBefore && minAfter + 1e-9 >= minBefore && invAfter == 0,
                  QStringLiteral("rcmBandwidth: %1 -> %2, minMeanRatio: %3 -> %4, inverted=%5")
                      .arg(bwBefore).arg(bwAfter)
                      .arg(minBefore, 0, 'f', 3).arg(minAfter, 0, 'f', 3)
                      .arg(invAfter));
        }

        // =====================================================================
        // 7. 多体柔性体连接接口：圆柱轴承内孔自动轴心 RBE2 刚性蜘蛛网耦合
        // =====================================================================
        {
            const uint32_t bProtoId = doc.node(bearingBlockId)->protoId;
            MxGeo::SmartPickHit boreHit;
            boreHit.instanceNodeId = bearingBlockId;
            boreHit.protoId = bProtoId;
            boreHit.topoKind = MxGeo::TopoKind::Face;
            boreHit.subShapeIndex = boreFaceSubIdx;
            window.sceneSelection().selectedHits = {boreHit};

            const bool rbeOk = window.addRbeSpiderOnSelectedFace(false, QStringLiteral("主轴承孔刚性连接"));
            const auto* m10RbePtr = window.resolveNodeMesh(bearingBlockId);
            const auto& m10 = m10RbePtr ? *m10RbePtr : MxMesh::PartMeshData{};
            bool centerAccurate = false;
            std::size_t slaveCnt = 0;
            if (!m10.rbeSpiders.empty())
            {
                const auto& sp = m10.rbeSpiders.back();
                slaveCnt = sp.slaveNodeIds.size();
                if (const auto* masterNd = m10.nodeById(sp.masterNodeId))
                {
                    // 局部孔心应在 (0, 0, z) 轴线上
                    centerAccurate = (std::hypot(masterNd->pos.x(), masterNd->pos.y()) < 0.05);
                }
            }

            check(QStringLiteral("07_M3_FlexibleBodyRbe2BoreSpiderCoupling"),
                  rbeOk && m10.rbeSpiders.size() == 1 && centerAccurate && slaveCnt >= 30,
                  QStringLiteral("rbeCount=%1, masterOnAnalyticAxis=%2, coupledBoreSlaveNodes=%3")
                      .arg(m10.rbeSpiders.size()).arg(centerAccurate).arg(slaveCnt));
        }

        // =====================================================================
        // 8. CalculiX / Abaqus 标准有限元/柔性体输入卡片 (.inp: C3D10 + NSET + *RIGID BODY) 导出校验
        // =====================================================================
        {
            const QString inpPath = outDir.filePath(QStringLiteral("bearing_housing_tet10_rbe2.inp"));
            const bool expOk = window.exportSelectedPartMeshInp(inpPath, bearingBlockId);
            QFile f(inpPath);
            QString content;
            if (f.open(QIODevice::ReadOnly | QIODevice::Text))
                content = QString::fromUtf8(f.readAll());

            const bool cardsValid = expOk
                && content.contains(QStringLiteral("*NODE, NSET=NALL"))
                && content.contains(QStringLiteral("*ELEMENT, TYPE=C3D10, ELSET=E_SOLID"))
                && content.contains(QStringLiteral("*NSET, NSET=NSET_RBE_1"))
                && content.contains(QStringLiteral("*RIGID BODY, NSET=NSET_RBE_1, REF NODE="));

            check(QStringLiteral("08_M3_CalculixAbaqusC3D10AndRbeInpExport"),
                  cardsValid && QFileInfo(inpPath).size() > 15000,
                  QStringLiteral("inpBytes=%1, hasC3D10AndRigidBodyCards=%2")
                      .arg(QFileInfo(inpPath).size()).arg(cardsValid));
        }

        // =====================================================================
        // 9. 再补充圆角壳体与三维弯管四面体网格 + 网格事务 Undo / Redo 一致性校验
        // =====================================================================
        {
            QMatrix4x4 trSphere, trFillet;
            trSphere.translate(65.0f, -42.0f, 18.0f);
            trFillet.translate(-50.0f, 28.0f, 0.0f);

            const uint32_t sphId = window.createParametricPrimitive(
                MxGeo::PrimitiveKind::Sphere, 18.0, 0.0, 0.0, trSphere, QStringLiteral("球铰连接头"));
            const uint32_t filBoxId = window.createParametricPrimitive(
                MxGeo::PrimitiveKind::Box, 48.0, 38.0, 28.0, trFillet, QStringLiteral("圆角支撑底座"));
            QString fErr;
            doc.applyEdgeFillet(filBoxId, {1, 2, 3, 4}, 4.0, fErr);

            // 三维空心弯管体网格
            MxSketch::MxSketchDocument* pipeSk = window.createNew3DSpatialSketch();
            pipeSk->addSpatialPolyline3D({
                QVector3D(15.0f, 18.0f,  5.0f),
                QVector3D(15.0f, 18.0f, 44.0f),
                QVector3D(72.0f, 18.0f, 44.0f)
            }, true, true);
            window.solveActiveSketch();
            const uint32_t pipeId = window.sweepActive3DSketchPipe(7.5, 4.2, 14.0, QStringLiteral("液压输送管路"));
            window.exitActiveSketch();

            MxMesh::MeshSizingConfig subCfg;
            subCfg.globalMaxSizeMm = 5.5;
            subCfg.globalMinSizeMm = 2.2;
            subCfg.generateVolumeTetMesh = true;
            const bool okSph  = window.meshSelectedPart(subCfg, sphId);
            const bool okFil  = window.meshSelectedPart(subCfg, filBoxId);
            const bool okPipe = window.meshSelectedPart(subCfg, pipeId);

            const std::size_t countBeforeClear = window.instanceMeshes().size() + window.prototypeMeshes().size();
            window.clearAllMeshes();
            const bool afterClearEmpty = !window.workspaceSession().hasAnyMesh();
            window.undoStack().undo();
            const std::size_t countAfterUndo = window.instanceMeshes().size() + window.prototypeMeshes().size();
            const bool afterUndoRestored = (countAfterUndo == countBeforeClear);

            check(QStringLiteral("09_M3_ComplexFilletPipeMeshingAndUndoRedo"),
                  okSph && okFil && okPipe && countBeforeClear >= 5 && afterClearEmpty && afterUndoRestored,
                  QStringLiteral("meshedParts=%1, clearUndoRestored=%2")
                      .arg(countAfterUndo).arg(afterClearEmpty && afterUndoRestored));
        }

        // =====================================================================
        // 10. D3D11 双视口三维锯齿整单元体剖切 (Crinkle Volume Slice) + 单元质量云图复合整窗截图
        // =====================================================================
        // 10. 生成 D3D11 浅色有限元网格+RBE2蜘蛛网双视口剖切 与 深色三维锯齿整单元剖切+质量云图色标 复合整窗截图
        {
            window.exitActiveSketch();
            window.setDualViewportVisible(true);
            pumpEvents(8);
            window.setActiveRibbonTabByText(QStringLiteral("网格"));
            window.sceneSelection().selectedHits.clear();
            window.refreshPropertyAndSemanticPanels();

            // 左视口展示完整表面网格 + 轴承内孔亮洋红 RBE2 蜘蛛网宽带与三维金色主控核；右视口沿 Z = 16 mm 锯齿体剖切！
            auto* vpL = window.primaryViewport();
            auto* vpR = window.secondaryViewport();
            vpL->renderSettings().sectionEnabled = false;
            vpL->setStandardView(MxRender::StandardView::Isometric);
            vpL->fitAll();
            vpL->camera().zoomAtPixel(1.75f, vpL->width() * 0.5f, vpL->height() * 0.5f, vpL->width(), vpL->height());

            vpR->renderSettings().sectionEnabled = true;
            vpR->renderSettings().sectionNormal  = QVector3D(0.0f, 0.0f, 1.0f);
            vpR->renderSettings().sectionOffset  = 16.0f;
            vpR->setStandardView(MxRender::StandardView::Isometric);
            vpR->fitAll();
            vpR->camera().zoomAtPixel(1.65f, vpR->width() * 0.5f, vpR->height() * 0.5f, vpR->width(), vpR->height());

            // 截图 1：浅色工业主题（左视口：Quad4 四边形无对角线 + 轴承内孔 RBE2 宽带蜘蛛网 + 弯管；右视口：三维锯齿整单元内外分色剖切）
            window.switchUiTheme(0);
            window.setMeshQualityColorMode(false);
            window.setActiveRibbonTabByText(QStringLiteral("网格"));
            window.refreshPropertyAndSemanticPanels();
            pumpEvents(6);
            const QImage imgPartCol = vpL->grabFramebufferImage();
            const QImage imgSecCol  = vpR->grabFramebufferImage();
            const int buckets1 = countQuantizedColorBuckets(imgPartCol);
            const int buckets2 = countQuantizedColorBuckets(imgSecCol);

            const QImage shotLight = window.captureCompositeScreenshot();
            const QString lightPath = outDir.filePath(QStringLiteral("m3_crinkle_tet_mesh_and_rbe_light.png"));
            const bool okLight = !shotLight.isNull() && shotLight.save(lightPath);

            // 截图 2：深色暗夜主题 + 单视口放大三维锯齿整单元剖切 + 单元雅可比均值比 η 质量云图与左上角实时色标图例！
            window.setDualViewportVisible(false);
            pumpEvents(8);
            window.switchUiTheme(1);
            window.setMeshQualityColorMode(true);
            window.setActiveRibbonTabByText(QStringLiteral("网格"));
            window.refreshPropertyAndSemanticPanels();
            vpL->renderSettings().sectionEnabled = true;
            vpL->renderSettings().sectionNormal  = QVector3D(0.0f, 0.0f, 1.0f);
            vpL->renderSettings().sectionOffset  = 16.0f;
            vpL->setStandardView(MxRender::StandardView::Isometric);
            vpL->fitAll();
            vpL->camera().zoomAtPixel(2.15f, vpL->width() * 0.5f, vpL->height() * 0.5f, vpL->width(), vpL->height());
            pumpEvents(6);
            const QImage shotDark = window.captureCompositeScreenshot();
            const QString darkPath = outDir.filePath(QStringLiteral("m3_quality_colormap_crinkle_dark.png"));
            const bool okDark = !shotDark.isNull() && shotDark.save(darkPath);

            vpL->renderSettings().sectionEnabled = false;
            window.setMeshQualityColorMode(false);
            window.switchUiTheme(0);
            pumpEvents(3);

            check(QStringLiteral("10_M3_D3D11CrinkleVolumeSectionAndQualityColormapScreenshots_2560x1600"),
                  buckets1 >= 30 && buckets2 >= 30 && okLight && okDark
                  && shotLight.size() == QSize(2560, 1600)
                  && shotDark.size() == QSize(2560, 1600),
                  QStringLiteral("primaryBuckets=%1, crinkleSectionBuckets=%2, saved Light(%3x%4) & QualityDark(%5x%6)")
                      .arg(buckets1).arg(buckets2)
                      .arg(shotLight.width()).arg(shotLight.height())
                      .arg(shotDark.width()).arg(shotDark.height()));
        }

        // =====================================================================
        // 11. 商业 CAE 屏幕空间重心坐标网格渲染专项校验：行星减速器 M8 紧固螺栓组网格（复现并根除白噪伪影）+ 自适应全装配与内缩检视
        // =====================================================================
        {
            window.setDualViewportVisible(false);
            window.loadPlanetaryShowcase();
            window.workspaceSession().clearAllMeshesDirect();
            pumpEvents(4);

            // 查找 M8 紧固螺栓节点，显式开启 syncSameProto=true 批量驱动 8 颗法兰螺栓以执行全圆周白噪伪影像素校验
            uint32_t boltNodeId = 0;
            uint32_t coverNodeId = 0;
            for (const auto& nd : window.assemblyDocument().nodes())
            {
                if (!nd.isSubAssembly && boltNodeId == 0 && nd.name.contains(QStringLiteral("螺栓")))
                    boltNodeId = nd.nodeId;
                if (!nd.isSubAssembly && coverNodeId == 0 && nd.name.contains(QStringLiteral("观察上盖")))
                    coverNodeId = nd.nodeId;
            }
            if (coverNodeId > 0)
            {
                if (auto* cov = window.assemblyDocument().mutableNode(coverNodeId))
                    cov->visible = false;
            }

            MxMesh::MeshSizingConfig boltCfg;
            if (const auto* bn = window.assemblyDocument().node(boltNodeId))
            {
                if (const auto* bp = window.assemblyDocument().prototype(bn->protoId))
                    MxMesh::MxMeshEngine::recommendPartSizing(*bp, boltCfg.globalMaxSizeMm, boltCfg.globalMinSizeMm);
            }
            boltCfg.generateVolumeTetMesh = true;
            const bool boltMeshed = (boltNodeId > 0) && window.meshSelectedPart(boltCfg, boltNodeId, true);

            window.sceneSelection().selectedHits.clear();
            window.sceneSelection().hoveredHit = MxGeo::SmartPickHit{};
            auto* vp1 = window.primaryViewport();
            vp1->renderSettings().sectionEnabled = false;
            vp1->renderSettings().meshQualityColorMode = false;
            vp1->renderSettings().meshShrinkEnabled = false;
            vp1->renderSettings().femEdgeMode = MxRender::FemEdgeDisplayMode::ElementAndFeatureEdges;
            vp1->setStandardView(MxRender::StandardView::Isometric);
            vp1->fitAll();
            // 对齐用户原始截图景别（放大聚焦法兰圆周 8 颗 M8 紧固螺栓网格细节）
            vp1->camera().zoomAtPixel(2.35f, vp1->width() * 0.5f, vp1->height() * 0.5f, vp1->width(), vp1->height());
            window.setActiveRibbonTabByText(QStringLiteral("网格"));
            window.refreshPropertyAndSemanticPanels();
            pumpEvents(6);

            const QImage boltVpImg = vp1->grabFramebufferImage();
            // 精确投影全部 8 颗法兰 M8 螺栓头三维中心至屏幕像素窗口，验证螺栓网格零 #FFFFFF 过曝白噪像素
            int pureWhiteMeshPixels = 0;
            int sampledBoltPixels = 0;
            if (!boltVpImg.isNull())
            {
                const QMatrix4x4 vpMtx = vp1->camera().projectionMatrix(
                    boltVpImg.width(), boltVpImg.height(), MxRender::MxBgfxContext::instance().homogeneousDepth())
                    * vp1->camera().viewMatrix();
                for (int k = 0; k < 8; ++k)
                {
                    const double ang = k * (2.0 * kPi / 8.0);
                    const QVector4D clip = vpMtx * QVector4D(float(83.0 * std::cos(ang)), float(83.0 * std::sin(ang)), 4.0f, 1.0f);
                    if (std::abs(clip.w()) < 1.0e-5f)
                        continue;
                    const QVector3D ndc = clip.toVector3DAffine();
                    const int cx = static_cast<int>(std::lround((ndc.x() * 0.5f + 0.5f) * float(boltVpImg.width())));
                    const int cy = static_cast<int>(std::lround((0.5f - ndc.y() * 0.5f) * float(boltVpImg.height())));
                    for (int dy = -10; dy <= 10; ++dy)
                    {
                        for (int dx = -10; dx <= 10; ++dx)
                        {
                            const int px = cx + dx, py = cy + dy;
                            if (px >= 0 && px < boltVpImg.width() && py >= 0 && py < boltVpImg.height())
                            {
                                ++sampledBoltPixels;
                                const QRgb rgb = boltVpImg.pixel(px, py);
                                if (qRed(rgb) >= 248 && qGreen(rgb) >= 248 && qBlue(rgb) >= 248)
                                    ++pureWhiteMeshPixels;
                            }
                        }
                    }
                }
            }
            const QImage shotBolts = window.captureCompositeScreenshot();
            const QString boltsShotPath = outDir.filePath(QStringLiteral("m3_planetary_bolts_cae_mesh_2560x1600.png"));
            const bool savedBolts = !shotBolts.isNull() && shotBolts.save(boltsShotPath);

            // 开启双视口对比：左视口为按零件尺度自适应全装配网格（单元边+特征边），右视口为行星架与箱体整单元锯齿体剖切（内外分色）
            MxMesh::MeshSizingConfig autoAsmCfg;
            autoAsmCfg.generateVolumeTetMesh = true;
            autoAsmCfg.autoScalePerPrototype = true;
            const bool autoAsmOk = window.meshEntireAssemblyParallel(autoAsmCfg);

            window.setDualViewportVisible(true);
            pumpEvents(8);
            window.setActiveRibbonTabByText(QStringLiteral("网格"));
            window.refreshPropertyAndSemanticPanels();
            vp1->renderSettings().sectionEnabled = false;
            vp1->renderSettings().femEdgeMode = MxRender::FemEdgeDisplayMode::ElementAndFeatureEdges;
            vp1->setStandardView(MxRender::StandardView::Isometric);
            vp1->fitAll();
            vp1->camera().zoomAtPixel(0.55f, vp1->width() * 0.5f, vp1->height() * 0.5f, vp1->width(), vp1->height());

            if (auto* vp2 = window.secondaryViewport())
            {
                vp2->renderSettings().sectionEnabled = true;
                vp2->renderSettings().sectionNormal  = QVector3D(0.0f, -1.0f, 0.0f);
                vp2->renderSettings().sectionOffset  = 0.0f;
                vp2->renderSettings().femEdgeMode    = MxRender::FemEdgeDisplayMode::ElementAndFeatureEdges;
                vp2->setStandardView(MxRender::StandardView::Isometric);
                vp2->fitAll();
                vp2->camera().zoomAtPixel(0.45f, vp2->width() * 0.5f, vp2->height() * 0.5f, vp2->width(), vp2->height());
            }
            pumpEvents(6);
            const QImage shotDualAsm = window.captureCompositeScreenshot();
            const QString dualShotPath = outDir.filePath(QStringLiteral("m3_planetary_adaptive_and_cut_2560x1600.png"));
            const bool savedDual = !shotDualAsm.isNull() && shotDualAsm.save(dualShotPath);

            check(QStringLiteral("11_M3_PlanetaryBoltsAndAdaptiveCaeBarycentricMesh_2560x1600"),
                  boltMeshed && autoAsmOk && sampledBoltPixels >= 200 && pureWhiteMeshPixels == 0 && savedBolts && savedDual,
                  QStringLiteral("boltMaxH=%1mm, boltMinH=%2mm, sampledBoltPx=%3, pureWhiteNoisePixels=%4, savedBolts=%5, savedAdaptiveDual=%6")
                      .arg(boltCfg.globalMaxSizeMm, 0, 'f', 2)
                      .arg(boltCfg.globalMinSizeMm, 0, 'f', 2)
                      .arg(sampledBoltPixels)
                      .arg(pureWhiteMeshPixels)
                      .arg(savedBolts)
                      .arg(savedDual));
        }

        // =====================================================================
        // 12. 单部件实例网格严格隔离回归：给 1 颗 M8 螺栓建网格绝不联动其余 7 颗同原型螺栓
        //     + 异尺寸双螺栓并存零缓存抖动 + 面板「同步至同原型实例」默认关闭与显式开启 + 单颗网格独立删除
        // =====================================================================
        {
            window.setDualViewportVisible(false);
            window.loadPlanetaryShowcase();
            window.workspaceSession().clearAllMeshesDirect();
            pumpEvents(4);

            std::vector<uint32_t> boltIds;
            uint32_t boltProtoId = 0;
            uint32_t coverId = 0;
            for (const auto& nd : window.assemblyDocument().nodes())
            {
                if (!nd.isSubAssembly && nd.name.contains(QStringLiteral("螺栓")))
                {
                    boltIds.push_back(nd.nodeId);
                    boltProtoId = nd.protoId;
                }
                if (!nd.isSubAssembly && coverId == 0 && nd.name.contains(QStringLiteral("观察上盖")))
                    coverId = nd.nodeId;
            }
            if (coverId > 0)
            {
                if (auto* cov = window.assemblyDocument().mutableNode(coverId))
                    cov->visible = false;
            }

            // 1) 校验网格划分面板「同步至同原型实例」复选框存在且默认处于未勾选状态
            window.openModelingCommandPanel(MxUi::ModelingCommandKind::MeshGeneration);
            pumpEvents(2);
            bool syncChkDefaultOff = false;
            if (QWidget* mp = window.mainWidget())
            {
                if (auto* syncChk = mp->findChild<QCheckBox*>(QStringLiteral("mxMeshSyncSameProtoChk")))
                    syncChkDefaultOff = !syncChk->isChecked();
            }
            window.unEditInfoWindow();

            // 2) 默认对第 1 颗螺栓执行单件剖分：仅第 1 颗螺栓有网格，其余 7 颗螺栓严格无网格，模型树「网格与连接」仅 1 个子节点
            MxMesh::MeshSizingConfig singleCfg;
            if (const auto* bp = window.assemblyDocument().prototype(boltProtoId))
                MxMesh::MxMeshEngine::recommendPartSizing(*bp, singleCfg.globalMaxSizeMm, singleCfg.globalMinSizeMm);
            singleCfg.generateVolumeTetMesh = true;

            const bool singleBoltOk = (boltIds.size() == 8) && window.meshSelectedPart(singleCfg, boltIds[0]);
            const auto* meshBolt0 = (boltIds.size() == 8) ? window.resolveNodeMesh(boltIds[0]) : nullptr;
            int otherMeshedAfterSingle = 0;
            for (std::size_t k = 1; k < boltIds.size(); ++k)
            {
                if (window.resolveNodeMesh(boltIds[k]) != nullptr)
                    ++otherMeshedAfterSingle;
            }
            const bool protoPoolUntouched = (window.prototypeMeshes().count(boltProtoId) == 0);

            int treeMeshItemsAfterSingle = -1;
            if (QTreeWidget* tw = window.assemblyTreeWidget())
            {
                if (QTreeWidgetItem* root = tw->topLevelItem(0))
                {
                    for (int ci = 0; ci < root->childCount(); ++ci)
                    {
                        if (root->child(ci)->text(0) == QStringLiteral("网格与连接"))
                        {
                            treeMeshItemsAfterSingle = root->child(ci)->childCount();
                            break;
                        }
                    }
                }
            }

            // 抓拍 2560x1600 截图直观呈现：8 颗法兰螺栓中仅 1 颗带有限元网格，其余 7 颗保持光滑 CAD 实体着色
            auto* vp1 = window.primaryViewport();
            if (vp1)
            {
                vp1->renderSettings().sectionEnabled = false;
                vp1->renderSettings().showFiniteElementMesh = true;
                vp1->renderSettings().femEdgeMode = MxRender::FemEdgeDisplayMode::ElementAndFeatureEdges;
                vp1->setStandardView(MxRender::StandardView::Isometric);
                vp1->fitAll();
                vp1->camera().zoomAtPixel(2.15f, vp1->width() * 0.5f, vp1->height() * 0.5f, vp1->width(), vp1->height());
            }
            window.setActiveRibbonTabByText(QStringLiteral("网格"));
            pumpEvents(6);
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            const QImage singleBoltShot = window.captureCompositeScreenshot();
            const bool savedSingleBoltShot = !singleBoltShot.isNull() &&
                singleBoltShot.save(outDir.filePath(QStringLiteral("m3_single_bolt_isolated_mesh_2560x1600.png")));

            // 3) 对第 2 颗螺栓用更密尺寸单独剖分：两颗螺栓各自拥有不同单元数的独立网格，其余 6 颗仍为无网格
            MxMesh::MeshSizingConfig finerCfg = singleCfg;
            finerCfg.globalMaxSizeMm *= 0.62;
            finerCfg.globalMinSizeMm *= 0.62;
            const bool secondBoltFinerOk = (boltIds.size() == 8) && window.meshSelectedPart(finerCfg, boltIds[1]);
            const auto* meshBolt0After2 = (boltIds.size() == 8) ? window.resolveNodeMesh(boltIds[0]) : nullptr;
            const auto* meshBolt1After2 = (boltIds.size() == 8) ? window.resolveNodeMesh(boltIds[1]) : nullptr;
            int unmeshedRemaining6 = 0;
            for (std::size_t k = 2; k < boltIds.size(); ++k)
            {
                if (window.resolveNodeMesh(boltIds[k]) == nullptr)
                    ++unmeshedRemaining6;
            }
            const bool distinctDualBoltMeshesOk =
                secondBoltFinerOk && meshBolt0After2 && meshBolt1After2 &&
                (meshBolt1After2->tets.size() > meshBolt0After2->tets.size()) &&
                (unmeshedRemaining6 == 6);

            // 4) 显式开启 syncSameProto=true 后 8 颗螺栓全部同步拥有网格；再对第 1 颗螺栓执行 removeNodeMesh 单件删除，仅第 1 颗移除网格，其余 7 颗保留
            const bool optInSyncOk = (boltIds.size() == 8) && window.meshSelectedPart(singleCfg, boltIds[0], true);
            int syncedCount = 0;
            for (uint32_t bid : boltIds)
                if (window.resolveNodeMesh(bid) != nullptr) ++syncedCount;
            const bool removedOneOnlyOk =
                (boltIds.size() == 8) && window.workspaceSession().removeNodeMesh(boltIds[0]) &&
                (window.resolveNodeMesh(boltIds[0]) == nullptr);
            int remainingAfterSingleDelete = 0;
            for (std::size_t k = 1; k < boltIds.size(); ++k)
                if (window.resolveNodeMesh(boltIds[k]) != nullptr) ++remainingAfterSingleDelete;

            const bool all12Ok =
                syncChkDefaultOff && singleBoltOk && (meshBolt0 != nullptr) &&
                (otherMeshedAfterSingle == 0) && protoPoolUntouched &&
                (treeMeshItemsAfterSingle == 1) && savedSingleBoltShot &&
                distinctDualBoltMeshesOk && optInSyncOk && (syncedCount == 8) &&
                removedOneOnlyOk && (remainingAfterSingleDelete == 7);

            check(QStringLiteral("12_M3_SingleBoltInstanceMeshIsolationAndOptInSync"),
                  all12Ok,
                  QStringLiteral("syncDefaultOff=%1, singleOnly=(1 vs %2 others, tree=%3, protoClean=%4), dualDistinct=%5, optInSync=%6/8, delOneKeep7=%7/7, shot=%8")
                      .arg(syncChkDefaultOff ? 1 : 0)
                      .arg(otherMeshedAfterSingle)
                      .arg(treeMeshItemsAfterSingle)
                      .arg(protoPoolUntouched ? 1 : 0)
                      .arg(distinctDualBoltMeshesOk ? 1 : 0)
                      .arg(syncedCount)
                      .arg(remainingAfterSingleDelete)
                      .arg(savedSingleBoltShot ? 1 : 0));
        }

        reportLines.push_back(QStringLiteral("SUMMARY: pass=%1 fail=%2").arg(passCount).arg(failCount));

        QFile reportFile(outDir.filePath(QStringLiteral("m3_mesh_smoke_report.txt")));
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
