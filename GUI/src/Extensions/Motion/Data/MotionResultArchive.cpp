#include "MotionResultArchive.h"

#include "BaseMotionPrepare.h"
#include "MotionJsonBridge.h"
#include "NativeMotionGeometry.h"
#include "NativeCablePartArchive.h"
#include "NativeMotionSolver.h"
#include "NativeContactSamples.h"
#include "RigidMotion.h"
#include "mMotionDataInStream.h"
#include "mMotionDataOutStream.h"

#include <QBuffer>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <functional>

namespace MxMotionExt
{
    namespace
    {
        constexpr quint32 kResultArchiveMagic   = 0x4D584D52u; // "MXMR"
        constexpr quint32 kResultArchiveVersion = 1u;

        constexpr quint32 kChunkVerV1 = 1u;

        template<std::size_t N>
        void writeStdArray(QDataStream& out, const std::array<double, N>& arr)
        {
            for (std::size_t i = 0; i < N; ++i)
                out << arr[i];
        }

        template<std::size_t N>
        void readStdArray(QDataStream& in, std::array<double, N>& arr)
        {
            for (std::size_t i = 0; i < N; ++i)
                in >> arr[i];
        }

        void writeDoubleVec(QDataStream& out, const std::vector<double>& v)
        {
            const quint32 n = static_cast<quint32>(v.size());
            out << n;
            if (n > 0)
                out.writeRawData(reinterpret_cast<const char*>(v.data()), static_cast<int>(n * sizeof(double)));
        }

        bool readDoubleVec(QDataStream& in, std::vector<double>& v)
        {
            quint32 n = 0;
            in >> n;
            if (in.status() != QDataStream::Ok || n > 200000000u)
                return false;
            v.resize(n);
            if (n > 0)
            {
                const int expected = static_cast<int>(n * sizeof(double));
                if (in.readRawData(reinterpret_cast<char*>(v.data()), expected) != expected)
                    return false;
            }
            return in.status() == QDataStream::Ok;
        }

        void writeIntVec(QDataStream& out, const std::vector<int>& v)
        {
            const quint32 n = static_cast<quint32>(v.size());
            out << n;
            for (quint32 i = 0; i < n; ++i)
                out << static_cast<qint32>(v[i]);
        }

        bool readIntVec(QDataStream& in, std::vector<int>& v)
        {
            quint32 n = 0;
            in >> n;
            if (in.status() != QDataStream::Ok || n > 200000000u)
                return false;
            v.resize(n);
            for (quint32 i = 0; i < n; ++i)
            {
                qint32 x = 0;
                in >> x;
                v[i] = static_cast<int>(x);
            }
            return in.status() == QDataStream::Ok;
        }

        void writeNestedDoubleVec(QDataStream& out, const std::vector<std::vector<double>>& vv)
        {
            const quint32 n = static_cast<quint32>(vv.size());
            out << n;
            for (quint32 i = 0; i < n; ++i)
                writeDoubleVec(out, vv[i]);
        }

        bool readNestedDoubleVec(QDataStream& in, std::vector<std::vector<double>>& vv)
        {
            quint32 n = 0;
            in >> n;
            if (in.status() != QDataStream::Ok || n > 50000000u)
                return false;
            vv.resize(n);
            for (quint32 i = 0; i < n; ++i)
            {
                if (!readDoubleVec(in, vv[i]))
                    return false;
            }
            return true;
        }

        void writeNestedIntVec(QDataStream& out, const std::vector<std::vector<int>>& vv)
        {
            const quint32 n = static_cast<quint32>(vv.size());
            out << n;
            for (quint32 i = 0; i < n; ++i)
                writeIntVec(out, vv[i]);
        }

        bool readNestedIntVec(QDataStream& in, std::vector<std::vector<int>>& vv)
        {
            quint32 n = 0;
            in >> n;
            if (in.status() != QDataStream::Ok || n > 50000000u)
                return false;
            vv.resize(n);
            for (quint32 i = 0; i < n; ++i)
            {
                if (!readIntVec(in, vv[i]))
                    return false;
            }
            return true;
        }

        void writeTriangleMesh(QDataStream& out, const MotionOcc::NativeTriangleMesh& m)
        {
            writeDoubleVec(out, m.nodes);
            writeIntVec(out, m.triangles);
            writeIntVec(out, m.boundaryEdges);
            writeDoubleVec(out, m.boundaryInward);
            out << static_cast<qint32>(m.primitive.kind);
            writeStdArray(out, m.primitive.localCenter);
            out << m.primitive.radius;
            writeStdArray(out, m.primitive.halfExtents);
            writeStdArray(out, m.primitive.localRot);
            out << m.primitive.minHalfThickness;
        }

        bool readTriangleMesh(QDataStream& in, MotionOcc::NativeTriangleMesh& m)
        {
            if (!readDoubleVec(in, m.nodes) ||
                !readIntVec(in, m.triangles) ||
                !readIntVec(in, m.boundaryEdges) ||
                !readDoubleVec(in, m.boundaryInward))
                return false;
            qint32 kind = 0;
            in >> kind;
            m.primitive.kind = static_cast<MotionOcc::DetectedContactPrimitive::Kind>(kind);
            readStdArray(in, m.primitive.localCenter);
            in >> m.primitive.radius;
            readStdArray(in, m.primitive.halfExtents);
            readStdArray(in, m.primitive.localRot);
            in >> m.primitive.minHalfThickness;
            return in.status() == QDataStream::Ok;
        }

        void writeCurveGeo(QDataStream& out, const MotionOcc::NativeCurveGeometry& c)
        {
            writeDoubleVec(out, c.nodes);
            writeDoubleVec(out, c.samples);
            out << c.closed;
        }

        bool readCurveGeo(QDataStream& in, MotionOcc::NativeCurveGeometry& c)
        {
            if (!readDoubleVec(in, c.nodes) || !readDoubleVec(in, c.samples))
                return false;
            in >> c.closed;
            return in.status() == QDataStream::Ok;
        }

        QByteArray encodeChunk(const std::function<void(QDataStream&)>& writer, bool compress, quint32& outRawSize)
        {
            QByteArray raw;
            QBuffer buf(&raw);
            buf.open(QIODevice::WriteOnly);
            QDataStream ds(&buf);
            ds.setVersion(QDataStream::Qt_5_13);
            ds.setByteOrder(QDataStream::LittleEndian);
            writer(ds);
            outRawSize = static_cast<quint32>(raw.size());
            return compress ? qCompress(raw, 4) : raw;
        }

        bool decodeChunk(const QByteArray& stored, bool compressed, QByteArray& outRaw)
        {
            if (!compressed)
            {
                outRaw = stored;
                return true;
            }
            outRaw = qUncompress(stored);
            return !outRaw.isEmpty() || stored.size() <= 4;
        }

        void writeTlvChunk(QDataStream& containerOut,
                           const QString& tag,
                           quint32 chunkVersion,
                           bool compress,
                           const std::function<void(QDataStream&)>& writer)
        {
            quint32 rawSize = 0;
            const QByteArray payload = encodeChunk(writer, compress, rawSize);
            containerOut << tag << chunkVersion << static_cast<qint8>(compress ? 1 : 0) << rawSize << payload;
        }
    } // namespace

    QString MotionResultArchive::companionResultPath(const QString& projectOrJsonPath)
    {
        const QString trimmed = projectOrJsonPath.trimmed();
        if (trimmed.isEmpty())
            return {};
        if (trimmed.endsWith(QStringLiteral(".mxmres"), Qt::CaseInsensitive))
            return trimmed;

        const QFileInfo fi(trimmed);
        const QDir dir = fi.absoluteDir();
        QString stem = fi.fileName();
        if (stem.endsWith(QStringLiteral(".motion.json"), Qt::CaseInsensitive))
            stem.chop(12);
        else if (stem.endsWith(QStringLiteral(".mxmotion"), Qt::CaseInsensitive))
            stem.chop(9);
        else if (stem.endsWith(QStringLiteral(".mxcae"), Qt::CaseInsensitive))
            stem.chop(6);
        else if (stem.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
            stem.chop(5);
        else
            stem = fi.completeBaseName();

        if (stem.isEmpty())
            stem = QStringLiteral("model");
        return dir.filePath(stem + QStringLiteral(".mxmres"));
    }

    QString MotionResultArchive::companionMotionJsonPath(const QString& mxcaePath)
    {
        const QString trimmed = mxcaePath.trimmed();
        if (trimmed.isEmpty())
            return {};
        const QFileInfo fi(trimmed);
        QString stem = fi.fileName();
        if (stem.endsWith(QStringLiteral(".mxcae"), Qt::CaseInsensitive))
            stem.chop(6);
        else
            stem = fi.completeBaseName();
        if (stem.isEmpty())
            stem = QStringLiteral("model");
        return fi.absoluteDir().filePath(stem + QStringLiteral(".motion.json"));
    }

    bool MotionResultArchive::hasSolvedResults(const MotionModelRecord& rec)
    {
        for (const auto& kv : rec.solvedResults)
        {
            if (kv.second && !kv.second->frames.empty())
                return true;
        }
        return false;
    }

    bool MotionResultArchive::saveToFile(const QString& filePath,
                                         ModelData::mModelData* model,
                                         const MotionModelRecord& rec,
                                         QString* outError,
                                         int onlyScenarioId)
    {
        if (filePath.trimmed().isEmpty())
        {
            if (outError) *outError = QStringLiteral("结果文件路径为空。");
            return false;
        }

        // 收集有效求解方案
        struct ScenarioExportEntry
        {
            int scenarioId = -1;
            QString scenarioName;
            const MechMotionData::mMotionScenario* uiScenario = nullptr;
            std::shared_ptr<MotionOcc::RigidResult> result;
            std::shared_ptr<MotionOcc::NativeMotionInput> input;
        };

        std::vector<ScenarioExportEntry> entries;
        for (const auto& kv : rec.solvedResults)
        {
            const int scId = kv.first;
            if (onlyScenarioId >= 0 && scId != onlyScenarioId)
                continue;
            if (!kv.second || kv.second->frames.empty())
                continue;

            ScenarioExportEntry e;
            e.scenarioId = scId;
            e.result = kv.second;
            e.uiScenario = rec.scenarios.getData(scId);
            e.scenarioName = e.uiScenario ? e.uiScenario->getName()
                                          : rec.extDoc.entity(QStringLiteral("scenarios"), scId).value(QStringLiteral("name")).toString();
            const auto inpIt = rec.solvedInputs.find(scId);
            if (inpIt != rec.solvedInputs.end() && inpIt->second)
            {
                e.input = inpIt->second;
            }
            else if (model)
            {
                auto rebuilt = std::make_shared<MotionOcc::NativeMotionInput>();
                QString prepErr;
                if (prepareBaseNativeMotion(model, const_cast<MotionModelRecord&>(rec), scId, *rebuilt, prepErr))
                    e.input = rebuilt;
            }
            entries.push_back(std::move(e));
        }

        if (entries.empty())
        {
            if (outError) *outError = QStringLiteral("当前模型尚无已求解方案的结果可保存。");
            return false;
        }

        QFileInfo outInfo(filePath);
        outInfo.absoluteDir().mkpath(QStringLiteral("."));

        QSaveFile saveFile(filePath);
        if (!saveFile.open(QIODevice::WriteOnly))
        {
            if (outError) *outError = QStringLiteral("无法创建结果文件：%1").arg(filePath);
            return false;
        }

        QDataStream out(&saveFile);
        out.setVersion(QDataStream::Qt_5_13);
        out.setByteOrder(QDataStream::LittleEndian);

        out << kResultArchiveMagic << kResultArchiveVersion;
        out << static_cast<quint32>(entries.size());

        for (const auto& entry : entries)
        {
            QByteArray scenBlock;
            QBuffer scenBuf(&scenBlock);
            scenBuf.open(QIODevice::WriteOnly);
            QDataStream sOut(&scenBuf);
            sOut.setVersion(QDataStream::Qt_5_13);
            sOut.setByteOrder(QDataStream::LittleEndian);

            const auto surfaces=entry.input && entry.input->geometry?entry.input->geometry->cableParts:nullptr;
            const quint32 chunkCount=(entry.input?7u:6u)+(surfaces?1u:0u);
            sOut << chunkCount;

            // Chunk 1: "meta"
            writeTlvChunk(sOut, QStringLiteral("meta"), kChunkVerV1, false, [&](QDataStream& c) {
                c << static_cast<qint32>(entry.scenarioId);
                c << entry.scenarioName;
                c << (entry.uiScenario ? entry.uiScenario->getEndTime() : 0.0);
                c << (entry.uiScenario ? entry.uiScenario->getStepSize() : 0.0);
                c << static_cast<qint32>(entry.result->termination);
                c << entry.result->diagnostics;
            });

            // 独立块允许旧版跳过，旧归档未记录的运行编号和事件保持为空。
            writeTlvChunk(sOut, QStringLiteral("run"), kChunkVerV1, true, [&](QDataStream& c) {
                c << entry.result->runId << entry.result->attemptedTime
                  << QJsonDocument(entry.result->events).toJson(QJsonDocument::Compact);
            });

            // Chunk 2: "input"（完整快照，免重剖体网格即可支撑 17 分量模态动应力与干涉检查及载荷导出）
            if (entry.input)
            {
                writeTlvChunk(sOut, QStringLiteral("input"), kChunkVerV1, true, [&](QDataStream& c) {
                    const auto& inp = *entry.input;
                    const QByteArray docBytes = QJsonDocument(inp.document.root).toJson(QJsonDocument::Compact);
                    c << docBytes;
                    c << inp.document.bodyPartBindings;
                    c << inp.document.ownsTopologyCad;

                    c << static_cast<quint32>(inp.bodies.size());
                    for (const auto& pb : inp.bodies)
                    {
                        c << static_cast<qint32>(pb.body.id) << pb.body.name << static_cast<qint32>(pb.body.partId)
                          << pb.body.fixed << pb.body.massKg << pb.body.densityKgM3;
                        c << pb.properties.massKg;
                        writeStdArray(c, pb.properties.centerMm);
                        writeStdArray(c, pb.properties.inertiaKgM2);
                    }

                    c << static_cast<qint32>(inp.scenario.id) << inp.scenario.name
                      << inp.scenario.duration << inp.scenario.step;
                    writeStdArray(c, inp.scenario.gravityMS2);

                    const bool hasGeo = (inp.geometry != nullptr);
                    c << hasGeo;
                    if (hasGeo)
                    {
                        const auto& g = *inp.geometry;
                        c << g.diagnostics;
                        c << static_cast<quint32>(g.bodyMeshes.size());
                        for (const auto& bm : g.bodyMeshes)
                        {
                            c << static_cast<qint32>(bm.first);
                            writeTriangleMesh(c, bm.second);
                        }
                        c << static_cast<quint32>(g.joints.size());
                        for (const auto& jm : g.joints)
                        {
                            c << static_cast<qint32>(jm.first);
                            writeTriangleMesh(c, jm.second.surface);
                            writeCurveGeo(c, jm.second.curveI);
                            writeCurveGeo(c, jm.second.curveJ);
                        }
                        c << static_cast<quint32>(g.flexBodies.size());
                        for (const auto& fb : g.flexBodies)
                        {
                            c << static_cast<qint32>(fb.id) << static_cast<qint32>(fb.bodyId);
                            c << QJsonDocument(fb.definition).toJson(QJsonDocument::Compact);
                            c << fb.youngModulus << fb.poissonRatio << fb.density;
                            writeDoubleVec(c, fb.nodes);
                            writeIntVec(c, fb.tetrahedra);
                            writeNestedIntVec(c, fb.attachGroups);
                            writeDoubleVec(c, fb.attachPositions);
                            c << fb.independentInterfaces;
                            writeIntVec(c, fb.interfaceBodyIds);
                            writeNestedIntVec(c, fb.interfaceJointGroups);
                            // 不写入一次性网格剖分临时缓存 sourceBrep，节省磁盘空间
                        }
                    }
                });
            }

            if (surfaces) {
                writeTlvChunk(sOut, QStringLiteral("cable_parts"), kChunkVerV1, true, [&](QDataStream& c) {
                    MotionOcc::CablePartArchive::write(c,*surfaces);
                });
            }
            // Chunk 3: "frames"（刚体与关节状态序列）
            writeTlvChunk(sOut, QStringLiteral("frames"), kChunkVerV1, true, [&](QDataStream& c) {
                const auto& frames = entry.result->frames;
                c << static_cast<quint32>(frames.size());
                for (const auto& fr : frames)
                {
                    c << fr.seconds;
                    c << static_cast<quint32>(fr.bodies.size());
                    for (const auto& bs : fr.bodies)
                    {
                        c << static_cast<qint32>(bs.bodyId);
                        writeStdArray(c, bs.positionMm);
                        writeStdArray(c, bs.rotation);
                        writeStdArray(c, bs.velocityMmS);
                        writeStdArray(c, bs.angularVelocityDegS);
                    }
                    c << static_cast<quint32>(fr.joints.size());
                    for (const auto& js : fr.joints)
                    {
                        c << static_cast<qint32>(js.jointId) << js.position << js.speed;
                    }
                }
            });

            // Chunk 4: "channels"（接触、弹簧、力元、PID、机电液等全部原生时间序列通道）
            writeTlvChunk(sOut, QStringLiteral("channels"), kChunkVerV1, true, [&](QDataStream& c) {
                const auto& chans = entry.result->channels;
                c << static_cast<quint32>(chans.size());
                for (const auto& ch : chans)
                {
                    c << ch.sourceType << static_cast<qint32>(ch.sourceId)
                      << ch.variable << ch.unit << static_cast<qint32>(ch.components);
                    if (const auto* mask=MotionOcc::contactPointMask(ch,chans)) {
                        auto values=ch.values;
                        MotionOcc::setInactiveContactValues(values,ch.components,*mask,0.);
                        writeDoubleVec(c,values);
                    } else writeDoubleVec(c,ch.values);
                }
            });

            // Chunk 5: "flex"（自动柔性体与外部 MNF 完整结果，含振型基与外表面/四面体拓扑）
            writeTlvChunk(sOut, QStringLiteral("flex"), kChunkVerV1, true, [&](QDataStream& c) {
                const auto& flexes = entry.result->flexBodies;
                c << static_cast<quint32>(flexes.size());
                for (const auto& fx : flexes)
                {
                    c << static_cast<qint32>(fx.flexId) << static_cast<qint32>(fx.bodyId);
                    writeDoubleVec(c, fx.referenceNodes);
                    writeIntVec(c, fx.surfaceTriangles);
                    writeNestedDoubleVec(c, fx.nodePositions);
                    writeIntVec(c, fx.tetrahedra);
                    c << static_cast<qint32>(fx.modeCount) << static_cast<qint32>(fx.interfaceCount);
                    c << fx.densityKgMm3;
                    writeDoubleVec(c, fx.psiInternal);
                    writeDoubleVec(c, fx.initialInterfacePoses);
                    writeNestedDoubleVec(c, fx.interfacePoses);
                    writeNestedDoubleVec(c, fx.modalCoordinates);
                    c << fx.reducedDynamics;

                    // FlexModalBasis
                    c << static_cast<qint32>(fx.modalBasis.requestedCount)
                      << fx.modalBasis.kind << fx.modalBasis.cutoffHz;
                    writeDoubleVec(c, fx.modalBasis.frequenciesHz);
                    writeDoubleVec(c, fx.modalBasis.shapes);
                    writeNestedIntVec(c, fx.modalBasis.attachmentGroups);
                    writeIntVec(c, fx.modalBasis.interfaceBodyIds);
                    c << fx.modalBasis.diagnostics;
                    writeIntVec(c, fx.modalBasis.sourceModeIds);

                    writeIntVec(c, fx.sourceNodeIds);
                    writeDoubleVec(c, fx.contourMassFractions);
                }
            });

            // Chunk 6: "ui_state"（曲线配置与追踪标记点）
            writeTlvChunk(sOut, QStringLiteral("ui_state"), kChunkVerV1, true, [&](QDataStream& c) {
                if (entry.uiScenario)
                {
                    const auto& reqs = entry.uiScenario->getCurveRequests();
                    c << static_cast<quint32>(reqs.size());
                    for (const auto& req : reqs)
                    {
                        c << req;
                        c << static_cast<qint8>(req.m_color.isValid() ? 1 : 0);
                        if (req.m_color.isValid())
                            c << static_cast<qint32>(req.m_color.rgba());
                        c << req.m_visible;
                    }
                    const auto& tracked = entry.uiScenario->getTrackedMarkerIds();
                    writeIntVec(c, tracked);
                }
                else
                {
                    c << static_cast<quint32>(0);
                    writeIntVec(c, {});
                }
            });

            out << scenBlock;
        }

        if (out.status() != QDataStream::Ok || !saveFile.commit())
        {
            if (outError) *outError = QStringLiteral("写入结果文件失败：%1").arg(filePath);
            return false;
        }
        return true;
    }

    bool MotionResultArchive::loadFromFile(const QString& filePath,
                                           ModelData::mModelData* model,
                                           MotionModelRecord& rec,
                                           QVector<int>* outLoadedScenarioIds,
                                           QString* outError)
    {
        if (outLoadedScenarioIds)
            outLoadedScenarioIds->clear();

        QFile file(filePath);
        if (!file.exists())
        {
            if (outError) *outError = QStringLiteral("结果文件不存在：%1").arg(filePath);
            return false;
        }
        if (!file.open(QIODevice::ReadOnly))
        {
            if (outError) *outError = QStringLiteral("无法打开结果文件：%1").arg(filePath);
            return false;
        }

        QDataStream in(&file);
        in.setVersion(QDataStream::Qt_5_13);
        in.setByteOrder(QDataStream::LittleEndian);

        quint32 magic = 0, version = 0, scenarioCount = 0;
        in >> magic >> version >> scenarioCount;
        if (in.status() != QDataStream::Ok || magic != kResultArchiveMagic)
        {
            if (outError) *outError = QStringLiteral("文件不是有效的 MxSim.Motion 结果数据库（*.mxmres）。");
            return false;
        }
        if (version == 0 || version > kResultArchiveVersion || scenarioCount > 4096u)
        {
            if (outError) *outError = QStringLiteral("结果文件版本（v%1）高于当前软件支持版本，请重新求解该方案。").arg(version);
            return false;
        }

        int loadedCount = 0;
        for (quint32 sIdx = 0; sIdx < scenarioCount; ++sIdx)
        {
            QByteArray scenBlock;
            in >> scenBlock;
            if (in.status() != QDataStream::Ok || scenBlock.isEmpty())
                break;

            QDataStream sIn(scenBlock);
            sIn.setVersion(QDataStream::Qt_5_13);
            sIn.setByteOrder(QDataStream::LittleEndian);

            quint32 chunkCount = 0;
            sIn >> chunkCount;
            if (sIn.status() != QDataStream::Ok || chunkCount > 1024u)
                continue;

            int savedScenarioId = -1;
            QString savedScenarioName;
            auto loadedResult = std::make_shared<MotionOcc::RigidResult>();
            std::shared_ptr<MotionOcc::NativeMotionInput> loadedInput;
            std::vector<MechMotionData::mMotionCurveRequest> loadedCurves;
            std::vector<int> loadedTrackedMarkers;
            bool hasMeta = false;
            std::shared_ptr<const MotionOcc::CablePartSet> archivedParts;
            std::shared_ptr<MotionOcc::NativeMotionGeometry> archivedGeometry;

            for (quint32 cIdx = 0; cIdx < chunkCount; ++cIdx)
            {
                QString tag;
                quint32 chunkVer = 0;
                qint8 compFlag = 0;
                quint32 rawSize = 0;
                QByteArray storedPayload;
                sIn >> tag >> chunkVer >> compFlag >> rawSize >> storedPayload;
                if (sIn.status() != QDataStream::Ok)
                    break;

                // 未知版本或未来新增的块：由于 storedPayload 自带精确字节长度，此处直接 continue 即可零错位跳过！
                if (chunkVer != kChunkVerV1)
                    continue;

                QByteArray rawPayload;
                if (!decodeChunk(storedPayload, compFlag != 0, rawPayload))
                    continue;

                QDataStream c(rawPayload);
                c.setVersion(QDataStream::Qt_5_13);
                c.setByteOrder(QDataStream::LittleEndian);

                if (tag == QLatin1String("meta"))
                {
                    qint32 scId = -1, term = 0;
                    double endT = 0.0, stepT = 0.0;
                    c >> scId >> savedScenarioName >> endT >> stepT >> term >> loadedResult->diagnostics;
                    if (c.status() == QDataStream::Ok)
                    {
                        savedScenarioId = scId;
                        loadedResult->scenarioId = scId;
                        loadedResult->termination = static_cast<MotionOcc::ResultTermination>(term);
                        hasMeta = true;
                    }
                }
                else if (tag == QLatin1String("run"))
                {
                    QByteArray events;
                    c >> loadedResult->runId >> loadedResult->attemptedTime >> events;
                    const auto parsed = QJsonDocument::fromJson(events);
                    if (c.status() != QDataStream::Ok || !parsed.isArray()) {
                        if (outError) *outError = QStringLiteral("运行记录或事件数据不完整。");
                        return false;
                    }
                    loadedResult->events = parsed.array();
                }
                else if (tag == QLatin1String("input"))
                {
                    auto inp = std::make_shared<MotionOcc::NativeMotionInput>();
                    QByteArray docBytes;
                    c >> docBytes >> inp->document.bodyPartBindings >> inp->document.ownsTopologyCad;
                    if (!docBytes.isEmpty())
                    {
                        QJsonParseError jerr;
                        const auto jdoc = QJsonDocument::fromJson(docBytes, &jerr);
                        if (jerr.error == QJsonParseError::NoError && jdoc.isObject())
                            inp->document.root = jdoc.object();
                    }
                    quint32 bodyCount = 0;
                    c >> bodyCount;
                    if (c.status() != QDataStream::Ok || bodyCount > 1000000u)
                        continue;
                    inp->bodies.resize(bodyCount);
                    for (quint32 bi = 0; bi < bodyCount; ++bi)
                    {
                        auto& pb = inp->bodies[bi];
                        qint32 bid = 0, pid = 0;
                        c >> bid >> pb.body.name >> pid >> pb.body.fixed >> pb.body.massKg >> pb.body.densityKgM3;
                        pb.body.id = bid;
                        pb.body.partId = pid;
                        c >> pb.properties.massKg;
                        readStdArray(c, pb.properties.centerMm);
                        readStdArray(c, pb.properties.inertiaKgM2);
                    }
                    qint32 scId = 0;
                    c >> scId >> inp->scenario.name >> inp->scenario.duration >> inp->scenario.step;
                    inp->scenario.id = scId;
                    readStdArray(c, inp->scenario.gravityMS2);

                    bool hasGeo = false;
                    c >> hasGeo;
                    if (hasGeo)
                    {
                        auto geo = std::make_shared<MotionOcc::NativeMotionGeometry>();
                        c >> geo->diagnostics;
                        quint32 bmCount = 0;
                        c >> bmCount;
                        bool geoOk = (c.status() == QDataStream::Ok && bmCount <= 1000000u);
                        for (quint32 i = 0; geoOk && i < bmCount; ++i)
                        {
                            qint32 id = 0;
                            MotionOcc::NativeTriangleMesh m;
                            c >> id;
                            geoOk = readTriangleMesh(c, m);
                            if (geoOk) geo->bodyMeshes.emplace(id, std::move(m));
                        }
                        quint32 jmCount = 0;
                        if (geoOk) c >> jmCount;
                        geoOk = geoOk && (c.status() == QDataStream::Ok && jmCount <= 1000000u);
                        for (quint32 i = 0; geoOk && i < jmCount; ++i)
                        {
                            qint32 id = 0;
                            MotionOcc::NativeJointGeometry jg;
                            c >> id;
                            geoOk = readTriangleMesh(c, jg.surface)
                                 && readCurveGeo(c, jg.curveI)
                                 && readCurveGeo(c, jg.curveJ);
                            if (geoOk) geo->joints.emplace(id, std::move(jg));
                        }
                        quint32 fbCount = 0;
                        if (geoOk) c >> fbCount;
                        geoOk = geoOk && (c.status() == QDataStream::Ok && fbCount <= 100000u);
                        if (geoOk) geo->flexBodies.resize(fbCount);
                        for (quint32 i = 0; geoOk && i < fbCount; ++i)
                        {
                            auto& fb = geo->flexBodies[i];
                            qint32 fid = -1, bid = -1;
                            QByteArray defBytes;
                            c >> fid >> bid >> defBytes >> fb.youngModulus >> fb.poissonRatio >> fb.density;
                            fb.id = fid;
                            fb.bodyId = bid;
                            if (!defBytes.isEmpty())
                            {
                                QJsonParseError jerr;
                                const auto jdoc = QJsonDocument::fromJson(defBytes, &jerr);
                                if (jerr.error == QJsonParseError::NoError && jdoc.isObject())
                                    fb.definition = jdoc.object();
                            }
                            geoOk = readDoubleVec(c, fb.nodes)
                                 && readIntVec(c, fb.tetrahedra)
                                 && readNestedIntVec(c, fb.attachGroups)
                                 && readDoubleVec(c, fb.attachPositions);
                            if (geoOk)
                            {
                                c >> fb.independentInterfaces;
                                geoOk = readIntVec(c, fb.interfaceBodyIds)
                                     && readNestedIntVec(c, fb.interfaceJointGroups);
                            }
                        }
                        if (geoOk && c.status() == QDataStream::Ok) {
                            inp->geometry = geo;
                            archivedGeometry=geo;
                        }
                    }
                    if (c.status() == QDataStream::Ok)
                        loadedInput = inp;
                }
                else if (tag == QLatin1String("cable_parts"))
                {
                    archivedParts=MotionOcc::CablePartArchive::read(c);
                    if (!archivedParts || c.status()!=QDataStream::Ok || !c.atEnd()) {
                        if (outError) *outError=QStringLiteral("线缆检查用零件表面不完整，无法载入此结果。");
                        return false;
                    }
                }
                else if (tag == QLatin1String("frames"))
                {
                    quint32 fCount = 0;
                    c >> fCount;
                    if (c.status() != QDataStream::Ok || fCount > 10000000u)
                        continue;
                    loadedResult->frames.resize(fCount);
                    for (quint32 fi = 0; fi < fCount; ++fi)
                    {
                        auto& fr = loadedResult->frames[fi];
                        quint32 bCount = 0;
                        c >> fr.seconds >> bCount;
                        if (c.status() != QDataStream::Ok || bCount > 1000000u) break;
                        fr.bodies.resize(bCount);
                        for (quint32 bi = 0; bi < bCount; ++bi)
                        {
                            qint32 bid = 0;
                            c >> bid;
                            fr.bodies[bi].bodyId = bid;
                            readStdArray(c, fr.bodies[bi].positionMm);
                            readStdArray(c, fr.bodies[bi].rotation);
                            readStdArray(c, fr.bodies[bi].velocityMmS);
                            readStdArray(c, fr.bodies[bi].angularVelocityDegS);
                        }
                        quint32 jCount = 0;
                        c >> jCount;
                        if (c.status() != QDataStream::Ok || jCount > 1000000u) break;
                        fr.joints.resize(jCount);
                        for (quint32 ji = 0; ji < jCount; ++ji)
                        {
                            qint32 jid = 0;
                            c >> jid >> fr.joints[ji].position >> fr.joints[ji].speed;
                            fr.joints[ji].jointId = jid;
                        }
                    }
                }
                else if (tag == QLatin1String("channels"))
                {
                    quint32 chCount = 0;
                    c >> chCount;
                    if (c.status() != QDataStream::Ok || chCount > 5000000u)
                        continue;
                    loadedResult->channels.resize(chCount);
                    for (quint32 ci = 0; ci < chCount; ++ci)
                    {
                        auto& ch = loadedResult->channels[ci];
                        qint32 sid = 0, comps = 1;
                        c >> ch.sourceType >> sid >> ch.variable >> ch.unit >> comps;
                        ch.sourceId = sid;
                        ch.components = comps;
                        if (!readDoubleVec(c, ch.values))
                            break;
                    }
                    MotionOcc::restoreContactSamples(loadedResult->channels);
                }
                else if (tag == QLatin1String("flex"))
                {
                    quint32 fxCount = 0;
                    c >> fxCount;
                    if (c.status() != QDataStream::Ok || fxCount > 100000u)
                        continue;
                    loadedResult->flexBodies.resize(fxCount);
                    for (quint32 xi = 0; xi < fxCount; ++xi)
                    {
                        auto& fx = loadedResult->flexBodies[xi];
                        qint32 fid = 0, bid = 0, mCnt = 0, iCnt = 0, reqCnt = 0;
                        c >> fid >> bid;
                        fx.flexId = fid;
                        fx.bodyId = bid;
                        if (!readDoubleVec(c, fx.referenceNodes) ||
                            !readIntVec(c, fx.surfaceTriangles) ||
                            !readNestedDoubleVec(c, fx.nodePositions) ||
                            !readIntVec(c, fx.tetrahedra))
                            break;
                        c >> mCnt >> iCnt >> fx.densityKgMm3;
                        fx.modeCount = mCnt;
                        fx.interfaceCount = iCnt;
                        if (!readDoubleVec(c, fx.psiInternal) ||
                            !readDoubleVec(c, fx.initialInterfacePoses) ||
                            !readNestedDoubleVec(c, fx.interfacePoses) ||
                            !readNestedDoubleVec(c, fx.modalCoordinates))
                            break;
                        c >> fx.reducedDynamics;
                        c >> reqCnt >> fx.modalBasis.kind >> fx.modalBasis.cutoffHz;
                        fx.modalBasis.requestedCount = reqCnt;
                        if (!readDoubleVec(c, fx.modalBasis.frequenciesHz) ||
                            !readDoubleVec(c, fx.modalBasis.shapes) ||
                            !readNestedIntVec(c, fx.modalBasis.attachmentGroups) ||
                            !readIntVec(c, fx.modalBasis.interfaceBodyIds))
                            break;
                        c >> fx.modalBasis.diagnostics;
                        if (!readIntVec(c, fx.modalBasis.sourceModeIds) ||
                            !readIntVec(c, fx.sourceNodeIds) ||
                            !readDoubleVec(c, fx.contourMassFractions))
                            break;
                    }
                }
                else if (tag == QLatin1String("ui_state"))
                {
                    quint32 reqCount = 0;
                    c >> reqCount;
                    if (c.status() == QDataStream::Ok && reqCount <= 100000u)
                    {
                        loadedCurves.reserve(reqCount);
                        for (quint32 ri = 0; ri < reqCount; ++ri)
                        {
                            MechMotionData::mMotionCurveRequest req;
                            qint8 hasColor = 0;
                            c >> req >> hasColor;
                            if (hasColor)
                            {
                                qint32 rgba = 0;
                                c >> rgba;
                                req.m_color = QColor::fromRgba(static_cast<QRgb>(rgba));
                            }
                            c >> req.m_visible;
                            if (c.status() == QDataStream::Ok)
                                loadedCurves.push_back(std::move(req));
                        }
                        readIntVec(c, loadedTrackedMarkers);
                    }
                }
            }

            if (!hasMeta || loadedResult->frames.empty())
                continue;

            // 匹配模型中的目标求解方案（优先按 ID + 名称，其次按方案名，再次按单方案兜底）
            MechMotionData::mMotionScenario* targetScenario = rec.scenarios.getData(savedScenarioId);
            if (targetScenario && !savedScenarioName.isEmpty() && targetScenario->getName() != savedScenarioName)
            {
                if (auto* byName = rec.scenarios.getData(savedScenarioName))
                    targetScenario = byName;
            }
            if (!targetScenario && !savedScenarioName.isEmpty())
                targetScenario = rec.scenarios.getData(savedScenarioName);
            if (!targetScenario)
            {
                const auto allIds = rec.scenarios.getAllIDs();
                if (allIds.size() == 1 && scenarioCount == 1)
                    targetScenario = rec.scenarios.getData(allIds.front());
            }
            if (!targetScenario)
                continue;

            const int targetId = targetScenario->getId();
            loadedResult->scenarioId = targetId;

            if (archivedParts) {
                if (!loadedInput || !archivedGeometry || !MotionOcc::CablePartArchive::bound(*archivedParts,loadedInput->document)) {
                    if (outError) *outError=QStringLiteral("零件表面与结果文件中的装配绑定不一致。");
                    return false;
                }
                archivedGeometry->cableParts=archivedParts;
            }
            if (!loadedInput && model)
            {
                auto rebuilt = std::make_shared<MotionOcc::NativeMotionInput>();
                QString prepErr;
                if (prepareBaseNativeMotion(model, rec, targetId, *rebuilt, prepErr))
                {
                    // 老归档缺少求解时的表面，不能借用当前装配替代历史几何。
                    loadedInput = rebuilt;
                    if (rebuilt->geometry && rebuilt->geometry->cableParts) {
                        auto copy=std::make_shared<MotionOcc::NativeMotionGeometry>(*rebuilt->geometry);
                        copy->cableParts.reset();
                        rebuilt->geometry=copy;
                    }
                }
            }
            if (!loadedInput)
            {
                loadedInput = std::make_shared<MotionOcc::NativeMotionInput>();
                loadedInput->document = rec.extDoc;
                loadedInput->scenario.id = targetId;
                loadedInput->scenario.name = targetScenario->getName();
            }
            loadedInput->scenario.id = targetId;

            syncSolvedResultToScenario(model, rec, targetId, *loadedInput, *loadedResult);

            if (targetScenario->getCurveRequests().empty() && !loadedCurves.empty())
            {
                for (const auto& req : loadedCurves)
                    targetScenario->addCurveRequest(req);
            }
            for (int mid : loadedTrackedMarkers)
                targetScenario->addTrackedMarkerId(mid);

            if (outLoadedScenarioIds)
                outLoadedScenarioIds->append(targetId);
            ++loadedCount;
        }

        if (loadedCount == 0)
        {
            if (outError) *outError = QStringLiteral("结果文件中未找到与当前模型匹配的求解方案。");
            return false;
        }
        return true;
    }
}
