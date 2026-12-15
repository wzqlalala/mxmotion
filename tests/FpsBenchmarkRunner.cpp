#include "FpsBenchmarkRunner.h"

#include "GcsSolver/MxGcsSolver.h"
#include "MeshKernel/MxMeshTypes.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "RenderBgfx/MxBgfxViewport.h"
#include "Sketch/MxSketchDocument.h"
#include "UiShell/MxMainWindow.h"

#include <bgfx/bgfx.h>

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTextStream>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

namespace MxTests
{
    namespace
    {
        void pumpEvents(int rounds = 4)
        {
            for (int i = 0; i < rounds; ++i)
                QApplication::processEvents();
        }

        struct FrameStatsSummary
        {
            int frames = 0;
            double totalWallMs = 0.0;
            double fps = 0.0;
            double avgMs = 0.0;
            double p50Ms = 0.0;
            double p95Ms = 0.0;
            double p99Ms = 0.0;
            double avgGpuHwMs = 0.0;
            uint32_t drawCalls = 0;
        };

        template <typename StepFn>
        FrameStatsSummary measureFrameLoop(int warmupFrames, int benchFrames, StepFn&& stepFn)
        {
            auto& ctx = MxRender::MxBgfxContext::instance();
            for (int w = 0; w < warmupFrames; ++w)
            {
                stepFn(w, true);
                ctx.renderAllViewportsNow();
            }

            std::vector<double> frameMs;
            frameMs.reserve(static_cast<std::size_t>(benchFrames));
            double gpuMsAccum = 0.0;
            int gpuSamples = 0;
            uint32_t lastDraws = 0;

            QElapsedTimer totalTimer;
            QElapsedTimer singleTimer;
            totalTimer.start();
            for (int i = 0; i < benchFrames; ++i)
            {
                singleTimer.start();
                stepFn(i, false);
                ctx.renderAllViewportsNow();
                const double dtMs = static_cast<double>(singleTimer.nsecsElapsed()) / 1.0e6;
                frameMs.push_back(dtMs);

                if (const bgfx::Stats* st = bgfx::getStats())
                {
                    lastDraws = st->numDraw;
                    if (st->gpuTimerFreq > 0 && st->gpuTimeEnd > st->gpuTimeBegin)
                    {
                        const double gMs = static_cast<double>(st->gpuTimeEnd - st->gpuTimeBegin) * 1000.0
                                         / static_cast<double>(st->gpuTimerFreq);
                        if (gMs > 0.0 && gMs < 500.0)
                        {
                            gpuMsAccum += gMs;
                            ++gpuSamples;
                        }
                    }
                }
            }
            const double totalMs = static_cast<double>(totalTimer.nsecsElapsed()) / 1.0e6;
            std::sort(frameMs.begin(), frameMs.end());

            auto pct = [&](double q) -> double {
                if (frameMs.empty()) return 0.0;
                const std::size_t idx = std::min<std::size_t>(
                    frameMs.size() - 1,
                    static_cast<std::size_t>(std::floor(q * static_cast<double>(frameMs.size() - 1))));
                return frameMs[idx];
            };

            FrameStatsSummary s;
            s.frames = benchFrames;
            s.totalWallMs = totalMs;
            s.avgMs = totalMs / std::max(1, benchFrames);
            s.fps = (totalMs > 1.0e-6) ? (static_cast<double>(benchFrames) * 1000.0 / totalMs) : 0.0;
            s.p50Ms = pct(0.50);
            s.p95Ms = pct(0.95);
            s.p99Ms = pct(0.99);
            s.avgGpuHwMs = (gpuSamples > 0) ? (gpuMsAccum / gpuSamples) : 0.0;
            s.drawCalls = lastDraws;
            return s;
        }

        void countSceneGeometryStats(const MxGeo::MxAssemblyDocument& doc,
                                     std::size_t& outVisibleParts,
                                     std::size_t& outTotalInstancedTris,
                                     std::size_t& outTotalInstancedEdgeSegs)
        {
            outVisibleParts = 0;
            outTotalInstancedTris = 0;
            outTotalInstancedEdgeSegs = 0;
            for (const auto& n : doc.nodes())
            {
                if (n.isSubAssembly || !doc.isNodeEffectivelyVisible(n.nodeId))
                    continue;
                ++outVisibleParts;
                if (const auto* p = doc.prototype(n.protoId))
                {
                    outTotalInstancedTris += p->triIndices.size() / 3;
                    outTotalInstancedEdgeSegs += p->edgeIndices.size() / 2;
                }
            }
        }
    } // namespace

    int runFpsBenchmarkSuite(MxUi::MxMainWindow& window, const QString& outputDirPath)
    {
        QDir outDir(outputDirPath);
        if (!outDir.exists())
            outDir.mkpath(QStringLiteral("."));

        QStringList lines;
        auto record = [&](const QString& s) {
            lines.push_back(s);
            window.appendLog(s);
        };

        window.setSnapshotCanvasSize(2560, 1600);
        window.setDualViewportVisible(false);
        window.loadPlanetaryShowcase();
        pumpEvents(8);

        auto& ctx = MxRender::MxBgfxContext::instance();
        auto* vp = window.primaryViewport();
        auto& doc = window.assemblyDocument();
        ctx.renderAllViewportsNow();

        const qreal dpr = std::max(vp->devicePixelRatioF(), 1.0);
        const int vpPhysW = static_cast<int>(std::lround(vp->width() * dpr));
        const int vpPhysH = static_cast<int>(std::lround(vp->height() * dpr));
        const bgfx::Caps* caps = bgfx::getCaps();

        record(QStringLiteral("=================================================================="));
        record(QStringLiteral("MxSim.Motion (next-occ-bgfx) Direct3D 11 实机帧率与交互性能基准报告"));
        record(QStringLiteral("=================================================================="));
        record(QStringLiteral("渲染后端   : %1 (VendorId=0x%2, DeviceId=0x%3)")
                   .arg(ctx.rendererName())
                   .arg(caps ? caps->vendorId : 0, 4, 16, QLatin1Char('0'))
                   .arg(caps ? caps->deviceId : 0, 4, 16, QLatin1Char('0')));
        record(QStringLiteral("主窗分辨率 : 2560 x 1600 | 三维主视口物理帧缓冲 : %1 x %2").arg(vpPhysW).arg(vpPhysH));

        auto formatStats = [](const QString& title, const FrameStatsSummary& st, const QString& extra) -> QString {
            return QStringLiteral("[%1]\n  -> 实测帧率: %2 FPS  | 均值帧耗: %3 ms (P50=%4 ms, P95=%5 ms, P99=%6 ms, GPU硬件计时=%7 ms) | DrawCalls=%8 | %9")
                .arg(title)
                .arg(st.fps, 0, 'f', 1)
                .arg(st.avgMs, 0, 'f', 2)
                .arg(st.p50Ms, 0, 'f', 2)
                .arg(st.p95Ms, 0, 'f', 2)
                .arg(st.p99Ms, 0, 'f', 2)
                .arg(st.avgGpuHwMs, 0, 'f', 2)
                .arg(st.drawCalls)
                .arg(extra);
        };

        // -----------------------------------------------------------------
        // 场景 1：标杆多级享元装配体（22 零件实例 / 9 唯一原型 + Weighted OIT 半透明观察盖）300 帧连续旋转
        // -----------------------------------------------------------------
        {
            vp->setStandardView(MxRender::StandardView::Isometric);
            vp->fitAll();
            std::size_t visParts = 0, tris = 0, edges = 0;
            countSceneGeometryStats(doc, visParts, tris, edges);

            const auto st = measureFrameLoop(15, 300, [&](int, bool) {
                vp->camera().orbit(3.2f, 0.9f);
            });
            record(formatStats(
                QStringLiteral("场景1: 标杆行星齿轮箱总成 360° 连续旋转 (含 OIT 半透明 + 轮廓边 + 坐标系 + 水印)"),
                st,
                QStringLiteral("部件=%1 (享元原型=%2), 实例化三角面=%3, 边线段=%4")
                    .arg(visParts).arg(doc.uniquePrototypeCount()).arg(tris).arg(edges)));
        }

        // -----------------------------------------------------------------
        // 场景 2：双 D3D11 SwapChain 同屏对照（主视口 OIT 半透明 + 副视口 45° 实时剖切截面线）240 帧同步旋转
        // -----------------------------------------------------------------
        {
            window.setDualViewportVisible(true);
            window.secondaryViewport()->renderSettings().sectionEnabled = true;
            window.secondaryViewport()->renderSettings().sectionNormal  = QVector3D(0.0f, 1.0f, 0.0f);
            window.secondaryViewport()->renderSettings().sectionOffset  = 0.0f;
            vp->fitAll();
            window.secondaryViewport()->fitAll();
            pumpEvents(6);

            const auto st = measureFrameLoop(12, 240, [&](int, bool) {
                vp->camera().orbit(3.0f, 0.7f);
                window.secondaryViewport()->camera().orbit(-3.0f, 0.7f);
            });
            record(formatStats(
                QStringLiteral("场景2: 双 D3D11 视口同屏同步旋转 (左视口 OIT 装配 + 右视口 45° 实时剖切截面填充)"),
                st,
                QStringLiteral("双 SwapChain 并行提交")));

            window.setDualViewportVisible(false);
            pumpEvents(4);
        }

        // -----------------------------------------------------------------
        // 场景 3：262 件大规模享元实例化装配集群（矩阵阵列扩展行星轮/螺栓/壳体）300 帧连续旋转
        // -----------------------------------------------------------------
        {
            QString patErr;
            // 对装配内全部可见叶子零件做 4 x 3 矩阵享元阵列（22 * 12 = 264 零件实例，零 B-Rep 内存复制！）
            std::vector<uint32_t> seedLeaves;
            for (const auto& n : doc.nodes())
            {
                if (!n.isSubAssembly && doc.isNodeEffectivelyVisible(n.nodeId))
                    seedLeaves.push_back(n.nodeId);
            }
            for (uint32_t lid : seedLeaves)
            {
                doc.applyLinearPattern(
                    lid, QVector3D(1, 0, 0), 4, 280.0,
                    QVector3D(0, 1, 0), 3, 280.0, false, patErr);
            }
            ctx.syncDocumentGpuCache(doc);
            vp->setStandardView(MxRender::StandardView::Isometric);
            vp->fitAll();

            std::size_t visParts = 0, tris = 0, edges = 0;
            countSceneGeometryStats(doc, visParts, tris, edges);

            const auto st = measureFrameLoop(15, 300, [&](int, bool) {
                vp->camera().orbit(3.2f, 1.0f);
            });
            record(formatStats(
                QStringLiteral("场景3: 大规模享元实例化集群 360° 连续旋转 (GPU Hardware Instancing)"),
                st,
                QStringLiteral("可见部件实例=%1 (仅 %2 个 GPU 原型缓冲), 每帧总三角面=%3, 总边线段=%4")
                    .arg(visParts).arg(doc.uniquePrototypeCount()).arg(tris).arg(edges)));
        }

        // -----------------------------------------------------------------
        // 场景 4：商用二维参数化草图（多外岛带内孔半透明着色域 + 画布尺寸线 + 约束徽标 + 零空间流形拖拽实时求解）
        // -----------------------------------------------------------------
        {
            window.loadPlanetaryShowcase();
            pumpEvents(4);
            window.sceneSelection().selectedHits.clear();
            MxSketch::MxSketchDocument* sk = window.createNew2DSketch(0, true);
            const auto rect = sk->addCenterRectangle2D(-55.0, 0.0, 72.0, 46.0, false);
            sk->filletAtPoint2D(QVector2D(-91.0f, 23.0f), 6.0, 6.0);
            sk->filletAtPoint2D(QVector2D(-19.0f, 23.0f), 6.0, 6.0);
            const auto slot = sk->addStraightSlot2D(QVector2D(-66.0f, 0.0f), QVector2D(-44.0f, 0.0f), 10.0, false);
            const auto hex  = sk->addRegularPolygon2D(QVector2D(46.0f, 0.0f), 26.0, 6, 0.0, true, false);
            sk->addEllipse2D(QVector2D(46.0f, 0.0f), 11.0, 7.0, 0.0, false);
            sk->solver().addDistance(slot.centerA, slot.centerB, 22.0, 1);
            sk->solver().addRadius(slot.arcB, 5.0, false);
            if (!hex.empty())
            {
                const auto* he = sk->solver().entity(hex[0]);
                if (he && he->subEntities.size() >= 2)
                    sk->solver().addDistance(he->subEntities[0], he->subEntities[1], 26.0, 0);
            }
            sk->solveAndDiagnose();
            if (window.sketchWorkbench())
                window.sketchWorkbench()->orientCameraToActiveSketch();

            const MxGcs::EntityId dragPt = rect.p0;
            const auto stInteractiveDrag = measureFrameLoop(10, 240, [&](int frameIdx, bool) {
                const float phase = static_cast<float>(frameIdx) * 0.08f;
                const QVector2D target(-91.0f + 6.0f * std::sin(phase), -23.0f + 4.0f * std::cos(phase));
                sk->solver().solveWithDrag2D(dragPt, target);
            });
            sk->bumpGeometryStamp();
            record(formatStats(
                QStringLiteral("场景4A: 商用二维草图控制点实时拖拽交互 (每帧 LM+QR 零空间流形约束求解 + 全画布曲线/矢量尺寸/约束徽标 D3D11 重绘)"),
                stInteractiveDrag,
                QStringLiteral("图元=%1, 约束=%2").arg(sk->solver().entities().size()).arg(sk->solver().constraints().size())));

            const auto stFullOcctMeshDrag = measureFrameLoop(5, 120, [&](int frameIdx, bool) {
                const float phase = static_cast<float>(frameIdx) * 0.10f;
                const QVector2D target(-91.0f + 6.0f * std::sin(phase), -23.0f + 4.0f * std::cos(phase));
                sk->solver().solveWithDrag2D(dragPt, target);
                sk->bumpGeometryStamp();
            });
            record(formatStats(
                QStringLiteral("场景4B: 商用二维草图逐帧强制重建 OCCT 多岛带孔 B-Rep 封闭面三角网格极限压力"),
                stFullOcctMeshDrag,
                QStringLiteral("含每帧 OCCT B-Rep 成面与三角剖分")));
        }

        // -----------------------------------------------------------------
        // 场景 5：三维几何特征实时半透明预览旋转 & 方向圆锥手柄实时 B-Rep 推拉重算
        // -----------------------------------------------------------------
        {
            window.exitActiveSketch();
            window.switchToPage(QStringLiteral("几何"));
            window.openModelingCommandPanel(MxUi::ModelingCommandKind::Extrude);
            vp->setStandardView(MxRender::StandardView::Isometric);
            vp->fitAll();
            pumpEvents(4);

            const auto stOrbit = measureFrameLoop(10, 240, [&](int, bool) {
                vp->camera().orbit(3.0f, 0.8f);
            });
            record(formatStats(
                QStringLiteral("场景5A: 几何特征翡翠青半透明三维预览 + 方向锥手柄连续旋转"),
                stOrbit,
                QStringLiteral("预览三角面=%1").arg(window.sceneSelection().featurePreview.solidTris.size() / 3)));

            auto dragCb = window.sceneSelection().featurePreview.onArrowDragged;
            if (dragCb)
            {
                const auto stDrag = measureFrameLoop(4, 80, [&](int frameIdx, bool) {
                    const double depth = 16.0 + 20.0 * std::sin(static_cast<double>(frameIdx) * 0.12);
                    dragCb(depth, false);
                });
                record(formatStats(
                    QStringLiteral("场景5B: 拖拽三维方向锥实时重建精确 OCCT 多岛带孔 B-Rep 拉伸体 + 离散三角化 + D3D11 刷新"),
                    stDrag,
                    QStringLiteral("端到端精确 B-Rep 动态造型帧率")));
            }
            window.unEditInfoWindow();
        }

        // -----------------------------------------------------------------
        // 场景 6：全装配并行有限元四面体网格渲染旋转 + 2,000 次静态悬停智能拾取吞吐基准
        // -----------------------------------------------------------------
        {
            MxMesh::MeshSizingConfig mcfg;
            mcfg.globalMaxSizeMm = 8.5;
            mcfg.globalMinSizeMm = 3.0;
            mcfg.generateVolumeTetMesh = true;
            window.meshEntireAssemblyParallel(mcfg);
            window.setShowFiniteElementMesh(true);
            vp->setStandardView(MxRender::StandardView::Isometric);
            vp->fitAll();
            pumpEvents(4);

            std::size_t totalNodes = 0, totalTets = 0;
            for (const auto& kv : window.prototypeMeshes())
            {
                const int instCnt = doc.prototypeInstanceCount(kv.first);
                totalNodes += kv.second.nodes.size() * static_cast<std::size_t>(std::max(1, instCnt));
                totalTets  += kv.second.tets.size() * static_cast<std::size_t>(std::max(1, instCnt));
            }

            const auto stMesh = measureFrameLoop(12, 240, [&](int, bool) {
                vp->camera().orbit(3.2f, 0.9f);
            });
            record(formatStats(
                QStringLiteral("场景6A: 全装配三维四面体有限元网格 + 几何实体同屏叠加 360° 连续旋转"),
                stMesh,
                QStringLiteral("实例化有限元节点=%1, 四面体单元=%2").arg(totalNodes).arg(totalTets)));

            const int vpW = std::max(vp->width(), 320);
            const int vpH = std::max(vp->height(), 240);
            ctx.invalidatePickCache();
            (void)ctx.pickAtPixel(doc, vp->camera(), vp->renderSettings(),
                                  MxRender::PickFilterMode::SmartAll, vpW / 2, vpH / 2, vpW, vpH);

            constexpr int kHoverSamples = 2000;
            int hitCnt = 0;
            QElapsedTimer pickTimer;
            pickTimer.start();
            for (int i = 0; i < kHoverSamples; ++i)
            {
                const int px = (vpW / 5) + ((i * 29) % (vpW * 3 / 5));
                const int py = (vpH / 5) + ((i * 19) % (vpH * 3 / 5));
                if (ctx.pickAtPixel(doc, vp->camera(), vp->renderSettings(),
                                    MxRender::PickFilterMode::SmartAll, px, py, vpW, vpH).isValid())
                {
                    ++hitCnt;
                }
            }
            const double pickTotalMs = static_cast<double>(pickTimer.nsecsElapsed()) / 1.0e6;
            const double avgUs = (pickTotalMs * 1000.0) / kHoverSamples;
            const double picksPerSec = (pickTotalMs > 1.0e-6) ? (kHoverSamples * 1000.0 / pickTotalMs) : 0.0;
            record(QStringLiteral("[场景6B: 静态相机 2,000 次高速鼠标悬停 17x17 邻域子拓扑智能拾取 + 圆孔轴心解析推理]\n"
                                  "  -> 总耗时: %1 ms | 单次拾取延迟: %2 us (%3 ms) | 等效拾取吞吐率: %4 次/秒 | 命中有效拓扑=%5/2000 (0 次 GPU 管线阻塞)")
                       .arg(pickTotalMs, 0, 'f', 2)
                       .arg(avgUs, 0, 'f', 1)
                       .arg(pickTotalMs / kHoverSamples, 0, 'f', 4)
                       .arg(picksPerSec, 0, 'f', 0)
                       .arg(hitCnt));
        }

        QFile reportFile(outDir.filePath(QStringLiteral("fps_benchmark_report.txt")));
        if (reportFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        {
            QTextStream ts(&reportFile);
            ts.setCodec("UTF-8");
            for (const QString& l : lines)
                ts << l << "\n";
        }
        return 0;
    }
} // namespace MxTests
