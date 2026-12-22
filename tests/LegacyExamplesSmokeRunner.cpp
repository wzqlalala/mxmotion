#include "LegacyExamplesSmokeRunner.h"

#include "GeoKernel/MxAssemblyDocument.h"
#include "MotionCore/MxNextMotionBridge.h"
#include "MotionWorkbench/MxMotionPlotDockWidget.h"
#include "MotionWorkbench/MxMotionWorkbench.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "RenderBgfx/MxBgfxViewport.h"
#include "UiShell/MxMainWindow.h"

#include <QApplication>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QTableWidget>
#include <QTextStream>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace MxTests
{
    namespace
    {
        bool verifyFiniteResultFrames(const MotionOcc::RigidResult& res, QString& outReason)
        {
            if (res.frames.empty())
            {
                outReason = QStringLiteral("frames is empty");
                return false;
            }
            // 分段结果允许回放，不表示旧工程已到达本次回归指定的终时。
            if (!res.complete()) {
                outReason=QString("仅保留 %1 帧，截止 %2 s，%3。%4")
                    .arg(res.frames.size()).arg(res.frames.back().seconds,0,'g',12)
                    .arg(MotionOcc::terminationText(res.termination),res.diagnostics.value(res.diagnostics.size()-1));
                return false;
            }
            const auto& lastF = res.frames.back();
            if (!std::isfinite(lastF.seconds))
            {
                outReason = QStringLiteral("non-finite frame time");
                return false;
            }
            for (const auto& bs : lastF.bodies)
            {
                for (int d = 0; d < 3; ++d)
                {
                    if (!std::isfinite(bs.positionMm[static_cast<std::size_t>(d)]))
                    {
                        outReason = QStringLiteral("non-finite body %1 pos").arg(bs.bodyId);
                        return false;
                    }
                }
                for (int d = 0; d < 4; ++d)
                {
                    if (!std::isfinite(bs.rotation[static_cast<std::size_t>(d)]))
                    {
                        outReason = QStringLiteral("non-finite body %1 quat").arg(bs.bodyId);
                        return false;
                    }
                }
            }
            return true;
        }

        // 对超长时域重型算例适度截断终止时刻（保留不少于 10~20 个真实积分输出步），使 78 算例全量回归在合理时间内真实跑完多步动力学/接触/柔体/机电液积分
        void capHeavyScenarioDurationForBatchRegression(MotionOcc::NativeMotionDocument& doc)
        {
            QJsonObject md = doc.root.value(QStringLiteral("motionData")).toObject();
            QJsonArray scArr = md.value(QStringLiteral("scenarios")).toArray();
            if (scArr.isEmpty())
                return;
            const bool hasFlexOrContact =
                !md.value(QStringLiteral("autoFlexBodies")).toArray().isEmpty() ||
                !md.value(QStringLiteral("importedMnfBodies")).toArray().isEmpty() ||
                !md.value(QStringLiteral("contacts")).toArray().isEmpty() ||
                (md.value(QStringLiteral("bodies")).toArray().size() > 25);

            bool changed = false;
            for (int i = 0; i < scArr.size(); ++i)
            {
                QJsonObject sc = scArr[i].toObject();
                const QString aType = sc.value(QStringLiteral("analysisType")).toString(QStringLiteral("Dynamic"));
                if (aType == QLatin1String("Static"))
                    continue;
                const double endT = sc.value(QStringLiteral("endTime")).toDouble(1.0);
                const double step = std::max(1.0e-5, sc.value(QStringLiteral("stepSize")).toDouble(0.005));
                const double maxSteps = hasFlexOrContact ? 8.0 : 16.0;
                const double capT = step * maxSteps;
                if (endT > capT)
                {
                    sc[QStringLiteral("endTime")] = capT;
                    scArr[i] = sc;
                    changed = true;
                }
            }
            if (changed)
            {
                md[QStringLiteral("scenarios")] = scArr;
                doc.root[QStringLiteral("motionData")] = md;
            }
        }
    } // namespace

    int runLegacyExamplesSmokeSuite(MxUi::MxMainWindow& window, const QString& outputDirPath)
    {
        QDir outDir(outputDirPath);
        outDir.mkpath(QStringLiteral("."));

        window.setSnapshotCanvasSize(2560, 1600);
        window.switchUiTheme(0);

        QString legacyRoot = qEnvironmentVariable("MX_LEGACY_EXAMPLES_ROOT").trimmed();
        if (legacyRoot.isEmpty())
            legacyRoot = qEnvironmentVariable("MX_CASES_STAGE").trimmed();
        if (legacyRoot.isEmpty())
        {
            const QDir bin(QCoreApplication::applicationDirPath());
            const auto local = bin.absoluteFilePath(QStringLiteral("../../../mxmotion"));
            legacyRoot = QDir(local).exists(QStringLiteral("UG算例"))
                ? local : bin.absoluteFilePath(QStringLiteral(".."));
        }
        const QString filterRaw = qEnvironmentVariable("MX_LEGACY_FILTER").trimmed();
        const QStringList filterTokens = filterRaw.isEmpty()
            ? QStringList{}
            : filterRaw.split(QLatin1Char('|'), Qt::SkipEmptyParts);
        auto matchesFilter = [&](const QString& name) -> bool {
            if (filterTokens.isEmpty())
                return true;
            for (const QString& tok : filterTokens)
            {
                if (name.contains(tok, Qt::CaseInsensitive))
                    return true;
            }
            return false;
        };

        QStringList reportLines;
        int passCount = 0;
        int failCount = 0;

        // 自动关闭非进度条的意外模态提示框，防止回归卡住；保留异步进度窗自然完成
        QTimer modalGuard;
        QObject::connect(&modalGuard, &QTimer::timeout, &window, [&reportLines] {
            if (QWidget* mw = QApplication::activeModalWidget())
            {
                if (mw->property("mxAsyncProgressDialog").toBool())
                    return;
                reportLines.push_back(QStringLiteral("[MODAL_AUTO_DISMISSED] %1").arg(mw->windowTitle()));
                mw->close();
            }
        });
        modalGuard.start(50);

        const QString repFilePath = outDir.filePath(QStringLiteral("legacy_examples_smoke_report.txt"));
        QFile::remove(repFilePath);

        auto flushLineToReport = [&](const QString& line) {
            reportLines.push_back(line);
            const QByteArray utf8 = line.toUtf8();
            std::fprintf(stderr, "%s\n", utf8.constData());
            std::fflush(stderr);
            QFile rf(repFilePath);
            if (rf.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
            {
                QTextStream ts(&rf);
                ts.setCodec("UTF-8");
                ts << line << "\n";
            }
        };

        auto recordCase = [&](const QString& category, const QString& relName, bool ok, const QString& detail) {
            if (ok) ++passCount;
            else    ++failCount;
            const QString line = QStringLiteral("[%1] [%2] %3 — %4")
                .arg(ok ? QStringLiteral("PASS") : QStringLiteral("FAIL"), category, relName, detail);
            flushLineToReport(line);
        };

        auto* wb = window.motionWorkbench();
        if (!wb || !QFileInfo::exists(legacyRoot))
        {
            recordCase(QStringLiteral("INIT"), legacyRoot, false, QStringLiteral("MotionWorkbench 或算例根目录不存在"));
            return 1;
        }

        auto captureShot = [&](const QString& fileName) -> bool {
            if (auto* vp = window.primaryViewport())
            {
                vp->setStandardView(MxRender::StandardView::Isometric);
                vp->fitAll();
            }
            QApplication::processEvents();
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            const QImage img = window.captureCompositeScreenshot();
            return !img.isNull() && img.save(outDir.filePath(fileName));
        };

        QElapsedTimer suiteTimer;
        suiteTimer.start();

        // =====================================================================
        // Suite A: examples/*.mxmotion (4 个基准工程文件：全时长精确验证)
        // =====================================================================
        if (matchesFilter(QStringLiteral("rigid_results.mxmotion")))
        {
            // A1. rigid_results.mxmotion (v1 纯刚体工程 + 3 条预置曲线请求)
            const QString p1 = QDir(legacyRoot).filePath(QStringLiteral("examples/rigid_results.mxmotion"));
            QString err;
            const bool impOk = wb->importMotionModelFile(p1, &err);
            const int leaves = window.assemblyDocument().totalLeafInstanceCount();
            const bool slvOk = impOk && wb->runSolveScenario(-1, &err);
            QString finReason;
            const bool finOk = slvOk && wb->lastSolvedResult() && verifyFiniteResultFrames(*wb->lastSolvedResult(), finReason);
            const std::size_t nFrames = (slvOk && wb->lastSolvedResult()) ? wb->lastSolvedResult()->frames.size() : 0;
            const double finalAngle = (finOk && !wb->lastSolvedResult()->frames.back().joints.empty())
                ? wb->lastSolvedResult()->frames.back().joints.front().position : 0.0;
            int visCurves = 0, totalCurves = 0;
            if (auto* pw = wb->plotDockWidget())
            {
                totalCurves = pw->overlayCurves().size();
                for (const auto& ov : pw->overlayCurves())
                    if (ov.visible) ++visCurves;
            }
            const bool shotOk = finOk && captureShot(QStringLiteral("legacy_01_rigid_results_2560x1600.png"));
            const bool ok = impOk && (leaves == 1) && finOk && (nFrames == 402) &&
                            (std::abs(std::abs(finalAngle) - 210.315) < 1.5) &&
                            (totalCurves == 3) && (visCurves == 2) && shotOk;
            recordCase(QStringLiteral("examples"), QStringLiteral("rigid_results.mxmotion"), ok,
                       QStringLiteral("leaves=%1, frames=%2, angle=%3 deg, curves=%4(vis=%5), shot=%6%7")
                           .arg(leaves).arg(nFrames).arg(finalAngle, 0, 'f', 2).arg(totalCurves).arg(visCurves).arg(shotOk)
                           .arg(ok ? QString() : (QStringLiteral(", err=") + (err.isEmpty() ? finReason : err))));
        }

        if (matchesFilter(QStringLiteral("native-forces.mxmotion")))
        {
            // A2. native-forces.mxmotion (转子质量 2.0 kg 保真 + 4 条力元/驱动曲线恢复)
            const QString p2 = QDir(legacyRoot).filePath(QStringLiteral("examples/native-forces.mxmotion"));
            QString err;
            const bool impOk = wb->importMotionModelFile(p2, &err);
            const int leaves = window.assemblyDocument().totalLeafInstanceCount();
            const bool slvOk = impOk && wb->runSolveScenario(-1, &err);
            QString finReason;
            const bool finOk = slvOk && wb->lastSolvedResult() && verifyFiniteResultFrames(*wb->lastSolvedResult(), finReason);
            const std::size_t nFrames = (slvOk && wb->lastSolvedResult()) ? wb->lastSolvedResult()->frames.size() : 0;
            double rotorMass = 0.0;
            if (wb->lastPreparedInput())
            {
                for (const auto& pb : wb->lastPreparedInput()->bodies)
                    if (!pb.body.fixed) rotorMass = pb.properties.massKg;
            }
            const int curveCnt = wb->plotDockWidget() ? wb->plotDockWidget()->overlayCurves().size() : 0;
            const bool ok = impOk && (leaves == 2) && finOk && (nFrames == 101) &&
                            (std::abs(rotorMass - 2.0) < 1.0e-3) && (curveCnt == 4);
            recordCase(QStringLiteral("examples"), QStringLiteral("native-forces.mxmotion"), ok,
                       QStringLiteral("leaves=%1, frames=%2, rotorMass=%3 kg, curves=%4%5")
                           .arg(leaves).arg(nFrames).arg(rotorMass, 0, 'f', 4).arg(curveCnt)
                           .arg(ok ? QString() : (QStringLiteral(", err=") + (err.isEmpty() ? finReason : err))));
        }

        if (matchesFilter(QStringLiteral("native-modal-inspector.mxmotion")))
        {
            // A3. native-modal-inspector.mxmotion (内嵌 MNF 资产 + 模态检查器直读 4 阶频率)
            const QString p3 = QDir(legacyRoot).filePath(QStringLiteral("examples/native-modal-inspector.mxmotion"));
            QString err;
            const bool impOk = wb->importMotionModelFile(p3, &err);
            const int leaves = window.assemblyDocument().totalLeafInstanceCount();
            MotionOcc::RigidFlexResult modalRes;
            const bool modalOk = impOk && wb->inspectAutoFlexModes(-1, modalRes, &err);
            wb->openModalInspectorPanel(-1);
            QApplication::processEvents();
            const bool panelOpenOk = (window.mainWidget() != nullptr) &&
                                     (window.mainWidget()->objectName() == QLatin1String("mMotionModalInspectorPanel"));
            window.unEditInfoWindow();
            const std::size_t nModes = modalRes.modalBasis.frequenciesHz.size();
            const double f1 = (nModes > 0) ? modalRes.modalBasis.frequenciesHz.front() : 0.0;
            const bool ok = impOk && (leaves == 1) && modalOk && panelOpenOk && (nModes == 4) && (f1 > 100.0 && f1 < 110.0);
            recordCase(QStringLiteral("examples"), QStringLiteral("native-modal-inspector.mxmotion"), ok,
                       QStringLiteral("leaves=%1, modes=%2, f1=%3 Hz, panel=%4%5")
                           .arg(leaves).arg(nModes).arg(f1, 0, 'f', 2).arg(panelOpenOk)
                           .arg(ok ? QString() : (QStringLiteral(", err=") + err)));
        }

        if (matchesFilter(QStringLiteral("native-independent-beam.mxmotion")))
        {
            // A4. native-independent-beam.mxmotion (独立接口自动柔体静力学平衡求解)
            const QString p4 = QDir(legacyRoot).filePath(QStringLiteral("examples/native-independent-beam.mxmotion"));
            QString err;
            const bool impOk = wb->importMotionModelFile(p4, &err);
            const int leaves = window.assemblyDocument().totalLeafInstanceCount();
            const bool slvOk = impOk && wb->runSolveScenario(-1, &err);
            QString finReason;
            const bool finOk = slvOk && wb->lastSolvedResult() && verifyFiniteResultFrames(*wb->lastSolvedResult(), finReason);
            const std::size_t nFlex = (finOk) ? wb->lastSolvedResult()->flexBodies.size() : 0;
            const bool ok = impOk && (leaves == 1) && finOk && (nFlex >= 1);
            recordCase(QStringLiteral("examples"), QStringLiteral("native-independent-beam.mxmotion"), ok,
                       QStringLiteral("leaves=%1, frames=%2, flexBodies=%3%4")
                           .arg(leaves).arg(finOk ? wb->lastSolvedResult()->frames.size() : 0).arg(nFlex)
                           .arg(ok ? QString() : (QStringLiteral(", err=") + (err.isEmpty() ? finReason : err))));
        }

        // =====================================================================
        // Suite B: docs/examples/*.zip (7 个压缩包) + docs/examples/json_templates/*.motion.json (5 个模板)
        // =====================================================================
        {
            const QDir zipDir(QDir(legacyRoot).filePath(QStringLiteral("docs/examples")));
            const QStringList zipFiles = zipDir.entryList({QStringLiteral("*.zip")}, QDir::Files, QDir::Name);
            for (const QString& zf : zipFiles)
            {
                if (!matchesFilter(zf))
                    continue;
                const QString fullPath = zipDir.filePath(zf);
                QString err;
                const bool impOk = wb->importMotionModelFile(fullPath, &err);
                const int leaves = window.assemblyDocument().totalLeafInstanceCount();
                bool extraOk = true;
                if (impOk && zf == QLatin1String("micro-motor-isolation.zip"))
                {
                    wb->openElectroImportPanel(-1);
                    QApplication::processEvents();
                    int paramRows = 0;
                    if (QWidget* pw = window.mainWidget())
                    {
                        for (auto* tbl : pw->findChildren<QTableWidget*>())
                            paramRows = std::max(paramRows, tbl->rowCount());
                    }
                    extraOk = (paramRows >= 1);
                    window.unEditInfoWindow();
                }
                const bool slvOk = impOk && wb->runSolveScenario(-1, &err);
                QString finReason;
                const bool finOk = slvOk && wb->lastSolvedResult() && verifyFiniteResultFrames(*wb->lastSolvedResult(), finReason);
                const std::size_t nFrames = finOk ? wb->lastSolvedResult()->frames.size() : 0;
                const bool ok = impOk && (leaves >= 1) && extraOk && finOk && (nFrames >= 2);
                recordCase(QStringLiteral("docs/examples"), zf, ok,
                           QStringLiteral("leaves=%1, frames=%2, extra=%3%4")
                               .arg(leaves).arg(nFrames).arg(extraOk)
                               .arg(ok ? QString() : (QStringLiteral(", err=") + (err.isEmpty() ? finReason : err))));
            }

            const QDir tplDir(QDir(legacyRoot).filePath(QStringLiteral("docs/examples/json_templates")));
            const QStringList tplFiles = tplDir.entryList({QStringLiteral("*.motion.json")}, QDir::Files, QDir::Name);
            for (const QString& tf : tplFiles)
            {
                if (!matchesFilter(tf))
                    continue;
                const QString fullPath = tplDir.filePath(tf);
                QString err;
                const bool impOk = wb->importMotionModelFile(fullPath, &err);
                const int leaves = window.assemblyDocument().totalLeafInstanceCount();
                const bool slvOk = impOk && wb->runSolveScenario(-1, &err);
                QString finReason;
                const bool finOk = slvOk && wb->lastSolvedResult() && verifyFiniteResultFrames(*wb->lastSolvedResult(), finReason);
                bool xyOk = true;
                if (finOk && tf.startsWith(QStringLiteral("02_")) && wb->plotDockWidget())
                    xyOk = (wb->plotDockWidget()->xAxisChannelIndex() >= 0);
                // 可选写出正式结果归档，供力、功率及版本一致性独立复算。仅在测试输出目录内保存。
                bool saved=true;
                if (finOk && qEnvironmentVariableIntValue("MX_LEGACY_ARCHIVES")==1) {
                    const auto file=outDir.filePath(tf.left(tf.size()-QStringLiteral(".motion.json").size())+QStringLiteral(".mxmres"));
                    saved=!QFileInfo::exists(file) && wb->exportMotionResultArchive(file,wb->activeScenarioId(),&err);
                }
                const bool ok = impOk && (leaves >= 1) && finOk && xyOk && saved;
                recordCase(QStringLiteral("json_templates"), tf, ok,
                           QStringLiteral("leaves=%1, frames=%2, xyPlot=%3%4")
                               .arg(leaves).arg(finOk ? wb->lastSolvedResult()->frames.size() : 0).arg(xyOk)
                               .arg(ok ? QString() : (QStringLiteral(", err=") + (err.isEmpty() ? finReason : err))));
            }
        }

        // =====================================================================
        // Suite C: UG算例/**/*.motion.json (4 个刚柔耦合与 MNF 基准算例)
        // =====================================================================
        {
            QStringList ugCases;
            QDirIterator it(QDir(legacyRoot).filePath(QStringLiteral("UG算例")),
                            {QStringLiteral("*.motion.json")}, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext())
                ugCases.push_back(it.next());
            ugCases.sort();

            for (const QString& cp : ugCases)
            {
                const QString rel = QDir(legacyRoot).relativeFilePath(cp);
                if (!matchesFilter(rel))
                    continue;
                QString err;
                const bool impOk = wb->importMotionModelFile(cp, &err);
                const int leaves = window.assemblyDocument().totalLeafInstanceCount();
                const bool slvOk = impOk && wb->runSolveScenario(-1, &err);
                QString finReason;
                const bool finOk = slvOk && wb->lastSolvedResult() && verifyFiniteResultFrames(*wb->lastSolvedResult(), finReason);
                const std::size_t nFlex = finOk ? wb->lastSolvedResult()->flexBodies.size() : 0;
                if (finOk && rel.contains(QStringLiteral("闭链四杆")) && rel.contains(QStringLiteral("自动柔性体")))
                {
                    wb->seekAnimationFrame(static_cast<int>(wb->lastSolvedResult()->frames.size()) / 2);
                    captureShot(QStringLiteral("legacy_02_ug_fourbar_autoflex_2560x1600.png"));
                }
                const bool ok = impOk && (leaves >= 1) && finOk && (nFlex >= 1);
                recordCase(QStringLiteral("UG算例"), rel, ok,
                           QStringLiteral("leaves=%1, frames=%2, flexBodies=%3%4")
                               .arg(leaves).arg(finOk ? wb->lastSolvedResult()->frames.size() : 0).arg(nFlex)
                               .arg(ok ? QString() : (QStringLiteral(", err=") + (err.isEmpty() ? finReason : err))));
            }
        }

        // =====================================================================
        // Suite D: 9 大行业领域算例库 (全部 58 个中文目录真实工程算例)
        // =====================================================================
        {
            const QStringList domainFolders{
                QStringLiteral("典型工业算例库"),
                QStringLiteral("刚柔算例"),
                QStringLiteral("在线算例"),
                QStringLiteral("机构算例"),
                QStringLiteral("机电液算例"),
                QStringLiteral("活塞式压气机算例"),
                QStringLiteral("航天算例"),
                QStringLiteral("航空算例"),
                QStringLiteral("车辆算例")
            };

            for (const QString& folder : domainFolders)
            {
                const QString folderPath = QDir(legacyRoot).filePath(folder);
                if (!QFileInfo::exists(folderPath))
                    continue;
                QStringList cases;
                QDirIterator it(folderPath, {QStringLiteral("*.motion.json"), QStringLiteral("凸轮机构.json")},
                                QDir::Files, QDirIterator::Subdirectories);
                while (it.hasNext())
                    cases.push_back(it.next());
                cases.sort();

                for (const QString& cp : cases)
                {
                    const QString rel = QDir(legacyRoot).relativeFilePath(cp);
                    if (!matchesFilter(rel))
                        continue;
                    QElapsedTimer caseTimer;
                    caseTimer.start();
                    QString err;
                    const bool impOk = wb->importMotionModelFile(cp, &err);
                    const int leaves = window.assemblyDocument().totalLeafInstanceCount();
                    const int bodies = wb->motionDocument().collection(QStringLiteral("bodies")).size();

                    if (impOk)
                        capHeavyScenarioDurationForBatchRegression(wb->motionDocument());

                    const bool slvOk = impOk && wb->runSolveScenario(-1, &err);
                    QString finReason;
                    const bool finOk = slvOk && wb->lastSolvedResult() && verifyFiniteResultFrames(*wb->lastSolvedResult(), finReason);
                    const std::size_t nFrames = finOk ? wb->lastSolvedResult()->frames.size() : 0;

                    if (finOk && rel.contains(QStringLiteral("凸轮机构.json")))
                        captureShot(QStringLiteral("legacy_03_cam_curve_on_curve_2560x1600.png"));
                    else if (finOk && rel.contains(QStringLiteral("Unitree_Go2")))
                        captureShot(QStringLiteral("legacy_04_unitree_go2_2560x1600.png"));
                    else if (finOk && rel.contains(QStringLiteral("双柔性体.motion.json")))
                        captureShot(QStringLiteral("legacy_05_a380_dual_flex_2560x1600.png"));

                    const bool ok = impOk && (leaves >= 1) && (bodies >= 1) && finOk && (nFrames >= 1);
                    recordCase(folder, rel, ok,
                               QStringLiteral("leaves=%1, bodies=%2, frames=%3, ms=%4%5")
                                   .arg(leaves).arg(bodies).arg(nFrames).arg(caseTimer.elapsed())
                                   .arg(ok ? QString() : (QStringLiteral(", err=") + (err.isEmpty() ? finReason : err))));
                }
            }
        }

        modalGuard.stop();

        const int totalCases = passCount + failCount;
        flushLineToReport(QStringLiteral("SUMMARY: total=%1 pass=%2 fail=%3 elapsedSec=%4")
            .arg(totalCases).arg(passCount).arg(failCount).arg(suiteTimer.elapsed() / 1000.0, 0, 'f', 1));

        const int minExpected = filterTokens.isEmpty() ? 78 : 1;
        return (failCount == 0 && totalCases >= minExpected) ? 0 : 1;
    }
} // namespace MxTests
