#include "Foundation/MxLicenseManager.h"
#include "MotionWorkbench/MxMotionWorkbench.h"
#include "MotionWorkbench/MxMotionBodyPickerWidget.h"
#include "MeshKernel/MxMeshEngine.h"
#include "UiShell/MxAsyncTaskRunner.h"
#include "UiShell/MxMainWindow.h"
#include "UiShell/MxMaterialManagerPanel.h"
#include "UiShell/MxParamWidgets.h"

#include "MotionJsonTemplateExporter.h"
#include "MotionMediaExporter.h"
#include "MotionReportBuilderDialog.h"
#include "MotionTreeIcons.h"
#include "MotionVelocityCurveForce.h"
#include "Engine/NativeMnfPreview.h"
#include "NativeMotionTypedPanels.h"
#include "UiPalette.h"
#include "mFramelessMessageBox.h"
#include "mRibbonWidget.h"

#include <DockAreaWidget.h>
#include <DockManager.h>
#include <DockWidget.h>

#include <QApplication>
#include <QBuffer>
#include <QCoreApplication>
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QJsonDocument>
#include <QMainWindow>
#include <QMenu>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QtGui/private/qzipreader_p.h>

#include <algorithm>
#include <cmath>

namespace MxMotionUi
{
    namespace
    {
        QIcon motionIcon(const char* rel)
        {
            return QIcon(QStringLiteral(":/mMainWidgets/Icon/") + QString::fromUtf8(rel));
        }

        QJsonObject vec3Json(double x, double y, double z)
        {
            return QJsonObject{{QStringLiteral("x"), x}, {QStringLiteral("y"), y}, {QStringLiteral("z"), z}};
        }

        QVector3D vec3FromJson(const QJsonValue& v, const QVector3D& fallback = QVector3D(0, 0, 0))
        {
            if (v.isObject())
            {
                const QJsonObject o = v.toObject();
                return QVector3D(static_cast<float>(o.value(QStringLiteral("x")).toDouble(fallback.x())),
                                 static_cast<float>(o.value(QStringLiteral("y")).toDouble(fallback.y())),
                                 static_cast<float>(o.value(QStringLiteral("z")).toDouble(fallback.z())));
            }
            if (v.isArray())
            {
                const QJsonArray a = v.toArray();
                if (a.size() >= 3)
                {
                    return QVector3D(static_cast<float>(a[0].toDouble(fallback.x())),
                                     static_cast<float>(a[1].toDouble(fallback.y())),
                                     static_cast<float>(a[2].toDouble(fallback.z())));
                }
            }
            return fallback;
        }

        QString entityCategoryIconRel(const QString& col, const QJsonObject& row)
        {
            if (col == QLatin1String("bodies"))
                return row.value(QStringLiteral("isFixed")).toBool() ? QStringLiteral("Motion/FixedDeputy.png")
                                                                     : QStringLiteral("Motion/movingBody.png");
            if (col == QLatin1String("autoFlexBodies") || col == QLatin1String("importedMnfBodies"))
                return QStringLiteral("Motion/mnf.png");
            if (col == QLatin1String("markers"))
                return QStringLiteral("caotu/dian.png");
            if (col == QLatin1String("joints"))
            {
                static const QMap<QString, QString> kJointIcons{
                    {QStringLiteral("Revolute"),         QStringLiteral("Motion/joint_revolute.svg")},
                    {QStringLiteral("Translational"),    QStringLiteral("Motion/joint_prismatic.svg")},
                    {QStringLiteral("Cylindrical"),      QStringLiteral("Motion/joint_cylindrical.svg")},
                    {QStringLiteral("Spherical"),        QStringLiteral("Motion/joint_spherical.svg")},
                    {QStringLiteral("Fixed"),            QStringLiteral("Motion/joint_fixed.svg")},
                    {QStringLiteral("Universal"),        QStringLiteral("Motion/joint_universal.svg")},
                    {QStringLiteral("ConstantVelocity"), QStringLiteral("Motion/joint_cv.svg")},
                    {QStringLiteral("Screw"),            QStringLiteral("Motion/joint_screw.svg")},
                    {QStringLiteral("Planar"),           QStringLiteral("Motion/joint_planar.svg")},
                    {QStringLiteral("PointLine"),        QStringLiteral("Motion/joint_pointLine.svg")},
                    {QStringLiteral("PointPlane"),       QStringLiteral("Motion/joint_pointPlane.svg")},
                    {QStringLiteral("PointOnSurface"),   QStringLiteral("Motion/joint_pointOnSurface.svg")},
                    {QStringLiteral("PointOnCurve"),     QStringLiteral("Motion/joint_pointOnCurve.svg")},
                    {QStringLiteral("CurveOnCurve"),     QStringLiteral("Motion/joint_curveOnCurve.svg")},
                    {QStringLiteral("Parallel"),         QStringLiteral("Motion/joint_parallel.svg")},
                    {QStringLiteral("Perpendicular"),    QStringLiteral("Motion/joint_perpendicular.svg")},
                    {QStringLiteral("Direction"),        QStringLiteral("Motion/joint_direction.svg")}
                };
                return kJointIcons.value(row.value(QStringLiteral("jointType")).toString(),
                                         QStringLiteral("Motion/joint_revolute.svg"));
            }
            if (col == QLatin1String("couplings"))
            {
                const QString ct = row.value(QStringLiteral("couplingType")).toString();
                if (ct == QLatin1String("GearRack")) return QStringLiteral("Motion/coupling_gearRack.svg");
                if (ct == QLatin1String("Cable"))    return QStringLiteral("Motion/coupling_cable.svg");
                return QStringLiteral("Motion/coupling_gear.svg");
            }
            if (col == QLatin1String("drives") || col == QLatin1String("bodyDrives"))
                return QStringLiteral("Motion/drive.png");
            if (col == QLatin1String("springs"))
            {
                const QString st = row.value(QStringLiteral("springType")).toString();
                if (st == QLatin1String("Translational")) return QStringLiteral("Motion/conn_spring_axial.svg");
                if (st == QLatin1String("Torsional"))     return QStringLiteral("Motion/conn_spring_torsion.svg");
                return QStringLiteral("Motion/conn_spring_point.svg");
            }
            if (col == QLatin1String("softStops"))     return QStringLiteral("Motion/conn_soft_stop.svg");
            if (col == QLatin1String("tensionCables")) return QStringLiteral("Motion/conn_tension_cable.svg");
            if (col == QLatin1String("vectorForces"))
            {
                const QString lt = row.value(QStringLiteral("loadType")).toString();
                if (lt == QLatin1String("Bushing"))      return QStringLiteral("Motion/conn_bushing.svg");
                if (lt == QLatin1String("Torque"))       return QStringLiteral("Motion/load_vector_torque.svg");
                if (lt == QLatin1String("TriForce"))     return QStringLiteral("Motion/load_tri_force.svg");
                if (lt == QLatin1String("TriTorque"))    return QStringLiteral("Motion/load_tri_torque.svg");
                if (lt == QLatin1String("ScalarForce"))  return QStringLiteral("Motion/load_scalar_force.svg");
                if (lt == QLatin1String("ScalarTorque")) return QStringLiteral("Motion/load_scalar_torque.svg");
                return QStringLiteral("Motion/load_vector_force.svg");
            }
            if (col == QLatin1String("contacts"))            return QStringLiteral("Motion/load_contact.svg");
            if (col == QLatin1String("sensors"))             return QStringLiteral("Motion/sensor_displacement.png");
            if (col == QLatin1String("controllers"))         return QStringLiteral("Motion/controlCalculation.png");
            if (col == QLatin1String("controlInputs"))       return QStringLiteral("Motion/controlInput.png");
            if (col == QLatin1String("hydraulicCylinders"))  return QStringLiteral("Motion/mp_hyd_cylinder.svg");
            if (col == QLatin1String("hydraulicMotors"))     return QStringLiteral("Motion/mp_hyd_motor.svg");
            if (col == QLatin1String("hydraulicNodes"))      return QStringLiteral("Motion/mp_hyd_chamber.svg");
            if (col == QLatin1String("hydraulicComponents")) return QStringLiteral("Motion/mp_valve_servo.svg");
            if (col == QLatin1String("electricMotors"))      return QStringLiteral("Motion/mp_elec_motor.svg");
            if (col == QLatin1String("powerSupplies"))       return QStringLiteral("Motion/mp_power_supply.svg");
            if (col == QLatin1String("inverters"))           return QStringLiteral("Motion/mp_inverter.svg");
            if (col == QLatin1String("ehaActuators"))        return QStringLiteral("Motion/mp_eha_actuator.svg");
            if (col == QLatin1String("emaActuators"))        return QStringLiteral("Motion/mp_ema_actuator.svg");
            if (col == QLatin1String("scenarios"))           return QStringLiteral("BrowserTree/motion_solveParentItem.png");
            return QStringLiteral("BrowserTree/motion.png");
        }
    }

    MxMotionWorkbench::MxMotionWorkbench(QObject* parent)
        : QObject(parent)
    {
        MxMotionCore::MxNextMotionBridge::ensureInitializedDocument(m_motionDoc);

        // 为驱动/载荷函数表达式编辑器注入支持 STEP/IF_POS/CLAMP/LERP 等完整多体语法的编译求值器与曲线停靠窗预览器
        MxUi::MxExprBuilderWidget::setCustomTimeEvaluator(
            [](const QString& exprText, double tSec, bool* outOk) -> double {
                MxMotionExt::VelocityStateExpr compiled;
                if (!compiled.compile(exprText))
                {
                    if (outOk) *outOk = false;
                    return 0.0;
                }
                if (outOk) *outOk = true;
                return compiled.evaluate1D(tSec, tSec, 0.0);
            });

        MxUi::MxExprBuilderWidget::setCustomCompileValidator(
            [](const QString& exprText, bool /*allowStateVars*/, QString* outErr) -> bool {
                MxMotionExt::VelocityStateExpr compiled;
                if (compiled.compile(exprText))
                    return true;
                bool ok = false;
                (void)MxUi::MxExprBuilderWidget::evaluateAtTime(exprText, 0.0, &ok);
                if (!ok && outErr)
                    *outErr = QStringLiteral("表达式语法错误");
                return ok;
            });

        MxUi::MxExprBuilderWidget::setCurveDockPreviewHandler(
            [this](const QString& exprText, const QString& unitText, bool /*allowStateVars*/) {
                ensurePlotDockCreated();
                if (!m_plotWidget)
                    return;
                const double tEnd = activeScenarioEndTimeSec(10.0);
                QVector<double> ts, ys;
                ts.reserve(401);
                ys.reserve(401);
                for (int i = 0; i <= 400; ++i)
                {
                    const double t = tEnd * (static_cast<double>(i) / 400.0);
                    bool ok = false;
                    const double y = MxUi::MxExprBuilderWidget::evaluateAtTime(exprText, t, &ok);
                    ts.push_back(t);
                    ys.push_back(ok ? y : 0.0);
                }
                m_plotWidget->clearOverlayCurves();
                m_plotWidget->setSignalProcessMode(SignalProcessMode::TimeDomain);
                m_plotWidget->addCustomOverlaySeries(
                    QStringLiteral("f(t) = %1").arg(exprText),
                    unitText,
                    ts,
                    ys,
                    QColor(37, 99, 235));
                showCurvePlotDock(false);
            });

        m_animTimer.setInterval(20); // ~50 FPS 墙钟精确物理倍速回放
        connect(&m_animTimer, &QTimer::timeout, this, [this] {
            const qint64 nowNs = m_animWallClock.isValid() ? m_animWallClock.nsecsElapsed() : 20000000LL;
            double wallDtSec = (m_lastTickNs > 0 && nowNs > m_lastTickNs)
                ? static_cast<double>(nowNs - m_lastTickNs) * 1.0e-9
                : 0.020;
            m_lastTickNs = nowNs;
            wallDtSec = std::clamp(wallDtSec, 0.002, 0.120);

            if (m_modalPreviewActive)
            {
                m_modalPreviewPhase += wallDtSec * 1.8 * m_playSpeed;
                if (m_modalPreviewPhase > 2.0)
                    m_modalPreviewPhase = std::fmod(m_modalPreviewPhase, 2.0);
                syncViewportSymbolsAndPostFrame();
                return;
            }
            if (!m_hasSolvedResult || m_lastResult.frames.size() < 2)
            {
                m_animTimer.stop();
                return;
            }
            const double tEnd = m_lastResult.frames.back().seconds;
            const double tStart = m_lastResult.frames.front().seconds;
            if (tEnd <= tStart + 1.0e-9)
            {
                m_animTimer.stop();
                return;
            }
            double nextT = m_currentAnimTimeSec + wallDtSec * m_playSpeed;
            if (nextT >= tEnd)
            {
                if (m_animLoop)
                {
                    nextT = tStart + std::fmod(nextT - tStart, tEnd - tStart);
                }
                else
                {
                    seekAnimationTime(tEnd);
                    m_animTimer.stop();
                    return;
                }
            }
            seekAnimationTime(nextT);
        });
    }

    MxMotionWorkbench::~MxMotionWorkbench() = default;

    void MxMotionWorkbench::bindHostWorkspace(const HostWorkspaceBindings& bindings)
    {
        m_host = bindings;
        ensurePlotDockCreated();

        if (m_host.selectionState)
        {
            m_host.selectionState->motionGlyphRayPicker =
                [this](const QVector3D& rayO, const QVector3D& rayD, float radiusMm) -> bool {
                    return pickAndActivateMotionGlyphAtRay(rayO, rayD, radiusMm);
                };
        }

        MxMotionExt::MotionMediaExporter::setViewportCaptureProvider([this]() -> QImage {
            if (m_host.primaryViewport)
                return m_host.primaryViewport->grabFramebufferImage();
            return QImage();
        });
    }

    void MxMotionWorkbench::logMessage(const QString& msg) const
    {
        if (m_host.appendLog)
            m_host.appendLog(msg);
    }

    QByteArray MxMotionWorkbench::serializeModel(int /*modelID*/) const
    {
        QByteArray payload;
        QBuffer buf(&payload);
        buf.open(QIODevice::WriteOnly);
        QDataStream out(&buf);
        out.setVersion(QDataStream::Qt_5_15);

        const QByteArray jsonBytes = QJsonDocument(m_motionDoc.root).toJson(QJsonDocument::Compact);
        out << jsonBytes;
        out << static_cast<qint32>(m_motionDoc.bodyPartBindings.size());
        for (auto it = m_motionDoc.bodyPartBindings.cbegin(); it != m_motionDoc.bodyPartBindings.cend(); ++it)
        {
            out << static_cast<qint32>(it.key());
            out << it.value();
        }
        return payload;
    }

    void MxMotionWorkbench::deserializeModel(int /*modelID*/, const QByteArray& payload)
    {
        QBuffer buf;
        buf.setData(payload);
        buf.open(QIODevice::ReadOnly);
        QDataStream in(&buf);
        in.setVersion(QDataStream::Qt_5_15);

        QByteArray jsonBytes;
        qint32 bindCount = 0;
        in >> jsonBytes >> bindCount;

        MotionOcc::NativeMotionDocument parsed;
        QString err;
        if (MotionOcc::parseNativeMotionDocument(jsonBytes, parsed, err))
        {
            for (qint32 i = 0; i < bindCount && in.status() == QDataStream::Ok; ++i)
            {
                qint32 bodyId = -1;
                QVector<int> parts;
                in >> bodyId >> parts;
                if (bodyId >= 0)
                    parsed.bodyPartBindings[bodyId] = parts;
            }
            parsed.ownsTopologyCad = true;
            m_motionDoc = std::move(parsed);
            m_resultsByScenario.clear();
            m_inputsByScenario.clear();
            m_activeScenarioId = -1;
            m_hasSolvedResult = false;
            m_postPlaybackViewActive = false;
            m_modalPreviewActive = false;
            m_clearanceOverlayVisible = false;
            m_strainProbeVisible = false;
            if (m_host.postRenderState)
                m_host.postRenderState->clearPostResults();
            syncViewportSymbolsAndPostFrame();
            if (m_host.requestTreeRefresh)
                m_host.requestTreeRefresh();
        }
    }

    void MxMotionWorkbench::clearModel(int /*modelID*/)
    {
        m_animTimer.stop();
        restoreTemporaryFlexFocusGhosting();
        m_motionDoc = MotionOcc::NativeMotionDocument{};
        MxMotionCore::MxNextMotionBridge::ensureInitializedDocument(m_motionDoc);
        m_resultsByScenario.clear();
        m_inputsByScenario.clear();
        m_activeScenarioId = -1;
        m_hasSolvedResult = false;
        m_postPlaybackViewActive = false;
        m_modalPreviewActive = false;
        m_clearanceOverlayVisible = false;
        m_strainProbeVisible = false;
        m_flexEvaluators.clear();
        m_activePanelPickReceiver = nullptr;
        if (m_host.postRenderState)
            m_host.postRenderState->clearPostResults();
        if (m_plotWidget)
            m_plotWidget->clearPlot();
        syncViewportSymbolsAndPostFrame();
    }

    void MxMotionWorkbench::enterPreProcessingViewportMode()
    {
        m_animTimer.stop();
        m_modalPreviewActive = false;
        m_postPlaybackViewActive = false;
        if (m_host.postRenderState)
            m_host.postRenderState->showMultibodySymbols = true;
    }

    void MxMotionWorkbench::commitMotionDocument(MotionOcc::NativeMotionDocument nextDoc, const QString& undoTitle)
    {
        const MotionOcc::NativeMotionDocument prevSnap = m_motionDoc;
        const MotionOcc::NativeMotionDocument nextSnap = std::move(nextDoc);

        auto applyDoc = [this](const MotionOcc::NativeMotionDocument& snap) {
            m_motionDoc = snap;
            MxMotionCore::MxNextMotionBridge::ensureInitializedDocument(m_motionDoc);
            syncViewportSymbolsAndPostFrame();
            if (m_schematicDlg)
                m_schematicDlg->syncDocument(m_motionDoc, lastSolvedResult(), 0);
            if (m_host.requestTreeRefresh)
                m_host.requestTreeRefresh();
        };

        if (m_host.undoStack)
        {
            m_host.undoStack->push(
                undoTitle,
                [applyDoc, nextSnap] { applyDoc(nextSnap); },
                [applyDoc, prevSnap] { applyDoc(prevSnap); });
        }
        else
        {
            applyDoc(nextSnap);
        }
    }

    void MxMotionWorkbench::applyMotionDocumentDirect(const MotionOcc::NativeMotionDocument& snapDoc)
    {
        m_animTimer.stop();
        m_modalPreviewActive = false;
        m_postPlaybackViewActive = false;
        if (m_host.postRenderState)
            m_host.postRenderState->showMultibodySymbols = true;
        m_motionDoc = snapDoc;
        MxMotionCore::MxNextMotionBridge::ensureInitializedDocument(m_motionDoc);
        syncViewportSymbolsAndPostFrame();
        if (m_schematicDlg)
            m_schematicDlg->syncDocument(m_motionDoc, lastSolvedResult(), 0);
        if (m_host.requestTreeRefresh)
            m_host.requestTreeRefresh();
    }

    bool MxMotionWorkbench::unbindRemovedAssemblyNodes(MotionOcc::NativeMotionDocument& doc,
                                                       const std::vector<uint32_t>& removedNodeIds)
    {
        if (removedNodeIds.empty())
            return false;
        QSet<int> removedSet;
        for (uint32_t nid : removedNodeIds)
        {
            if (nid != 0)
                removedSet.insert(static_cast<int>(nid));
        }
        if (removedSet.isEmpty())
            return false;

        bool changed = false;
        for (auto it = doc.bodyPartBindings.begin(); it != doc.bodyPartBindings.end(); ++it)
        {
            QVector<int>& vec = it.value();
            const int oldSize = vec.size();
            vec.erase(std::remove_if(vec.begin(), vec.end(),
                                     [&](int pid) { return removedSet.contains(pid); }),
                      vec.end());
            if (vec.size() != oldSize)
                changed = true;
        }

        QJsonObject md = doc.root.value(QStringLiteral("motionData")).toObject();
        if (md.value(QStringLiteral("bodies")).isArray())
        {
            QJsonArray bodies = md.value(QStringLiteral("bodies")).toArray();
            bool bodyArrChanged = false;
            for (int i = 0; i < bodies.size(); ++i)
            {
                QJsonObject bo = bodies[i].toObject();
                const QJsonArray idsArr = bo.value(QStringLiteral("geoEntityIds")).toArray();
                if (idsArr.isEmpty())
                    continue;
                const QJsonArray namesArr = bo.value(QStringLiteral("geoEntityNames")).toArray();
                const bool pairedNames = (namesArr.size() == idsArr.size());
                QJsonArray newIds, newNames;
                bool rowDiff = false;
                for (int k = 0; k < idsArr.size(); ++k)
                {
                    const int pid = idsArr[k].toInt(-1);
                    if (removedSet.contains(pid))
                    {
                        rowDiff = true;
                        continue;
                    }
                    newIds.append(idsArr[k]);
                    if (pairedNames)
                        newNames.append(namesArr[k]);
                }
                if (rowDiff)
                {
                    bo[QStringLiteral("geoEntityIds")] = newIds;
                    if (pairedNames)
                        bo[QStringLiteral("geoEntityNames")] = newNames;
                    bodies[i] = bo;
                    bodyArrChanged = true;
                    changed = true;
                }
            }
            if (bodyArrChanged)
            {
                md[QStringLiteral("bodies")] = bodies;
                doc.root[QStringLiteral("motionData")] = md;
            }
        }
        return changed;
    }

    void MxMotionWorkbench::enforceFlexBodyMutualExclusion(MotionOcc::NativeMotionDocument& doc,
                                                           const QString& activeFlexCollection,
                                                           int activeFlexId,
                                                           int targetBodyId) const
    {
        if (targetBodyId < 0)
            return;
        for (const QString& flexCol : {QStringLiteral("autoFlexBodies"), QStringLiteral("importedMnfBodies")})
        {
            const QJsonArray arr = doc.collection(flexCol);
            for (const auto& v : arr)
            {
                QJsonObject o = v.toObject();
                const int oid = o.value(QStringLiteral("id")).toInt(-1);
                if (flexCol == activeFlexCollection && oid == activeFlexId)
                    continue;
                if (o.value(QStringLiteral("targetBodyId")).toInt(-1) == targetBodyId &&
                    o.value(QStringLiteral("enabled")).toBool(true))
                {
                    o[QStringLiteral("enabled")] = false;
                    MxMotionCore::MxNextMotionBridge::upsertEntity(doc, flexCol, o);
                }
            }
        }
    }

    void MxMotionWorkbench::upsertMotionEntityLive(const QString& collection,
                                                   const QJsonObject& updatedRow,
                                                   const QString& undoTitle)
    {
        enterPreProcessingViewportMode();
        MotionOcc::NativeMotionDocument next = m_motionDoc;
        const int id = MxMotionCore::MxNextMotionBridge::upsertEntity(next, collection, updatedRow);
        if ((collection == QLatin1String("autoFlexBodies") || collection == QLatin1String("importedMnfBodies")) &&
            updatedRow.value(QStringLiteral("enabled")).toBool(true))
        {
            enforceFlexBodyMutualExclusion(next, collection, id, updatedRow.value(QStringLiteral("targetBodyId")).toInt(-1));
        }
        const QString title = undoTitle.isEmpty()
            ? QStringLiteral("更新 %1").arg(updatedRow.value(QStringLiteral("name")).toString(collection))
            : undoTitle;
        commitMotionDocument(std::move(next), title);
    }

    double MxMotionWorkbench::activeScenarioEndTimeSec(double fallbackSec) const
    {
        QJsonObject sc;
        if (m_activeScenarioId >= 0)
            sc = m_motionDoc.entity(QStringLiteral("scenarios"), m_activeScenarioId);
        if (sc.isEmpty() && !m_motionDoc.collection(QStringLiteral("scenarios")).isEmpty())
            sc = m_motionDoc.collection(QStringLiteral("scenarios")).first().toObject();
        const double tEnd = sc.value(QStringLiteral("endTime")).toDouble(fallbackSec);
        return (tEnd > 1.0e-6) ? tEnd : fallbackSec;
    }

    QVector3D MxMotionWorkbench::bodyLocalToWorldPoint(int bodyId, const QVector3D& localPt, bool /*subtractComWhenSaving*/) const
    {
        if (bodyId < 0)
            return localPt;
        const QJsonObject b = m_motionDoc.entity(QStringLiteral("bodies"), bodyId);
        if (b.isEmpty())
            return localPt;
        const QJsonObject cObj = b.value(QStringLiteral("centerOfMass")).toObject();
        const QVector3D com(static_cast<float>(cObj.value(QStringLiteral("x")).toDouble(0.0)),
                            static_cast<float>(cObj.value(QStringLiteral("y")).toDouble(0.0)),
                            static_cast<float>(cObj.value(QStringLiteral("z")).toDouble(0.0)));
        return com + localPt;
    }

    void MxMotionWorkbench::clearPanelTransientHighlights()
    {
        if (!m_host.selectionState)
            return;
        m_host.selectionState->partSurfaceHighlights.clear();
        m_host.selectionState->partBoxHighlights.clear();
        m_host.selectionState->tempTopoHighlights.clear();
        m_host.selectionState->hasActivePickerPoint = false;
        m_host.selectionState->transientPointMarkers.clear();
        m_host.selectionState->transientDirectionMarkers.clear();
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMotionWorkbench::setPanelTransientMarkers(
        const std::vector<MxRender::TransientPointMarker3D>& points,
        const std::vector<MxRender::TransientDirectionMarker3D>& directions)
    {
        if (!m_host.selectionState)
            return;
        m_host.selectionState->transientPointMarkers     = points;
        m_host.selectionState->transientDirectionMarkers = directions;
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMotionWorkbench::highlightDualBodiesInViewport(int actionBodyId,
                                                          int baseBodyId,
                                                          const QColor& actionBoxCol,
                                                          const QColor& baseBoxCol,
                                                          int extraBaseBodyId)
    {
        if (!m_host.selectionState)
            return;
        // 全工作台统一采用真实三维深度测试 CAD 表面语义高亮（动作体=红、基本体=蓝、附加参考体=青绿），
        // 彻底摒弃在倾斜与嵌套装配中易遮挡混淆的世界轴对齐线框包围盒 (PartAABB)！
        m_host.selectionState->partSurfaceHighlights.clear();
        m_host.selectionState->partBoxHighlights.clear();

        auto normalizeRoleSurfaceCol = [](const QColor& c, const QColor& fallback) -> QColor {
            if (!c.isValid())
                return fallback;
            QColor out = c;
            if (out.alpha() == 255)
                out.setAlpha(122);
            return out;
        };
        const QColor actSurfCol   = normalizeRoleSurfaceCol(actionBoxCol, QColor(228, 58, 58, 122));
        const QColor baseSurfCol  = normalizeRoleSurfaceCol(baseBoxCol,   QColor(36, 128, 255, 122));
        const QColor extraSurfCol = QColor(20, 176, 128, 122);

        auto applyBodySurfaceCol = [&](int bid, const QColor& surfCol) {
            if (bid < 0)
                return;
            for (int pid : m_motionDoc.bodyPartBindings.value(bid))
            {
                if (pid > 0)
                {
                    const uint32_t nid = static_cast<uint32_t>(pid);
                    m_host.selectionState->partSurfaceHighlights[nid] = surfCol;
                }
            }
        };

        // 先着色附加参考体（青绿）与基本体（蓝），再着色动作体（红，同体冲突时红色优先）
        applyBodySurfaceCol(extraBaseBodyId, extraSurfCol);
        applyBodySurfaceCol(baseBodyId,      baseSurfCol);
        applyBodySurfaceCol(actionBodyId,    actSurfCol);

        // 若当前参数面板存在已注册选体控件，进一步联动当前激活控件的高饱和焦点高亮与特征边点亮
        if (MxUi::MxPickTargetHub::instance().hasRegisteredContributors() ||
            MxUi::MxPickTargetHub::instance().hasActiveReceiver())
        {
            MxUi::MxPickTargetHub::instance().syncViewportPickerHighlights();
        }
        else
        {
            m_host.selectionState->selectedHits.clear();
            m_host.selectionState->tempTopoHighlights.clear();
            m_host.selectionState->hasActivePickerPoint = false;
        }
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMotionWorkbench::highlightBodyPartsInViewport(const std::vector<int>& bodyIds, bool clearWhenEmpty)
    {
        if (!m_host.selectionState)
            return;
        if (clearWhenEmpty || !bodyIds.empty())
        {
            m_host.selectionState->partSurfaceHighlights.clear();
            m_host.selectionState->partBoxHighlights.clear();
        }

        static const QColor kBodyASurf(228, 58, 58, 122);
        static const QColor kBodyBSurf(36, 128, 255, 122);

        for (std::size_t bi = bodyIds.size(); bi > 0; --bi)
        {
            const int bid = bodyIds[bi - 1];
            if (bid < 0)
                continue;
            const bool isPrimary = ((bi - 1) == 0);
            const QColor& surfCol = isPrimary ? kBodyASurf : kBodyBSurf;
            for (int pid : m_motionDoc.bodyPartBindings.value(bid))
            {
                if (pid > 0)
                {
                    const uint32_t nid = static_cast<uint32_t>(pid);
                    m_host.selectionState->partSurfaceHighlights[nid] = surfCol;
                }
            }
        }
        if (MxUi::MxPickTargetHub::instance().hasRegisteredContributors() ||
            MxUi::MxPickTargetHub::instance().hasActiveReceiver())
        {
            MxUi::MxPickTargetHub::instance().syncViewportPickerHighlights();
        }
        else if (!bodyIds.empty())
        {
            m_host.selectionState->selectedHits.clear();
        }
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMotionWorkbench::restoreTemporaryFlexFocusGhosting()
    {
        if (m_savedFlexFocusTransparency.empty())
            return;
        if (m_host.assemblyDoc)
        {
            for (const auto& kv : m_savedFlexFocusTransparency)
            {
                if (auto* mn = m_host.assemblyDoc->mutableNode(kv.first))
                    mn->transparencyPercent = kv.second;
            }
        }
        m_savedFlexFocusTransparency.clear();
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMotionWorkbench::applyTemporaryFlexFocusGhosting(int targetBodyId)
    {
        restoreTemporaryFlexFocusGhosting();
        if (!m_host.assemblyDoc || targetBodyId < 0)
            return;

        std::set<uint32_t> targetNodes;
        for (int pid : m_motionDoc.bodyPartBindings.value(targetBodyId))
        {
            if (pid > 0)
                targetNodes.insert(static_cast<uint32_t>(pid));
        }
        if (targetNodes.empty())
            return;

        for (const auto& n : m_host.assemblyDoc->nodes())
        {
            if (n.isSubAssembly || n.protoId == 0 || targetNodes.count(n.nodeId) > 0)
                continue;
            if (!m_host.assemblyDoc->isNodeEffectivelyVisible(n.nodeId))
                continue;
            if (auto* mn = m_host.assemblyDoc->mutableNode(n.nodeId))
            {
                m_savedFlexFocusTransparency[n.nodeId] = mn->transparencyPercent;
                mn->transparencyPercent = std::max(mn->transparencyPercent, 80);
            }
        }
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    double MxMotionWorkbench::recommendAutoFlexElementSize(int bodyId) const
    {
        if (!m_host.assemblyDoc || bodyId < 0)
            return 5.0;
        const QVector<int> boundParts = m_motionDoc.bodyPartBindings.value(bodyId);
        if (boundParts.isEmpty())
            return 5.0;

        MxGeo::BBox3D worldBox;
        std::size_t totalTopoFaces = 0;
        for (int pid : boundParts)
        {
            if (pid <= 0)
                continue;
            const uint32_t nid = static_cast<uint32_t>(pid);
            const auto* nd = m_host.assemblyDoc->node(nid);
            const auto* proto = nd ? m_host.assemblyDoc->prototype(nd->protoId) : nullptr;
            if (nd && !nd->isSubAssembly && proto && proto->localBounds.isValid())
            {
                worldBox.expandBox(proto->localBounds, m_host.assemblyDoc->effectiveWorldMatrix(nid, 0.0f));
                totalTopoFaces += proto->faceMeta.size();
            }
        }
        const double diag = worldBox.isValid() ? static_cast<double>(worldBox.diagonal()) : 0.0;
        if (diag <= 1.0e-3 || !std::isfinite(diag))
            return 5.0;
        const double ratio = (totalTopoFaces > 40) ? 0.135 : 0.115;
        const double minRec = (totalTopoFaces > 40) ? 3.2 : 2.2;
        const double rec = std::clamp(ratio * diag, minRec, 22.0);
        return QString::number(rec, 'f', 3).toDouble();
    }

    bool MxMotionWorkbench::generateAndPreviewAutoFlexMesh(int autoFlexId,
                                                           bool forceRemesh,
                                                           QString* outError)
    {
        if (!m_host.assemblyDoc || (!m_host.prototypeMeshes && !m_host.instanceMeshes))
        {
            if (outError) *outError = QStringLiteral("工作区几何或网格容器未就绪");
            return false;
        }
        QJsonObject flexRow = m_motionDoc.entity(QStringLiteral("autoFlexBodies"), autoFlexId);
        if (flexRow.isEmpty())
        {
            if (outError) *outError = QStringLiteral("未找到自动柔性体 #%1").arg(autoFlexId);
            return false;
        }

        enterPreProcessingViewportMode();

        const int bodyId = flexRow.value(QStringLiteral("targetBodyId")).toInt(-1);
        const QVector<int> boundParts = m_motionDoc.bodyPartBindings.value(bodyId);
        if (bodyId < 0 || boundParts.isEmpty())
        {
            if (outError) *outError = QStringLiteral("自动柔性体 %1 关联的运动体未绑定几何部件")
                                          .arg(flexRow.value(QStringLiteral("name")).toString());
            return false;
        }

        double elemSize = flexRow.value(QStringLiteral("elementSize")).toDouble(0.0);
        if (elemSize <= 0.0)
            elemSize = flexRow.value(QStringLiteral("meshSize")).toDouble(0.0);
        if (elemSize <= 0.0)
            elemSize = recommendAutoFlexElementSize(bodyId);

        // 保持 elementSize 与 meshSize 双键同步一致
        if (std::abs(flexRow.value(QStringLiteral("elementSize")).toDouble(0.0) - elemSize) > 1.0e-9 ||
            std::abs(flexRow.value(QStringLiteral("meshSize")).toDouble(0.0) - elemSize) > 1.0e-9)
        {
            flexRow[QStringLiteral("elementSize")] = elemSize;
            flexRow[QStringLiteral("meshSize")]    = elemSize;
            MxMotionCore::MxNextMotionBridge::upsertEntity(m_motionDoc, QStringLiteral("autoFlexBodies"), flexRow);
        }

        const double connRad = flexRow.value(QStringLiteral("connectionRadius")).toDouble(10.0);
        if (forceRemesh && flexRow.value(QStringLiteral("interfaceMode")).toString(QStringLiteral("SharedBody")) != QLatin1String("Independent"))
        {
            flexRow.remove(QStringLiteral("mesh"));
            flexRow.remove(QStringLiteral("meshFile"));
            flexRow.remove(QStringLiteral("attachGroups"));
            MxMotionCore::MxNextMotionBridge::upsertEntity(m_motionDoc, QStringLiteral("autoFlexBodies"), flexRow);
        }
        const QJsonObject embeddedFlexMesh = flexRow.value(QStringLiteral("mesh")).toObject();
        const QJsonArray embeddedFlexNodes = embeddedFlexMesh.value(QStringLiteral("nodes")).toArray();
        const QJsonArray embeddedFlexTets  = embeddedFlexMesh.value(QStringLiteral("tetrahedra")).toArray();
        const bool hasEmbeddedVolumeMesh   = (!forceRemesh && !embeddedFlexNodes.isEmpty() && !embeddedFlexTets.isEmpty() && boundParts.size() == 1);

        // 收集连接在该运动体上的所有运动副原点，用于在四面体网格上生成可视化与求解共用的 RBE2 耦合蜘蛛束
        struct JointAnchor { QString name; QVector3D worldOrigin; };
        std::vector<JointAnchor> jointAnchors;
        for (const auto& jv : m_motionDoc.collection(QStringLiteral("joints")))
        {
            const QJsonObject jo = jv.toObject();
            if (!jo.value(QStringLiteral("enabled")).toBool(true))
                continue;
            if (jo.value(QStringLiteral("actionBodyId")).toInt(-1) == bodyId ||
                jo.value(QStringLiteral("baseBodyId")).toInt(-1) == bodyId)
            {
                jointAnchors.push_back({
                    jo.value(QStringLiteral("name")).toString(QStringLiteral("运动副")),
                    vec3FromJson(jo.value(QStringLiteral("origin")))
                });
            }
        }

        std::size_t totalNodes = 0;
        std::size_t totalTets  = 0;
        std::size_t totalSpiders = 0;
        bool meshedAnyNew = false;

        for (int rawPid : boundParts)
        {
            if (rawPid <= 0)
                continue;
            const uint32_t nid = static_cast<uint32_t>(rawPid);
            const auto* nd = m_host.assemblyDoc->node(nid);
            const auto* proto = (nd && !nd->isSubAssembly) ? m_host.assemblyDoc->prototype(nd->protoId) : nullptr;
            if (!nd || !proto)
                continue;

            const MxMesh::PartMeshData* existingMesh = m_host.resolveNodeMesh(nid, nd->protoId);
            const bool needRemesh = forceRemesh ||
                                    (existingMesh == nullptr) ||
                                    existingMesh->tets.empty();
            MxMesh::PartMeshData* targetMeshPtr = nullptr;
            if (needRemesh && hasEmbeddedVolumeMesh)
            {
                const QMatrix4x4 worldMat = m_host.assemblyDoc->effectiveWorldMatrix(nid, 0.0f);
                bool invOk = false;
                QMatrix4x4 invWorld = worldMat.inverted(&invOk);
                if (!invOk) invWorld.setToIdentity();

                MxMesh::PartMeshData importedPm;
                importedPm.protoId = nd->protoId;
                importedPm.order = MxMesh::MeshElementOrder::LinearFirstOrder;
                importedPm.nodes.reserve(static_cast<std::size_t>(embeddedFlexNodes.size()));
                for (int ni = 0; ni < embeddedFlexNodes.size(); ++ni)
                {
                    MxMesh::MeshNode mn;
                    mn.id = static_cast<uint32_t>(ni + 1);
                    mn.pos = invWorld.map(vec3FromJson(embeddedFlexNodes[ni]));
                    mn.topoDim = 3;
                    importedPm.nodes.push_back(mn);
                }

                struct TriFaceRec { std::array<uint32_t, 3> v; int count = 0; };
                std::map<std::array<uint32_t, 3>, TriFaceRec> faceCounter;
                uint32_t tetIdSeq = 1;
                for (const auto& tv : embeddedFlexTets)
                {
                    const QJsonArray ta = tv.toArray();
                    if (ta.size() != 4) continue;
                    const uint32_t n0 = static_cast<uint32_t>(ta[0].toInt(-1) + 1);
                    const uint32_t n1 = static_cast<uint32_t>(ta[1].toInt(-1) + 1);
                    const uint32_t n2 = static_cast<uint32_t>(ta[2].toInt(-1) + 1);
                    const uint32_t n3 = static_cast<uint32_t>(ta[3].toInt(-1) + 1);
                    if (n0 < 1 || n1 < 1 || n2 < 1 || n3 < 1 ||
                        n0 > importedPm.nodes.size() || n1 > importedPm.nodes.size() ||
                        n2 > importedPm.nodes.size() || n3 > importedPm.nodes.size())
                        continue;
                    MxMesh::MeshTetElement te;
                    te.id = tetIdSeq++;
                    te.nodes = {n0, n1, n2, n3, 0, 0, 0, 0, 0, 0};
                    te.meanRatioQuality = 0.78;
                    importedPm.tets.push_back(te);

                    const std::array<uint32_t, 3> faces[4] = {
                        {n0, n2, n1}, {n0, n1, n3}, {n1, n2, n3}, {n2, n0, n3}
                    };
                    for (const auto& f : faces)
                    {
                        auto sortedKey = f;
                        std::sort(sortedKey.begin(), sortedKey.end());
                        auto& rec = faceCounter[sortedKey];
                        rec.v = f;
                        rec.count += 1;
                    }
                }
                uint32_t triIdSeq = 1;
                for (const auto& kv : faceCounter)
                {
                    if (kv.second.count != 1) continue;
                    MxMesh::MeshTriElement tri;
                    tri.id = triIdSeq++;
                    tri.nodes = {kv.second.v[0], kv.second.v[1], kv.second.v[2], 0, 0, 0};
                    tri.geomFaceId = 1;
                    tri.aspectQuality = 0.80;
                    importedPm.tris.push_back(tri);
                    for (int ci = 0; ci < 3; ++ci)
                        importedPm.nodes[kv.second.v[ci] - 1].topoDim = 2;
                }
                const QJsonArray explicitGroups = flexRow.value(QStringLiteral("attachGroups")).toArray();
                for (int gi = 0; gi < explicitGroups.size(); ++gi)
                {
                    const QJsonArray ga = explicitGroups[gi].toArray();
                    std::vector<uint32_t> slaves;
                    QVector3D centroid(0, 0, 0);
                    for (const auto& iv : ga)
                    {
                        const int idx0 = iv.toInt(-1);
                        if (idx0 >= 0 && static_cast<std::size_t>(idx0) < importedPm.nodes.size())
                        {
                            slaves.push_back(static_cast<uint32_t>(idx0 + 1));
                            centroid += importedPm.nodes[static_cast<std::size_t>(idx0)].pos;
                        }
                    }
                    if (slaves.size() >= 3)
                    {
                        centroid /= static_cast<float>(slaves.size());
                        if (static_cast<std::size_t>(gi) < jointAnchors.size())
                            centroid = invWorld.map(jointAnchors[static_cast<std::size_t>(gi)].worldOrigin);
                        MxMesh::MeshNode masterNode;
                        masterNode.id = static_cast<uint32_t>(importedPm.nodes.size() + 1);
                        masterNode.pos = centroid;
                        masterNode.topoDim = 4;
                        importedPm.nodes.push_back(masterNode);

                        MxMesh::RbeSpiderCoupling sp;
                        sp.id = static_cast<uint32_t>(importedPm.rbeSpiders.size() + 1);
                        sp.isRbe3 = false;
                        sp.name = QStringLiteral("RBE2内嵌接口_%1").arg(gi + 1);
                        sp.masterNodeId = masterNode.id;
                        sp.slaveNodeIds = std::move(slaves);
                        importedPm.rbeSpiders.push_back(std::move(sp));
                    }
                }
                MxMesh::MxMeshEngine::recomputeQualityReport(importedPm);
                if (!importedPm.tets.empty())
                {
                    if (m_host.instanceMeshes)
                    {
                        targetMeshPtr = &m_host.instanceMeshes->insert_or_assign(nid, std::move(importedPm)).first->second;
                        if (m_host.protoMeshExcludedNodes)
                            m_host.protoMeshExcludedNodes->erase(nid);
                    }
                    else if (m_host.prototypeMeshes)
                    {
                        targetMeshPtr = &m_host.prototypeMeshes->insert_or_assign(nd->protoId, std::move(importedPm)).first->second;
                    }
                    meshedAnyNew = true;
                }
            }
            else if (needRemesh)
            {
                MxMesh::MeshSizingConfig cfg;
                const double protoDiag = std::max(6.0, static_cast<double>(proto->localBounds.diagonal()));
                const bool highTopoPart = (proto->faceMeta.size() > 40);
                // 多零件子装配合并柔体时，按各子零件自身尺度自适应上限，避免总成尺寸在细轴/小零件上过粗退化
                cfg.globalMaxSizeMm = std::max(1.0, std::min(elemSize, protoDiag * 0.24));
                cfg.globalMinSizeMm = std::max(1.0, std::min(cfg.globalMaxSizeMm * (highTopoPart ? 0.58 : 0.42), protoDiag * 0.11));
                if (highTopoPart)
                {
                    cfg.curvatureAngleDeg = 25.0;
                    cfg.growthRate        = 1.35;
                }
                cfg.generateVolumeTetMesh = true;
                cfg.optimizeRcmNumbering  = true;
                cfg.elementOrder = MxMesh::MeshElementOrder::LinearFirstOrder;

                const MxGeo::PartPrototype protoSnap = *proto;
                MxMesh::PartMeshData generated;
                QString meshErr;
                bool wasCancelled = false;
                MxUi::AsyncTaskOptions meshOpts;
                meshOpts.title = QStringLiteral("生成柔性体有限元网格");
                meshOpts.initialStage = QStringLiteral("正在对部件 %1 执行三维四面体网格剖分...").arg(nd->name);
                meshOpts.cancellable = true;
                meshOpts.indeterminate = true;
                meshOpts.parent = m_host.mainWindow;

                const bool meshOk = MxUi::runAsyncWithProgress(meshOpts, [&](MxUi::AsyncTaskContext& ctx) -> bool {
                    return MxMesh::MxMeshEngine::generatePrototypeMesh(protoSnap, cfg, generated, meshErr, ctx.cancelFlag) &&
                           !generated.tets.empty();
                }, &wasCancelled);

                if (!meshOk || generated.tets.empty())
                {
                    if (wasCancelled && meshErr.isEmpty())
                        meshErr = QStringLiteral("用户已中止柔性体网格剖分");
                    if (outError) *outError = QStringLiteral("柔性体部件 %1 四面体网格剖分失败：%2").arg(nd->name, meshErr);
                    logMessage(QStringLiteral("自动柔性体 · 部件 %1 四面体网格生成失败：%2").arg(nd->name, meshErr));
                    return false;
                }
                if (m_host.instanceMeshes)
                {
                    targetMeshPtr = &m_host.instanceMeshes->insert_or_assign(nid, std::move(generated)).first->second;
                    if (m_host.protoMeshExcludedNodes)
                        m_host.protoMeshExcludedNodes->erase(nid);
                }
                else if (m_host.prototypeMeshes)
                {
                    targetMeshPtr = &m_host.prototypeMeshes->insert_or_assign(nd->protoId, std::move(generated)).first->second;
                }
                meshedAnyNew = true;
            }
            else
            {
                if (m_host.instanceMeshes)
                {
                    auto itInst = m_host.instanceMeshes->find(nid);
                    if (itInst != m_host.instanceMeshes->end() && !itInst->second.tets.empty())
                        targetMeshPtr = &itInst->second;
                    else if (existingMesh)
                        targetMeshPtr = &m_host.instanceMeshes->insert_or_assign(nid, *existingMesh).first->second;
                }
                else if (m_host.prototypeMeshes)
                {
                    auto itP = m_host.prototypeMeshes->find(nd->protoId);
                    if (itP != m_host.prototypeMeshes->end())
                        targetMeshPtr = &itP->second;
                }
            }

            if (!targetMeshPtr)
                continue;
            MxMesh::PartMeshData& pm = *targetMeshPtr;

            // 若尚未建立关节耦合 RBE2 蜘蛛束（或刚重新剖分），按连接副原点在局部网格上自动生成耦合蜘蛛网
            if ((meshedAnyNew || pm.rbeSpiders.empty()) && !jointAnchors.empty())
            {
                // 清理先前可能附加的 topoDim==4 主控参考点，保持有限元节点纯净可重入
                while (!pm.nodes.empty() && pm.nodes.back().topoDim == 4)
                    pm.nodes.pop_back();
                pm.rbeSpiders.clear();

                const QMatrix4x4 worldMat = m_host.assemblyDoc->effectiveWorldMatrix(nid, 0.0f);
                bool invOk = false;
                const QMatrix4x4 invWorld = worldMat.inverted(&invOk);
                if (invOk)
                {
                    const int baseNodeCnt = static_cast<int>(pm.nodes.size());
                    for (const auto& ja : jointAnchors)
                    {
                        const QVector3D localPt = invWorld.map(ja.worldOrigin);
                        std::vector<std::pair<float, uint32_t>> distList;
                        distList.reserve(static_cast<std::size_t>(baseNodeCnt));
                        for (int i = 0; i < baseNodeCnt; ++i)
                        {
                            if (pm.nodes[static_cast<std::size_t>(i)].topoDim == 4)
                                continue;
                            const float d = (pm.nodes[static_cast<std::size_t>(i)].pos - localPt).length();
                            distList.emplace_back(d, pm.nodes[static_cast<std::size_t>(i)].id);
                        }
                        if (distList.empty())
                            continue;
                        std::sort(distList.begin(), distList.end());
                        const float band = (connRad > 0.0)
                            ? static_cast<float>(connRad)
                            : std::max(distList.front().first + static_cast<float>(elemSize * 1.8), static_cast<float>(elemSize * 2.5));
                        if (distList.front().first > std::max(band * 2.2f, static_cast<float>(elemSize * 4.0)))
                            continue;

                        std::vector<uint32_t> slaves;
                        for (std::size_t k = 0; k < distList.size() && slaves.size() < 16; ++k)
                        {
                            if (distList[k].first <= band || slaves.size() < 8)
                                slaves.push_back(distList[k].second);
                            else
                                break;
                        }
                        if (slaves.size() >= 6)
                        {
                            MxMesh::MeshNode masterNode;
                            masterNode.id      = static_cast<uint32_t>(pm.nodes.size() + 1);
                            masterNode.pos     = localPt;
                            masterNode.topoDim = 4;
                            pm.nodes.push_back(masterNode);

                            MxMesh::RbeSpiderCoupling sp;
                            sp.id           = static_cast<uint32_t>(pm.rbeSpiders.size() + 1);
                            sp.isRbe3       = false;
                            sp.name         = QStringLiteral("RBE2接口_%1").arg(ja.name);
                            sp.masterNodeId = masterNode.id;
                            sp.slaveNodeIds = std::move(slaves);
                            pm.rbeSpiders.push_back(std::move(sp));
                        }
                    }
                    MxMesh::MxMeshEngine::recomputeQualityReport(pm);
                }
            }

            for (const auto& v : pm.nodes)
                if (v.topoDim != 4) ++totalNodes;
            totalTets    += pm.tets.size();
            totalSpiders += pm.rbeSpiders.size();
        }

        if (m_host.primaryViewport)   m_host.primaryViewport->renderSettings().showFiniteElementMesh = true;
        if (m_host.secondaryViewport) m_host.secondaryViewport->renderSettings().showFiniteElementMesh = true;

        // 柔性体三维网格预览：清理整块面染色覆盖与整件金黄选中覆盖，配合周边部件 80% 虚化，让当前柔性体纯净缎面四面体单元线与 RBE2 蜘蛛网清晰呈现
        if (m_host.selectionState)
        {
            m_host.selectionState->partSurfaceHighlights.clear();
            m_host.selectionState->selectedHits.clear();
        }

        syncViewportSymbolsAndPostFrame();
        if (meshedAnyNew && m_host.requestTreeRefresh)
            m_host.requestTreeRefresh();

        const QString flexName = flexRow.value(QStringLiteral("name")).toString();
        const QString banner = QStringLiteral("柔性体 %1 有限元网格就绪：%2 节点，%3 四面体单元，%4 处 RBE2 耦合接口，尺寸 %5 mm")
            .arg(flexName).arg(totalNodes).arg(totalTets).arg(totalSpiders).arg(elemSize, 0, 'g', 4);
        if (m_host.setStatusBanner)
            m_host.setStatusBanner(banner);
        if (meshedAnyNew)
            logMessage(QStringLiteral("[自动柔性体] ") + banner);

        MxRender::MxBgfxContext::instance().requestFrame();
        return totalTets > 0;
    }

    void MxMotionWorkbench::onMainWindowCreated(QMainWindow* mainWindow,
                                                MechMainWindow::IRibbonHost* ribbonHost)
    {
        if (!ribbonHost)
            return;
        m_ribbonHost = ribbonHost;
        if (!m_host.mainWindow)
            m_host.mainWindow = mainWindow;

        MechCommon::registerPanelUneditCallback([this](bool /*clearPicked*/) {
            const bool hadActivePanel = !m_activeEditCollection.isEmpty();
            m_activePanelPickReceiver = nullptr;
            m_activeEditCollection.clear();
            m_activeEditEntityId = -1;
            m_activeTreeFolderKey.clear();
            if (hadActivePanel)
                syncViewportSymbolsAndPostFrame();
        });

        auto* hostMainWin = qobject_cast<MxUi::MxMainWindow*>(m_host.mainWindow);

        auto bindViewportZoomSymbolSync = [this](MxRender::MxBgfxViewport* vp) {
            if (!vp)
                return;
            QObject::connect(vp, &MxRender::MxBgfxViewport::cameraChanged, this, [this, vp] {
                if (!m_host.selectionState || !m_host.selectionState->postState)
                    return;
                const auto& ps = *m_host.selectionState->postState;
                if (ps.postAnimationActive || m_modalPreviewActive || !ps.showMultibodySymbols)
                    return;
                if (ps.jointGlyphs.empty() && ps.springs.empty() && ps.spanGlyphs.empty() && ps.forceVectors.empty())
                    return;
                const auto& cam = vp->camera();
                const float curSpan = cam.isOrthographic()
                    ? (cam.orthoHalfHeight() * 2.0f)
                    : (2.0f * cam.distance() * std::tan(36.0f * 0.5f * 3.14159265358979323846f / 180.0f));
                if (m_lastSymbolCamSpan > 1.0e-4f && std::abs(curSpan - m_lastSymbolCamSpan) / m_lastSymbolCamSpan < 0.03f)
                    return;
                syncViewportSymbolsAndPostFrame();
            }, Qt::UniqueConnection);
        };
        bindViewportZoomSymbolSync(m_host.primaryViewport);
        bindViewportZoomSymbolSync(m_host.secondaryViewport);

        ribbonHost->setAboutBranding(
            QStringLiteral("关于MxSim.Motion"),
            QStringLiteral("关于MxSim.Motion"),
            QStringLiteral("产品名称:MxSim.Motion多体动力学仿真软件\n版本号:V1.0\n发布时间：2026年01月01日\n版权所有：湖南迈曦软件有限责任公司\n公司官网：https://mxcae.com/"),
            QStringLiteral("　　迈曦软件成立于2020年8月10日，是由湖南大学通过科技成果转化的一家致力于工业CAE软件开发和技术服务的国家高新技术企业、国家科技型中小企业、湖南省专精特新中小企业。公司获得中车、三一、深创投等行业龙头企业战略投资。公司推出了多款面向复杂产品分析和设计的CAE工业软件MxSim、MxDesign、MxCloud、MxEdu，形成了仿真、设计、云服务与教育的多层次产品体系，为我国民用和军用复杂装备产品设计提供工程计算软件支撑。\n　　MxSim.Motion多体动力学仿真软件面向航空航天、汽车工业、轨道交通、工程机械与机器人等行业复杂运动机构及多物理场系统的仿真需求，提供从刚体运动学/动力学到刚柔耦合动力学、从三维接触碰撞到机电液控协同仿真的全方位解决方案。"));

        auto addBtn = [this, ribbonHost](MechMainWindow::mGroupWidget* grp,
                                         const QString& text,
                                         const char* iconRel,
                                         int row,
                                         int col,
                                         bool large,
                                         const QString& tip,
                                         std::function<void()> onClick) -> QToolButton* {
            if (!grp)
                return nullptr;
            QToolButton* btn = grp->addToolBtn(
                text, QString(), row, col, large ? 2 : 1, 1, large ? QSize(28, 28) : QSize(18, 18));
            const QString imgPath = QStringLiteral(":/mMainWidgets/Icon/") + QString::fromUtf8(iconRel);
            const QString effTip = tip.isEmpty() ? text : tip;
            ribbonHost->setQToolButton(btn, text, imgPath, effTip,
                                       large ? Qt::ToolButtonTextUnderIcon : Qt::ToolButtonTextBesideIcon);
            QObject::connect(btn, &QToolButton::clicked, this, std::move(onClick));
            return btn;
        };

        auto addPlannedBtn = [ribbonHost, hostMainWin](MechMainWindow::mGroupWidget* grp,
                                                       const QString& text,
                                                       const char* iconRel,
                                                       int row,
                                                       int col,
                                                       bool large) -> QToolButton* {
            if (!grp)
                return nullptr;
            QToolButton* btn = grp->addToolBtn(
                text, QString(), row, col, large ? 2 : 1, 1, large ? QSize(28, 28) : QSize(18, 18));
            const QString imgPath = QStringLiteral(":/mMainWidgets/Icon/") + QString::fromUtf8(iconRel);
            const QString tip = QStringLiteral("%1 · 规划功能，当前版本暂未开放").arg(text);
            ribbonHost->setQToolButton(btn, text, imgPath, tip,
                                       large ? Qt::ToolButtonTextUnderIcon : Qt::ToolButtonTextBesideIcon);
            btn->setEnabled(false);
            if (hostMainWin)
                hostMainWin->registerPlannedRibbonWidget(btn, grp);
            return btn;
        };

        auto promptImportMotionModel = [this] {
            const QString path = QFileDialog::getOpenFileName(
                m_host.mainWindow, QStringLiteral("导入多体运动模型或算例包"), QString(),
                QStringLiteral("多体运动工程与算例包 (*.motion.json *.mxmotion *.zip *.json)"));
            if (!path.isEmpty())
            {
                QString err;
                if (!importMotionModelFile(path, &err))
                    MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("导入失败"), err);
            }
        };

        auto promptExportMotionModel = [this] {
            const QString path = QFileDialog::getSaveFileName(
                m_host.mainWindow, QStringLiteral("导出多体运动模型"), QStringLiteral("model.motion.json"),
                QStringLiteral("多体模型 (*.motion.json)"));
            if (!path.isEmpty())
            {
                QString err;
                if (!exportMotionModelFile(path, &err))
                    MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("导出失败"), err);
            }
        };

        // 0) 主页 -> 文件分组追加“导入运动数据 / 导出运动数据”快捷入口
        if (auto* gHomeFile = ribbonHost->homeGroup(0))
        {
            addBtn(gHomeFile, QStringLiteral("导入运动数据"), "Motion/mech_electro_import.png", 0, 4, false,
                   QStringLiteral("导入 .motion.json、.mxmotion 或 .zip 多体运动模型与算例包"), promptImportMotionModel);
            addBtn(gHomeFile, QStringLiteral("导出运动数据"), "Motion/mech_electro_export.png", 1, 4, false,
                   QStringLiteral("将当前多体运动模型导出保存为 .motion.json 文件"), promptExportMotionModel);
            gHomeFile->updateLayout();
        }

        // 1) 文件 -> 导入 (4 项) / 导出 (5 项) 完整对齐
        if (QMenu* impMenu = ribbonHost->fileImportMenu())
        {
            impMenu->addSeparator();
            QAction* actImpModel = impMenu->addAction(motionIcon("Motion/mech_electro_import.png"),
                               QStringLiteral("运动数据模型或算例包 .motion.json / .mxmotion / .zip..."), this, promptImportMotionModel);
            actImpModel->setToolTip(QStringLiteral("导入 .motion.json、.mxmotion 或 .zip 多体运动工程与算例包"));
            QAction* actImpRes = impMenu->addAction(motionIcon("post/animation.png"),
                               QStringLiteral("运动仿真结果 .mxmres..."), this, [this] {
                const QString path = QFileDialog::getOpenFileName(
                    m_host.mainWindow, QStringLiteral("导入运动仿真结果"), QString(),
                    QStringLiteral("运动结果归档 (*.mxmres)"));
                if (!path.isEmpty())
                {
                    QString err;
                    if (!importMotionResultArchive(path, &err))
                        MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("导入结果失败"), err);
                }
            });
            actImpRes->setToolTip(QStringLiteral("导入已归档的 .mxmres 多体运动仿真结果帧与响应通道"));
            QAction* actImpMnf = impMenu->addAction(motionIcon("Motion/mnf.png"),
                               QStringLiteral("模态中性文件 .mnf..."), this, [this] {
                const QString path = QFileDialog::getOpenFileName(
                    m_host.mainWindow, QStringLiteral("导入 MNF 模态柔性体"), QString(),
                    QStringLiteral("模态中性文件 (*.mnf *.json)"));
                if (!path.isEmpty())
                {
                    QString err;
                    if (importMnfFlexBodyFile(path, -1, true, &err) < 0)
                        MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("导入 MNF 失败"), err);
                }
            });
            actImpMnf->setToolTip(QStringLiteral("导入外部 .mnf 模态中性文件并绑定至目标运动体"));
            QAction* actImpFe = impMenu->addAction(motionIcon("Mesh/ti.png"),
                               QStringLiteral("有限元柔性体网格 .inp / .cdb / .bdf..."), this, [this] {
                const QString path = QFileDialog::getOpenFileName(
                    m_host.mainWindow, QStringLiteral("导入外部有限元四面体网格生成柔性体"), QString(),
                    QStringLiteral("有限元网格 (*.inp *.cdb *.bdf *.nas *.vol)"));
                if (!path.isEmpty())
                {
                    QString err;
                    if (importExternalFeMeshToAutoFlex(path, -1, true, &err) < 0)
                        MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("导入有限元网格失败"), err);
                }
            });
            actImpFe->setToolTip(QStringLiteral("导入外部四面体有限元体网格并执行模态缩减生成柔性体"));
        }

        if (QMenu* expMenu = ribbonHost->fileExportMenu())
        {
            expMenu->addSeparator();
            QAction* actExpModel = expMenu->addAction(motionIcon("Motion/mech_electro_export.png"),
                               QStringLiteral("运动数据模型 .motion.json..."), this, promptExportMotionModel);
            actExpModel->setToolTip(QStringLiteral("将当前多体运动模型导出保存为 .motion.json 文件"));
            QAction* actExpTpl = expMenu->addAction(motionIcon("BrowserTree/motion.png"),
                               QStringLiteral("运动数据 JSON 模板与 Schema..."), this, [this] {
                MxMotionExt::exportMotionJsonTemplatesInteractive(m_host.mainWindow);
            });
            actExpTpl->setToolTip(QStringLiteral("导出标准 .motion.json 示例模板与字段 Schema 说明"));
            QAction* actExpRes = expMenu->addAction(motionIcon("post/animation.png"),
                               QStringLiteral("运动仿真结果 .mxmres..."), this, [this] {
                if (!m_hasSolvedResult)
                {
                    MechMainWindow::mFramelessMessageBox::information(
                        m_host.mainWindow, QStringLiteral("导出运动结果"), QStringLiteral("请先完成至少一个方案的求解。"));
                    return;
                }
                const QString path = QFileDialog::getSaveFileName(
                    m_host.mainWindow, QStringLiteral("导出运动仿真结果归档"), QStringLiteral("simulation_result.mxmres"),
                    QStringLiteral("运动结果归档 (*.mxmres)"));
                if (!path.isEmpty())
                {
                    QString err;
                    if (!exportMotionResultArchive(path, m_activeScenarioId, &err))
                        MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("导出结果失败"), err);
                }
            });
            actExpRes->setToolTip(QStringLiteral("将当前已解方案的三维运动帧与响应曲线归档导出为 .mxmres 文件"));
            QAction* actExpLoad = expMenu->addAction(motionIcon("Motion/fea_mxsim.svg"),
                               QStringLiteral("结构特征载荷与工况 .mx / .inp / .cdb / .bdf / .csv..."), this, [this] {
                openLoadExportPanel(-1);
            });
            actExpLoad->setToolTip(QStringLiteral("提取多体动态约束反力并导出结构有限元静力或瞬态载荷卡片"));
            QAction* actExpRep = expMenu->addAction(motionIcon("homepage/baocun3x.png"),
                               QStringLiteral("后处理分析报告 .html / .pdf..."), this, [this] {
                openReportBuilderDialog();
            });
            actExpRep->setToolTip(QStringLiteral("生成包含模型拓扑、统计极值与曲线截图的 HTML 或 PDF 分析报告"));
        }

        // 2) 体定义页
        ribbonHost->createRibbonPage(QStringLiteral("体定义"));
        if (auto* g = ribbonHost->addGroup(QStringLiteral("体定义"), QStringLiteral("运动体")))
        {
            addBtn(g, QStringLiteral("一键生成运动体"), "xuanzequanbu.png",      0, 0, true,
                   QStringLiteral("将场景中全部未分配几何零件自动生成对应运动体并计算质量惯量"), [this] { createBodiesOneKey(false); });
            addBtn(g, QStringLiteral("批量定义运动体"), "Motion/bodyBatch.png",  0, 1, true,
                   QStringLiteral("按零件或子装配体粒度批量生成运动体，支持材料密度继承与固定基座自动识别"), [this] { openBodyBatchPanel(); });
            addBtn(g, QStringLiteral("运动体"),         "Motion/movingBody.png", 0, 2, true,
                   QStringLiteral("手动创建单个运动体并绑定几何部件、质量惯量与初速度"), [this] { createDefaultEntity(QStringLiteral("bodies")); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("体定义"), QStringLiteral("参考几何与向导")))
        {
            addBtn(g, QStringLiteral("标记点"),       "caotu/dian.png",            0, 0, true,
                   QStringLiteral("在运动体或大地参考系上创建局部参考坐标标记点，用于施加载荷或轨迹测量"), [this] { createDefaultEntity(QStringLiteral("markers")); });
            addBtn(g, QStringLiteral("快速建模向导"), "Motion/aircraftReport.png", 0, 1, true,
                   QStringLiteral("按建体、特征建副、接触检索与试算验证四步引导快速完成多体建模"), [this] { openQuickModelingWizardPanel(); });
            addBtn(g, QStringLiteral("材料管理"),     "BrowserTree/cailiao3x.png", 0, 2, true,
                   QStringLiteral("创建与管理工程材料密度与弹性参数，并批量指派给几何部件与运动体"), [this] { openMaterialManagerFromWorkbench(0); });
            g->updateLayout();
        }

        // 3) 柔性体页（有限元接口统一打开完整特征载荷与网格交换面板）
        ribbonHost->createRibbonPage(QStringLiteral("柔性体"));
        if (auto* g = ribbonHost->addGroup(QStringLiteral("柔性体"), QStringLiteral("定义柔性体")))
        {
            addBtn(g, QStringLiteral("自动柔性体"),   "Motion/mnf.png",                        0, 0, true,
                   QStringLiteral("基于构件三维几何自动剖分四面体网格并执行 Craig-Bampton 模态缩减生成柔性体"), [this] { createDefaultEntity(QStringLiteral("autoFlexBodies")); });
            addBtn(g, QStringLiteral("导入 MNF…"),    "Motion/mech_electro_import.png",        0, 1, true,
                   QStringLiteral("导入外部模态中性文件 .mnf 并自动匹配关联运动副接口节点"), [this] { createDefaultEntity(QStringLiteral("importedMnfBodies")); });
            addBtn(g, QStringLiteral("导入网格建柔"), "Mesh/ti.png",                           0, 2, true,
                   QStringLiteral("导入外部有限元体网格 .inp / .cdb / .bdf / .vol 生成模态缩减柔性体"), [this] { openLoadExportPanel(4); });
            addBtn(g, QStringLiteral("模态检查器"),   "BrowserTree/motion_chartChildItem.png", 0, 3, true,
                   QStringLiteral("查看柔性体各阶固有频率与模态质量，并在三维视口动态预览模态振型"), [this] { openModalInspectorPanel(-1); });
            addBtn(g, QStringLiteral("材料管理"),     "BrowserTree/cailiao3x.png",             0, 4, true,
                   QStringLiteral("管理柔性体与结构部件的弹性模量、泊松比、密度与屈服强度参数"), [this] { openMaterialManagerFromWorkbench(0); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("柔性体"), QStringLiteral("有限元模型与结果接口")))
        {
            addBtn(g, QStringLiteral("MxSim 接口"),       "Motion/fea_mxsim.svg",   0, 0, true,
                   QStringLiteral("导出结构特征工况载荷与 RBE3 承载面耦合模型 .mx"), [this] { openLoadExportPanel(0); });
            addBtn(g, QStringLiteral("Abaqus 接口"),      "Motion/fea_abaqus.svg",  0, 1, true,
                   QStringLiteral("导出动态铰点反力与惯性载荷为 .inp 结构有限元分析卡片"), [this] { openLoadExportPanel(1); });
            addBtn(g, QStringLiteral("ANSYS 接口"),       "Motion/fea_ansys.svg",   0, 2, true,
                   QStringLiteral("导出多体动态载荷为 .cdb / APDL 结构分析载荷卡片"), [this] { openLoadExportPanel(2); });
            addBtn(g, QStringLiteral("Nastran 模型接口"), "Motion/fea_nastran.svg", 0, 3, true,
                   QStringLiteral("导出多体动态载荷为 .bdf 静力或瞬态载荷卡片"), [this] { openLoadExportPanel(3); });
            g->updateLayout();
        }

        // 4) 运动副与约束页
        ribbonHost->createRibbonPage(QStringLiteral("运动副与约束"));
        if (auto* g = ribbonHost->addGroup(QStringLiteral("运动副与约束"), QStringLiteral("基本运动副")))
        {
            addBtn(g, QStringLiteral("智能同轴建副"), "CenterMainWindow/zhinengxuanze3x.png", 0, 0, true,
                   QStringLiteral("自动识别装配体中同轴配合的圆柱面与轴孔特征并批量创建旋转副"), [this] { createCoaxialJointsOneKey(QStringLiteral("Revolute")); });
            addBtn(g, QStringLiteral("旋转副"), "Motion/joint_revolute.svg",    0, 1, true,
                   QStringLiteral("创建仅保留 1 个绕轴旋转自由度的铰链旋转副"), [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Revolute")); });
            addBtn(g, QStringLiteral("移动副"), "Motion/joint_prismatic.svg",   0, 2, true,
                   QStringLiteral("创建仅保留 1 个沿轴平移自由度的滑块移动副"), [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Translational")); });
            addBtn(g, QStringLiteral("柱面副"), "Motion/joint_cylindrical.svg", 0, 3, true,
                   QStringLiteral("创建保留沿轴平移与绕轴旋转 2 个自由度的圆柱副"), [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Cylindrical")); });
            addBtn(g, QStringLiteral("球面副"), "Motion/joint_spherical.svg",   0, 4, true,
                   QStringLiteral("创建约束空间同点、保留 3 个旋转自由度的球铰副"), [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Spherical")); });
            addBtn(g, QStringLiteral("固定副"), "Motion/joint_fixed.svg",       0, 5, false,
                   QStringLiteral("创建完全锁死两构件间 6 个相对自由度的刚性固定副"), [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Fixed")); });
            addBtn(g, QStringLiteral("万向节"), "Motion/joint_universal.svg",   1, 5, false,
                   QStringLiteral("创建保留两个正交轴旋转自由度的十字轴万向节"), [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Universal")); });
            addBtn(g, QStringLiteral("恒速副"), "Motion/joint_cv.svg",          0, 6, false,
                   QStringLiteral("创建保证输入输出轴等角速度传动的等速万向节约束"), [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("ConstantVelocity")); });
            addBtn(g, QStringLiteral("螺纹副"), "Motion/joint_screw.svg",       1, 6, false,
                   QStringLiteral("创建按给定导程耦合轴向移动与绕轴旋转的螺旋运动副"), [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Screw")); });
            addBtn(g, QStringLiteral("平面副"), "Motion/joint_planar.svg",      0, 7, false,
                   QStringLiteral("创建约束构件在参考平面内做两平动一转动运动的平面副"), [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Planar")); });
            addBtn(g, QStringLiteral("点线副"), "Motion/joint_pointLine.svg",   1, 7, false,
                   QStringLiteral("创建约束动作体作用点始终位于基本体指定直线轴上的点线副"), [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("PointLine")); });
            addBtn(g, QStringLiteral("点面副"), "Motion/joint_pointPlane.svg",  0, 8, false,
                   QStringLiteral("创建约束动作体作用点始终位于基本体指定平面上的点面副"), [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("PointPlane")); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("运动副与约束"), QStringLiteral("几何约束")))
        {
            addBtn(g, QStringLiteral("点在面上副"), "Motion/joint_pointOnSurface.svg", 0, 0, false,
                   QStringLiteral("创建约束动作体跟踪点始终贴合在基本体三维自由曲面上的高副"), [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("PointOnSurface")); });
            addBtn(g, QStringLiteral("点在线上副"), "Motion/joint_pointOnCurve.svg",   1, 0, false,
                   QStringLiteral("创建约束动作体跟踪点沿基本体三维空间曲线导轨滑移的高副"), [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("PointOnCurve")); });
            addBtn(g, QStringLiteral("线在线上副"), "Motion/joint_curveOnCurve.svg",   0, 1, false,
                   QStringLiteral("创建约束两构件空间轮廓曲线始终保持接触相切的曲线高副"), [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("CurveOnCurve")); });
            addBtn(g, QStringLiteral("平行约束"),   "Motion/joint_parallel.svg",       1, 1, false,
                   QStringLiteral("约束两构件特征轴线始终保持空间平行，限制 2 个相对旋转自由度"), [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Parallel")); });
            addBtn(g, QStringLiteral("垂直约束"),   "Motion/joint_perpendicular.svg",  0, 2, false,
                   QStringLiteral("约束两构件特征轴线始终保持空间正交，限制 1 个相对旋转自由度"), [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Perpendicular")); });
            addBtn(g, QStringLiteral("方向约束"),   "Motion/joint_direction.svg",      1, 2, false,
                   QStringLiteral("锁死两构件间的全部 3 个相对旋转姿态自由度"), [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Direction")); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("运动副与约束"), QStringLiteral("耦合副")))
        {
            addBtn(g, QStringLiteral("齿轮副"),     "Motion/coupling_gear.svg",     0, 0, true,
                   QStringLiteral("创建按传动比或节圆齿数耦合两个旋转副角位移的齿轮啮合副"), [this] { createDefaultEntity(QStringLiteral("couplings"), QStringLiteral("Gear")); });
            addBtn(g, QStringLiteral("齿轮齿条副"), "Motion/coupling_gearRack.svg", 0, 1, true,
                   QStringLiteral("创建按节圆半径耦合旋转副转角与移动副行程的齿轮齿条副"), [this] { createDefaultEntity(QStringLiteral("couplings"), QStringLiteral("GearRack")); });
            addBtn(g, QStringLiteral("线缆副"),     "Motion/coupling_cable.svg",    0, 2, true,
                   QStringLiteral("创建按比例耦合两个移动副或滑轮运动量的线缆传动约束"), [this] { createDefaultEntity(QStringLiteral("couplings"), QStringLiteral("Cable")); });
            addPlannedBtn(g, QStringLiteral("凸轮副"), "Motion/coupling_cam.svg",   0, 3, true);
            g->updateLayout();
        }

        // 5) 驱动页
        ribbonHost->createRibbonPage(QStringLiteral("驱动"));
        if (auto* g = ribbonHost->addGroup(QStringLiteral("驱动"), QStringLiteral("运动副驱动")))
        {
            addBtn(g, QStringLiteral("位置驱动"),    "Motion/drive.png",              0, 0, true,
                   QStringLiteral("在运动副上施加随时间变化的位置或转角运动规律激励"), [this] { createDefaultEntity(QStringLiteral("drives"), QStringLiteral("Position")); });
            addBtn(g, QStringLiteral("速度驱动"),    "Motion/sensor_velocity.png",    0, 1, true,
                   QStringLiteral("在运动副上施加恒定或随时间变化的线速度/角速度驱动激励"), [this] { createDefaultEntity(QStringLiteral("drives"), QStringLiteral("Velocity")); });
            addBtn(g, QStringLiteral("力/力矩驱动"), "Motion/load_vector_torque.svg", 0, 2, true,
                   QStringLiteral("在运动副自由度方向施加主动驱动力或驱动力矩，支持功率与空载转速限制"), [this] { createDefaultEntity(QStringLiteral("drives"), QStringLiteral("Torque")); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("驱动"), QStringLiteral("运动体驱动")))
        {
            addBtn(g, QStringLiteral("平移位移"),     "Motion/joint_prismatic.svg", 0, 0, false,
                   QStringLiteral("对运动体沿指定空间方向直接施加平动位移激励"), [this] { createDefaultEntity(QStringLiteral("bodyDrives"), QStringLiteral("LinearPosition")); });
            addBtn(g, QStringLiteral("线速度"),       "Motion/direction.png",       1, 0, false,
                   QStringLiteral("对运动体沿指定空间方向直接施加平动线速度激励"), [this] { createDefaultEntity(QStringLiteral("bodyDrives"), QStringLiteral("LinearSpeed")); });
            addBtn(g, QStringLiteral("转角"),         "Motion/joint_revolute.svg",  0, 1, false,
                   QStringLiteral("对运动体绕指定空间轴线直接施加旋转角度激励"), [this] { createDefaultEntity(QStringLiteral("bodyDrives"), QStringLiteral("RotationAngle")); });
            addBtn(g, QStringLiteral("角速度"),       "Motion/rotaryJoint.png",     1, 1, false,
                   QStringLiteral("对运动体绕指定空间轴线直接施加旋转角速度激励"), [this] { createDefaultEntity(QStringLiteral("bodyDrives"), QStringLiteral("RotationSpeed")); });
            addBtn(g, QStringLiteral("六自由度位姿"), "Motion/parallel.png",        0, 2, true,
                   QStringLiteral("对运动体施加空间三平动与三转动 XYZ+ABC 复合轨迹位姿驱动"), [this] { createDefaultEntity(QStringLiteral("bodyDrives"), QStringLiteral("Pose")); });
            g->updateLayout();
        }

        // 6) 连接与力元页
        ribbonHost->createRibbonPage(QStringLiteral("连接与力元"));
        if (auto* g = ribbonHost->addGroup(QStringLiteral("连接与力元"), QStringLiteral("柔性连接")))
        {
            addBtn(g, QStringLiteral("体点弹簧"), "Motion/conn_spring_point.svg",   0, 0, false,
                   QStringLiteral("在两构件作用点之间创建线性或非线性查表弹簧阻尼器"), [this] { createDefaultEntity(QStringLiteral("springs"), QStringLiteral("BodyPoint")); });
            addBtn(g, QStringLiteral("拉压弹簧"), "Motion/conn_spring_axial.svg",   1, 0, false,
                   QStringLiteral("沿两连接点连线方向创建轴向拉压弹簧阻尼力元"), [this] { createDefaultEntity(QStringLiteral("springs"), QStringLiteral("Translational")); });
            addBtn(g, QStringLiteral("扭转弹簧"), "Motion/conn_spring_torsion.svg", 0, 1, false,
                   QStringLiteral("绕指定旋转轴线创建角刚度与角阻尼扭转弹簧力元"), [this] { createDefaultEntity(QStringLiteral("springs"), QStringLiteral("Torsional")); });
            addBtn(g, QStringLiteral("衬套"),     "Motion/conn_bushing.svg",        1, 1, false,
                   QStringLiteral("在两构件连接点间创建六自由度各向异性刚度与阻尼橡胶衬套"), [this] { createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("Bushing")); });
            addBtn(g, QStringLiteral("止挡"),     "Motion/conn_soft_stop.svg",      0, 2, false,
                   QStringLiteral("在运动副行程上下限施加单边非线性接触刚度与阻尼缓冲止挡"), [this] { createDefaultEntity(QStringLiteral("softStops")); });
            addBtn(g, QStringLiteral("只拉绳索"), "Motion/conn_tension_cable.svg",  1, 2, false,
                   QStringLiteral("创建受拉承载、松弛零刚度并支持中间滑轮导向的柔性绳索力元"), [this] { createDefaultEntity(QStringLiteral("tensionCables")); });
            addPlannedBtn(g, QStringLiteral("无质量梁"), "Motion/conn_beam.svg",    0, 3, false);
            addPlannedBtn(g, QStringLiteral("滚动轴承"), "Motion/conn_bearing.svg", 1, 3, false);
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("连接与力元"), QStringLiteral("加载力")))
        {
            addBtn(g, QStringLiteral("矢量力"),   "Motion/load_vector_force.svg",  0, 0, false,
                   QStringLiteral("在作用点施加三分量空间矢量力，支持随体或全局坐标系与时间表达式"), [this] { createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("Force")); });
            addBtn(g, QStringLiteral("矢量力矩"), "Motion/load_vector_torque.svg", 1, 0, false,
                   QStringLiteral("对构件施加三分量空间矢量力矩，支持作用体与反作用基本体配对"), [this] { createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("Torque")); });
            addBtn(g, QStringLiteral("三点力"),   "Motion/load_tri_force.svg",     0, 1, false,
                   QStringLiteral("以三个空间参考点动态张成的局部正交坐标系定义三分量空间集中力"), [this] { createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("TriForce")); });
            addBtn(g, QStringLiteral("三点力矩"), "Motion/load_tri_torque.svg",    1, 1, false,
                   QStringLiteral("以三个空间参考点动态张成的局部正交坐标系定义三分量空间力矩"), [this] { createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("TriTorque")); });
            addBtn(g, QStringLiteral("标量力"),   "Motion/load_scalar_force.svg",  0, 2, false,
                   QStringLiteral("沿两构件作用点实时连线方向或指定方向施加单向/双向标量集中力"), [this] { createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("ScalarForce")); });
            addBtn(g, QStringLiteral("标量力矩"), "Motion/load_scalar_torque.svg", 1, 2, false,
                   QStringLiteral("绕指定空间轴线施加幅值由函数或速度律决定的标量转矩"), [this] { createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("ScalarTorque")); });
            addBtn(g, QStringLiteral("接触力"),   "Motion/load_contact.svg",       0, 3, true,
                   QStringLiteral("定义两三维几何构件间的非线性赫兹碰撞接触与动静摩擦模型"), [this] { createDefaultEntity(QStringLiteral("contacts")); });
            addBtn(g, QStringLiteral("批量接触"), "Motion/load_contact_batch.svg", 0, 4, true,
                   QStringLiteral("按空间间隙阈值自动扫描装配近邻零件并批量创建三维接触对"), [this] { openContactBatchPanel(); });
            addPlannedBtn(g, QStringLiteral("电磁力"),   "Motion/load_electromagnetic.svg", 0, 5, false);
            addPlannedBtn(g, QStringLiteral("通用力场"), "Motion/load_field.svg",           1, 5, false);
            g->updateLayout();
        }

        // 7) 传感与控制页
        ribbonHost->createRibbonPage(QStringLiteral("传感与控制"));
        if (auto* g = ribbonHost->addGroup(QStringLiteral("传感与控制"), QStringLiteral("传感器")))
        {
            addBtn(g, QStringLiteral("体位移"),   "Motion/sensor_displacement.png",  0, 0, false,
                   QStringLiteral("创建监测运动体相对参考体位移或空间坐标分量的位移传感器"), [this] { createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("BodyDisplacement")); });
            addBtn(g, QStringLiteral("体速度"),   "Motion/sensor_velocity.png",      1, 0, false,
                   QStringLiteral("创建监测运动体线速度或角速度分量的速度传感器"), [this] { createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("BodyVelocity")); });
            addBtn(g, QStringLiteral("体加速度"), "Motion/sensor_acceleration.png",  0, 1, false,
                   QStringLiteral("创建监测运动体测点线加速度或角加速度的加速度传感器"), [this] { createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("BodyAcceleration")); });
            addBtn(g, QStringLiteral("关节反力"), "Motion/sensor_jointReaction.png", 1, 1, false,
                   QStringLiteral("创建实时采集运动副约束反力或反力矩的载荷传感器"), [this] { createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("JointReaction")); });
            addBtn(g, QStringLiteral("驱动输出"), "Motion/sensor_driveActuation.png",0, 2, false,
                   QStringLiteral("创建实时采集运动副驱动器输出力、力矩或功率的执行器传感器"), [this] { createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("DriveActuation")); });
            addBtn(g, QStringLiteral("距离"),     "Motion/sensor_distance.png",      1, 2, false,
                   QStringLiteral("创建实时测量两构件测点间空间欧氏距离的测距传感器"), [this] { createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("Distance")); });
            addBtn(g, QStringLiteral("角度"),     "Motion/sensor_angle.png",         0, 3, false,
                   QStringLiteral("创建测量构件间相对转角或空间轴线夹角的角度传感器"), [this] { createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("Angle")); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("传感与控制"), QStringLiteral("控制器与联合接口")))
        {
            addBtn(g, QStringLiteral("PID 控制器"),   "Motion/controlCalculation.png",  0, 0, true,
                   QStringLiteral("创建关联反馈传感器、目标指令与执行器的闭环 PID 控制器，含抗积分饱和与限幅"), [this] { createDefaultEntity(QStringLiteral("controllers")); });
            addBtn(g, QStringLiteral("控制输入"),     "Motion/controlInput.png",        0, 1, true,
                   QStringLiteral("创建可作为控制器给定信号或外部联合仿真输入端口的控制指令源"), [this] { createDefaultEntity(QStringLiteral("controlInputs")); });
            addBtn(g, QStringLiteral("联合仿真导出"), "Motion/mech_electro_export.png", 0, 2, true,
                   QStringLiteral("配置输入输出控制端口并导出 FMI 2.0 / Simulink S-Function 联合仿真包"), [this] { openCoSimExportPanel(-1); });
            g->updateLayout();
        }

        // 8) 机电液多物理场页（完整专属 SVG 图标 + 一维模型参数 + 回路检查）
        ribbonHost->createRibbonPage(QStringLiteral("机电液"));
        if (auto* g = ribbonHost->addGroup(QStringLiteral("机电液"), QStringLiteral("液压执行与动力")))
        {
            addBtn(g, QStringLiteral("油液属性"), "Motion/mp_hyd_fluid.svg",           0, 0, false,
                   QStringLiteral("配置全局液压油液密度、体积弹性模量、运动粘度与含气率参数"), [this] { openHydraulicFluidPanel(); });
            addBtn(g, QStringLiteral("液压缸"),   "Motion/mp_hyd_cylinder.svg",        1, 0, false,
                   QStringLiteral("创建耦合多体两铰点空间运动与两腔压力动态建压的双作用/单作用液压缸"), [this] { createDefaultEntity(QStringLiteral("hydraulicCylinders")); });
            addBtn(g, QStringLiteral("液压马达"), "Motion/mp_hyd_motor.svg",           0, 1, false,
                   QStringLiteral("创建耦合运动副旋转运动与进回油口流量压差的双向定量/变量液压马达"), [this] { createDefaultEntity(QStringLiteral("hydraulicMotors")); });
            addBtn(g, QStringLiteral("液压泵"),   "Motion/mp_hyd_pump.svg",            1, 1, false,
                   QStringLiteral("创建按转速与排量向液压回路供油的定量或变量液压泵"), [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("Pump")); });
            addBtn(g, QStringLiteral("流量源"),   "Motion/mp_hyd_flow_source.svg",     0, 2, false,
                   QStringLiteral("创建向指定液压容腔节点注入理想体积流量的流量激励源"), [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("FlowSource")); });
            addBtn(g, QStringLiteral("油箱"),     "Motion/mp_hyd_tank.svg",            1, 2, false,
                   QStringLiteral("创建恒压回油参考油箱节点"), [this] { createDefaultEntity(QStringLiteral("hydraulicNodes"), QStringLiteral("Tank")); });
            addBtn(g, QStringLiteral("压力源"),   "Motion/mp_hyd_pressure_source.svg", 0, 3, false,
                   QStringLiteral("创建给定恒压或时变压力边界条件的液压压力源节点"), [this] { createDefaultEntity(QStringLiteral("hydraulicNodes"), QStringLiteral("PressureSource")); });
            addBtn(g, QStringLiteral("液压容腔"), "Motion/mp_hyd_chamber.svg",         1, 3, false,
                   QStringLiteral("创建具有油液压缩容积效应的集中参数液压连接节点"), [this] { createDefaultEntity(QStringLiteral("hydraulicNodes"), QStringLiteral("Chamber")); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("机电液"), QStringLiteral("控制阀与管路附件")))
        {
            addBtn(g, QStringLiteral("换向阀"),   "Motion/mp_valve_directional.svg", 0, 0, false,
                   QStringLiteral("创建受电控指令驱动的三位四通/二位四通比例方向控制阀"), [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("DirectionalValve")); });
            addBtn(g, QStringLiteral("伺服阀"),   "Motion/mp_valve_servo.svg",       1, 0, false,
                   QStringLiteral("创建考虑阀芯频响动态特性与零位遮盖的高响应电液伺服阀"), [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("ServoValve")); });
            addBtn(g, QStringLiteral("溢流阀"),   "Motion/mp_valve_relief.svg",      0, 1, false,
                   QStringLiteral("创建限定系统最高安全压力并过载卸荷溢流的压力溢流阀"), [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("ReliefValve")); });
            addBtn(g, QStringLiteral("减压阀"),   "Motion/mp_valve_reducing.svg",    1, 1, false,
                   QStringLiteral("创建维持出口支路压力恒定低于主油路压力的定值减压阀"), [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("PressureReducingValve")); });
            addBtn(g, QStringLiteral("顺序阀"),   "Motion/mp_valve_sequence.svg",    0, 2, false,
                   QStringLiteral("创建达到设定开启压力后自动导通下游执行支路的顺序动作阀"), [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("SequenceValve")); });
            addBtn(g, QStringLiteral("单向阀"),   "Motion/mp_valve_check.svg",       1, 2, false,
                   QStringLiteral("创建仅允许油液正向开启流通、反向截止锁紧的单向止回阀"), [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("CheckValve")); });
            addBtn(g, QStringLiteral("节流阀"),   "Motion/mp_valve_throttle.svg",    0, 3, false,
                   QStringLiteral("创建基于薄壁小孔压差流量方程调节支路流速的节流阻尼孔元件"), [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("ThrottleValve")); });
            addBtn(g, QStringLiteral("蓄能器"),   "Motion/mp_hyd_accumulator.svg",   1, 3, false,
                   QStringLiteral("创建基于绝热/等温多变气体状态方程吸收脉动与储能的气囊式蓄能器"), [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("Accumulator")); });
            addBtn(g, QStringLiteral("管路"),     "Motion/mp_hyd_pipe.svg",          0, 4, false,
                   QStringLiteral("创建考虑沿程摩阻压损与局部集中容积效应的液压连接管路"), [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("Pipe")); });
            addBtn(g, QStringLiteral("过滤器"),   "Motion/mp_hyd_filter.svg",        1, 4, false,
                   QStringLiteral("创建具有线性或二次压降特性的液压油路过滤器元件"), [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("Filter")); });
            addBtn(g, QStringLiteral("端口连接"), "Motion/mp_port_connection.svg",   0, 5, true,
                   QStringLiteral("连接两个液压节点或油路端口的拓扑导通支路"), [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("PortConnection")); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("机电液"), QStringLiteral("电气与一维回路集成")))
        {
            addBtn(g, QStringLiteral("伺服电机"),     "Motion/mp_elec_motor.svg",       0, 0, false,
                   QStringLiteral("创建考虑电枢电阻电感、反电动势与电磁转矩耦合的永磁伺服电机"), [this] { createDefaultEntity(QStringLiteral("electricMotors")); });
            addBtn(g, QStringLiteral("直流电源"),     "Motion/mp_power_supply.svg",     1, 0, false,
                   QStringLiteral("创建支持母线电容稳压与制动电阻回馈卸荷的直流供电母线"), [this] { createDefaultEntity(QStringLiteral("powerSupplies")); });
            addBtn(g, QStringLiteral("伺服逆变器"),   "Motion/mp_inverter.svg",         0, 1, false,
                   QStringLiteral("创建接收控制器调制指令并驱动伺服电机的功率逆变驱动器"), [this] { createDefaultEntity(QStringLiteral("inverters")); });
            addBtn(g, QStringLiteral("电液 EHA"),     "Motion/mp_eha_actuator.svg",     1, 1, false,
                   QStringLiteral("创建集成伺服电机、双向泵与对称油缸的一体化电液作动器 EHA"), [this] { createDefaultEntity(QStringLiteral("ehaActuators")); });
            addBtn(g, QStringLiteral("机电 EMA"),     "Motion/mp_ema_actuator.svg",     0, 2, false,
                   QStringLiteral("创建集成伺服电机、减速器与滚珠丝杠的一体化机电作动器 EMA"), [this] { createDefaultEntity(QStringLiteral("emaActuators")); });
            addBtn(g, QStringLiteral("一维模型参数"), "Motion/mech_electro_import.png", 1, 2, false,
                   QStringLiteral("解析外部 .fmu / .xml / .json / .h 参数卡并与三维机电液实体双向同步"), [this] { openElectroImportPanel(-1); });
            addBtn(g, QStringLiteral("联合仿真导出"), "Motion/mech_electro_export.png", 0, 3, false,
                   QStringLiteral("导出多物理场系统 FMI 2.0 与 Simulink S-Function 联合仿真包"), [this] { openCoSimExportPanel(-1); });
            addBtn(g, QStringLiteral("回路检查"),     "Motion/mp_circuit_check.svg",    1, 3, false,
                   QStringLiteral("检查多体约束自由度与机电液端口连接拓扑完整性"), [this] { showDiagnosticsDialog(-1); });
            addBtn(g, QStringLiteral("回路原理图"),   "Motion/mp_schematic.svg",        0, 4, true,
                   QStringLiteral("打开二维交互式机电液回路原理图编辑器并与三维模型双向联动"), [this] { openMultiphysicsSchematicDialog(); });
            g->updateLayout();
        }

        // 9) 求解页
        ribbonHost->createRibbonPage(QStringLiteral("求解"));
        if (auto* g = ribbonHost->addGroup(QStringLiteral("求解"), QStringLiteral("求解执行与工况")))
        {
            addBtn(g, QStringLiteral("新建求解方案"), "BrowserTree/motion_solveParentItem.png", 0, 0, true,
                   QStringLiteral("新建仿真求解方案并配置仿真时长、积分器、容差与分析类型"), [this] { createDefaultEntity(QStringLiteral("scenarios")); });
            addBtn(g, QStringLiteral("工况库"),       "Motion/post_multi_compare.svg",          0, 1, true,
                   QStringLiteral("管理多套仿真工况方案，执行批量排队求解与跨工况响应对比"), [this] { openBatchScenarioPanel(); });
            addBtn(g, QStringLiteral("立即求解"),     "Motion/solve.png",                       0, 2, true,
                   QStringLiteral("对当前激活求解方案立即启动多体与多物理场耦合求解"), [this] {
                QString err;
                if (!runSolveScenario(m_activeScenarioId, &err))
                    MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("求解提示"), err);
                else
                    openAnimationAndContourPanel(false);
            });
            addBtn(g, QStringLiteral("停止求解"), "BrowserTree/shanchu.png", 0, 3, true,
                   QStringLiteral("请求中止当前正在后台运行的仿真求解任务"), [this] { m_stopRequested.store(true); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("求解"), QStringLiteral("分析模式与诊断")))
        {
            addBtn(g, QStringLiteral("运动学分析"), "Motion/solve_kinematic.svg", 0, 0, true,
                   QStringLiteral("按纯几何约束与驱动规律执行运动学位置/速度/加速度及逆动力学反力求解"), [this] {
                QString err;
                if (!runKinematicScenario(1.0, 0.01, &err))
                    MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("运动学分析"), err);
                else
                    openAnimationAndContourPanel(false);
            });
            addBtn(g, QStringLiteral("准静态分析"), "Motion/solve.png", 0, 1, true,
                   QStringLiteral("忽略惯性力项，按时间步序列逐步求解机构静力平衡构型"), [this] {
                QString err;
                if (!runQuasiStaticScenario(1.0, 0.05, &err))
                    MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("准静态分析"), err);
                else
                    openAnimationAndContourPanel(false);
            });
            addBtn(g, QStringLiteral("全模型检查"), "Motion/mp_circuit_check.svg", 0, 2, true,
                   QStringLiteral("执行全模型雅可比秩、真实自由度、冗余约束与初始装配残差诊断"), [this] {
                showDiagnosticsDialog(m_activeScenarioId);
            });
            addBtn(g, QStringLiteral("模板向导"),   "Motion/aircraftReport.png",   0, 3, true,
                   QStringLiteral("打开标准参数化连杆、齿轮传动与电液回路模板及多体模型库面板"), [this] {
                openTemplateLibraryPanel(0);
            });
            addBtn(g, QStringLiteral("线性化"),     "Motion/solve_frf.svg",        0, 4, false,
                   QStringLiteral("在静平衡或指定工作点提取系统线性化状态空间矩阵与复特征模态"), [this] {
                openLinearizationAndFrfPanel(true);
            });
            addBtn(g, QStringLiteral("频率响应"),   "Motion/post_fft_spectrum.svg",1, 4, false,
                   QStringLiteral("基于工作点线性化模型计算多输入多输出频响特性曲线与极点分布"), [this] {
                openLinearizationAndFrfPanel(false);
            });
            g->updateLayout();
        }

        // 10) 运动结果页
        ribbonHost->createRibbonPage(QStringLiteral("运动结果"));
        if (auto* g = ribbonHost->addGroup(QStringLiteral("运动结果"), QStringLiteral("动画云图与曲线")))
        {
            addBtn(g, QStringLiteral("动画与柔性云图"), "post/animation.png",                    0, 0, true,
                   QStringLiteral("打开三维运动回放时间轴、播放倍速、柔性变形云图与轨迹追踪面板"), [this] { openAnimationAndContourPanel(false); });
            addBtn(g, QStringLiteral("动应力云图"),     "post/svg/moxingyanse.svg",              0, 1, true,
                   QStringLiteral("打开柔性体动态 Mises 等效应力/应变三维云图与全程极值帧定位面板"), [this] { openAnimationAndContourPanel(true); });
            addBtn(g, QStringLiteral("导出动画"),       "Motion/export_video.svg",               0, 2, true,
                   QStringLiteral("将三维运动与动态云图渲染导出为 MP4、GIF、AVI 视频或 PNG 序列帧"), [this] { openVideoExportDialog(); });
            addBtn(g, QStringLiteral("结果曲线"),       "BrowserTree/motion_curveChildItem.png", 0, 3, true,
                   QStringLiteral("显示科学绘图停靠窗并打开时间历程响应曲线配置面板"), [this] {
                showCurvePlotDock(false);
                openCurveConfigPanel(m_activeScenarioId);
            });
            addBtn(g, QStringLiteral("频谱分析"),       "Motion/post_fft_spectrum.svg",          0, 4, true,
                   QStringLiteral("将当前结果曲线切换至频域执行加窗 FFT 频谱与主频峰值诊断"), [this] {
                showCurvePlotDock(true);
                openCurveConfigPanel(m_activeScenarioId);
            });
            addBtn(g, QStringLiteral("多工况对比"),     "Motion/post_multi_compare.svg",         0, 5, true,
                   QStringLiteral("将多个已求解工况方案的同一物理通道叠加到同一绘图窗对比"), [this] { openBatchScenarioPanel(); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("运动结果"), QStringLiteral("载荷接口与报告")))
        {
            addBtn(g, QStringLiteral("载荷与工况导出"), "Motion/fea_mxsim.svg",           0, 0, true,
                   QStringLiteral("提取运动副动态反力与惯性场并导出结构有限元静力或瞬态载荷卡片"), [this] { openLoadExportPanel(-1); });
            addBtn(g, QStringLiteral("Excel 接口"),     "Motion/io_excel_csv.svg",        0, 1, false,
                   QStringLiteral("将当前绘图窗中的响应曲线导出为 Excel 兼容的 UTF-8 BOM CSV 表格"), [this] {
                showCurvePlotDock(false);
                if (m_plotWidget && m_plotWidget->availableChannelCount() > 0)
                {
                    const QString path = QFileDialog::getSaveFileName(
                        m_host.mainWindow, QStringLiteral("导出 Excel / CSV 响应曲线数据"),
                        QStringLiteral("motion_curves.csv"), QStringLiteral("UTF-8 BOM CSV (*.csv)"));
                    if (!path.isEmpty())
                        m_plotWidget->exportCurrentCsv(path);
                }
                else
                {
                    openCurveConfigPanel(m_activeScenarioId);
                }
            });
            addBtn(g, QStringLiteral("MATLAB 接口"),    "Motion/mech_electro_export.png", 1, 1, false,
                   QStringLiteral("打开联合仿真与 MATLAB 脚本及数据交换接口面板"), [this] { openCoSimExportPanel(-1); });
            addBtn(g, QStringLiteral("干涉与间隙检查"), "Mesh/check.png",                 0, 2, true,
                   QStringLiteral("沿全仿真行程扫描两组运动构件间的动态最小间隙与干涉穿透体积"), [this] { openClearanceAnalysisPanel(); });
            addBtn(g, QStringLiteral("导出高清视图"),   "post/kuaisujieping.png",         0, 3, true,
                   QStringLiteral("将当前三维视口画面导出为高清 PNG、JPG、BMP 或 PDF 图像"), [this] {
                MxMotionExt::MotionMediaExporter::exportViewportImageInteractive(
                    m_host.mainWindow, QStringLiteral("motion_viewport"));
            });
            addBtn(g, QStringLiteral("分析报告"),       "homepage/baocun3x.png",          0, 4, true,
                   QStringLiteral("打开后处理图文分析报告生成器并导出 HTML 或 PDF 仿真报告"), [this] { openReportBuilderDialog(); });
            g->updateLayout();
        }

        // 11) 传动页（参数化齿轮副、齿轮齿条与行星齿轮箱传动模板）
        ribbonHost->createRibbonPage(QStringLiteral("传动"));
        if (auto* g = ribbonHost->addGroup(QStringLiteral("传动"), QStringLiteral("齿轮传动向导")))
        {
            addBtn(g, QStringLiteral("齿轮传动模板"), "Motion/coupling_gear.svg",     0, 0, true,
                   QStringLiteral("打开平行轴外啮合齿轮副参数化建模模板"), [this] { openTemplateLibraryPanel(2); });
            addBtn(g, QStringLiteral("齿轮齿条模板"), "Motion/coupling_gearRack.svg", 0, 1, true,
                   QStringLiteral("打开齿轮齿条直线转换传动参数化建模模板"), [this] { openTemplateLibraryPanel(3); });
            addBtn(g, QStringLiteral("行星轮系模板"), "Motion/GearPair.png",          0, 2, true,
                   QStringLiteral("打开精密行星齿轮减速器总成参数化标杆模板"), [this] { openTemplateLibraryPanel(4); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("传动"), QStringLiteral("带链与轴承")))
        {
            addPlannedBtn(g, QStringLiteral("同步带传动"), "Motion/coupling_cable.svg", 0, 0, true);
            addPlannedBtn(g, QStringLiteral("滚子链传动"), "Motion/concurrent.png",     0, 1, true);
            addPlannedBtn(g, QStringLiteral("轴承刚度库"), "Motion/axletree.png",       0, 2, true);
            g->updateLayout();
        }

        // 12) 振动耐久页（系统复模态、多点频响 Bode/S 平面与外部试验 CSV 关联对比）
        ribbonHost->createRibbonPage(QStringLiteral("振动耐久"));
        if (auto* g = ribbonHost->addGroup(QStringLiteral("振动耐久"), QStringLiteral("系统模态与频响")))
        {
            addBtn(g, QStringLiteral("系统模态"),     "Motion/solve_frf.svg",         0, 0, true,
                   QStringLiteral("计算工作点系统固有频率、模态阻尼比及各构件模态能量分布"), [this] { openLinearizationAndFrfPanel(true); });
            addBtn(g, QStringLiteral("频响与传递率"), "Motion/post_fft_spectrum.svg", 0, 1, true,
                   QStringLiteral("计算激励输入到响应输出的幅频/相频响应曲线与共振峰指标"), [this] { openLinearizationAndFrfPanel(false); });
            addBtn(g, QStringLiteral("试验数据关联"), "Motion/io_excel_csv.svg",      0, 2, true,
                   QStringLiteral("导入外部台架试验 CSV 曲线，与仿真响应对齐计算 RMSE、峰值误差与相关系数"), [this] {
                showCurvePlotDock(false);
                openCurveConfigPanel(m_activeScenarioId);
            });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("振动耐久"), QStringLiteral("动应力与耐久")))
        {
            addBtn(g, QStringLiteral("虚拟应变片"),       "Motion/mnf.png", 0, 0, true,
                   QStringLiteral("在柔性体峰值热点或指定网格节点布置虚拟应变片提取动应力/应变时程"), [this] {
                showCurvePlotDock(false);
                openCurveConfigPanel(m_activeScenarioId);
            });
            addPlannedBtn(g, QStringLiteral("S-N 疲劳寿命"), "post/svg/moxingyanse.svg", 0, 1, true);
            g->updateLayout();
        }

        // 13) 设计分析页（设计变量、目标约束、DOE 试验设计、灵敏度龙卷风图、设计优化）
        ribbonHost->createRibbonPage(QStringLiteral("设计分析"));
        if (auto* g = ribbonHost->addGroup(QStringLiteral("设计分析"), QStringLiteral("参数化试验与优化")))
        {
            addBtn(g, QStringLiteral("设计变量"),     "Motion/custom.png",              0, 0, true,
                   QStringLiteral("定义并自动提取参与试验设计与自动寻优的模型几何、刚度阻尼或控制参数"), [this] { openOptimizationPanel(0); });
            addBtn(g, QStringLiteral("目标与约束"),   "Motion/controlCalculation.png",  0, 1, true,
                   QStringLiteral("配置主优化目标及空间最小传动角、轨迹拟合、作动余量与减振频带约束"), [this] { openOptimizationPanel(1); });
            addBtn(g, QStringLiteral("试验设计"),     "Motion/post_multi_compare.svg",  0, 2, true,
                   QStringLiteral("采用拉丁超立方 LHS 或正交表 OA 批量采样评估设计空间响应矩阵"), [this] { openOptimizationPanel(2); });
            addBtn(g, QStringLiteral("灵敏度分析"),   "BrowserTree/motion_chartChildItem.png", 0, 3, true,
                   QStringLiteral("对设计变量执行差分摄动扫描并生成归一化贡献率龙卷风图"), [this] { openOptimizationPanel(3); });
            addBtn(g, QStringLiteral("设计优化"),     "Motion/solve.png",               0, 4, true,
                   QStringLiteral("启动多目标非线性自动寻优求解并支持最优设计参数一键写回与回滚"), [this] { openOptimizationPanel(4); });
            g->updateLayout();
        }

        // 14) 自动化页（脚本控制台、全局参数表、批量求解、小迈 AI 智能助手）
        ribbonHost->createRibbonPage(QStringLiteral("自动化"));
        if (auto* g = ribbonHost->addGroup(QStringLiteral("自动化"), QStringLiteral("参数化与批处理")))
        {
            addBtn(g, QStringLiteral("参数表"),       "Motion/custom.png",               0, 0, true,
                   QStringLiteral("管理全局公式化参数变量并原位直编多体模型实体数值参数"), [this] { openScriptAutomationPanel(0); });
            addBtn(g, QStringLiteral("脚本控制台"),   "post/svg/log.svg",                0, 1, true,
                   QStringLiteral("运行、录制与导出 Python 参数化建模与批量求解自动化命令流脚本"), [this] { openScriptAutomationPanel(1); });
            addBtn(g, QStringLiteral("批量求解"),     "Motion/post_multi_compare.svg",   0, 2, true,
                   QStringLiteral("打开多工况方案管理与批量排队求解对比面板"), [this] { openBatchScenarioPanel(); });
            addBtn(g, QStringLiteral("JSON 模板库"),  "Motion/mech_electro_export.png",  0, 3, true,
                   QStringLiteral("导出标准 .motion.json 模型模板与字段 Schema 说明文件"), [this] { MxMotionExt::exportMotionJsonTemplatesInteractive(m_host.mainWindow); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("自动化"), QStringLiteral("小迈工程智能体")))
        {
            addBtn(g, QStringLiteral("小迈助手"),   "Motion/XiaoMai/xiaomai_avatar.png", 0, 0, true,
                   QStringLiteral("呼出或收起小迈工程智能体辅助建模与诊断面板，快捷键 F2"), [hostMainWin] {
                if (hostMainWin && hostMainWin->xiaoMaiWorkbench())
                    hostMainWin->xiaoMaiWorkbench()->toggleVisibility();
            });
            addBtn(g, QStringLiteral("模型配置"),    "菜单栏设置.svg",                   0, 1, true,
                   QStringLiteral("配置小迈工程智能体的云端、本地或内网大模型接口与连接参数"), [hostMainWin] {
                if (hostMainWin && hostMainWin->xiaoMaiWorkbench())
                    hostMainWin->xiaoMaiWorkbench()->openConfigDialog();
            });
            g->updateLayout();
        }

        // 15) 行业规划页签（由右上角 ViewButton “隐藏禁用规划功能” 一键动态显隐）
        auto registerIndustryPlannedPage = [&](const QString& pageName,
                                               const QString& grpTitle,
                                               const QVector<QPair<QString, const char*>>& items) {
            ribbonHost->createRibbonPage(pageName);
            if (hostMainWin)
                hostMainWin->registerPlannedRibbonPage(pageName);
            if (auto* g = ribbonHost->addGroup(pageName, grpTitle))
            {
                for (int i = 0; i < items.size(); ++i)
                    addPlannedBtn(g, items[i].first, items[i].second, 0, i, true);
                g->updateLayout();
            }
        };
        registerIndustryPlannedPage(QStringLiteral("航空"), QStringLiteral("航空机构"), {
            {QStringLiteral("起落架收放"), "Motion/undercart.png"},
            {QStringLiteral("舵面作动器"), "Motion/mp_eha_actuator.svg"},
            {QStringLiteral("航空载荷谱"), "Motion/aircraftReport.png"}
        });
        registerIndustryPlannedPage(QStringLiteral("车辆"), QStringLiteral("车辆动力学"), {
            {QStringLiteral("悬架 K&C"),   "Motion/suspension.png"},
            {QStringLiteral("轮胎模型"),   "Motion/tyre.png"},
            {QStringLiteral("路面谱激励"), "Motion/pavement.png"}
        });
        registerIndustryPlannedPage(QStringLiteral("机器人"), QStringLiteral("机器人机构"), {
            {QStringLiteral("串联机械臂"), "Motion/mp_ema_actuator.svg"},
            {QStringLiteral("逆运动学轨迹"), "Motion/solve_kinematic.svg"}
        });
    }

    bool MxMotionWorkbench::computeAssignedPartsMassProps(const std::vector<uint32_t>& nodeIds,
                                                          double& outMassKg,
                                                          QVector3D& outComMm,
                                                          std::array<double, 6>& outInertiaKgMm2,
                                                          double overrideDensityKgMm3) const
    {
        if (!m_host.assemblyDoc || nodeIds.empty())
            return false;
        QVector<int> partIds;
        partIds.reserve(static_cast<int>(nodeIds.size()));
        for (uint32_t nid : nodeIds)
        {
            if (nid != 0)
                partIds.push_back(static_cast<int>(nid));
        }
        MotionOcc::Vector3d comVec{0.0, 0.0, 0.0};
        if (!MxMotionCore::MxNextMotionBridge::evaluateAssignedPartsMassInertia(
                *m_host.assemblyDoc, partIds, overrideDensityKgMm3, outMassKg, comVec, outInertiaKgMm2))
        {
            return false;
        }
        outComMm = QVector3D(static_cast<float>(comVec[0]),
                             static_cast<float>(comVec[1]),
                             static_cast<float>(comVec[2]));
        return true;
    }

    void MxMotionWorkbench::openMaterialManagerFromWorkbench(uint32_t focusMaterialId)
    {
        if (auto* mw = qobject_cast<MxUi::MxMainWindow*>(m_host.mainWindow))
            mw->openMaterialManagerPanel(focusMaterialId);
    }

    void MxMotionWorkbench::syncMaterialsFromAssemblyAndPropagate()
    {
        if (!m_host.assemblyDoc)
            return;

        QJsonObject md = m_motionDoc.root.value(QStringLiteral("motionData")).toObject();
        QJsonArray matArr;
        for (const auto& mat : m_host.assemblyDoc->materials())
        {
            matArr.append(QJsonObject{
                {QStringLiteral("id"),              static_cast<int>(mat.materialId)},
                {QStringLiteral("name"),            mat.name},
                {QStringLiteral("category"),        mat.category},
                {QStringLiteral("description"),     mat.description},
                {QStringLiteral("density"),         mat.densityKgPerMm3},
                {QStringLiteral("youngModulus"),    mat.youngModulusMPa},
                {QStringLiteral("poissonRatio"),    mat.poissonRatio},
                {QStringLiteral("yieldStrength"),   mat.yieldStrengthMPa},
                {QStringLiteral("materialDamping"), mat.materialDamping}
            });
        }
        md[QStringLiteral("materials")] = matArr;

        // 同步所有非自定义质量的运动体质量惯量与材料元数据
        QJsonArray bodies = md.value(QStringLiteral("bodies")).toArray();
        for (int bi = 0; bi < bodies.size(); ++bi)
        {
            QJsonObject bo = bodies[bi].toObject();
            const int bid = bo.value(QStringLiteral("id")).toInt(-1);
            const bool customMass = bo.contains(QStringLiteral("useCustomMass"))
                ? bo.value(QStringLiteral("useCustomMass")).toBool(false)
                : bo.value(QStringLiteral("isCustomMassProps")).toBool(false);
            const QVector<int> boundParts = m_motionDoc.bodyPartBindings.value(bid);
            if (!customMass && !boundParts.isEmpty())
            {
                std::vector<uint32_t> nodeIds;
                nodeIds.reserve(static_cast<std::size_t>(boundParts.size()));
                for (int pid : boundParts)
                {
                    if (pid > 0)
                        nodeIds.push_back(static_cast<uint32_t>(pid));
                }
                double massKg = 0.0;
                QVector3D comMm(0, 0, 0);
                std::array<double, 6> iner{};
                if (computeAssignedPartsMassProps(nodeIds, massKg, comMm, iner))
                {
                    bo[QStringLiteral("mass")] = massKg;
                    bo[QStringLiteral("centerOfMass")] = vec3Json(comMm.x(), comMm.y(), comMm.z());
                    QJsonArray ia;
                    for (double v : iner)
                        ia.append(v);
                    bo[QStringLiteral("inertia")] = ia;
                }
                if (const auto* nd = m_host.assemblyDoc->node(nodeIds.front()))
                {
                    bo[QStringLiteral("materialId")]        = static_cast<int>(nd->material.materialId);
                    bo[QStringLiteral("inheritedMaterial")] = nd->material.name;
                    bo[QStringLiteral("densityKgMm3")]      = nd->material.densityKgPerMm3;
                    bo[QStringLiteral("material")]          = QJsonObject{
                        {QStringLiteral("name"),         nd->material.name},
                        {QStringLiteral("density"),      nd->material.densityKgPerMm3},
                        {QStringLiteral("youngModulus"), nd->material.youngModulusMPa},
                        {QStringLiteral("poissonRatio"), nd->material.poissonRatio}
                    };
                }
                bodies[bi] = bo;
            }
        }
        md[QStringLiteral("bodies")] = bodies;

        // 同步绑定了工程材料 ID 的自动柔性体物性参数
        QJsonArray flexArr = md.value(QStringLiteral("autoFlexBodies")).toArray();
        for (int fi = 0; fi < flexArr.size(); ++fi)
        {
            QJsonObject fo = flexArr[fi].toObject();
            const uint32_t refMatId = static_cast<uint32_t>(std::max(0, fo.value(QStringLiteral("materialId")).toInt(0)));
            if (refMatId != 0)
            {
                if (const auto* mat = m_host.assemblyDoc->findMaterialById(refMatId))
                {
                    fo[QStringLiteral("youngModulus")] = mat->youngModulusMPa;
                    fo[QStringLiteral("poissonRatio")] = mat->poissonRatio;
                    fo[QStringLiteral("density")]      = mat->densityKgPerMm3;
                    fo[QStringLiteral("material")]     = QJsonObject{
                        {QStringLiteral("name"),         mat->name},
                        {QStringLiteral("youngModulus"), mat->youngModulusMPa},
                        {QStringLiteral("poissonRatio"), mat->poissonRatio},
                        {QStringLiteral("density"),      mat->densityKgPerMm3}
                    };
                    flexArr[fi] = fo;
                }
            }
        }
        md[QStringLiteral("autoFlexBodies")] = flexArr;
        m_motionDoc.root[QStringLiteral("motionData")] = md;
    }
    int MxMotionWorkbench::createBodyFromPartNode(uint32_t partNodeId, bool openPanel)
    {
        if (!m_host.assemblyDoc)
            return -1;
        std::vector<uint32_t> leafIds;
        std::function<void(uint32_t)> collectLeaves = [&](uint32_t nid) {
            const MxGeo::AssemblyNode* nd = m_host.assemblyDoc->node(nid);
            if (!nd) return;
            if (!nd->isSubAssembly && nd->protoId != 0)
                leafIds.push_back(nid);
            for (uint32_t cid : nd->childIds)
                collectLeaves(cid);
        };
        collectLeaves(partNodeId);
        if (leafIds.empty())
            return createDefaultEntity(QStringLiteral("bodies"), QString(), openPanel);

        MotionOcc::NativeMotionDocument next = m_motionDoc;
        QJsonObject row = buildDefaultEntityObject(QStringLiteral("bodies"), QString());
        if (const MxGeo::AssemblyNode* nd = m_host.assemblyDoc->node(partNodeId))
            row[QStringLiteral("name")] = QStringLiteral("运动体_%1").arg(nd->name);

        double massKg = 1.0;
        QVector3D comMm(0, 0, 0);
        std::array<double, 6> iner{100.0, 100.0, 100.0, 0.0, 0.0, 0.0};
        if (computeAssignedPartsMassProps(leafIds, massKg, comMm, iner))
        {
            row[QStringLiteral("useCustomMass")] = false;
            row[QStringLiteral("mass")] = massKg;
            row[QStringLiteral("centerOfMass")] = vec3Json(comMm.x(), comMm.y(), comMm.z());
            QJsonArray ia;
            for (double v : iner) ia.append(v);
            row[QStringLiteral("inertia")] = ia;
        }

        const int bodyId = MxMotionCore::MxNextMotionBridge::upsertEntity(next, QStringLiteral("bodies"), row);
        QVector<int> boundParts;
        for (uint32_t lid : leafIds)
        {
            for (auto it = next.bodyPartBindings.begin(); it != next.bodyPartBindings.end(); ++it)
                it.value().removeAll(static_cast<int>(lid));
            boundParts.push_back(static_cast<int>(lid));
        }
        next.bodyPartBindings[bodyId] = boundParts;
        commitMotionDocument(std::move(next), QStringLiteral("创建 %1").arg(row.value(QStringLiteral("name")).toString()));
        if (openPanel)
            openBodyEditorPanel(bodyId);
        return bodyId;
    }

    int MxMotionWorkbench::createBodiesOneKey(bool groupBySubAssembly)
    {
        if (!m_host.assemblyDoc)
            return 0;
        MotionOcc::NativeMotionDocument next = m_motionDoc;
        QStringList logs;
        const int count = MxMotionCore::MxNextMotionBridge::autoCreateBodiesFromAssembly(
            *m_host.assemblyDoc, next, groupBySubAssembly, true, &logs);
        if (count > 0)
        {
            commitMotionDocument(std::move(next), QStringLiteral("一键生成运动体"));
            for (const QString& l : logs)
                logMessage(QStringLiteral("[一键生成运动体] ") + l);
            if (m_host.setStatusBanner)
                m_host.setStatusBanner(QStringLiteral("已生成 %1 个运动体").arg(count));
        }
        return count;
    }

    int MxMotionWorkbench::createCoaxialJointsOneKey(const QString& defaultJointType)
    {
        if (!m_host.assemblyDoc)
            return 0;
        if (m_motionDoc.collection(QStringLiteral("bodies")).isEmpty())
            createBodiesOneKey(false);

        MotionOcc::NativeMotionDocument next = m_motionDoc;
        QStringList logs;
        const int count = MxMotionCore::MxNextMotionBridge::autoCreateCoaxialJoints(
            *m_host.assemblyDoc, next, defaultJointType, &logs);
        if (count > 0)
        {
            commitMotionDocument(std::move(next), QStringLiteral("智能生成同轴运动副"));
            for (const QString& l : logs)
                logMessage(QStringLiteral("[智能同轴建副] ") + l);
            if (m_host.setStatusBanner)
                m_host.setStatusBanner(QStringLiteral("已自动匹配创建 %1 个同轴运动副").arg(count));
        }
        return count;
    }

    QJsonObject MxMotionWorkbench::buildDefaultEntityObject(const QString& collection, const QString& subType) const
    {
        const int newId = MxMotionCore::MxNextMotionBridge::allocateEntityId(m_motionDoc, collection);
        auto firstEntityId = [&](const QString& col, bool preferMovingBody = false) -> int {
            const auto arr = m_motionDoc.collection(col);
            for (const auto& v : arr)
            {
                const auto o = v.toObject();
                if (preferMovingBody && o.value(QStringLiteral("isFixed")).toBool(false))
                    continue;
                return o.value(QStringLiteral("id")).toInt(-1);
            }
            return arr.isEmpty() ? -1 : arr.first().toObject().value(QStringLiteral("id")).toInt(-1);
        };
        auto secondBodyOrGround = [&](int actionBody) -> int {
            for (const auto& v : m_motionDoc.collection(QStringLiteral("bodies")))
            {
                const int bid = v.toObject().value(QStringLiteral("id")).toInt(-1);
                if (bid != actionBody)
                    return bid;
            }
            return -1;
        };

        const int movBody = firstEntityId(QStringLiteral("bodies"), true);
        const int baseBody = secondBodyOrGround(movBody);
        const int firstJoint = firstEntityId(QStringLiteral("joints"));
        const int firstDrive = firstEntityId(QStringLiteral("drives"));
        const QVector3D movCom = (movBody >= 0)
            ? vec3FromJson(m_motionDoc.entity(QStringLiteral("bodies"), movBody).value(QStringLiteral("centerOfMass")))
            : QVector3D(0.0f, 0.0f, 0.0f);
        QVector3D basePtDefault = movCom + QVector3D(45.0f, 0.0f, -45.0f);
        if (baseBody >= 0)
        {
            const QVector3D bCom = vec3FromJson(m_motionDoc.entity(QStringLiteral("bodies"), baseBody).value(QStringLiteral("centerOfMass")));
            if ((bCom - movCom).lengthSquared() >= 42.0f * 42.0f)
                basePtDefault = bCom;
        }
        auto pickCompatibleSpringJoint = [&](const QString& st) -> int {
            for (const auto& jv : m_motionDoc.collection(QStringLiteral("joints")))
            {
                const QJsonObject jo = jv.toObject();
                const QString jt = jo.value(QStringLiteral("jointType")).toString();
                if (st == QLatin1String("Translational") &&
                    (jt == QLatin1String("Translational") || jt == QLatin1String("Prismatic") ||
                     jt == QLatin1String("Cylindrical") || jt == QLatin1String("Screw")))
                    return jo.value(QStringLiteral("id")).toInt(firstJoint);
                if (st == QLatin1String("Torsional") &&
                    (jt == QLatin1String("Revolute") || jt == QLatin1String("Cylindrical")))
                    return jo.value(QStringLiteral("id")).toInt(firstJoint);
            }
            return firstJoint;
        };

        QJsonObject row{{QStringLiteral("id"), newId}, {QStringLiteral("enabled"), true}};
        if (collection == QLatin1String("bodies"))
        {
            row[QStringLiteral("name")] = QStringLiteral("运动体_%1").arg(newId + 1);
            row[QStringLiteral("isFixed")] = false;
            row[QStringLiteral("useCustomMass")] = false;
            row[QStringLiteral("mass")] = 1.0;
            row[QStringLiteral("centerOfMass")] = vec3Json(0, 0, 0);
            row[QStringLiteral("inertia")] = QJsonArray{100.0, 100.0, 100.0, 0.0, 0.0, 0.0};
            row[QStringLiteral("inertiaConvention")] = QStringLiteral("tensor");
            row[QStringLiteral("initialVelocity")] = vec3Json(0, 0, 0);
            row[QStringLiteral("initialAngularVelocity")] = vec3Json(0, 0, 0);
        }
        else if (collection == QLatin1String("markers"))
        {
            row[QStringLiteral("name")] = QStringLiteral("标记点_%1").arg(newId + 1);
            row[QStringLiteral("bodyId")] = movBody;
            row[QStringLiteral("localPosition")] = vec3Json(0, 0, 0);
            row[QStringLiteral("localRotation")] = QJsonObject{
                {QStringLiteral("w"), 1.0}, {QStringLiteral("x"), 0.0},
                {QStringLiteral("y"), 0.0}, {QStringLiteral("z"), 0.0}
            };
        }
        else if (collection == QLatin1String("autoFlexBodies"))
        {
            const double recElem = recommendAutoFlexElementSize(movBody);
            row[QStringLiteral("name")] = QStringLiteral("自动柔性体_%1").arg(newId + 1);
            row[QStringLiteral("targetBodyId")] = movBody;
            row[QStringLiteral("elementSize")] = recElem;
            row[QStringLiteral("meshSize")] = recElem;
            row[QStringLiteral("modeCount")] = 6;
            row[QStringLiteral("connectionRadius")] = 10.0;
            row[QStringLiteral("dampingType")] = 1;
            row[QStringLiteral("modalDampingRatio")] = 0.02;
            row[QStringLiteral("material")] = QJsonObject{
                {QStringLiteral("youngModulus"), 206000.0},
                {QStringLiteral("poissonRatio"), 0.30},
                {QStringLiteral("density"), 7.85e-6}
            };
        }
        else if (collection == QLatin1String("importedMnfBodies"))
        {
            row[QStringLiteral("name")] = QStringLiteral("模态柔性体_%1").arg(newId + 1);
            row[QStringLiteral("targetBodyId")] = movBody;
            row[QStringLiteral("mnfFile")] = QString();
        }
        else if (collection == QLatin1String("joints"))
        {
            const QString jt = subType.isEmpty() ? QStringLiteral("Revolute") : subType;
            row[QStringLiteral("name")] = QStringLiteral("运动副_%1").arg(newId + 1);
            row[QStringLiteral("jointType")] = jt;
            row[QStringLiteral("actionBodyId")] = movBody;
            row[QStringLiteral("baseBodyId")] = baseBody;
            row[QStringLiteral("origin")] = vec3Json(movCom.x(), movCom.y(), movCom.z());
            row[QStringLiteral("axis")] = vec3Json(0, 0, 1);
        }
        else if (collection == QLatin1String("couplings"))
        {
            const QString ct = subType.isEmpty() ? QStringLiteral("Gear") : subType;
            row[QStringLiteral("name")] = QStringLiteral("耦合副_%1").arg(newId + 1);
            row[QStringLiteral("couplingType")] = ct;
            row[QStringLiteral("firstJointId")] = firstJoint;
            row[QStringLiteral("secondJointId")] = firstJoint;
            row[QStringLiteral("gearRatio")] = 2.0;
            row[QStringLiteral("ratio")] = 2.0;
            row[QStringLiteral("radius")] = 20.0;
        }
        else if (collection == QLatin1String("drives"))
        {
            const QString mode = subType.isEmpty() ? QStringLiteral("Velocity") : subType;
            row[QStringLiteral("name")] = QStringLiteral("关节驱动_%1").arg(newId + 1);
            row[QStringLiteral("driveType")] = QStringLiteral("JointDrive");
            row[QStringLiteral("targetType")] = QStringLiteral("Joint");
            row[QStringLiteral("targetJointId")] = firstJoint;
            row[QStringLiteral("motionType")] = QStringLiteral("Rotation");
            row[QStringLiteral("controlMode")] = mode;
            row[QStringLiteral("expression")] = (mode == QLatin1String("Velocity"))
                ? QStringLiteral("180.0") : QStringLiteral("45.0");
        }
        else if (collection == QLatin1String("bodyDrives") ||
                 collection == QLatin1String("softStops") ||
                 collection == QLatin1String("tensionCables") ||
                 collection == QLatin1String("hydraulicCylinders") ||
                 collection == QLatin1String("hydraulicMotors") ||
                 collection == QLatin1String("hydraulicNodes") ||
                 collection == QLatin1String("hydraulicComponents") ||
                 collection == QLatin1String("electricMotors") ||
                 collection == QLatin1String("powerSupplies") ||
                 collection == QLatin1String("inverters") ||
                 collection == QLatin1String("ehaActuators") ||
                 collection == QLatin1String("emaActuators"))
        {
            row = buildDefaultMultiphysicsOrExtendedEntity(collection, subType);
        }
        else if (collection == QLatin1String("springs"))
        {
            const QString st = subType.isEmpty() ? QStringLiteral("BodyPoint") : subType;
            const double defFreeLen = std::max(1.0, static_cast<double>((movCom - basePtDefault).length()));
            row[QStringLiteral("name")] = QStringLiteral("弹簧阻尼_%1").arg(newId + 1);
            row[QStringLiteral("springType")] = st;
            row[QStringLiteral("bodyIId")] = movBody;
            row[QStringLiteral("bodyJId")] = baseBody;
            row[QStringLiteral("jointId")] = pickCompatibleSpringJoint(st);
            row[QStringLiteral("localI")] = vec3Json(movCom.x(), movCom.y(), movCom.z());
            row[QStringLiteral("localJ")] = vec3Json(basePtDefault.x(), basePtDefault.y(), basePtDefault.z());
            row[QStringLiteral("stiffness")] = 25.0;
            row[QStringLiteral("dampingEnabled")] = true;
            row[QStringLiteral("damping")] = 0.35;
            row[QStringLiteral("freeValue")] = defFreeLen;
            row[QStringLiteral("installValue")] = defFreeLen;
        }
        else if (collection == QLatin1String("vectorForces") ||
                 collection == QLatin1String("scalarForces") ||
                 collection == QLatin1String("scalarTorques") ||
                 collection == QLatin1String("threePointForces") ||
                 collection == QLatin1String("threePointTorques"))
        {
            QString lt = subType;
            if (lt.isEmpty())
            {
                if (collection == QLatin1String("scalarForces"))           lt = QStringLiteral("ScalarForce");
                else if (collection == QLatin1String("scalarTorques"))     lt = QStringLiteral("ScalarTorque");
                else if (collection == QLatin1String("threePointForces"))  lt = QStringLiteral("TriForce");
                else if (collection == QLatin1String("threePointTorques")) lt = QStringLiteral("TriTorque");
                else                                                       lt = QStringLiteral("Force");
            }
            row[QStringLiteral("name")] = (lt == QLatin1String("Bushing") ? QStringLiteral("衬套_%1") : QStringLiteral("载荷力_%1")).arg(newId + 1);
            row[QStringLiteral("loadType")] = lt;
            row[QStringLiteral("bodyId")] = movBody;
            row[QStringLiteral("bodyIId")] = movBody;
            row[QStringLiteral("actionBodyId")] = movBody;
            row[QStringLiteral("baseBodyId")] = baseBody;
            row[QStringLiteral("bodyJId")] = baseBody;
            row[QStringLiteral("originBodyId")] = baseBody;
            row[QStringLiteral("targetBodyId")] = baseBody;
            row[QStringLiteral("actionPoint")] = vec3Json(movCom.x(), movCom.y(), movCom.z());
            row[QStringLiteral("localI")] = vec3Json(movCom.x(), movCom.y(), movCom.z());
            row[QStringLiteral("basePoint")] = vec3Json(basePtDefault.x(), basePtDefault.y(), basePtDefault.z());
            row[QStringLiteral("localJ")] = vec3Json(basePtDefault.x(), basePtDefault.y(), basePtDefault.z());
            row[QStringLiteral("originPoint")] = vec3Json(basePtDefault.x(), basePtDefault.y(), basePtDefault.z());
            row[QStringLiteral("targetPoint")] = vec3Json(movCom.x(), movCom.y() + 40.0f, movCom.z());
            row[QStringLiteral("direction")] = vec3Json(0, 0, -1);
            row[QStringLiteral("magnitude")] = 50.0;
            row[QStringLiteral("magnitudeMode")] = QStringLiteral("Constant");
            row[QStringLiteral("directionMode")] = QStringLiteral("GlobalFixed");
            row[QStringLiteral("tensionMode")] = QStringLiteral("Both");
        }
        else if (collection == QLatin1String("electroImports"))
        {
            row[QStringLiteral("name")] = QStringLiteral("一维模型导入_%1").arg(newId + 1);
            row[QStringLiteral("sourceType")] = QStringLiteral("FMI_JSON");
            row[QStringLiteral("filePath")] = QString();
            row[QStringLiteral("stepInterval")] = 0.001;
        }
        else if (collection == QLatin1String("electroExports"))
        {
            row[QStringLiteral("name")] = QStringLiteral("联合仿真接口_%1").arg(newId + 1);
            row[QStringLiteral("targetPlatform")] = QStringLiteral("Simulink_FMI2");
            row[QStringLiteral("commStepSec")] = 0.001;
        }
        else if (collection == QLatin1String("contacts"))
        {
            row[QStringLiteral("name")] = QStringLiteral("三维接触_%1").arg(newId + 1);
            row[QStringLiteral("actionBodyId")] = movBody;
            row[QStringLiteral("baseBodyId")] = (baseBody >= 0) ? baseBody : movBody;
            row[QStringLiteral("stiffness")] = 10000.0;
            row[QStringLiteral("materialDamping")] = 0.05;
            row[QStringLiteral("staticFriction")] = 0.20;
            row[QStringLiteral("dynamicFriction")] = 0.15;
        }
        else if (collection == QLatin1String("sensors"))
        {
            const QString st = subType.isEmpty() ? QStringLiteral("BodyDisplacement") : subType;
            row[QStringLiteral("name")]            = QStringLiteral("传感器_%1").arg(newId + 1);
            row[QStringLiteral("sensorType")]      = st;
            row[QStringLiteral("coordSystem")]     = QStringLiteral("GlobalFixed");
            row[QStringLiteral("componentMode")]   = QStringLiteral("Magnitude");
            row[QStringLiteral("targetBodyId")]    = movBody;
            row[QStringLiteral("referenceBodyId")] = baseBody;
            row[QStringLiteral("targetJointId")]   = firstJoint;
            row[QStringLiteral("targetDriveId")]   = firstDrive;
            if (st == QLatin1String("BodyDisplacement"))      row[QStringLiteral("variable")] = QStringLiteral("Position");
            else if (st == QLatin1String("BodyVelocity"))     row[QStringLiteral("variable")] = QStringLiteral("Velocity");
            else if (st == QLatin1String("BodyAcceleration")) row[QStringLiteral("variable")] = QStringLiteral("Acceleration");
            else if (st == QLatin1String("JointReaction"))    row[QStringLiteral("variable")] = QStringLiteral("ReactionForce");
            else if (st == QLatin1String("DriveActuation"))   row[QStringLiteral("variable")] = QStringLiteral("ActuationTorque");
            else if (st == QLatin1String("Distance"))
            {
                row[QStringLiteral("variable")] = QStringLiteral("Distance");
                row[QStringLiteral("pointA")] = QJsonObject{
                    {QStringLiteral("bodyId"), movBody},
                    {QStringLiteral("localPos"), vec3Json(0.0, 0.0, 0.0)}
                };
                row[QStringLiteral("pointB")] = QJsonObject{
                    {QStringLiteral("bodyId"), baseBody},
                    {QStringLiteral("localPos"), vec3Json(50.0, 0.0, 0.0)}
                };
            }
            else if (st == QLatin1String("Angle"))
            {
                row[QStringLiteral("bodyAId")]       = movBody;
                row[QStringLiteral("bodyBId")]       = baseBody;
                row[QStringLiteral("axisBodyId")]    = baseBody;
                row[QStringLiteral("axisDirection")] = vec3Json(0.0, 0.0, 1.0);
            }
        }
        else if (collection == QLatin1String("controllers"))
        {
            row[QStringLiteral("name")] = QStringLiteral("PID控制器_%1").arg(newId + 1);
            row[QStringLiteral("controllerType")] = QStringLiteral("PID");
            row[QStringLiteral("targetDriveId")] = firstDrive;
            row[QStringLiteral("kp")] = 12.0;
            row[QStringLiteral("ki")] = 1.5;
            row[QStringLiteral("kd")] = 0.4;
            row[QStringLiteral("targetValue")] = 30.0;
        }
        else if (collection == QLatin1String("scenarios"))
        {
            QString at = subType.isEmpty() ? QStringLiteral("Dynamic") : subType;
            if (at == QLatin1String("Dynamics")) at = QStringLiteral("Dynamic");
            if (at == QLatin1String("Kinematics")) at = QStringLiteral("Kinematic");
            row[QStringLiteral("name")] = QStringLiteral("动力学求解方案_%1").arg(newId + 1);
            row[QStringLiteral("analysisType")] = at;
            row[QStringLiteral("endTime")] = 0.5;
            row[QStringLiteral("stepSize")] = 0.005;
            row[QStringLiteral("gravity")] = vec3Json(0.0, 0.0, -9806.65);
            row[QStringLiteral("usePreset")] = false;
            row[QStringLiteral("solverType")] = QStringLiteral("SPARSE_QR");
            row[QStringLiteral("integratorType")] = QStringLiteral("EULER_IMPLICIT_LINEARIZED");
            row[QStringLiteral("integratorAlpha")] = -0.2;
            row[QStringLiteral("integratorMaxIters")] = 50;
            row[QStringLiteral("integratorTol")] = 1.0e-7;
        }
        else
        {
            row = buildDefaultMultiphysicsOrExtendedEntity(collection, subType);
        }

        MotionOcc::completeNativeTypedRecord(row, collection, m_motionDoc);
        return row;
    }

    int MxMotionWorkbench::createDefaultEntity(const QString& collection, const QString& subType, bool openPanel)
    {
        enterPreProcessingViewportMode();
        if (collection == QLatin1String("bodies") && m_host.selectionState && m_host.assemblyDoc)
        {
            // 若用户已在三维视口或模型树预选了尚未分配给其它运动体的部件，自动归入新建运动体并实时计算几何质量惯量
            for (const auto& hit : m_host.selectionState->selectedHits)
            {
                const MxGeo::AssemblyNode* nd = m_host.assemblyDoc->node(hit.instanceNodeId);
                if (!nd || nd->isSubAssembly || nd->protoId == 0)
                    continue;
                bool alreadyBound = false;
                for (auto it = m_motionDoc.bodyPartBindings.cbegin(); it != m_motionDoc.bodyPartBindings.cend(); ++it)
                {
                    if (it.value().contains(static_cast<int>(hit.instanceNodeId)))
                    {
                        alreadyBound = true;
                        break;
                    }
                }
                if (!alreadyBound)
                    return createBodyFromPartNode(hit.instanceNodeId, openPanel);
            }
        }

        QJsonObject row = buildDefaultEntityObject(collection, subType);
        MotionOcc::NativeMotionDocument next = m_motionDoc;
        const int id = MxMotionCore::MxNextMotionBridge::upsertEntity(next, collection, row);
        if (collection == QLatin1String("autoFlexBodies") || collection == QLatin1String("importedMnfBodies"))
            enforceFlexBodyMutualExclusion(next, collection, id, row.value(QStringLiteral("targetBodyId")).toInt(-1));
        commitMotionDocument(std::move(next), QStringLiteral("创建 %1").arg(row.value(QStringLiteral("name")).toString()));
        if (collection == QLatin1String("autoFlexBodies"))
            generateAndPreviewAutoFlexMesh(id, false);
        if (openPanel)
            openEntityEditorPanel(collection, id);
        return id;
    }

    bool MxMotionWorkbench::importMotionModelFile(const QString& filePath, QString* outError)
    {
        const QFileInfo inputFi(filePath);
        if (!inputFi.exists())
        {
            if (outError) *outError = QStringLiteral("文件不存在：%1").arg(filePath);
            return false;
        }

        const QString originalInputDir = inputFi.dir().absolutePath();
        QString sourceModelPath = inputFi.absoluteFilePath();
        std::shared_ptr<QTemporaryDir> extractedZipDir;
        bool extractedFromMxcaeBlob = false;
        QSet<QString> extractedAssetNames;
        const bool isMxcaeFile = inputFi.suffix().compare(QStringLiteral("mxcae"), Qt::CaseInsensitive) == 0;
        if (isMxcaeFile)
        {
            // 1:1 兼容原版 mxmotion 保存的 .mxcae 工程：优先加载同目录伴生 <stem>.motion.json，或提取 .mxcae 流内嵌 JSON 数据块
            const QString companionJson = inputFi.dir().filePath(inputFi.completeBaseName() + QStringLiteral(".motion.json"));
            if (QFileInfo::exists(companionJson))
            {
                sourceModelPath = QFileInfo(companionJson).absoluteFilePath();
            }
            else
            {
                QFile rawF(sourceModelPath);
                if (rawF.open(QIODevice::ReadOnly))
                {
                    const QByteArray blob = rawF.readAll();
                    rawF.close();
                    const int keyPos = blob.indexOf("\"motionData\"");
                    if (keyPos > 0)
                    {
                        int braceStart = blob.lastIndexOf('{', keyPos);
                        while (braceStart >= 0)
                        {
                            int depth = 0;
                            bool inStr = false;
                            int braceEnd = -1;
                            for (int bi = braceStart; bi < blob.size(); ++bi)
                            {
                                const char ch = blob[bi];
                                if (ch == '"' && (bi == 0 || blob[bi - 1] != '\\'))
                                    inStr = !inStr;
                                else if (!inStr)
                                {
                                    if (ch == '{') ++depth;
                                    else if (ch == '}' && --depth == 0) { braceEnd = bi; break; }
                                }
                            }
                            if (braceEnd > keyPos)
                            {
                                const QByteArray cand = blob.mid(braceStart, braceEnd - braceStart + 1);
                                const QJsonDocument jd = QJsonDocument::fromJson(cand);
                                if (jd.isObject() && jd.object().contains(QStringLiteral("motionData")))
                                {
                                    extractedZipDir = std::make_shared<QTemporaryDir>();
                                    if (extractedZipDir->isValid())
                                    {
                                        const QString tmpJson = QDir(extractedZipDir->path()).filePath(
                                            inputFi.completeBaseName() + QStringLiteral(".motion.json"));
                                        QFile tf(tmpJson);
                                        if (tf.open(QIODevice::WriteOnly))
                                        {
                                            tf.write(cand);
                                            tf.close();
                                            sourceModelPath = tmpJson;
                                            extractedFromMxcaeBlob = true;
                                        }
                                    }
                                    break;
                                }
                            }
                            braceStart = (braceStart > 0) ? blob.lastIndexOf('{', braceStart - 1) : -1;
                        }
                    }
                }
            }
        }
        const bool isZipArchive = inputFi.suffix().compare(QStringLiteral("zip"), Qt::CaseInsensitive) == 0;

        if (isZipArchive)
        {
            QZipReader zip(sourceModelPath);
            if (!zip.isReadable())
            {
                if (outError) *outError = QStringLiteral("无法打开算例压缩包：%1").arg(filePath);
                return false;
            }
            extractedZipDir = std::make_shared<QTemporaryDir>();
            if (!extractedZipDir->isValid())
            {
                if (outError) *outError = QStringLiteral("无法创建临时解包目录。");
                return false;
            }

            const QString rootOutDir = QDir::cleanPath(extractedZipDir->path());
            QStringList extractedMotionCandidates;
            for (const QZipReader::FileInfo& entry : zip.fileInfoList())
            {
                if (entry.isDir)
                    continue;
                const QString cleanRel = QDir::cleanPath(entry.filePath);
                if (cleanRel.isEmpty() || cleanRel.startsWith(QStringLiteral("..")) || QDir::isAbsolutePath(cleanRel))
                    continue;
                const QString destPath = rootOutDir + QLatin1Char('/') + cleanRel;
                QDir().mkpath(QFileInfo(destPath).absolutePath());
                QFile outF(destPath);
                if (outF.open(QIODevice::WriteOnly))
                {
                    const QByteArray entryBytes = zip.fileData(entry.filePath);
                    outF.write(entryBytes);
                    outF.close();
                    extractedAssetNames.insert(cleanRel);
                    extractedAssetNames.insert(QFileInfo(destPath).fileName());
                    const QString lowerName = QFileInfo(destPath).fileName().toLower();
                    if (lowerName.endsWith(QStringLiteral(".motion.json")) ||
                        lowerName.endsWith(QStringLiteral(".mxmotion")))
                    {
                        extractedMotionCandidates.push_back(destPath);
                    }
                    else if (lowerName.endsWith(QStringLiteral(".json")) &&
                             !lowerName.endsWith(QStringLiteral(".schema.json")))
                    {
                        const QJsonDocument peekDoc = QJsonDocument::fromJson(entryBytes);
                        if (peekDoc.isObject())
                        {
                            const QJsonObject peekObj = peekDoc.object();
                            if (peekObj.contains(QStringLiteral("motionData")) ||
                                peekObj.contains(QStringLiteral("format")))
                            {
                                extractedMotionCandidates.push_back(destPath);
                            }
                        }
                    }
                }
            }
            zip.close();

            if (extractedMotionCandidates.isEmpty())
            {
                if (outError) *outError = QStringLiteral("算例包 %1 中未找到 .motion.json 或 .mxmotion 模型文件。").arg(inputFi.fileName());
                return false;
            }

            std::sort(extractedMotionCandidates.begin(), extractedMotionCandidates.end(),
                      [](const QString& a, const QString& b) {
                          auto score = [](const QString& p) {
                              const QString fn = QFileInfo(p).fileName().toLower();
                              if (fn.endsWith(QStringLiteral(".mxmotion"))) return 0;
                              if (fn.endsWith(QStringLiteral(".motion.json")) && !fn.startsWith(QStringLiteral("00_"))) return 1;
                              if (fn.endsWith(QStringLiteral(".motion.json"))) return 2;
                              return 3;
                          };
                          const int sa = score(a), sb = score(b);
                          return (sa != sb) ? (sa < sb) : (a < b);
                      });
            sourceModelPath = extractedMotionCandidates.front();
        }

        MotionOcc::NativeMotionDocument loaded;
        QString err;
        if (!MotionOcc::readNativeMotionDocument(sourceModelPath, loaded, err))
        {
            if (outError) *outError = err;
            return false;
        }
        if (extractedFromMxcaeBlob && !originalInputDir.isEmpty())
            loaded.baseDirectory = originalInputDir;

        if (extractedZipDir)
        {
            m_keptArchiveDirs.push_back(extractedZipDir);
            if (!loaded.projectAssetDirectory)
            {
                loaded.projectAssetDirectory = extractedZipDir;
                for (const QString& nm : extractedAssetNames)
                    loaded.projectAssetNames.insert(nm);
            }
        }

        if (auto* ph = MechCommon::panelHostRef())
            ph->unEditInfoWindow();
        enterPreProcessingViewportMode();
        if (m_host.postRenderState)
            m_host.postRenderState->clearPostResults();

        // 记录 .mxmotion 内嵌部件元数据（若存在）以便名称与原始 partId 重映射，随后剥离临时键以防重导出污染
        const QJsonArray mxParts = loaded.root.value(QStringLiteral("_mxmotionParts")).toArray();
        loaded.root.remove(QStringLiteral("_mxmotionParts"));
        QMap<int, QStringList> mxPartMetaNames;
        QMap<int, int> mxPartIdToNodeId;
        for (const auto& pv : mxParts)
        {
            const QJsonObject pObj = pv.toObject();
            const int pid = pObj.value(QStringLiteral("id")).toInt(-1);
            if (pid <= 0) continue;
            QStringList cands;
            for (const QString& key : {QStringLiteral("name"), QStringLiteral("sourceName")})
            {
                const QString val = pObj.value(key).toString().trimmed();
                if (!val.isEmpty() && !cands.contains(val))
                    cands.append(val);
            }
            if (!cands.isEmpty())
                mxPartMetaNames.insert(pid, cands);
        }

        // 1. 按标准优先级自动定位伴随几何文件 (.step / .stp / .iges / .igs / .brep)
        auto tryResolveCadRef = [&](const QString& ref) -> QString {
            const QString trimmed = ref.trimmed();
            if (trimmed.isEmpty())
                return {};
            const QString direct = loaded.assetPath(trimmed);
            if (QFileInfo::exists(direct))
                return QFileInfo(direct).absoluteFilePath();
            const QString inBase = QDir(loaded.baseDirectory).filePath(trimmed);
            if (QFileInfo::exists(inBase))
                return QFileInfo(inBase).absoluteFilePath();
            if (!isZipArchive)
            {
                const QString parentCand = QDir(loaded.baseDirectory).filePath(QStringLiteral("../") + trimmed);
                if (QFileInfo::exists(parentCand))
                    return QFileInfo(parentCand).absoluteFilePath();
            }
            return {};
        };

        const QJsonObject gxObj = loaded.root.value(QStringLiteral("geometryExchange")).toObject();
        const QJsonObject genNotes = loaded.root.value(QStringLiteral("generatorNotes")).toObject();
        QString candidateCad = tryResolveCadRef(gxObj.value(QStringLiteral("stepFile")).toString());
        if (candidateCad.isEmpty())
            candidateCad = tryResolveCadRef(gxObj.value(QStringLiteral("sourceCadHint")).toString());
        if (candidateCad.isEmpty())
            candidateCad = tryResolveCadRef(loaded.root.value(QStringLiteral("geometryFile")).toString());
        if (candidateCad.isEmpty())
            candidateCad = tryResolveCadRef(genNotes.value(QStringLiteral("geometryBinding")).toObject().value(QStringLiteral("stepFile")).toString());
        if (candidateCad.isEmpty())
            candidateCad = tryResolveCadRef(genNotes.value(QStringLiteral("requiredCadFile")).toString());
        if (candidateCad.isEmpty())
        {
            QString baseStem = QFileInfo(sourceModelPath).fileName();
            if (baseStem.endsWith(QStringLiteral(".motion.json"), Qt::CaseInsensitive))
                baseStem.chop(12);
            else if (baseStem.endsWith(QStringLiteral(".mxmotion"), Qt::CaseInsensitive))
                baseStem.chop(9);
            else if (baseStem.endsWith(QStringLiteral(".mxcae"), Qt::CaseInsensitive))
                baseStem.chop(6);
            else if (baseStem.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
                baseStem.chop(5);

            const QDir dir(loaded.baseDirectory);
            for (const QString& ext : {QStringLiteral(".step"), QStringLiteral(".stp"),
                                       QStringLiteral(".iges"), QStringLiteral(".igs"),
                                       QStringLiteral(".brep"), QStringLiteral(".brp")})
            {
                const QString p = dir.filePath(baseStem + ext);
                if (QFileInfo::exists(p))
                {
                    candidateCad = QFileInfo(p).absoluteFilePath();
                    break;
                }
            }
            if (candidateCad.isEmpty())
            {
                const QStringList steps = dir.entryList(
                    {QStringLiteral("*.step"), QStringLiteral("*.stp"), QStringLiteral("*.brep")}, QDir::Files);
                if (steps.size() == 1)
                    candidateCad = QFileInfo(dir.filePath(steps.front())).absoluteFilePath();
            }
            if (candidateCad.isEmpty() && !isZipArchive)
            {
                for (const QString& relSub : {QStringLiteral(".."), QStringLiteral("../stp"), QStringLiteral("../step")})
                {
                    const QDir subDir(dir.filePath(relSub));
                    if (!subDir.exists()) continue;
                    const QStringList subSteps = subDir.entryList({QStringLiteral("*.step"), QStringLiteral("*.stp")}, QDir::Files);
                    for (const QString& sf : subSteps)
                    {
                        const QString stem = QFileInfo(sf).completeBaseName();
                        if (!stem.isEmpty() && baseStem.compare(stem, Qt::CaseInsensitive) == 0)
                        {
                            candidateCad = QFileInfo(subDir.filePath(sf)).absoluteFilePath();
                            break;
                        }
                    }
                    if (!candidateCad.isEmpty())
                        break;
                }
            }
        }

        auto normalizeCadPartName = [](QString s) -> QString {
            s = s.trimmed();
            static const QRegularExpression kColonInstSuffix(QStringLiteral(":\\d+$"));
            s.remove(kColonInstSuffix);
            QString out;
            out.reserve(s.size());
            for (const QChar ch : s)
            {
                if (ch.isSpace() || ch == QLatin1Char('_') || ch == QLatin1Char('-') || ch == QLatin1Char('/'))
                    continue;
                out.append(ch.toLower());
            }
            return out;
        };
        auto extractShortLeafName = [](QString s) -> QString {
            s = s.trimmed();
            const int slash = std::max(s.lastIndexOf(QLatin1Char('/')), s.lastIndexOf(QLatin1Char('\\')));
            if (slash >= 0) s = s.mid(slash + 1);
            static const QRegularExpression kColonSuffix(QStringLiteral(":\\d+$"));
            s.remove(kColonSuffix);
            return s.trimmed();
        };

        bool importedFreshCad = false;
        bool synthesizedProxyCad = false;

        if (MechCommon::panelHostRef())
            MechCommon::panelHostRef()->unEditInfoWindow();
        m_savedFlexFocusTransparency.clear();
        if (m_host.postRenderState)
            *m_host.postRenderState = MxRender::UnifiedPostRenderState{};
        if (m_host.primaryViewport)
            m_host.primaryViewport->renderSettings().showFiniteElementMesh = false;
        if (m_host.secondaryViewport)
            m_host.secondaryViewport->renderSettings().showFiniteElementMesh = false;

        if (m_host.assemblyDoc)
        {
            if (!candidateCad.isEmpty())
            {
                m_host.clearAllMeshes();
                if (m_host.selectionState)
                {
                    m_host.selectionState->hoveredHit = MxGeo::SmartPickHit{};
                    m_host.selectionState->selectedHits.clear();
                    m_host.selectionState->partSurfaceHighlights.clear();
                }
                struct LastCleanCadSnapshot
                {
                    QString canonicalPath;
                    qint64 fileSize = -1;
                    qint64 mtimeMs = -1;
                    MxGeo::MxAssemblyDocument cleanDoc;
                };
                static LastCleanCadSnapshot s_cadCache;

                const QFileInfo cadFi(candidateCad);
                const QString cadCanon = cadFi.canonicalFilePath();
                const qint64 cadSize   = cadFi.size();
                const qint64 cadMtime  = cadFi.lastModified().toMSecsSinceEpoch();

                if (!cadCanon.isEmpty() &&
                    s_cadCache.canonicalPath == cadCanon &&
                    s_cadCache.fileSize == cadSize &&
                    s_cadCache.mtimeMs == cadMtime &&
                    s_cadCache.cleanDoc.totalLeafInstanceCount() > 0)
                {
                    *m_host.assemblyDoc = s_cadCache.cleanDoc;
                    importedFreshCad = true;
                }
                else
                {
                    QString cadErr;
                    MxGeo::MxAssemblyDocument scratchCadDoc;
                    MxUi::AsyncTaskOptions cadOpts;
                    cadOpts.title = QStringLiteral("导入多体仿真几何装配");
                    cadOpts.initialStage = QStringLiteral("正在后台导入伴随几何：%1 ...").arg(cadFi.fileName());
                    cadOpts.cancellable = false;
                    cadOpts.indeterminate = true;
                    cadOpts.parent = m_host.mainWindow;
                    const bool cadOk = MxUi::runAsyncWithProgress(cadOpts, [&](MxUi::AsyncTaskContext&) -> bool {
                        return scratchCadDoc.importCadFile(candidateCad, cadErr);
                    });
                    if (!cadOk)
                    {
                        if (outError) *outError = QStringLiteral("导入伴随几何 %1 失败：%2").arg(cadFi.fileName(), cadErr);
                        return false;
                    }
                    s_cadCache.canonicalPath = cadCanon;
                    s_cadCache.fileSize      = cadSize;
                    s_cadCache.mtimeMs       = cadMtime;
                    s_cadCache.cleanDoc      = scratchCadDoc;
                    *m_host.assemblyDoc = std::move(scratchCadDoc);
                    importedFreshCad = true;
                }
            }
            else if (!mxParts.isEmpty())
            {
                m_host.clearAllMeshes();
                if (m_host.selectionState)
                {
                    m_host.selectionState->hoveredHit = MxGeo::SmartPickHit{};
                    m_host.selectionState->selectedHits.clear();
                    m_host.selectionState->partSurfaceHighlights.clear();
                }
                MxGeo::MxAssemblyDocument scratchPartsDoc;
                scratchPartsDoc.resetToEmptyAssembly(QFileInfo(sourceModelPath).completeBaseName());
                MxUi::AsyncTaskOptions unpackOpts;
                unpackOpts.title = QStringLiteral("导入多体仿真工程");
                unpackOpts.initialStage = QStringLiteral("正在后台解包并重建 %1 个内嵌三维部件...").arg(mxParts.size());
                unpackOpts.cancellable = false;
                unpackOpts.indeterminate = false;
                unpackOpts.parent = m_host.mainWindow;

                MxUi::runAsyncWithProgress(unpackOpts, [&](MxUi::AsyncTaskContext& ctx) -> bool {
                    auto brepStageDir = std::make_shared<QTemporaryDir>();
                    if (brepStageDir->isValid())
                    {
                        // 若多部件内嵌工程的所有零件携带完全相同的单一默认色，则交由 appendCadPartToParent 按原版 PartColorLoop 八色轮换赋色
                        std::vector<QColor> distinctSavedCols;
                        int savedColCount = 0;
                        for (int idx = 0; idx < mxParts.size(); ++idx)
                        {
                            const QColor dc(mxParts[idx].toObject().value(QStringLiteral("displayColor")).toString().trimmed());
                            if (!dc.isValid() || (dc.red() >= 252 && dc.green() >= 252 && dc.blue() >= 252))
                                continue;
                            ++savedColCount;
                            bool seen = false;
                            for (const QColor& ex : distinctSavedCols)
                            {
                                if (std::abs(ex.red() - dc.red()) <= 3 &&
                                    std::abs(ex.green() - dc.green()) <= 3 &&
                                    std::abs(ex.blue() - dc.blue()) <= 3)
                                {
                                    seen = true;
                                    break;
                                }
                            }
                            if (!seen)
                                distinctSavedCols.push_back(dc);
                        }
                        const bool ignoreUniformSavedDefaultCol =
                            (mxParts.size() >= 2 && distinctSavedCols.size() == 1 && savedColCount == mxParts.size());

                        for (int idx = 0; idx < mxParts.size(); ++idx)
                        {
                            ctx.setProgress(static_cast<int>(std::lround(double(idx) / std::max(1, mxParts.size()) * 100.0)));
                            const QJsonObject pObj = mxParts[idx].toObject();
                            QByteArray rawCad;
                            QString ext = QStringLiteral("brep");
                            const QString brepText = pObj.value(QStringLiteral("brep")).toString();
                            if (!brepText.isEmpty())
                            {
                                rawCad = brepText.contains(QLatin1String("CASCADE Topology"))
                                    ? brepText.toUtf8()
                                    : QByteArray::fromBase64(brepText.toLatin1());
                            }
                            else if (pObj.value(QStringLiteral("cad")).isObject() || pObj.value(QStringLiteral("geometry")).isObject())
                            {
                                const QJsonObject cadObj = pObj.value(QStringLiteral("cad")).isObject()
                                    ? pObj.value(QStringLiteral("cad")).toObject()
                                    : pObj.value(QStringLiteral("geometry")).toObject();
                                const QString dataStr = cadObj.value(QStringLiteral("data")).toString();
                                const QString fmt = cadObj.value(QStringLiteral("format")).toString().toLower();
                                if (fmt == QLatin1String("step") || fmt == QLatin1String("stp"))
                                    ext = QStringLiteral("step");
                                else if (fmt == QLatin1String("iges") || fmt == QLatin1String("igs"))
                                    ext = QStringLiteral("iges");
                                rawCad = (cadObj.value(QStringLiteral("encoding")).toString() == QLatin1String("base64"))
                                    ? QByteArray::fromBase64(dataStr.toLatin1())
                                    : dataStr.toUtf8();
                            }
                            if (rawCad.isEmpty())
                                continue;
                            const QString partPath = brepStageDir->filePath(QStringLiteral("part_%1.%2").arg(idx + 1).arg(ext));
                            QFile bf(partPath);
                            if (bf.open(QIODevice::WriteOnly))
                            {
                                bf.write(rawCad);
                                bf.close();
                                QString partErr;
                                const uint32_t createdNid = scratchPartsDoc.appendCadPartToParent(
                                    scratchPartsDoc.rootNodeId(),
                                    partPath,
                                    pObj.value(QStringLiteral("name")).toString(),
                                    pObj.value(QStringLiteral("transparencyPercent")).toInt(0),
                                    partErr);
                                if (createdNid != 0)
                                {
                                    const int origPid = pObj.value(QStringLiteral("id")).toInt(-1);
                                    if (origPid > 0)
                                        mxPartIdToNodeId.insert(origPid, static_cast<int>(createdNid));
                                    if (auto* nd = scratchPartsDoc.mutableNode(createdNid))
                                    {
                                        const QJsonArray pl = pObj.value(QStringLiteral("placement")).toArray();
                                        if (pl.size() == 12)
                                        {
                                            QMatrix4x4 plMat(
                                                float(pl[0].toDouble()), float(pl[1].toDouble()), float(pl[2].toDouble()),  float(pl[3].toDouble()),
                                                float(pl[4].toDouble()), float(pl[5].toDouble()), float(pl[6].toDouble()),  float(pl[7].toDouble()),
                                                float(pl[8].toDouble()), float(pl[9].toDouble()), float(pl[10].toDouble()), float(pl[11].toDouble()),
                                                0.0f, 0.0f, 0.0f, 1.0f);
                                            scratchPartsDoc.setNodeLocalTransform(createdNid, plMat * nd->localTransform);
                                        }
                                        else if (pl.size() == 16)
                                        {
                                            QMatrix4x4 plMat(
                                                float(pl[0].toDouble()),  float(pl[1].toDouble()),  float(pl[2].toDouble()),  float(pl[3].toDouble()),
                                                float(pl[4].toDouble()),  float(pl[5].toDouble()),  float(pl[6].toDouble()),  float(pl[7].toDouble()),
                                                float(pl[8].toDouble()),  float(pl[9].toDouble()),  float(pl[10].toDouble()), float(pl[11].toDouble()),
                                                float(pl[12].toDouble()), float(pl[13].toDouble()), float(pl[14].toDouble()), float(pl[15].toDouble()));
                                            scratchPartsDoc.setNodeLocalTransform(createdNid, plMat * nd->localTransform);
                                        }
                                        const QColor dispCol(pObj.value(QStringLiteral("displayColor")).toString().trimmed());
                                        const bool isWhiteSentinel = dispCol.isValid()
                                            && dispCol.red() >= 252 && dispCol.green() >= 252 && dispCol.blue() >= 252;
                                        if (dispCol.isValid() && !isWhiteSentinel && !ignoreUniformSavedDefaultCol)
                                            nd->colorOverride = dispCol;
                                    }
                                }
                            }
                        }
                        ctx.setProgress(100);
                    }
                    return true;
                });
                *m_host.assemblyDoc = std::move(scratchPartsDoc);
                importedFreshCad = (m_host.assemblyDoc->totalLeafInstanceCount() > 0);
            }

            // 收集当前工作区叶子零件表（同时索引实例名与原型名，免疫 STEP NAUO / PRODUCT 命名差异）
            auto buildLeafLookup = [&](QVector<int>& outLeafNodeIds,
                                       QSet<int>& outLeafSet,
                                       QMap<QString, QList<int>>& outExact,
                                       QMap<QString, QList<int>>& outNorm,
                                       QMap<QString, QList<int>>& outShort) {
                outLeafNodeIds.clear();
                outLeafSet.clear();
                outExact.clear();
                outNorm.clear();
                outShort.clear();
                for (const auto& nd : m_host.assemblyDoc->nodes())
                {
                    if (nd.isSubAssembly || nd.protoId == 0)
                        continue;
                    const int pid = static_cast<int>(nd.nodeId);
                    outLeafNodeIds.push_back(pid);
                    outLeafSet.insert(pid);

                    QStringList aliases;
                    if (!nd.name.trimmed().isEmpty())
                        aliases.push_back(nd.name.trimmed());
                    if (const auto* pr = m_host.assemblyDoc->prototype(nd.protoId))
                    {
                        const QString pn = pr->name.trimmed();
                        if (!pn.isEmpty() && !aliases.contains(pn))
                            aliases.push_back(pn);
                    }
                    for (const QString& al : aliases)
                    {
                        if (!outExact[al].contains(pid))
                            outExact[al].append(pid);
                        const QString nk = normalizeCadPartName(al);
                        if (!nk.isEmpty() && !outNorm[nk].contains(pid))
                            outNorm[nk].append(pid);
                        const QString sk = normalizeCadPartName(extractShortLeafName(al));
                        if (!sk.isEmpty() && !outShort[sk].contains(pid))
                            outShort[sk].append(pid);
                    }
                }
            };

            QVector<int> leafNodeIds;
            QSet<int> leafNodeSet;
            QMap<QString, QList<int>> leafByExact, leafByNorm, leafByShort;
            buildLeafLookup(leafNodeIds, leafNodeSet, leafByExact, leafByNorm, leafByShort);

            QMap<int, QStringList> exchangePartNames = mxPartMetaNames;
            const bool hasGeometryExchange = !gxObj.isEmpty();
            const bool hasMxPartMeta = !mxPartMetaNames.isEmpty();
            for (const auto& pv : gxObj.value(QStringLiteral("parts")).toArray())
            {
                const QJsonObject pObj = pv.toObject();
                const int pid = pObj.value(QStringLiteral("partId")).toInt(-1);
                if (pid <= 0) continue;
                QStringList cands = exchangePartNames.value(pid);
                const QString pocc  = pObj.value(QStringLiteral("occurrence")).toString().trimmed();
                const QString pname = pObj.value(QStringLiteral("name")).toString().trimmed();
                if (!pocc.isEmpty() && !cands.contains(pocc))
                    cands.prepend(pocc);
                if (!pname.isEmpty() && !cands.contains(pname))
                    cands.append(pname);
                if (!cands.isEmpty())
                    exchangePartNames.insert(pid, cands);
            }

            // 若未导入新 CAD（纯 .motion.json 算例），检查当前工作区几何是否与该 JSON 匹配；若完全无关，则自动清空旧模型并合成 1:1 物理一致的三维可视化代理几何！
            bool matchesExistingScene = importedFreshCad;
            if (!matchesExistingScene && !leafNodeIds.isEmpty())
            {
                for (auto it = exchangePartNames.cbegin(); it != exchangePartNames.cend() && !matchesExistingScene; ++it)
                {
                    for (const QString& cand : it.value())
                    {
                        const QString nk = normalizeCadPartName(cand);
                        if (!nk.isEmpty() && (leafByNorm.contains(nk) || leafByShort.contains(nk)))
                        {
                            matchesExistingScene = true;
                            break;
                        }
                    }
                }
                for (const auto& bv : loaded.collection(QStringLiteral("bodies")))
                {
                    if (matchesExistingScene) break;
                    const QJsonObject bo = bv.toObject();
                    for (const auto& nv : bo.value(QStringLiteral("geoEntityNames")).toArray())
                    {
                        const QString nk = normalizeCadPartName(nv.toString());
                        if (!nk.isEmpty() && (leafByNorm.contains(nk) || leafByShort.contains(nk)))
                        {
                            matchesExistingScene = true;
                            break;
                        }
                    }
                }
            }

            if (!importedFreshCad && !matchesExistingScene)
            {
                m_host.clearAllMeshes();
                if (m_host.selectionState)
                {
                    m_host.selectionState->hoveredHit = MxGeo::SmartPickHit{};
                    m_host.selectionState->selectedHits.clear();
                    m_host.selectionState->partSurfaceHighlights.clear();
                }
                QString cleanStem = QFileInfo(sourceModelPath).fileName();
                if (cleanStem.endsWith(QStringLiteral(".motion.json"), Qt::CaseInsensitive))
                    cleanStem.chop(12);
                else
                    cleanStem = QFileInfo(sourceModelPath).completeBaseName();
                m_host.assemblyDoc->resetToEmptyAssembly(cleanStem);

                // 为纯多体 JSON 中的每个运动体生成准确的解析碰撞形体 / 内嵌网格包络体 / 机构构件代理体，并锁定自定义质量惯量确保物理 100% 原汁原味
                QJsonObject md = loaded.root.value(QStringLiteral("motionData")).toObject();
                QJsonArray bodies = md.value(QStringLiteral("bodies")).toArray();

                // 估算全局特征尺度，确保代理构件视觉比例协调
                MxGeo::BBox3D anchorBounds;
                for (const auto& bv : bodies)
                    anchorBounds.expand(vec3FromJson(bv.toObject().value(QStringLiteral("centerOfMass"))));
                for (const auto& jv : md.value(QStringLiteral("joints")).toArray())
                    anchorBounds.expand(vec3FromJson(jv.toObject().value(QStringLiteral("origin"))));
                for (const auto& sv : md.value(QStringLiteral("springs")).toArray())
                {
                    const QJsonObject so = sv.toObject();
                    if (so.contains(QStringLiteral("localI"))) anchorBounds.expand(vec3FromJson(so.value(QStringLiteral("localI"))));
                    if (so.contains(QStringLiteral("localJ"))) anchorBounds.expand(vec3FromJson(so.value(QStringLiteral("localJ"))));
                }
                const double sceneSpan = std::max(80.0, anchorBounds.isValid() ? static_cast<double>(anchorBounds.diagonal()) : 200.0);
                const double baseLinkThick = std::clamp(sceneSpan * 0.085, 10.0, 48.0);

                loaded.bodyPartBindings.clear();
                int movingColorIdx = 0;
                for (int bi = 0; bi < bodies.size(); ++bi)
                {
                    QJsonObject bo = bodies[bi].toObject();
                    const int bid = bo.value(QStringLiteral("id")).toInt(-1);
                    if (bid < 0) continue;

                    const bool isFixed = bo.value(QStringLiteral("isFixed")).toBool(false);
                    const QString bName = bo.value(QStringLiteral("name")).toString(QStringLiteral("构件_%1").arg(bid));
                    const QVector3D com = vec3FromJson(bo.value(QStringLiteral("centerOfMass")));

                    // 锁定 JSON 原始物理质量惯量，防止代理几何改变原算例动力学响应
                    bo[QStringLiteral("isCustomMassProps")] = true;
                    bo[QStringLiteral("useCustomMass")] = true;
                    if (bo.value(QStringLiteral("mass")).toDouble(0.0) <= 0.0)
                        bo[QStringLiteral("mass")] = 1.0;

                    // 优先检查解析接触形状 (Sphere / Box)
                    QJsonObject analyticShape;
                    for (const auto& cv : md.value(QStringLiteral("contacts")).toArray())
                    {
                        const QJsonObject co = cv.toObject();
                        if (!co.value(QStringLiteral("analyticContact")).isObject()) continue;
                        const QJsonObject ac = co.value(QStringLiteral("analyticContact")).toObject();
                        if (co.value(QStringLiteral("actionBodyId")).toInt(-2) == bid && ac.value(QStringLiteral("actionShape")).isObject())
                        {
                            analyticShape = ac.value(QStringLiteral("actionShape")).toObject();
                            break;
                        }
                        if (co.value(QStringLiteral("baseBodyId")).toInt(-2) == bid && ac.value(QStringLiteral("baseShape")).isObject())
                        {
                            analyticShape = ac.value(QStringLiteral("baseShape")).toObject();
                            break;
                        }
                    }

                    // 其次检查是否绑定了含内嵌四面体网格的自动柔性体
                    MxGeo::BBox3D flexBox;
                    for (const auto& fv : md.value(QStringLiteral("autoFlexBodies")).toArray())
                    {
                        const QJsonObject fo = fv.toObject();
                        if (fo.value(QStringLiteral("targetBodyId")).toInt(-2) != bid) continue;
                        const QJsonArray fnodes = fo.value(QStringLiteral("mesh")).toObject().value(QStringLiteral("nodes")).toArray();
                        for (const auto& nv : fnodes)
                            flexBox.expand(vec3FromJson(nv));
                    }

                    const QColor partCol = isFixed
                        ? QColor(0xA9, 0xA8, 0xAD)
                        : MxGeo::MxAssemblyDocument::partColorFromLoop(static_cast<std::size_t>(movingColorIdx++));
                    uint32_t createdNid = 0;
                    QString primErr;

                    if (!analyticShape.isEmpty())
                    {
                        const QString st = analyticShape.value(QStringLiteral("kind")).toString(
                            analyticShape.value(QStringLiteral("type")).toString());
                        const QVector3D center = analyticShape.contains(QStringLiteral("center"))
                            ? vec3FromJson(analyticShape.value(QStringLiteral("center")))
                            : (com + vec3FromJson(analyticShape.value(QStringLiteral("offset"))));
                        if (st.compare(QStringLiteral("Sphere"), Qt::CaseInsensitive) == 0)
                        {
                            const double rad = std::max(2.0, analyticShape.value(QStringLiteral("radius")).toDouble(16.0));
                            QMatrix4x4 tr;
                            tr.translate(center.x(), center.y(), center.z() - static_cast<float>(rad));
                            createdNid = m_host.assemblyDoc->createPrimitivePart(
                                m_host.assemblyDoc->rootNodeId(), bName,
                                MxGeo::ParametricPrimitiveSpec{MxGeo::PrimitiveKind::Sphere, rad, 0.0, 0.0},
                                tr, partCol, primErr);
                        }
                        else if (st.compare(QStringLiteral("Box"), Qt::CaseInsensitive) == 0)
                        {
                            double dx = 50.0, dy = 50.0, dz = 20.0;
                            if (analyticShape.contains(QStringLiteral("size")))
                            {
                                const QVector3D sz = vec3FromJson(analyticShape.value(QStringLiteral("size")), QVector3D(50, 50, 20));
                                dx = std::max(2.0, static_cast<double>(sz.x()));
                                dy = std::max(2.0, static_cast<double>(sz.y()));
                                dz = std::max(2.0, static_cast<double>(sz.z()));
                            }
                            else
                            {
                                const QVector3D he = vec3FromJson(analyticShape.value(QStringLiteral("halfExtents")), QVector3D(25, 25, 10));
                                dx = std::max(2.0, static_cast<double>(he.x()) * 2.0);
                                dy = std::max(2.0, static_cast<double>(he.y()) * 2.0);
                                dz = std::max(2.0, static_cast<double>(he.z()) * 2.0);
                            }
                            QMatrix4x4 tr;
                            tr.translate(center.x(), center.y(), center.z() - static_cast<float>(0.5 * dz));
                            createdNid = m_host.assemblyDoc->createPrimitivePart(
                                m_host.assemblyDoc->rootNodeId(), bName,
                                MxGeo::ParametricPrimitiveSpec{MxGeo::PrimitiveKind::Box, dx, dy, dz},
                                tr, partCol, primErr);
                        }
                    }

                    if (createdNid == 0 && flexBox.isValid())
                    {
                        const QVector3D c = flexBox.center();
                        const double dx = std::max(4.0, static_cast<double>(flexBox.maxPt.x() - flexBox.minPt.x()));
                        const double dy = std::max(4.0, static_cast<double>(flexBox.maxPt.y() - flexBox.minPt.y()));
                        const double dz = std::max(4.0, static_cast<double>(flexBox.maxPt.z() - flexBox.minPt.z()));
                        QMatrix4x4 tr;
                        tr.translate(c.x(), c.y(), c.z() - static_cast<float>(0.5 * dz));
                        createdNid = m_host.assemblyDoc->createPrimitivePart(
                            m_host.assemblyDoc->rootNodeId(), bName,
                            MxGeo::ParametricPrimitiveSpec{MxGeo::PrimitiveKind::Box, dx, dy, dz},
                            tr, partCol, primErr);
                    }

                    if (createdNid == 0)
                    {
                        MxGeo::BBox3D localSpan;
                        localSpan.expand(com);
                        for (const auto& jv : md.value(QStringLiteral("joints")).toArray())
                        {
                            const QJsonObject jo = jv.toObject();
                            if (jo.value(QStringLiteral("actionBodyId")).toInt(-2) == bid ||
                                jo.value(QStringLiteral("baseBodyId")).toInt(-2) == bid)
                            {
                                localSpan.expand(vec3FromJson(jo.value(QStringLiteral("origin"))));
                            }
                        }
                        const double minHalf = isFixed ? (baseLinkThick * 0.85) : (baseLinkThick * 0.55);
                        const double hx = std::max(minHalf, std::max(std::abs(static_cast<double>(localSpan.maxPt.x() - com.x())),
                                                                     std::abs(static_cast<double>(com.x() - localSpan.minPt.x()))) * 0.75 + minHalf * 0.35);
                        const double hy = std::max(minHalf, std::max(std::abs(static_cast<double>(localSpan.maxPt.y() - com.y())),
                                                                     std::abs(static_cast<double>(com.y() - localSpan.minPt.y()))) * 0.75 + minHalf * 0.35);
                        const double hz = std::max(minHalf * 0.65, std::max(std::abs(static_cast<double>(localSpan.maxPt.z() - com.z())),
                                                                            std::abs(static_cast<double>(com.z() - localSpan.minPt.z()))) * 0.75 + minHalf * 0.25);
                        const double dx = std::clamp(hx * 2.0, 12.0, sceneSpan * 1.4);
                        const double dy = std::clamp(hy * 2.0, 12.0, sceneSpan * 1.4);
                        const double dz = std::clamp(hz * 2.0, 8.0,  sceneSpan * 1.4);
                        QMatrix4x4 tr;
                        tr.translate(com.x(), com.y(), com.z() - static_cast<float>(0.5 * dz));
                        createdNid = m_host.assemblyDoc->createPrimitivePart(
                            m_host.assemblyDoc->rootNodeId(), bName,
                            MxGeo::ParametricPrimitiveSpec{MxGeo::PrimitiveKind::Box, dx, dy, dz},
                            tr, partCol, primErr);
                    }

                    if (createdNid != 0)
                    {
                        const int pid = static_cast<int>(createdNid);
                        loaded.bodyPartBindings[bid] = QVector<int>{pid};
                        bo[QStringLiteral("geoEntityIds")]   = QJsonArray{pid};
                        bo[QStringLiteral("geoEntityNames")] = QJsonArray{bName};
                    }
                    bodies[bi] = bo;
                }
                md[QStringLiteral("bodies")] = bodies;
                loaded.root[QStringLiteral("motionData")] = md;
                synthesizedProxyCad = true;
            }
            else if (!leafNodeIds.isEmpty())
            {
                // 四级高精度部件重映射（名称精确/规范化匹配 -> geometryExchange 交换表与 1-based 顺序槽位 -> 单部件几何质心 0.5mm 精校锁定 -> 1-based 原始序号兜底）
                QSet<int> claimedLeafParts;
                auto matchPartByNames = [&](const QStringList& cands) -> int {
                    for (const QString& cand : cands)
                    {
                        const QString trimmed = cand.trimmed();
                        if (trimmed.isEmpty()) continue;

                        const auto exactList = leafByExact.value(trimmed);
                        for (int pid : exactList)
                            if (!claimedLeafParts.contains(pid)) return pid;
                        if (!exactList.isEmpty()) return exactList.front();

                        const QString nk = normalizeCadPartName(trimmed);
                        if (!nk.isEmpty())
                        {
                            const auto normList = leafByNorm.value(nk);
                            for (int pid : normList)
                                if (!claimedLeafParts.contains(pid)) return pid;
                            if (!normList.isEmpty()) return normList.front();
                        }

                        const QString sk = normalizeCadPartName(extractShortLeafName(trimmed));
                        if (!sk.isEmpty())
                        {
                            const auto shortList = leafByShort.value(sk);
                            for (int pid : shortList)
                                if (!claimedLeafParts.contains(pid)) return pid;
                            if (!shortList.isEmpty()) return shortList.front();
                        }
                    }
                    return -1;
                };

                bool centroidsComputed = false;
                QMap<int, QVector3D> leafCentroids;
                auto ensureLeafCentroids = [&]() {
                    if (centroidsComputed) return;
                    centroidsComputed = true;
                    if (leafNodeIds.size() <= 160)
                    {
                        for (int pid : leafNodeIds)
                        {
                            const MxGeo::MassProperties mp =
                                m_host.assemblyDoc->computeSubtreeRigidMassProperties(static_cast<uint32_t>(pid), 0.0f);
                            if (mp.volumeMm3 > 1.0e-9 && std::isfinite(mp.centroidMm.x()) &&
                                std::isfinite(mp.centroidMm.y()) && std::isfinite(mp.centroidMm.z()))
                            {
                                leafCentroids.insert(pid, mp.centroidMm);
                            }
                        }
                    }
                    else
                    {
                        // 大规模整机装配（如 A380 667 零件 / JPL_OSR 467 零件）：直接 O(1) 映射享元原型缓存质心至世界空间
                        for (int pid : leafNodeIds)
                        {
                            const auto* nd = m_host.assemblyDoc->node(static_cast<uint32_t>(pid));
                            const auto* pr = nd ? m_host.assemblyDoc->prototype(nd->protoId) : nullptr;
                            if (!nd || !pr)
                                continue;
                            const QVector3D localC = (pr->unitDensityMass.volumeMm3 > 1.0e-9)
                                ? pr->unitDensityMass.centroidMm
                                : pr->localBounds.center();
                            const QVector3D wc = nd->worldTransform.map(localC);
                            if (std::isfinite(wc.x()) && std::isfinite(wc.y()) && std::isfinite(wc.z()))
                                leafCentroids.insert(pid, wc);
                        }
                    }
                };

                const QMap<int, QVector<int>> rawBindings = loaded.bodyPartBindings;
                loaded.bodyPartBindings.clear();

                QJsonObject md = loaded.root.value(QStringLiteral("motionData")).toObject();
                QJsonArray bodies = md.value(QStringLiteral("bodies")).toArray();
                for (int bi = 0; bi < bodies.size(); ++bi)
                {
                    QJsonObject bodyObj = bodies[bi].toObject();
                    const int bodyId = bodyObj.value(QStringLiteral("id")).toInt(-1);
                    const QJsonArray idsArr   = bodyObj.value(QStringLiteral("geoEntityIds")).toArray();
                    const QJsonArray namesArr = bodyObj.value(QStringLiteral("geoEntityNames")).toArray();
                    QVector<int> resolvedParts;

                    // 优先级 1：显式 geoEntityNames 名称匹配（若某编号对应 exchangePartNames 则一并联合候选名）
                    if (!namesArr.isEmpty())
                    {
                        for (int k = 0; k < namesArr.size(); ++k)
                        {
                            QStringList cands;
                            const QString expName = namesArr[k].toString().trimmed();
                            if (!expName.isEmpty())
                                cands.append(expName);
                            if (k < idsArr.size())
                            {
                                const int eid = idsArr[k].toInt(-1);
                                for (const QString& exCand : exchangePartNames.value(eid))
                                    if (!cands.contains(exCand)) cands.append(exCand);
                            }
                            const int matched = matchPartByNames(cands);
                            if (matched > 0 && !resolvedParts.contains(matched))
                            {
                                resolvedParts.append(matched);
                                claimedLeafParts.insert(matched);
                            }
                        }
                    }

                    // 优先级 2：geometryExchange.bindings / .mxmotion bindings
                    if (resolvedParts.isEmpty() && rawBindings.contains(bodyId))
                    {
                        for (int bindId : rawBindings.value(bodyId))
                        {
                            int matched = -1;
                            if (mxPartIdToNodeId.contains(bindId))
                            {
                                matched = mxPartIdToNodeId.value(bindId);
                            }
                            else if (exchangePartNames.contains(bindId))
                            {
                                matched = matchPartByNames(exchangePartNames.value(bindId));
                                if (matched < 0 && bindId >= 1 && bindId <= leafNodeIds.size() &&
                                    !claimedLeafParts.contains(leafNodeIds[bindId - 1]))
                                {
                                    matched = leafNodeIds[bindId - 1];
                                }
                            }
                            else if (!hasGeometryExchange && !hasMxPartMeta)
                            {
                                if (leafNodeSet.contains(bindId))
                                    matched = bindId;
                                else if (bindId >= 1 && bindId <= leafNodeIds.size())
                                    matched = leafNodeIds[bindId - 1];
                            }
                            if (matched > 0 && !resolvedParts.contains(matched))
                            {
                                resolvedParts.append(matched);
                                claimedLeafParts.insert(matched);
                            }
                        }
                    }

                    // 优先级 3：单部件非自定义质量运动体的几何质心精确锁定（<1.0 mm 消除 XCAF 根节点偏移，如四槽轮 geneva geoEntityIds=[3],[2]）
                    const int expectedCount = rawBindings.contains(bodyId)
                        ? rawBindings.value(bodyId).size()
                        : std::max(idsArr.size(), namesArr.size());
                    const bool customMass = bodyObj.contains(QStringLiteral("useCustomMass"))
                        ? bodyObj.value(QStringLiteral("useCustomMass")).toBool(false)
                        : bodyObj.value(QStringLiteral("isCustomMassProps")).toBool(false);
                    if (expectedCount == 1 && !customMass && bodyObj.value(QStringLiteral("centerOfMass")).isObject())
                    {
                        ensureLeafCentroids();
                        if (!leafCentroids.isEmpty())
                        {
                            const QVector3D targetCom = vec3FromJson(bodyObj.value(QStringLiteral("centerOfMass")));
                            const bool currentMismatch = resolvedParts.isEmpty() ||
                                (leafCentroids.contains(resolvedParts.front()) &&
                                 (leafCentroids.value(resolvedParts.front()) - targetCom).length() > 1.0f);
                            if (currentMismatch)
                            {
                                int bestPid = -1;
                                float bestDist = 1.0f;
                                for (auto it = leafCentroids.constBegin(); it != leafCentroids.constEnd(); ++it)
                                {
                                    if (claimedLeafParts.contains(it.key()) &&
                                        (resolvedParts.isEmpty() || it.key() != resolvedParts.front()))
                                    {
                                        continue;
                                    }
                                    const float d = (it.value() - targetCom).length();
                                    if (d < bestDist)
                                    {
                                        bestDist = d;
                                        bestPid = it.key();
                                    }
                                }
                                if (bestPid > 0)
                                {
                                    if (!resolvedParts.isEmpty())
                                        claimedLeafParts.remove(resolvedParts.front());
                                    resolvedParts = {bestPid};
                                    claimedLeafParts.insert(bestPid);
                                }
                            }
                        }
                    }

                    // 优先级 4：无交换表时的原始 geoEntityIds 1-based / 节点号兜底
                    if (resolvedParts.isEmpty() && !idsArr.isEmpty())
                    {
                        for (int k = 0; k < idsArr.size(); ++k)
                        {
                            const int rawId = idsArr[k].toInt(-1);
                            int matched = -1;
                            if (rawId >= 1 && rawId <= leafNodeIds.size() && !claimedLeafParts.contains(leafNodeIds[rawId - 1]))
                                matched = leafNodeIds[rawId - 1];
                            else if (leafNodeSet.contains(rawId) && !claimedLeafParts.contains(rawId))
                                matched = rawId;
                            else if (rawId >= 1 && rawId <= leafNodeIds.size())
                                matched = leafNodeIds[rawId - 1];
                            if (matched > 0 && !resolvedParts.contains(matched))
                            {
                                resolvedParts.append(matched);
                                claimedLeafParts.insert(matched);
                            }
                        }
                    }

                    // 同步 useCustomMass 与 isCustomMassProps 双键及重映射后的 geoEntityIds/Names
                    bodyObj[QStringLiteral("isCustomMassProps")] = customMass;
                    bodyObj[QStringLiteral("useCustomMass")]     = customMass;
                    if (!resolvedParts.isEmpty())
                    {
                        QJsonArray outIds, outNames;
                        for (int pid : resolvedParts)
                        {
                            outIds.append(pid);
                            const auto* nd = m_host.assemblyDoc->node(static_cast<uint32_t>(pid));
                            outNames.append(nd ? nd->name : QStringLiteral("Part_%1").arg(pid));
                        }
                        bodyObj[QStringLiteral("geoEntityIds")]   = outIds;
                        bodyObj[QStringLiteral("geoEntityNames")] = outNames;
                        loaded.bodyPartBindings.insert(bodyId, resolvedParts);
                    }
                    bodies[bi] = bodyObj;
                }

                // 优先级 5（二阶段兜底）：对因原版重命名或稀疏部件 ID 尚未匹配到三维零件的运动体，按质心最近邻绑定剩余未认领叶零件
                {
                    const MxGeo::BBox3D sceneB = m_host.assemblyDoc->computeSceneWorldBounds(0.0f);
                    const float maxFallbackDist = std::max(30.0f, sceneB.isValid() ? sceneB.diagonal() * 0.25f : 120.0f);
                    for (int bi = 0; bi < bodies.size(); ++bi)
                    {
                        QJsonObject bodyObj = bodies[bi].toObject();
                        const int bodyId = bodyObj.value(QStringLiteral("id")).toInt(-1);
                        if (bodyId < 0 || loaded.bodyPartBindings.contains(bodyId))
                            continue;
                        if (!bodyObj.value(QStringLiteral("centerOfMass")).isObject())
                            continue;
                        ensureLeafCentroids();
                        const QVector3D targetCom = vec3FromJson(bodyObj.value(QStringLiteral("centerOfMass")));
                        int bestPid = -1;
                        float bestDist = maxFallbackDist;
                        for (auto it = leafCentroids.constBegin(); it != leafCentroids.constEnd(); ++it)
                        {
                            if (claimedLeafParts.contains(it.key()))
                                continue;
                            const float d = (it.value() - targetCom).length();
                            if (d < bestDist)
                            {
                                bestDist = d;
                                bestPid = it.key();
                            }
                        }
                        if (bestPid > 0)
                        {
                            claimedLeafParts.insert(bestPid);
                            const auto* nd = m_host.assemblyDoc->node(static_cast<uint32_t>(bestPid));
                            bodyObj[QStringLiteral("geoEntityIds")]   = QJsonArray{bestPid};
                            bodyObj[QStringLiteral("geoEntityNames")] = QJsonArray{nd ? nd->name : QStringLiteral("Part_%1").arg(bestPid)};
                            loaded.bodyPartBindings.insert(bodyId, QVector<int>{bestPid});
                            bodies[bi] = bodyObj;
                        }
                    }
                }

                md[QStringLiteral("bodies")] = bodies;
                loaded.root[QStringLiteral("motionData")] = md;
            }

            // 将算例 motionData.materials 与运动体材料属性同步注册至工程材料目录与绑定部件
            {
                const QJsonObject mdMatSync = loaded.root.value(QStringLiteral("motionData")).toObject();
                for (const auto& mv : mdMatSync.value(QStringLiteral("materials")).toArray())
                {
                    const QJsonObject mo = mv.toObject();
                    const QString mName = mo.value(QStringLiteral("name")).toString().trimmed();
                    if (mName.isEmpty())
                        continue;
                    MxGeo::CadMaterialInfo info = MxGeo::MxAssemblyDocument::lookupEngineeringMaterialByName(mName);
                    info.name = mName;
                    if (mo.contains(QStringLiteral("category")))
                        info.category = mo.value(QStringLiteral("category")).toString(info.category);
                    info.densityKgPerMm3  = mo.value(QStringLiteral("density")).toDouble(info.densityKgPerMm3);
                    info.youngModulusMPa  = mo.value(QStringLiteral("youngModulus")).toDouble(info.youngModulusMPa);
                    info.poissonRatio     = mo.value(QStringLiteral("poissonRatio")).toDouble(info.poissonRatio);
                    info.yieldStrengthMPa = mo.value(QStringLiteral("yieldStrength")).toDouble(info.yieldStrengthMPa);
                    info.materialDamping  = mo.value(QStringLiteral("materialDamping")).toDouble(info.materialDamping);
                    info.fromCadExplicit  = true;
                    if (const auto* ex = m_host.assemblyDoc->findMaterialByName(mName))
                        info.materialId = ex->materialId;
                    else
                        info.materialId = 0;
                    m_host.assemblyDoc->upsertProjectMaterial(info);
                }

                for (const auto& bv : mdMatSync.value(QStringLiteral("bodies")).toArray())
                {
                    const QJsonObject bo = bv.toObject();
                    const int bid = bo.value(QStringLiteral("id")).toInt(-1);
                    const QString inhMat = bo.value(QStringLiteral("inheritedMaterial")).toString(
                        bo.value(QStringLiteral("material")).toObject().value(QStringLiteral("name")).toString()).trimmed();
                    if (bid < 0 || inhMat.isEmpty())
                        continue;
                    const auto* catMat = m_host.assemblyDoc->findMaterialByName(inhMat);
                    uint32_t targetMatId = catMat ? catMat->materialId : 0u;
                    if (targetMatId == 0)
                    {
                        MxGeo::CadMaterialInfo info = MxGeo::MxAssemblyDocument::lookupEngineeringMaterialByName(
                            inhMat, bo.value(QStringLiteral("densityKgMm3")).toDouble(0.0));
                        info.name = inhMat;
                        info.fromCadExplicit = true;
                        targetMatId = m_host.assemblyDoc->upsertProjectMaterial(info);
                    }
                    if (targetMatId != 0)
                    {
                        std::vector<uint32_t> unstyledParts;
                        for (int pid : loaded.bodyPartBindings.value(bid))
                        {
                            if (const auto* nd = m_host.assemblyDoc->node(static_cast<uint32_t>(pid));
                                nd && !nd->isSubAssembly && !nd->material.fromCadExplicit)
                            {
                                unstyledParts.push_back(static_cast<uint32_t>(pid));
                            }
                        }
                        if (!unstyledParts.empty())
                            m_host.assemblyDoc->assignMaterialToNodes(targetMatId, unstyledParts);
                    }
                }
            }

            if (importedFreshCad || synthesizedProxyCad)
            {
                m_host.assemblyDoc->bumpRevision();
                MxRender::MxBgfxContext::instance().clearProtoGpuCache();
                MxRender::MxBgfxContext::instance().syncDocumentGpuCache(*m_host.assemblyDoc);
                if (m_host.primaryViewport)
                {
                    m_host.primaryViewport->renderSettings().explosionFactor = 0.0f;
                    m_host.primaryViewport->renderSettings().hasCustomRotationCenter = false;
                    m_host.primaryViewport->setRotationCenterMode(MxRender::RotationCenterMode::ModelCenter);
                    m_host.primaryViewport->fitAll();
                }
                if (m_host.secondaryViewport)
                {
                    m_host.secondaryViewport->renderSettings().explosionFactor = 0.0f;
                    m_host.secondaryViewport->renderSettings().hasCustomRotationCenter = false;
                    m_host.secondaryViewport->setRotationCenterMode(MxRender::RotationCenterMode::ModelCenter);
                    m_host.secondaryViewport->fitAll();
                }
            }
        }

        m_resultsByScenario.clear();
        m_inputsByScenario.clear();
        m_activeScenarioId = -1;
        m_hasSolvedResult = false;
        m_postPlaybackViewActive = false;
        m_modalPreviewActive = false;
        commitMotionDocument(std::move(loaded), QStringLiteral("导入多体模型"));

        // 若导入的模型包含内嵌体网格的自动柔性体，自动同步有限元体网格至三维视口以便直接查看
        for (const auto& fv : m_motionDoc.collection(QStringLiteral("autoFlexBodies")))
        {
            const QJsonObject fo = fv.toObject();
            if (fo.value(QStringLiteral("enabled")).toBool(true) &&
                !fo.value(QStringLiteral("mesh")).toObject().value(QStringLiteral("tetrahedra")).toArray().isEmpty())
            {
                generateAndPreviewAutoFlexMesh(fo.value(QStringLiteral("id")).toInt(-1), false);
            }
        }
        if (m_host.selectionState)
            m_host.selectionState->selectedHits.clear();
        syncViewportSymbolsAndPostFrame();

        const int leafCnt = m_host.assemblyDoc ? m_host.assemblyDoc->totalLeafInstanceCount() : 0;
        const int bodyCnt = m_motionDoc.collection(QStringLiteral("bodies")).size();
        const int jointCnt = m_motionDoc.collection(QStringLiteral("joints")).size();
        logMessage(QStringLiteral("多体工程 · 已导入 %1 · %2：%3 个三维几何部件，%4 个运动体，%5 个运动副")
                   .arg(inputFi.fileName(),
                        importedFreshCad ? QStringLiteral("已加载伴随 CAD 几何")
                                         : (synthesizedProxyCad ? QStringLiteral("已自动合成三维代理几何")
                                                                : QStringLiteral("已绑定当前工作区几何")))
                   .arg(leafCnt)
                   .arg(bodyCnt)
                   .arg(jointCnt));
        return true;
    }

    bool MxMotionWorkbench::exportMotionModelFile(const QString& filePath, QString* outError)
    {
        QString err;
        if (!MotionOcc::writeNativeMotionDocument(filePath, m_motionDoc, err, true))
        {
            if (outError) *outError = err;
            return false;
        }
        logMessage(QStringLiteral("[多体工程] 已导出 %1").arg(QFileInfo(filePath).fileName()));
        return true;
    }

    bool MxMotionWorkbench::activateScenarioResult(int scenarioId)
    {
        auto it = m_resultsByScenario.find(scenarioId);
        if (it == m_resultsByScenario.end())
            return false;
        m_activeScenarioId = scenarioId;
        m_lastResult = it->second;
        auto itIn = m_inputsByScenario.find(scenarioId);
        if (itIn != m_inputsByScenario.end())
            m_lastPreparedInput = itIn->second;
        m_hasSolvedResult = !m_lastResult.frames.empty();
        m_postPlaybackViewActive = m_hasSolvedResult;
        rebuildFlexEvaluatorsAndTrajectories();
        seekAnimationFrame(0);
        ensurePlotDockCreated();
        if (m_plotWidget && m_hasSolvedResult)
        {
            m_plotWidget->setNamedDocument(&m_motionDoc);
            if (m_latestHotspotReport.valid)
            {
                m_plotWidget->setResultData(
                    m_lastResult,
                    QStringLiteral("危险热点 #%1 · %2")
                        .arg(m_latestHotspotReport.resolvedNodeIndex + 1)
                        .arg(MxMotionCore::flexQuantityDisplayName(m_latestHotspotReport.quantity)),
                    m_latestHotspotReport.unit,
                    m_latestHotspotReport.timeSeriesSec,
                    m_latestHotspotReport.valueSeries);
            }
            else
            {
                m_plotWidget->setResultData(m_lastResult);
            }
            if (m_plotDock)
            {
                m_plotDock->toggleView(true);
                if (auto* area = m_plotDock->dockAreaWidget())
                    area->setCurrentDockWidget(m_plotDock);
                m_plotDock->raise();
            }
        }
        return true;
    }

    QString MxMotionWorkbench::computeEntityValidationIssue(const QString& collection, const QJsonObject& row) const
    {
        if (!row.value(QStringLiteral("enabled")).toBool(true))
            return {};
        auto hasEntity = [this](const QString& col, int id) -> bool {
            return id >= 0 && !m_motionDoc.entity(col, id).isEmpty();
        };

        if (collection == QLatin1String("bodies"))
        {
            const int bid = row.value(QStringLiteral("id")).toInt(-1);
            const bool customMass = row.contains(QStringLiteral("useCustomMass"))
                ? row.value(QStringLiteral("useCustomMass")).toBool(false)
                : row.value(QStringLiteral("isCustomMassProps")).toBool(false);
            const bool fixed = row.value(QStringLiteral("isFixed")).toBool(false);
            if (!fixed && !customMass && m_motionDoc.bodyPartBindings.value(bid).isEmpty())
                return QStringLiteral("未分配三维几何部件且未开启自定义质量属性");
            if (!fixed && row.value(QStringLiteral("mass")).toDouble(0.0) <= 0.0 && customMass)
                return QStringLiteral("自定义质量必须大于 0 kg");
        }
        else if (collection == QLatin1String("autoFlexBodies"))
        {
            const int tb = row.value(QStringLiteral("targetBodyId")).toInt(-1);
            if (!hasEntity(QStringLiteral("bodies"), tb))
                return QStringLiteral("未关联有效的目标运动体");
        }
        else if (collection == QLatin1String("importedMnfBodies"))
        {
            const int tb = row.value(QStringLiteral("targetBodyId")).toInt(-1);
            if (!hasEntity(QStringLiteral("bodies"), tb))
                return QStringLiteral("未关联有效的目标运动体");
            if (row.value(QStringLiteral("mnfFile")).toString().trimmed().isEmpty())
                return QStringLiteral("尚未选择 MNF 模态中性文件路径");
        }
        else if (collection == QLatin1String("joints"))
        {
            const int ab = row.value(QStringLiteral("actionBodyId")).toInt(-1);
            const int bb = row.value(QStringLiteral("baseBodyId")).toInt(-1);
            if (!hasEntity(QStringLiteral("bodies"), ab))
                return QStringLiteral("运动副作用体缺失或已被删除");
            if (bb >= 0 && !hasEntity(QStringLiteral("bodies"), bb))
                return QStringLiteral("运动副基座体已被删除");
            if (ab == bb)
                return QStringLiteral("运动副作用体与基座体不能为同一构件");
        }
        else if (collection == QLatin1String("couplings"))
        {
            const int j1 = row.value(QStringLiteral("firstJointId")).toInt(-1);
            const int j2 = row.value(QStringLiteral("secondJointId")).toInt(-1);
            if (!hasEntity(QStringLiteral("joints"), j1) || !hasEntity(QStringLiteral("joints"), j2))
                return QStringLiteral("耦合副关联的运动副缺失");
        }
        else if (collection == QLatin1String("drives"))
        {
            const int tj = row.value(QStringLiteral("targetJointId")).toInt(-1);
            if (!hasEntity(QStringLiteral("joints"), tj))
                return QStringLiteral("驱动未绑定有效的目标运动副");
        }
        else if (collection == QLatin1String("controllers"))
        {
            const int td = row.value(QStringLiteral("targetDriveId")).toInt(-1);
            if (!hasEntity(QStringLiteral("drives"), td))
                return QStringLiteral("PID 控制器未绑定有效被控驱动");
        }
        else if (collection == QLatin1String("sensors"))
        {
            const QString st = row.value(QStringLiteral("sensorType")).toString();
            if (st == QLatin1String("Distance"))
            {
                const int bA = row.value(QStringLiteral("pointA")).toObject().value(QStringLiteral("bodyId"))
                                   .toInt(row.value(QStringLiteral("targetBodyId")).toInt(-1));
                const int bB = row.value(QStringLiteral("pointB")).toObject().value(QStringLiteral("bodyId"))
                                   .toInt(row.value(QStringLiteral("referenceBodyId")).toInt(-1));
                if (!hasEntity(QStringLiteral("bodies"), bA) || (bB >= 0 && !hasEntity(QStringLiteral("bodies"), bB)))
                    return QStringLiteral("测距传感器未绑定有效的两端测量运动体");
            }
            else if ((st.startsWith(QLatin1String("Body")) || st == QLatin1String("Angle")) &&
                     !hasEntity(QStringLiteral("bodies"), row.value(QStringLiteral("targetBodyId")).toInt(row.value(QStringLiteral("bodyAId")).toInt(-1))))
            {
                return QStringLiteral("传感器未绑定有效的测量运动体");
            }
            if (st == QLatin1String("JointReaction") && !hasEntity(QStringLiteral("joints"), row.value(QStringLiteral("targetJointId")).toInt(-1)))
                return QStringLiteral("传感器未绑定有效的目标运动副");
            if (st == QLatin1String("DriveActuation") && !hasEntity(QStringLiteral("drives"), row.value(QStringLiteral("targetDriveId")).toInt(-1)))
                return QStringLiteral("传感器未绑定有效的目标驱动");
        }
        else if (collection == QLatin1String("hydraulicComponents"))
        {
            const QString ct = row.value(QStringLiteral("componentType")).toString();
            if (ct != QLatin1String("Accumulator"))
            {
                const int nA = row.value(QStringLiteral("nodeAId")).toInt(row.value(QStringLiteral("portPNodeId")).toInt(-2));
                const int nB = row.value(QStringLiteral("nodeBId")).toInt(row.value(QStringLiteral("portANodeId")).toInt(-2));
                if ((nA == -1) || (nB == -1))
                    return QStringLiteral("液压元件存在悬空未连接的液压节点端口");
            }
        }
        return {};
    }

    bool MxMotionWorkbench::renameMotionEntity(const QString& collection, int id, const QString& newName, QString* outError)
    {
        const QString trimmed = newName.trimmed();
        if (trimmed.isEmpty())
        {
            if (outError) *outError = QStringLiteral("对象名称不能为空。");
            return false;
        }
        QJsonObject target = m_motionDoc.entity(collection, id);
        if (target.isEmpty())
        {
            if (outError) *outError = QStringLiteral("未找到目标多体对象。");
            return false;
        }
        for (const auto& v : m_motionDoc.collection(collection))
        {
            const QJsonObject o = v.toObject();
            if (o.value(QStringLiteral("id")).toInt(-1) == id)
                continue;
            if (o.value(QStringLiteral("name")).toString().trimmed().compare(trimmed, Qt::CaseInsensitive) == 0)
            {
                if (outError) *outError = QStringLiteral("同分组内已存在同名对象 %1，请使用不重复的名称。").arg(trimmed);
                return false;
            }
        }
        target[QStringLiteral("name")] = trimmed;
        upsertMotionEntityLive(collection, target, QStringLiteral("重命名 %1").arg(trimmed));
        return true;
    }

    int MxMotionWorkbench::cloneMotionEntity(const QString& collection, int id, bool openPanel)
    {
        MotionOcc::NativeMotionDocument next = m_motionDoc;
        QJsonObject copyRow = next.entity(collection, id);
        if (copyRow.isEmpty())
            return -1;

        const int newId = MxMotionCore::MxNextMotionBridge::allocateEntityId(next, collection);
        copyRow[QStringLiteral("id")] = newId;

        const QString baseName = copyRow.value(QStringLiteral("name")).toString(collection);
        QSet<QString> usedNames;
        for (const auto& v : next.collection(collection))
            usedNames.insert(v.toObject().value(QStringLiteral("name")).toString().trimmed().toLower());

        QString candidate = baseName + QStringLiteral("_副本");
        int suffix = 2;
        while (usedNames.contains(candidate.toLower()))
            candidate = QStringLiteral("%1_副本_%2").arg(baseName).arg(suffix++);
        copyRow[QStringLiteral("name")] = candidate;

        // 防止克隆运动体时与原运动体争抢同一几何部件绑定；防止克隆柔性体时在同一刚体上双重叠加模态
        if (collection == QLatin1String("bodies"))
        {
            copyRow[QStringLiteral("useCustomMass")] = true;
            copyRow[QStringLiteral("isCustomMassProps")] = true;
        }
        else if (collection == QLatin1String("autoFlexBodies") || collection == QLatin1String("importedMnfBodies"))
            copyRow[QStringLiteral("enabled")] = false;

        MxMotionCore::MxNextMotionBridge::upsertEntity(next, collection, copyRow);
        commitMotionDocument(std::move(next), QStringLiteral("复制 %1").arg(candidate));
        if (openPanel)
            openEntityEditorPanel(collection, newId);
        return newId;
    }

    bool MxMotionWorkbench::deleteMotionEntityWithCleanup(const QString& collection, int id)
    {
        MotionOcc::NativeMotionDocument next = m_motionDoc;
        if (!MxMotionCore::MxNextMotionBridge::removeEntity(next, collection, id))
            return false;

        if (collection == QLatin1String("bodies"))
        {
            next.bodyPartBindings.remove(id);
            for (const QString& flexCol : {QStringLiteral("autoFlexBodies"), QStringLiteral("importedMnfBodies")})
            {
                const QJsonArray arr = next.collection(flexCol);
                for (const auto& v : arr)
                {
                    QJsonObject fo = v.toObject();
                    if (fo.value(QStringLiteral("targetBodyId")).toInt(-1) == id)
                    {
                        fo[QStringLiteral("targetBodyId")] = -1;
                        fo[QStringLiteral("enabled")] = false;
                        MxMotionCore::MxNextMotionBridge::upsertEntity(next, flexCol, fo);
                    }
                }
            }
            for (const auto& v : next.collection(QStringLiteral("joints")))
            {
                QJsonObject jo = v.toObject();
                bool touched = false;
                if (jo.value(QStringLiteral("actionBodyId")).toInt(-1) == id) { jo[QStringLiteral("actionBodyId")] = -1; jo[QStringLiteral("enabled")] = false; touched = true; }
                if (jo.value(QStringLiteral("baseBodyId")).toInt(-1) == id)   { jo[QStringLiteral("baseBodyId")] = -1; touched = true; }
                if (touched) MxMotionCore::MxNextMotionBridge::upsertEntity(next, QStringLiteral("joints"), jo);
            }
        }
        else if (collection == QLatin1String("joints"))
        {
            for (const auto& v : next.collection(QStringLiteral("drives")))
            {
                QJsonObject dro = v.toObject();
                if (dro.value(QStringLiteral("targetJointId")).toInt(-1) == id)
                {
                    dro[QStringLiteral("targetJointId")] = -1;
                    dro[QStringLiteral("enabled")] = false;
                    MxMotionCore::MxNextMotionBridge::upsertEntity(next, QStringLiteral("drives"), dro);
                }
            }
        }
        else if (collection == QLatin1String("drives"))
        {
            for (const auto& v : next.collection(QStringLiteral("controllers")))
            {
                QJsonObject co = v.toObject();
                if (co.value(QStringLiteral("targetDriveId")).toInt(-1) == id)
                {
                    co[QStringLiteral("targetDriveId")] = -1;
                    co[QStringLiteral("enabled")] = false;
                    MxMotionCore::MxNextMotionBridge::upsertEntity(next, QStringLiteral("controllers"), co);
                }
            }
        }
        else if (collection == QLatin1String("scenarios"))
        {
            m_resultsByScenario.erase(id);
            m_inputsByScenario.erase(id);
            if (m_activeScenarioId == id)
                m_activeScenarioId = -1;
        }

        if (auto* ph = MechCommon::panelHostRef())
            ph->unEditInfoWindow();
        commitMotionDocument(std::move(next), QStringLiteral("删除多体对象"));
        return true;
    }

    bool MxMotionWorkbench::switchBodyFlexCouplingState(int bodyId, bool enableFlex)
    {
        if (bodyId < 0)
            return false;
        if (!enableFlex)
        {
            MotionOcc::NativeMotionDocument next = m_motionDoc;
            bool changed = false;
            for (const QString& flexCol : {QStringLiteral("autoFlexBodies"), QStringLiteral("importedMnfBodies")})
            {
                for (const auto& v : next.collection(flexCol))
                {
                    QJsonObject fo = v.toObject();
                    if (fo.value(QStringLiteral("targetBodyId")).toInt(-1) == bodyId &&
                        fo.value(QStringLiteral("enabled")).toBool(true))
                    {
                        fo[QStringLiteral("enabled")] = false;
                        MxMotionCore::MxNextMotionBridge::upsertEntity(next, flexCol, fo);
                        changed = true;
                    }
                }
            }
            if (changed)
                commitMotionDocument(std::move(next), QStringLiteral("切换为刚体构件"));
            return changed;
        }

        int existingAutoId = -1;
        for (const auto& fv : m_motionDoc.collection(QStringLiteral("autoFlexBodies")))
        {
            if (fv.toObject().value(QStringLiteral("targetBodyId")).toInt(-1) == bodyId)
            {
                existingAutoId = fv.toObject().value(QStringLiteral("id")).toInt(-1);
                break;
            }
        }
        if (existingAutoId < 0)
        {
            const QJsonObject bodyEntity = m_motionDoc.entity(QStringLiteral("bodies"), bodyId);
            const QString bName = bodyEntity.value(QStringLiteral("name")).toString(QStringLiteral("运动体"));
            QJsonObject newFlex = buildDefaultEntityObject(QStringLiteral("autoFlexBodies"), QString());
            newFlex[QStringLiteral("name")] = QStringLiteral("%1_柔性体").arg(bName);
            newFlex[QStringLiteral("targetBodyId")] = bodyId;
            const double recSz = recommendAutoFlexElementSize(bodyId);
            newFlex[QStringLiteral("elementSize")] = recSz;
            newFlex[QStringLiteral("meshSize")]    = recSz;
            // 若目标构件携带 CAD 导入的真实材料物性（弹性模量 / 泊松比 / 密度），直接继承覆盖默认结构钢参数
            if (bodyEntity.value(QStringLiteral("material")).isObject())
            {
                const QJsonObject bMat = bodyEntity.value(QStringLiteral("material")).toObject();
                newFlex[QStringLiteral("material")] = bMat;
                if (bodyEntity.contains(QStringLiteral("materialId")))
                    newFlex[QStringLiteral("materialId")] = bodyEntity.value(QStringLiteral("materialId"));
                if (bMat.contains(QStringLiteral("youngModulus")))
                    newFlex[QStringLiteral("youngModulus")] = bMat.value(QStringLiteral("youngModulus"));
                if (bMat.contains(QStringLiteral("poissonRatio")))
                    newFlex[QStringLiteral("poissonRatio")] = bMat.value(QStringLiteral("poissonRatio"));
                if (bMat.contains(QStringLiteral("density")))
                    newFlex[QStringLiteral("density")] = bMat.value(QStringLiteral("density"));
            }
            MotionOcc::NativeMotionDocument next = m_motionDoc;
            existingAutoId = MxMotionCore::MxNextMotionBridge::upsertEntity(next, QStringLiteral("autoFlexBodies"), newFlex);
            enforceFlexBodyMutualExclusion(next, QStringLiteral("autoFlexBodies"), existingAutoId, bodyId);
            commitMotionDocument(std::move(next), QStringLiteral("切换构件为自动柔性体"));
        }
        else
        {
            QJsonObject fo = m_motionDoc.entity(QStringLiteral("autoFlexBodies"), existingAutoId);
            fo[QStringLiteral("enabled")] = true;
            upsertMotionEntityLive(QStringLiteral("autoFlexBodies"), fo, QStringLiteral("启用自动柔性体"));
        }
        generateAndPreviewAutoFlexMesh(existingAutoId, false);
        return true;
    }

    bool MxMotionWorkbench::handleMotionTreeKeyShortcut(QTreeWidgetItem* item, int qtKey)
    {
        if (!item)
            return false;
        const QString col = item->data(0, kMotionTreeCollectionRole).toString();
        const QVariant idVar = item->data(0, kMotionTreeEntityIdRole);
        const int id = idVar.isValid() ? idVar.toInt() : -1;
        if (col.isEmpty() || col.startsWith(QLatin1String("__")) || id < 0)
            return false;

        if (qtKey == Qt::Key_F2)
        {
            const QString curName = m_motionDoc.entity(col, id).value(QStringLiteral("name")).toString();
            bool ok = false;
            const QString newName = QInputDialog::getText(
                m_host.mainWindow, QStringLiteral("重命名对象"), QStringLiteral("请输入新名称:"),
                QLineEdit::Normal, curName, &ok).trimmed();
            if (ok && !newName.isEmpty() && newName != curName)
            {
                QString err;
                if (!renameMotionEntity(col, id, newName, &err))
                    MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("重命名提示"), err);
            }
            return true;
        }
        if (qtKey == Qt::Key_Delete)
        {
            return deleteMotionEntityWithCleanup(col, id);
        }
        return false;
    }

    void MxMotionWorkbench::populateMotionTreeNodes(QTreeWidgetItem* rootItem, const QString& textFilter, int sortMode)
    {
        if (!rootItem)
            return;

        constexpr int kTreeHasCheckRole = Qt::UserRole + 2;
        constexpr int kTreeCheckValRole = Qt::UserRole + 3;
        constexpr int kTreeBadgeRole    = Qt::UserRole + 4;

        struct GroupDef
        {
            QString folderKey;
            QString title;
            QString iconKey;
            QStringList collections;
            bool alwaysShow;
        };
        static const std::vector<GroupDef> kGroups = {
            {QStringLiteral("__folder_bodies__"),      QStringLiteral("运动体"),         QStringLiteral("bodies"),              {QStringLiteral("bodies")}, true},
            {QStringLiteral("__folder_flex__"),        QStringLiteral("柔性体"),         QStringLiteral("autoFlexBodies"),      {QStringLiteral("autoFlexBodies"), QStringLiteral("importedMnfBodies")}, true},
            {QStringLiteral("__folder_joints__"),      QStringLiteral("运动副"),         QStringLiteral("joints"),              {QStringLiteral("joints")}, true},
            {QStringLiteral("__folder_couplings__"),   QStringLiteral("耦合副"),         QStringLiteral("couplings"),           {QStringLiteral("couplings")}, true},
            {QStringLiteral("__folder_drives__"),      QStringLiteral("驱动"),           QStringLiteral("drives"),              {QStringLiteral("drives"), QStringLiteral("bodyDrives")}, true},
            {QStringLiteral("__folder_springs__"),     QStringLiteral("弹簧"),           QStringLiteral("springs"),             {QStringLiteral("springs")}, true},
            {QStringLiteral("__folder_forces__"),      QStringLiteral("力元"),           QStringLiteral("forceElements"),       {QStringLiteral("vectorForces"), QStringLiteral("scalarForces"), QStringLiteral("scalarTorques"), QStringLiteral("threePointForces"), QStringLiteral("threePointTorques"), QStringLiteral("softStops"), QStringLiteral("tensionCables")}, true},
            {QStringLiteral("__folder_sensors__"),     QStringLiteral("传感器"),         QStringLiteral("sensors"),             {QStringLiteral("sensors")}, true},
            {QStringLiteral("__folder_controllers__"), QStringLiteral("控制器"),         QStringLiteral("controllers"),         {QStringLiteral("controllers")}, true},
            {QStringLiteral("__folder_markers__"),     QStringLiteral("标记点"),         QStringLiteral("markers"),             {QStringLiteral("markers")}, true},
            {QStringLiteral("__folder_contacts__"),    QStringLiteral("接触"),           QStringLiteral("contacts"),            {QStringLiteral("contacts")}, true},
            {QStringLiteral("__folder_ctrlinputs__"),  QStringLiteral("控制输入"),       QStringLiteral("controlInputs"),       {QStringLiteral("controlInputs")}, true},

            // 机电液多物理场与一维联合模型分组
            {QStringLiteral("__folder_mp_hyd_cyl__"),  QStringLiteral("液压缸"),         QStringLiteral("hydraulicCylinders"),  {QStringLiteral("hydraulicCylinders")}, false},
            {QStringLiteral("__folder_mp_hyd_mot__"),  QStringLiteral("液压马达"),       QStringLiteral("hydraulicMotors"),     {QStringLiteral("hydraulicMotors")}, false},
            {QStringLiteral("__folder_mp_hyd_node__"), QStringLiteral("液压节点"),       QStringLiteral("hydraulicNodes"),      {QStringLiteral("hydraulicNodes")}, false},
            {QStringLiteral("__folder_mp_hyd_comp__"), QStringLiteral("液压元件"),       QStringLiteral("hydraulicComponents"), {QStringLiteral("hydraulicComponents")}, false},
            {QStringLiteral("__folder_mp_elec_mot__"), QStringLiteral("伺服电机"),       QStringLiteral("electricMotors"),      {QStringLiteral("electricMotors")}, false},
            {QStringLiteral("__folder_mp_supply__"),   QStringLiteral("直流电源"),       QStringLiteral("powerSupplies"),       {QStringLiteral("powerSupplies")}, false},
            {QStringLiteral("__folder_mp_inverter__"), QStringLiteral("伺服逆变器"),     QStringLiteral("inverters"),           {QStringLiteral("inverters")}, false},
            {QStringLiteral("__folder_mp_eha__"),      QStringLiteral("电液作动器 EHA"), QStringLiteral("ehaActuators"),        {QStringLiteral("ehaActuators")}, false},
            {QStringLiteral("__folder_mp_ema__"),      QStringLiteral("机电作动器 EMA"), QStringLiteral("emaActuators"),        {QStringLiteral("emaActuators")}, false},
            {QStringLiteral("__folder_cosim_1d__"),    QStringLiteral("一维联合模型"),   QStringLiteral("electroExports"),      {QStringLiteral("electroImports"), QStringLiteral("electroExports")}, false},

            {QStringLiteral("__folder_scenarios__"),   QStringLiteral("求解方案"),       QStringLiteral("scenarios"),           {QStringLiteral("scenarios")}, true}
        };

        // 统计当前处于激活态的柔性体宿主刚体集合，便于在“运动体”节点上直观标注 [柔]
        QSet<int> flexCoupledBodyIds;
        for (const QString& flexCol : {QStringLiteral("autoFlexBodies"), QStringLiteral("importedMnfBodies")})
        {
            for (const auto& v : m_motionDoc.collection(flexCol))
            {
                const QJsonObject fo = v.toObject();
                if (fo.value(QStringLiteral("enabled")).toBool(true))
                    flexCoupledBodyIds.insert(fo.value(QStringLiteral("targetBodyId")).toInt(-1));
            }
        }

        struct PendingRow
        {
            QString col;
            QJsonObject row;
            int id = -1;
            QString rawName;
        };

        for (const auto& g : kGroups)
        {
            std::vector<PendingRow> entries;
            for (const QString& col : g.collections)
            {
                for (const auto& v : m_motionDoc.collection(col))
                {
                    const QJsonObject row = v.toObject();
                    const int id = row.value(QStringLiteral("id")).toInt(-1);
                    const QString rawName = row.value(QStringLiteral("name")).toString(QStringLiteral("%1_%2").arg(col).arg(id));
                    if (!textFilter.isEmpty() && !rawName.contains(textFilter, Qt::CaseInsensitive))
                        continue;
                    entries.push_back({col, row, id, rawName});
                }
            }

            if (!textFilter.isEmpty() && entries.empty())
                continue;
            if (!g.alwaysShow && entries.empty())
                continue;

            if (sortMode == 1 || sortMode == 2)
            {
                std::sort(entries.begin(), entries.end(), [sortMode](const PendingRow& a, const PendingRow& b) {
                    const int cmp = QString::localeAwareCompare(a.rawName, b.rawName);
                    return (sortMode == 1) ? (cmp < 0) : (cmp > 0);
                });
            }

            auto* folder = new QTreeWidgetItem(rootItem);
            folder->setText(0, g.title);
            folder->setIcon(0, MotionOcc::TreeIcons::item(g.iconKey));
            folder->setData(0, kMotionTreeCollectionRole, g.folderKey);
            folder->setData(0, kMotionTreeEntityIdRole, -1);
            if (!entries.empty())
                folder->setData(0, kTreeBadgeRole, QString::number(entries.size()));

            for (const auto& e : entries)
            {
                const bool enabled = e.row.value(QStringLiteral("enabled")).toBool(true);
                QString displayLabel = e.rawName;
                if (e.col == QLatin1String("bodies"))
                {
                    if (e.row.value(QStringLiteral("isFixed")).toBool(false))
                        displayLabel += QStringLiteral(" [固定]");
                    else if (flexCoupledBodyIds.contains(e.id))
                        displayLabel += QStringLiteral(" [柔性]");
                }
                if (!enabled)
                    displayLabel += QStringLiteral(" [已停用]");

                auto* child = new QTreeWidgetItem(folder);
                child->setText(0, displayLabel);
                child->setIcon(0, MotionOcc::TreeIcons::entity(e.col, e.row));
                child->setData(0, kMotionTreeCollectionRole, e.col);
                child->setData(0, kMotionTreeEntityIdRole, e.id);

                const QString warnIssue = computeEntityValidationIssue(e.col, e.row);
                if (!warnIssue.isEmpty())
                {
                    child->setData(0, kMotionTreeWarnTextRole, warnIssue);
                    child->setToolTip(0, QStringLiteral("参数待完善：%1").arg(warnIssue));
                }

                if (e.col != QLatin1String("scenarios"))
                {
                    child->setData(0, kTreeHasCheckRole, true);
                    child->setData(0, kTreeCheckValRole, enabled);
                }
                if (!enabled)
                    child->setForeground(0, QColor(148, 163, 184));

                // 对齐原版模型树：每个求解方案下常驻挂载“动画回放”、“结果曲线”、“载荷与工况导出”三项子节点
                if (e.col == QLatin1String("scenarios"))
                {
                    const bool solvedThis = hasScenarioSolvedResult(e.id);
                    if (solvedThis)
                        child->setData(0, kTreeBadgeRole, (m_activeScenarioId == e.id) ? QStringLiteral("当前结果") : QStringLiteral("已求解"));

                    auto* animItem = new QTreeWidgetItem(child);
                    animItem->setText(0, QStringLiteral("运动动画与云图"));
                    animItem->setIcon(0, MotionOcc::TreeIcons::item(QStringLiteral("animation")));
                    animItem->setData(0, kMotionTreeCollectionRole, QStringLiteral("__post_animation__"));
                    animItem->setData(0, kMotionTreeEntityIdRole, e.id);
                    if (!solvedThis) animItem->setForeground(0, QColor(148, 163, 184));

                    auto* curveItem = new QTreeWidgetItem(child);
                    curveItem->setText(0, QStringLiteral("结果响应曲线"));
                    curveItem->setIcon(0, MotionOcc::TreeIcons::item(QStringLiteral("curves")));
                    curveItem->setData(0, kMotionTreeCollectionRole, QStringLiteral("__post_curves__"));
                    curveItem->setData(0, kMotionTreeEntityIdRole, e.id);
                    if (!solvedThis) curveItem->setForeground(0, QColor(148, 163, 184));

                    auto* expItem = new QTreeWidgetItem(child);
                    expItem->setText(0, QStringLiteral("载荷与工况导出"));
                    expItem->setIcon(0, motionIcon("Motion/fea_mxsim.svg"));
                    expItem->setData(0, kMotionTreeCollectionRole, QStringLiteral("__post_export__"));
                    expItem->setData(0, kMotionTreeEntityIdRole, e.id);
                    if (!solvedThis) expItem->setForeground(0, QColor(148, 163, 184));

                    child->setExpanded(solvedThis || entries.size() == 1);
                }
            }
            folder->setExpanded(!entries.empty());
        }
    }

    bool MxMotionWorkbench::toggleMotionTreeItemEnabled(QTreeWidgetItem* item)
    {
        if (!item)
            return false;
        const QString col = item->data(0, kMotionTreeCollectionRole).toString();
        const QVariant idVar = item->data(0, kMotionTreeEntityIdRole);
        const int id      = idVar.isValid() ? idVar.toInt() : -1;
        if (col.isEmpty() || col.startsWith(QLatin1String("__")) || id < 0)
            return false;

        QJsonObject row = m_motionDoc.entity(col, id);
        if (row.isEmpty())
            return false;
        const bool nextEn = !row.value(QStringLiteral("enabled")).toBool(true);
        row[QStringLiteral("enabled")] = nextEn;
        upsertMotionEntityLive(col, row, nextEn ? QStringLiteral("启用多体对象") : QStringLiteral("停用多体对象"));
        if (col == QLatin1String("autoFlexBodies") && nextEn)
            generateAndPreviewAutoFlexMesh(id, false);
        return true;
    }

    bool MxMotionWorkbench::handleMotionTreeItemClicked(QTreeWidgetItem* item)
    {
        if (!item)
            return false;
        const QString col = item->data(0, kMotionTreeCollectionRole).toString();
        if (col.isEmpty())
            return false;
        const QVariant idVar = item->data(0, kMotionTreeEntityIdRole);
        const int id = idVar.isValid() ? idVar.toInt() : -1;

        // 当参数面板中有处于激活态的运动体拾取控件（单选或复选）时，单击模型树【运动体】节点直接选体而不关闭当前面板
        if (col == QLatin1String("bodies") && id >= 0)
        {
            if (MxMotionBodyPickerWidget::tryDispatchTreeBodyPick(
                    MxUi::MxPickTargetHub::instance().activeOwner(), id))
            {
                return true;
            }
        }

        auto switchRibbon = [this](const QString& tabTitle) {
            if (m_ribbonHost && !tabTitle.isEmpty())
                m_ribbonHost->switchToPage(tabTitle);
        };

        auto tabForCollectionOrFolder = [](const QString& key) -> QString {
            if (key == QLatin1String("bodies") || key == QLatin1String("markers") ||
                key == QLatin1String("__folder_bodies__") || key == QLatin1String("__folder_markers__"))
                return QStringLiteral("体定义");
            if (key == QLatin1String("autoFlexBodies") || key == QLatin1String("importedMnfBodies") ||
                key == QLatin1String("__folder_flex__"))
                return QStringLiteral("柔性体");
            if (key == QLatin1String("joints") || key == QLatin1String("couplings") ||
                key == QLatin1String("__folder_joints__") || key == QLatin1String("__folder_couplings__"))
                return QStringLiteral("运动副与约束");
            if (key == QLatin1String("drives") || key == QLatin1String("bodyDrives") ||
                key == QLatin1String("__folder_drives__"))
                return QStringLiteral("驱动");
            if (key == QLatin1String("springs") || key == QLatin1String("vectorForces") ||
                key == QLatin1String("scalarForces") || key == QLatin1String("scalarTorques") ||
                key == QLatin1String("threePointForces") || key == QLatin1String("threePointTorques") ||
                key == QLatin1String("softStops") || key == QLatin1String("tensionCables") ||
                key == QLatin1String("contacts") ||
                key == QLatin1String("__folder_springs__") || key == QLatin1String("__folder_forces__") ||
                key == QLatin1String("__folder_contacts__"))
                return QStringLiteral("连接与力元");
            if (key == QLatin1String("sensors") || key == QLatin1String("controllers") ||
                key == QLatin1String("controlInputs") ||
                key == QLatin1String("__folder_sensors__") || key == QLatin1String("__folder_controllers__") ||
                key == QLatin1String("__folder_ctrlinputs__"))
                return QStringLiteral("传感与控制");
            if (key.startsWith(QLatin1String("hydraulic")) || key == QLatin1String("electricMotors") ||
                key == QLatin1String("powerSupplies") || key == QLatin1String("inverters") ||
                key == QLatin1String("ehaActuators") || key == QLatin1String("emaActuators") ||
                key == QLatin1String("electroImports") || key == QLatin1String("electroExports") ||
                key.startsWith(QLatin1String("__folder_mp_")) || key == QLatin1String("__folder_multiphysics__") ||
                key == QLatin1String("__folder_cosim_1d__"))
                return QStringLiteral("机电液");
            if (key == QLatin1String("scenarios") || key == QLatin1String("__folder_scenarios__"))
                return QStringLiteral("求解");
            return QString();
        };

        // 1) 单击一级分组文件夹：对标原版 mTreeView + MotionTreeContributor::handleSingleClick
        //    收起当前编辑面板 -> 自动切换至该领域顶部功能区页签 -> 预览该分组三维符号或全部激活柔性体有限元网格
        if (col.startsWith(QLatin1String("__folder_")))
        {
            enterPreProcessingViewportMode();
            if (auto* ph = MechCommon::panelHostRef())
                ph->unEditInfoWindow();
            m_activeTreeFolderKey = col;
            highlightBodyPartsInViewport({}, true);
            switchRibbon(tabForCollectionOrFolder(col));
            if (col == QLatin1String("__folder_flex__"))
            {
                for (const auto& fv : m_motionDoc.collection(QStringLiteral("autoFlexBodies")))
                {
                    const QJsonObject fo = fv.toObject();
                    if (fo.value(QStringLiteral("enabled")).toBool(true))
                        generateAndPreviewAutoFlexMesh(fo.value(QStringLiteral("id")).toInt(-1), false);
                }
            }
            syncViewportSymbolsAndPostFrame();
            return true;
        }

        // 2) 单击求解结果叶子节点（自动激活该方案结果，且准确路由至动画云图 / 左侧曲线分析面板+底部曲线窗 / 结构特征载荷与网格交换面板！）
        if (col == QLatin1String("__post_animation__"))
        {
            if (id >= 0 && m_activeScenarioId != id && hasScenarioSolvedResult(id))
                activateScenarioResult(id);
            switchRibbon(QStringLiteral("运动结果"));
            openAnimationAndContourPanel(false);
            return true;
        }
        if (col == QLatin1String("__post_curves__"))
        {
            if (id >= 0 && m_activeScenarioId != id && hasScenarioSolvedResult(id))
                activateScenarioResult(id);
            switchRibbon(QStringLiteral("运动结果"));
            showCurvePlotDock(false);
            openCurveConfigPanel(id);
            return true;
        }
        if (col == QLatin1String("__post_export__"))
        {
            if (id >= 0 && m_activeScenarioId != id && hasScenarioSolvedResult(id))
                activateScenarioResult(id);
            switchRibbon(QStringLiteral("运动结果"));
            openLoadExportPanel(-1);
            return true;
        }

        if (col == QLatin1String("scenarios") && id >= 0)
            m_activeScenarioId = id;

        // 3) 单击多体 / 柔性体 / 机电液实体节点：
        //    切回前处理视口态 -> 切换对应功能区页签 -> 若为自动柔性体立即确保并显示其四面体有限元网格与耦合蜘蛛束 -> 打开即时生效参数面板
        m_activeTreeFolderKey.clear();
        enterPreProcessingViewportMode();
        switchRibbon(tabForCollectionOrFolder(col));
        if (col == QLatin1String("autoFlexBodies"))
            generateAndPreviewAutoFlexMesh(id, false);
        openEntityEditorPanel(col, id);
        return true;
    }

    void MxMotionWorkbench::notifyNonMotionTreeSelected()
    {
        m_activeEditCollection.clear();
        m_activeEditEntityId = -1;
        m_activeTreeFolderKey = QStringLiteral("__non_motion__");
        syncViewportSymbolsAndPostFrame();
    }

    bool MxMotionWorkbench::handleMotionTreeItemDoubleClicked(QTreeWidgetItem* item)
    {
        if (!item)
            return false;
        const QString col = item->data(0, kMotionTreeCollectionRole).toString();
        if (col.isEmpty())
            return false;
        const QVariant idVar = item->data(0, kMotionTreeEntityIdRole);
        const int id = idVar.isValid() ? idVar.toInt() : -1;

        // 1:1 对标原版 MotionTreeContributor::handleDoubleClick (MotionExtensionPlugin.cpp:2026-2051)：
        // - 双击自动柔性体节点：确保体网格并直接打开固有模态振型检查器
        // - 双击导入 MNF 节点：打开 MNF 文件与模态设置
        // - 双击任意机电液分组或元件节点：直接弹出二维交互机电液回路原理图并在图中居中高亮该元件
        if (col == QLatin1String("autoFlexBodies") && id >= 0)
        {
            generateAndPreviewAutoFlexMesh(id, false);
            openModalInspectorPanel(id);
            return true;
        }
        if (col == QLatin1String("importedMnfBodies") && id >= 0)
        {
            openImportedMnfPanel(id);
            return true;
        }
        if (col.startsWith(QLatin1String("__folder_mp_")) ||
            col == QLatin1String("hydraulicCylinders") ||
            col == QLatin1String("hydraulicMotors") ||
            col == QLatin1String("hydraulicNodes") ||
            col == QLatin1String("hydraulicComponents") ||
            col == QLatin1String("electricMotors") ||
            col == QLatin1String("powerSupplies") ||
            col == QLatin1String("inverters") ||
            col == QLatin1String("ehaActuators") ||
            col == QLatin1String("emaActuators"))
        {
            if (!col.startsWith(QLatin1String("__")) && id >= 0)
                locateInMultiphysicsSchematic(col, id);
            else
                openMultiphysicsSchematicDialog();
            return true;
        }
        return false;
    }

    bool MxMotionWorkbench::buildMotionTreeContextMenu(QTreeWidgetItem* item, QMenu* menu)
    {
        if (!item || !menu)
            return false;
        const QString col = item->data(0, kMotionTreeCollectionRole).toString();
        if (col.isEmpty())
            return false;
        const int id = item->data(0, kMotionTreeEntityIdRole).toInt();

        auto countItemsInCols = [this](const QStringList& cols) -> int {
            int cnt = 0;
            for (const QString& c : cols)
                cnt += m_motionDoc.collection(c).size();
            return cnt;
        };

        auto addClearFolderAction = [this, menu, countItemsInCols](const QStringList& cols, const QString& groupLabel) {
            const int total = countItemsInCols(cols);
            QAction* act = menu->addAction(
                motionIcon("BrowserTree/shanchusuoyou.png"),
                QStringLiteral("清空本组 · %1").arg(total),
                this,
                [this, cols, groupLabel, total] {
                    if (total <= 0)
                        return;
                    const bool silentUi = qApp && qApp->property("mxmotion_silent_ui").toBool();
                    if (!silentUi)
                    {
                        const auto btn = MechMainWindow::mFramelessMessageBox::question(
                            m_host.mainWindow,
                            QStringLiteral("确认清空分组"),
                            QStringLiteral("确定要清空 %1 分组下的全部 %2 个对象吗？支持撤销。").arg(groupLabel).arg(total));
                        if (btn != QMessageBox::Yes && btn != QMessageBox::Ok)
                            return;
                    }
                    MotionOcc::NativeMotionDocument next = m_motionDoc;
                    bool changed = false;
                    for (const QString& c : cols)
                    {
                        const auto arr = next.collection(c);
                        for (const auto& v : arr)
                        {
                            const int eid = v.toObject().value(QStringLiteral("id")).toInt(-1);
                            if (MxMotionCore::MxNextMotionBridge::removeEntity(next, c, eid))
                            {
                                if (c == QLatin1String("bodies"))
                                    next.bodyPartBindings.remove(eid);
                                changed = true;
                            }
                        }
                    }
                    if (changed)
                    {
                        if (auto* ph = MechCommon::panelHostRef())
                            ph->unEditInfoWindow();
                        commitMotionDocument(std::move(next), QStringLiteral("清空%1").arg(groupLabel));
                    }
                });
            act->setEnabled(total > 0);
        };

        if (col == QLatin1String("__folder_bodies__"))
        {
            menu->addAction(motionIcon("xuanzequanbu.png"), QStringLiteral("一键生成全部运动体"), this, [this] { createBodiesOneKey(false); });
            menu->addAction(motionIcon("Motion/bodyBatch.png"), QStringLiteral("按子装配合并生成运动体"), this, [this] { createBodiesOneKey(true); });
            menu->addAction(motionIcon("Motion/bodyBatch.png"), QStringLiteral("批量定义运动体..."), this, [this] { openBodyBatchPanel(); });
            menu->addSeparator();
            menu->addAction(motionIcon("Motion/movingBody.png"), QStringLiteral("新建运动体..."), this, [this] { createDefaultEntity(QStringLiteral("bodies")); });
            menu->addSeparator();
            addClearFolderAction({QStringLiteral("bodies")}, QStringLiteral("运动体"));
            return true;
        }
        if (col == QLatin1String("__folder_flex__"))
        {
            menu->addAction(motionIcon("Motion/mnf.png"), QStringLiteral("新建自动柔性体 · 内存模态缩减..."), this, [this] { createDefaultEntity(QStringLiteral("autoFlexBodies")); });
            menu->addAction(motionIcon("Motion/mech_electro_import.png"), QStringLiteral("导入 MNF 模态中性文件..."), this, [this] { createDefaultEntity(QStringLiteral("importedMnfBodies")); });
            menu->addAction(motionIcon("Mesh/ti.png"), QStringLiteral("导入有限元网格 .inp / .cdb / .bdf 建柔性体..."), this, [this] { openLoadExportPanel(4); });
            menu->addAction(motionIcon("BrowserTree/motion_chartChildItem.png"), QStringLiteral("打开模态振型检查器"), this, [this] { openModalInspectorPanel(-1); });
            menu->addSeparator();
            addClearFolderAction({QStringLiteral("autoFlexBodies"), QStringLiteral("importedMnfBodies")}, QStringLiteral("柔性体"));
            return true;
        }
        if (col == QLatin1String("__folder_joints__"))
        {
            menu->addAction(motionIcon("CenterMainWindow/zhinengxuanze3x.png"), QStringLiteral("智能同轴自动建副"), this, [this] { createCoaxialJointsOneKey(QStringLiteral("Revolute")); });
            menu->addSeparator();
            menu->addAction(motionIcon("Motion/joint_revolute.svg"),    QStringLiteral("新建旋转副..."),   this, [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Revolute")); });
            menu->addAction(motionIcon("Motion/joint_prismatic.svg"),   QStringLiteral("新建移动副..."),   this, [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Translational")); });
            menu->addAction(motionIcon("Motion/joint_cylindrical.svg"), QStringLiteral("新建柱面副..."),   this, [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Cylindrical")); });
            menu->addAction(motionIcon("Motion/joint_spherical.svg"),   QStringLiteral("新建球面副..."),   this, [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Spherical")); });
            menu->addAction(motionIcon("Motion/joint_fixed.svg"),       QStringLiteral("新建固定副..."),   this, [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Fixed")); });
            menu->addAction(motionIcon("Motion/joint_universal.svg"),   QStringLiteral("新建万向节..."),   this, [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Universal")); });
            menu->addAction(motionIcon("Motion/joint_screw.svg"),       QStringLiteral("新建螺纹副..."),   this, [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Screw")); });
            menu->addAction(motionIcon("Motion/joint_curveOnCurve.svg"),QStringLiteral("新建线在线上副..."), this, [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("CurveOnCurve")); });
            menu->addSeparator();
            addClearFolderAction({QStringLiteral("joints")}, QStringLiteral("运动副"));
            return true;
        }
        if (col == QLatin1String("__folder_drives__"))
        {
            menu->addAction(motionIcon("Motion/drive.png"),              QStringLiteral("新建关节位置驱动..."),     this, [this] { createDefaultEntity(QStringLiteral("drives"), QStringLiteral("Position")); });
            menu->addAction(motionIcon("Motion/sensor_velocity.png"),    QStringLiteral("新建关节速度驱动..."),     this, [this] { createDefaultEntity(QStringLiteral("drives"), QStringLiteral("Velocity")); });
            menu->addAction(motionIcon("Motion/load_vector_torque.svg"), QStringLiteral("新建关节力/力矩驱动..."),  this, [this] { createDefaultEntity(QStringLiteral("drives"), QStringLiteral("Torque")); });
            menu->addSeparator();
            menu->addAction(motionIcon("Motion/parallel.png"),           QStringLiteral("新建运动体六自由度驱动..."), this, [this] { createDefaultEntity(QStringLiteral("bodyDrives"), QStringLiteral("Pose")); });
            menu->addSeparator();
            addClearFolderAction({QStringLiteral("drives"), QStringLiteral("bodyDrives")}, QStringLiteral("驱动"));
            return true;
        }
        if (col == QLatin1String("__folder_forces__"))
        {
            menu->addAction(motionIcon("Motion/load_vector_force.svg"),   QStringLiteral("新建矢量力..."),         this, [this] { createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("Force")); });
            menu->addAction(motionIcon("Motion/load_vector_torque.svg"),  QStringLiteral("新建矢量力矩..."),       this, [this] { createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("Torque")); });
            menu->addAction(motionIcon("Motion/load_scalar_force.svg"),   QStringLiteral("新建标量力..."),         this, [this] { createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("ScalarForce")); });
            menu->addAction(motionIcon("Motion/load_scalar_torque.svg"),  QStringLiteral("新建标量力矩..."),       this, [this] { createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("ScalarTorque")); });
            menu->addAction(motionIcon("Motion/load_tri_force.svg"),      QStringLiteral("新建三点力..."),         this, [this] { createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("TriForce")); });
            menu->addAction(motionIcon("Motion/load_tri_torque.svg"),     QStringLiteral("新建三点力矩..."),       this, [this] { createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("TriTorque")); });
            menu->addSeparator();
            menu->addAction(motionIcon("Motion/conn_bushing.svg"),        QStringLiteral("新建六自由度衬套..."),   this, [this] { createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("Bushing")); });
            menu->addAction(motionIcon("Motion/conn_soft_stop.svg"),      QStringLiteral("新建单向/双向止挡..."),  this, [this] { createDefaultEntity(QStringLiteral("softStops")); });
            menu->addAction(motionIcon("Motion/conn_tension_cable.svg"),  QStringLiteral("新建只拉柔性绳索..."),   this, [this] { createDefaultEntity(QStringLiteral("tensionCables")); });
            menu->addSeparator();
            addClearFolderAction({QStringLiteral("vectorForces"), QStringLiteral("scalarForces"), QStringLiteral("scalarTorques"),
                                  QStringLiteral("threePointForces"), QStringLiteral("threePointTorques"),
                                  QStringLiteral("softStops"), QStringLiteral("tensionCables")}, QStringLiteral("力元"));
            return true;
        }
        if (col == QLatin1String("__folder_couplings__"))
        {
            menu->addAction(motionIcon("Motion/coupling_gear.svg"),     QStringLiteral("新建齿轮耦合副..."),     this, [this] { createDefaultEntity(QStringLiteral("couplings"), QStringLiteral("Gear")); });
            menu->addAction(motionIcon("Motion/coupling_gearRack.svg"), QStringLiteral("新建齿轮齿条耦合副..."), this, [this] { createDefaultEntity(QStringLiteral("couplings"), QStringLiteral("GearRack")); });
            menu->addAction(motionIcon("Motion/coupling_cable.svg"),    QStringLiteral("新建滑轮线缆耦合副..."), this, [this] { createDefaultEntity(QStringLiteral("couplings"), QStringLiteral("Cable")); });
            menu->addSeparator();
            addClearFolderAction({QStringLiteral("couplings")}, QStringLiteral("耦合副"));
            return true;
        }
        if (col == QLatin1String("__folder_springs__"))
        {
            menu->addAction(motionIcon("Motion/conn_spring_point.svg"),   QStringLiteral("新建体点弹簧阻尼器..."), this, [this] { createDefaultEntity(QStringLiteral("springs"), QStringLiteral("BodyPoint")); });
            menu->addAction(motionIcon("Motion/conn_spring_axial.svg"),   QStringLiteral("新建轴向拉压弹簧..."),   this, [this] { createDefaultEntity(QStringLiteral("springs"), QStringLiteral("Translational")); });
            menu->addAction(motionIcon("Motion/conn_spring_torsion.svg"), QStringLiteral("新建扭转弹簧..."),       this, [this] { createDefaultEntity(QStringLiteral("springs"), QStringLiteral("Torsional")); });
            menu->addSeparator();
            addClearFolderAction({QStringLiteral("springs")}, QStringLiteral("弹簧"));
            return true;
        }
        if (col == QLatin1String("__folder_contacts__"))
        {
            menu->addAction(motionIcon("Motion/load_contact.svg"),       QStringLiteral("新建三维实体接触力..."), this, [this] { createDefaultEntity(QStringLiteral("contacts")); });
            menu->addAction(motionIcon("Motion/load_contact_batch.svg"), QStringLiteral("批量创建接触..."),       this, [this] { openContactBatchPanel(); });
            menu->addSeparator();
            addClearFolderAction({QStringLiteral("contacts")}, QStringLiteral("接触"));
            return true;
        }
        if (col == QLatin1String("__folder_markers__"))
        {
            menu->addAction(motionIcon("caotu/dian.png"), QStringLiteral("新建标记点..."), this, [this] { createDefaultEntity(QStringLiteral("markers")); });
            menu->addSeparator();
            addClearFolderAction({QStringLiteral("markers")}, QStringLiteral("标记点"));
            return true;
        }
        if (col == QLatin1String("__folder_sensors__"))
        {
            menu->addAction(motionIcon("Motion/sensor_displacement.png"),  QStringLiteral("新建体位移传感器..."),    this, [this] { createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("BodyDisplacement")); });
            menu->addAction(motionIcon("Motion/sensor_velocity.png"),      QStringLiteral("新建体速度传感器..."),    this, [this] { createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("BodyVelocity")); });
            menu->addAction(motionIcon("Motion/sensor_acceleration.png"),  QStringLiteral("新建体加速度传感器..."),  this, [this] { createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("BodyAcceleration")); });
            menu->addAction(motionIcon("Motion/sensor_jointReaction.png"), QStringLiteral("新建关节反力传感器..."),  this, [this] { createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("JointReaction")); });
            menu->addAction(motionIcon("Motion/sensor_driveActuation.png"),QStringLiteral("新建驱动输出传感器..."),  this, [this] { createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("DriveActuation")); });
            menu->addAction(motionIcon("Motion/sensor_distance.png"),      QStringLiteral("新建两点距离传感器..."),  this, [this] { createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("Distance")); });
            menu->addAction(motionIcon("Motion/sensor_angle.png"),         QStringLiteral("新建两体角度传感器..."),  this, [this] { createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("Angle")); });
            menu->addSeparator();
            addClearFolderAction({QStringLiteral("sensors")}, QStringLiteral("传感器"));
            return true;
        }
        if (col == QLatin1String("__folder_controllers__"))
        {
            menu->addAction(motionIcon("Motion/controlCalculation.png"), QStringLiteral("新建 PID 闭环控制器..."), this, [this] { createDefaultEntity(QStringLiteral("controllers")); });
            menu->addSeparator();
            addClearFolderAction({QStringLiteral("controllers")}, QStringLiteral("控制器"));
            return true;
        }
        if (col == QLatin1String("__folder_ctrlinputs__"))
        {
            menu->addAction(motionIcon("Motion/controlInput.png"), QStringLiteral("新建控制输入信号..."), this, [this] { createDefaultEntity(QStringLiteral("controlInputs")); });
            menu->addSeparator();
            addClearFolderAction({QStringLiteral("controlInputs")}, QStringLiteral("控制输入"));
            return true;
        }
        if (col == QLatin1String("__folder_cosim_1d__"))
        {
            menu->addAction(motionIcon("Motion/mech_electro_import.png"), QStringLiteral("新建一维模型参数导入..."), this, [this] { openElectroImportPanel(-1); });
            menu->addAction(motionIcon("Motion/mech_electro_export.png"), QStringLiteral("配置 Simulink / FMI 联合仿真导出..."), this, [this] { openCoSimExportPanel(-1); });
            menu->addSeparator();
            addClearFolderAction({QStringLiteral("electroImports"), QStringLiteral("electroExports")}, QStringLiteral("一维联合模型"));
            return true;
        }
        if (col.startsWith(QLatin1String("__folder_mp_")) || col == QLatin1String("__folder_multiphysics__"))
        {
            menu->addAction(motionIcon("Motion/mp_schematic.svg"),           QStringLiteral("打开二维交互回路原理图..."), this, [this] { openMultiphysicsSchematicDialog(); });
            menu->addAction(motionIcon("Motion/mp_hyd_fluid.svg"),           QStringLiteral("全局液压油液物性设置..."),   this, [this] { openHydraulicFluidPanel(); });
            menu->addAction(motionIcon("Motion/mp_circuit_check.svg"),       QStringLiteral("液压与机电回路拓扑检查..."), this, [this] { showDiagnosticsDialog(-1); });
            menu->addSeparator();
            menu->addAction(motionIcon("Motion/mp_hyd_cylinder.svg"),        QStringLiteral("新建液压缸..."),             this, [this] { createDefaultEntity(QStringLiteral("hydraulicCylinders")); });
            menu->addAction(motionIcon("Motion/mp_hyd_motor.svg"),           QStringLiteral("新建液压马达..."),           this, [this] { createDefaultEntity(QStringLiteral("hydraulicMotors")); });
            menu->addAction(motionIcon("Motion/mp_hyd_pump.svg"),            QStringLiteral("新建液压泵..."),             this, [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("Pump")); });
            menu->addAction(motionIcon("Motion/mp_hyd_flow_source.svg"),     QStringLiteral("新建流量源..."),             this, [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("FlowSource")); });
            menu->addAction(motionIcon("Motion/mp_valve_servo.svg"),         QStringLiteral("新建伺服阀..."),             this, [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("ServoValve")); });
            menu->addAction(motionIcon("Motion/mp_valve_relief.svg"),        QStringLiteral("新建溢流阀..."),             this, [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("ReliefValve")); });
            menu->addAction(motionIcon("Motion/mp_hyd_pressure_source.svg"), QStringLiteral("新建压力源节点..."),         this, [this] { createDefaultEntity(QStringLiteral("hydraulicNodes"), QStringLiteral("PressureSource")); });
            menu->addAction(motionIcon("Motion/mp_hyd_tank.svg"),            QStringLiteral("新建油箱节点..."),           this, [this] { createDefaultEntity(QStringLiteral("hydraulicNodes"), QStringLiteral("Tank")); });
            menu->addSeparator();
            menu->addAction(motionIcon("Motion/mp_elec_motor.svg"),          QStringLiteral("新建伺服电机..."),           this, [this] { createDefaultEntity(QStringLiteral("electricMotors")); });
            menu->addAction(motionIcon("Motion/mp_power_supply.svg"),        QStringLiteral("新建直流电源..."),           this, [this] { createDefaultEntity(QStringLiteral("powerSupplies")); });
            menu->addAction(motionIcon("Motion/mp_inverter.svg"),            QStringLiteral("新建伺服逆变器..."),         this, [this] { createDefaultEntity(QStringLiteral("inverters")); });
            menu->addAction(motionIcon("Motion/mp_eha_actuator.svg"),        QStringLiteral("新建电液作动器 EHA..."),     this, [this] { createDefaultEntity(QStringLiteral("ehaActuators")); });
            menu->addAction(motionIcon("Motion/mp_ema_actuator.svg"),        QStringLiteral("新建机电作动器 EMA..."),     this, [this] { createDefaultEntity(QStringLiteral("emaActuators")); });

            QStringList thisMpCols;
            if (col == QLatin1String("__folder_mp_hyd_cyl__"))       thisMpCols = QStringList{QStringLiteral("hydraulicCylinders")};
            else if (col == QLatin1String("__folder_mp_hyd_mot__"))  thisMpCols = QStringList{QStringLiteral("hydraulicMotors")};
            else if (col == QLatin1String("__folder_mp_hyd_node__")) thisMpCols = QStringList{QStringLiteral("hydraulicNodes")};
            else if (col == QLatin1String("__folder_mp_hyd_comp__")) thisMpCols = QStringList{QStringLiteral("hydraulicComponents")};
            else if (col == QLatin1String("__folder_mp_elec_mot__")) thisMpCols = QStringList{QStringLiteral("electricMotors")};
            else if (col == QLatin1String("__folder_mp_supply__"))   thisMpCols = QStringList{QStringLiteral("powerSupplies")};
            else if (col == QLatin1String("__folder_mp_inverter__")) thisMpCols = QStringList{QStringLiteral("inverters")};
            else if (col == QLatin1String("__folder_mp_eha__"))      thisMpCols = QStringList{QStringLiteral("ehaActuators")};
            else if (col == QLatin1String("__folder_mp_ema__"))      thisMpCols = QStringList{QStringLiteral("emaActuators")};
            if (!thisMpCols.isEmpty())
            {
                menu->addSeparator();
                addClearFolderAction(thisMpCols, item->text(0));
            }
            return true;
        }
        if (col == QLatin1String("__folder_scenarios__"))
        {
            menu->addAction(motionIcon("Motion/solve.png"), QStringLiteral("立即求解当前方案"), this, [this] {
                QString err;
                if (runSolveScenario(m_activeScenarioId, &err))
                    openAnimationAndContourPanel(false);
            });
            menu->addAction(motionIcon("Motion/post_multi_compare.svg"), QStringLiteral("多工况批量求解与曲线对比..."), this, [this] {
                openBatchScenarioPanel();
            });
            menu->addAction(motionIcon("Motion/mp_circuit_check.svg"), QStringLiteral("全模型自由度与约束诊断..."), this, [this] {
                showDiagnosticsDialog(m_activeScenarioId);
            });
            menu->addSeparator();
            menu->addAction(QStringLiteral("新建瞬态动力学方案..."), this, [this] { createDefaultEntity(QStringLiteral("scenarios"), QStringLiteral("Dynamic")); });
            menu->addAction(QStringLiteral("新建纯运动学方案..."),   this, [this] { createDefaultEntity(QStringLiteral("scenarios"), QStringLiteral("Kinematic")); });
            menu->addAction(QStringLiteral("新建准静态平衡方案..."), this, [this] { createDefaultEntity(QStringLiteral("scenarios"), QStringLiteral("QuasiStatic")); });
            return true;
        }

        if (col == QLatin1String("__post_animation__"))
        {
            menu->addAction(motionIcon("post/animation.png"), QStringLiteral("动画回放与云图控制面板"), this, [this, id] {
                if (hasScenarioSolvedResult(id)) activateScenarioResult(id);
                openAnimationAndContourPanel(false);
            });
            menu->addAction(motionIcon("post/svg/moxingyanse.svg"), QStringLiteral("切换至 Von Mises 动应力云图"), this, [this, id] {
                if (hasScenarioSolvedResult(id)) activateScenarioResult(id);
                openAnimationAndContourPanel(true);
            });
            menu->addAction(motionIcon("Motion/export_video.svg"), QStringLiteral("导出高清动画视频 .mp4 / .gif / .avi..."), this, [this, id] {
                if (hasScenarioSolvedResult(id)) activateScenarioResult(id);
                openVideoExportDialog();
            });
            menu->addAction(motionIcon("BrowserTree/maxframe.png"), QStringLiteral("定位至危险热点峰值时刻"), this, [this] { jumpToPeakFlexHotspotFrame(); });
            return true;
        }
        if (col == QLatin1String("__post_curves__"))
        {
            menu->addAction(motionIcon("BrowserTree/motion_curveChildItem.png"), QStringLiteral("打开结果曲线与信号分析面板"), this, [this, id] {
                if (hasScenarioSolvedResult(id)) activateScenarioResult(id);
                showCurvePlotDock(false);
                openCurveConfigPanel(id);
            });
            menu->addAction(motionIcon("Motion/post_fft_spectrum.svg"), QStringLiteral("切换至 FFT 频谱与声振级分析"), this, [this, id] {
                if (hasScenarioSolvedResult(id)) activateScenarioResult(id);
                showCurvePlotDock(true);
                openCurveConfigPanel(id);
            });
            return true;
        }
        if (col == QLatin1String("__post_export__"))
        {
            menu->addAction(motionIcon("Motion/fea_mxsim.svg"), QStringLiteral("打开特征载荷与工况导出面板..."), this, [this, id] {
                if (hasScenarioSolvedResult(id)) activateScenarioResult(id);
                openLoadExportPanel(-1);
            });
            menu->addAction(motionIcon("homepage/baocun3x.png"), QStringLiteral("生成后处理分析报告 .html / .pdf..."), this, [this, id] {
                if (hasScenarioSolvedResult(id)) activateScenarioResult(id);
                openReportBuilderDialog();
            });
            return true;
        }
        if (col.startsWith(QLatin1String("__")))
            return false;

        const QJsonObject curRow = m_motionDoc.entity(col, id);
        const bool curEnabled = curRow.value(QStringLiteral("enabled")).toBool(true);
        const QString curName = curRow.value(QStringLiteral("name")).toString();

        menu->addAction(QStringLiteral("编辑参数..."), this, [this, col, id] { openEntityEditorPanel(col, id); });
        if (col != QLatin1String("scenarios"))
        {
            menu->addAction(curEnabled ? QStringLiteral("禁用该对象") : QStringLiteral("启用该对象"), this, [this, col, id, curEnabled] {
                QJsonObject updated = m_motionDoc.entity(col, id);
                if (!updated.isEmpty())
                {
                    updated[QStringLiteral("enabled")] = !curEnabled;
                    upsertMotionEntityLive(col, updated, curEnabled ? QStringLiteral("禁用多体对象") : QStringLiteral("启用多体对象"));
                    if (col == QLatin1String("autoFlexBodies") && !curEnabled)
                        generateAndPreviewAutoFlexMesh(id, false);
                }
            });
        }
        menu->addAction(motionIcon("BrowserTree/chongminmin.png"), QStringLiteral("重命名..."), this, [this, col, id, curName] {
            bool ok = false;
            const QString newName = QInputDialog::getText(
                m_host.mainWindow, QStringLiteral("重命名对象"), QStringLiteral("请输入新名称:"),
                QLineEdit::Normal, curName, &ok).trimmed();
            if (ok && !newName.isEmpty() && newName != curName)
            {
                QString err;
                if (!renameMotionEntity(col, id, newName, &err))
                    MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("重命名失败"), err);
            }
        });
        menu->addAction(motionIcon("BrowserTree/fuzhi.png"), QStringLiteral("复制副本"), this, [this, col, id] {
            cloneMotionEntity(col, id, true);
        });

        if (col == QLatin1String("bodies"))
        {
            const bool isFixed = curRow.value(QStringLiteral("isFixed")).toBool(false);
            menu->addAction(isFixed ? QStringLiteral("取消固定 · 设为活动运动体") : QStringLiteral("设为固定运动体"), this, [this, col, id, isFixed] {
                QJsonObject updated = m_motionDoc.entity(col, id);
                updated[QStringLiteral("isFixed")] = !isFixed;
                upsertMotionEntityLive(col, updated, isFixed ? QStringLiteral("取消固定运动体") : QStringLiteral("设为固定运动体"));
            });
            if (!isFixed)
            {
                bool hasActiveFlex = false;
                int existingAutoFlexId = -1;
                for (const auto& fv : m_motionDoc.collection(QStringLiteral("autoFlexBodies")))
                {
                    const QJsonObject fo = fv.toObject();
                    if (fo.value(QStringLiteral("targetBodyId")).toInt(-1) == id)
                    {
                        existingAutoFlexId = fo.value(QStringLiteral("id")).toInt(-1);
                        if (fo.value(QStringLiteral("enabled")).toBool(true))
                            hasActiveFlex = true;
                    }
                }
                for (const auto& fv : m_motionDoc.collection(QStringLiteral("importedMnfBodies")))
                {
                    const QJsonObject fo = fv.toObject();
                    if (fo.value(QStringLiteral("targetBodyId")).toInt(-1) == id && fo.value(QStringLiteral("enabled")).toBool(true))
                        hasActiveFlex = true;
                }

                menu->addAction(motionIcon("Motion/mnf.png"),
                                existingAutoFlexId >= 0
                                    ? QStringLiteral("切换为柔性体构件")
                                    : QStringLiteral("创建自动柔性体…"),
                                this, [this, id] {
                    switchBodyFlexCouplingState(id, true);
                    if (m_ribbonHost)
                        m_ribbonHost->switchToPage(QStringLiteral("柔性体"));
                    for (const auto& fv : m_motionDoc.collection(QStringLiteral("autoFlexBodies")))
                    {
                        if (fv.toObject().value(QStringLiteral("targetBodyId")).toInt(-1) == id)
                        {
                            openAutoFlexEditorPanel(fv.toObject().value(QStringLiteral("id")).toInt(-1));
                            break;
                        }
                    }
                });
                if (hasActiveFlex)
                {
                    menu->addAction(motionIcon("Motion/movingBody.png"),
                                    QStringLiteral("切换为刚体构件"),
                                    this, [this, id] {
                        switchBodyFlexCouplingState(id, false);
                        openBodyEditorPanel(id);
                    });
                }
            }
        }
        if (col.startsWith(QLatin1String("hydraulic")) || col == QLatin1String("electricMotors") ||
            col == QLatin1String("powerSupplies") || col == QLatin1String("inverters") ||
            col == QLatin1String("ehaActuators") || col == QLatin1String("emaActuators"))
        {
            menu->addSeparator();
            menu->addAction(motionIcon("Motion/mp_schematic.svg"), QStringLiteral("在回路原理图中定位"), this, [this, col, id] {
                locateInMultiphysicsSchematic(col, id);
            });
        }
        if (col == QLatin1String("scenarios"))
        {
            menu->addSeparator();
            menu->addAction(motionIcon("Motion/solve.png"), QStringLiteral("立即求解此方案"), this, [this, id] {
                QString err;
                if (runSolveScenario(id, &err))
                    openAnimationAndContourPanel(false);
                else
                    MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("求解失败"), err);
            });
            menu->addAction(motionIcon("Motion/mp_circuit_check.svg"), QStringLiteral("执行全模型自由度与约束诊断..."), this, [this, id] {
                showDiagnosticsDialog(id);
            });
            if (hasScenarioSolvedResult(id))
            {
                menu->addAction(motionIcon("post/animation.png"), QStringLiteral("激活并查看此方案动画与云图"), this, [this, id] {
                    activateScenarioResult(id);
                    openAnimationAndContourPanel(false);
                });
                menu->addAction(motionIcon("BrowserTree/motion_curveChildItem.png"), QStringLiteral("查看此方案响应曲线"), this, [this, id] {
                    activateScenarioResult(id);
                    showCurvePlotDock(false);
                    openCurveConfigPanel(id);
                });
                menu->addAction(motionIcon("Motion/mech_electro_export.png"), QStringLiteral("导出此方案仿真结果 .mxmres..."), this, [this, id] {
                    const QString p = QFileDialog::getSaveFileName(
                        m_host.mainWindow, QStringLiteral("导出运动结果 .mxmres"),
                        QStringLiteral("scenario_%1.mxmres").arg(id + 1), QStringLiteral("运动结果 (*.mxmres)"));
                    if (!p.isEmpty())
                        exportMotionResultArchive(p, id);
                });
            }
            menu->addAction(motionIcon("Motion/mech_electro_import.png"), QStringLiteral("导入外部仿真结果 .mxmres..."), this, [this] {
                const QString p = QFileDialog::getOpenFileName(
                    m_host.mainWindow, QStringLiteral("导入运动结果 .mxmres"), QString(), QStringLiteral("运动结果 (*.mxmres)"));
                if (!p.isEmpty())
                    importMotionResultArchive(p);
            });
        }
        if (col == QLatin1String("autoFlexBodies"))
        {
            menu->addSeparator();
            menu->addAction(motionIcon("BrowserTree/motion_chartChildItem.png"), QStringLiteral("执行模态缩减与振型检查"), this, [this, id] { openModalInspectorPanel(id); });
            menu->addAction(motionIcon("Motion/mech_electro_export.png"), QStringLiteral("导出模态中性文件 .mnf..."), this, [this, id] {
                const QString p = QFileDialog::getSaveFileName(
                    m_host.mainWindow, QStringLiteral("导出 MNF 模态中性文件"),
                    QStringLiteral("autoflex_%1.mnf").arg(id + 1), QStringLiteral("模态中性文件 (*.mnf)"));
                if (!p.isEmpty())
                {
                    QString err;
                    if (!exportAutoFlexToMnfFile(id, p, &err))
                        MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("导出 MNF 失败"), err);
                }
            });
        }
        if (col == QLatin1String("importedMnfBodies"))
        {
            menu->addSeparator();
            menu->addAction(motionIcon("BrowserTree/motion_chartChildItem.png"), QStringLiteral("查看模态振型"), this, [this, id] {
                const QJsonObject mnfObj = m_motionDoc.entity(QStringLiteral("importedMnfBodies"), id);
                const QString mnfPath = m_motionDoc.assetPath(mnfObj.value(QStringLiteral("mnfFile")).toString());
                MotionOcc::RigidFlexResult res;
                QString err;
                if (!MotionOcc::readMnfModePreview(mnfPath, res, err))
                {
                    MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("读取 MNF 模态失败"), err);
                    return;
                }
                res.bodyId = mnfObj.value(QStringLiteral("targetBodyId")).toInt(-1);
                m_modalPreviewData = std::move(res);
                openModalInspectorPanel(-999);
            });
        }
        menu->addSeparator();
        menu->addAction(motionIcon("BrowserTree/shanchu.png"), QStringLiteral("删除"), this, [this, col, id] {
            deleteMotionEntityWithCleanup(col, id);
        });
        return true;
    }

    bool MxMotionWorkbench::onViewportPickForActivePanel(const MxGeo::SmartPickHit& hit)
    {
        if (!m_host.assemblyDoc || !hit.isValid())
            return false;
        if (MxUi::MxPickTargetHub::instance().dispatchViewportHit(*m_host.assemblyDoc, hit, 0.0f))
            return true;
        if (!m_activePanelPickReceiver)
            return false;
        const auto seed = MxMotionCore::MxNextMotionBridge::resolvePickToMotionSeed(
            *m_host.assemblyDoc, m_motionDoc, hit);
        if (!seed.valid)
            return false;
        if (m_activePanelPickReceiver(seed))
        {
            if (m_host.setStatusBanner)
                m_host.setStatusBanner(seed.summary);
            return true;
        }
        return false;
    }

    bool MxMotionWorkbench::runSolveScenario(int scenarioId, QString* outError)
    {
        if (auto* mw = qobject_cast<MxUi::MxMainWindow*>(m_host.mainWindow))
        {
            if (!mw->ensureValidLicenseOrPrompt(QStringLiteral("多体动力学求解")))
            {
                const QString reason = MxFoundation::MxLicenseManager::instance().currentState().statusSummary;
                if (outError)
                    *outError = reason.isEmpty() ? QStringLiteral("当前未检测到有效许可证") : reason;
                return false;
            }
        }

        if (!m_host.assemblyDoc || (!m_host.prototypeMeshes && !m_host.instanceMeshes))
        {
            if (outError) *outError = QStringLiteral("工作区几何或网格容器未绑定");
            return false;
        }

        m_animTimer.stop();
        m_modalPreviewActive = false;
        m_stopRequested.store(false);

        const MxGeo::MxAssemblyDocument docSnap = *m_host.assemblyDoc;
        auto localMeshes     = *m_host.prototypeMeshes;
        auto localInstMeshes = m_host.instanceMeshes ? *m_host.instanceMeshes : std::unordered_map<uint32_t, MxMesh::PartMeshData>{};
        const auto localExcl = m_host.protoMeshExcludedNodes ? *m_host.protoMeshExcludedNodes : std::unordered_set<uint32_t>{};
        const MotionOcc::NativeMotionDocument motionDocSnap = m_motionDoc;

        MotionOcc::NativeMotionInput prepared;
        MotionOcc::RigidResult solved;
        std::vector<MxMotionCore::MxFlexStressEvaluator> builtFlexEvaluators;
        MxMotionCore::VirtualStrainGaugeReport builtHotspotReport;
        QString err;
        bool prepFailed = false;
        bool wasCancelled = false;

        MxUi::AsyncTaskOptions solveOpts;
        solveOpts.title = QStringLiteral("多体动力学求解");
        solveOpts.initialStage = QStringLiteral("正在准备运动学/动力学方程与质量惯量参数...");
        solveOpts.cancellable = true;
        solveOpts.indeterminate = false;
        solveOpts.parent = m_host.mainWindow;

        const bool solveOk = MxUi::runAsyncWithProgress(solveOpts, [&](MxUi::AsyncTaskContext& ctx) -> bool {
            ctx.setProgress(4);
            if (!MxMotionCore::MxNextMotionBridge::prepareMotionInput(
                    docSnap, localMeshes, motionDocSnap, scenarioId, prepared, err,
                    [&ctx](const QString& l) { ctx.appendLog(l); },
                    &localInstMeshes, &localExcl))
            {
                prepFailed = true;
                return false;
            }
            if (ctx.isCancelRequested() || m_stopRequested.load())
            {
                err = QStringLiteral("用户已中止求解");
                return false;
            }

            ctx.setStage(QStringLiteral("正在求解多体动力学 %1...").arg(prepared.scenario.name));
            ctx.setProgress(10);

            MotionOcc::SolverCallbacks cbs;
            cbs.stopRequested = [&ctx, this] {
                return ctx.isCancelRequested() || m_stopRequested.load();
            };
            cbs.progress = [&ctx, &prepared](double frac) {
                const int pct = 10 + std::clamp(static_cast<int>(std::lround(frac * 80.0)), 0, 80);
                ctx.setProgress(pct);
                ctx.setStage(QStringLiteral("正在求解多体动力学 %1... %2%")
                    .arg(prepared.scenario.name)
                    .arg(std::clamp(static_cast<int>(std::lround(frac * 100.0)), 0, 100)));
            };

            const auto status = MotionOcc::solveNativeMotion(prepared, solved, err, cbs);
            if (status != MotionOcc::SolveStatus::Completed || solved.frames.empty())
                return false;

            if (!solved.flexBodies.empty())
            {
                ctx.setStage(QStringLiteral("正在后台预计算柔性体动态应力恢复矩阵与危险热点..."));
                ctx.setProgress(93);
                builtFlexEvaluators.resize(solved.flexBodies.size());
                for (std::size_t i = 0; i < solved.flexBodies.size(); ++i)
                {
                    const auto& fb = solved.flexBodies[i];
                    double E = 206000.0;
                    double nu = 0.30;
                    if (prepared.geometry)
                    {
                        for (const auto& fg : prepared.geometry->flexBodies)
                        {
                            if (fg.id == fb.flexId || fg.bodyId == fb.bodyId)
                            {
                                if (fg.youngModulus > 0.0)
                                    E = fg.youngModulus / 1000.0;
                                if (fg.poissonRatio > 0.0 && fg.poissonRatio < 0.495)
                                    nu = fg.poissonRatio;
                                break;
                            }
                        }
                    }
                    builtFlexEvaluators[i].build(fb, E, nu);
                    if (!builtHotspotReport.valid && builtFlexEvaluators[i].hasStressBasis())
                    {
                        builtHotspotReport = builtFlexEvaluators[i].evaluateVirtualGauge(
                            fb, solved.frames, MxMotionCore::FlexDynamicQuantity::VonMisesStress, -1);
                    }
                }
            }
            ctx.setProgress(100);
            return true;
        }, &wasCancelled);

        if (m_host.instanceMeshes)
        {
            for (auto& kv : localInstMeshes)
            {
                if (m_host.instanceMeshes->find(kv.first) == m_host.instanceMeshes->end())
                    m_host.instanceMeshes->emplace(kv.first, std::move(kv.second));
            }
        }

        if (!solveOk)
        {
            if (wasCancelled && err.isEmpty())
                err = QStringLiteral("用户已中止求解");
            if (prepFailed)
            {
                if (outError) *outError = err;
                logMessage(QStringLiteral("[求解准备失败] ") + err);
                return false;
            }
            if (outError) *outError = err.isEmpty() ? QStringLiteral("求解器未产出有效结果帧") : err;
            logMessage(QStringLiteral("[求解失败] ") + (outError ? *outError : err));
            return false;
        }

        const int solvedScId = solved.scenarioId;
        m_inputsByScenario[solvedScId]  = prepared;
        m_resultsByScenario[solvedScId] = solved;
        m_activeScenarioId  = solvedScId;
        m_lastPreparedInput = std::move(prepared);
        m_lastResult = std::move(solved);
        m_hasSolvedResult = true;
        m_postPlaybackViewActive = true;
        m_followHasAnchor = false;

        m_flexEvaluators = std::move(builtFlexEvaluators);
        m_latestHotspotReport = std::move(builtHotspotReport);
        seekAnimationFrame(0);
        if (m_schematicDlg)
            m_schematicDlg->syncDocument(m_motionDoc, lastSolvedResult(), 0);

        ensurePlotDockCreated();
        if (m_plotWidget)
        {
            m_plotWidget->setNamedDocument(&m_motionDoc);
            if (m_latestHotspotReport.valid)
            {
                m_plotWidget->setResultData(
                    m_lastResult,
                    QStringLiteral("危险热点 #%1 · %2")
                        .arg(m_latestHotspotReport.resolvedNodeIndex + 1)
                        .arg(MxMotionCore::flexQuantityDisplayName(m_latestHotspotReport.quantity)),
                    m_latestHotspotReport.unit,
                    m_latestHotspotReport.timeSeriesSec,
                    m_latestHotspotReport.valueSeries);
            }
            else
            {
                m_plotWidget->setResultData(m_lastResult);
            }
            if (m_plotDock)
            {
                m_plotDock->toggleView(true);
                if (auto* area = m_plotDock->dockAreaWidget())
                    area->setCurrentDockWidget(m_plotDock);
                m_plotDock->raise();
            }
        }

        if (m_host.requestTreeRefresh)
            m_host.requestTreeRefresh();
        if (m_host.setStatusBanner)
            m_host.setStatusBanner(QStringLiteral("求解完成 · 共 %1 帧，终止时刻 %2 s")
                .arg(m_lastResult.frames.size())
                .arg(m_lastResult.frames.back().seconds, 0, 'f', 3));

        logMessage(QStringLiteral("求解成功 · %1 产出 %2 帧，%3 条响应通道，%4 个柔性体结果")
            .arg(m_lastPreparedInput.scenario.name)
            .arg(m_lastResult.frames.size())
            .arg(m_lastResult.channels.size())
            .arg(m_lastResult.flexBodies.size()));
        return true;
    }

    bool MxMotionWorkbench::runKinematicScenario(double durationSec, double stepSec, QString* outError)
    {
        MotionOcc::NativeMotionDocument next = m_motionDoc;
        int scId = -1;
        for (const auto& v : next.collection(QStringLiteral("scenarios")))
        {
            if (v.toObject().value(QStringLiteral("analysisType")).toString() == QLatin1String("Kinematic"))
            {
                scId = v.toObject().value(QStringLiteral("id")).toInt(-1);
                break;
            }
        }
        QJsonObject sc = (scId >= 0) ? next.entity(QStringLiteral("scenarios"), scId) : QJsonObject{};
        sc[QStringLiteral("name")] = QStringLiteral("纯运动学分析方案");
        sc[QStringLiteral("analysisType")] = QStringLiteral("Kinematic");
        sc[QStringLiteral("endTime")] = durationSec;
        sc[QStringLiteral("stepSize")] = stepSec;
        sc[QStringLiteral("gravity")] = vec3Json(0.0, 0.0, -9806.65);
        sc[QStringLiteral("usePreset")] = false;
        sc[QStringLiteral("solverType")] = QStringLiteral("SPARSE_QR");
        sc[QStringLiteral("integratorType")] = QStringLiteral("EULER_IMPLICIT_LINEARIZED");
        scId = MxMotionCore::MxNextMotionBridge::upsertEntity(next, QStringLiteral("scenarios"), sc);
        m_motionDoc = std::move(next);
        return runSolveScenario(scId, outError);
    }

    bool MxMotionWorkbench::runQuasiStaticScenario(double durationSec, double stepSec, QString* outError)
    {
        MotionOcc::NativeMotionDocument next = m_motionDoc;
        int scId = -1;
        for (const auto& v : next.collection(QStringLiteral("scenarios")))
        {
            if (v.toObject().value(QStringLiteral("analysisType")).toString() == QLatin1String("QuasiStatic"))
            {
                scId = v.toObject().value(QStringLiteral("id")).toInt(-1);
                break;
            }
        }
        QJsonObject sc = (scId >= 0) ? next.entity(QStringLiteral("scenarios"), scId) : QJsonObject{};
        sc[QStringLiteral("name")] = QStringLiteral("准静态平衡分析方案");
        sc[QStringLiteral("analysisType")] = QStringLiteral("QuasiStatic");
        sc[QStringLiteral("endTime")] = durationSec;
        sc[QStringLiteral("stepSize")] = stepSec;
        sc[QStringLiteral("gravity")] = vec3Json(0.0, 0.0, -9806.65);
        sc[QStringLiteral("usePreset")] = false;
        sc[QStringLiteral("solverType")] = QStringLiteral("SPARSE_QR");
        sc[QStringLiteral("integratorType")] = QStringLiteral("EULER_IMPLICIT_LINEARIZED");
        scId = MxMotionCore::MxNextMotionBridge::upsertEntity(next, QStringLiteral("scenarios"), sc);
        m_motionDoc = std::move(next);
        return runSolveScenario(scId, outError);
    }

    bool MxMotionWorkbench::inspectAutoFlexModes(int autoFlexId,
                                                 MotionOcc::RigidFlexResult& outModalRes,
                                                 QString* outError)
    {
        if (!m_host.assemblyDoc || !m_host.prototypeMeshes)
            return false;
        int targetId = autoFlexId;
        if (targetId < 0)
        {
            const auto arr = m_motionDoc.collection(QStringLiteral("autoFlexBodies"));
            if (arr.isEmpty())
            {
                const auto mnfArr = m_motionDoc.collection(QStringLiteral("importedMnfBodies"));
                if (!mnfArr.isEmpty())
                {
                    QJsonObject mnfObj = mnfArr.first().toObject();
                    for (const auto& mv : mnfArr)
                    {
                        if (mv.toObject().value(QStringLiteral("enabled")).toBool(true))
                        {
                            mnfObj = mv.toObject();
                            break;
                        }
                    }
                    const QString mnfPath = m_motionDoc.assetPath(mnfObj.value(QStringLiteral("mnfFile")).toString());
                    QString mnfErr;
                    if (!MotionOcc::readMnfModePreview(mnfPath, outModalRes, mnfErr))
                    {
                        if (outError) *outError = mnfErr;
                        return false;
                    }
                    outModalRes.bodyId = mnfObj.value(QStringLiteral("targetBodyId")).toInt(-1);
                    return !outModalRes.modalBasis.frequenciesHz.empty();
                }
                if (outError) *outError = QStringLiteral("当前未定义自动柔性体或模态中性文件 MNF");
                return false;
            }
            targetId = arr.first().toObject().value(QStringLiteral("id")).toInt(-1);
        }

        const MxGeo::MxAssemblyDocument docSnap = *m_host.assemblyDoc;
        auto localMeshes     = *m_host.prototypeMeshes;
        auto localInstMeshes = m_host.instanceMeshes ? *m_host.instanceMeshes : std::unordered_map<uint32_t, MxMesh::PartMeshData>{};
        const auto localExcl = m_host.protoMeshExcludedNodes ? *m_host.protoMeshExcludedNodes : std::unordered_set<uint32_t>{};
        const MotionOcc::NativeMotionDocument motionDocSnap = m_motionDoc;

        MotionOcc::NativeMotionInput prepared;
        QString err;
        MxUi::AsyncTaskOptions modalOpts;
        modalOpts.title = QStringLiteral("柔性体模态缩减与振型提取");
        modalOpts.initialStage = QStringLiteral("正在后台组装有限元刚度/质量矩阵并求解 Craig-Bampton 特征模态...");
        modalOpts.cancellable = false;
        modalOpts.indeterminate = true;
        modalOpts.parent = m_host.mainWindow;

        const bool ok = MxUi::runAsyncWithProgress(modalOpts, [&](MxUi::AsyncTaskContext& ctx) -> bool {
            if (!MxMotionCore::MxNextMotionBridge::prepareMotionInput(
                    docSnap, localMeshes, motionDocSnap, -1, prepared, err,
                    [&ctx](const QString& l) { ctx.appendLog(l); },
                    &localInstMeshes, &localExcl))
            {
                return false;
            }
            const auto st = MotionOcc::inspectNativeFlexModes(prepared, targetId, outModalRes, err);
            return (st == MotionOcc::SolveStatus::Completed && !outModalRes.modalBasis.frequenciesHz.empty());
        });

        if (m_host.instanceMeshes)
        {
            for (auto& kv : localInstMeshes)
            {
                if (m_host.instanceMeshes->find(kv.first) == m_host.instanceMeshes->end())
                    m_host.instanceMeshes->emplace(kv.first, std::move(kv.second));
            }
        }

        if (!ok)
        {
            if (outError) *outError = err.isEmpty() ? QStringLiteral("未能提取有效固有模态") : err;
            return false;
        }
        return true;
    }

    MotionOcc::MotionDiagnosticReport MxMotionWorkbench::runFullDiagnostics(int scenarioId)
    {
        MotionOcc::MotionDiagnosticReport report;
        if (!m_host.assemblyDoc || (!m_host.prototypeMeshes && !m_host.instanceMeshes))
        {
            return MotionOcc::diagnoseNativeMotion(m_motionDoc, scenarioId);
        }
        const MxGeo::MxAssemblyDocument docSnap = *m_host.assemblyDoc;
        auto localMeshes     = *m_host.prototypeMeshes;
        auto localInstMeshes = m_host.instanceMeshes ? *m_host.instanceMeshes : std::unordered_map<uint32_t, MxMesh::PartMeshData>{};
        const auto localExcl = m_host.protoMeshExcludedNodes ? *m_host.protoMeshExcludedNodes : std::unordered_set<uint32_t>{};
        const MotionOcc::NativeMotionDocument motionDocSnap = m_motionDoc;

        MxUi::AsyncTaskOptions diagOpts;
        diagOpts.title = QStringLiteral("模型自由度与约束奇异诊断");
        diagOpts.initialStage = QStringLiteral("正在后台构建约束雅可比矩阵并执行奇异值分解诊断...");
        diagOpts.cancellable = false;
        diagOpts.indeterminate = true;
        diagOpts.parent = m_host.mainWindow;

        MxUi::runAsyncWithProgress(diagOpts, [&](MxUi::AsyncTaskContext&) -> bool {
            report = MotionOcc::diagnoseNativeMotion(
                motionDocSnap, scenarioId,
                [&](int scId, MotionOcc::NativeMotionInput& outIn, QString& outErr) -> bool {
                    return MxMotionCore::MxNextMotionBridge::prepareMotionInput(
                        docSnap, localMeshes, motionDocSnap, scId, outIn, outErr, {}, &localInstMeshes, &localExcl);
                });
            return true;
        });
        return report;
    }

    bool MxMotionWorkbench::runLinearizationAndFrf(MotionOcc::LinearizedStateSpaceResult& outStateSpace,
                                                   MotionOcc::FrequencyResponseResult& outFrf,
                                                   QString* outError)
    {
        if (!m_host.assemblyDoc || !m_host.prototypeMeshes)
            return false;

        const MxGeo::MxAssemblyDocument docSnap = *m_host.assemblyDoc;
        auto localMeshes     = *m_host.prototypeMeshes;
        auto localInstMeshes = m_host.instanceMeshes ? *m_host.instanceMeshes : std::unordered_map<uint32_t, MxMesh::PartMeshData>{};
        const auto localExcl = m_host.protoMeshExcludedNodes ? *m_host.protoMeshExcludedNodes : std::unordered_set<uint32_t>{};
        const MotionOcc::NativeMotionDocument motionDocSnap = m_motionDoc;
        const bool hasSolvedSnap = m_hasSolvedResult;
        const MotionOcc::RigidResult solvedSnap = hasSolvedSnap ? m_lastResult : MotionOcc::RigidResult{};

        QString err;
        MxUi::AsyncTaskOptions linOpts;
        linOpts.title = QStringLiteral("状态空间线性化与频响分析");
        linOpts.initialStage = QStringLiteral("正在后台提取工作点状态空间矩阵与传递函数...");
        linOpts.cancellable = false;
        linOpts.indeterminate = true;
        linOpts.parent = m_host.mainWindow;

        const bool ok = MxUi::runAsyncWithProgress(linOpts, [&](MxUi::AsyncTaskContext&) -> bool {
            MotionOcc::NativeMotionInput prepared;
            if (!MxMotionCore::MxNextMotionBridge::prepareMotionInput(
                    docSnap, localMeshes, motionDocSnap, -1, prepared, err, {}, &localInstMeshes, &localExcl))
            {
                return false;
            }

            MotionOcc::LinearizationConfig cfg;
            cfg.operatingPointMode = hasSolvedSnap
                ? MotionOcc::LinearizationOperatingPointMode::SolvedFrame
                : MotionOcc::LinearizationOperatingPointMode::InitialAssembled;
            cfg.solvedFrameIndex = 0;

            QVector<MotionOcc::LinearizationChannelSpec> ins, outs;
            MotionOcc::MotionLinearizationEngine::discoverChannels(motionDocSnap, ins, outs);
            cfg.selectedInputs = ins;
            cfg.selectedOutputs = outs;

            if (!MotionOcc::MotionLinearizationEngine::compute(
                    prepared, cfg, outStateSpace, err, hasSolvedSnap ? &solvedSnap : nullptr))
            {
                return false;
            }

            if (!outStateSpace.inputKeys.isEmpty() && !outStateSpace.outputKeys.isEmpty())
            {
                MotionOcc::FrequencyResponseConfig frfCfg;
                MotionOcc::MotionLinearizationEngine::computeFrequencyResponse(outStateSpace, frfCfg, outFrf, err);
            }
            return true;
        });

        if (!ok)
        {
            if (outError) *outError = err;
            return false;
        }
        return true;
    }

    bool MxMotionWorkbench::exportJointLoadsToFile(const QString& filePath,
                                                   int jointId,
                                                   MotionOcc::NativeLoadFormat format,
                                                   QString* outError)
    {
        if (!m_hasSolvedResult)
        {
            if (outError) *outError = QStringLiteral("尚未完成求解，无法导出载荷");
            return false;
        }
        int targetJoint = jointId;
        if (targetJoint < 0)
        {
            const auto jArr = m_lastPreparedInput.document.collection(QStringLiteral("joints"));
            if (jArr.isEmpty())
            {
                if (outError) *outError = QStringLiteral("模型中无可用运动副");
                return false;
            }
            targetJoint = jArr.first().toObject().value(QStringLiteral("id")).toInt(0);
        }

        MotionOcc::NativeLoadSource src{QStringLiteral("joints"), targetJoint};
        MotionOcc::NativeLoadExportOptions opts;
        opts.format = format;
        opts.frames = (format == MotionOcc::NativeLoadFormat::Csv)
            ? MotionOcc::NativeLoadFrames::All
            : MotionOcc::NativeLoadFrames::Maximum;
        opts.nodeId = 1001;

        const MotionOcc::NativeMotionInput prepSnap = m_lastPreparedInput;
        const MotionOcc::RigidResult resSnap = m_lastResult;
        QString err;

        MxUi::AsyncTaskOptions expOpts;
        expOpts.title = QStringLiteral("导出运动副反力载荷");
        expOpts.initialStage = QStringLiteral("正在后台提取并写出载荷文件：%1 ...").arg(QFileInfo(filePath).fileName());
        expOpts.cancellable = false;
        expOpts.indeterminate = true;
        expOpts.parent = m_host.mainWindow;

        const bool ok = MxUi::runAsyncWithProgress(expOpts, [&](MxUi::AsyncTaskContext&) -> bool {
            return MotionOcc::exportNativeLoads(filePath, prepSnap, resSnap, src, opts, err);
        });
        if (!ok && outError)
            *outError = err;
        return ok;
    }

    bool MxMotionWorkbench::exportMxStructuralLoadCases(const QString& filePath,
                                                        int bodyId,
                                                        QString* outError)
    {
        if (!m_hasSolvedResult)
        {
            if (outError) *outError = QStringLiteral("尚未完成求解");
            return false;
        }
        int targetBody = bodyId;
        if (targetBody < 0)
        {
            for (const auto& pb : m_lastPreparedInput.bodies)
            {
                if (!pb.body.fixed)
                {
                    targetBody = pb.body.id;
                    break;
                }
            }
        }
        MotionOcc::NativeLoadCaseOptions opts;
        opts.analysisBodyId = targetBody;
        for (const auto& jv : m_lastPreparedInput.document.collection(QStringLiteral("joints")))
        {
            const auto j = jv.toObject();
            if (j.value(QStringLiteral("actionBodyId")).toInt(-1) == targetBody ||
                j.value(QStringLiteral("baseBodyId")).toInt(-1) == targetBody)
            {
                opts.jointIds.push_back(j.value(QStringLiteral("id")).toInt(-1));
            }
        }
        const MotionOcc::NativeMotionInput prepSnap = m_lastPreparedInput;
        const MotionOcc::RigidResult resSnap = m_lastResult;
        QString err;

        MxUi::AsyncTaskOptions caseOpts;
        caseOpts.title = QStringLiteral("导出结构静力载荷工况");
        caseOpts.initialStage = QStringLiteral("正在后台合成特征时刻载荷卡片：%1 ...").arg(QFileInfo(filePath).fileName());
        caseOpts.cancellable = false;
        caseOpts.indeterminate = true;
        caseOpts.parent = m_host.mainWindow;

        bool ok = MxUi::runAsyncWithProgress(caseOpts, [&](MxUi::AsyncTaskContext&) -> bool {
            return MotionOcc::exportNativeLoadCasesMx(filePath, prepSnap, resSnap, opts, 900001, err);
        });
        if (!ok && !opts.jointIds.empty())
        {
            // 若短时程或单调曲线不存在严格内部极值，回退按峰值载荷帧导出标准 .mx 节点载荷工况卡片
            ok = exportJointLoadsToFile(filePath, opts.jointIds.front(), MotionOcc::NativeLoadFormat::MxSimMx, &err);
        }
        if (!ok && outError)
            *outError = err;
        return ok;
    }

    void MxMotionWorkbench::rebuildFlexEvaluatorsAndTrajectories()
    {
        m_flexEvaluators.clear();
        m_cachedFlexAllFrameRange.clear();
        m_latestHotspotReport = {};
        if (!m_hasSolvedResult)
            return;

        m_flexEvaluators.resize(m_lastResult.flexBodies.size());
        for (std::size_t i = 0; i < m_lastResult.flexBodies.size(); ++i)
        {
            const auto& fb = m_lastResult.flexBodies[i];
            double E = 206000.0;
            double nu = 0.30;
            if (m_lastPreparedInput.geometry)
            {
                for (const auto& fg : m_lastPreparedInput.geometry->flexBodies)
                {
                    if (fg.id == fb.flexId || fg.bodyId == fb.bodyId)
                    {
                        if (fg.youngModulus > 0.0)
                            E = fg.youngModulus / 1000.0;
                        if (fg.poissonRatio > 0.0 && fg.poissonRatio < 0.495)
                            nu = fg.poissonRatio;
                        break;
                    }
                }
            }
            m_flexEvaluators[i].build(fb, E, nu);
            if (!m_latestHotspotReport.valid && m_flexEvaluators[i].hasStressBasis())
            {
                m_latestHotspotReport = m_flexEvaluators[i].evaluateVirtualGauge(
                    fb, m_lastResult.frames, MxMotionCore::FlexDynamicQuantity::VonMisesStress, -1);
            }
        }
    }

    void MxMotionWorkbench::setContourQuantity(MxMotionCore::FlexDynamicQuantity quantity)
    {
        m_contourQuantity = quantity;
        if (m_hasSolvedResult)
            m_postPlaybackViewActive = true;
        syncViewportSymbolsAndPostFrame();
    }

    void MxMotionWorkbench::setContourColormap(MxRender::ContourColormapKind cmap, bool discreteBands)
    {
        m_colormapKind = cmap;
        m_discreteIsoBands = discreteBands;
        if (m_hasSolvedResult)
            m_postPlaybackViewActive = true;
        syncViewportSymbolsAndPostFrame();
    }

    void MxMotionWorkbench::setDeformationScale(double scale)
    {
        m_deformScale = std::clamp(scale, 0.0, 1000.0);
        if (m_hasSolvedResult && !m_modalPreviewActive)
            m_postPlaybackViewActive = true;
        syncViewportSymbolsAndPostFrame();
    }

    int MxMotionWorkbench::currentAnimationFrameIndex() const
    {
        if (!m_hasSolvedResult || m_lastResult.frames.empty())
            return 0;
        const auto& frames = m_lastResult.frames;
        if (m_currentAnimTimeSec <= frames.front().seconds)
            return 0;
        if (m_currentAnimTimeSec >= frames.back().seconds)
            return static_cast<int>(frames.size()) - 1;
        for (std::size_t i = 0; i + 1 < frames.size(); ++i)
        {
            if (m_currentAnimTimeSec >= frames[i].seconds && m_currentAnimTimeSec <= frames[i + 1].seconds)
            {
                const double mid = 0.5 * (frames[i].seconds + frames[i + 1].seconds);
                return static_cast<int>(m_currentAnimTimeSec < mid ? i : i + 1);
            }
        }
        return 0;
    }

    void MxMotionWorkbench::seekAnimationFrame(int frameIndex)
    {
        if (!m_hasSolvedResult || m_lastResult.frames.empty())
            return;
        const int clamped = std::clamp(frameIndex, 0, static_cast<int>(m_lastResult.frames.size()) - 1);
        m_modalPreviewActive = false;
        m_postPlaybackViewActive = true;
        m_currentAnimTimeSec = m_lastResult.frames[static_cast<std::size_t>(clamped)].seconds;
        syncViewportSymbolsAndPostFrame();
        if (m_plotWidget)
            m_plotWidget->setPlaybackCursorTime(m_currentAnimTimeSec);
        if (m_schematicDlg)
            m_schematicDlg->syncDocument(m_motionDoc, lastSolvedResult(), clamped);
    }

    void MxMotionWorkbench::seekAnimationTime(double timeSec)
    {
        if (!m_hasSolvedResult || m_lastResult.frames.empty())
            return;
        m_modalPreviewActive = false;
        m_postPlaybackViewActive = true;
        m_currentAnimTimeSec = std::clamp(timeSec,
                                          m_lastResult.frames.front().seconds,
                                          m_lastResult.frames.back().seconds);
        syncViewportSymbolsAndPostFrame();
        if (m_plotWidget)
            m_plotWidget->setPlaybackCursorTime(m_currentAnimTimeSec);
        if (m_schematicDlg)
            m_schematicDlg->syncDocument(m_motionDoc, lastSolvedResult(), currentAnimationFrameIndex());
    }

    bool MxMotionWorkbench::jumpToPeakFlexHotspotFrame()
    {
        if (!m_hasSolvedResult || m_lastResult.flexBodies.empty() || m_flexEvaluators.empty())
            return false;
        const auto gauge = m_flexEvaluators.front().evaluateVirtualGauge(
            m_lastResult.flexBodies.front(), m_lastResult.frames, m_contourQuantity, -1);
        if (!gauge.valid)
            return false;
        m_latestHotspotReport = gauge;
        seekAnimationFrame(gauge.peakFrameIndex);
        return true;
    }

    void MxMotionWorkbench::setAnimationPlaying(bool playing)
    {
        if (playing)
        {
            if (m_hasSolvedResult && !m_lastResult.frames.empty() && !m_animLoop &&
                m_currentAnimTimeSec >= m_lastResult.frames.back().seconds - 1.0e-6)
            {
                m_currentAnimTimeSec = m_lastResult.frames.front().seconds;
            }
            m_animWallClock.restart();
            m_lastTickNs = 0;
            m_animTimer.start();
        }
        else
        {
            m_animTimer.stop();
        }
    }

    void MxMotionWorkbench::setAnimationSymbolsVisible(bool visible)
    {
        m_animShowSymbols = visible;
        if (m_host.postRenderState)
            m_host.postRenderState->showMultibodySymbols = visible;
        if (auto* ph = MechCommon::panelHostRef())
        {
            if (auto* w = ph->mainWidget())
            {
                if (auto* chk = w->findChild<QCheckBox*>(QStringLiteral("mxAnimShowSymbolsChk")))
                {
                    QSignalBlocker sb(chk);
                    chk->setChecked(visible);
                }
            }
        }
        syncViewportSymbolsAndPostFrame();
    }

    void MxMotionWorkbench::syncViewportSymbolsAndPostFrame()
    {
        if (!m_host.postRenderState || !m_host.assemblyDoc)
            return;

        auto& post = *m_host.postRenderState;
        post.jointGlyphs.clear();
        post.springs.clear();
        post.forceVectors.clear();
        post.spanGlyphs.clear();
        post.deformedFlexBatches.clear();
        post.hiddenRigidNodeIds.clear();
        post.trajectories.clear();

        std::unordered_map<int, QMatrix4x4> bodyDeltas;
        std::size_t leftF = 0, rightF = 0;
        double alpha = 0.0;

        // 1. 模态检查器振型动态预览态
        if (m_modalPreviewActive && !m_modalPreviewData.modalBasis.frequenciesHz.empty())
        {
            post.postAnimationActive = false;
            post.postNodeWorldMatrices.clear();

            for (int pid : m_motionDoc.bodyPartBindings.value(m_modalPreviewData.bodyId))
            {
                if (pid > 0)
                    post.hiddenRigidNodeIds.insert(static_cast<uint32_t>(pid));
            }

            const int mIdx = std::clamp(m_modalPreviewModeIdx, 0,
                                        static_cast<int>(m_modalPreviewData.modalBasis.frequenciesHz.size()) - 1);
            const double signedPhase = std::cos(m_modalPreviewPhase * 3.14159265358979323846);
            MotionOcc::FlexModeSample sample;
            QString err;
            if (MotionOcc::sampleFlexMode(m_modalPreviewData, mIdx, std::max(2.0, m_deformScale * 0.5),
                                          signedPhase, sample, err))
            {
                std::vector<float> xyz(sample.positions.size());
                for (std::size_t i = 0; i < sample.positions.size(); ++i)
                    xyz[i] = static_cast<float>(sample.positions[i]);
                std::vector<float> mag(sample.magnitudes.size());
                float minV = 0.0f, maxV = 1.0f;
                for (std::size_t i = 0; i < sample.magnitudes.size(); ++i)
                {
                    mag[i] = static_cast<float>(sample.magnitudes[i]);
                    maxV = std::max(maxV, mag[i]);
                }

                const auto& vpSet = m_host.primaryViewport
                    ? m_host.primaryViewport->renderSettings()
                    : MxRender::ViewportRenderSettings{};

                MxRender::DeformedBodyRenderBatch batch;
                batch.bodyId = m_modalPreviewData.bodyId;
                MxRender::MxPostOverlayBuilder::buildDeformedContourPrimitives(
                    xyz, mag, m_modalPreviewData.tetrahedra, m_modalPreviewData.surfaceTriangles,
                    minV, maxV, m_colormapKind, m_discreteIsoBands, 12,
                    vpSet.sectionEnabled, vpSet.sectionNormal, vpSet.sectionOffset,
                    post.showDeformedWireframe, batch.solidTris, batch.wireLines);
                post.deformedFlexBatches.push_back(std::move(batch));

                post.legendHud.visible = true;
                post.legendHud.quantityTitle = QStringLiteral("第 %1 阶固有模态振型").arg(mIdx + 1);
                post.legendHud.unitText = QStringLiteral("归一化幅值");
                post.legendHud.timeStepBanner = QStringLiteral("固有频率: %1 Hz").arg(sample.frequencyHz, 0, 'f', 2);
                post.legendHud.hotspotBanner.clear();
                post.legendHud.minValue = minV;
                post.legendHud.maxValue = maxV;
                post.legendHud.colormap = m_colormapKind;
                post.legendHud.discreteBands = m_discreteIsoBands;
            }
        }
        // 2. 瞬态动力学 / 运动学 / 准静态后处理回放与 20 物理量动应力变形云图
        else if (m_postPlaybackViewActive && m_hasSolvedResult && !m_lastResult.frames.empty())
        {
            post.postAnimationActive = true;
            const auto& frames = m_lastResult.frames;
            if (frames.size() == 1 || m_currentAnimTimeSec <= frames.front().seconds)
            {
                leftF = rightF = 0;
                alpha = 0.0;
            }
            else if (m_currentAnimTimeSec >= frames.back().seconds)
            {
                leftF = rightF = frames.size() - 1;
                alpha = 0.0;
            }
            else
            {
                for (std::size_t i = 0; i + 1 < frames.size(); ++i)
                {
                    if (m_currentAnimTimeSec >= frames[i].seconds && m_currentAnimTimeSec <= frames[i + 1].seconds)
                    {
                        leftF = i;
                        rightF = i + 1;
                        const double dt = std::max(1.0e-12, frames[i + 1].seconds - frames[i].seconds);
                        alpha = (m_currentAnimTimeSec - frames[i].seconds) / dt;
                        break;
                    }
                }
            }

            MxMotionCore::MxNextMotionBridge::evaluateFrameNodeTransforms(
                *m_host.assemblyDoc, m_lastPreparedInput.document, m_lastPreparedInput,
                m_lastResult, leftF, rightF, alpha, post.postNodeWorldMatrices, bodyDeltas);

            // 质心三维空间运动轨迹线
            if (m_showTrajectories && frames.size() >= 2)
            {
                static const QColor kTrailCols[] = {
                    QColor(32, 168, 232), QColor(242, 146, 36), QColor(52, 198, 118), QColor(186, 98, 238)
                };
                for (std::size_t b = 0; b < frames.front().bodies.size(); ++b)
                {
                    const int bid = frames.front().bodies[b].bodyId;
                    const auto p0 = frames.front().bodies[b].positionMm;
                    MxRender::TrajectoryTrail3D trail;
                    trail.color = kTrailCols[b % 4];
                    trail.points.reserve(frames.size());
                    float maxSpan = 0.0f;
                    for (const auto& fr : frames)
                    {
                        if (b < fr.bodies.size())
                        {
                            const auto& p = fr.bodies[b].positionMm;
                            const QVector3D wp(static_cast<float>(p[0]), static_cast<float>(p[1]), static_cast<float>(p[2]));
                            maxSpan = std::max(maxSpan, (wp - QVector3D(float(p0[0]), float(p0[1]), float(p0[2]))).length());
                            trail.points.push_back(wp);
                        }
                    }
                    if (maxSpan > 0.25f)
                    {
                        trail.activePointIndex = static_cast<int>(leftF);
                        post.trajectories.push_back(std::move(trail));
                    }
                }
            }

            // 柔性体动态变形网格与 20 物理量科学色标云图合成（完整支持逐帧自适应 vs 全程固定极值量程，以及统一/独立归一化/单柔体聚焦三种范围）
            const auto& vpSet = m_host.primaryViewport
                ? m_host.primaryViewport->renderSettings()
                : MxRender::ViewportRenderSettings{};

            auto queryAllFrameBodyRange = [&](std::size_t flexIdx) -> std::pair<float, float> {
                const auto cacheKey = std::make_pair(static_cast<int>(flexIdx), static_cast<int>(m_contourQuantity));
                auto itC = m_cachedFlexAllFrameRange.find(cacheKey);
                if (itC != m_cachedFlexAllFrameRange.end())
                    return itC->second;

                float allMin = std::numeric_limits<float>::max();
                float allMax = std::numeric_limits<float>::lowest();
                if (flexIdx < m_lastResult.flexBodies.size() && flexIdx < m_flexEvaluators.size())
                {
                    const auto& fb = m_lastResult.flexBodies[flexIdx];
                    const auto& ev = m_flexEvaluators[flexIdx];
                    std::vector<float> tmpXyz, tmpScalars;
                    QVector3D tmpHot;
                    for (std::size_t f = 0; f < frames.size(); ++f)
                    {
                        float fMin = 0.0f, fMax = 0.0f;
                        if (ev.evaluateFrame(fb, f, f, 0.0, 1.0, m_contourQuantity,
                                             tmpXyz, tmpScalars, fMin, fMax, tmpHot))
                        {
                            allMin = std::min(allMin, fMin);
                            allMax = std::max(allMax, fMax);
                        }
                    }
                }
                if (allMin > allMax)
                {
                    allMin = 0.0f;
                    allMax = 1.0e-6f;
                }
                const auto resPair = std::make_pair(allMin, allMax);
                m_cachedFlexAllFrameRange[cacheKey] = resPair;
                return resPair;
            };

            struct EvaluatedFlexSlice
            {
                std::size_t flexIdx = 0;
                std::vector<float> defXyz;
                std::vector<float> scalars;
                float frameMin = 0.0f;
                float frameMax = 0.0f;
                QVector3D hotPos;
            };
            std::vector<EvaluatedFlexSlice> slices;
            slices.reserve(m_lastResult.flexBodies.size());

            float unifiedFrameMin = std::numeric_limits<float>::max();
            float unifiedFrameMax = std::numeric_limits<float>::lowest();
            float unifiedAllMin   = std::numeric_limits<float>::max();
            float unifiedAllMax   = std::numeric_limits<float>::lowest();
            QVector3D bestHotPos;
            float bestHotVal = 0.0f;
            bool hasHotVal = false;

            for (std::size_t fi = 0; fi < m_lastResult.flexBodies.size() && fi < m_flexEvaluators.size(); ++fi)
            {
                if (m_contourFlexScope >= 0 && static_cast<int>(fi) != m_contourFlexScope)
                    continue;
                const auto& fb = m_lastResult.flexBodies[fi];
                const auto& ev = m_flexEvaluators[fi];
                if (!ev.isValid())
                    continue;

                EvaluatedFlexSlice s;
                s.flexIdx = fi;
                if (!ev.evaluateFrame(fb, leftF, rightF, alpha, m_deformScale, m_contourQuantity,
                                      s.defXyz, s.scalars, s.frameMin, s.frameMax, s.hotPos))
                {
                    continue;
                }
                unifiedFrameMin = std::min(unifiedFrameMin, s.frameMin);
                unifiedFrameMax = std::max(unifiedFrameMax, s.frameMax);
                if (!m_contourAdaptiveScale && m_contourFlexScope != -2)
                {
                    const auto [bAllMin, bAllMax] = queryAllFrameBodyRange(fi);
                    unifiedAllMin = std::min(unifiedAllMin, bAllMin);
                    unifiedAllMax = std::max(unifiedAllMax, bAllMax);
                }
                const float candExtreme = (std::abs(s.frameMax) >= std::abs(s.frameMin)) ? s.frameMax : s.frameMin;
                if (!hasHotVal || std::abs(candExtreme) >= std::abs(bestHotVal))
                {
                    bestHotVal = candExtreme;
                    bestHotPos = s.hotPos;
                    hasHotVal  = true;
                }
                slices.push_back(std::move(s));
            }

            for (auto& s : slices)
            {
                const auto& fb = m_lastResult.flexBodies[s.flexIdx];
                for (int pid : m_lastPreparedInput.document.bodyPartBindings.value(fb.bodyId))
                {
                    if (pid > 0)
                        post.hiddenRigidNodeIds.insert(static_cast<uint32_t>(pid));
                }

                float mapMin = s.frameMin;
                float mapMax = s.frameMax;
                if (m_contourFlexScope == -2)
                {
                    if (!m_contourAdaptiveScale)
                        std::tie(mapMin, mapMax) = queryAllFrameBodyRange(s.flexIdx);
                }
                else
                {
                    mapMin = m_contourAdaptiveScale ? unifiedFrameMin : unifiedAllMin;
                    mapMax = m_contourAdaptiveScale ? unifiedFrameMax : unifiedAllMax;
                }
                if (mapMax <= mapMin + 1.0e-9f)
                    mapMax = mapMin + 1.0e-6f;

                MxRender::DeformedBodyRenderBatch batch;
                batch.bodyId = fb.bodyId;
                batch.hasHotspot = true;
                batch.hotspotWorldPos = s.hotPos;
                MxRender::MxPostOverlayBuilder::buildDeformedContourPrimitives(
                    s.defXyz, s.scalars, fb.tetrahedra, fb.surfaceTriangles,
                    mapMin, mapMax, m_colormapKind, m_discreteIsoBands, 12,
                    vpSet.sectionEnabled, vpSet.sectionNormal, vpSet.sectionOffset,
                    post.showDeformedWireframe, batch.solidTris, batch.wireLines);
                post.deformedFlexBatches.push_back(std::move(batch));
            }

            if (!slices.empty())
            {
                const QString rawUnit = MxMotionCore::flexQuantityUnit(m_contourQuantity);
                const bool indepNorm = (m_contourFlexScope == -2);
                const float hudMin = indepNorm
                    ? 0.0f
                    : (m_contourAdaptiveScale ? unifiedFrameMin : unifiedAllMin);
                const float hudMax = indepNorm
                    ? 100.0f
                    : std::max(hudMin + 1.0e-6f, m_contourAdaptiveScale ? unifiedFrameMax : unifiedAllMax);

                post.legendHud.visible = true;
                post.legendHud.quantityTitle = MxMotionCore::flexQuantityDisplayName(m_contourQuantity);
                post.legendHud.unitText = indepNorm ? QStringLiteral("%") : rawUnit;
                post.legendHud.timeStepBanner = QStringLiteral("时间: %1 s  [帧 %2/%3]  变形: %4×")
                    .arg(m_currentAnimTimeSec, 0, 'f', 3)
                    .arg(leftF + 1)
                    .arg(frames.size())
                    .arg(m_deformScale, 0, 'f', 0);
                post.legendHud.hotspotBanner = QStringLiteral("当前帧极值: %1 %2")
                    .arg(bestHotVal, 0, 'g', 4)
                    .arg(rawUnit == QLatin1String("-") ? QString() : rawUnit);
                post.legendHud.minValue = hudMin;
                post.legendHud.maxValue = hudMax;
                post.legendHud.colormap = m_colormapKind;
                post.legendHud.discreteBands = m_discreteIsoBands;
            }
            else
            {
                post.legendHud.visible = false;
            }
        }
        else
        {
            post.postAnimationActive = false;
            post.postNodeWorldMatrices.clear();
            post.legendHud.visible = false;
        }

        // 3. 实时计算三维运动副、动态伸缩螺旋弹簧与外力矢量符号位置（前后处理全状态同源显示！）
        auto transformBodyPoint = [&](int bodyId, const QVector3D& initialWorldPt) -> QVector3D {
            auto it = bodyDeltas.find(bodyId);
            if (it != bodyDeltas.end())
                return it->second.map(initialWorldPt);
            return initialWorldPt;
        };
        auto transformBodyDir = [&](int bodyId, const QVector3D& initialWorldDir) -> QVector3D {
            auto it = bodyDeltas.find(bodyId);
            if (it != bodyDeltas.end())
                return it->second.mapVector(initialWorldDir).normalized();
            return initialWorldDir.normalized();
        };

        // 相机跟随目标构件平移联动：优先直接插值求解帧中的构件世界质心轨迹
        if (post.postAnimationActive && m_followBodyId >= 0)
        {
            QVector3D curCom(0, 0, 0);
            bool foundCom = false;
            if (!m_lastResult.frames.empty() && leftF < m_lastResult.frames.size() && rightF < m_lastResult.frames.size())
            {
                const auto& fL = m_lastResult.frames[leftF];
                const auto& fR = m_lastResult.frames[rightF];
                const MotionOcc::BodyState* bL = nullptr;
                const MotionOcc::BodyState* bR = nullptr;
                for (const auto& bs : fL.bodies) if (bs.bodyId == m_followBodyId) { bL = &bs; break; }
                for (const auto& bs : fR.bodies) if (bs.bodyId == m_followBodyId) { bR = &bs; break; }
                if (bL)
                {
                    if (!bR) bR = bL;
                    const float t = static_cast<float>(std::clamp(alpha, 0.0, 1.0));
                    const QVector3D pL(float(bL->positionMm[0]), float(bL->positionMm[1]), float(bL->positionMm[2]));
                    const QVector3D pR(float(bR->positionMm[0]), float(bR->positionMm[1]), float(bR->positionMm[2]));
                    curCom = (1.0f - t) * pL + t * pR;
                    foundCom = true;
                }
            }
            if (!foundCom)
            {
                const QJsonObject fBody = m_motionDoc.entity(QStringLiteral("bodies"), m_followBodyId);
                if (!fBody.isEmpty())
                {
                    curCom = transformBodyPoint(m_followBodyId, vec3FromJson(fBody.value(QStringLiteral("centerOfMass"))));
                    foundCom = true;
                }
            }
            if (foundCom)
            {
                if (m_followHasAnchor)
                {
                    const QVector3D delta = curCom - m_followLastBodyPos;
                    if (delta.lengthSquared() > 1.0e-8f)
                    {
                        if (m_host.primaryViewport)
                            m_host.primaryViewport->camera().setTarget(m_host.primaryViewport->camera().target() + delta);
                        if (m_host.secondaryViewport)
                            m_host.secondaryViewport->camera().setTarget(m_host.secondaryViewport->camera().target() + delta);
                    }
                }
                m_followLastBodyPos = curCom;
                m_followHasAnchor = true;
            }
        }
        else
        {
            m_followHasAnchor = false;
        }

        // 1:1 原版 mMotionJointSymbolHelper::computeSceneScale：按模型包围盒对角线与相机视跨度动态计算符号尺度（不再硬夹死 12.5..34mm）
        const MxGeo::BBox3D sceneBox = m_host.assemblyDoc->computeSceneWorldBounds(0.0f);
        const float bboxDiag = sceneBox.isValid() ? sceneBox.diagonal() : 0.0f;
        float camSpan = 0.0f;
        if (m_host.primaryViewport)
        {
            const auto& cam = m_host.primaryViewport->camera();
            camSpan = cam.isOrthographic()
                ? (cam.orthoHalfHeight() * 2.0f)
                : (2.0f * cam.distance() * std::tan(36.0f * 0.5f * 3.14159265358979323846f / 180.0f));
        }
        float refSpan = (bboxDiag > 1.0e-3f) ? bboxDiag : camSpan;
        if (bboxDiag > 1.0e-3f && camSpan > 1.0e-3f)
        {
            // 近距特写平滑收敛至 0.22 * bboxDiag 防符号遮挡局部零件，远距缩略按 0.25 * camSpan 抬升防退化为单像素噪点
            const float upperSpan = std::max(bboxDiag, camSpan * 0.25f);
            refSpan = std::clamp(camSpan, bboxDiag * 0.22f, upperSpan);
        }
        if (refSpan <= 1.0e-3f)
            refSpan = 100.0f;
        m_lastSymbolCamSpan = camSpan;
        const float sceneScale    = std::max(0.05f, refSpan * 0.055f);
        const float jointScale    = std::max(0.04f, sceneScale * 0.70f);
        const float auxGlyphScale = std::max(0.045f, sceneScale * 0.86f);
        const float forceScale    = std::max(0.06f, sceneScale * 1.38f);
        const float gravityScale  = std::max(0.06f, sceneScale * 1.32f);
        const float spanScale     = sceneScale * 1.35f;
        const QVector3D modelAnchorCenter = sceneBox.isValid() ? sceneBox.center() : QVector3D(0.0f, 0.0f, 0.0f);

        // 上下文敏感显隐判定（严格对齐原版 MotionExtensionPlugin::collectVisibleSymbols + mTreeView::setSymbolShow）：
        // - 打开具体实体面板时：仅显示该实体及其直接关联的目标运动副/驱动符号（运动体/接触/柔性体面板中 0 干扰符号）；
        // - 单击模型树分组节点时：显示该分组下全部启用实体的三维符号（单击几何/草图/网格树节点时隐藏多体符号）；
        // - 无面板且未停留在非多体分组（前处理总览或后处理动画回放）时：显示全部启用多体三维符号。
        const bool postMode     = post.postAnimationActive || m_modalPreviewActive;
        const bool hasPanel     = !postMode && !m_activeEditCollection.isEmpty();
        const bool hasFolder    = !postMode && !hasPanel && !m_activeTreeFolderKey.isEmpty();
        const bool overviewMode = postMode || (!hasPanel && !hasFolder);

        // 3a. 构建全部 17 种运动副与几何约束三维符号字典（支持万向节四矢量、垂直约束与恒速副双矢量）
        std::unordered_map<int, MxRender::JointGlyph3D> jointGlyphById;
        std::vector<int> jointOrder;
        QSet<int> visibleJointIds;

        for (const auto& jv : m_motionDoc.collection(QStringLiteral("joints")))
        {
            const QJsonObject j = jv.toObject();
            const int jid = j.value(QStringLiteral("id")).toInt(-1);
            const bool isEditedSelf = (hasPanel && m_activeEditCollection == QLatin1String("joints") && m_activeEditEntityId == jid);
            if (!j.value(QStringLiteral("enabled")).toBool(true) && !isEditedSelf)
                continue;
            const int aBody = j.value(QStringLiteral("actionBodyId")).toInt(-1);
            const int bBody = j.value(QStringLiteral("baseBodyId")).toInt(-1);
            const QString jt = j.value(QStringLiteral("jointType")).toString();

            MxRender::JointGlyph3D g;
            const QVector3D rawOrig = vec3FromJson(j.value(QStringLiteral("origin")));
            g.originWorld = transformBodyPoint(aBody, rawOrig);
            g.secondOriginWorld = transformBodyPoint(
                bBody >= 0 ? bBody : aBody,
                j.contains(QStringLiteral("secondOrigin")) ? vec3FromJson(j.value(QStringLiteral("secondOrigin"))) : rawOrig);
            g.axisWorld = transformBodyDir(aBody, vec3FromJson(j.value(QStringLiteral("axis")), QVector3D(0, 0, 1)));
            if (jt == QLatin1String("Universal"))
            {
                g.secondaryAxisWorld  = transformBodyDir(aBody, vec3FromJson(j.value(QStringLiteral("secondAxis")), QVector3D(1, 0, 0)));
                g.tertiaryAxisWorld   = transformBodyDir(bBody, vec3FromJson(j.value(QStringLiteral("baseSpinAxis")), QVector3D(0, 1, 0)));
                g.quaternaryAxisWorld = transformBodyDir(bBody, vec3FromJson(j.value(QStringLiteral("baseCrossAxis")), QVector3D(0, 0, 1)));
            }
            else
            {
                const QJsonValue secVal = j.contains(QStringLiteral("secondAxis"))
                    ? j.value(QStringLiteral("secondAxis"))
                    : (j.contains(QStringLiteral("axis2")) ? j.value(QStringLiteral("axis2")) : j.value(QStringLiteral("baseAxis")));
                g.secondaryAxisWorld = transformBodyDir(bBody, vec3FromJson(secVal, QVector3D(1, 0, 0)));
            }
            g.scaleMm          = jointScale;
            g.highlighted      = isEditedSelf;
            g.entityCollection = QStringLiteral("joints");
            g.entityId         = jid;

            if (jt == QLatin1String("Revolute"))                  g.kind = MxRender::JointGlyph3D::Kind::Revolute;
            else if (jt == QLatin1String("Translational") ||
                     jt == QLatin1String("Prismatic"))            g.kind = MxRender::JointGlyph3D::Kind::Prismatic;
            else if (jt == QLatin1String("Cylindrical"))          g.kind = MxRender::JointGlyph3D::Kind::Cylindrical;
            else if (jt == QLatin1String("Spherical"))            g.kind = MxRender::JointGlyph3D::Kind::Spherical;
            else if (jt == QLatin1String("Fixed"))                g.kind = MxRender::JointGlyph3D::Kind::Fixed;
            else if (jt == QLatin1String("Universal"))            g.kind = MxRender::JointGlyph3D::Kind::Universal;
            else if (jt == QLatin1String("ConstantVelocity"))     g.kind = MxRender::JointGlyph3D::Kind::ConstantVelocity;
            else if (jt == QLatin1String("Screw"))                g.kind = MxRender::JointGlyph3D::Kind::Screw;
            else if (jt == QLatin1String("Planar"))               g.kind = MxRender::JointGlyph3D::Kind::Planar;
            else if (jt == QLatin1String("PointLine"))            g.kind = MxRender::JointGlyph3D::Kind::PointLine;
            else if (jt == QLatin1String("PointPlane"))           g.kind = MxRender::JointGlyph3D::Kind::PointPlane;
            else if (jt == QLatin1String("PointOnSurface"))       g.kind = MxRender::JointGlyph3D::Kind::PointOnSurface;
            else if (jt == QLatin1String("PointOnCurve"))         g.kind = MxRender::JointGlyph3D::Kind::PointOnCurve;
            else if (jt == QLatin1String("CurveOnCurve"))         g.kind = MxRender::JointGlyph3D::Kind::CurveOnCurve;
            else if (jt == QLatin1String("Parallel"))             g.kind = MxRender::JointGlyph3D::Kind::Parallel;
            else if (jt == QLatin1String("Perpendicular"))        g.kind = MxRender::JointGlyph3D::Kind::Perpendicular;
            else if (jt == QLatin1String("Direction"))            g.kind = MxRender::JointGlyph3D::Kind::Direction;
            else                                                  g.kind = MxRender::JointGlyph3D::Kind::Generic;

            jointGlyphById[jid] = g;
            jointOrder.push_back(jid);
            if (overviewMode ||
                (hasFolder && m_activeTreeFolderKey == QLatin1String("__folder_joints__")) ||
                isEditedSelf)
            {
                visibleJointIds.insert(jid);
            }
        }

        // 检查传感器面板是否正在查看关节支反力或驱动出力（联动显示目标运动副与目标驱动符号）
        int sensorTargetDriveId = -1;
        if (hasPanel && m_activeEditCollection == QLatin1String("sensors") && m_activeEditEntityId >= 0)
        {
            const QJsonObject sRow = m_motionDoc.entity(QStringLiteral("sensors"), m_activeEditEntityId);
            const QString st = sRow.value(QStringLiteral("sensorType")).toString();
            if (st == QLatin1String("JointReaction"))
            {
                const int tJid = sRow.value(QStringLiteral("targetJointId")).toInt(-1);
                if (tJid >= 0) visibleJointIds.insert(tJid);
            }
            else if (st == QLatin1String("DriveActuation"))
            {
                sensorTargetDriveId = sRow.value(QStringLiteral("targetDriveId")).toInt(-1);
            }
        }

        std::vector<MxRender::JointGlyph3D> extraJointGlyphs;

        // 3b. 耦合副（1:1 齿轮外/内啮合点双圆、齿轮齿条、滑轮线缆 + 联动显示两个关联运动副符号）
        for (const auto& cv : m_motionDoc.collection(QStringLiteral("couplings")))
        {
            const QJsonObject c = cv.toObject();
            const int cid = c.value(QStringLiteral("id")).toInt(-1);
            const bool isEditedSelf = (hasPanel && m_activeEditCollection == QLatin1String("couplings") && m_activeEditEntityId == cid);
            if (!c.value(QStringLiteral("enabled")).toBool(true) && !isEditedSelf)
                continue;
            const bool showCoupling = overviewMode ||
                                      (hasFolder && m_activeTreeFolderKey == QLatin1String("__folder_couplings__")) ||
                                      isEditedSelf;
            if (!showCoupling)
                continue;

            const int j1 = c.contains(QStringLiteral("firstJointId"))
                ? c.value(QStringLiteral("firstJointId")).toInt(-1)
                : c.value(QStringLiteral("joint1Id")).toInt(-1);
            const int j2 = c.contains(QStringLiteral("secondJointId"))
                ? c.value(QStringLiteral("secondJointId")).toInt(-1)
                : c.value(QStringLiteral("joint2Id")).toInt(-1);
            if (isEditedSelf)
            {
                if (j1 >= 0) visibleJointIds.insert(j1);
                if (j2 >= 0) visibleJointIds.insert(j2);
            }

            auto it1 = jointGlyphById.find(j1);
            auto it2 = jointGlyphById.find(j2);
            if (it1 == jointGlyphById.end())
                continue;

            const QString ct = c.value(QStringLiteral("couplingType")).toString(QStringLiteral("Gear"));
            const double ratio = c.contains(QStringLiteral("gearRatio"))
                ? c.value(QStringLiteral("gearRatio")).toDouble(1.0)
                : c.value(QStringLiteral("ratio")).toDouble(1.0);

            MxRender::JointGlyph3D cg;
            if (ct == QLatin1String("GearRack"))      cg.kind = MxRender::JointGlyph3D::Kind::GearRack;
            else if (ct == QLatin1String("Cable"))    cg.kind = MxRender::JointGlyph3D::Kind::CableCoupling;
            else                                      cg.kind = MxRender::JointGlyph3D::Kind::Gear;

            cg.originWorld        = it1->second.originWorld;
            cg.axisWorld          = it1->second.axisWorld;
            cg.secondOriginWorld  = (it2 != jointGlyphById.end()) ? it2->second.originWorld : it1->second.originWorld;
            cg.secondaryAxisWorld = (it2 != jointGlyphById.end()) ? it2->second.axisWorld   : it1->second.axisWorld;
            cg.paramValue         = static_cast<float>(ratio);
            cg.scaleMm            = auxGlyphScale;
            cg.highlighted        = isEditedSelf;
            cg.entityCollection   = QStringLiteral("couplings");
            cg.entityId           = cid;
            extraJointGlyphs.push_back(cg);
        }

        // 3c. 关节驱动（蓝色旋转弧箭头 / 直线十字箭头 + 联动显示目标运动副符号）与运动体六自由度驱动
        for (const auto& dv : m_motionDoc.collection(QStringLiteral("drives")))
        {
            const QJsonObject d = dv.toObject();
            const int did = d.value(QStringLiteral("id")).toInt(-1);
            const bool isEditedSelf = (hasPanel && m_activeEditCollection == QLatin1String("drives") && m_activeEditEntityId == did);
            const bool isSensorRef  = (sensorTargetDriveId >= 0 && sensorTargetDriveId == did);
            if (!d.value(QStringLiteral("enabled")).toBool(true) && !isEditedSelf && !isSensorRef)
                continue;
            const bool showDrive = overviewMode ||
                                   (hasFolder && m_activeTreeFolderKey == QLatin1String("__folder_drives__")) ||
                                   isEditedSelf || isSensorRef;
            if (!showDrive)
                continue;

            const int jid = d.contains(QStringLiteral("targetJointId"))
                ? d.value(QStringLiteral("targetJointId")).toInt(-1)
                : d.value(QStringLiteral("jointId")).toInt(-1);
            if ((isEditedSelf || isSensorRef) && jid >= 0)
                visibleJointIds.insert(jid);

            auto it = jointGlyphById.find(jid);
            if (it == jointGlyphById.end())
                continue;

            const QString mt = d.value(QStringLiteral("motionType")).toString();
            bool isLinear = (it->second.kind == MxRender::JointGlyph3D::Kind::Prismatic);
            if (mt.compare(QLatin1String("Translation"), Qt::CaseInsensitive) == 0 ||
                mt.compare(QLatin1String("Linear"), Qt::CaseInsensitive) == 0)
                isLinear = true;
            else if (mt.compare(QLatin1String("Rotation"), Qt::CaseInsensitive) == 0 ||
                     mt.compare(QLatin1String("Rotary"), Qt::CaseInsensitive) == 0)
                isLinear = false;

            MxRender::JointGlyph3D dg = it->second;
            dg.kind             = isLinear ? MxRender::JointGlyph3D::Kind::DriveLinear
                                           : MxRender::JointGlyph3D::Kind::DriveRotary;
            dg.scaleMm          = auxGlyphScale;
            dg.highlighted      = isEditedSelf;
            dg.entityCollection = QStringLiteral("drives");
            dg.entityId         = did;
            extraJointGlyphs.push_back(dg);
        }

        for (const auto& bdv : m_motionDoc.collection(QStringLiteral("bodyDrives")))
        {
            const QJsonObject bd = bdv.toObject();
            const int bdid = bd.value(QStringLiteral("id")).toInt(-1);
            const bool isEditedSelf = (hasPanel && m_activeEditCollection == QLatin1String("bodyDrives") && m_activeEditEntityId == bdid);
            if (!bd.value(QStringLiteral("enabled")).toBool(true) && !isEditedSelf)
                continue;
            const bool showBd = overviewMode ||
                                (hasFolder && m_activeTreeFolderKey == QLatin1String("__folder_drives__")) ||
                                isEditedSelf;
            if (!showBd)
                continue;

            const int tBody = bd.value(QStringLiteral("targetBodyId")).toInt(-1);
            const QString mode = bd.value(QStringLiteral("bodyDriveMode")).toString(QStringLiteral("RotationSpeed"));
            const bool isLin = mode.startsWith(QLatin1String("Linear"), Qt::CaseInsensitive);

            MxRender::JointGlyph3D bdg;
            bdg.kind = isLin ? MxRender::JointGlyph3D::Kind::DriveLinear : MxRender::JointGlyph3D::Kind::DriveRotary;
            bdg.originWorld      = transformBodyPoint(tBody, vec3FromJson(bd.value(QStringLiteral("origin"))));
            bdg.axisWorld        = transformBodyDir(tBody, vec3FromJson(bd.value(QStringLiteral("axis")), QVector3D(0, 0, 1)));
            bdg.scaleMm          = auxGlyphScale;
            bdg.highlighted      = isEditedSelf;
            bdg.entityCollection = QStringLiteral("bodyDrives");
            bdg.entityId         = bdid;
            extraJointGlyphs.push_back(bdg);
        }

        // 3d. 参考标记点三色坐标轴
        for (const auto& mv : m_motionDoc.collection(QStringLiteral("markers")))
        {
            const QJsonObject m = mv.toObject();
            const int mid = m.value(QStringLiteral("id")).toInt(-1);
            const bool isEditedSelf = (hasPanel && m_activeEditCollection == QLatin1String("markers") && m_activeEditEntityId == mid);
            if (!m.value(QStringLiteral("enabled")).toBool(true) && !isEditedSelf)
                continue;
            const bool showMarker = overviewMode ||
                                    (hasFolder && m_activeTreeFolderKey == QLatin1String("__folder_markers__")) ||
                                    isEditedSelf;
            if (!showMarker)
                continue;

            const int bid = m.value(QStringLiteral("bodyId")).toInt(-1);
            const QJsonObject rotObj = m.value(QStringLiteral("localRotation")).toObject();
            QQuaternion q(float(rotObj.value(QStringLiteral("w")).toDouble(1.0)),
                          float(rotObj.value(QStringLiteral("x")).toDouble(0.0)),
                          float(rotObj.value(QStringLiteral("y")).toDouble(0.0)),
                          float(rotObj.value(QStringLiteral("z")).toDouble(0.0)));
            if (q.lengthSquared() < 1.0e-6f) q = QQuaternion();
            q.normalize();

            MxRender::JointGlyph3D mg;
            mg.kind               = MxRender::JointGlyph3D::Kind::MarkerTriad;
            mg.originWorld        = transformBodyPoint(bid, bodyLocalToWorldPoint(bid, vec3FromJson(m.value(QStringLiteral("localPosition")))));
            mg.axisWorld          = transformBodyDir(bid, q.rotatedVector(QVector3D(0, 0, 1)));
            mg.secondaryAxisWorld = transformBodyDir(bid, q.rotatedVector(QVector3D(1, 0, 0)));
            mg.scaleMm            = auxGlyphScale;
            mg.highlighted        = isEditedSelf;
            mg.entityCollection   = QStringLiteral("markers");
            mg.entityId           = mid;
            extraJointGlyphs.push_back(mg);
        }

        // 3e. 弹簧阻尼器（1:1 原版 6 半波折线弹簧 + 同轴 C-T 阻尼筒活塞：体点弹簧 / 拉压弹簧 / 扭转弹簧并联框）与止挡/只拉绳索
        for (const auto& sv : m_motionDoc.collection(QStringLiteral("springs")))
        {
            const QJsonObject s = sv.toObject();
            const int sid = s.value(QStringLiteral("id")).toInt(-1);
            const bool isEditedSelf = (hasPanel && m_activeEditCollection == QLatin1String("springs") && m_activeEditEntityId == sid);
            if (!s.value(QStringLiteral("enabled")).toBool(true) && !isEditedSelf)
                continue;
            const bool showSpring = overviewMode ||
                                    (hasFolder && m_activeTreeFolderKey == QLatin1String("__folder_springs__")) ||
                                    isEditedSelf;
            if (!showSpring)
                continue;

            const QString st = s.value(QStringLiteral("springType")).toString(QStringLiteral("BodyPoint"));
            const bool dampOn = s.contains(QStringLiteral("dampingEnabled"))
                ? s.value(QStringLiteral("dampingEnabled")).toBool(false)
                : (std::abs(s.value(QStringLiteral("damping")).toDouble(0.0)) > 1.0e-9 ||
                   !s.value(QStringLiteral("dampingFunction")).toString().trimmed().isEmpty());

            if (st == QLatin1String("Torsional") || st == QLatin1String("Translational"))
            {
                const int jid = s.value(QStringLiteral("jointId")).toInt(-1);
                auto jit = jointGlyphById.find(jid);
                if (jit != jointGlyphById.end())
                {
                    MxRender::JointGlyph3D sg = jit->second;
                    sg.kind = (st == QLatin1String("Torsional"))
                        ? MxRender::JointGlyph3D::Kind::TorsionSpring
                        : MxRender::JointGlyph3D::Kind::TranslationalSpring;
                    sg.scaleMm          = auxGlyphScale;
                    sg.dampingEnabled   = dampOn;
                    sg.highlighted      = isEditedSelf;
                    sg.entityCollection = QStringLiteral("springs");
                    sg.entityId         = sid;
                    extraJointGlyphs.push_back(sg);
                }
                continue;
            }

            const int bi = s.value(QStringLiteral("bodyIId")).toInt(-1);
            const int bj = s.value(QStringLiteral("bodyJId")).toInt(-1);
            const QVector3D rawA = vec3FromJson(s.contains(QStringLiteral("pointA")) ? s.value(QStringLiteral("pointA")) : s.value(QStringLiteral("localI")));
            const QVector3D rawB = vec3FromJson(s.contains(QStringLiteral("pointB")) ? s.value(QStringLiteral("pointB")) : s.value(QStringLiteral("localJ")),
                                                rawA + QVector3D(0.0f, 0.0f, -40.0f));
            MxRender::HelicalSpring3D sp;
            sp.endAWorld        = transformBodyPoint(bi, rawA);
            sp.endBWorld        = transformBodyPoint(bj, rawB);
            sp.sceneScaleMm     = sceneScale;
            sp.coilRadiusMm     = sceneScale * 0.16f;
            sp.coilTurns        = 6;
            sp.dampingEnabled   = dampOn;
            sp.color            = QColor(0, 128, 255);
            sp.highlighted      = isEditedSelf;
            sp.entityCollection = QStringLiteral("springs");
            sp.entityId         = sid;
            post.springs.push_back(sp);
        }

        for (const char* scCol : {"softStops", "tensionCables"})
        {
            const QString colStr = QLatin1String(scCol);
            const bool isCable = (colStr == QLatin1String("tensionCables"));
            for (const auto& v : m_motionDoc.collection(colStr))
            {
                const QJsonObject o = v.toObject();
                const int id = o.value(QStringLiteral("id")).toInt(-1);
                const bool isEditedSelf = (hasPanel && m_activeEditCollection == colStr && m_activeEditEntityId == id);
                if (!o.value(QStringLiteral("enabled")).toBool(true) && !isEditedSelf)
                    continue;
                const bool showSc = overviewMode ||
                                    (hasFolder && m_activeTreeFolderKey == QLatin1String("__folder_forces__")) ||
                                    isEditedSelf;
                if (!showSc)
                    continue;

                const int bi = o.value(QStringLiteral("bodyIId")).toInt(-1);
                const int bj = o.value(QStringLiteral("bodyJId")).toInt(-1);
                MxRender::SpanOverlayGlyph3D sg;
                sg.kind = isCable ? MxRender::SpanOverlayGlyph3D::Kind::TensionCable
                                  : MxRender::SpanOverlayGlyph3D::Kind::SoftStop;
                sg.pointAWorld      = transformBodyPoint(bi, vec3FromJson(o.value(QStringLiteral("localI"))));
                sg.pointBWorld      = transformBodyPoint(bj, vec3FromJson(o.value(QStringLiteral("localJ"))));
                sg.scaleMm          = spanScale;
                sg.color            = isCable ? QColor(42, 182, 198) : QColor(232, 132, 52);
                sg.highlighted      = isEditedSelf;
                sg.entityCollection = colStr;
                sg.entityId         = id;
                post.spanGlyphs.push_back(sg);
            }
        }

        // 3f. 五类力元集合（矢量力/力矩、标量力/力矩、三点力/力矩）与六向橡胶波纹衬套（1:1 琥珀金 204,153,0）
        for (const char* fColName : {"vectorForces", "scalarForces", "scalarTorques", "threePointForces", "threePointTorques"})
        {
            const QString colStr = QLatin1String(fColName);
            for (const auto& fv : m_motionDoc.collection(colStr))
            {
                const QJsonObject f = fv.toObject();
                const int fid = f.value(QStringLiteral("id")).toInt(-1);
                const bool isEditedSelf = (hasPanel && m_activeEditCollection == colStr && m_activeEditEntityId == fid);
                if (!f.value(QStringLiteral("enabled")).toBool(true) && !isEditedSelf)
                    continue;
                const bool showForce = overviewMode ||
                                       (hasFolder && m_activeTreeFolderKey == QLatin1String("__folder_forces__")) ||
                                       isEditedSelf;
                if (!showForce)
                    continue;

                QString lt = f.value(QStringLiteral("loadType")).toString(QStringLiteral("Force"));
                if (colStr == QLatin1String("scalarForces"))           lt = QStringLiteral("ScalarForce");
                else if (colStr == QLatin1String("scalarTorques"))     lt = QStringLiteral("ScalarTorque");
                else if (colStr == QLatin1String("threePointForces"))  lt = QStringLiteral("TriForce");
                else if (colStr == QLatin1String("threePointTorques")) lt = QStringLiteral("TriTorque");

                const int aBody = f.contains(QStringLiteral("actionBodyId"))
                    ? f.value(QStringLiteral("actionBodyId")).toInt(-1)
                    : (f.contains(QStringLiteral("bodyIId")) ? f.value(QStringLiteral("bodyIId")).toInt(-1)
                                                             : f.value(QStringLiteral("bodyId")).toInt(-1));
                const int bBody = f.contains(QStringLiteral("baseBodyId"))
                    ? f.value(QStringLiteral("baseBodyId")).toInt(-1)
                    : f.value(QStringLiteral("bodyJId")).toInt(-1);
                const QJsonValue ptVal = f.contains(QStringLiteral("actionPoint"))
                    ? f.value(QStringLiteral("actionPoint"))
                    : (f.contains(QStringLiteral("localI")) ? f.value(QStringLiteral("localI")) : f.value(QStringLiteral("origin")));
                const QVector3D actWorld = transformBodyPoint(aBody, vec3FromJson(ptVal));

                if (lt == QLatin1String("Bushing"))
                {
                    MxRender::JointGlyph3D bg;
                    bg.kind             = MxRender::JointGlyph3D::Kind::Bushing;
                    bg.originWorld      = actWorld;
                    bg.axisWorld        = transformBodyDir(aBody, vec3FromJson(f.value(QStringLiteral("direction")), QVector3D(0, 0, 1)));
                    bg.scaleMm          = auxGlyphScale;
                    bg.highlighted      = isEditedSelf;
                    bg.entityCollection = colStr;
                    bg.entityId         = fid;
                    extraJointGlyphs.push_back(bg);
                    continue;
                }

                QVector3D dirW = vec3FromJson(
                    f.contains(QStringLiteral("direction")) ? f.value(QStringLiteral("direction"))
                        : (f.contains(QStringLiteral("fixedDirection")) ? f.value(QStringLiteral("fixedDirection"))
                        : (f.contains(QStringLiteral("fixedAxis")) ? f.value(QStringLiteral("fixedAxis")) : f.value(QStringLiteral("vector")))),
                    QVector3D(0, 0, -1));

                const bool hasBasePt = f.contains(QStringLiteral("basePoint")) || f.contains(QStringLiteral("localJ"));
                const QVector3D baseW = hasBasePt
                    ? transformBodyPoint(bBody, vec3FromJson(f.contains(QStringLiteral("basePoint")) ? f.value(QStringLiteral("basePoint")) : f.value(QStringLiteral("localJ"))))
                    : (actWorld + QVector3D(0.0f, 0.0f, -40.0f));

                if (lt == QLatin1String("ScalarForce"))
                {
                    const int sDirMode = f.value(QStringLiteral("directionMode")).isDouble()
                        ? f.value(QStringLiteral("directionMode")).toInt(0) : 0;
                    if (sDirMode == 1 && f.contains(QStringLiteral("fixedDirection")))
                        dirW = vec3FromJson(f.value(QStringLiteral("fixedDirection")), QVector3D(0, 0, -1));
                    else if ((baseW - actWorld).lengthSquared() > 1.0e-6f)
                        dirW = (baseW - actWorld).normalized();
                }
                else if (lt == QLatin1String("ScalarTorque"))
                {
                    const int axisMode = f.value(QStringLiteral("axisMode")).toInt(0);
                    if (axisMode == 1 || !hasBasePt || (baseW - actWorld).lengthSquared() <= 1.0e-6f)
                        dirW = vec3FromJson(f.contains(QStringLiteral("fixedAxis")) ? f.value(QStringLiteral("fixedAxis")) : f.value(QStringLiteral("direction")),
                                            QVector3D(0, 0, 1));
                    else
                        dirW = (baseW - actWorld).normalized();
                }
                else if (lt == QLatin1String("TriForce") || lt == QLatin1String("TriTorque"))
                {
                    const QJsonValue origV = f.contains(QStringLiteral("originPoint")) ? f.value(QStringLiteral("originPoint")) : f.value(QStringLiteral("localOrigin"));
                    const QJsonValue targV = f.contains(QStringLiteral("targetPoint")) ? f.value(QStringLiteral("targetPoint")) : f.value(QStringLiteral("localTarget"));
                    const QVector3D p2 = transformBodyPoint(f.value(QStringLiteral("originBodyId")).toInt(-1), vec3FromJson(origV));
                    const QVector3D p3 = transformBodyPoint(f.value(QStringLiteral("targetBodyId")).toInt(-1), vec3FromJson(targV));
                    if ((p3 - p2).lengthSquared() > 1.0e-6f)
                        dirW = (p3 - p2).normalized();
                }
                else if (f.value(QStringLiteral("directionMode")).toString() == QLatin1String("BodyFixed"))
                {
                    dirW = transformBodyDir(aBody, dirW);
                }
                if (dirW.lengthSquared() <= 1.0e-8f)
                    continue;

                MxRender::ForceVectorGlyph3D fg;
                fg.originWorld      = actWorld;
                fg.directionWorld   = dirW.normalized();
                fg.sceneScaleMm     = forceScale;
                fg.lengthMm         = forceScale * 1.60f;
                fg.isTorque         = lt.contains(QStringLiteral("Torque"), Qt::CaseInsensitive);
                fg.highlighted      = isEditedSelf;
                fg.color            = QColor(204, 153, 0);
                fg.entityCollection = colStr;
                fg.entityId         = fid;
                post.forceVectors.push_back(fg);
            }
        }

        // 3g. 机电液作动器（液压缸 / EHA / EMA 伸缩缸筒活塞或关节挂载符号）与测距/测角传感器
        for (const char* actCol : {"hydraulicCylinders", "ehaActuators", "emaActuators", "hydraulicMotors", "electricMotors"})
        {
            const QString colStr = QLatin1String(actCol);
            const bool isRotaryMotor = (colStr == QLatin1String("hydraulicMotors") || colStr == QLatin1String("electricMotors"));
            for (const auto& av : m_motionDoc.collection(colStr))
            {
                const QJsonObject a = av.toObject();
                const int aid = a.value(QStringLiteral("id")).toInt(-1);
                const bool isEditedSelf = (hasPanel && m_activeEditCollection == colStr && m_activeEditEntityId == aid);
                if (!a.value(QStringLiteral("enabled")).toBool(true) && !isEditedSelf)
                    continue;
                const bool showAct = overviewMode ||
                                     (hasFolder && (m_activeTreeFolderKey == QLatin1String("__folder_multiphysics__") ||
                                                    m_activeTreeFolderKey.startsWith(QLatin1String("__folder_mp_")))) ||
                                     isEditedSelf;
                if (!showAct)
                    continue;

                const QString mountMode = a.value(QStringLiteral("mountMode")).toString();
                const int tJid = a.contains(QStringLiteral("targetJointId"))
                    ? a.value(QStringLiteral("targetJointId")).toInt(-1)
                    : a.value(QStringLiteral("jointId")).toInt(-1);
                const bool hasExplicitPts = a.contains(QStringLiteral("pointA")) || a.contains(QStringLiteral("localI"));
                if (isRotaryMotor || mountMode == QLatin1String("Joint") || (tJid >= 0 && !hasExplicitPts))
                {
                    if (isEditedSelf && tJid >= 0)
                        visibleJointIds.insert(tJid);
                    if (!isRotaryMotor)
                    {
                        auto jit = jointGlyphById.find(tJid);
                        if (jit != jointGlyphById.end())
                        {
                            MxRender::SpanOverlayGlyph3D sg;
                            sg.kind             = MxRender::SpanOverlayGlyph3D::Kind::HydraulicCylinder;
                            sg.pointAWorld      = jit->second.originWorld - jit->second.axisWorld * (0.95f * sceneScale);
                            sg.pointBWorld      = jit->second.originWorld + jit->second.axisWorld * (0.95f * sceneScale);
                            sg.scaleMm          = spanScale;
                            sg.color            = (colStr == QLatin1String("hydraulicCylinders")) ? QColor(36, 142, 218) : QColor(42, 168, 146);
                            sg.highlighted      = isEditedSelf;
                            sg.entityCollection = colStr;
                            sg.entityId         = aid;
                            post.spanGlyphs.push_back(sg);
                            continue;
                        }
                    }
                    continue;
                }

                const int bA = a.contains(QStringLiteral("bodyAId")) ? a.value(QStringLiteral("bodyAId")).toInt(-1) : a.value(QStringLiteral("bodyIId")).toInt(-1);
                const int bB = a.contains(QStringLiteral("bodyBId")) ? a.value(QStringLiteral("bodyBId")).toInt(-1) : a.value(QStringLiteral("bodyJId")).toInt(-1);
                if (bA < 0 && bB < 0 && !hasExplicitPts)
                    continue;
                const QVector3D initWorldA = a.contains(QStringLiteral("pointA"))
                    ? vec3FromJson(a.value(QStringLiteral("pointA")))
                    : bodyLocalToWorldPoint(bA, vec3FromJson(a.value(QStringLiteral("localI"))));
                const QVector3D initWorldB = a.contains(QStringLiteral("pointB"))
                    ? vec3FromJson(a.value(QStringLiteral("pointB")), initWorldA + QVector3D(0, 0, 50))
                    : bodyLocalToWorldPoint(bB, vec3FromJson(a.value(QStringLiteral("localJ")), QVector3D(0, 0, 50)));

                MxRender::SpanOverlayGlyph3D sg;
                sg.kind             = MxRender::SpanOverlayGlyph3D::Kind::HydraulicCylinder;
                sg.pointAWorld      = transformBodyPoint(bA, initWorldA);
                sg.pointBWorld      = transformBodyPoint(bB, initWorldB);
                sg.scaleMm          = spanScale;
                sg.color            = (colStr == QLatin1String("hydraulicCylinders")) ? QColor(36, 142, 218) : QColor(42, 168, 146);
                sg.highlighted      = isEditedSelf;
                sg.entityCollection = colStr;
                sg.entityId         = aid;
                post.spanGlyphs.push_back(sg);
            }
        }

        for (const auto& sv : m_motionDoc.collection(QStringLiteral("sensors")))
        {
            const QJsonObject s = sv.toObject();
            const int sid = s.value(QStringLiteral("id")).toInt(-1);
            const bool isEditedSelf = (hasPanel && m_activeEditCollection == QLatin1String("sensors") && m_activeEditEntityId == sid);
            if (!s.value(QStringLiteral("enabled")).toBool(true) && !isEditedSelf)
                continue;
            const bool showSensor = overviewMode ||
                                    (hasFolder && m_activeTreeFolderKey == QLatin1String("__folder_sensors__")) ||
                                    isEditedSelf;
            if (!showSensor)
                continue;

            const QString st = s.value(QStringLiteral("sensorType")).toString();
            if (st != QLatin1String("Distance") && st != QLatin1String("Angle"))
                continue;
            int bA = s.value(QStringLiteral("targetBodyId")).toInt(s.value(QStringLiteral("bodyAId")).toInt(-1));
            int bB = s.value(QStringLiteral("referenceBodyId")).toInt(s.value(QStringLiteral("bodyBId")).toInt(-1));
            if (bA < 0 && bB < 0 && !s.contains(QStringLiteral("pointA")))
                continue;
            QVector3D initWorldA = s.contains(QStringLiteral("pointA"))
                ? vec3FromJson(s.value(QStringLiteral("pointA")))
                : bodyLocalToWorldPoint(bA, QVector3D(0.0f, 0.0f, 0.0f));
            QVector3D initWorldB = s.contains(QStringLiteral("pointB"))
                ? vec3FromJson(s.value(QStringLiteral("pointB")), initWorldA + QVector3D(50.0f, 0.0f, 0.0f))
                : (bB >= 0 ? bodyLocalToWorldPoint(bB, QVector3D(0.0f, 0.0f, 0.0f)) : (initWorldA + QVector3D(50.0f, 0.0f, 0.0f)));
            if (s.value(QStringLiteral("pointA")).toObject().contains(QStringLiteral("localPos")))
            {
                const QJsonObject pa = s.value(QStringLiteral("pointA")).toObject();
                bA = pa.value(QStringLiteral("bodyId")).toInt(bA);
                initWorldA = bodyLocalToWorldPoint(bA, vec3FromJson(pa.value(QStringLiteral("localPos"))));
            }
            if (s.value(QStringLiteral("pointB")).toObject().contains(QStringLiteral("localPos")))
            {
                const QJsonObject pb = s.value(QStringLiteral("pointB")).toObject();
                bB = pb.value(QStringLiteral("bodyId")).toInt(bB);
                initWorldB = bodyLocalToWorldPoint(bB, vec3FromJson(pb.value(QStringLiteral("localPos")), QVector3D(50, 0, 0)));
            }
            MxRender::SpanOverlayGlyph3D sg;
            sg.kind             = MxRender::SpanOverlayGlyph3D::Kind::DistanceSensor;
            sg.pointAWorld      = transformBodyPoint(bA, initWorldA);
            sg.pointBWorld      = transformBodyPoint(bB, initWorldB);
            sg.scaleMm          = spanScale;
            sg.color            = QColor(28, 188, 216);
            sg.highlighted      = isEditedSelf;
            sg.entityCollection = QStringLiteral("sensors");
            sg.entityId         = sid;
            post.spanGlyphs.push_back(sg);
        }

        // 3h. 求解方案重力加速度三维符号（1:1 原版 motionGravity_<id>：三圆环尾球 + 重力轴圆锥 + 立体矢量字母 "G"，深橙红 230,95,0）
        if ((hasPanel && m_activeEditCollection == QLatin1String("scenarios")) ||
            (hasFolder && m_activeTreeFolderKey == QLatin1String("__folder_scenarios__")))
        {
            for (const auto& scv : m_motionDoc.collection(QStringLiteral("scenarios")))
            {
                const QJsonObject sc = scv.toObject();
                const int scId = sc.value(QStringLiteral("id")).toInt(-1);
                const bool isEditedSc = (hasPanel && m_activeEditCollection == QLatin1String("scenarios") && m_activeEditEntityId == scId);
                if (hasPanel && !isEditedSc)
                    continue;
                if (!hasPanel && !sc.value(QStringLiteral("enabled")).toBool(true))
                    continue;
                const QVector3D grav = vec3FromJson(sc.value(QStringLiteral("gravity")), QVector3D(0.0f, 0.0f, -9806.65f));
                if (grav.lengthSquared() <= 1.0e-12f)
                    continue;

                MxRender::JointGlyph3D gg;
                gg.kind             = MxRender::JointGlyph3D::Kind::Gravity;
                gg.originWorld      = modelAnchorCenter;
                gg.axisWorld        = grav.normalized();
                gg.scaleMm          = gravityScale;
                gg.highlighted      = isEditedSc;
                gg.entityCollection = QStringLiteral("scenarios");
                gg.entityId         = scId;
                extraJointGlyphs.push_back(gg);
            }
        }

        // 按顺序先压入可见运动副符号（确保与扭簧/驱动同心时射线拾取优先命中基础运动副），再压入耦合副/驱动/弹簧/衬套/标记点/重力符号
        for (int jid : jointOrder)
        {
            if (visibleJointIds.contains(jid))
                post.jointGlyphs.push_back(jointGlyphById[jid]);
        }
        for (const auto& eg : extraJointGlyphs)
            post.jointGlyphs.push_back(eg);

        // 3i. 表面干涉/最小净空最近点三维向量连线与虚拟应变片三维红色探针
        if (m_clearanceOverlayVisible)
        {
            MxRender::SpanOverlayGlyph3D cg;
            cg.kind        = MxRender::SpanOverlayGlyph3D::Kind::ClearanceVector;
            cg.pointAWorld = m_clearancePtA;
            cg.pointBWorld = m_clearancePtB;
            cg.scaleMm     = spanScale;
            cg.color       = (m_clearanceSignedDistMm < 0.0) ? QColor(238, 42, 52) : QColor(26, 198, 122);
            post.spanGlyphs.push_back(cg);
        }

        if (m_strainProbeVisible)
        {
            QVector3D probePos = m_strainProbeWorldPos;
            if (post.postAnimationActive && m_strainProbeFlexBodyId >= 0 &&
                m_strainProbeFlexBodyId < static_cast<int>(m_lastResult.flexBodies.size()))
            {
                const auto& fb = m_lastResult.flexBodies[static_cast<std::size_t>(m_strainProbeFlexBodyId)];
                if (leftF < fb.nodePositions.size())
                {
                    const auto& np = fb.nodePositions[leftF];
                    const std::size_t base = static_cast<std::size_t>(std::max(0, m_strainProbeNodeIdx)) * 3;
                    if (base + 2 < np.size())
                        probePos = QVector3D(float(np[base]), float(np[base + 1]), float(np[base + 2]));
                }
            }
            MxRender::JointGlyph3D pg;
            pg.kind        = MxRender::JointGlyph3D::Kind::StrainProbe;
            pg.originWorld = probePos;
            pg.axisWorld   = QVector3D(0, 0, 1);
            pg.scaleMm     = sceneScale;
            post.jointGlyphs.push_back(pg);
        }

        MxRender::MxBgfxContext::instance().requestFrame();
    }

    bool MxMotionWorkbench::pickAndActivateMotionGlyphAtRay(const QVector3D& rayOrigin,
                                                            const QVector3D& rayDir,
                                                            float pickRadiusMm)
    {
        if (!m_host.postRenderState || !m_host.postRenderState->showMultibodySymbols)
            return false;
        // 若当前某个点/轴/部件/有限元节点拾取器正处于激活采集态，让位给几何拾取器！
        if (MxUi::MxPickTargetHub::instance().hasActiveReceiver() || m_activePanelPickReceiver != nullptr)
            return false;

        const QVector3D rd = rayDir.normalized();
        if (rd.lengthSquared() < 1.0e-6f)
            return false;

        auto rayPointDist = [&](const QVector3D& pt, float& outDepth) -> float {
            const QVector3D v = pt - rayOrigin;
            outDepth = QVector3D::dotProduct(v, rd);
            const QVector3D closest = rayOrigin + rd * outDepth;
            return (pt - closest).length();
        };

        auto raySegmentDist = [&](const QVector3D& a, const QVector3D& b, float& outDepth) -> float {
            const QVector3D u = rd;
            const QVector3D v = b - a;
            const QVector3D w = rayOrigin - a;
            const float uu = QVector3D::dotProduct(u, u);
            const float uv = QVector3D::dotProduct(u, v);
            const float vv = QVector3D::dotProduct(v, v);
            const float uw = QVector3D::dotProduct(u, w);
            const float vw = QVector3D::dotProduct(v, w);
            const float denom = uu * vv - uv * uv;
            float sc = 0.0f, tc = 0.0f;
            if (denom < 1.0e-7f)
            {
                tc = (vv > 1.0e-7f) ? std::clamp(vw / vv, 0.0f, 1.0f) : 0.0f;
                sc = QVector3D::dotProduct(a + v * tc - rayOrigin, u);
            }
            else
            {
                tc = std::clamp((uu * vw - uv * uw) / denom, 0.0f, 1.0f);
                sc = (uv * tc - uw) / std::max(1.0e-7f, uu);
            }
            outDepth = sc;
            return ((rayOrigin + u * sc) - (a + v * tc)).length();
        };

        const auto& post = *m_host.postRenderState;
        float glyphPickScale = pickRadiusMm;
        for (const auto& j : post.jointGlyphs)
            glyphPickScale = std::max(glyphPickScale, j.scaleMm * 0.85f);
        for (const auto& sp : post.springs)
            glyphPickScale = std::max(glyphPickScale, sp.sceneScaleMm * 0.85f);
        for (const auto& fv : post.forceVectors)
            glyphPickScale = std::max(glyphPickScale, fv.sceneScaleMm * 0.85f);

        float bestScore = glyphPickScale;
        float bestDepth = std::numeric_limits<float>::max();
        QString bestCol;
        int bestId = -1;

        auto considerHit = [&](float dist, float depth, const QString& col, int id) {
            if (col.isEmpty() || id < 0)
                return;
            if (dist <= glyphPickScale && (dist < bestScore - 0.5f || (std::abs(dist - bestScore) <= 0.5f && depth < bestDepth)))
            {
                bestScore = dist;
                bestDepth = depth;
                bestCol   = col;
                bestId    = id;
            }
        };

        for (const auto& j : post.jointGlyphs)
        {
            float depth = 0.0f;
            considerHit(rayPointDist(j.originWorld, depth), depth, j.entityCollection, j.entityId);
        }
        for (const auto& sp : post.springs)
        {
            float depth = 0.0f;
            considerHit(raySegmentDist(sp.endAWorld, sp.endBWorld, depth), depth, sp.entityCollection, sp.entityId);
        }
        for (const auto& fv : post.forceVectors)
        {
            float depth = 0.0f;
            const QVector3D tip = fv.originWorld + fv.directionWorld.normalized() * fv.lengthMm;
            considerHit(raySegmentDist(fv.originWorld, tip, depth), depth, fv.entityCollection, fv.entityId);
        }
        for (const auto& sg : post.spanGlyphs)
        {
            float depth = 0.0f;
            considerHit(raySegmentDist(sg.pointAWorld, sg.pointBWorld, depth), depth, sg.entityCollection, sg.entityId);
        }

        if (bestCol.isEmpty() || bestId < 0)
            return false;

        openEntityEditorPanel(bestCol, bestId);
        return true;
    }

    void MxMotionWorkbench::ensurePlotDockCreated()
    {
        if (m_plotDock || !m_host.dockManager)
            return;

        m_plotWidget = new MxMotionPlotDockWidget(m_host.mainWindow);
        m_plotWidget->setNamedDocument(&m_motionDoc);
        connect(m_plotWidget, &MxMotionPlotDockWidget::timeScrubRequested, this, [this](double sec) {
            m_animTimer.stop();
            seekAnimationTime(sec);
        });
        connect(m_plotWidget, &MxMotionPlotDockWidget::openConfigPanelRequested, this, [this] {
            openCurveConfigPanel(m_activeScenarioId);
        });

        m_plotDock = new ads::CDockWidget(QStringLiteral("函数与曲线"), m_host.mainWindow);
        m_plotDock->setObjectName(QStringLiteral("dock_motion_curves"));
        m_plotDock->setWidget(m_plotWidget, ads::CDockWidget::ForceNoScrollArea);
        m_plotDock->setFeature(ads::CDockWidget::DockWidgetFloatable, true);
        m_plotDock->setFeature(ads::CDockWidget::DockWidgetMovable, true);
        m_plotDock->setFeature(ads::CDockWidget::DockWidgetClosable, true);

        // 启动常驻：默认与“信息输出”合并为底部双页签停靠区（信息输出 | 响应曲线），与原版 MxSim 布局严格对齐
        if (m_host.logDock && m_host.logDock->dockAreaWidget())
        {
            auto* bottomArea = m_host.logDock->dockAreaWidget();
            m_host.dockManager->addDockWidgetTabToArea(m_plotDock, bottomArea);
            bottomArea->setCurrentDockWidget(m_host.logDock);
        }
        else
        {
            ads::CDockAreaWidget* targetArea = m_host.centralViewportDock
                ? m_host.centralViewportDock->dockAreaWidget()
                : nullptr;
            auto* plotArea = m_host.dockManager->addDockWidget(ads::BottomDockWidgetArea, m_plotDock, targetArea);
            if (plotArea)
                m_host.dockManager->setSplitterSizes(plotArea, {960, 210});
        }
    }

    void MxMotionWorkbench::showCurvePlotDock(bool fftSpectrumMode)
    {
        ensurePlotDockCreated();
        if (!m_plotDock || !m_plotWidget)
            return;
        m_plotWidget->setSpectrumMode(fftSpectrumMode);
        m_plotDock->toggleView(true);
        if (auto* area = m_plotDock->dockAreaWidget())
            area->setCurrentDockWidget(m_plotDock);
        m_plotDock->raise();
    }

    void MxMotionWorkbench::openMultiphysicsSchematicDialog()
    {
        if (!m_schematicDlg)
        {
            MotionOcc::MultiphysicsSchematicDialog::Callbacks cbs;
            cbs.commitDocument = [this](MotionOcc::NativeMotionDocument&& nextDoc) {
                commitMotionDocument(std::move(nextDoc), QStringLiteral("更新机电液回路原理图"));
                return true;
            };
            cbs.openEntityEditor = [this](const QString& col, int id) {
                openEntityEditorPanel(col, id);
            };
            cbs.onFrameScrubbed = [this](int frameIdx) {
                seekAnimationFrame(frameIdx);
            };
            cbs.runDiagnostics = [this](const MotionOcc::NativeMotionDocument& docSnap) {
                return MotionOcc::diagnoseNativeMotion(docSnap, -1);
            };
            cbs.createDefaultEntity = [this](const MotionOcc::NativeMotionDocument&,
                                             const QString& col,
                                             const QString& subType) {
                return buildDefaultEntityObject(col, subType);
            };

            m_schematicDlg = new MotionOcc::MultiphysicsSchematicDialog(
                m_motionDoc, lastSolvedResult(), 0, std::move(cbs), m_host.mainWindow);
            m_schematicDlg->setAttribute(Qt::WA_DeleteOnClose, true);
        }
        else
        {
            m_schematicDlg->syncDocument(m_motionDoc, lastSolvedResult(), 0);
        }
        m_schematicDlg->show();
        m_schematicDlg->raise();
        m_schematicDlg->activateWindow();
    }

    void MxMotionWorkbench::locateInMultiphysicsSchematic(const QString& collection, int id)
    {
        openMultiphysicsSchematicDialog();
        if (m_schematicDlg && !collection.isEmpty() && id >= 0)
            m_schematicDlg->syncSelection(collection, id, true);
    }
}
