#pragma execution_character_set("utf-8")

#include "MotionTenderClosureSelfTest.h"

#include "BaseMotionPrepare.h"
#include "IRibbonHost.h"
#include "MotionExtendedPanels.h"
#include "MotionFeaMeshExchange.h"
#include "MotionJsonBridge.h"
#include "MotionModelStore.h"
#include "MotionPanelHub.h"
#include "MotionPostSignalAnalyzer.h"
#include "NativeMotionLoadExport.h"
#include "NativeMotionSolver.h"
#include "mBrowserWindow.h"
#include "mInfoWindow.h"
#include "mMotionBatchScenarioPanel.h"
#include "mMotionCurvePanel.h"
#include "mMotionScenario.h"
#include "mMotionScenarioPanel.h"
#include "mMotionScriptAutomationPanel.h"
#include "mMotionTemplateLibraryPanel.h"
#include "mRibbonWidget.h"
#include "mTreeModel.h"
#include "mTreeView.h"
#include "mViewTreeFunction.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QCheckBox>
#include <QKeyEvent>
#include <QApplication>
#include <QLineEdit>
#include <QComboBox>
#include <QFileInfo>
#include <QImage>
#include <QLabel>
#include <QMainWindow>
#include <QTextStream>
#include <QToolButton>

#include <algorithm>
#include <cmath>

namespace MxMotionExt
{
    namespace
    {
        void pumpUiMs(int ms)
        {
            QElapsedTimer t;
            t.start();
            while (t.elapsed() < ms)
                QCoreApplication::processEvents(QEventLoop::AllEvents, 15);
        }

        bool hasEnabledRibbonButton(MechMainWindow::IRibbonHost* ribbonHost,
                                    const QString& pageName,
                                    const QString& btnText)
        {
            if (!ribbonHost)
                return false;
            auto* page = ribbonHost->createRibbonPage(pageName);
            if (!page)
                return false;
            for (auto* grp : page->groups())
            {
                if (!grp)
                    continue;
                for (auto* btn : grp->findChildren<QToolButton*>())
                {
                    if (btn && btn->text().trimmed() == btnText && btn->isEnabled())
                        return true;
                }
            }
            return false;
        }

        // 生成一根 2x1x1 块体剖分为 10 个四面体（12 个节点）的标准悬臂梁体网格
        FeaTetraMeshData buildSamplePrismTetraMesh()
        {
            FeaTetraMeshData m;
            m.vendorFormat = QStringLiteral("Abaqus");
            m.youngModulusMpa = 2.1e5;
            m.poissonRatio = 0.3;
            m.densityKgMm3 = 7.85e-6;

            // 3 个截面 x = {0, 50, 100}, y = {0, 10}, z = {0, 10} -> 3 * 4 = 12 个节点
            const double xs[3] = {0.0, 50.0, 100.0};
            const double ys[2] = {0.0, 10.0};
            const double zs[2] = {0.0, 10.0};
            int extId = 100;
            for (int ix = 0; ix < 3; ++ix)
            {
                for (int iy = 0; iy < 2; ++iy)
                {
                    for (int iz = 0; iz < 2; ++iz)
                    {
                        m.externalNodeIds.push_back(++extId);
                        m.nodesMm.push_back(xs[ix]);
                        m.nodesMm.push_back(ys[iy]);
                        m.nodesMm.push_back(zs[iz]);
                    }
                }
            }

            // 每个六面体单元剖分为 5 个共面一致的四面体，共 2 * 5 = 10 个四面体
            auto nodeAt = [](int ix, int iy, int iz) { return ix * 4 + iy * 2 + iz; };
            for (int bay = 0; bay < 2; ++bay)
            {
                const int n000 = nodeAt(bay, 0, 0);
                const int n001 = nodeAt(bay, 0, 1);
                const int n010 = nodeAt(bay, 1, 0);
                const int n011 = nodeAt(bay, 1, 1);
                const int n100 = nodeAt(bay + 1, 0, 0);
                const int n101 = nodeAt(bay + 1, 0, 1);
                const int n110 = nodeAt(bay + 1, 1, 0);
                const int n111 = nodeAt(bay + 1, 1, 1);

                const int cubeTets[5][4] = {
                    {n000, n100, n010, n001},
                    {n100, n110, n010, n111},
                    {n100, n101, n001, n111},
                    {n010, n011, n001, n111},
                    {n100, n010, n001, n111}
                };
                for (const auto& t : cubeTets)
                {
                    m.tetrahedra.push_back(t[0]);
                    m.tetrahedra.push_back(t[1]);
                    m.tetrahedra.push_back(t[2]);
                    m.tetrahedra.push_back(t[3]);
                }
            }
            return m;
        }
    } // namespace

    void runMotionTenderClosureSelfTest(
        QMainWindow* mainWindow,
        MechMainWindow::IRibbonHost* ribbonHost,
        const QString& outDir,
        const std::function<void(bool, const QString&, const QString&)>& recordCheck)
    {
        Q_UNUSED(mainWindow);
        const QString tenderDir = outDir + QStringLiteral("/tender_closure");
        QDir().mkpath(tenderDir);

        auto* hub = MotionPanelHub::instance();
        auto* infoWin = MechMainWindow::mInfoWindow::getInstance();
        auto* treeView = MechMainWindow::mBrowserWindow::getInstance()
            ? MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree()
            : nullptr;

        // =====================================================================
        // 21a. 纯运动学 (Kinematic) 与逆动力学驱动力矩/反力求解闭环 + 功能区核验
        // =====================================================================
        hub->uneditAll(false);
        MechMainWindow::mViewTreeFunction::newViewportModel();
        if (treeView)
            treeView->addModelBrowserTree();
        pumpUiMs(120);

        const bool okRibbonSolve = hasEnabledRibbonButton(ribbonHost, QStringLiteral("求解"), QStringLiteral("运动学分析"))
                                && hasEnabledRibbonButton(ribbonHost, QStringLiteral("求解"), QStringLiteral("工况库"))
                                && hasEnabledRibbonButton(ribbonHost, QStringLiteral("求解"), QStringLiteral("模板向导"));

        // 用参数化曲柄滑块模板实例化: R=60 mm, L=180 mm, m=2.0 kg, n=300 rpm (omega=1800 deg/s, 周期=0.2 s), F=-100 N
        hub->openTemplateLibraryPanel(1);
        pumpUiMs(100);
        auto* tplPanel = hub->activeTemplateLibraryPanel();
        const int tplMinW = tplPanel ? tplPanel->minimumSizeHint().width() : 999;
        QString tplErr;
        const bool okSliderTpl = tplPanel && tplPanel->instantiateBuiltinTemplate(
            MechMainWindow::mMotionTemplateLibraryPanel::BuiltinTemplateKind::SliderCrank,
            {{60.0, 180.0, 2.0, 300.0, -100.0}},
            false,
            &tplErr);
        pumpUiMs(100);

        auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        auto* md = vm ? vm->getModelData() : nullptr;
        int scenMinW = 999;
        bool kinSolvedOk = false;
        double xAt90Deg = 0.0;   // 解析真值: sqrt(180^2 - 60^2) = 169.705627 mm (@ t = 0.05 s)
        double xAt180Deg = 0.0;  // 解析真值: 180 - 60 = 120.000000 mm (@ t = 0.10 s)
        double peakDriveTorqueNmm = 0.0;
        QString kinDiag;

        if (md && okSliderTpl)
        {
            auto& rec = mxMotionRecord(md);
            // Scenario 2 在曲柄滑块模板中预置为 Kinematic
            hub->openKinematicScenario(2);
            pumpUiMs(80);
            if (QWidget* curW = infoWin ? infoWin->currentMainWidget() : nullptr)
                scenMinW = curW->minimumSizeHint().width();

            MotionOcc::NativeMotionInput kinInput;
            QString prepErr;
            if (prepareBaseNativeMotion(md, rec, 2, kinInput, prepErr))
            {
                MotionOcc::RigidResult kinRes;
                MotionOcc::SolverCallbacks cb;
                QString solveErr;
                if (MotionOcc::solveNativeMotion(kinInput, kinRes, solveErr, cb) == MotionOcc::SolveStatus::Completed)
                {
                    syncSolvedResultToScenario(md, rec, 2, kinInput, kinRes);
                    kinSolvedOk = (kinRes.frames.size() >= 100);
                    kinDiag = kinRes.diagnostics.join(QStringLiteral(" | "));

                    for (const auto& f : kinRes.frames)
                    {
                        if (std::abs(f.seconds - 0.05) < 5e-4)
                        {
                            for (const auto& bs : f.bodies)
                                if (bs.bodyId == 4) xAt90Deg = bs.positionMm[0];
                        }
                        if (std::abs(f.seconds - 0.10) < 5e-4)
                        {
                            for (const auto& bs : f.bodies)
                                if (bs.bodyId == 4) xAt180Deg = bs.positionMm[0];
                        }
                    }
                    for (const auto& ch : kinRes.channels)
                    {
                        if (ch.sourceType == QLatin1String("drives") && ch.sourceId == 1
                            && (ch.variable == QLatin1String("ActuationTorque")
                                || ch.variable == QLatin1String("ReactionTorque")))
                        {
                            for (double v : ch.values)
                                peakDriveTorqueNmm = std::max(peakDriveTorqueNmm, std::abs(v));
                        }
                    }
                }
                else
                {
                    kinDiag = QStringLiteral("solveErr=%1").arg(solveErr);
                }
            }
            else
            {
                kinDiag = QStringLiteral("prepErr=%1").arg(prepErr);
            }
        }
        else if (!tplErr.isEmpty())
        {
            kinDiag = QStringLiteral("tplErr=%1").arg(tplErr);
        }

        const double expected90 = std::sqrt(180.0 * 180.0 - 60.0 * 60.0);
        const bool okKinPos = (std::abs(xAt90Deg - expected90) < 0.08) && (std::abs(xAt180Deg - 120.0) < 0.08);
        const bool okInvDyn = (peakDriveTorqueNmm > 500.0) && std::isfinite(peakDriveTorqueNmm);
        recordCheck(
            okRibbonSolve && okSliderTpl && scenMinW <= 250 && kinSolvedOk && okKinPos && okInvDyn,
            QStringLiteral("21a.纯运动学(Kinematic)求解与逆动力学驱动力矩反求闭环"),
            QStringLiteral("功能区入口=%1, 模板=%2, 窄宽=%3px, 运动学求解=%4, 90°位移=%5(真值%6)mm, 180°位移=%7(真值120.00)mm, 逆动力学峰值驱动力矩=%8 N·mm [%9]")
                .arg(okRibbonSolve)
                .arg(okSliderTpl)
                .arg(scenMinW)
                .arg(kinSolvedOk)
                .arg(xAt90Deg, 0, 'f', 3)
                .arg(expected90, 0, 'f', 3)
                .arg(xAt180Deg, 0, 'f', 3)
                .arg(peakDriveTorqueNmm, 0, 'f', 1)
                .arg(kinDiag.left(120)));

        // =====================================================================
        // 21b. 多工况派生、批量排队求解与多工况曲线同屏叠加对比闭环
        // =====================================================================
        hub->openBatchScenarioPanel(0);
        pumpUiMs(100);
        auto* batchPanel = hub->activeBatchScenarioPanel();
        const int batchMinW = batchPanel ? batchPanel->minimumSizeHint().width() : 999;
        int clonedScenId = -1;
        int batchSolvedCnt = 0;
        int overlayPlottedCnt = 0;
        QString batchErr, cmpErr, imgErr, csvErr;
        const QString multiSvgPath = tenderDir + QStringLiteral("/multi_scenario_compare.svg");
        const QString multiCsvPath = tenderDir + QStringLiteral("/multi_scenario_summary.csv");
        bool okBatchSolve = false;
        bool okMultiCompare = false;
        bool okMultiExports = false;

        if (batchPanel)
        {
            clonedScenId = batchPanel->cloneScenarioWithOverrides(
                1, QStringLiteral("曲柄滑块粗步长动力学派生工况"), QStringLiteral("Dynamic"), 0.4, 0.0025);
            okBatchSolve = (clonedScenId > 2)
                        && batchPanel->runBatchSolve({1, 2, clonedScenId}, &batchSolvedCnt, &batchErr)
                        && (batchSolvedCnt == 3);
            okMultiCompare = batchPanel->compareChannelAcrossScenarios(QString(), {1, 2, clonedScenId}, &overlayPlottedCnt, &cmpErr)
                          && (overlayPlottedCnt == 3);
            okMultiExports = batchPanel->exportComparisonImage(multiSvgPath, QSize(1600, 960), &imgErr)
                          && batchPanel->exportComparisonSummaryCsv(multiCsvPath, &csvErr)
                          && (QFileInfo(multiSvgPath).size() > 1024)
                          && (QFileInfo(multiCsvPath).size() > 120);
        }

        recordCheck(
            batchMinW <= 250 && okBatchSolve && okMultiCompare && okMultiExports,
            QStringLiteral("21b.多工况派生、批量排队求解与多工况曲线同屏对比闭环"),
            QStringLiteral("窄宽=%1px, 派生ID=%2, 批量完成=%3/3(%4), 同屏对比曲线数=%5, 矢量SVG=%6B, 统计CSV=%7B")
                .arg(batchMinW)
                .arg(clonedScenId)
                .arg(batchSolvedCnt)
                .arg(batchErr.isEmpty() ? QStringLiteral("ok") : batchErr)
                .arg(overlayPlottedCnt)
                .arg(QFileInfo(multiSvgPath).size())
                .arg(QFileInfo(multiCsvPath).size()));

        // =====================================================================
        // 21c. 曲线统计结果表、试验CSV同图误差对比、瞬态FFT频谱噪声级与报告导出闭环
        // =====================================================================
        const bool okRibbonPost = hasEnabledRibbonButton(ribbonHost, QStringLiteral("运动结果"), QStringLiteral("多工况对比"))
                               && hasEnabledRibbonButton(ribbonHost, QStringLiteral("运动结果"), QStringLiteral("频谱分析"))
                               && hasEnabledRibbonButton(ribbonHost, QStringLiteral("运动结果"), QStringLiteral("Excel 接口"))
                               && hasEnabledRibbonButton(ribbonHost, QStringLiteral("运动结果"), QStringLiteral("MATLAB 接口"))
                               && hasEnabledRibbonButton(ribbonHost, QStringLiteral("运动结果"), QStringLiteral("分析报告"))
                               && hasEnabledRibbonButton(ribbonHost, QStringLiteral("振动耐久"), QStringLiteral("试验数据关联"));

        hub->openCurvePanel(1);
        pumpUiMs(120);
        auto* curvePanel = hub->activeCurvePanel();
        const int curveMinW = curvePanel ? curvePanel->minimumSizeHint().width() : 999;
        const auto stats = curvePanel ? curvePanel->currentVisibleStatistics() : QVector<CurveStatisticalSummary>{};
        const bool okStats = (stats.size() >= 2) && (stats[0].sampleCount >= 100)
                          && (std::abs(stats[0].peakToPeak - 120.0) < 0.5);

        // 构造一条带微幅实测噪声 (0.25 mm) 的外部试验位移 CSV 文件并同图对比
        const QString expCsvPath = tenderDir + QStringLiteral("/slider_bench_test.csv");
        {
            QFile ef(expCsvPath);
            if (ef.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
            {
                QTextStream ts(&ef);
                ts.setCodec("UTF-8");
                ts << "Time_s,SliderDisp_Exp_mm\n";
                const double R = 60.0, L = 180.0, omega = 10.0 * 3.14159265358979323846;
                for (int i = 0; i <= 200; ++i)
                {
                    const double t = 0.002 * i;
                    const double th = omega * t;
                    const double xTrue = R * std::cos(th) + std::sqrt(L * L - R * R * std::sin(th) * std::sin(th));
                    const double xExp = xTrue + 0.25 * std::sin(3.0 * th);
                    ts << QString::number(t, 'f', 4) << "," << QString::number(xExp, 'f', 5) << "\n";
                }
                ef.close();
            }
        }

        TestDataComparisonResult testCmp;
        FftVibroAcousticResult fftRes;
        QString testErr, fftErr, htmlErr, pdfErr;
        const bool okTestCsv = curvePanel && curvePanel->importTestCsvAndOverlay(expCsvPath, 0, 1, &testCmp, &testErr)
                            && testCmp.valid && (testCmp.rmse < 0.5) && (testCmp.correlationR > 0.999);

        // 对第 2 条曲线（滑块加速度X：300 rpm = 5 Hz 基频 + 10 Hz 二倍频非线性谐波）执行 FFT 频谱与辐射噪声级评估
        auto* target = curvePanel ? curvePanel->findChild<QComboBox*>("motionSignalTargetCombo") : nullptr;
        auto* sound = curvePanel ? curvePanel->findChild<QCheckBox*>("motionSoundEstimate") : nullptr;
        if (target && target->count()>=2) target->setCurrentIndex(1);
        const bool optIn = target && target->currentIndex()==1 && sound && !sound->isHidden() && !sound->isChecked();
        if (optIn) sound->setChecked(true);
        // 401 点包含重复周期端点。最低主频格 4.9875 Hz 落在估算频带之外，只给频谱。
        FftVibroAcousticResult withEnd;
        const bool onBoundary = optIn && curvePanel->plotActiveCurveFftSpectrum(-1,&withEnd,&fftErr)
            && withEnd.valid && !withEnd.hasSoundEstimate && !withEnd.dominantPeaks.isEmpty()
            && withEnd.resampledCount==401 && withEnd.dominantPeaks.first().freqHz<5.;
        // 取 [0, 0.4) 的两个完整周期，按实际采样时间跳过末端重复点。
        auto* end = curvePanel ? curvePanel->findChild<QLineEdit*>("motionCurveTimeEnd") : nullptr;
        if (end) {
            end->setFocus();
            end->selectAll();
            end->insert(QStringLiteral("0.399"));
            QKeyEvent enter(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier,"\r");
            QApplication::sendEvent(end,&enter);
            pumpUiMs(60);
        }
        if (target && target->count()>=2) target->setCurrentIndex(1);
        if (sound && !sound->isHidden()) sound->setChecked(true);
        const bool okFft = onBoundary && end && curvePanel->plotActiveCurveFftSpectrum(-1, &fftRes, &fftErr)
                        && fftRes.valid && fftRes.resampledCount==400 && !fftRes.dominantPeaks.isEmpty()
                        && (std::abs(fftRes.dominantPeaks.first().freqHz - 5.0) < 0.35)
                        && std::isfinite(fftRes.vibLevelDb) && (fftRes.vibLevelDb > 40.0)
                        && fftRes.hasSoundEstimate && std::isfinite(fftRes.soundPressureDba);

        const QString reportHtmlPath = tenderDir + QStringLiteral("/slider_crank_report.html");
        const QString reportPdfPath = tenderDir + QStringLiteral("/slider_crank_report.pdf");
        const bool okHtmlReport = curvePanel && curvePanel->exportScenarioAnalysisReport(reportHtmlPath, &htmlErr)
                               && (QFileInfo(reportHtmlPath).size() > 4096);
        const bool okPdfReport = curvePanel && curvePanel->exportScenarioAnalysisReport(reportPdfPath, &pdfErr)
                              && (QFileInfo(reportPdfPath).size() > 2048);
        bool pdfMagicOk = false;
        {
            QFile pf(reportPdfPath);
            if (pf.open(QIODevice::ReadOnly))
                pdfMagicOk = pf.read(8).startsWith("%PDF-");
        }

        recordCheck(
            okRibbonPost && curveMinW <= 250 && okStats && okTestCsv && okFft && okHtmlReport && okPdfReport && pdfMagicOk,
            QStringLiteral("21c.曲线统计表、试验CSV对齐对比、FFT频谱噪声级与HTML/PDF分析报告闭环"),
            QStringLiteral("功能区=%1, 窄宽=%2px, 行程峰峰值=%3mm, 试验RMSE=%4(R=%5), 两周期基频=%6Hz(La=%7dB, 估算声压级=%8dB(A)), HTML=%9B, PDF=%10B(magic=%11)")
                .arg(okRibbonPost)
                .arg(curveMinW)
                .arg(stats.isEmpty() ? 0.0 : stats[0].peakToPeak, 0, 'f', 2)
                .arg(testCmp.rmse, 0, 'f', 4)
                .arg(testCmp.correlationR, 0, 'f', 5)
                .arg(fftRes.dominantPeaks.isEmpty() ? 0.0 : fftRes.dominantPeaks.first().freqHz, 0, 'f', 2)
                .arg(fftRes.vibLevelDb, 0, 'f', 1)
                .arg(fftRes.soundPressureDba, 0, 'f', 1)
                .arg(QFileInfo(reportHtmlPath).size())
                .arg(QFileInfo(reportPdfPath).size())
                .arg(pdfMagicOk));

        // =====================================================================
        // 21d. 自研与主流有限元双向接口 (MxSim .mx / Abaqus INP / ANSYS CDB / Nastran BDF) 闭环
        // =====================================================================
        const bool okRibbonFea = hasEnabledRibbonButton(ribbonHost, QStringLiteral("柔性体"), QStringLiteral("MxSim 接口"))
                              && hasEnabledRibbonButton(ribbonHost, QStringLiteral("柔性体"), QStringLiteral("INP 接口"))
                              && hasEnabledRibbonButton(ribbonHost, QStringLiteral("柔性体"), QStringLiteral("CDB 接口"))
                              && hasEnabledRibbonButton(ribbonHost, QStringLiteral("柔性体"), QStringLiteral("BDF 接口"))
                              && hasEnabledRibbonButton(ribbonHost, QStringLiteral("运动结果"), QStringLiteral("MxSim 载荷导出"))
                              && !hasEnabledRibbonButton(ribbonHost, QStringLiteral("运动结果"), QStringLiteral("导入特征工况载荷"));

        // 核验“有限元模型与结果接口”四个按钮拥有各自独立非空的区分图标，并后台抓取 Ribbon 分组截图
        bool okDistinctFeaIcons = false;
        if (auto* flexPage = ribbonHost ? ribbonHost->createRibbonPage(QStringLiteral("柔性体")) : nullptr)
        {
            const QStringList feaLabels{
                QStringLiteral("MxSim 接口"),
                QStringLiteral("INP 接口"),
                QStringLiteral("CDB 接口"),
                QStringLiteral("BDF 接口")
            };
            QVector<QImage> iconImgs;
            for (auto* grp : flexPage->groups())
            {
                if (!grp) continue;
                bool matchedGrp = false;
                for (const QString& lb : feaLabels)
                {
                    for (auto* btn : grp->findChildren<QToolButton*>())
                    {
                        if (btn && btn->text().trimmed() == lb && !btn->icon().isNull())
                        {
                            const QImage img = btn->icon().pixmap(32, 32).toImage();
                            if (!img.isNull() && img.width() > 0)
                            {
                                iconImgs.push_back(img);
                                matchedGrp = true;
                            }
                            break;
                        }
                    }
                }
                if (matchedGrp)
                    grp->grab().save(tenderDir + QStringLiteral("/ribbon_fea_interfaces_group.png"));
            }
            if (iconImgs.size() == 4)
            {
                okDistinctFeaIcons = true;
                for (int i = 0; i < 4; ++i)
                    for (int j = i + 1; j < 4; ++j)
                        if (iconImgs[i] == iconImgs[j])
                            okDistinctFeaIcons = false;
            }
        }

        // 核验“运动副与约束”页全部 21 个按钮均挂载各自独立的统一风格矢量 SVG 图标，并抓取整页截图
        bool okJointPageIcons = false;
        if (auto* jointPage = ribbonHost ? ribbonHost->createRibbonPage(QStringLiteral("运动副与约束")) : nullptr)
        {
            QVector<QImage> jImgs;
            int grpIdx = 0;
            for (auto* grp : jointPage->groups())
            {
                if (!grp) continue;
                grp->grab().save(tenderDir + QStringLiteral("/ribbon_joints_group_%1.png").arg(++grpIdx));
                for (auto* btn : grp->findChildren<QToolButton*>())
                {
                    if (!btn || btn->text().trimmed().isEmpty())
                        continue;
                    const QImage img = btn->icon().pixmap(32, 32).toImage();
                    if (!img.isNull() && img.width() > 0)
                        jImgs.push_back(img);
                }
            }
            jointPage->grab().save(tenderDir + QStringLiteral("/ribbon_joints_full_page.png"));
            if (jImgs.size() >= 20)
            {
                okJointPageIcons = true;
                for (int i = 0; i < jImgs.size(); ++i)
                    for (int j = i + 1; j < jImgs.size(); ++j)
                        if (jImgs[i] == jImgs[j])
                            okJointPageIcons = false;
            }
        }

        // 核验“连接与力元”页的按钮均挂载各自独立的统一风格矢量 SVG 图标，并抓取各组截图
        bool okForcePageIcons = false;
        if (auto* forcePage = ribbonHost ? ribbonHost->createRibbonPage(QStringLiteral("连接与力元")) : nullptr)
        {
            QVector<QImage> fImgs;
            int grpIdx = 0;
            for (auto* grp : forcePage->groups())
            {
                if (!grp) continue;
                grp->grab().save(tenderDir + QStringLiteral("/ribbon_forces_group_%1.png").arg(++grpIdx));
                for (auto* btn : grp->findChildren<QToolButton*>())
                {
                    if (!btn || btn->text().trimmed().isEmpty())
                        continue;
                    const QImage img = btn->icon().pixmap(32, 32).toImage();
                    if (!img.isNull() && img.width() > 0)
                        fImgs.push_back(img);
                }
            }
            if (fImgs.size() >= 26)
            {
                okForcePageIcons = true;
                for (int i = 0; i < fImgs.size(); ++i)
                    for (int j = i + 1; j < fImgs.size(); ++j)
                        if (fImgs[i] == fImgs[j])
                            okForcePageIcons = false;
            }
        }

        bool okLoadMx = false, okCaseMx = false, okLoadInp = false, okLoadCdb = false, okLoadBdf = false;
        if (md)
        {
            auto& rec = mxMotionRecord(md);
            const auto itRes = rec.solvedResults.find(1);
            const auto itInp = rec.solvedInputs.find(1);
            if (itRes != rec.solvedResults.end() && itRes->second && itInp != rec.solvedInputs.end() && itInp->second)
            {
                MotionOcc::NativeLoadExportOptions opts;
                opts.nodeId = 105;
                opts.frames = MotionOcc::NativeLoadFrames::Maximum;

                QString e0, eCaseMx, e1, e2, e3;
                const QString pMx = tenderDir + QStringLiteral("/joint_load_mxsim.mx");
                const QString pCaseMx = tenderDir + QStringLiteral("/coupler_static_cases.mx");
                const QString pInp = tenderDir + QStringLiteral("/joint_load_abaqus.inp");
                const QString pCdb = tenderDir + QStringLiteral("/joint_load_ansys.cdb");
                const QString pBdf = tenderDir + QStringLiteral("/joint_load_nastran.bdf");

                opts.format = MotionOcc::NativeLoadFormat::MxSimMx;
                if (MotionOcc::exportNativeLoads(pMx, *itInp->second, *itRes->second, {QStringLiteral("joints"), 1}, opts, e0))
                {
                    QFile f(pMx);
                    if (f.open(QIODevice::ReadOnly))
                    {
                        const QByteArray txt = f.readAll();
                        okLoadMx = txt.contains("*implicit_analysis")
                                && txt.contains("*subcase, name = \"MB_")
                                && txt.contains("*analysis, type = linearstatic, inrel = -2")
                                && txt.contains("*nodalload, type = force")
                                && txt.contains("105, 1,")
                                && txt.contains("*end*");
                    }
                }

                // 传力连杆 (bodyId=3, 连接圆柱铰 2 与球铰 3) 跨软件多工况 .mx 静力卡片导出核验
                MotionOcc::NativeLoadCaseOptions lcOpts;
                lcOpts.analysisBodyId = 3;
                lcOpts.jointIds = {2, 3};
                lcOpts.peaksPerSignal = 2;
                lcOpts.synchronized = true;
                if (MotionOcc::exportNativeLoadCasesMx(pCaseMx, *itInp->second, *itRes->second, lcOpts, 900001, eCaseMx))
                {
                    QFile f(pCaseMx);
                    if (f.open(QIODevice::ReadOnly))
                    {
                        const QByteArray txt = f.readAll();
                        okCaseMx = txt.contains("*implicit_analysis")
                                && txt.contains("*analysis, type = linearstatic, inrel = -2")
                                && txt.contains("*node")
                                && txt.contains("900001,")
                                && txt.contains("*nodalload, type = force")
                                && txt.contains("*nodalload, type = moment")
                                && txt.contains("*end*");
                    }
                }

                opts.format = MotionOcc::NativeLoadFormat::AbaqusInp;
                if (MotionOcc::exportNativeLoads(pInp, *itInp->second, *itRes->second, {QStringLiteral("joints"), 1}, opts, e1))
                {
                    QFile f(pInp);
                    if (f.open(QIODevice::ReadOnly))
                    {
                        const QByteArray txt = f.readAll();
                        okLoadInp = txt.contains("*STEP") && txt.contains("*CLOAD") && txt.contains("105, 1,");
                    }
                }

                opts.format = MotionOcc::NativeLoadFormat::AnsysCdb;
                if (MotionOcc::exportNativeLoads(pCdb, *itInp->second, *itRes->second, {QStringLiteral("joints"), 1}, opts, e2))
                {
                    QFile f(pCdb);
                    if (f.open(QIODevice::ReadOnly))
                    {
                        const QByteArray txt = f.readAll();
                        okLoadCdb = txt.contains("/SOLU") && txt.contains("F,105,FX,") && txt.contains("LSWRITE,1");
                    }
                }

                opts.format = MotionOcc::NativeLoadFormat::NastranBdf;
                if (MotionOcc::exportNativeLoads(pBdf, *itInp->second, *itRes->second, {QStringLiteral("joints"), 1}, opts, e3))
                {
                    QFile f(pBdf);
                    if (f.open(QIODevice::ReadOnly))
                    {
                        const QByteArray txt = f.readAll();
                        okLoadBdf = txt.contains("FORCE,") && txt.contains(",105,0,");
                    }
                }
            }
        }

        // 四面体有限元体网格四格式 (MxSim .mx / Abaqus .inp / ANSYS .cdb / Nastran .bdf) 往返与绑定自动柔性体核验
        const FeaTetraMeshData srcMesh = buildSamplePrismTetraMesh();
        const QString meshMx = tenderDir + QStringLiteral("/flex_beam.mx");
        const QString meshInp = tenderDir + QStringLiteral("/flex_beam.inp");
        const QString meshCdb = tenderDir + QStringLiteral("/flex_beam.cdb");
        const QString meshBdf = tenderDir + QStringLiteral("/flex_beam.bdf");
        FeaTetraMeshData parsedMx, parsedInp, parsedCdb, parsedBdf;
        QString mErr;
        const bool okMeshRoundtrip = MotionFeaMeshExchange::exportFeaTetraMesh(meshMx, srcMesh, QStringLiteral("MxSim"), &mErr)
                                  && MotionFeaMeshExchange::exportFeaTetraMesh(meshInp, srcMesh, QStringLiteral("Abaqus"), &mErr)
                                  && MotionFeaMeshExchange::exportFeaTetraMesh(meshCdb, srcMesh, QStringLiteral("ANSYS"), &mErr)
                                  && MotionFeaMeshExchange::exportFeaTetraMesh(meshBdf, srcMesh, QStringLiteral("Nastran"), &mErr)
                                  && MotionFeaMeshExchange::importFeaTetraMesh(meshMx, parsedMx, &mErr)
                                  && MotionFeaMeshExchange::importFeaTetraMesh(meshInp, parsedInp, &mErr)
                                  && MotionFeaMeshExchange::importFeaTetraMesh(meshCdb, parsedCdb, &mErr)
                                  && MotionFeaMeshExchange::importFeaTetraMesh(meshBdf, parsedBdf, &mErr)
                                  && (parsedMx.nodeCount() == 12 && parsedMx.elementCount() == 10)
                                  && (parsedInp.nodeCount() == 12 && parsedInp.elementCount() == 10)
                                  && (parsedCdb.nodeCount() == 12 && parsedCdb.elementCount() == 10)
                                  && (parsedBdf.nodeCount() == 12 && parsedBdf.elementCount() == 10);

        int boundFlexId = -1;
        if (md && okMeshRoundtrip)
        {
            auto& rec = mxMotionRecord(md);
            boundFlexId = MotionFeaMeshExchange::bindFeaMeshToAutoFlexBody(md, rec, parsedMx, 3, 6, QString(), &mErr);
        }

        recordCheck(
            okRibbonFea && okDistinctFeaIcons && okJointPageIcons && okForcePageIcons && okLoadMx && okCaseMx && okLoadInp && okLoadCdb && okLoadBdf && okMeshRoundtrip && boundFlexId > 0,
            QStringLiteral("21d.自研与主流有限元双向接口(MxSim .mx / Abaqus INP / ANSYS CDB / Nastran BDF)闭环"),
            QStringLiteral("功能区纯净=%1, 区分图标(有限元=%2,运动副=%3,连接力元=%4), 载荷卡片(MX=%5,多工况MX=%6,INP=%7,CDB=%8,BDF=%9), 体网格四格式互导=%10, 绑定柔体ID=%11")
                .arg(okRibbonFea)
                .arg(okDistinctFeaIcons)
                .arg(okJointPageIcons)
                .arg(okForcePageIcons)
                .arg(okLoadMx)
                .arg(okCaseMx)
                .arg(okLoadInp)
                .arg(okLoadCdb)
                .arg(okLoadBdf)
                .arg(okMeshRoundtrip)
                .arg(boundFlexId));

        // =====================================================================
        // 21e. 精密齿轮传动参数化模型库复用与定制开发脚本控制台/Python导出闭环
        // =====================================================================
        const bool okRibbonAuto = hasEnabledRibbonButton(ribbonHost, QStringLiteral("传动"), QStringLiteral("齿轮传动模板"))
                               && hasEnabledRibbonButton(ribbonHost, QStringLiteral("自动化"), QStringLiteral("脚本控制台"))
                               && hasEnabledRibbonButton(ribbonHost, QStringLiteral("自动化"), QStringLiteral("参数表"))
                               && hasEnabledRibbonButton(ribbonHost, QStringLiteral("自动化"), QStringLiteral("批量求解"));

        hub->openTemplateLibraryPanel(2);
        pumpUiMs(80);
        tplPanel = hub->activeTemplateLibraryPanel();
        QString gearErr, libErr, pyErr, scriptErr;
        QString savedLibFile;
        const bool okGearRackTpl = tplPanel && tplPanel->instantiateBuiltinTemplate(
            MechMainWindow::mMotionTemplateLibraryPanel::BuiltinTemplateKind::PrecisionGearRackDrive,
            {{1200.0, 3.5, 18.0, -120.0, 8500.0}},
            false,
            &gearErr);
        const bool okPlanetaryTpl = tplPanel && tplPanel->instantiateBuiltinTemplate(
            MechMainWindow::mMotionTemplateLibraryPanel::BuiltinTemplateKind::PlanetaryGearReducer,
            {{18.0, 27.0, 2.0, 600.0, -5000.0}},
            false,
            &gearErr);
        const bool okLibSaveLoad = tplPanel
                                && tplPanel->saveCurrentModelToLibrary(QStringLiteral("自检_精密行星齿轮减速器"), &savedLibFile, &libErr)
                                && QFileInfo::exists(savedLibFile)
                                && tplPanel->loadModelFromLibraryFile(savedLibFile, &libErr);

        hub->openScriptAutomationPanel(0);
        pumpUiMs(100);
        auto* autoPanel = hub->activeScriptAutomationPanel();
        const int autoMinW = autoPanel ? autoPanel->minimumSizeHint().width() : 999;

        const QString autoLoadInp = tenderDir + QStringLiteral("/planetary_script_load.inp");
        const QString autoReportPdf = tenderDir + QStringLiteral("/planetary_script_report.pdf");
        const QString autoPyPath = tenderDir + QStringLiteral("/mxsim_planetary_batch.py");
        const QString scriptCommands = QStringLiteral(
            "# 参数化改写行星架负载扭矩并批量求解导出\n"
            "set vectorForces.1.magnitude = -3600\n"
            "solve all\n"
            "export_loads 1 inp 1 301 %1\n"
            "export_report 1 %2")
            .arg(autoLoadInp, autoReportPdf);

        QStringList scriptLogs;
        const bool okScriptRun = autoPanel
                              && autoPanel->executeAutomationScript(scriptCommands, &scriptLogs, &scriptErr)
                              && (QFileInfo(autoLoadInp).size() > 128)
                              && (QFileInfo(autoReportPdf).size() > 2048);
        const bool okPyExport = autoPanel
                             && autoPanel->exportPythonBatchScript(autoPyPath, &pyErr)
                             && (QFileInfo(autoPyPath).size() > 512);

        recordCheck(
            okRibbonAuto && tplMinW <= 250 && autoMinW <= 250
                && okGearRackTpl && okPlanetaryTpl && okLibSaveLoad && okScriptRun && okPyExport,
            QStringLiteral("21e.参数化精密传动模型库复用与定制开发脚本控制台/Python导出闭环"),
            QStringLiteral("功能区=%1, 窄宽(模板=%2px,脚本=%3px), 齿轮齿条=%4, 行星减速器=%5(%6), 模型库存取=%7, 脚本批处理=%8(%9), PythonSDK=%10B")
                .arg(okRibbonAuto)
                .arg(tplMinW)
                .arg(autoMinW)
                .arg(okGearRackTpl)
                .arg(okPlanetaryTpl)
                .arg(gearErr.isEmpty() ? QStringLiteral("ok") : gearErr)
                .arg(okLibSaveLoad)
                .arg(okScriptRun)
                .arg(scriptErr.isEmpty() ? QStringLiteral("ok") : scriptErr)
                .arg(QFileInfo(autoPyPath).size()));

        // =====================================================================
        // 21f. 模型树部件子节点属性面板纯净性校验（保留可见/透明度/颜色，无截面属性与材料残留）
        // =====================================================================
        bool okPartInfoPanel = false;
        QStringList visibleGeoLabels;
        if (auto* infoWin = MechMainWindow::mInfoWindow::getInstance())
        {
            int samplePartId = 1;
            if (auto* curVm = MechPreData::mViewportModelManager::getInstance()
                    ? MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel() : nullptr)
            {
                if (auto* curMd = curVm->getModelData())
                {
                    const auto pids = curMd->getAllPhyID(MxFunctions::Physical_Part);
                    if (!pids.empty())
                        samplePartId = pids.front();
                }
            }
            infoWin->createGeoInfo(MxFunctions::ModelChildItem, {samplePartId});
            if (auto* tree = MechMainWindow::mBrowserWindow::getInstance()
                    ? MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree() : nullptr)
            {
                if (auto* tm = tree->getTreeModel())
                {
                    if (auto* partTreeItem = tm->getChildrenItem(MxFunctions::ModelChildItem, samplePartId))
                        tree->selectedItem(partTreeItem);
                }
            }
            pumpUiMs(120);
            if (QWidget* geoPanel = infoWin->mainWidget())
            {
                for (auto* lbl : geoPanel->findChildren<QLabel*>())
                {
                    if (lbl && lbl->isVisible())
                    {
                        const QString t = lbl->text().trimmed();
                        if (!t.isEmpty())
                            visibleGeoLabels << t;
                    }
                }
                const bool hasCoreSettings = visibleGeoLabels.contains(QStringLiteral("可见"))
                                          && visibleGeoLabels.contains(QStringLiteral("透明度"))
                                          && visibleGeoLabels.contains(QStringLiteral("颜色"));
                const bool noStructResidue = !visibleGeoLabels.contains(QStringLiteral("截面属性"))
                                          && !visibleGeoLabels.contains(QStringLiteral("材料"));
                const QString shotPath = tenderDir + QStringLiteral("/part_geoinfo_panel.png");
                geoPanel->grab().save(shotPath);
                okPartInfoPanel = hasCoreSettings && noStructResidue && QFileInfo::exists(shotPath);
            }
        }
        recordCheck(
            okPartInfoPanel,
            QStringLiteral("21f.模型树部件属性面板移除截面属性与材料残留校验"),
            QStringLiteral("可见标签=[%1]").arg(visibleGeoLabels.join(QStringLiteral(", "))));
    }
} // namespace MxMotionExt
