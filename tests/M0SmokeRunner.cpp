#include "M0SmokeRunner.h"

#include "UiShell/MxMainWindow.h"

#include <DockAreaWidget.h>
#include <DockManager.h>
#include <DockWidget.h>
#include <FloatingDockContainer.h>

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QMouseEvent>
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

#include <cmath>

namespace MxTests
{
    namespace
    {
        void pumpEvents(int rounds = 4)
        {
            for (int i = 0; i < rounds; ++i)
                QApplication::processEvents();
        }

        // 统计图像量化色彩桶数量，确保 D3D11 真实渲染出具有光照梯度与几何细节的画面（而非纯黑/纯白空帧）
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

        QStringList scanForbiddenBlackboxModules()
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
                            || name.startsWith(QStringLiteral("osg"), Qt::CaseInsensitive)
                            || name.startsWith(QStringLiteral("OpenThreads"), Qt::CaseInsensitive)
                            || name.contains(QStringLiteral("opengl32sw"), Qt::CaseInsensitive))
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

    int runM0SmokeSuite(MxUi::MxMainWindow& window, const QString& outputDirPath)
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
        const bool startupCleanEmptyOk = (window.assemblyDocument().totalLeafInstanceCount() == 0);
        check(QStringLiteral("00_CleanEmptyWorkspaceStartup"),
              startupCleanEmptyOk,
              QStringLiteral("startupLeafInstances=%1 (expected 0)").arg(window.assemblyDocument().totalLeafInstanceCount()));
        window.loadPlanetaryShowcase();
        pumpEvents(6);
        MxRender::MxBgfxContext::instance().renderAllViewportsNow();
        pumpEvents(4);

        // 1. 零闭源黑盒 DLL 审计
        {
            const QStringList badMods = scanForbiddenBlackboxModules();
            check(QStringLiteral("01_ZeroBlackboxDllAudit"),
                  badMods.isEmpty(),
                  badMods.isEmpty()
                      ? QStringLiteral("进程空间 0 个 Rebuild*/MeGrid*/SpatialPick*/OSG 闭源黑盒模块")
                      : QStringLiteral("检测到残留黑盒模块: ") + badMods.join(QStringLiteral(", ")));
        }

        // 2. bgfx Direct3D 11 渲染后端校验
        {
            auto& ctx = MxRender::MxBgfxContext::instance();
            const bool isD3D11 = ctx.isInitialized() && (ctx.rendererType() == bgfx::RendererType::Direct3D11);
            check(QStringLiteral("02_BgfxDirect3D11Backend"),
                  isD3D11,
                  QStringLiteral("renderer=%1, cachedProtos=%2")
                      .arg(ctx.rendererName())
                      .arg(ctx.cachedPrototypeBufferCount()));
        }

        // 3. OCCT 7.9.1 享元多级装配树与 STEP XCAF 导入导出往返保真校验
        {
            const auto& doc = window.assemblyDocument();
            const int protoCnt = doc.uniquePrototypeCount();
            const int leafCnt  = doc.totalLeafInstanceCount();
            check(QStringLiteral("03a_FlyweightAssemblyDeduplication"),
                  protoCnt == 9 && leafCnt == 22,
                  QStringLiteral("prototypes=%1 (expected 9), leafInstances=%2 (expected 22)").arg(protoCnt).arg(leafCnt));

            const QString stepPath = outDir.filePath(QStringLiteral("planetary_gearbox_roundtrip.step"));
            const bool exported = window.exportStepFile(stepPath, 0);

            MxGeo::MxAssemblyDocument reimportedDoc;
            QString importErr;
            const bool imported = exported && reimportedDoc.importCadFile(stepPath, importErr);
            check(QStringLiteral("03b_StepXcafFlyweightRoundTrip"),
                  imported && reimportedDoc.totalLeafInstanceCount() == 22 && reimportedDoc.uniquePrototypeCount() == 9,
                  imported
                      ? QStringLiteral("STEP XCAF 往返成功: prototypes=%1, leafInstances=%2")
                            .arg(reimportedDoc.uniquePrototypeCount())
                            .arg(reimportedDoc.totalLeafInstanceCount())
                      : (QStringLiteral("STEP 往返失败: ") + importErr));
        }

        // 4. 双 D3D11 视口（OIT 半透明主视口 + 45° 斜线实时剖切视口）离屏帧缓冲像素色彩校验
        {
            const QImage imgPrimary   = window.primaryViewport()->grabFramebufferImage();
            const QImage imgSecondary = window.secondaryViewport()->grabFramebufferImage();
            const int buckets1 = countQuantizedColorBuckets(imgPrimary);
            const int buckets2 = countQuantizedColorBuckets(imgSecondary);
            check(QStringLiteral("04_DualViewportD3D11RenderPixels"),
                  buckets1 >= 25 && buckets2 >= 25,
                  QStringLiteral("primary=%1x%2 (colorBuckets=%3), secondarySection=%4x%5 (colorBuckets=%6)")
                      .arg(imgPrimary.width()).arg(imgPrimary.height()).arg(buckets1)
                      .arg(imgSecondary.width()).arg(imgSecondary.height()).arg(buckets2));
        }

        // 5. QtADS 连续 20 次视口浮动脱坞与重新停靠 (含 WinIdChange D3D11 SwapChain 销毁重建压力测试)
        {
            window.setDualViewportVisible(true);
            pumpEvents(4);

            ads::CDockWidget* secDock  = window.secondaryViewportDock();
            ads::CDockWidget* mainDock = window.primaryViewportDock();
            MxRender::MxBgfxViewport* secVp = window.secondaryViewport();
            const int beforeRebuilds = secVp->swapChainRebuildCount();

            bool cycleOk = (secDock != nullptr && mainDock != nullptr);
            int verifiedFloatCycles = 0;
            for (int cycle = 0; cycle < 20 && cycleOk; ++cycle)
            {
                secDock->setFloating();
                pumpEvents(3);
                const bool floatedNow = secDock->isInFloatingContainer();
                // 同步投递 WinIdChange 事件模拟跨屏/句柄重建场景，强制验证 D3D11 SwapChain 销毁与原位重建稳定性
                QEvent winIdEv(QEvent::WinIdChange);
                QApplication::sendEvent(secVp, &winIdEv);
                MxRender::MxBgfxContext::instance().renderAllViewportsNow();

                if (ads::CDockAreaWidget* mainArea = mainDock->dockAreaWidget())
                    window.dockManager()->addDockWidget(ads::RightDockWidgetArea, secDock, mainArea);
                pumpEvents(3);
                const bool dockedNow = !secDock->isInFloatingContainer();
                MxRender::MxBgfxContext::instance().renderAllViewportsNow();

                if (floatedNow && dockedNow)
                    ++verifiedFloatCycles;
            }

            // 恢复双三维视口 50% : 50% 均分宽度
            if (ads::CDockAreaWidget* mainArea = mainDock->dockAreaWidget())
                window.dockManager()->setSplitterSizes(mainArea, {675, 675});
            pumpEvents(3);
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();

            const int afterRebuilds = secVp->swapChainRebuildCount();
            const QImage postStressImg = secVp->grabFramebufferImage();
            const int postBuckets = countQuantizedColorBuckets(postStressImg);
            check(QStringLiteral("05_QtAds20FloatRedockSwapChainStress"),
                  cycleOk && verifiedFloatCycles == 20 && (afterRebuilds >= beforeRebuilds + 20) && postBuckets >= 25,
                  QStringLiteral("verifiedFloatCycles=%1/20, swapChainRebuilds=%2->%3, postColorBuckets=%4")
                      .arg(verifiedFloatCycles).arg(beforeRebuilds).arg(afterRebuilds).arg(postBuckets));

            // 恢复 MxSim 标准单大视口工作布局
            window.setDualViewportVisible(false);
            pumpEvents(4);
        }

        // 6. GPU 17x17 MRT 子拓扑拾取 + 多层隔壳深度穿透 + 同径法兰孔阵列批量扩展 + 同轴运动副自动推荐 + 平行轴惯量合成
        {
            auto* vp = window.primaryViewport();
            auto& doc = window.assemblyDocument();

            // 6a. 中心屏幕 GPU ID 拾取 + 左下角三维交互式坐标系点击切换视角校验
            const QPoint centerPt(vp->width() / 2, vp->height() / 2);
            const MxGeo::SmartPickHit gpuHit = vp->performSmartPickAt(centerPt, false);

            // 验证左下角三维坐标系命中与点击切视角（测试青色等轴测球与 +Z 轴箭头命中）
            bool triadIsoOk = false;
            bool triadPosZOk = false;
            {
                const qreal dpr = std::max(vp->devicePixelRatioF(), 1.0);
                const int physW = static_cast<int>(std::lround(vp->width() * dpr));
                const int physH = static_cast<int>(std::lround(vp->height() * dpr));
                const int trSize = std::clamp(static_cast<int>(std::lround(std::min(physW, physH) * 0.135)), 84, 240);
                const int margin = std::clamp(static_cast<int>(std::lround(std::min(physW, physH) * 0.016)), 10, 32);
                const int trX = margin;
                const int trY = physH - trSize - margin;

                for (int sy = trY; sy < trY + trSize; sy += 4)
                {
                    for (int sx = trX; sx < trX + trSize; sx += 4)
                    {
                        MxRender::StandardView sv = MxRender::StandardView::Front;
                        MxRender::TriadHitZone hz = MxRender::TriadHitZone::None;
                        if (MxRender::MxBgfxContext::instance().hitTestCoordTriad(
                                vp->camera(), sx, sy, physW, physH, sv, &hz))
                        {
                            if (hz == MxRender::TriadHitZone::Isometric && sv == MxRender::StandardView::Isometric)
                                triadIsoOk = true;
                            if (hz == MxRender::TriadHitZone::PosZ)
                            {
                                // 真实投递鼠标点击事件到左下角坐标系 +Z 箭头，验证相机立即切换至俯视图 (+Z)
                                const QPoint clickLogical(static_cast<int>(std::lround(sx / dpr)),
                                                          static_cast<int>(std::lround(sy / dpr)));
                                QMouseEvent pressEv(QEvent::MouseButtonPress, clickLogical, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                                QMouseEvent relEv(QEvent::MouseButtonRelease, clickLogical, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                                QApplication::sendEvent(vp, &pressEv);
                                QApplication::sendEvent(vp, &relEv);
                                const QVector3D eyeDir = (vp->camera().eyePosition() - vp->camera().target()).normalized();
                                triadPosZOk = (eyeDir.z() > 0.96f);
                                vp->setStandardView(MxRender::StandardView::Isometric);
                            }
                        }
                    }
                }
            }

            check(QStringLiteral("06a_GpuSubShapeIdPickAndClickableTriad"),
                  gpuHit.isValid() && triadIsoOk && triadPosZOk,
                  QStringLiteral("hitNode=%1, topoKind=%2, subIndex=%3, triadIsoHit=%4, triadClickTopView=%5")
                      .arg(gpuHit.instanceNodeId)
                      .arg(static_cast<int>(gpuHit.topoKind))
                      .arg(gpuHit.subShapeIndex)
                      .arg(triadIsoOk)
                      .arg(triadPosZOk));

            // 6b. 穿过齿轮箱中心轴线的隔壳多层深度穿透拾取
            const auto depthLayers = doc.raycastDepthLayers(
                QVector3D(0.0f, -220.0f, 8.0f),
                QVector3D(0.0f, 1.0f, 0.0f),
                0.0f);
            check(QStringLiteral("06b_MultiLayerDepthPenetration"),
                  depthLayers.size() >= 4,
                  QStringLiteral("隔着外壳与半透明盖板共穿透命中 %1 层内部零件子曲面").arg(depthLayers.size()));

            // 6c. 定位下箱体法兰上的 1 个 Ø10 mm 安装螺栓内孔面并一键扩展全部 8 个同平面同径孔！
            MxGeo::SmartPickHit seedBoltHole;
            for (const auto& n : doc.nodes())
            {
                if (n.isSubAssembly || !n.name.contains(QStringLiteral("法兰")))
                    continue;
                const MxGeo::PartPrototype* p = doc.prototype(n.protoId);
                if (!p)
                    continue;
                for (std::size_t fi = 1; fi < p->faceMeta.size(); ++fi)
                {
                    const auto& fm = p->faceMeta[fi];
                    if (fm.kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Cylinder
                        && fm.isInternalHole
                        && std::abs(fm.radius - 5.0) < 0.25)
                    {
                        seedBoltHole = doc.enrichGpuPickHit(
                            n.nodeId, MxGeo::TopoKind::Face, static_cast<uint32_t>(fi),
                            QVector3D(83.0f, 0.0f, 80.0f), QVector3D(0.0f, 0.0f, -1.0f), 0.0f);
                        break;
                    }
                }
                if (seedBoltHole.isValid())
                    break;
            }
            window.sceneSelection().selectedHits.clear();
            if (seedBoltHole.isValid())
                window.sceneSelection().selectedHits.push_back(seedBoltHole);
            const int expandedHoleCount = window.expandCoplanarHoleArraySelection();
            check(QStringLiteral("06c_AnalyticBoreInferenceAndHoleArrayExpand"),
                  seedBoltHole.hasAnalyticInference && expandedHoleCount == 8,
                  QStringLiteral("seedHoleRadius=%1 mm, snappedCenter=(%2,%3,%4), expandedCoplanarHoles=%5 (expected 8)")
                      .arg(seedBoltHole.worldFeature.radius, 0, 'f', 2)
                      .arg(seedBoltHole.snappedWorldCenter.x(), 0, 'f', 1)
                      .arg(seedBoltHole.snappedWorldCenter.y(), 0, 'f', 1)
                      .arg(seedBoltHole.snappedWorldCenter.z(), 0, 'f', 1)
                      .arg(expandedHoleCount));

            // 6d. 全装配同轴孔-轴配合自动扫描推荐旋转副/圆柱副
            const auto joints = window.runCoaxialJointAutoScan();
            check(QStringLiteral("06d_CoaxialJointAutoRecommendation"),
                  joints.size() >= 6,
                  QStringLiteral("自动推理发现 %1 组同轴旋转副/圆柱副候选").arg(joints.size()));

            // 6e. 平行轴定理精确合成总装配刚体质量与惯量张量 + Undo/Redo + GCS 协议自检
            const MxGeo::MassProperties totalMp = window.synthesizeRigidBodyForSelectedNode();
            const bool gcsOk = window.runGcsProtocolSelfCheck();

            int testCounter = 10;
            window.undoStack().push(QStringLiteral("测试事务"), [&] { testCounter = 42; }, [&] { testCounter = 10; });
            const bool afterDo = (testCounter == 42);
            window.undoStack().undo();
            const bool afterUndo = (testCounter == 10);
            window.undoStack().redo();
            const bool afterRedo = (testCounter == 42);

            check(QStringLiteral("06e_ParallelAxisInertiaAndUndoGcs"),
                  totalMp.massKg > 1.0 && totalMp.inertiaAtCentroid[0] > 100.0 && gcsOk && afterDo && afterUndo && afterRedo,
                  QStringLiteral("mass=%1 kg, Izz=%2 kg·mm², gcsOk=%3, undoRedoOk=%4")
                      .arg(totalMp.massKg, 0, 'f', 3)
                      .arg(totalMp.inertiaAtCentroid[8], 0, 'f', 1)
                      .arg(gcsOk)
                      .arg(afterDo && afterUndo && afterRedo));
        }

        // 7. 三套工业主题（浅色 Light / 深色 Dark 爆炸剖切 / 护眼 EyeCare）复合整窗截图输出
        {
            window.sceneSelection().hoveredHit = MxGeo::SmartPickHit{};
            window.sceneSelection().selectedHits.clear();
            window.refreshPropertyAndSemanticPanels();
            window.switchUiTheme(0);
            window.setExplosionPercent(0);
            pumpEvents(5);
            const QImage shotLight = window.captureCompositeScreenshot();
            const QString lightPath = outDir.filePath(QStringLiteral("m0_light_dual_viewport.png"));
            const bool okLight = !shotLight.isNull() && shotLight.save(lightPath);

            window.switchUiTheme(1);
            window.setDualViewportVisible(true);
            window.setExplosionPercent(55);
            window.primaryViewport()->fitAll();
            window.secondaryViewport()->fitAll();
            pumpEvents(5);
            const QImage shotDark = window.captureCompositeScreenshot();
            const QString darkPath = outDir.filePath(QStringLiteral("m0_dark_exploded_section.png"));
            const bool okDark = !shotDark.isNull() && shotDark.save(darkPath);

            window.setDualViewportVisible(false);
            window.switchUiTheme(2);
            window.setExplosionPercent(25);
            window.primaryViewport()->fitAll();
            pumpEvents(5);
            const QImage shotEye = window.captureCompositeScreenshot();
            const QString eyePath = outDir.filePath(QStringLiteral("m0_eyecare_theme.png"));
            const bool okEye = !shotEye.isNull() && shotEye.save(eyePath);

            // 恢复默认浅色外观
            window.switchUiTheme(0);
            window.setExplosionPercent(0);
            window.primaryViewport()->fitAll();
            window.secondaryViewport()->fitAll();
            pumpEvents(3);

            check(QStringLiteral("07_MultiThemeCompositeScreenshots_2560x1600"),
                  okLight && okDark && okEye
                  && shotLight.size() == QSize(2560, 1600)
                  && shotDark.size() == QSize(2560, 1600)
                  && shotEye.size() == QSize(2560, 1600),
                  QStringLiteral("saved Light(%1x%2), DarkExploded(%3x%4), EyeCare(%5x%6)")
                      .arg(shotLight.width()).arg(shotLight.height())
                      .arg(shotDark.width()).arg(shotDark.height())
                      .arg(shotEye.width()).arg(shotEye.height()));
        }

        reportLines.push_back(QStringLiteral("SUMMARY: pass=%1 fail=%2").arg(passCount).arg(failCount));

        QFile reportFile(outDir.filePath(QStringLiteral("m0_smoke_report.txt")));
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
