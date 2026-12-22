#pragma execution_character_set("utf-8")

#include "MotionPythonBridge.h"

#include "BaseMotionPrepare.h"
#include "MotionAssemblyJointBuilder.h"
#include "MotionClearanceInspector.h"
#include "MotionDesignOptimizer.h"
#include "MotionJsonBridge.h"
#include "MotionLinearizationEngine.h"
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
#include "mGeoManager.h"
#include "mGlobalSignals.h"
#include "mMeshData.h"
#include "mModelData.h"
#include "mMotionAssemblyJointPanel.h"
#include "mMotionCurvePanel.h"
#include "mMotionJointSymbolHelper.h"
#include "mMotionResultData.h"
#include "mMotionScenario.h"
#include "mMotionScriptAutomationPanel.h"
#include "mPythonAgent.h"
#include "mTreeModel.h"
#include "mTreeView.h"
#include "mViewTreeFunction.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mxr/view/CCSMPreRender.h"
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
#include <QThread>
#include <QTimer>
#include <QUuid>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <iostream>
#include <map>
#include <mutex>
#include <thread>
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
        std::atomic<std::atomic<bool>*> g_activeCancelFlag{nullptr};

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

        QVector<ModelData::mModelData*> listOpenMotionModels()
        {
            QVector<ModelData::mModelData*> out;
            auto* vmm = MechPreData::mViewportModelManager::getInstance();
            if (!vmm)
                return out;
            std::vector<int> ids = vmm->getAllModelDataID();
            std::sort(ids.begin(), ids.end());
            for (int id : ids)
            {
                if (vmm->isPostModel(id))
                    continue;
                auto* vm = vmm->getViewportModel(id);
                if (vm && vm->getModelData())
                    out.push_back(vm->getModelData());
            }
            if (out.isEmpty())
            {
                if (auto* cur = activeModelData())
                    out.push_back(cur);
            }
            return out;
        }

        QJsonObject buildSingleModelSummary(ModelData::mModelData* m, int activeId)
        {
            QJsonObject obj;
            if (!m)
                return obj;
            auto& r = mxMotionRecord(m);
            syncRecordToDocument(m, r);
            const int mid = m->getModelDataID();
            obj.insert(QStringLiteral("modelId"), mid);
            obj.insert(QStringLiteral("modelName"), m->getModelDataName());
            obj.insert(QStringLiteral("isActive"), mid == activeId);
            if (!r.lastProjectOrJsonPath.trimmed().isEmpty())
                obj.insert(QStringLiteral("sourceFile"), QFileInfo(r.lastProjectOrJsonPath).fileName());
            if (!r.sourceCadFilePath.trimmed().isEmpty())
                obj.insert(QStringLiteral("cadFile"), QFileInfo(r.sourceCadFilePath).fileName());
            obj.insert(QStringLiteral("bodies"), static_cast<int>(r.bodies.getAllIDs().size()));
            obj.insert(QStringLiteral("joints"), static_cast<int>(r.joints.getAllIDs().size()));

            QJsonArray scArr;
            QJsonArray solvedIds;
            for (int sid : r.scenarios.getAllIDs())
            {
                const auto* sc = r.scenarios.getData(sid);
                const auto itRes = r.solvedResults.find(sid);
                const bool solved = (itRes != r.solvedResults.end() && itRes->second && !itRes->second->frames.empty());
                if (solved)
                    solvedIds.push_back(sid);
                QJsonObject sObj;
                sObj.insert(QStringLiteral("id"), sid);
                sObj.insert(QStringLiteral("name"), sc ? sc->getName() : QStringLiteral("方案#%1").arg(sid));
                sObj.insert(QStringLiteral("solved"), solved);
                if (solved)
                {
                    sObj.insert(QStringLiteral("frames"), static_cast<int>(itRes->second->frames.size()));
                    sObj.insert(QStringLiteral("channels"), static_cast<int>(itRes->second->channels.size()));
                }
                scArr.push_back(sObj);
            }
            obj.insert(QStringLiteral("scenarios"), scArr);
            obj.insert(QStringLiteral("solvedScenarioIds"), solvedIds);
            return obj;
        }

        bool switchActiveMotionModel(int targetId, QString* outError = nullptr)
        {
            auto* vmm = MechPreData::mViewportModelManager::getInstance();
            auto* vm = vmm ? vmm->getViewportModel(targetId) : nullptr;
            if (!vm || !vm->getModelData())
            {
                if (outError)
                    *outError = QStringLiteral("未找到目标模型 ID=%1。").arg(targetId);
                return false;
            }
            vmm->setCurrentViewportModel(targetId);
            if (auto* bw = MechMainWindow::mBrowserWindow::getInstance())
            {
                if (auto* tv = bw->getBrowserTree())
                {
                    if (auto* tm = tv->getTreeModel())
                        tm->setCurrentModelID(targetId);
                }
            }
            if (!vm->isPostModel())
                MechMainWindow::mViewTreeFunction::activatePreViewport();
            else
                MechMainWindow::mViewTreeFunction::activatePostViewport();
            emit MxFunctions::mGlobalSignals::getInstance()->updateModelTree();
            MechMainWindow::mMotionJointSymbolHelper::syncVisibleMotionSymbolsToViewport();
            pumpEventsMs(30);
            return true;
        }

        ModelData::mModelData* resolveTargetModelData(const QJsonObject& args, QString* outError = nullptr)
        {
            const QVector<ModelData::mModelData*> models = listOpenMotionModels();
            int reqId = -1;
            QString reqName;

            auto parseSelectorValue = [&](const QJsonValue& v) {
                if (v.isUndefined() || v.isNull())
                    return;
                if (v.isDouble())
                {
                    const int iv = v.toInt(-1);
                    if (iv > 0) reqId = iv;
                }
                else if (v.isString())
                {
                    const QString s = v.toString().trimmed();
                    if (s.isEmpty())
                        return;
                    bool okInt = false;
                    const int iv = s.toInt(&okInt);
                    if (okInt && iv > 0)
                        reqId = iv;
                    else
                        reqName = s;
                }
            };

            parseSelectorValue(args.value(QStringLiteral("model")));
            parseSelectorValue(args.value(QStringLiteral("model_name")));
            parseSelectorValue(args.value(QStringLiteral("modelName")));
            parseSelectorValue(args.value(QStringLiteral("model_id")));
            parseSelectorValue(args.value(QStringLiteral("modelId")));

            if (reqId <= 0 && reqName.isEmpty())
                return activeModelData();

            if (reqId > 0)
            {
                for (auto* m : models)
                {
                    if (m && m->getModelDataID() == reqId)
                        return m;
                }
            }

            if (!reqName.isEmpty())
            {
                // 1) 精确匹配模型名称
                for (auto* m : models)
                {
                    if (m && m->getModelDataName().trimmed().compare(reqName, Qt::CaseInsensitive) == 0)
                        return m;
                }
                // 2) 识别“模型2 / 模型 2 / #2 / model 2 / 多体动力学2”中的序号并匹配
                QRegularExpression rxNum(QStringLiteral("(?:^#|模型\\s*|model\\s*|多体动力学[-_\\s]*)(\\d+)$"),
                                         QRegularExpression::CaseInsensitiveOption);
                const auto numMatch = rxNum.match(reqName);
                if (numMatch.hasMatch())
                {
                    const int parsedId = numMatch.captured(1).toInt();
                    for (auto* m : models)
                    {
                        if (m && m->getModelDataID() == parsedId)
                            return m;
                    }
                }
                // 3) 模型名称子串匹配
                for (auto* m : models)
                {
                    if (m && m->getModelDataName().contains(reqName, Qt::CaseInsensitive))
                        return m;
                }
                // 4) 来源文件名或方案名唯一子串匹配（例如“方案A”或“方案B”）
                ModelData::mModelData* uniqueHit = nullptr;
                int hitCount = 0;
                for (auto* m : models)
                {
                    if (!m) continue;
                    const auto& r = mxMotionRecord(m);
                    bool matched = QFileInfo(r.lastProjectOrJsonPath).fileName().contains(reqName, Qt::CaseInsensitive);
                    if (!matched)
                    {
                        for (int sid : r.scenarios.getAllIDs())
                        {
                            if (const auto* sc = r.scenarios.getData(sid))
                            {
                                if (sc->getName().contains(reqName, Qt::CaseInsensitive))
                                {
                                    matched = true;
                                    break;
                                }
                            }
                        }
                    }
                    if (matched)
                    {
                        uniqueHit = m;
                        ++hitCount;
                    }
                }
                if (hitCount == 1 && uniqueHit)
                    return uniqueHit;
            }

            if (outError)
            {
                QStringList avail;
                for (auto* m : models)
                {
                    if (m)
                        avail << QStringLiteral("#%1 %2").arg(m->getModelDataID()).arg(m->getModelDataName());
                }
                *outError = QStringLiteral("未找到目标模型（请求 modelId=%1, modelName='%2'）。当前项目已打开模型：%3")
                                .arg(reqId)
                                .arg(reqName)
                                .arg(avail.isEmpty() ? QStringLiteral("无") : avail.join(QStringLiteral("、")));
            }
            return nullptr;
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

    void MotionPythonBridge::setActiveCancelFlag(std::atomic<bool>* flag)
    {
        g_activeCancelFlag.store(flag, std::memory_order_release);
    }

    std::atomic<bool>* MotionPythonBridge::activeCancelFlag()
    {
        return g_activeCancelFlag.load(std::memory_order_acquire);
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
        if (cmd == QLatin1String("import_geometry"))
        {
            const QString rawPath = args.value(QStringLiteral("path")).toString().trimmed();
            if (rawPath.isEmpty() || !QFileInfo::exists(rawPath))
                return makeErr(QStringLiteral("几何文件不存在：%1").arg(rawPath));
            const QString absPath = QFileInfo(rawPath).absoluteFilePath();
            const bool newModel = args.value(QStringLiteral("newModel")).toBool(true);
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
            auto* mdGeo = ensureActiveModelData();
            if (!mdGeo || !mdGeo->getGeoManager())
                return makeErr(QStringLiteral("当前视口几何管理器未就绪。"));

            const bool prevSilent = qApp->property("mxmotion_silent_ui").toBool();
            qApp->setProperty("mxmotion_silent_ui", true);
            mdGeo->getGeoManager()->importGeoFileSync(absPath, QFileInfo(absPath).fileName(), true);
            pumpEventsMs(200);
            qApp->setProperty("mxmotion_silent_ui", prevSilent);

            auto& recGeo = mxMotionRecord(mdGeo);
            recGeo.sourceCadFilePath = absPath;
            int partCount = 0;
            if (auto* mesh = mdGeo->getMeshData())
                partCount = static_cast<int>(mesh->getAllPartIds().size());
            return makeOk(QJsonObject{
                {QStringLiteral("modelId"), mdGeo->getModelDataID()},
                {QStringLiteral("path"), QDir::fromNativeSeparators(absPath)},
                {QStringLiteral("parts"), partCount}
            });
        }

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
            const QString issue = MotionPanelHub::instance()->importMotionJsonSync(absPath);
            pumpEventsMs(150);
            qApp->setProperty("mxmotion_silent_ui", prevSilent);
            if (!issue.isEmpty())
                return makeErr(issue);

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

        if (cmd == QLatin1String("list_models"))
        {
            auto* curMd = activeModelData();
            const int activeId = curMd ? curMd->getModelDataID() : -1;
            const QVector<ModelData::mModelData*> models = listOpenMotionModels();
            QJsonArray arr;
            for (auto* m : models)
                arr.push_back(buildSingleModelSummary(m, activeId));
            return makeOk(QJsonObject{
                {QStringLiteral("activeModelId"), activeId},
                {QStringLiteral("activeModelName"), curMd ? curMd->getModelDataName() : QString()},
                {QStringLiteral("modelCount"), arr.size()},
                {QStringLiteral("models"), arr}
            });
        }

        if (cmd == QLatin1String("switch_model"))
        {
            if (!args.contains(QStringLiteral("modelId"))
                && !args.contains(QStringLiteral("model_id"))
                && !args.contains(QStringLiteral("modelName"))
                && !args.contains(QStringLiteral("model_name"))
                && !args.contains(QStringLiteral("model")))
            {
                return makeErr(QStringLiteral("switch_model 需要传入 modelId 或 modelName 参数。"));
            }
            QString err;
            ModelData::mModelData* targetMd = resolveTargetModelData(args, &err);
            if (!targetMd)
                return makeErr(err);
            if (!switchActiveMotionModel(targetMd->getModelDataID(), &err))
                return makeErr(err);
            return makeOk(buildSingleModelSummary(targetMd, targetMd->getModelDataID()));
        }

        QString modelResolveErr;
        ModelData::mModelData* md = resolveTargetModelData(args, &modelResolveErr);
        if (!md)
            return makeErr(modelResolveErr.isEmpty()
                               ? QStringLiteral("当前没有活动多体模型（可先新建模型或调用 mxmotion.import_json）。")
                               : modelResolveErr);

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
            auto* curMd = activeModelData();
            const int activeId = curMd ? curMd->getModelDataID() : -1;
            QJsonArray wsModels;
            for (auto* m : listOpenMotionModels())
                wsModels.push_back(buildSingleModelSummary(m, activeId));

            return makeOk(QJsonObject{
                {QStringLiteral("modelId"), md->getModelDataID()},
                {QStringLiteral("modelName"), md->getModelDataName()},
                {QStringLiteral("isActive"), md->getModelDataID() == activeId},
                {QStringLiteral("activeModelId"), activeId},
                {QStringLiteral("activeModelName"), curMd ? curMd->getModelDataName() : QString()},
                {QStringLiteral("sourceFile"), rec.lastProjectOrJsonPath.isEmpty() ? QString() : QFileInfo(rec.lastProjectOrJsonPath).fileName()},
                {QStringLiteral("cadFile"), rec.sourceCadFilePath.isEmpty() ? QString() : QFileInfo(rec.sourceCadFilePath).fileName()},
                {QStringLiteral("exe"), QDir::fromNativeSeparators(QCoreApplication::applicationFilePath())},
                {QStringLiteral("counts"), counts},
                {QStringLiteral("solvedScenarioIds"), solvedIds},
                {QStringLiteral("modelCount"), wsModels.size()},
                {QStringLiteral("workspaceModels"), wsModels}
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
                std::atomic<bool>* cancelPtr = g_activeCancelFlag.load(std::memory_order_acquire);
                if (cancelPtr)
                {
                    if (cancelPtr->load())
                        return makeErr(QStringLiteral("求解已由用户中止。"));
                    cb.stopRequested = [cancelPtr]() { return cancelPtr->load(); };
                }

                MotionOcc::SolveStatus solveSt = MotionOcc::SolveStatus::Failed;
                const bool onGuiThread = (QCoreApplication::instance()
                                          && QThread::currentThread() == QCoreApplication::instance()->thread());
                if (cancelPtr && onGuiThread)
                {
                    // 当小迈在 GUI 线程执行内嵌 Python 参数扫描脚本循环调用 mxmotion.solve() 时，
                    // 将重度数值求解移至后台工作线程执行，主线程保持重绘与停止按钮即时响应，杜绝主窗口假死
                    std::atomic<bool> workerDone{false};
                    std::thread solverWorker([&]() {
                        solveSt = MotionOcc::solveNativeMotion(prepared, result, err, cb);
                        workerDone.store(true, std::memory_order_release);
                    });
                    while (!workerDone.load(std::memory_order_acquire))
                    {
                        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
                        if (!workerDone.load(std::memory_order_acquire))
                            QThread::msleep(8);
                    }
                    solverWorker.join();
                }
                else
                {
                    solveSt = MotionOcc::solveNativeMotion(prepared, result, err, cb);
                }

                if (solveSt != MotionOcc::SolveStatus::Completed)
                {
                    if (cancelPtr && cancelPtr->load())
                        return makeErr(QStringLiteral("方案 #%1 求解已由用户中止。").arg(sid));
                    return makeErr(QStringLiteral("方案 #%1 求解失败：%2").arg(sid).arg(err));
                }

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

        auto resolveTargetScenarioId = [&](const QJsonObject& a, bool preferSolved) -> int {
            const bool hasExplicit = a.contains(QStringLiteral("scenarioId")) && !a.value(QStringLiteral("scenarioId")).isNull();
            const int rawSid = a.value(QStringLiteral("scenarioId")).toInt(-1);
            if (hasExplicit && rawSid >= 0)
            {
                if (preferSolved)
                {
                    const auto it = rec.solvedResults.find(rawSid);
                    if (it != rec.solvedResults.end() && it->second && !it->second->frames.empty())
                        return rawSid;
                }
                if (rec.scenarios.getData(rawSid))
                    return rawSid;
            }
            if (preferSolved)
            {
                for (const auto& kv : rec.solvedResults)
                    if (kv.second && !kv.second->frames.empty())
                        return kv.first;
            }
            const auto allIds = rec.scenarios.getAllIDs();
            return allIds.empty() ? std::max(0, rawSid) : allIds.front();
        };

        if (cmd == QLatin1String("export_report"))
        {
            auto* prevActiveMd = activeModelData();
            const int prevActiveId = prevActiveMd ? prevActiveMd->getModelDataID() : -1;
            const bool switchedForReport = (prevActiveId > 0 && prevActiveId != md->getModelDataID())
                ? switchActiveMotionModel(md->getModelDataID())
                : false;
            struct RestoreActiveModelGuard
            {
                bool active = false;
                int prevId = -1;
                ~RestoreActiveModelGuard()
                {
                    if (active && prevId > 0)
                        switchActiveMotionModel(prevId);
                }
            } restoreModelGuard{switchedForReport, prevActiveId};

            const int sid = resolveTargetScenarioId(args, true);
            const QString outPath = args.value(QStringLiteral("path")).toString().trimmed();
            if (outPath.isEmpty())
                return makeErr(QStringLiteral("export_report 路径为空。"));
            auto* hub = MotionPanelHub::instance();
            hub->openCurvePanel(sid);
            if (!hub->activeCurvePanel())
                return makeErr(QStringLiteral("无法初始化方案 #%1 的结果曲线上下文。").arg(sid));

            const QString absOut = QFileInfo(outPath).absoluteFilePath();
            QDir().mkpath(QFileInfo(absOut).absolutePath());
            const QString ext = QFileInfo(absOut).suffix().toLower();

            QMainWindow* hostWin = nullptr;
            for (QWidget* top : QApplication::topLevelWidgets())
            {
                if (auto* mw = qobject_cast<QMainWindow*>(top))
                {
                    hostWin = mw;
                    break;
                }
            }
            const bool tempShowForFbo = (hostWin && !hostWin->isVisible());
            if (tempShowForFbo)
            {
                hostWin->setAttribute(Qt::WA_ShowWithoutActivating, true);
                hostWin->setWindowOpacity(0.01);
                hostWin->resize(1520, 920);
                hostWin->showNormal();
                hostWin->lower();
                pumpEventsMs(120);
            }
            if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
            {
                if (auto* pre = vm->getPreRenderWidget())
                {
                    if (tempShowForFbo)
                    {
                        pre->SetPerspective(mxr::Perspective::ISO1);
                        if (auto cam = pre->getCameraController())
                        {
                            cam->immediateToTargetState();
                            cam->applyStateToCamera();
                        }
                        pre->SetRotateCenterToModelCenter();
                        pre->FitView();
                    }
                    if (auto cam = pre->getCameraController())
                    {
                        cam->immediateToTargetState();
                        cam->applyStateToCamera();
                    }
                    pre->updatePaint();
                }
            }
            pumpEventsMs(90);

            AnalysisReportPayload payload;
            QString err;
            const bool okBuildPayload = hub->activeCurvePanel()->buildAnalysisReportPayload(payload, &err);
            if (tempShowForFbo && hostWin)
            {
                hostWin->hide();
                hostWin->setWindowOpacity(1.0);
            }
            if (!okBuildPayload)
                return makeErr(err.isEmpty() ? QStringLiteral("报告生成失败：请确认方案 #%1 已完成求解。").arg(sid) : err);

            const QString tplStr = args.value(QStringLiteral("template")).toString(QStringLiteral("standard")).trimmed().toLower();
            MotionReportTemplateId tplId = MotionReportTemplateId::StandardMultibody;
            if (tplStr == QLatin1String("institute") || tplStr == QLatin1String("signoff") || tplStr == QLatin1String("1"))
                tplId = MotionReportTemplateId::InstituteSignoff;
            else if (tplStr == QLatin1String("executive") || tplStr == QLatin1String("summary") || tplStr == QLatin1String("2"))
                tplId = MotionReportTemplateId::ExecutiveSummary;
            else if (tplStr == QLatin1String("english") || tplStr == QLatin1String("en") || tplStr == QLatin1String("3"))
                tplId = MotionReportTemplateId::EnglishDelivery;

            const auto preset = MotionReportBuilderDialog::templatePreset(tplId);
            MotionReportBuildOptions opts;
            opts.templateId = tplId;
            opts.incCoverSignoff = args.value(QStringLiteral("incCoverSignoff")).toBool(preset.incCoverSignoff);
            opts.incKpiSummary = args.value(QStringLiteral("incKpiSummary")).toBool(preset.incKpiSummary);
            opts.incTopology = args.value(QStringLiteral("incTopology")).toBool(preset.incTopology);
            opts.incViewportImage = args.value(QStringLiteral("incViewportImage")).toBool(preset.incViewportImage);
            opts.incCurveImage = args.value(QStringLiteral("incCurveImage")).toBool(preset.incCurveImage);
            opts.incCurveStats = args.value(QStringLiteral("incCurveStats")).toBool(preset.incCurveStats);
            opts.incFftNoise = args.value(QStringLiteral("incFftNoise")).toBool(preset.incFftNoise);
            opts.incTestCompare = args.value(QStringLiteral("incTestCompare")).toBool(preset.incTestCompare);
            opts.incFlexDiagnostics = args.value(QStringLiteral("incFlexDiagnostics")).toBool(preset.incFlexDiagnostics);
            opts.incConclusion = args.value(QStringLiteral("incConclusion")).toBool(preset.incConclusion);

            opts.reportTitle = args.value(QStringLiteral("reportTitle")).toString(args.value(QStringLiteral("title")).toString());
            opts.projectNumber = args.value(QStringLiteral("projectNumber")).toString();
            opts.assemblyTag = args.value(QStringLiteral("assemblyTag")).toString(md->getModelDataName());
            opts.companyName = args.value(QStringLiteral("companyName")).toString();
            opts.docRevision = args.value(QStringLiteral("docRevision")).toString(QStringLiteral("Rev.0"));
            opts.author = args.value(QStringLiteral("author")).toString();
            opts.checker = args.value(QStringLiteral("checker")).toString();
            opts.approver = args.value(QStringLiteral("approver")).toString();
            opts.conclusionNote = args.value(QStringLiteral("conclusionNote")).toString();

            bool okExport = false;
            if (ext == QLatin1String("docx"))
            {
                okExport = MotionReportBuilderDialog::exportTemplatedDocx(payload, opts, absOut, &err);
            }
            else if (ext == QLatin1String("pdf"))
            {
                const QString html = MotionReportBuilderDialog::buildTemplatedHtml(payload, opts);
                okExport = MotionReportBuilderDialog::exportTemplatedPdf(html, absOut, &err);
            }
            else
            {
                const QString html = MotionReportBuilderDialog::buildTemplatedHtml(payload, opts);
                okExport = MotionReportBuilderDialog::exportTemplatedHtml(html, absOut, &err);
            }
            if (!okExport)
                return makeErr(err.isEmpty() ? QStringLiteral("报告导出失败。") : err);

            return makeOk(QJsonObject{
                {QStringLiteral("path"), QDir::fromNativeSeparators(absOut)},
                {QStringLiteral("format"), ext.isEmpty() ? QStringLiteral("html") : ext},
                {QStringLiteral("template"), preset.name},
                {QStringLiteral("bytes"), static_cast<qint64>(QFileInfo(absOut).size())}
            });
        }

        // ==================== 专项分析 1：全行程动态干涉与最小间隙检查 ====================
        if (cmd == QLatin1String("run_clearance"))
        {
            syncRecordToDocument(md, rec);
            const int sid = resolveTargetScenarioId(args, true);

            auto* scenario = rec.scenarios.getData(sid);
            const MechMotionData::mMotionResultData* resData =
                (scenario && scenario->hasResult()) ? scenario->getResult() : nullptr;
            if (!resData || resData->getFrameCount() == 0)
                return makeErr(QStringLiteral("方案 #%1 尚未生成求解结果帧，请先调用 mxmotion.solve() 后再执行干涉与间隙检查。").arg(sid));

            const QJsonObject savedClr = rec.extDoc.root
                                             .value(QStringLiteral("motionData")).toObject()
                                             .value(QStringLiteral("clearanceInspection")).toObject();

            auto readIntVec = [](const QJsonValue& val) {
                std::vector<int> out;
                for (const auto& item : val.toArray())
                {
                    const int id = item.toInt(-1);
                    if (id >= 0 && std::find(out.begin(), out.end(), id) == out.end())
                        out.push_back(id);
                }
                return out;
            };

            ClearanceCheckOptions opts;
            opts.groupABodyIds = args.contains(QStringLiteral("groupABodyIds"))
                ? readIntVec(args.value(QStringLiteral("groupABodyIds")))
                : readIntVec(savedClr.value(QStringLiteral("groupABodyIds")));
            opts.groupBBodyIds = args.contains(QStringLiteral("groupBBodyIds"))
                ? readIntVec(args.value(QStringLiteral("groupBBodyIds")))
                : readIntVec(savedClr.value(QStringLiteral("groupBBodyIds")));

            if (opts.groupABodyIds.empty() || opts.groupBBodyIds.empty())
            {
                std::vector<int> fixedIds, primaryMovingIds, allMovingIds, allIds;
                for (const auto& bv : rec.extDoc.collection(QStringLiteral("bodies")))
                {
                    const QJsonObject bo = bv.toObject();
                    const int bid = bo.value(QStringLiteral("id")).toInt(-1);
                    if (bid < 0) continue;
                    NeutralSurfaceMesh probeMesh;
                    if (!MotionClearanceInspector::extractBodySurfaceMesh(md, rec, bid, probeMesh, nullptr) || probeMesh.empty())
                        continue;
                    allIds.push_back(bid);
                    const bool isFixed = bo.value(QStringLiteral("isFixed")).toBool(bo.value(QStringLiteral("fixed")).toBool(false));
                    const QString nm = bo.value(QStringLiteral("name")).toString();
                    if (isFixed)
                    {
                        fixedIds.push_back(bid);
                    }
                    else
                    {
                        allMovingIds.push_back(bid);
                        if (nm.contains(QStringLiteral("门"))
                            || nm.contains(QStringLiteral("Door"), Qt::CaseInsensitive)
                            || nm.contains(QStringLiteral("襟翼"))
                            || nm.contains(QStringLiteral("舵"))
                            || nm.contains(QStringLiteral("连杆")))
                        {
                            primaryMovingIds.push_back(bid);
                        }
                    }
                }
                if (opts.groupABodyIds.empty() && opts.groupBBodyIds.empty())
                {
                    if (!fixedIds.empty() && !allMovingIds.empty())
                    {
                        opts.groupABodyIds = !primaryMovingIds.empty() ? primaryMovingIds : allMovingIds;
                        opts.groupBBodyIds = fixedIds;
                    }
                    else if (allIds.size() >= 2)
                    {
                        opts.groupABodyIds = {allIds.front()};
                        opts.groupBBodyIds.assign(allIds.begin() + 1, allIds.end());
                    }
                }
                else if (opts.groupABodyIds.empty())
                {
                    for (int bid : allIds)
                        if (std::find(opts.groupBBodyIds.begin(), opts.groupBBodyIds.end(), bid) == opts.groupBBodyIds.end())
                            opts.groupABodyIds.push_back(bid);
                }
                else if (opts.groupBBodyIds.empty())
                {
                    for (int bid : allIds)
                        if (std::find(opts.groupABodyIds.begin(), opts.groupABodyIds.end(), bid) == opts.groupABodyIds.end())
                            opts.groupBBodyIds.push_back(bid);
                }
            }

            if (opts.groupABodyIds.empty() || opts.groupBBodyIds.empty())
                return makeErr(QStringLiteral("干涉与间隙检查需要至少两组包含有效三维几何表面的运动体（可通过 group_a / group_b 指定）。"));

            opts.safetyThresholdMm = args.value(QStringLiteral("safetyThresholdMm"))
                                         .toDouble(savedClr.value(QStringLiteral("safetyThresholdMm")).toDouble(5.0));
            opts.frameStride = std::max(1, args.value(QStringLiteral("frameStride"))
                                               .toInt(savedClr.value(QStringLiteral("frameStride")).toInt(1)));
            opts.refineCloseFramesWithExactCad = args.value(QStringLiteral("exactProximity")).toBool(true);
            opts.computeInterferencePreview = args.value(QStringLiteral("computeInterferencePreview")).toBool(false);

            QElapsedTimer tClr;
            tClr.start();
            DynamicClearanceReport report;
            QString err;
            if (!MotionClearanceInspector::runDynamicCheck(md, rec, sid, resData, opts, report, err))
                return makeErr(QStringLiteral("干涉与间隙检查失败：%1").arg(err));

            QJsonArray arrA, arrB;
            for (int id : report.groupABodyIds) arrA.append(id);
            for (int id : report.groupBBodyIds) arrB.append(id);

            if (args.value(QStringLiteral("persistConfig")).toBool(false))
            {
                setDocumentObjectField(md, rec, QStringLiteral("clearanceInspection"), QJsonObject{
                    {QStringLiteral("groupABodyIds"), arrA},
                    {QStringLiteral("groupBBodyIds"), arrB},
                    {QStringLiteral("safetyThresholdMm"), report.safetyThresholdMm},
                    {QStringLiteral("frameStride"), report.frameStride}
                });
            }

            QString exportedCsv;
            const QString csvReq = args.value(QStringLiteral("csvPath")).toString().trimmed();
            if (!csvReq.isEmpty())
            {
                const QString absCsv = QFileInfo(csvReq).absoluteFilePath();
                QDir().mkpath(QFileInfo(absCsv).absolutePath());
                QString csvErr;
                if (!MotionClearanceInspector::exportReportCsv(absCsv, report, csvErr))
                    return makeErr(QStringLiteral("干涉与间隙检查 CSV 导出失败：%1").arg(csvErr));
                exportedCsv = QDir::fromNativeSeparators(absCsv);
            }

            QJsonObject out{
                {QStringLiteral("scenarioId"), report.scenarioId},
                {QStringLiteral("groupABodyIds"), arrA},
                {QStringLiteral("groupBBodyIds"), arrB},
                {QStringLiteral("safetyThresholdMm"), report.safetyThresholdMm},
                {QStringLiteral("frameStride"), report.frameStride},
                {QStringLiteral("totalSampledFrames"), report.totalSampledFrames},
                {QStringLiteral("interferenceFrameCount"), report.interferenceFrameCount},
                {QStringLiteral("warningFrameCount"), report.warningFrameCount},
                {QStringLiteral("globalMinClearanceMm"), std::isfinite(report.globalMinClearanceMm) ? report.globalMinClearanceMm : 0.0},
                {QStringLiteral("maxPenetrationDepthMm"), report.maxPenetrationDepthMm},
                {QStringLiteral("maxInterferenceVolumeMm3"), report.maxInterferenceVolumeMm3},
                {QStringLiteral("worstFrameIndex"), report.worstFrameIndex},
                {QStringLiteral("worstTimeSec"), report.worstTimeSec},
                {QStringLiteral("hasInterference"), report.interferenceFrameCount > 0},
                {QStringLiteral("elapsedMs"), static_cast<qint64>(tClr.elapsed())}
            };
            if (!exportedCsv.isEmpty())
                out.insert(QStringLiteral("csvPath"), exportedCsv);

            if (args.value(QStringLiteral("includeSamples")).toBool(true))
            {
                QJsonArray sampArr;
                for (const auto& s : report.samples)
                {
                    sampArr.append(QJsonObject{
                        {QStringLiteral("frameIndex"), s.frameIndex},
                        {QStringLiteral("timeSec"), s.timeSec},
                        {QStringLiteral("closestBodyAId"), s.closestBodyAId},
                        {QStringLiteral("closestBodyBId"), s.closestBodyBId},
                        {QStringLiteral("closestBodyAName"), s.closestBodyAName},
                        {QStringLiteral("closestBodyBName"), s.closestBodyBName},
                        {QStringLiteral("minDistanceMm"), s.minDistanceMm},
                        {QStringLiteral("penetrationDepthMm"), s.penetrationDepthMm},
                        {QStringLiteral("interferenceVolumeMm3"), s.interferenceVolumeMm3},
                        {QStringLiteral("hasInterference"), s.hasInterference},
                        {QStringLiteral("isWarning"), s.isWarning},
                        {QStringLiteral("witnessPointA"), QJsonArray{s.witnessPointA.x(), s.witnessPointA.y(), s.witnessPointA.z()}},
                        {QStringLiteral("witnessPointB"), QJsonArray{s.witnessPointB.x(), s.witnessPointB.y(), s.witnessPointB.z()}}
                    });
                }
                out.insert(QStringLiteral("samples"), sampArr);
            }
            return makeOk(out);
        }

        // ==================== 专项分析 2：状态空间线性化、系统模态与频域 Bode 频响 ====================
        if (cmd == QLatin1String("discover_linearization_channels"))
        {
            syncRecordToDocument(md, rec);
            QVector<MotionOcc::LinearizationChannelSpec> inSpecs, outSpecs;
            MotionOcc::MotionLinearizationEngine::discoverChannels(rec.extDoc, inSpecs, outSpecs);
            auto specToJson = [](const MotionOcc::LinearizationChannelSpec& sp) {
                return QJsonObject{
                    {QStringLiteral("key"), sp.key},
                    {QStringLiteral("label"), sp.label},
                    {QStringLiteral("sourceType"), sp.sourceType},
                    {QStringLiteral("sourceId"), sp.sourceId},
                    {QStringLiteral("variable"), sp.variable},
                    {QStringLiteral("component"), sp.component},
                    {QStringLiteral("unit"), sp.unit},
                    {QStringLiteral("defaultSelected"), sp.defaultSelected}
                };
            };
            QJsonArray inArr, outArr;
            for (const auto& s : inSpecs) inArr.append(specToJson(s));
            for (const auto& s : outSpecs) outArr.append(specToJson(s));
            return makeOk(QJsonObject{
                {QStringLiteral("inputs"), inArr},
                {QStringLiteral("outputs"), outArr}
            });
        }

        if (cmd == QLatin1String("linearize"))
        {
            syncRecordToDocument(md, rec);
            const int sid = resolveTargetScenarioId(args, false);

            MotionOcc::NativeMotionInput prepared;
            QString err;
            if (!prepareBaseNativeMotion(md, rec, sid, prepared, err))
                return makeErr(QStringLiteral("线性化前处理失败（方案 #%1）：%2").arg(sid).arg(err));

            MotionOcc::LinearizationConfig cfg;
            const QString opStr = args.value(QStringLiteral("operatingPoint")).toString(QStringLiteral("StaticEquilibrium")).trimmed();
            if (opStr.compare(QStringLiteral("SolvedFrame"), Qt::CaseInsensitive) == 0
                || opStr == QLatin1String("1"))
                cfg.operatingPointMode = MotionOcc::LinearizationOperatingPointMode::SolvedFrame;
            else if (opStr.compare(QStringLiteral("InitialAssembled"), Qt::CaseInsensitive) == 0
                     || opStr == QLatin1String("2"))
                cfg.operatingPointMode = MotionOcc::LinearizationOperatingPointMode::InitialAssembled;
            else
                cfg.operatingPointMode = MotionOcc::LinearizationOperatingPointMode::StaticEquilibrium;

            cfg.operatingTimeSec = args.value(QStringLiteral("operatingTimeSec")).toDouble(0.0);
            cfg.solvedFrameIndex = args.value(QStringLiteral("solvedFrameIndex")).toInt(-1);
            cfg.collapseConjugatePairs = args.value(QStringLiteral("collapseConjugatePairs")).toBool(true);

            const MotionOcc::RigidResult* solvedPtr = nullptr;
            if (cfg.operatingPointMode == MotionOcc::LinearizationOperatingPointMode::SolvedFrame)
            {
                const auto itRes = rec.solvedResults.find(sid);
                if (itRes == rec.solvedResults.end() || !itRes->second || itRes->second->frames.empty())
                    return makeErr(QStringLiteral("SolvedFrame 工作点要求方案 #%1 已完成瞬态求解（请先调用 mxmotion.solve()）。").arg(sid));
                solvedPtr = itRes->second.get();
            }

            QVector<MotionOcc::LinearizationChannelSpec> candInputs, candOutputs;
            MotionOcc::MotionLinearizationEngine::discoverChannels(prepared.document, candInputs, candOutputs);

            auto pickChannels = [](const QVector<MotionOcc::LinearizationChannelSpec>& cands,
                                   const QJsonValue& reqVal,
                                   int maxFallbackCount) {
                QVector<MotionOcc::LinearizationChannelSpec> picked;
                if (reqVal.isArray())
                {
                    for (const auto& item : reqVal.toArray())
                    {
                        const QString q = item.toString().trimmed();
                        if (q.isEmpty()) continue;
                        for (const auto& sp : cands)
                        {
                            if (sp.key.compare(q, Qt::CaseInsensitive) == 0
                                || sp.label.compare(q, Qt::CaseInsensitive) == 0
                                || sp.key.contains(q, Qt::CaseInsensitive)
                                || sp.label.contains(q, Qt::CaseInsensitive))
                            {
                                bool dup = false;
                                for (const auto& ex : picked)
                                    if (ex.key == sp.key) { dup = true; break; }
                                if (!dup) picked.push_back(sp);
                                break;
                            }
                        }
                    }
                    return picked;
                }
                for (const auto& sp : cands)
                    if (sp.defaultSelected) picked.push_back(sp);
                if (picked.isEmpty())
                {
                    const int nTake = std::min(static_cast<int>(cands.size()), maxFallbackCount);
                    for (int i = 0; i < nTake; ++i)
                        picked.push_back(cands[i]);
                }
                return picked;
            };

            cfg.selectedInputs = pickChannels(candInputs, args.value(QStringLiteral("inputKeys")), 4);
            cfg.selectedOutputs = pickChannels(candOutputs, args.value(QStringLiteral("outputKeys")), 8);

            QElapsedTimer tLin;
            tLin.start();
            MotionOcc::LinearizedStateSpaceResult ssRes;
            if (!MotionOcc::MotionLinearizationEngine::compute(prepared, cfg, ssRes, err, solvedPtr))
                return makeErr(QStringLiteral("状态空间线性化失败：%1").arg(err));

            QJsonObject out = ssRes.toJsonObject();
            out.insert(QStringLiteral("scenarioId"), sid);
            if (!args.value(QStringLiteral("includeMatrices")).toBool(true))
            {
                out.remove(QStringLiteral("A"));
                out.remove(QStringLiteral("B"));
                out.remove(QStringLiteral("C"));
                out.remove(QStringLiteral("D"));
            }

            auto exportOptional = [&](const QString& argKey, auto fn, const QString& outField) -> QString {
                const QString p = args.value(argKey).toString().trimmed();
                if (p.isEmpty()) return {};
                const QString absP = QFileInfo(p).absoluteFilePath();
                QDir().mkpath(QFileInfo(absP).absolutePath());
                QString expErr;
                if (!fn(absP, expErr))
                    return expErr.isEmpty() ? QStringLiteral("导出 %1 失败").arg(argKey) : expErr;
                out.insert(outField, QDir::fromNativeSeparators(absP));
                return {};
            };

            if (const QString e1 = exportOptional(QStringLiteral("stateSpaceCsvPath"),
                    [&](const QString& p, QString& e) { return ssRes.exportToCsv(p, e); },
                    QStringLiteral("stateSpaceCsvPath")); !e1.isEmpty())
                return makeErr(e1);
            if (const QString e2 = exportOptional(QStringLiteral("matlabScriptPath"),
                    [&](const QString& p, QString& e) { return ssRes.exportToMatlabScript(p, e); },
                    QStringLiteral("matlabScriptPath")); !e2.isEmpty())
                return makeErr(e2);
            if (const QString e3 = exportOptional(QStringLiteral("stateSpaceJsonPath"),
                    [&](const QString& p, QString& e) { return ssRes.exportToJson(p, e); },
                    QStringLiteral("stateSpaceJsonPath")); !e3.isEmpty())
                return makeErr(e3);

            const bool wantFrf = args.value(QStringLiteral("computeFrf")).toBool(true)
                && !ssRes.inputKeys.isEmpty() && !ssRes.outputKeys.isEmpty();
            if (wantFrf)
            {
                MotionOcc::FrequencyResponseConfig frfCfg;
                frfCfg.freqMinHz = std::max(1e-4, args.value(QStringLiteral("freqMinHz")).toDouble(0.5));
                frfCfg.freqMaxHz = std::max(frfCfg.freqMinHz * 1.01, args.value(QStringLiteral("freqMaxHz")).toDouble(200.0));
                frfCfg.numPoints = std::clamp(args.value(QStringLiteral("numPoints")).toInt(240), 8, 5000);
                frfCfg.logScale = args.value(QStringLiteral("logScale")).toBool(true);
                frfCfg.adaptiveResonanceGrid = args.value(QStringLiteral("adaptiveResonanceGrid")).toBool(true);
                frfCfg.excitationAmplitude = args.value(QStringLiteral("excitationAmplitude")).toDouble(1.0);

                MotionOcc::FrequencyResponseResult frfRes;
                QString frfErr;
                if (!MotionOcc::MotionLinearizationEngine::computeFrequencyResponse(ssRes, frfCfg, frfRes, frfErr))
                    return makeErr(QStringLiteral("频域强迫振动 Bode 频响计算失败：%1").arg(frfErr));

                const QString frfCsvReq = args.value(QStringLiteral("frfCsvPath")).toString().trimmed();
                if (!frfCsvReq.isEmpty())
                {
                    const QString absFrfCsv = QFileInfo(frfCsvReq).absoluteFilePath();
                    QDir().mkpath(QFileInfo(absFrfCsv).absolutePath());
                    if (!frfRes.exportToCsv(absFrfCsv, frfErr))
                        return makeErr(QStringLiteral("频响 CSV 导出失败：%1").arg(frfErr));
                    out.insert(QStringLiteral("frfCsvPath"), QDir::fromNativeSeparators(absFrfCsv));
                }

                QJsonArray freqArr;
                for (double f : frfRes.frequenciesHz) freqArr.append(f);

                const bool includeBode = args.value(QStringLiteral("includeBodeSeries")).toBool(true);
                constexpr double kRadToDeg = 57.295779513082320876;
                const int nu = frfRes.inputKeys.size();
                const int ny = frfRes.outputKeys.size();
                QJsonArray chArr;
                for (int iu = 0; iu < nu; ++iu)
                {
                    for (int iy = 0; iy < ny; ++iy)
                    {
                        QJsonObject chObj{
                            {QStringLiteral("inputIndex"), iu},
                            {QStringLiteral("outputIndex"), iy},
                            {QStringLiteral("inputKey"), frfRes.inputKeys[iu]},
                            {QStringLiteral("inputName"), iu < frfRes.inputNames.size() ? frfRes.inputNames[iu] : frfRes.inputKeys[iu]},
                            {QStringLiteral("inputUnit"), iu < frfRes.inputUnits.size() ? frfRes.inputUnits[iu] : QString()},
                            {QStringLiteral("outputKey"), frfRes.outputKeys[iy]},
                            {QStringLiteral("outputName"), iy < frfRes.outputNames.size() ? frfRes.outputNames[iy] : frfRes.outputKeys[iy]},
                            {QStringLiteral("outputUnit"), iy < frfRes.outputUnits.size() ? frfRes.outputUnits[iy] : QString()}
                        };
                        if (const auto* m = frfRes.findMetrics(iu, iy))
                        {
                            chObj.insert(QStringLiteral("metrics"), QJsonObject{
                                {QStringLiteral("dcGainLinear"), m->dcGainLinear},
                                {QStringLiteral("dcGainDb"), m->dcGainDb},
                                {QStringLiteral("peakGainLinear"), m->peakGainLinear},
                                {QStringLiteral("peakGainDb"), m->peakGainDb},
                                {QStringLiteral("peakPhaseDeg"), m->peakPhaseDeg},
                                {QStringLiteral("peakFreqHz"), m->peakFreqHz},
                                {QStringLiteral("peakForcedAmplitude"), m->peakForcedAmplitude},
                                {QStringLiteral("rmsGainLinear"), m->rmsGainLinear},
                                {QStringLiteral("isolationStartFreqHz"), m->isolationStartFreqHz}
                            });
                        }
                        if (includeBode)
                        {
                            QJsonArray magLinArr, magDbArr, phaseArr;
                            for (std::size_t k = 0; k < frfRes.H.size(); ++k)
                            {
                                const std::complex<double> h = frfRes.H[k](iy, iu);
                                const double mag = std::abs(h);
                                magLinArr.append(mag);
                                magDbArr.append(20.0 * std::log10(std::max(1e-30, mag)));
                                phaseArr.append(std::atan2(h.imag(), h.real()) * kRadToDeg);
                            }
                            chObj.insert(QStringLiteral("magLinear"), magLinArr);
                            chObj.insert(QStringLiteral("magDb"), magDbArr);
                            chObj.insert(QStringLiteral("phaseDeg"), phaseArr);
                        }
                        chArr.append(chObj);
                    }
                }
                out.insert(QStringLiteral("frf"), QJsonObject{
                    {QStringLiteral("excitationAmplitude"), frfRes.excitationAmplitude},
                    {QStringLiteral("frequenciesHz"), freqArr},
                    {QStringLiteral("channels"), chArr}
                });
            }
            out.insert(QStringLiteral("elapsedMs"), static_cast<qint64>(tLin.elapsed()));
            return makeOk(out);
        }

        // ==================== 专项分析 3：试验设计 (DOE)、参数灵敏度与非线性约束设计优化 ====================
        if (cmd == QLatin1String("discover_design_variables"))
        {
            syncRecordToDocument(md, rec);
            std::vector<MotionDesignVariable> savedVars;
            MotionPerformanceConfig savedCfg;
            MotionDesignOptimizer::loadConfigFromDocument(rec.extDoc, savedVars, savedCfg);
            const auto candidates = MotionDesignOptimizer::discoverCandidateVariables(rec.extDoc);
            QJsonArray savedArr, candArr;
            for (const auto& v : savedVars) savedArr.append(v.toJson());
            for (const auto& v : candidates) candArr.append(v.toJson());
            return makeOk(QJsonObject{
                {QStringLiteral("savedVariables"), savedArr},
                {QStringLiteral("savedConfig"), savedCfg.toJson()},
                {QStringLiteral("candidates"), candArr}
            });
        }

        if (cmd == QLatin1String("run_doe")
            || cmd == QLatin1String("run_sensitivity")
            || cmd == QLatin1String("run_optimization"))
        {
            syncRecordToDocument(md, rec);
            std::vector<MotionDesignVariable> vars;
            MotionPerformanceConfig perfCfg;
            MotionDesignOptimizer::loadConfigFromDocument(rec.extDoc, vars, perfCfg);

            QJsonObject cfgJson = perfCfg.toJson();
            if (args.value(QStringLiteral("config")).isObject())
            {
                const QJsonObject overrideCfg = args.value(QStringLiteral("config")).toObject();
                for (auto it = overrideCfg.begin(); it != overrideCfg.end(); ++it)
                    cfgJson.insert(it.key(), it.value());
            }
            for (const auto* flatKey : {"scenarioId", "evalStepOverride", "doeMethod", "doeSampleCount", "randomSeed",
                                        "sensitivityPerturbRatio", "algorithm", "maxIterations", "functionTolerance",
                                        "warmStartFromDoe", "enableTransmissionCheck", "enableTrajectoryFit",
                                        "enableActuatorCapability", "enableVibrationIsolation"})
            {
                const QString k = QLatin1String(flatKey);
                if (args.contains(k))
                    cfgJson.insert(k, args.value(k));
            }
            perfCfg = MotionPerformanceConfig::fromJson(cfgJson);
            if (args.contains(QStringLiteral("scenarioId")) || perfCfg.scenarioId < 0 || !rec.scenarios.getData(perfCfg.scenarioId))
                perfCfg.scenarioId = resolveTargetScenarioId(args, false);

            if (args.value(QStringLiteral("variables")).isArray())
            {
                vars.clear();
                int nextId = 1;
                for (const auto& vv : args.value(QStringLiteral("variables")).toArray())
                {
                    if (!vv.isObject()) continue;
                    QJsonObject vo = vv.toObject();
                    if (!vo.contains(QStringLiteral("id")))
                        vo.insert(QStringLiteral("id"), nextId);
                    MotionDesignVariable dv = MotionDesignVariable::fromJson(vo);
                    nextId = std::max(nextId, dv.id + 1);
                    if (!vo.contains(QStringLiteral("initialValue")))
                    {
                        double curVal = 0.0;
                        if (MotionDesignOptimizer::readVariableValue(rec.extDoc, dv, curVal))
                            dv.initialValue = curVal;
                    }
                    vars.push_back(std::move(dv));
                }
            }
            else if (vars.empty() && args.value(QStringLiteral("autoDiscover")).toBool(true))
            {
                const auto cands = MotionDesignOptimizer::discoverCandidateVariables(rec.extDoc);
                const int maxTake = std::max(1, args.value(QStringLiteral("maxAutoVariables")).toInt(3));
                for (std::size_t i = 0; i < cands.size() && static_cast<int>(vars.size()) < maxTake; ++i)
                    vars.push_back(cands[i]);
            }

            int enabledCount = 0;
            for (const auto& v : vars)
                if (v.enabled) ++enabledCount;
            if (enabledCount == 0)
                return makeErr(QStringLiteral("当前未配置任何启用的设计变量（可通过 variables=[...] 传入，或调用 discover_design_variables() 查看可用变量）。"));

            MotionOcc::NativeMotionInput preparedStorage;
            QString prepErr;
            const MotionOcc::NativeMotionInput* preparedPtr =
                prepareBaseNativeMotion(md, rec, perfCfg.scenarioId, preparedStorage, prepErr)
                    ? &preparedStorage
                    : nullptr;

            auto metricsToJson = [](const MotionEvaluationMetrics& m) {
                return QJsonObject{
                    {QStringLiteral("feasible"), m.feasible},
                    {QStringLiteral("constraintsSatisfied"), m.constraintsSatisfied},
                    {QStringLiteral("completedStrokeFraction"), m.completedStrokeFraction},
                    {QStringLiteral("statusNote"), m.statusNote},
                    {QStringLiteral("objective"), m.objective},
                    {QStringLiteral("penalty"), m.penalty},
                    {QStringLiteral("minTransmissionDeg"), m.minTransmissionDeg},
                    {QStringLiteral("meanTransmissionDeg"), m.meanTransmissionDeg},
                    {QStringLiteral("minSingularValue"), m.minSingularValue},
                    {QStringLiteral("trajectoryPosRmseMm"), m.trajectoryPosRmseMm},
                    {QStringLiteral("trajectoryMaxPosErrorMm"), m.trajectoryMaxPosErrorMm},
                    {QStringLiteral("governingPeakEffort"), m.governingPeakEffort},
                    {QStringLiteral("peakPowerW"), m.peakPowerW},
                    {QStringLiteral("effortMarginPct"), m.effortMarginPct},
                    {QStringLiteral("powerMarginPct"), m.powerMarginPct},
                    {QStringLiteral("strokeMarginPct"), m.strokeMarginPct},
                    {QStringLiteral("hasVibrationMetrics"), m.hasVibrationMetrics},
                    {QStringLiteral("vibBandPeakGainDb"), m.vibBandPeakGainDb},
                    {QStringLiteral("vibPeakFreqHz"), m.vibPeakFreqHz},
                    {QStringLiteral("vibFirstNaturalFreqHz"), m.vibFirstNaturalFreqHz}
                };
            };
            auto eigenVecToJson = [](const Eigen::VectorXd& vec) {
                QJsonArray arr;
                for (Eigen::Index i = 0; i < vec.size(); ++i) arr.append(vec(i));
                return arr;
            };
            QJsonArray varsJsonArr;
            for (const auto& v : vars) varsJsonArr.append(v.toJson());

            QElapsedTimer tOpt;
            tOpt.start();

            if (cmd == QLatin1String("run_doe"))
            {
                const MotionDoeResult doeRes = MotionDesignOptimizer::runDoeStudy(rec.extDoc, vars, perfCfg, preparedPtr);
                QJsonArray rowsArr;
                for (const auto& r : doeRes.rows)
                {
                    rowsArr.append(QJsonObject{
                        {QStringLiteral("sampleIndex"), r.sampleIndex},
                        {QStringLiteral("parameters"), eigenVecToJson(r.parameters)},
                        {QStringLiteral("metrics"), metricsToJson(r.metrics)}
                    });
                }
                return makeOk(QJsonObject{
                    {QStringLiteral("method"), doeRes.method == DoeSamplingMethod::OrthogonalArray ? QStringLiteral("Orthogonal") : QStringLiteral("LHS")},
                    {QStringLiteral("sampleCount"), static_cast<int>(doeRes.rows.size())},
                    {QStringLiteral("bestSampleIndex"), doeRes.bestSampleIndex},
                    {QStringLiteral("variables"), varsJsonArr},
                    {QStringLiteral("rows"), rowsArr},
                    {QStringLiteral("elapsedMs"), static_cast<qint64>(tOpt.elapsed())}
                });
            }

            if (cmd == QLatin1String("run_sensitivity"))
            {
                const auto sens = MotionDesignOptimizer::runSensitivityAnalysis(rec.extDoc, vars, perfCfg, preparedPtr);
                QJsonArray sensArr;
                for (const auto& s : sens)
                {
                    sensArr.append(QJsonObject{
                        {QStringLiteral("variableId"), s.variableId},
                        {QStringLiteral("variableName"), s.variableName},
                        {QStringLiteral("unit"), s.unit},
                        {QStringLiteral("baseValue"), s.baseValue},
                        {QStringLiteral("contributionPercent"), s.contributionPercent},
                        {QStringLiteral("normalizedObjectiveGrad"), s.normalizedObjectiveGrad},
                        {QStringLiteral("normalizedTransmissionGrad"), s.normalizedTransmissionGrad},
                        {QStringLiteral("normalizedTrajectoryGrad"), s.normalizedTrajectoryGrad},
                        {QStringLiteral("normalizedEffortGrad"), s.normalizedEffortGrad},
                        {QStringLiteral("normalizedVibrationGrad"), s.normalizedVibrationGrad}
                    });
                }
                return makeOk(QJsonObject{
                    {QStringLiteral("variables"), varsJsonArr},
                    {QStringLiteral("sensitivities"), sensArr},
                    {QStringLiteral("elapsedMs"), static_cast<qint64>(tOpt.elapsed())}
                });
            }

            // run_optimization
            MotionOptimizationResult optRes = MotionDesignOptimizer::runOptimization(rec.extDoc, vars, perfCfg, preparedPtr);
            QJsonArray updatedVarsArr;
            for (const auto& v : vars) updatedVarsArr.append(v.toJson());

            if (args.value(QStringLiteral("saveConfig")).toBool(true))
                MotionDesignOptimizer::saveConfigToRecord(md, rec, vars, perfCfg);

            QString exportedReportCsv;
            const QString csvReq = args.value(QStringLiteral("reportCsvPath")).toString().trimmed();
            if (!csvReq.isEmpty())
            {
                const QString absCsv = QFileInfo(csvReq).absoluteFilePath();
                QDir().mkpath(QFileInfo(absCsv).absolutePath());
                QString csvErr;
                if (!MotionDesignOptimizer::exportOptimizationReportCsv(absCsv, vars, perfCfg, optRes, csvErr))
                    return makeErr(QStringLiteral("寻优报告 CSV 导出失败：%1").arg(csvErr));
                exportedReportCsv = QDir::fromNativeSeparators(absCsv);
            }

            bool appliedToModel = false;
            if (args.value(QStringLiteral("applyOptimal")).toBool(false) && optRes.bestParameters.size() > 0)
            {
                MotionOptimizationSnapshot undoSnap;
                QString wbErr;
                if (!MotionDesignOptimizer::writeOptimalParametersToModel(md, rec, vars, perfCfg, optRes.bestParameters, undoSnap, wbErr))
                    return makeErr(QStringLiteral("写回最优设计参数失败：%1").arg(wbErr));
                appliedToModel = true;
            }

            QJsonArray histArr;
            for (const auto& h : optRes.history)
            {
                histArr.append(QJsonObject{
                    {QStringLiteral("iteration"), h.iteration},
                    {QStringLiteral("evaluationCount"), h.evaluationCount},
                    {QStringLiteral("objectiveValue"), h.objectiveValue},
                    {QStringLiteral("constraintsSatisfied"), h.constraintsSatisfied},
                    {QStringLiteral("minTransmissionDeg"), h.minTransmissionDeg},
                    {QStringLiteral("trajectoryPosRmseMm"), h.trajectoryPosRmseMm},
                    {QStringLiteral("governingPeakEffort"), h.governingPeakEffort},
                    {QStringLiteral("vibBandPeakGainDb"), h.vibBandPeakGainDb},
                    {QStringLiteral("parameters"), eigenVecToJson(h.parameters)}
                });
            }

            QJsonObject out{
                {QStringLiteral("success"), optRes.success},
                {QStringLiteral("converged"), optRes.converged},
                {QStringLiteral("totalEvaluations"), optRes.totalEvaluations},
                {QStringLiteral("summaryText"), optRes.summaryText},
                {QStringLiteral("variables"), updatedVarsArr},
                {QStringLiteral("initialParameters"), eigenVecToJson(optRes.initialParameters)},
                {QStringLiteral("bestParameters"), eigenVecToJson(optRes.bestParameters)},
                {QStringLiteral("initialMetrics"), metricsToJson(optRes.initialMetrics)},
                {QStringLiteral("bestMetrics"), metricsToJson(optRes.bestMetrics)},
                {QStringLiteral("history"), histArr},
                {QStringLiteral("appliedToModel"), appliedToModel},
                {QStringLiteral("elapsedMs"), static_cast<qint64>(tOpt.elapsed())}
            };
            if (!exportedReportCsv.isEmpty())
                out.insert(QStringLiteral("reportCsvPath"), exportedReportCsv);
            return makeOk(out);
        }

        if (cmd == QLatin1String("discover_assembly_joints") || cmd == QLatin1String("auto_create_joints"))
        {
            AssemblyJointSearchOptions sOpts;
            sOpts.radialClearanceTolMm = args.value(QStringLiteral("radialClearanceTolMm")).toDouble(1.5);
            sOpts.coaxialOffsetTolMm = args.value(QStringLiteral("coaxialOffsetTolMm")).toDouble(0.5);
            sOpts.angleTolDeg = args.value(QStringLiteral("angleTolDeg")).toDouble(2.0);
            sOpts.faceGapTolMm = args.value(QStringLiteral("faceGapTolMm")).toDouble(0.8);
            sOpts.minCylinderArcDeg = args.value(QStringLiteral("minCylinderArcDeg")).toDouble(105.0);
            sOpts.floatSecondaryCoaxialBearing = args.value(QStringLiteral("floatSecondaryCoaxialBearing")).toBool(true);
            sOpts.lockIdleMediatorPin = args.value(QStringLiteral("lockIdleMediatorPin")).toBool(false);
            sOpts.detectSinglePlaneAsPlanar = args.value(QStringLiteral("detectSinglePlaneAsPlanar")).toBool(false);
            sOpts.detectMultiPlaneAsFixed = args.value(QStringLiteral("detectMultiPlaneAsFixed")).toBool(false);
            sOpts.autoCreateBodiesIfMissing = args.value(QStringLiteral("autoCreateBodiesIfMissing")).toBool(true);
            sOpts.autoFixBaseWhenCreatingBodies = args.value(QStringLiteral("autoFixBaseWhenCreatingBodies")).toBool(true);

            const QString modeStr = args.value(QStringLiteral("coaxialMode")).toString().trimmed();
            if (modeStr.compare(QStringLiteral("PreferRevolute"), Qt::CaseInsensitive) == 0)
                sOpts.coaxialMode = CoaxialDefaultMode::PreferRevolute;
            else if (modeStr.compare(QStringLiteral("PreferCylindrical"), Qt::CaseInsensitive) == 0)
                sOpts.coaxialMode = CoaxialDefaultMode::PreferCylindrical;
            else
                sOpts.coaxialMode = CoaxialDefaultMode::AutoShoulderOrLength;

            if (args.contains(QStringLiteral("selectedBodyIds")) && args.value(QStringLiteral("selectedBodyIds")).isArray())
            {
                for (const auto& v : args.value(QStringLiteral("selectedBodyIds")).toArray())
                    sOpts.selectedBodyIds.push_back(v.toInt(-1));
                sOpts.selectedAgainstAll = args.value(QStringLiteral("selectedAgainstAll")).toBool(false);
            }

            std::vector<AssemblyJointCandidate> cands;
            QString summary, err;
            if (!MotionAssemblyJointBuilder::discoverAssemblyJoints(md, sOpts, cands, &summary, &err))
                return makeErr(err.isEmpty() ? QStringLiteral("装配运动副识别失败。") : err);

            QJsonArray candArr;
            for (const auto& c : cands)
            {
                candArr.append(QJsonObject{
                    {QStringLiteral("actionBodyId"), c.actionBodyId},
                    {QStringLiteral("baseBodyId"), c.baseBodyId},
                    {QStringLiteral("actionBodyName"), c.actionBodyName},
                    {QStringLiteral("baseBodyName"), c.baseBodyName},
                    {QStringLiteral("jointType"), MotionAssemblyJointBuilder::jointTypeDisplayName(c.jointType)},
                    {QStringLiteral("origin"), QJsonArray{c.origin.x(), c.origin.y(), c.origin.z()}},
                    {QStringLiteral("axis"), QJsonArray{c.axis.x(), c.axis.y(), c.axis.z()}},
                    {QStringLiteral("detectedRadiusMm"), c.detectedRadiusMm},
                    {QStringLiteral("axialOverlapMm"), c.axialOverlapMm},
                    {QStringLiteral("clearanceMm"), c.clearanceMm},
                    {QStringLiteral("coaxialErrorMm"), c.coaxialErrorMm},
                    {QStringLiteral("angleErrorDeg"), c.angleErrorDeg},
                    {QStringLiteral("confidenceScore"), c.confidenceScore},
                    {QStringLiteral("matePattern"), c.matePattern},
                    {QStringLiteral("detailReason"), c.detailReason},
                    {QStringLiteral("downgradedForRedundancy"), c.downgradedForRedundancy},
                    {QStringLiteral("alreadyExists"), c.alreadyExists},
                    {QStringLiteral("checked"), c.checked}
                });
            }

            QJsonObject out{
                {QStringLiteral("summary"), summary},
                {QStringLiteral("discoveredCount"), static_cast<int>(cands.size())},
                {QStringLiteral("candidates"), candArr}
            };

            if (cmd == QLatin1String("auto_create_joints"))
            {
                AssemblyJointCreateParams cParams;
                cParams.prefillFrictionRadius = args.value(QStringLiteral("prefillFrictionRadius")).toBool(true);
                cParams.enableJointFriction = args.value(QStringLiteral("enableJointFriction")).toBool(false);
                cParams.staticFriction = args.value(QStringLiteral("staticFriction")).toDouble(0.15);
                cParams.dynamicFriction = args.value(QStringLiteral("dynamicFriction")).toDouble(0.10);

                std::vector<int> createdIds;
                QString cErr;
                const int createdCnt = MotionAssemblyJointBuilder::createAssemblyJoints(
                    md, cands, cParams, &createdIds, &cErr);
                if (!cErr.isEmpty() && createdCnt <= 0)
                    return makeErr(cErr);

                QJsonArray idArr;
                for (int jid : createdIds)
                    idArr.append(jid);
                syncRecordToDocument(md, rec);
                out.insert(QStringLiteral("createdCount"), createdCnt);
                out.insert(QStringLiteral("createdIds"), idArr);
                out.insert(QStringLiteral("joints"), rec.extDoc.collection(QStringLiteral("joints")));
            }
            return makeOk(out);
        }

        if (cmd == QLatin1String("_grab_assembly_joint_panel"))
        {
            const QString outDir = args.value(QStringLiteral("outDir")).toString().trimmed();
            if (outDir.isEmpty())
                return makeErr(QStringLiteral("outDir 不能为空。"));
            QDir().mkpath(outDir);

            MotionPanelHub::instance()->openAssemblyJointPanel();
            pumpEventsMs(180);
            auto* panel = MotionPanelHub::instance()->activeAssemblyJointPanel();
            if (!panel)
                return makeErr(QStringLiteral("未能挂载智能建立运动副面板。"));

            const int origMinW = panel->minimumWidth();
            const int origMaxW = panel->maximumWidth();
            const QSize origSize = panel->size();

            panel->resize(310, 680);
            pumpEventsMs(80);
            const QString stdPath = QDir(outDir).filePath(QStringLiteral("smart_joint_panel_standard.png"));
            const bool okStd = panel->grab().save(stdPath);

            panel->setFixedWidth(240);
            panel->resize(240, 680);
            pumpEventsMs(80);
            const QString narrowPath = QDir(outDir).filePath(QStringLiteral("smart_joint_panel_narrow_240px.png"));
            const bool okNarrow = panel->grab().save(narrowPath);

            panel->setMinimumWidth(origMinW);
            panel->setMaximumWidth(origMaxW);
            panel->resize(origSize);
            return makeOk(QJsonObject{
                {QStringLiteral("candidates"), panel->candidateCount()},
                {QStringLiteral("checked"), panel->checkedCandidateCount()},
                {QStringLiteral("standardPng"), QDir::fromNativeSeparators(stdPath)},
                {QStringLiteral("narrowPng"), QDir::fromNativeSeparators(narrowPath)},
                {QStringLiteral("saved"), okStd && okNarrow}
            });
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
