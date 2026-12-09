#pragma execution_character_set("utf-8")

#include "MotionPythonBridge.h"

#include "BaseMotionPrepare.h"
#include "MotionJsonBridge.h"
#include "MotionModelStore.h"
#include "MotionFloatingTheme.h"
#include "MotionMediaExporter.h"
#include "MotionPanelHub.h"
#include "MotionReportBuilderDialog.h"
#include "MotionResultArchive.h"
#include "MotionWorkbenchSignals.h"
#include "MotionXiaoMaiAssistant.h"
#include "MotionXiaoMaiController.h"
#include "MotionLlmConfigDialog.h"
#include "NativeMotionDocument.h"
#include "NativeMotionLoadExport.h"
#include "NativeMotionSolver.h"
#include "mBrowserWindow.h"
#include "mGlobalSignals.h"
#include "mModelData.h"
#include "mMotionCurvePanel.h"
#include "mMotionJointSymbolHelper.h"
#include "mMotionScenario.h"
#include "mMotionScriptAutomationPanel.h"
#include "mPythonAgent.h"
#include "mTreeView.h"
#include "mViewTreeFunction.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mxr/view/CCSMRendWidget.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QMainWindow>
#include <QOpenGLWidget>
#include <QPainter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextStream>
#include <QTimer>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <map>
#include <mutex>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace MxMotionExt
{
    namespace
    {
        struct CapturedPyExecResult
        {
            bool received = false;
            bool ok = false;
            QString stdoutText;
            QString errorText;
        };

        std::mutex g_pyCaptureMutex;
        std::map<QString, CapturedPyExecResult> g_pyCaptureResults;

        void pumpEventsMs(int ms)
        {
            QElapsedTimer timer;
            timer.start();
            while (timer.elapsed() < ms)
            {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            }
        }

        ModelData::mModelData* activeModelData()
        {
            auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            return vm ? vm->getModelData() : nullptr;
        }

        ModelData::mModelData* ensureActiveModelData()
        {
            if (auto* md = activeModelData())
                return md;
            MechMainWindow::mViewTreeFunction::newViewportModel();
            if (auto* bw = MechMainWindow::mBrowserWindow::getInstance())
            {
                if (auto* tv = bw->getBrowserTree())
                    tv->addModelBrowserTree();
            }
            pumpEventsMs(80);
            return activeModelData();
        }

        QJsonObject makeOk(const QJsonValue& data = QJsonObject())
        {
            QJsonObject r;
            r.insert(QStringLiteral("ok"), true);
            r.insert(QStringLiteral("data"), data);
            return r;
        }

        QJsonObject makeErr(const QString& msg)
        {
            QJsonObject r;
            r.insert(QStringLiteral("ok"), false);
            r.insert(QStringLiteral("error"), msg);
            return r;
        }

        struct FlattenedChannel
        {
            QString key;
            QString name;
            QString sourceType;
            int sourceId = 0;
            QString variable;
            QString unit;
            std::vector<double> values;
        };

        QJsonObject computeSeriesStats(const std::vector<double>& vals)
        {
            QJsonObject st;
            st.insert(QStringLiteral("count"), static_cast<int>(vals.size()));
            if (vals.empty())
                return st;
            double vmin = vals.front();
            double vmax = vals.front();
            double vabs = std::abs(vals.front());
            double sum = 0.0;
            double sqSum = 0.0;
            for (double v : vals)
            {
                if (!std::isfinite(v))
                    continue;
                vmin = std::min(vmin, v);
                vmax = std::max(vmax, v);
                vabs = std::max(vabs, std::abs(v));
                sum += v;
                sqSum += v * v;
            }
            const double n = static_cast<double>(vals.size());
            st.insert(QStringLiteral("min"), vmin);
            st.insert(QStringLiteral("max"), vmax);
            st.insert(QStringLiteral("absPeak"), vabs);
            st.insert(QStringLiteral("mean"), sum / n);
            st.insert(QStringLiteral("rms"), std::sqrt(sqSum / n));
            st.insert(QStringLiteral("peakToPeak"), vmax - vmin);
            st.insert(QStringLiteral("initial"), vals.front());
            st.insert(QStringLiteral("final"), vals.back());
            return st;
        }

        QString entityDisplayName(const MotionModelRecord& rec, const QString& sourceType, int sourceId)
        {
            const QJsonObject obj = rec.extDoc.entity(sourceType, sourceId);
            const QString n = obj.value(QStringLiteral("name")).toString();
            if (!n.isEmpty())
                return n;
            return QStringLiteral("%1#%2").arg(sourceType).arg(sourceId);
        }

        std::vector<FlattenedChannel> collectFlattenedChannels(const MotionModelRecord& rec,
                                                               const MotionOcc::RigidResult& res)
        {
            std::vector<FlattenedChannel> out;
            const std::size_t nFrames = res.frames.size();
            if (nFrames == 0)
                return out;

            static const char* kCompSuffix[4] = {"X", "Y", "Z", "Mag"};

            // 1. 求解器原生结果通道（传感器、接触、弹簧、驱动、运动副反力、机电液等）
            for (const auto& ch : res.channels)
            {
                const int comps = std::max(1, ch.components);
                if (ch.values.size() < nFrames * static_cast<std::size_t>(comps))
                    continue;
                const QString objName = entityDisplayName(rec, ch.sourceType, ch.sourceId);
                if (comps == 1)
                {
                    FlattenedChannel fc;
                    fc.sourceType = ch.sourceType;
                    fc.sourceId = ch.sourceId;
                    fc.variable = ch.variable;
                    fc.unit = ch.unit;
                    fc.key = QStringLiteral("%1:%2:%3").arg(ch.sourceType).arg(ch.sourceId).arg(ch.variable);
                    fc.name = QStringLiteral("%1.%2").arg(objName, ch.variable);
                    fc.values.assign(ch.values.begin(), ch.values.begin() + static_cast<std::ptrdiff_t>(nFrames));
                    out.push_back(std::move(fc));
                }
                else
                {
                    for (int c = 0; c < comps; ++c)
                    {
                        const QString suffix = (c < 4) ? QString::fromLatin1(kCompSuffix[c]) : QString::number(c);
                        FlattenedChannel fc;
                        fc.sourceType = ch.sourceType;
                        fc.sourceId = ch.sourceId;
                        fc.variable = QStringLiteral("%1_%2").arg(ch.variable, suffix);
                        fc.unit = ch.unit;
                        fc.key = QStringLiteral("%1:%2:%3").arg(ch.sourceType).arg(ch.sourceId).arg(fc.variable);
                        fc.name = QStringLiteral("%1.%2").arg(objName, fc.variable);
                        fc.values.resize(nFrames);
                        for (std::size_t fi = 0; fi < nFrames; ++fi)
                            fc.values[fi] = ch.values[fi * static_cast<std::size_t>(comps) + static_cast<std::size_t>(c)];
                        out.push_back(std::move(fc));
                    }
                    if (comps == 3)
                    {
                        FlattenedChannel fc;
                        fc.sourceType = ch.sourceType;
                        fc.sourceId = ch.sourceId;
                        fc.variable = QStringLiteral("%1_Mag").arg(ch.variable);
                        fc.unit = ch.unit;
                        fc.key = QStringLiteral("%1:%2:%3").arg(ch.sourceType).arg(ch.sourceId).arg(fc.variable);
                        fc.name = QStringLiteral("%1.%2").arg(objName, fc.variable);
                        fc.values.resize(nFrames);
                        for (std::size_t fi = 0; fi < nFrames; ++fi)
                        {
                            const double x = ch.values[fi * 3 + 0];
                            const double y = ch.values[fi * 3 + 1];
                            const double z = ch.values[fi * 3 + 2];
                            fc.values[fi] = std::sqrt(x * x + y * y + z * z);
                        }
                        out.push_back(std::move(fc));
                    }
                }
            }

            // 2. 补充运动副广义位移与速度通道（若原通道未包含）
            if (!res.frames.front().joints.empty())
            {
                const std::size_t nJoints = res.frames.front().joints.size();
                for (std::size_t ji = 0; ji < nJoints; ++ji)
                {
                    const int jid = res.frames.front().joints[ji].jointId;
                    const QString jName = entityDisplayName(rec, QStringLiteral("joints"), jid);
                    FlattenedChannel posCh, spdCh;
                    posCh.sourceType = QStringLiteral("joints");
                    posCh.sourceId = jid;
                    posCh.variable = QStringLiteral("position");
                    posCh.unit = QStringLiteral("mm_or_deg");
                    posCh.key = QStringLiteral("joints:%1:position").arg(jid);
                    posCh.name = QStringLiteral("%1.position").arg(jName);
                    posCh.values.resize(nFrames);

                    spdCh.sourceType = QStringLiteral("joints");
                    spdCh.sourceId = jid;
                    spdCh.variable = QStringLiteral("speed");
                    spdCh.unit = QStringLiteral("mm_s_or_deg_s");
                    spdCh.key = QStringLiteral("joints:%1:speed").arg(jid);
                    spdCh.name = QStringLiteral("%1.speed").arg(jName);
                    spdCh.values.resize(nFrames);

                    for (std::size_t fi = 0; fi < nFrames; ++fi)
                    {
                        if (ji < res.frames[fi].joints.size())
                        {
                            posCh.values[fi] = res.frames[fi].joints[ji].position;
                            spdCh.values[fi] = res.frames[fi].joints[ji].speed;
                        }
                    }
                    out.push_back(std::move(posCh));
                    out.push_back(std::move(spdCh));
                }
            }

            // 3. 补充运动体质心位置与速率通道
            if (!res.frames.front().bodies.empty())
            {
                const std::size_t nBodies = res.frames.front().bodies.size();
                for (std::size_t bi = 0; bi < nBodies; ++bi)
                {
                    const int bid = res.frames.front().bodies[bi].bodyId;
                    const QString bName = entityDisplayName(rec, QStringLiteral("bodies"), bid);
                    const QStringList vars = {
                        QStringLiteral("pos_X"), QStringLiteral("pos_Y"), QStringLiteral("pos_Z"),
                        QStringLiteral("vel_X"), QStringLiteral("vel_Y"), QStringLiteral("vel_Z"),
                        QStringLiteral("speed")
                    };
                    const QStringList units = {
                        QStringLiteral("mm"), QStringLiteral("mm"), QStringLiteral("mm"),
                        QStringLiteral("mm/s"), QStringLiteral("mm/s"), QStringLiteral("mm/s"),
                        QStringLiteral("mm/s")
                    };
                    std::vector<FlattenedChannel> bCh(static_cast<std::size_t>(vars.size()));
                    for (int k = 0; k < vars.size(); ++k)
                    {
                        bCh[k].sourceType = QStringLiteral("bodies");
                        bCh[k].sourceId = bid;
                        bCh[k].variable = vars[k];
                        bCh[k].unit = units[k];
                        bCh[k].key = QStringLiteral("bodies:%1:%2").arg(bid).arg(vars[k]);
                        bCh[k].name = QStringLiteral("%1.%2").arg(bName, vars[k]);
                        bCh[k].values.resize(nFrames);
                    }
                    for (std::size_t fi = 0; fi < nFrames; ++fi)
                    {
                        if (bi < res.frames[fi].bodies.size())
                        {
                            const auto& bs = res.frames[fi].bodies[bi];
                            bCh[0].values[fi] = bs.positionMm[0];
                            bCh[1].values[fi] = bs.positionMm[1];
                            bCh[2].values[fi] = bs.positionMm[2];
                            const double vx = bs.velocityMmS[0];
                            const double vy = bs.velocityMmS[1];
                            const double vz = bs.velocityMmS[2];
                            bCh[3].values[fi] = vx;
                            bCh[4].values[fi] = vy;
                            bCh[5].values[fi] = vz;
                            bCh[6].values[fi] = std::sqrt(vx * vx + vy * vy + vz * vz);
                        }
                    }
                    for (auto& c : bCh)
                        out.push_back(std::move(c));
                }
            }

            return out;
        }

        bool exportScenarioCsvFile(const MotionModelRecord& rec,
                                   const MotionOcc::RigidResult& res,
                                   const QString& csvPath,
                                   int* outChannelCount,
                                   QString* outError)
        {
            if (res.frames.empty())
            {
                if (outError)
                    *outError = QStringLiteral("方案结果为空，无法导出 CSV。");
                return false;
            }
            const auto channels = collectFlattenedChannels(rec, res);
            QFileInfo fi(csvPath);
            QDir().mkpath(fi.absolutePath());
            QSaveFile sf(csvPath);
            if (!sf.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
            {
                if (outError)
                    *outError = QStringLiteral("无法写入 CSV 文件：%1").arg(csvPath);
                return false;
            }
            QTextStream ts(&sf);
            ts.setCodec("UTF-8");
            ts.setRealNumberPrecision(10);
            ts << QStringLiteral("time_s");
            for (const auto& ch : channels)
            {
                QString hdr = ch.name;
                if (!ch.unit.isEmpty())
                    hdr += QStringLiteral(" [") + ch.unit + QStringLiteral("]");
                hdr.replace(QLatin1Char(','), QLatin1Char('_'));
                hdr.replace(QLatin1Char('\n'), QLatin1Char(' '));
                ts << QLatin1Char(',') << hdr;
            }
            ts << QLatin1Char('\n');

            const std::size_t nFrames = res.frames.size();
            for (std::size_t fiIdx = 0; fiIdx < nFrames; ++fiIdx)
            {
                ts << res.frames[fiIdx].seconds;
                for (const auto& ch : channels)
                {
                    const double v = (fiIdx < ch.values.size()) ? ch.values[fiIdx] : 0.0;
                    ts << QLatin1Char(',') << v;
                }
                ts << QLatin1Char('\n');
            }
            if (!sf.commit())
            {
                if (outError)
                    *outError = QStringLiteral("提交保存 CSV 文件失败：%1").arg(csvPath);
                return false;
            }
            if (outChannelCount)
                *outChannelCount = static_cast<int>(channels.size());
            return true;
        }

        bool reloadUpdatedDocumentPreservingResults(ModelData::mModelData* md,
                                                    MotionModelRecord& rec,
                                                    const MotionOcc::NativeMotionDocument& updatedDoc,
                                                    QString* outError)
        {
            QString validateErr;
            if (!MotionOcc::validateNativeMotionDocument(updatedDoc, validateErr))
            {
                if (outError)
                    *outError = QStringLiteral("模型校验失败：%1").arg(validateErr);
                return false;
            }
            const auto savedSolved = rec.solvedResults;
            const auto savedInputs = rec.solvedInputs;
            const auto savedModes = rec.inspectedModes;
            QString warn;
            if (!loadDocumentIntoRecord(updatedDoc, md, rec, &warn))
            {
                if (outError)
                    *outError = warn.isEmpty() ? QStringLiteral("回写模型文档失败。") : warn;
                return false;
            }
            rec.solvedResults = savedSolved;
            rec.solvedInputs = savedInputs;
            rec.inspectedModes = savedModes;
            emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(md->getModelDataID());
            emit MxFunctions::mGlobalSignals::getInstance()->updateModelTree();
            return true;
        }

        QString loadMxMotionPySource()
        {
            // 优先从运行时目录 <exeDir>/py/mxmotion.py 读取，其次回退 Qt 内嵌资源 :/Motion/Python/mxmotion.py
            const QStringList candidates = {
                QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("py/mxmotion.py")),
                QStringLiteral(":/Motion/Python/mxmotion.py")
            };
            for (const QString& p : candidates)
            {
                QFile f(p);
                if (f.open(QIODevice::ReadOnly))
                    return QString::fromUtf8(f.readAll());
            }
            return QString();
        }

        // 通过进程内已加载的 python37.dll 静默执行内部桥接代码，避免向底部“信息输出”窗刷出 lambda/Base64 包装指令
        bool runPythonStringSilently(const QString& pyCode)
        {
#ifdef _WIN32
            HMODULE hPy = GetModuleHandleW(L"python37.dll");
            if (hPy)
            {
                using FnIsInit = int (*)();
                using FnEnsure = int (*)();
                using FnRelease = void (*)(int);
                using FnRunSimple = int (*)(const char*);
                auto fnIsInit = reinterpret_cast<FnIsInit>(GetProcAddress(hPy, "Py_IsInitialized"));
                auto fnEnsure = reinterpret_cast<FnEnsure>(GetProcAddress(hPy, "PyGILState_Ensure"));
                auto fnRelease = reinterpret_cast<FnRelease>(GetProcAddress(hPy, "PyGILState_Release"));
                auto fnRun = reinterpret_cast<FnRunSimple>(GetProcAddress(hPy, "PyRun_SimpleString"));
                if (fnIsInit && fnEnsure && fnRelease && fnRun && fnIsInit())
                {
                    const QByteArray utf8 = pyCode.toUtf8();
                    const int gstate = fnEnsure();
                    const int rc = fnRun(utf8.constData());
                    fnRelease(gstate);
                    return rc == 0;
                }
            }
#endif
            auto* agent = MechPreData::mPythonAgent::getInstance();
            if (!agent)
                return false;
            agent->submitCommand(pyCode);
            return true;
        }
    } // namespace

    bool MotionPythonBridge::looksLikePythonScript(const QString& scriptText)
    {
        const QStringList lines = scriptText.split(QRegularExpression(QStringLiteral("[\\r\\n]+")), QString::SkipEmptyParts);
        const QRegularExpression dslSetRe(
            QStringLiteral("^set\\s+[A-Za-z]+\\.\\d+\\.[A-Za-z0-9_]+\\s*=\\s*.+$"),
            QRegularExpression::CaseInsensitiveOption);
        const QRegularExpression dslCmdRe(
            QStringLiteral("^(clone_scenario|solve|export_loads|export_report)(\\s+.*)?$"),
            QRegularExpression::CaseInsensitiveOption);

        bool hasNonComment = false;
        for (const QString& raw : lines)
        {
            const QString t = raw.trimmed();
            if (t.isEmpty() || t.startsWith(QLatin1Char('#')) || t.startsWith(QStringLiteral("//")))
                continue;
            hasNonComment = true;
            if (dslSetRe.match(t).hasMatch() || dslCmdRe.match(t).hasMatch())
                continue;
            // 只要出现任一非旧版 DSL 的代码行（如 import/for/def/print/mxmotion.xxx/变量赋值），即按 Python 脚本执行
            return true;
        }
        return !hasNonComment ? false : false;
    }

    bool MotionPythonBridge::ensureEmbeddedModuleInstalled(QString* outError)
    {
        auto* agent = MechPreData::mPythonAgent::getInstance();
        if (!agent)
        {
            if (outError)
                *outError = QStringLiteral("无法获取内嵌 Python 代理实例。");
            return false;
        }

        // 先探测 mxmotion 模块是否已就绪（正常情况下启动时由 dist/bin/py/mxmotion.py 自动导入）
        auto probeLoaded = [&]() -> bool {
            const QString probeToken = QStringLiteral("probe_") + QUuid::createUuid().toString(QUuid::Id128);
            {
                std::lock_guard<std::mutex> lk(g_pyCaptureMutex);
                g_pyCaptureResults[probeToken] = CapturedPyExecResult{};
            }
            const QString probeCmd = QStringLiteral(
                "(lambda m: m.invoke('_py_capture_result', {'token': '%1', 'ok': True, 'stdout': '', 'error': ''}) "
                "if m is not None else False)(__import__('sys').modules.get('mxmotion'))")
                                         .arg(probeToken);
            runPythonStringSilently(probeCmd);
            std::lock_guard<std::mutex> lk(g_pyCaptureMutex);
            auto it = g_pyCaptureResults.find(probeToken);
            const bool ok = (it != g_pyCaptureResults.end() && it->second.received && it->second.ok);
            if (it != g_pyCaptureResults.end())
                g_pyCaptureResults.erase(it);
            return ok;
        };

        if (probeLoaded())
            return true;

        // 兜底：若 dist/bin/py/mxmotion.py 不存在（如开发调试目录），直接将内嵌源码动态注入 sys.modules['mxmotion']
        const QString pySrc = loadMxMotionPySource();
        if (pySrc.isEmpty())
        {
            if (outError)
                *outError = QStringLiteral("未找到 mxmotion.py 模块源码（请检查 bin/py/mxmotion.py）。");
            return false;
        }
        const QString b64 = QString::fromLatin1(pySrc.toUtf8().toBase64());
        const QString bootstrapCmd = QStringLiteral(
            "(lambda s, types, b64: ("
            "  lambda mod: (exec(compile(b64.b64decode('%1').decode('utf-8'), 'mxmotion.py', 'exec'), mod.__dict__), "
            "               s.modules.__setitem__('mxmotion', mod), True)[-1]"
            ")(types.ModuleType('mxmotion')))(__import__('sys'), __import__('types'), __import__('base64'))")
                                         .arg(b64);
        runPythonStringSilently(bootstrapCmd);

        if (!probeLoaded())
        {
            if (outError)
                *outError = QStringLiteral("内嵌 Python 3.7 解释器未初始化或加载 mxmotion 模块失败（请检查 bin/python 运行库）。");
            return false;
        }
        return true;
    }

    bool MotionPythonBridge::executeEmbeddedPython(const QString& pythonCode,
                                                   QString* outStdout,
                                                   QString* outError,
                                                   const QString& scriptFilename)
    {
        QString initErr;
        if (!ensureEmbeddedModuleInstalled(&initErr))
        {
            if (outError)
                *outError = initErr;
            return false;
        }

        const QString token = QStringLiteral("exec_") + QUuid::createUuid().toString(QUuid::Id128);
        {
            std::lock_guard<std::mutex> lk(g_pyCaptureMutex);
            g_pyCaptureResults[token] = CapturedPyExecResult{};
        }

        const QString b64Code = QString::fromLatin1(pythonCode.toUtf8().toBase64());
        QString safeFile = scriptFilename;
        safeFile.replace(QLatin1Char('\\'), QLatin1Char('/'));
        safeFile.replace(QLatin1Char('\''), QStringLiteral("\\'"));

        const QString runnerCmd = QStringLiteral("__import__('mxmotion')._exec_captured('%1', '%2', '%3')")
                                      .arg(b64Code, token, safeFile);
        runPythonStringSilently(runnerCmd);

        CapturedPyExecResult res;
        {
            std::lock_guard<std::mutex> lk(g_pyCaptureMutex);
            auto it = g_pyCaptureResults.find(token);
            if (it != g_pyCaptureResults.end())
            {
                res = it->second;
                g_pyCaptureResults.erase(it);
            }
        }

        if (!res.received)
        {
            if (outError)
                *outError = QStringLiteral("内嵌 Python 脚本未能返回执行结果（解释器可能尚未就绪）。");
            return false;
        }
        if (outStdout)
            *outStdout = res.stdoutText;
        if (!res.ok)
        {
            if (outError)
                *outError = res.errorText.isEmpty() ? QStringLiteral("Python 脚本执行异常。") : res.errorText;
            return false;
        }
        return true;
    }

    QJsonObject MotionPythonBridge::dispatchJsonCommand(const QJsonObject& request)
    {
        const QString cmd = request.value(QStringLiteral("cmd")).toString().trimmed();
        const QJsonObject args = request.value(QStringLiteral("args")).toObject();

        // 0. 内部捕获结果回写（无需活动模型）
        if (cmd == QLatin1String("_py_capture_result"))
        {
            const QString token = args.value(QStringLiteral("token")).toString();
            std::lock_guard<std::mutex> lk(g_pyCaptureMutex);
            auto& slot = g_pyCaptureResults[token];
            slot.received = true;
            slot.ok = args.value(QStringLiteral("ok")).toBool();
            slot.stdoutText = args.value(QStringLiteral("stdout")).toString();
            slot.errorText = args.value(QStringLiteral("error")).toString();
            return makeOk(QJsonObject{{QStringLiteral("stored"), true}});
        }

        if (cmd == QLatin1String("ping"))
        {
            return makeOk(QJsonObject{
                {QStringLiteral("app"), QStringLiteral("MxSim.Motion")},
                {QStringLiteral("exe"), QDir::fromNativeSeparators(QCoreApplication::applicationFilePath())}
            });
        }

        // 1. 导入 JSON（可选新建空模型）
        if (cmd == QLatin1String("import_json"))
        {
            const QString rawPath = args.value(QStringLiteral("path")).toString().trimmed();
            if (rawPath.isEmpty() || !QFileInfo::exists(rawPath))
                return makeErr(QStringLiteral("JSON 文件不存在：%1").arg(rawPath));
            const QString absPath = QFileInfo(rawPath).absoluteFilePath();
            const bool newModel = args.value(QStringLiteral("newModel")).toBool(false);
            if (newModel || !activeModelData())
            {
                MechMainWindow::mViewTreeFunction::newViewportModel();
                if (auto* bw = MechMainWindow::mBrowserWindow::getInstance())
                {
                    if (auto* tv = bw->getBrowserTree())
                        tv->addModelBrowserTree();
                }
                pumpEventsMs(80);
            }
            const bool prevSilent = qApp->property("mxmotion_silent_ui").toBool();
            qApp->setProperty("mxmotion_silent_ui", true);
            MotionPanelHub::instance()->importMotionJsonInteractive(absPath);
            pumpEventsMs(150);
            qApp->setProperty("mxmotion_silent_ui", prevSilent);

            auto* md = activeModelData();
            if (!md)
                return makeErr(QStringLiteral("导入后未能获取活动模型。"));
            auto& rec = mxMotionRecord(md);
            syncRecordToDocument(md, rec);
            return makeOk(QJsonObject{
                {QStringLiteral("modelId"), md->getModelDataID()},
                {QStringLiteral("modelName"), md->getModelDataName()},
                {QStringLiteral("path"), QDir::fromNativeSeparators(absPath)},
                {QStringLiteral("bodies"), static_cast<int>(rec.bodies.getAllIDs().size())},
                {QStringLiteral("joints"), static_cast<int>(rec.joints.getAllIDs().size())},
                {QStringLiteral("scenarios"), static_cast<int>(rec.scenarios.getAllIDs().size())}
            });
        }

        ModelData::mModelData* md = activeModelData();
        if (!md)
            return makeErr(QStringLiteral("当前没有活动多体模型（可先新建模型或调用 mxmotion.import_json）。"));

        auto& rec = mxMotionRecord(md);

        if (cmd == QLatin1String("info"))
        {
            syncRecordToDocument(md, rec);
            QJsonObject counts;
            const QJsonObject mdObj = rec.extDoc.root.value(QStringLiteral("motionData")).toObject();
            for (auto it = mdObj.begin(); it != mdObj.end(); ++it)
            {
                if (it.value().isArray())
                    counts.insert(it.key(), it.value().toArray().size());
            }
            QJsonArray solvedIds;
            for (const auto& kv : rec.solvedResults)
            {
                if (kv.second && !kv.second->frames.empty())
                    solvedIds.push_back(kv.first);
            }
            return makeOk(QJsonObject{
                {QStringLiteral("modelId"), md->getModelDataID()},
                {QStringLiteral("modelName"), md->getModelDataName()},
                {QStringLiteral("exe"), QDir::fromNativeSeparators(QCoreApplication::applicationFilePath())},
                {QStringLiteral("counts"), counts},
                {QStringLiteral("solvedScenarioIds"), solvedIds}
            });
        }

        if (cmd == QLatin1String("export_json"))
        {
            const QString outPath = args.value(QStringLiteral("path")).toString().trimmed();
            if (outPath.isEmpty())
                return makeErr(QStringLiteral("导出路径为空。"));
            syncRecordToDocument(md, rec);
            QDir().mkpath(QFileInfo(outPath).absolutePath());
            QString err;
            if (!MotionOcc::writeNativeMotionDocument(outPath, rec.extDoc, err, false))
                return makeErr(QStringLiteral("导出 JSON 失败：%1").arg(err));
            return makeOk(QJsonObject{{QStringLiteral("path"), QDir::fromNativeSeparators(QFileInfo(outPath).absoluteFilePath())}});
        }

        if (cmd == QLatin1String("refresh_ui"))
        {
            emit MxFunctions::mGlobalSignals::getInstance()->updateModelTree();
            MechMainWindow::mMotionJointSymbolHelper::syncVisibleMotionSymbolsToViewport();
            return makeOk(QJsonObject{{QStringLiteral("refreshed"), true}});
        }

        if (cmd == QLatin1String("list_entities"))
        {
            const QString col = args.value(QStringLiteral("collection")).toString().trimmed();
            if (col.isEmpty())
                return makeErr(QStringLiteral("collection 参数不能为空。"));
            syncRecordToDocument(md, rec);
            return makeOk(rec.extDoc.collection(col));
        }

        if (cmd == QLatin1String("get_entity"))
        {
            const QString col = args.value(QStringLiteral("collection")).toString().trimmed();
            const int id = args.value(QStringLiteral("id")).toInt(-1);
            syncRecordToDocument(md, rec);
            const QJsonObject ent = rec.extDoc.entity(col, id);
            if (ent.isEmpty())
                return makeErr(QStringLiteral("未找到实体：%1[%2]").arg(col).arg(id));
            return makeOk(ent);
        }

        if (cmd == QLatin1String("get_param"))
        {
            const QString col = args.value(QStringLiteral("collection")).toString().trimmed();
            const int id = args.value(QStringLiteral("id")).toInt(-1);
            const QString field = args.value(QStringLiteral("field")).toString().trimmed();
            syncRecordToDocument(md, rec);
            const QJsonObject ent = rec.extDoc.entity(col, id);
            if (ent.isEmpty())
                return makeErr(QStringLiteral("未找到实体：%1[%2]").arg(col).arg(id));
            if (!ent.contains(field))
                return makeErr(QStringLiteral("实体 %1[%2] 不包含字段 %3").arg(col).arg(id).arg(field));
            return makeOk(ent.value(field));
        }

        if (cmd == QLatin1String("set_param"))
        {
            const QString col = args.value(QStringLiteral("collection")).toString().trimmed();
            const int id = args.value(QStringLiteral("id")).toInt(-1);
            const QString field = args.value(QStringLiteral("field")).toString().trimmed();
            const QJsonValue val = args.value(QStringLiteral("value"));
            if (col.isEmpty() || field.isEmpty())
                return makeErr(QStringLiteral("collection 与 field 不能为空。"));

            syncRecordToDocument(md, rec);
            QJsonObject rootObj = rec.extDoc.root;
            QJsonObject mdObj = rootObj.value(QStringLiteral("motionData")).toObject();
            QJsonArray arr = mdObj.value(col).toArray();
            bool found = false;
            for (int i = 0; i < arr.size(); ++i)
            {
                QJsonObject row = arr[i].toObject();
                if (row.value(QStringLiteral("id")).toInt(-1) == id)
                {
                    row.insert(field, val);
                    if (col == QLatin1String("bodies") && field == QLatin1String("mass"))
                        row.insert(QStringLiteral("isCustomMassProps"), true);
                    arr[i] = row;
                    found = true;
                    break;
                }
            }
            if (!found)
                return makeErr(QStringLiteral("未找到目标实体：%1[%2].%3").arg(col).arg(id).arg(field));

            mdObj.insert(col, arr);
            rootObj.insert(QStringLiteral("motionData"), mdObj);
            MotionOcc::NativeMotionDocument updatedDoc = rec.extDoc;
            updatedDoc.root = rootObj;
            QString err;
            if (!reloadUpdatedDocumentPreservingResults(md, rec, updatedDoc, &err))
                return makeErr(err);
            return makeOk(QJsonObject{
                {QStringLiteral("collection"), col},
                {QStringLiteral("id"), id},
                {QStringLiteral("field"), field},
                {QStringLiteral("value"), val}
            });
        }

        if (cmd == QLatin1String("add_entity"))
        {
            const QString col = args.value(QStringLiteral("collection")).toString().trimmed();
            QJsonObject data = args.value(QStringLiteral("data")).toObject();
            if (col.isEmpty() || data.isEmpty())
                return makeErr(QStringLiteral("add_entity 需要非空的 collection 与 data。"));

            syncRecordToDocument(md, rec);
            QJsonObject rootObj = rec.extDoc.root;
            QJsonObject mdObj = rootObj.value(QStringLiteral("motionData")).toObject();
            QJsonArray arr = mdObj.value(col).toArray();

            int newId = data.value(QStringLiteral("id")).toInt(-1);
            if (newId <= 0)
            {
                int maxId = 0;
                for (const auto& v : arr)
                    maxId = std::max(maxId, v.toObject().value(QStringLiteral("id")).toInt(0));
                newId = maxId + 1;
                data.insert(QStringLiteral("id"), newId);
            }
            else
            {
                for (const auto& v : arr)
                {
                    if (v.toObject().value(QStringLiteral("id")).toInt(-1) == newId)
                        return makeErr(QStringLiteral("集合 %1 中已存在 id=%2").arg(col).arg(newId));
                }
            }
            if (!data.contains(QStringLiteral("name")) || data.value(QStringLiteral("name")).toString().trimmed().isEmpty())
                data.insert(QStringLiteral("name"), QStringLiteral("%1_%2").arg(col).arg(newId));
            if (col == QLatin1String("bodies") && data.contains(QStringLiteral("mass")) && !data.contains(QStringLiteral("isCustomMassProps")))
                data.insert(QStringLiteral("isCustomMassProps"), true);

            arr.push_back(data);
            mdObj.insert(col, arr);
            rootObj.insert(QStringLiteral("motionData"), mdObj);
            MotionOcc::NativeMotionDocument updatedDoc = rec.extDoc;
            updatedDoc.root = rootObj;
            QString err;
            if (!reloadUpdatedDocumentPreservingResults(md, rec, updatedDoc, &err))
                return makeErr(err);
            return makeOk(QJsonObject{
                {QStringLiteral("id"), newId},
                {QStringLiteral("entity"), data}
            });
        }

        if (cmd == QLatin1String("delete_entity"))
        {
            const QString col = args.value(QStringLiteral("collection")).toString().trimmed();
            const int id = args.value(QStringLiteral("id")).toInt(-1);
            if (col.isEmpty() || id <= 0)
                return makeErr(QStringLiteral("delete_entity 需要有效的 collection 与 id。"));

            syncRecordToDocument(md, rec);
            QJsonObject rootObj = rec.extDoc.root;
            QJsonObject mdObj = rootObj.value(QStringLiteral("motionData")).toObject();
            QJsonArray arr = mdObj.value(col).toArray();
            QJsonArray nextArr;
            bool removed = false;
            for (const auto& v : arr)
            {
                if (v.toObject().value(QStringLiteral("id")).toInt(-1) == id)
                {
                    removed = true;
                    continue;
                }
                nextArr.push_back(v);
            }
            if (!removed)
                return makeErr(QStringLiteral("未找到待删除实体：%1[%2]").arg(col).arg(id));

            mdObj.insert(col, nextArr);
            rootObj.insert(QStringLiteral("motionData"), mdObj);
            MotionOcc::NativeMotionDocument updatedDoc = rec.extDoc;
            updatedDoc.root = rootObj;
            QString err;
            if (!reloadUpdatedDocumentPreservingResults(md, rec, updatedDoc, &err))
                return makeErr(err);
            return makeOk(QJsonObject{
                {QStringLiteral("collection"), col},
                {QStringLiteral("deletedId"), id}
            });
        }

        if (cmd == QLatin1String("clone_scenario"))
        {
            syncRecordToDocument(md, rec);
            const int baseId = args.value(QStringLiteral("baseId")).toInt(-1);
            const QString aType = args.value(QStringLiteral("analysisType")).toString(QStringLiteral("Dynamic"));
            const QString newName = args.value(QStringLiteral("name")).toString(QStringLiteral("派生工况"));
            const auto* src = rec.scenarios.getData(baseId);
            if (!src)
                return makeErr(QStringLiteral("源方案 #%1 不存在。").arg(baseId));

            const int newId = rec.scenarios.createID();
            const QString finalName = rec.createMotionName(MxFunctions::Physical_MotionScenario, newName);
            auto* cloned = new MechMotionData::mMotionScenario(newId, finalName);
            cloned->setEndTime(src->getEndTime());
            cloned->setStepSize(src->getStepSize());
            cloned->setGravity(src->getGravity());
            for (const auto& cr : src->getCurveRequests())
                cloned->addCurveRequest(cr);
            rec.scenarios.addData(cloned);
            syncRecordToDocument(md, rec);
            setRecordExtensionFields(md, rec, QStringLiteral("scenarios"), newId,
                                     QJsonObject{{QStringLiteral("analysisType"), aType}});
            emit MotionWorkbenchSignals::instance()->createUpdateMotionScenarioSig(true, newId);
            emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(md->getModelDataID());
            emit MxFunctions::mGlobalSignals::getInstance()->updateModelTree();
            return makeOk(QJsonObject{
                {QStringLiteral("id"), newId},
                {QStringLiteral("name"), finalName},
                {QStringLiteral("analysisType"), aType}
            });
        }

        if (cmd == QLatin1String("solve"))
        {
            syncRecordToDocument(md, rec);
            const int reqSid = args.value(QStringLiteral("scenarioId")).toInt(0);
            QVector<int> targets;
            if (reqSid <= 0)
            {
                for (int sid : rec.scenarios.getAllIDs())
                    targets.push_back(sid);
            }
            else
            {
                targets.push_back(reqSid);
            }
            if (targets.isEmpty())
                return makeErr(QStringLiteral("当前模型没有可求解的方案。"));

            QJsonArray solvedArr;
            for (int sid : targets)
            {
                QElapsedTimer tSolve;
                tSolve.start();
                MotionOcc::NativeMotionInput prepared;
                QString err;
                if (!prepareBaseNativeMotion(md, rec, sid, prepared, err))
                    return makeErr(QStringLiteral("方案 #%1 前处理失败：%2").arg(sid).arg(err));

                MotionOcc::RigidResult result;
                MotionOcc::SolverCallbacks cb;
                if (MotionOcc::solveNativeMotion(prepared, result, err, cb) != MotionOcc::SolveStatus::Completed)
                    return makeErr(QStringLiteral("方案 #%1 求解失败：%2").arg(sid).arg(err));

                syncSolvedResultToScenario(md, rec, sid, prepared, result);
                emit MotionWorkbenchSignals::instance()->solveFinishedSig(sid, true);

                const auto* sc = rec.scenarios.getData(sid);
                QJsonObject sObj;
                sObj.insert(QStringLiteral("scenarioId"), sid);
                sObj.insert(QStringLiteral("name"), sc ? sc->getName() : QStringLiteral("方案#%1").arg(sid));
                sObj.insert(QStringLiteral("frames"), static_cast<int>(result.frames.size()));
                sObj.insert(QStringLiteral("channels"), static_cast<int>(result.channels.size()));
                sObj.insert(QStringLiteral("flexBodies"), static_cast<int>(result.flexBodies.size()));
                sObj.insert(QStringLiteral("elapsedMs"), static_cast<qint64>(tSolve.elapsed()));
                sObj.insert(QStringLiteral("diagnostics"), QJsonArray::fromStringList(result.diagnostics));
                solvedArr.push_back(sObj);
            }
            emit MxFunctions::mGlobalSignals::getInstance()->updateModelTree();
            return makeOk(QJsonObject{{QStringLiteral("solved"), solvedArr}});
        }

        if (cmd == QLatin1String("list_channels"))
        {
            const int sid = args.value(QStringLiteral("scenarioId")).toInt(1);
            const auto itRes = rec.solvedResults.find(sid);
            if (itRes == rec.solvedResults.end() || !itRes->second || itRes->second->frames.empty())
                return makeErr(QStringLiteral("方案 #%1 尚未求解或结果为空。").arg(sid));
            syncRecordToDocument(md, rec);
            const auto channels = collectFlattenedChannels(rec, *itRes->second);
            QJsonArray arr;
            for (const auto& ch : channels)
            {
                QJsonObject o;
                o.insert(QStringLiteral("key"), ch.key);
                o.insert(QStringLiteral("name"), ch.name);
                o.insert(QStringLiteral("sourceType"), ch.sourceType);
                o.insert(QStringLiteral("sourceId"), ch.sourceId);
                o.insert(QStringLiteral("variable"), ch.variable);
                o.insert(QStringLiteral("unit"), ch.unit);
                o.insert(QStringLiteral("stats"), computeSeriesStats(ch.values));
                arr.push_back(o);
            }
            return makeOk(arr);
        }

        if (cmd == QLatin1String("get_channel"))
        {
            const int sid = args.value(QStringLiteral("scenarioId")).toInt(1);
            const QString query = args.value(QStringLiteral("query")).toString().trimmed();
            const bool includeSeries = args.value(QStringLiteral("includeSeries")).toBool(true);
            const auto itRes = rec.solvedResults.find(sid);
            if (itRes == rec.solvedResults.end() || !itRes->second || itRes->second->frames.empty())
                return makeErr(QStringLiteral("方案 #%1 尚未求解或结果为空。").arg(sid));
            if (query.isEmpty())
                return makeErr(QStringLiteral("query 参数不能为空。"));

            syncRecordToDocument(md, rec);
            const auto& res = *itRes->second;
            const auto channels = collectFlattenedChannels(rec, res);
            const FlattenedChannel* hit = nullptr;
            // 优先精确匹配 key / name，其次不区分大小写子串匹配
            for (const auto& ch : channels)
            {
                if (ch.key.compare(query, Qt::CaseInsensitive) == 0 || ch.name.compare(query, Qt::CaseInsensitive) == 0)
                {
                    hit = &ch;
                    break;
                }
            }
            if (!hit)
            {
                for (const auto& ch : channels)
                {
                    if (ch.key.contains(query, Qt::CaseInsensitive) || ch.name.contains(query, Qt::CaseInsensitive))
                    {
                        hit = &ch;
                        break;
                    }
                }
            }
            if (!hit)
                return makeErr(QStringLiteral("方案 #%1 未匹配到通道：%2（可调用 list_channels 查看全部通道）").arg(sid).arg(query));

            QJsonObject outObj;
            outObj.insert(QStringLiteral("key"), hit->key);
            outObj.insert(QStringLiteral("name"), hit->name);
            outObj.insert(QStringLiteral("sourceType"), hit->sourceType);
            outObj.insert(QStringLiteral("sourceId"), hit->sourceId);
            outObj.insert(QStringLiteral("variable"), hit->variable);
            outObj.insert(QStringLiteral("unit"), hit->unit);
            outObj.insert(QStringLiteral("stats"), computeSeriesStats(hit->values));
            if (includeSeries)
            {
                QJsonArray timesArr, valsArr;
                for (std::size_t i = 0; i < res.frames.size(); ++i)
                {
                    timesArr.push_back(res.frames[i].seconds);
                    valsArr.push_back(i < hit->values.size() ? hit->values[i] : 0.0);
                }
                outObj.insert(QStringLiteral("times"), timesArr);
                outObj.insert(QStringLiteral("values"), valsArr);
            }
            return makeOk(outObj);
        }

        if (cmd == QLatin1String("export_csv"))
        {
            const int sid = args.value(QStringLiteral("scenarioId")).toInt(1);
            const QString outPath = args.value(QStringLiteral("path")).toString().trimmed();
            if (outPath.isEmpty())
                return makeErr(QStringLiteral("export_csv 路径为空。"));
            const auto itRes = rec.solvedResults.find(sid);
            if (itRes == rec.solvedResults.end() || !itRes->second || itRes->second->frames.empty())
                return makeErr(QStringLiteral("方案 #%1 尚未求解，无法导出 CSV。").arg(sid));
            syncRecordToDocument(md, rec);
            int chCount = 0;
            QString err;
            if (!exportScenarioCsvFile(rec, *itRes->second, outPath, &chCount, &err))
                return makeErr(err);
            return makeOk(QJsonObject{
                {QStringLiteral("path"), QDir::fromNativeSeparators(QFileInfo(outPath).absoluteFilePath())},
                {QStringLiteral("frames"), static_cast<int>(itRes->second->frames.size())},
                {QStringLiteral("channels"), chCount}
            });
        }

        if (cmd == QLatin1String("export_mxmres"))
        {
            const QString outPath = args.value(QStringLiteral("path")).toString().trimmed();
            const int onlySid = args.value(QStringLiteral("scenarioId")).toInt(0);
            if (outPath.isEmpty())
                return makeErr(QStringLiteral("export_mxmres 路径为空。"));
            QDir().mkpath(QFileInfo(outPath).absolutePath());
            QString err;
            if (!MotionResultArchive::saveToFile(outPath, md, rec, &err, onlySid > 0 ? onlySid : -1))
                return makeErr(err.isEmpty() ? QStringLiteral("导出 .mxmres 失败。") : err);
            return makeOk(QJsonObject{
                {QStringLiteral("path"), QDir::fromNativeSeparators(QFileInfo(outPath).absoluteFilePath())},
                {QStringLiteral("bytes"), static_cast<qint64>(QFileInfo(outPath).size())}
            });
        }

        if (cmd == QLatin1String("export_loads"))
        {
            const int sid = args.value(QStringLiteral("scenarioId")).toInt(1);
            const QString fmtStr = args.value(QStringLiteral("format")).toString(QStringLiteral("csv")).toLower();
            const int jointId = args.value(QStringLiteral("jointId")).toInt(1);
            const int nodeId = args.value(QStringLiteral("nodeId")).toInt(1);
            const QString outPath = args.value(QStringLiteral("path")).toString().trimmed();
            if (outPath.isEmpty())
                return makeErr(QStringLiteral("export_loads 路径为空。"));
            const auto itRes = rec.solvedResults.find(sid);
            const auto itInp = rec.solvedInputs.find(sid);
            if (itRes == rec.solvedResults.end() || !itRes->second || itInp == rec.solvedInputs.end() || !itInp->second)
                return makeErr(QStringLiteral("方案 #%1 尚未求解，无法导出载荷。").arg(sid));

            MotionOcc::NativeLoadExportOptions opts;
            opts.nodeId = nodeId;
            opts.frames = MotionOcc::NativeLoadFrames::Maximum;
            if (fmtStr == QLatin1String("mx")) opts.format = MotionOcc::NativeLoadFormat::MxSimMx;
            else if (fmtStr == QLatin1String("bdf")) opts.format = MotionOcc::NativeLoadFormat::NastranBdf;
            else if (fmtStr == QLatin1String("inp")) opts.format = MotionOcc::NativeLoadFormat::AbaqusInp;
            else if (fmtStr == QLatin1String("cdb")) opts.format = MotionOcc::NativeLoadFormat::AnsysCdb;
            else opts.format = MotionOcc::NativeLoadFormat::Csv;

            QDir().mkpath(QFileInfo(outPath).absolutePath());
            QString err;
            if (!MotionOcc::exportNativeLoads(outPath, *itInp->second, *itRes->second, {QStringLiteral("joints"), jointId}, opts, err))
                return makeErr(err);
            return makeOk(QJsonObject{
                {QStringLiteral("path"), QDir::fromNativeSeparators(QFileInfo(outPath).absoluteFilePath())},
                {QStringLiteral("format"), fmtStr}
            });
        }

        if (cmd == QLatin1String("export_report"))
        {
            const int sid = args.value(QStringLiteral("scenarioId")).toInt(1);
            const QString outPath = args.value(QStringLiteral("path")).toString().trimmed();
            if (outPath.isEmpty())
                return makeErr(QStringLiteral("export_report 路径为空。"));
            auto* hub = MotionPanelHub::instance();
            hub->openCurvePanel(sid);
            QString err;
            if (!hub->activeCurvePanel() || !hub->activeCurvePanel()->exportScenarioAnalysisReport(outPath, &err))
                return makeErr(err.isEmpty() ? QStringLiteral("报告导出失败。") : err);
            return makeOk(QJsonObject{{QStringLiteral("path"), QDir::fromNativeSeparators(QFileInfo(outPath).absoluteFilePath())}});
        }

        if (cmd == QLatin1String("run_dsl"))
        {
            const QString script = args.value(QStringLiteral("script")).toString();
            MechMainWindow::mMotionScriptAutomationPanel runner;
            QStringList logs;
            QString err;
            if (!runner.executeAutomationScript(script, &logs, &err))
                return makeErr(err);
            return makeOk(QJsonObject{{QStringLiteral("logs"), QJsonArray::fromStringList(logs)}});
        }

        return makeErr(QStringLiteral("未知命令：%1").arg(cmd));
    }

    bool MotionPythonBridge::tryScheduleCliMode(QMainWindow* mainWindow, const QStringList& args)
    {
        auto readOptArg = [&](const QString& flag, const QString& defVal = {}) -> QString {
            const int idx = args.indexOf(flag);
            if (idx >= 0 && idx + 1 < args.size() && !args[idx + 1].startsWith(QLatin1String("--")))
                return args[idx + 1];
            return defVal;
        };

        // 1. 无界面批量求解入口：MxMotion.exe --motion-solve <input.motion.json> [options]
        const int solveIdx = args.indexOf(QStringLiteral("--motion-solve"));
        if (solveIdx >= 0)
        {
            const QString inputJson = (solveIdx + 1 < args.size() && !args[solveIdx + 1].startsWith(QLatin1String("--")))
                ? QFileInfo(args[solveIdx + 1]).absoluteFilePath()
                : QString();
            const QString scenArg = readOptArg(QStringLiteral("--scenario"), QStringLiteral("all"));
            const QString outDirArg = readOptArg(QStringLiteral("--out-dir"));
            const QString summaryArg = readOptArg(QStringLiteral("--summary"));
            const bool wantCsv = args.contains(QStringLiteral("--export-csv"));
            const QString csvExplicitPath = readOptArg(QStringLiteral("--export-csv"));
            const QString mxmresPath = readOptArg(QStringLiteral("--export-mxmres"));
            const QString loadsSpec = readOptArg(QStringLiteral("--export-loads"));

            qApp->setProperty("mxmotion_silent_ui", true);
            if (mainWindow)
                mainWindow->hide();

            QTimer::singleShot(120, mainWindow, [=]() {
                if (mainWindow)
                    mainWindow->hide();

                QJsonObject report;
                report.insert(QStringLiteral("ok"), false);
                report.insert(QStringLiteral("inputJson"), QDir::fromNativeSeparators(inputJson));

                auto finishAndExit = [&](int code) {
                    const QByteArray payload = QJsonDocument(report).toJson(QJsonDocument::Indented);
                    if (!summaryArg.trimmed().isEmpty())
                    {
                        QDir().mkpath(QFileInfo(summaryArg).absolutePath());
                        QSaveFile sf(summaryArg);
                        if (sf.open(QIODevice::WriteOnly | QIODevice::Truncate))
                        {
                            sf.write(payload);
                            sf.commit();
                        }
                    }
                    std::cout << payload.constData() << std::endl;
                    std::cout.flush();
                    std::_Exit(code);
                };

                if (inputJson.isEmpty() || !QFileInfo::exists(inputJson))
                {
                    report.insert(QStringLiteral("error"), QStringLiteral("输入 JSON 不存在：%1").arg(inputJson));
                    finishAndExit(2);
                }

                const QJsonObject impResp = dispatchJsonCommand(QJsonObject{
                    {QStringLiteral("cmd"), QStringLiteral("import_json")},
                    {QStringLiteral("args"), QJsonObject{
                        {QStringLiteral("path"), inputJson},
                        {QStringLiteral("newModel"), true}
                    }}
                });
                if (!impResp.value(QStringLiteral("ok")).toBool())
                {
                    report.insert(QStringLiteral("error"), impResp.value(QStringLiteral("error")).toString());
                    finishAndExit(3);
                }

                const int reqSid = (scenArg.compare(QStringLiteral("all"), Qt::CaseInsensitive) == 0) ? 0 : scenArg.toInt();
                const QJsonObject solveResp = dispatchJsonCommand(QJsonObject{
                    {QStringLiteral("cmd"), QStringLiteral("solve")},
                    {QStringLiteral("args"), QJsonObject{{QStringLiteral("scenarioId"), reqSid}}}
                });
                if (!solveResp.value(QStringLiteral("ok")).toBool())
                {
                    report.insert(QStringLiteral("error"), solveResp.value(QStringLiteral("error")).toString());
                    finishAndExit(4);
                }

                const QString baseOutDir = outDirArg.trimmed().isEmpty()
                    ? QFileInfo(inputJson).absolutePath()
                    : QDir(outDirArg).absolutePath();
                const QString baseStem = QFileInfo(inputJson).completeBaseName();

                QJsonArray solvedArr = solveResp.value(QStringLiteral("data")).toObject().value(QStringLiteral("solved")).toArray();
                QJsonArray enrichedScenarios;
                for (int i = 0; i < solvedArr.size(); ++i)
                {
                    QJsonObject sObj = solvedArr[i].toObject();
                    const int sid = sObj.value(QStringLiteral("scenarioId")).toInt();
                    const QJsonObject chResp = dispatchJsonCommand(QJsonObject{
                        {QStringLiteral("cmd"), QStringLiteral("list_channels")},
                        {QStringLiteral("args"), QJsonObject{{QStringLiteral("scenarioId"), sid}}}
                    });
                    if (chResp.value(QStringLiteral("ok")).toBool())
                        sObj.insert(QStringLiteral("channelSummaries"), chResp.value(QStringLiteral("data")).toArray());

                    if (wantCsv)
                    {
                        const QString csvPath = (!csvExplicitPath.trimmed().isEmpty() && solvedArr.size() == 1)
                            ? QFileInfo(csvExplicitPath).absoluteFilePath()
                            : QDir(baseOutDir).filePath(QStringLiteral("%1_scenario_%2.csv").arg(baseStem).arg(sid));
                        const QJsonObject csvResp = dispatchJsonCommand(QJsonObject{
                            {QStringLiteral("cmd"), QStringLiteral("export_csv")},
                            {QStringLiteral("args"), QJsonObject{
                                {QStringLiteral("scenarioId"), sid},
                                {QStringLiteral("path"), csvPath}
                            }}
                        });
                        if (csvResp.value(QStringLiteral("ok")).toBool())
                            sObj.insert(QStringLiteral("csvPath"), csvResp.value(QStringLiteral("data")).toObject().value(QStringLiteral("path")));
                    }
                    enrichedScenarios.push_back(sObj);
                }

                if (!mxmresPath.trimmed().isEmpty())
                {
                    const QJsonObject resResp = dispatchJsonCommand(QJsonObject{
                        {QStringLiteral("cmd"), QStringLiteral("export_mxmres")},
                        {QStringLiteral("args"), QJsonObject{
                            {QStringLiteral("path"), mxmresPath},
                            {QStringLiteral("scenarioId"), reqSid}
                        }}
                    });
                    if (!resResp.value(QStringLiteral("ok")).toBool())
                    {
                        report.insert(QStringLiteral("error"), resResp.value(QStringLiteral("error")).toString());
                        finishAndExit(5);
                    }
                    report.insert(QStringLiteral("mxmres"), resResp.value(QStringLiteral("data")));
                }

                if (!loadsSpec.trimmed().isEmpty())
                {
                    // 格式：scenarioId:fmt:jointId:nodeId:outputPath（支持 Windows 盘符路径中的冒号）
                    const QStringList parts = loadsSpec.split(QLatin1Char(':'));
                    if (parts.size() >= 5)
                    {
                        const int lSid = parts[0].toInt();
                        const QString lFmt = parts[1];
                        const int lJoint = parts[2].toInt();
                        const int lNode = parts[3].toInt();
                        const QString lPath = parts.mid(4).join(QLatin1Char(':'));
                        const QJsonObject lResp = dispatchJsonCommand(QJsonObject{
                            {QStringLiteral("cmd"), QStringLiteral("export_loads")},
                            {QStringLiteral("args"), QJsonObject{
                                {QStringLiteral("scenarioId"), lSid},
                                {QStringLiteral("format"), lFmt},
                                {QStringLiteral("jointId"), lJoint},
                                {QStringLiteral("nodeId"), lNode},
                                {QStringLiteral("path"), lPath}
                            }}
                        });
                        if (!lResp.value(QStringLiteral("ok")).toBool())
                        {
                            report.insert(QStringLiteral("error"), lResp.value(QStringLiteral("error")).toString());
                            finishAndExit(6);
                        }
                        report.insert(QStringLiteral("loadsExport"), lResp.value(QStringLiteral("data")));
                    }
                }

                report.insert(QStringLiteral("ok"), true);
                report.insert(QStringLiteral("scenarios"), enrichedScenarios);
                finishAndExit(0);
            });
            return true;
        }

        // 2. 无界面内置 Python 3.7 脚本执行入口：MxMotion.exe --motion-run-py <script.py> [--model <file.motion.json>] [--out-log <path>]
        const int runPyIdx = args.indexOf(QStringLiteral("--motion-run-py"));
        if (runPyIdx >= 0)
        {
            const QString scriptPath = (runPyIdx + 1 < args.size() && !args[runPyIdx + 1].startsWith(QLatin1String("--")))
                ? QFileInfo(args[runPyIdx + 1]).absoluteFilePath()
                : QString();
            const QString modelPath = readOptArg(QStringLiteral("--model"));
            const QString outLogPath = readOptArg(QStringLiteral("--out-log"));

            qApp->setProperty("mxmotion_silent_ui", true);
            if (mainWindow)
                mainWindow->hide();

            QTimer::singleShot(120, mainWindow, [=]() {
                if (mainWindow)
                    mainWindow->hide();

                auto writeLog = [&](const QString& text) {
                    if (!outLogPath.trimmed().isEmpty())
                    {
                        QDir().mkpath(QFileInfo(outLogPath).absolutePath());
                        QSaveFile sf(outLogPath);
                        if (sf.open(QIODevice::WriteOnly | QIODevice::Truncate))
                        {
                            sf.write(text.toUtf8());
                            sf.commit();
                        }
                    }
                };

                if (scriptPath.isEmpty() || !QFileInfo::exists(scriptPath))
                {
                    const QString msg = QStringLiteral("[MOTION-RUN-PY] Python 脚本文件不存在：%1").arg(scriptPath);
                    std::cerr << msg.toUtf8().constData() << std::endl;
                    writeLog(msg);
                    std::_Exit(2);
                }

                ensureActiveModelData();
                if (!modelPath.trimmed().isEmpty())
                {
                    const QJsonObject impResp = dispatchJsonCommand(QJsonObject{
                        {QStringLiteral("cmd"), QStringLiteral("import_json")},
                        {QStringLiteral("args"), QJsonObject{
                            {QStringLiteral("path"), QFileInfo(modelPath).absoluteFilePath()},
                            {QStringLiteral("newModel"), false}
                        }}
                    });
                    if (!impResp.value(QStringLiteral("ok")).toBool())
                    {
                        const QString msg = QStringLiteral("[MOTION-RUN-PY] 模型导入失败：%1")
                                                .arg(impResp.value(QStringLiteral("error")).toString());
                        std::cerr << msg.toUtf8().constData() << std::endl;
                        writeLog(msg);
                        std::_Exit(3);
                    }
                }

                QFile sf(scriptPath);
                if (!sf.open(QIODevice::ReadOnly))
                {
                    const QString msg = QStringLiteral("[MOTION-RUN-PY] 无法读取脚本：%1").arg(scriptPath);
                    std::cerr << msg.toUtf8().constData() << std::endl;
                    writeLog(msg);
                    std::_Exit(4);
                }
                const QString code = QString::fromUtf8(sf.readAll());
                QString pyStdout, pyErr;
                const bool ok = executeEmbeddedPython(code, &pyStdout, &pyErr, scriptPath);
                if (!pyStdout.isEmpty())
                {
                    std::cout << pyStdout.toUtf8().constData();
                    if (!pyStdout.endsWith(QLatin1Char('\n')))
                        std::cout << '\n';
                    std::cout.flush();
                }
                if (!ok)
                {
                    std::cerr << pyErr.toUtf8().constData() << std::endl;
                    writeLog(pyStdout + QStringLiteral("\n[ERROR]\n") + pyErr);
                    std::_Exit(5);
                }
                writeLog(pyStdout);
                std::_Exit(0);
            });
            return true;
        }

        // 3. A 档界面美化 + 小迈助手 + Word 报告生成器实机抓图与闭环验收：--motion-tierA-showcase <outDir> <caseJson>
        const int showIdx = args.indexOf(QStringLiteral("--motion-tierA-showcase"));
        if (showIdx >= 0)
        {
            const QString outDir = (showIdx + 1 < args.size() && !args[showIdx + 1].startsWith(QLatin1String("--")))
                ? QDir(args[showIdx + 1]).absolutePath()
                : QDir(QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir/tierA_showcase")).absolutePath();
            const QString caseJson = (showIdx + 2 < args.size() && !args[showIdx + 2].startsWith(QLatin1String("--")))
                ? QFileInfo(args[showIdx + 2]).absoluteFilePath()
                : QString();

            qApp->setProperty("mxmotion_silent_ui", true);
            QTimer::singleShot(350, mainWindow, [=]() {
                QDir().mkpath(outDir);
                if (mainWindow)
                {
                    mainWindow->resize(1600, 960);
                    mainWindow->show();
                    MotionFloatingTheme::applyToMainWindow(mainWindow);
                }
                pumpEventsMs(250);

                if (!caseJson.isEmpty() && QFileInfo::exists(caseJson))
                {
                    dispatchJsonCommand(QJsonObject{
                        {QStringLiteral("cmd"), QStringLiteral("import_json")},
                        {QStringLiteral("args"), QJsonObject{{QStringLiteral("path"), caseJson}, {QStringLiteral("newModel"), true}}}
                    });
                    dispatchJsonCommand(QJsonObject{
                        {QStringLiteral("cmd"), QStringLiteral("solve")},
                        {QStringLiteral("args"), QJsonObject{{QStringLiteral("scenarioId"), 1}}}
                    });
                    pumpEventsMs(250);
                }

                // 辅助全窗合成抓图（规避 OpenGL 预乘 Alpha 问题）
                auto grabWindowClean = [&]() -> QImage {
                    QImage canvas = mainWindow->grab().toImage().convertToFormat(QImage::Format_RGB32);
                    const qreal dpr = mainWindow->devicePixelRatioF();
                    if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
                    {
                        if (auto* pre = vm->getPreRenderWidget())
                        {
                            if (auto* glw = qobject_cast<QOpenGLWidget*>(pre->getOsgWidget()))
                            {
                                if (glw->isVisible() && glw->width() > 10 && glw->height() > 10)
                                {
                                    QImage glImg = MotionMediaExporter::captureActiveViewportImage(1.0, glw->width(), glw->height());
                                    if (!glImg.isNull())
                                    {
                                        const QPoint tl = glw->mapTo(mainWindow, QPoint(0, 0));
                                        QPainter p(&canvas);
                                        p.drawImage(QRect(qRound(tl.x() * dpr), qRound(tl.y() * dpr),
                                                          qRound(glw->width() * dpr), qRound(glw->height() * dpr)), glImg);
                                    }
                                }
                            }
                        }
                    }
                    return canvas;
                };

                // 图 1：悬浮岛主工作区 + 接触/曲线面板
                MotionPanelHub::instance()->openCurvePanel(1);
                MotionFloatingTheme::applyToMainWindow(mainWindow);
                pumpEventsMs(300);
                grabWindowClean().save(QDir(outDir).filePath(QStringLiteral("after_01_floating_workspace.png")));

                // 图 2：小迈 6 关节悬浮助手 + 对话抽屉（真实运行离线模型体检与结果解读 + 定位/拖拽校验）
                MotionXiaoMaiController::instance()->showAndOpenChat();
                pumpEventsMs(180);
                bool xmUxOk = false;
                if (auto* xm = MotionXiaoMaiController::instance()->assistant())
                {
                    const QRect hostClient(mainWindow->mapToGlobal(QPoint(0, 0)), mainWindow->size());
                    const QPoint xmCenter = xm->geometry().center();
                    const bool bottomRightOk = (xmCenter.x() > hostClient.center().x())
                        && (xmCenter.y() > hostClient.center().y());

                    // 进程内模拟拖拽对话窗标题栏 (-120, -80)，校验真正可拖动且 syncToHostGeometry 不会弹回
                    bool drawerDragOk = false;
                    if (QWidget* cw = xm->chatWindow())
                    {
                        if (QFrame* hdr = cw->findChild<QFrame*>(QStringLiteral("XiaoMaiHeaderBand")))
                        {
                            const QPoint beforePos = cw->pos();
                            const QPoint hdrPt(78, hdr->height() / 2);
                            const QPoint localStart = hdr->mapTo(cw, hdrPt);
                            const QPoint globalStart = cw->mapToGlobal(localStart);
                            const QPoint globalEnd = globalStart + QPoint(-120, -80);
                            QMouseEvent evPress(QEvent::MouseButtonPress, localStart, globalStart, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                            QMouseEvent evMove(QEvent::MouseMove, localStart + QPoint(-120, -80), globalEnd, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
                            QMouseEvent evRel(QEvent::MouseButtonRelease, localStart + QPoint(-120, -80), globalEnd, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                            QCoreApplication::sendEvent(cw, &evPress);
                            QCoreApplication::sendEvent(cw, &evMove);
                            QCoreApplication::sendEvent(cw, &evRel);
                            const QPoint afterDrag = cw->pos();
                            xm->syncToHostGeometry();
                            const QPoint afterSync = cw->pos();
                            drawerDragOk = ((afterDrag - beforePos).manhattanLength() >= 100)
                                && ((afterSync - afterDrag).manhattanLength() <= 2);
                            // 归位后截标准图
                            xm->resetDefaultAnchor();
                        }
                    }

                    xm->sendProgrammaticPrompt(QStringLiteral("diagnose"));
                    pumpEventsMs(150);
                    xm->sendProgrammaticPrompt(QStringLiteral("interpret"));
                    pumpEventsMs(250);
                    QImage xmCanvas = grabWindowClean();
                    {
                        QPainter p(&xmCanvas);
                        xm->compositeOnto(p, mainWindow->mapToGlobal(QPoint(0, 0)));
                    }
                    xmCanvas.save(QDir(outDir).filePath(QStringLiteral("after_02_xiaomai_chat.png")));
                    xm->setUserEnabled(false);
                    xm->setChatOpen(false);
                    xm->hide();

                    xmUxOk = bottomRightOk && drawerDragOk;
                    QFile uxFile(QDir(outDir).filePath(QStringLiteral("xiaomai_ux_check.json")));
                    if (uxFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
                    {
                        const QJsonObject rep{
                            {QStringLiteral("bottomRightOk"), bottomRightOk},
                            {QStringLiteral("drawerDragOk"), drawerDragOk},
                            {QStringLiteral("xmPos"), QStringLiteral("%1,%2").arg(xm->x()).arg(xm->y())},
                            {QStringLiteral("hostClient"), QStringLiteral("%1,%2 %3x%4").arg(hostClient.x()).arg(hostClient.y()).arg(hostClient.width()).arg(hostClient.height())}
                        };
                        uxFile.write(QJsonDocument(rep).toJson(QJsonDocument::Indented));
                    }
                }

                // 图 3：多模板签审报告生成器弹窗 + 真实导出 Word (.docx)
                AnalysisReportPayload payload;
                QString rErr;
                bool docxOk = false;
                if (auto* cp = MotionPanelHub::instance()->activeCurvePanel())
                {
                    if (cp->buildAnalysisReportPayload(payload, &rErr))
                    {
                        MotionReportBuilderDialog dlg(payload, mainWindow);
                        dlg.show();
                        pumpEventsMs(250);
                        dlg.grab().save(QDir(outDir).filePath(QStringLiteral("after_03_report_builder.png")));

                        MotionReportBuildOptions opts;
                        opts.templateId = MotionReportTemplateId::InstituteSignoff;
                        opts.projectNumber = QStringLiteral("MXM-2026-001");
                        opts.assemblyTag = payload.modelName;
                        opts.companyName = QStringLiteral("迈曦软件 MxSim.Motion");
                        opts.author = QStringLiteral("仿真工程师");
                        opts.checker = QStringLiteral("技术主管");
                        opts.approver = QStringLiteral("总设计师");
                        opts.conclusionNote = QStringLiteral("模型求解收敛稳定，关键接触冲击与缓冲响应满足工程设计要求。");
                        const QString docxPath = QDir(outDir).filePath(QStringLiteral("sample_multibody_report.docx"));
                        docxOk = MotionReportBuilderDialog::exportTemplatedDocx(payload, opts, docxPath, &rErr);
                        dlg.hide();
                    }
                }

                // 图 4：新版 AI 模型与工具配置现代卡片弹窗
                {
                    LlmConfigDialog cfgDlg(mainWindow);
                    cfgDlg.show();
                    pumpEventsMs(220);
                    cfgDlg.grab().save(QDir(outDir).filePath(QStringLiteral("after_04_llm_config.png")));
                    cfgDlg.hide();
                }

                std::cout << "[TIERA-SHOWCASE] DONE docxOk=" << (docxOk ? 1 : 0) << std::endl;
                std::cout.flush();
                std::_Exit(docxOk ? 0 : 1);
            });
            return true;
        }

        return false;
    }
} // namespace MxMotionExt

extern "C"
{
    const char* mxMotionPyInvoke(const char* requestJsonUtf8)
    {
        QJsonObject resp;
        if (!requestJsonUtf8)
        {
            resp.insert(QStringLiteral("ok"), false);
            resp.insert(QStringLiteral("error"), QStringLiteral("空请求字符串"));
        }
        else
        {
            QJsonParseError parseErr;
            const QJsonDocument doc = QJsonDocument::fromJson(QByteArray(requestJsonUtf8), &parseErr);
            if (parseErr.error != QJsonParseError::NoError || !doc.isObject())
            {
                resp.insert(QStringLiteral("ok"), false);
                resp.insert(QStringLiteral("error"), QStringLiteral("JSON 请求解析失败：%1").arg(parseErr.errorString()));
            }
            else
            {
                resp = MxMotionExt::MotionPythonBridge::dispatchJsonCommand(doc.object());
            }
        }

        const QByteArray bytes = QJsonDocument(resp).toJson(QJsonDocument::Compact);
        char* buf = new char[static_cast<std::size_t>(bytes.size()) + 1];
        std::memcpy(buf, bytes.constData(), static_cast<std::size_t>(bytes.size()));
        buf[bytes.size()] = '\0';
        return buf;
    }

    void mxMotionPyFree(const char* responseUtf8)
    {
        delete[] responseUtf8;
    }
}
