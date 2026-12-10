#include "M3MeshSmokeRunner.h"

#include "MeshKernel/MxMeshEngine.h"
#include "Sketch/MxSketchDocument.h"
#include "UiShell/MxMainWindow.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QTextStream>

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
        window.prototypeMeshes().clear();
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
            const uint32_t pid = doc.node(quadShellPartId)->protoId;
            const auto& qMesh = window.prototypeMeshes().at(pid);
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
            const auto& m0 = window.prototypeMeshes().at(bProtoId);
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
            const auto& mRef = window.prototypeMeshes().at(boreHit.protoId);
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
            const uint32_t bProtoId = doc.node(bearingBlockId)->protoId;
            const auto& m10 = window.prototypeMeshes().at(bProtoId);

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
            const uint32_t bProtoId = doc.node(bearingBlockId)->protoId;
            const auto& m10 = window.prototypeMeshes().at(bProtoId);
            const uint32_t bwBefore = m10.report.rcmBandwidthBefore;
            const uint32_t bwAfter  = m10.report.rcmBandwidthAfter;
            const double minBefore  = m10.report.minTetMeanRatio;

            window.autoFixSelectedPartPoorElements(0.35);
            const double minAfter = window.prototypeMeshes().at(bProtoId).report.minTetMeanRatio;
            const uint32_t invAfter = window.prototypeMeshes().at(bProtoId).report.invertedElementCount;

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
            const auto& m10 = window.prototypeMeshes().at(bProtoId);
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

            const std::size_t countBeforeClear = window.prototypeMeshes().size();
            window.clearAllMeshes();
            const bool afterClearEmpty = window.prototypeMeshes().empty();
            window.undoStack().undo();
            const bool afterUndoRestored = (window.prototypeMeshes().size() == countBeforeClear);

            check(QStringLiteral("09_M3_ComplexFilletPipeMeshingAndUndoRedo"),
                  okSph && okFil && okPipe && countBeforeClear >= 5 && afterClearEmpty && afterUndoRestored,
                  QStringLiteral("meshedProtos=%1, clearUndoRestored=%2")
                      .arg(window.prototypeMeshes().size()).arg(afterClearEmpty && afterUndoRestored));
        }

        // =====================================================================
        // 10. D3D11 双视口三维锯齿整单元体剖切 (Crinkle Volume Slice) + 单元质量云图复合整窗截图
        // =====================================================================
        // 10. 生成 D3D11 浅色有限元网格+RBE2蜘蛛网 与 深色三维锯齿整单元剖切+质量云图 复合整窗截图
        {
            window.exitActiveSketch();
            window.setActiveRibbonTab(3); // 切换展示“网格”功能区页签
            window.sceneSelection().selectedHits.clear();
            window.refreshPropertyAndSemanticPanels();

            // 右侧剖切视口沿 Z = 16 mm 水平切开全部三维四面体零件，直接显露内部立体四面体棱锥晶格与孔壁加密层！
            window.primaryViewport()->renderSettings().sectionEnabled = false;
            window.primaryViewport()->setStandardView(MxRender::StandardView::Isometric);
            window.primaryViewport()->fitAll();

            window.secondaryViewport()->renderSettings().sectionEnabled = true;
            window.secondaryViewport()->renderSettings().sectionNormal  = QVector3D(0.0f, 0.0f, 1.0f);
            window.secondaryViewport()->renderSettings().sectionOffset  = 16.0f;
            window.secondaryViewport()->setStandardView(MxRender::StandardView::Isometric);
            window.secondaryViewport()->fitAll();

            // 截图 1：浅色工业主题（零件自身色 + 黑色单元棱线 + 轴承内孔亮洋红 RBE2 蜘蛛网 + 右视口三维锯齿体剖切）
            window.switchUiTheme(0);
            window.setMeshQualityColorMode(false);
            pumpEvents(6);
            const QImage imgPartCol = window.primaryViewport()->grabFramebufferImage();
            const QImage imgSecCol  = window.secondaryViewport()->grabFramebufferImage();
            const int buckets1 = countQuantizedColorBuckets(imgPartCol);
            const int buckets2 = countQuantizedColorBuckets(imgSecCol);

            const QImage shotLight = window.captureCompositeScreenshot();
            const QString lightPath = outDir.filePath(QStringLiteral("m3_crinkle_tet_mesh_and_rbe_light.png"));
            const bool okLight = !shotLight.isNull() && shotLight.save(lightPath);

            // 截图 2：深色暗夜主题 + 主视口开启三维四面体锯齿整单元剖切与单元质量云图（翠绿高质晶格与黄橙过渡在锯齿四面体剖面上实时染色）
            window.switchUiTheme(1);
            window.setMeshQualityColorMode(true);
            window.primaryViewport()->renderSettings().sectionEnabled = true;
            window.primaryViewport()->renderSettings().sectionNormal  = QVector3D(0.0f, 0.0f, 1.0f);
            window.primaryViewport()->renderSettings().sectionOffset  = 16.0f;
            pumpEvents(6);
            const QImage shotDark = window.captureCompositeScreenshot();
            const QString darkPath = outDir.filePath(QStringLiteral("m3_quality_colormap_crinkle_dark.png"));
            const bool okDark = !shotDark.isNull() && shotDark.save(darkPath);

            window.primaryViewport()->renderSettings().sectionEnabled = false;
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
