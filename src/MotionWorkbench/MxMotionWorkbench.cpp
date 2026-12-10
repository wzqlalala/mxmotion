#include "MotionWorkbench/MxMotionWorkbench.h"

#include "MotionReportBuilderDialog.h"
#include "NativeMotionTypedPanels.h"
#include "UiPalette.h"
#include "mFramelessMessageBox.h"
#include "mRibbonWidget.h"

#include <DockAreaWidget.h>
#include <DockManager.h>
#include <DockWidget.h>

#include <QBuffer>
#include <QDataStream>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMainWindow>
#include <QMenu>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItem>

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

        m_animTimer.setInterval(25); // 40 FPS 平滑动画回放
        connect(&m_animTimer, &QTimer::timeout, this, [this] {
            if (m_modalPreviewActive)
            {
                m_modalPreviewPhase += 0.08 * m_playSpeed;
                if (m_modalPreviewPhase > 2.0)
                    m_modalPreviewPhase -= 2.0;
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
            const double span = std::max(1.0e-6, tEnd - tStart);
            double nextT = m_currentAnimTimeSec + 0.025 * m_playSpeed * std::max(0.2, span * 0.35);
            if (nextT > tEnd)
                nextT = tStart;
            seekAnimationTime(nextT);
        });
    }

    MxMotionWorkbench::~MxMotionWorkbench() = default;

    void MxMotionWorkbench::bindHostWorkspace(const HostWorkspaceBindings& bindings)
    {
        m_host = bindings;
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
            m_hasSolvedResult = false;
            m_modalPreviewActive = false;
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
        m_motionDoc = MotionOcc::NativeMotionDocument{};
        MxMotionCore::MxNextMotionBridge::ensureInitializedDocument(m_motionDoc);
        m_hasSolvedResult = false;
        m_modalPreviewActive = false;
        m_flexEvaluators.clear();
        m_activePanelPickReceiver = nullptr;
        if (m_host.postRenderState)
            m_host.postRenderState->clearPostResults();
        if (m_plotWidget)
            m_plotWidget->clearPlot();
        syncViewportSymbolsAndPostFrame();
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

    void MxMotionWorkbench::onMainWindowCreated(QMainWindow* mainWindow,
                                                MechMainWindow::IRibbonHost* ribbonHost)
    {
        if (!ribbonHost)
            return;
        m_ribbonHost = ribbonHost;
        if (!m_host.mainWindow)
            m_host.mainWindow = mainWindow;

        MechCommon::registerPanelUneditCallback([this](bool /*clearPicked*/) {
            m_activePanelPickReceiver = nullptr;
            m_activeEditCollection.clear();
            m_activeEditEntityId = -1;
        });

        auto addBtn = [this, ribbonHost](MechMainWindow::mGroupWidget* grp,
                                         const QString& text,
                                         const char* iconRel,
                                         int row,
                                         int col,
                                         bool large,
                                         std::function<void()> onClick) {
            if (!grp)
                return;
            QToolButton* btn = grp->addToolBtn(
                text, QString(), row, col, large ? 2 : 1, 1, large ? QSize(28, 28) : QSize(18, 18));
            const QString imgPath = QStringLiteral(":/mMainWidgets/Icon/") + QString::fromUtf8(iconRel);
            ribbonHost->setQToolButton(btn, text, imgPath, text,
                                       large ? Qt::ToolButtonTextUnderIcon : Qt::ToolButtonTextBesideIcon);
            QObject::connect(btn, &QToolButton::clicked, this, std::move(onClick));
        };

        // 1) 文件导入/导出子菜单扩展
        if (QMenu* impMenu = ribbonHost->fileImportMenu())
        {
            impMenu->addAction(motionIcon("Motion/mech_electro_import.png"),
                               QStringLiteral("导入多体运动模型 (.motion.json)..."), this, [this] {
                const QString path = QFileDialog::getOpenFileName(
                    m_host.mainWindow, QStringLiteral("导入多体运动模型"), QString(),
                    QStringLiteral("多体模型 (*.motion.json *.json)"));
                if (path.isEmpty())
                    return;
                MotionOcc::NativeMotionDocument loaded;
                QString err;
                if (!MotionOcc::readNativeMotionDocument(path, loaded, err))
                {
                    MechMainWindow::mFramelessMessageBox::warning(
                        m_host.mainWindow, QStringLiteral("导入失败"), err);
                    return;
                }
                commitMotionDocument(std::move(loaded), QStringLiteral("导入多体模型"));
                logMessage(QStringLiteral("[多体工程] 已导入 %1").arg(QFileInfo(path).fileName()));
            });
        }
        if (QMenu* expMenu = ribbonHost->fileExportMenu())
        {
            expMenu->addAction(motionIcon("Motion/mech_electro_export.png"),
                               QStringLiteral("导出多体运动模型 (.motion.json)..."), this, [this] {
                const QString path = QFileDialog::getSaveFileName(
                    m_host.mainWindow, QStringLiteral("导出多体运动模型"), QStringLiteral("model.motion.json"),
                    QStringLiteral("多体模型 (*.motion.json)"));
                if (path.isEmpty())
                    return;
                QString err;
                if (!MotionOcc::writeNativeMotionDocument(path, m_motionDoc, err, true))
                {
                    MechMainWindow::mFramelessMessageBox::warning(
                        m_host.mainWindow, QStringLiteral("导出失败"), err);
                    return;
                }
                logMessage(QStringLiteral("[多体工程] 已导出 %1").arg(QFileInfo(path).fileName()));
            });
        }

        // 2) 体定义页
        ribbonHost->createRibbonPage(QStringLiteral("体定义"));
        if (auto* g = ribbonHost->addGroup(QStringLiteral("体定义"), QStringLiteral("运动体")))
        {
            addBtn(g, QStringLiteral("一键生成运动体"), "xuanzequanbu.png",      0, 0, true, [this] { createBodiesOneKey(false); });
            addBtn(g, QStringLiteral("子装配合并建体"), "Motion/bodyBatch.png",  0, 1, true, [this] { createBodiesOneKey(true); });
            addBtn(g, QStringLiteral("运动体"),         "Motion/movingBody.png", 0, 2, true, [this] { createDefaultEntity(QStringLiteral("bodies")); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("体定义"), QStringLiteral("参考几何")))
        {
            addBtn(g, QStringLiteral("标记点"), "caotu/dian.png", 0, 0, true, [this] { createDefaultEntity(QStringLiteral("markers")); });
            g->updateLayout();
        }

        // 3) 柔性体页
        ribbonHost->createRibbonPage(QStringLiteral("柔性体"));
        if (auto* g = ribbonHost->addGroup(QStringLiteral("柔性体"), QStringLiteral("定义柔性体")))
        {
            addBtn(g, QStringLiteral("自动柔性体"), "Motion/mnf.png", 0, 0, true, [this] { createDefaultEntity(QStringLiteral("autoFlexBodies")); });
            addBtn(g, QStringLiteral("导入 MNF…"),  "Motion/mech_electro_import.png", 0, 1, true, [this] { createDefaultEntity(QStringLiteral("importedMnfBodies")); });
            addBtn(g, QStringLiteral("模态检查器"), "BrowserTree/motion_chartChildItem.png", 0, 2, true, [this] { openModalInspectorPanel(-1); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("柔性体"), QStringLiteral("有限元模型与结果接口")))
        {
            auto quickExportLoad = [this](MotionOcc::NativeLoadFormat fmt, const QString& ext, const QString& vendor) {
                if (!m_hasSolvedResult)
                {
                    logMessage(QStringLiteral("[载荷接口] 请先执行求解后再导出 %1 接口载荷").arg(vendor));
                    return;
                }
                const QString path = QFileDialog::getSaveFileName(
                    m_host.mainWindow, QStringLiteral("导出 %1 载荷文件").arg(vendor),
                    QStringLiteral("motion_loads.%1").arg(ext));
                if (path.isEmpty())
                    return;
                QString err;
                if (fmt == MotionOcc::NativeLoadFormat::MxSimMx)
                    exportMxStructuralLoadCases(path, -1, &err);
                else
                    exportJointLoadsToFile(path, -1, fmt, &err);
            };
            addBtn(g, QStringLiteral("MxSim 接口"),       "Motion/fea_mxsim.svg",   0, 0, true, [quickExportLoad] { quickExportLoad(MotionOcc::NativeLoadFormat::MxSimMx, QStringLiteral("mx"), QStringLiteral("MxSim")); });
            addBtn(g, QStringLiteral("Abaqus 接口"),      "Motion/fea_abaqus.svg",  0, 1, true, [quickExportLoad] { quickExportLoad(MotionOcc::NativeLoadFormat::AbaqusInp, QStringLiteral("inp"), QStringLiteral("Abaqus")); });
            addBtn(g, QStringLiteral("ANSYS 接口"),       "Motion/fea_ansys.svg",   0, 2, true, [quickExportLoad] { quickExportLoad(MotionOcc::NativeLoadFormat::AnsysCdb, QStringLiteral("cdb"), QStringLiteral("ANSYS")); });
            addBtn(g, QStringLiteral("Nastran 模型接口"), "Motion/fea_nastran.svg", 0, 3, true, [quickExportLoad] { quickExportLoad(MotionOcc::NativeLoadFormat::NastranBdf, QStringLiteral("bdf"), QStringLiteral("Nastran")); });
            g->updateLayout();
        }

        // 4) 运动副与约束页
        ribbonHost->createRibbonPage(QStringLiteral("运动副与约束"));
        if (auto* g = ribbonHost->addGroup(QStringLiteral("运动副与约束"), QStringLiteral("基本运动副")))
        {
            addBtn(g, QStringLiteral("智能同轴建副"), "CenterMainWindow/zhinengxuanze3x.png", 0, 0, true, [this] { createCoaxialJointsOneKey(QStringLiteral("Revolute")); });
            addBtn(g, QStringLiteral("旋转副"), "Motion/joint_revolute.svg",    0, 1, true,  [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Revolute")); });
            addBtn(g, QStringLiteral("移动副"), "Motion/joint_prismatic.svg",   0, 2, true,  [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Translational")); });
            addBtn(g, QStringLiteral("柱面副"), "Motion/joint_cylindrical.svg", 0, 3, true,  [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Cylindrical")); });
            addBtn(g, QStringLiteral("球面副"), "Motion/joint_spherical.svg",   0, 4, true,  [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Spherical")); });
            addBtn(g, QStringLiteral("固定副"), "Motion/joint_fixed.svg",       0, 5, false, [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Fixed")); });
            addBtn(g, QStringLiteral("万向节"), "Motion/joint_universal.svg",   1, 5, false, [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Universal")); });
            addBtn(g, QStringLiteral("恒速副"), "Motion/joint_cv.svg",          0, 6, false, [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("ConstantVelocity")); });
            addBtn(g, QStringLiteral("螺纹副"), "Motion/joint_screw.svg",       1, 6, false, [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Screw")); });
            addBtn(g, QStringLiteral("平面副"), "Motion/joint_planar.svg",      0, 7, false, [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Planar")); });
            addBtn(g, QStringLiteral("点线副"), "Motion/joint_pointLine.svg",   1, 7, false, [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("PointLine")); });
            addBtn(g, QStringLiteral("点面副"), "Motion/joint_pointPlane.svg",  0, 8, false, [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("PointPlane")); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("运动副与约束"), QStringLiteral("几何约束")))
        {
            addBtn(g, QStringLiteral("点在面上副"), "Motion/joint_pointOnSurface.svg", 0, 0, false, [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("PointOnSurface")); });
            addBtn(g, QStringLiteral("点在线上副"), "Motion/joint_pointOnCurve.svg",   1, 0, false, [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("PointOnCurve")); });
            addBtn(g, QStringLiteral("线在线上副"), "Motion/joint_curveOnCurve.svg",   0, 1, false, [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("CurveOnCurve")); });
            addBtn(g, QStringLiteral("平行约束"),   "Motion/joint_parallel.svg",       1, 1, false, [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Parallel")); });
            addBtn(g, QStringLiteral("垂直约束"),   "Motion/joint_perpendicular.svg",  0, 2, false, [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Perpendicular")); });
            addBtn(g, QStringLiteral("方向约束"),   "Motion/joint_direction.svg",      1, 2, false, [this] { createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Direction")); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("运动副与约束"), QStringLiteral("耦合副")))
        {
            addBtn(g, QStringLiteral("齿轮副"),     "Motion/coupling_gear.svg",     0, 0, true, [this] { createDefaultEntity(QStringLiteral("couplings"), QStringLiteral("Gear")); });
            addBtn(g, QStringLiteral("齿轮齿条副"), "Motion/coupling_gearRack.svg", 0, 1, true, [this] { createDefaultEntity(QStringLiteral("couplings"), QStringLiteral("GearRack")); });
            addBtn(g, QStringLiteral("线缆副"),     "Motion/coupling_cable.svg",    0, 2, true, [this] { createDefaultEntity(QStringLiteral("couplings"), QStringLiteral("Cable")); });
            g->updateLayout();
        }

        // 5) 驱动页
        ribbonHost->createRibbonPage(QStringLiteral("驱动"));
        if (auto* g = ribbonHost->addGroup(QStringLiteral("驱动"), QStringLiteral("运动副驱动")))
        {
            addBtn(g, QStringLiteral("位置驱动"),    "Motion/drive.png",              0, 0, true, [this] { createDefaultEntity(QStringLiteral("drives"), QStringLiteral("Position")); });
            addBtn(g, QStringLiteral("速度驱动"),    "Motion/sensor_velocity.png",    0, 1, true, [this] { createDefaultEntity(QStringLiteral("drives"), QStringLiteral("Velocity")); });
            addBtn(g, QStringLiteral("力/力矩驱动"), "Motion/load_vector_torque.svg", 0, 2, true, [this] { createDefaultEntity(QStringLiteral("drives"), QStringLiteral("Torque")); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("驱动"), QStringLiteral("运动体驱动")))
        {
            addBtn(g, QStringLiteral("平移位移"),     "Motion/joint_prismatic.svg", 0, 0, false, [this] { createDefaultEntity(QStringLiteral("bodyDrives"), QStringLiteral("LinearPosition")); });
            addBtn(g, QStringLiteral("线速度"),       "Motion/direction.png",       1, 0, false, [this] { createDefaultEntity(QStringLiteral("bodyDrives"), QStringLiteral("LinearSpeed")); });
            addBtn(g, QStringLiteral("转角"),         "Motion/joint_revolute.svg",  0, 1, false, [this] { createDefaultEntity(QStringLiteral("bodyDrives"), QStringLiteral("RotationAngle")); });
            addBtn(g, QStringLiteral("角速度"),       "Motion/rotaryJoint.png",     1, 1, false, [this] { createDefaultEntity(QStringLiteral("bodyDrives"), QStringLiteral("RotationSpeed")); });
            addBtn(g, QStringLiteral("六自由度位姿"), "Motion/parallel.png",        0, 2, true,  [this] { createDefaultEntity(QStringLiteral("bodyDrives"), QStringLiteral("Pose")); });
            g->updateLayout();
        }

        // 6) 连接与力元页
        ribbonHost->createRibbonPage(QStringLiteral("连接与力元"));
        if (auto* g = ribbonHost->addGroup(QStringLiteral("连接与力元"), QStringLiteral("柔性连接")))
        {
            addBtn(g, QStringLiteral("体点弹簧"), "Motion/conn_spring_point.svg",   0, 0, false, [this] { createDefaultEntity(QStringLiteral("springs"), QStringLiteral("BodyPoint")); });
            addBtn(g, QStringLiteral("拉压弹簧"), "Motion/conn_spring_axial.svg",   1, 0, false, [this] { createDefaultEntity(QStringLiteral("springs"), QStringLiteral("Translational")); });
            addBtn(g, QStringLiteral("扭转弹簧"), "Motion/conn_spring_torsion.svg", 0, 1, false, [this] { createDefaultEntity(QStringLiteral("springs"), QStringLiteral("Torsional")); });
            addBtn(g, QStringLiteral("衬套"),     "Motion/conn_bushing.svg",        1, 1, false, [this] { createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("Bushing")); });
            addBtn(g, QStringLiteral("止挡"),     "Motion/conn_soft_stop.svg",      0, 2, false, [this] { createDefaultEntity(QStringLiteral("softStops")); });
            addBtn(g, QStringLiteral("只拉绳索"), "Motion/conn_tension_cable.svg",  1, 2, false, [this] { createDefaultEntity(QStringLiteral("tensionCables")); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("连接与力元"), QStringLiteral("加载力")))
        {
            addBtn(g, QStringLiteral("矢量力"),   "Motion/load_vector_force.svg",  0, 0, false, [this] { createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("Force")); });
            addBtn(g, QStringLiteral("矢量力矩"), "Motion/load_vector_torque.svg", 1, 0, false, [this] { createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("Torque")); });
            addBtn(g, QStringLiteral("三点力"),   "Motion/load_tri_force.svg",     0, 1, false, [this] { createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("TriForce")); });
            addBtn(g, QStringLiteral("三点力矩"), "Motion/load_tri_torque.svg",    1, 1, false, [this] { createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("TriTorque")); });
            addBtn(g, QStringLiteral("标量力"),   "Motion/load_scalar_force.svg",  0, 2, false, [this] { createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("ScalarForce")); });
            addBtn(g, QStringLiteral("标量力矩"), "Motion/load_scalar_torque.svg", 1, 2, false, [this] { createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("ScalarTorque")); });
            addBtn(g, QStringLiteral("接触力"),   "Motion/load_contact.svg",       0, 3, true,  [this] { createDefaultEntity(QStringLiteral("contacts")); });
            g->updateLayout();
        }

        // 7) 传感与控制页
        ribbonHost->createRibbonPage(QStringLiteral("传感与控制"));
        if (auto* g = ribbonHost->addGroup(QStringLiteral("传感与控制"), QStringLiteral("传感器")))
        {
            addBtn(g, QStringLiteral("体位移"),   "Motion/sensor_displacement.png",  0, 0, false, [this] { createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("BodyDisplacement")); });
            addBtn(g, QStringLiteral("体速度"),   "Motion/sensor_velocity.png",      1, 0, false, [this] { createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("BodyVelocity")); });
            addBtn(g, QStringLiteral("体加速度"), "Motion/sensor_acceleration.png",  0, 1, false, [this] { createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("BodyAcceleration")); });
            addBtn(g, QStringLiteral("关节反力"), "Motion/sensor_jointReaction.png", 1, 1, false, [this] { createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("JointReaction")); });
            addBtn(g, QStringLiteral("驱动输出"), "Motion/sensor_driveActuation.png",0, 2, false, [this] { createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("DriveActuation")); });
            addBtn(g, QStringLiteral("距离"),     "Motion/sensor_distance.png",      1, 2, false, [this] { createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("Distance")); });
            addBtn(g, QStringLiteral("角度"),     "Motion/sensor_angle.png",         0, 3, false, [this] { createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("Angle")); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("传感与控制"), QStringLiteral("控制器")))
        {
            addBtn(g, QStringLiteral("PID 控制器"), "Motion/controlCalculation.png", 0, 0, true, [this] { createDefaultEntity(QStringLiteral("controllers")); });
            addBtn(g, QStringLiteral("控制输入"),   "Motion/controlInput.png",       0, 1, true, [this] { createDefaultEntity(QStringLiteral("controlInputs")); });
            g->updateLayout();
        }

        // 8) 机电液多物理场页
        ribbonHost->createRibbonPage(QStringLiteral("机电液"));
        if (auto* g = ribbonHost->addGroup(QStringLiteral("机电液"), QStringLiteral("液压执行与动力")))
        {
            addBtn(g, QStringLiteral("液压缸"),   "Motion/mp_hyd_cylinder.svg",        0, 0, false, [this] { createDefaultEntity(QStringLiteral("hydraulicCylinders")); });
            addBtn(g, QStringLiteral("液压马达"), "Motion/mp_hyd_motor.svg",           1, 0, false, [this] { createDefaultEntity(QStringLiteral("hydraulicMotors")); });
            addBtn(g, QStringLiteral("液压泵"),   "Motion/mp_hyd_pump.svg",            0, 1, false, [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("Pump")); });
            addBtn(g, QStringLiteral("油箱"),     "Motion/mp_hyd_tank.svg",            1, 1, false, [this] { createDefaultEntity(QStringLiteral("hydraulicNodes"), QStringLiteral("Tank")); });
            addBtn(g, QStringLiteral("压力源"),   "Motion/mp_hyd_pressure_source.svg", 0, 2, false, [this] { createDefaultEntity(QStringLiteral("hydraulicNodes"), QStringLiteral("PressureSource")); });
            addBtn(g, QStringLiteral("液压容腔"), "Motion/mp_hyd_chamber.svg",         1, 2, false, [this] { createDefaultEntity(QStringLiteral("hydraulicNodes"), QStringLiteral("Chamber")); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("机电液"), QStringLiteral("控制阀与附件")))
        {
            addBtn(g, QStringLiteral("换向阀"), "Motion/mp_valve_directional.svg", 0, 0, false, [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("DirectionalValve")); });
            addBtn(g, QStringLiteral("伺服阀"), "Motion/mp_valve_servo.svg",       1, 0, false, [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("ServoValve")); });
            addBtn(g, QStringLiteral("溢流阀"), "Motion/mp_valve_relief.svg",      0, 1, false, [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("ReliefValve")); });
            addBtn(g, QStringLiteral("单向阀"), "Motion/mp_valve_check.svg",       1, 1, false, [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("CheckValve")); });
            addBtn(g, QStringLiteral("节流阀"), "Motion/mp_valve_throttle.svg",    0, 2, false, [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("ThrottleValve")); });
            addBtn(g, QStringLiteral("蓄能器"), "Motion/mp_hyd_accumulator.svg",   1, 2, false, [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("Accumulator")); });
            addBtn(g, QStringLiteral("管路"),   "Motion/mp_hyd_pipe.svg",          0, 3, false, [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("Pipe")); });
            addBtn(g, QStringLiteral("端口连接"), "Motion/mp_port_connection.svg", 1, 3, false, [this] { createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("PortConnection")); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("机电液"), QStringLiteral("电气与集成作动")))
        {
            addBtn(g, QStringLiteral("伺服电机"),   "Motion/mp_elec_motor.svg",   0, 0, false, [this] { createDefaultEntity(QStringLiteral("electricMotors")); });
            addBtn(g, QStringLiteral("直流电源"),   "Motion/mp_power_supply.svg", 1, 0, false, [this] { createDefaultEntity(QStringLiteral("powerSupplies")); });
            addBtn(g, QStringLiteral("伺服逆变器"), "Motion/mp_inverter.svg",     0, 1, false, [this] { createDefaultEntity(QStringLiteral("inverters")); });
            addBtn(g, QStringLiteral("电液 EHA"),   "Motion/mp_eha_actuator.svg", 1, 1, false, [this] { createDefaultEntity(QStringLiteral("ehaActuators")); });
            addBtn(g, QStringLiteral("机电 EMA"),   "Motion/mp_ema_actuator.svg", 0, 2, false, [this] { createDefaultEntity(QStringLiteral("emaActuators")); });
            addBtn(g, QStringLiteral("回路原理图"), "Motion/mp_schematic.svg",    0, 3, true,  [this] { openMultiphysicsSchematicDialog(); });
            g->updateLayout();
        }

        // 9) 求解页
        ribbonHost->createRibbonPage(QStringLiteral("求解"));
        if (auto* g = ribbonHost->addGroup(QStringLiteral("求解"), QStringLiteral("求解执行")))
        {
            addBtn(g, QStringLiteral("新建求解方案"), "BrowserTree/motion_solveParentItem.png", 0, 0, true, [this] { createDefaultEntity(QStringLiteral("scenarios")); });
            addBtn(g, QStringLiteral("立即求解"),     "Motion/solve.png",                       0, 1, true, [this] {
                QString err;
                if (!runSolveScenario(-1, &err))
                    MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("求解提示"), err);
                else
                    openAnimationAndContourPanel(false);
            });
            addBtn(g, QStringLiteral("停止求解"), "BrowserTree/shanchu.png", 0, 2, true, [this] { m_stopRequested.store(true); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("求解"), QStringLiteral("分析模式与诊断")))
        {
            addBtn(g, QStringLiteral("运动学分析"), "Motion/solve_kinematic.svg", 0, 0, true, [this] {
                QString err;
                if (!runKinematicScenario(1.0, 0.01, &err))
                    MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("运动学分析"), err);
                else
                    openAnimationAndContourPanel(false);
            });
            addBtn(g, QStringLiteral("准静态分析"), "Motion/solve.png", 0, 1, true, [this] {
                QString err;
                if (!runQuasiStaticScenario(1.0, 0.05, &err))
                    MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("准静态分析"), err);
                else
                    openAnimationAndContourPanel(false);
            });
            addBtn(g, QStringLiteral("约束自由度诊断"), "Motion/joint_fixed.svg", 0, 2, true, [this] {
                const auto rep = runFullDiagnostics(-1);
                const QString msg = QStringLiteral("运动体: %1 (活动 %2 / 固定 %3)  |  运动副: %4\n"
                                                   "拓扑自由度: %5  |  雅可比有效自由度: %6  |  冗余约束: %7\n"
                                                   "初始装配最大违约: %8 mm  |  错误: %9  警告: %10")
                    .arg(rep.totalBodies).arg(rep.movingBodies).arg(rep.fixedBodies)
                    .arg(rep.activeJoints).arg(rep.topologicalDofs).arg(rep.effectiveDofs)
                    .arg(rep.redundantEquations).arg(rep.maxInitialViolation, 0, 'e', 2)
                    .arg(rep.errorCount).arg(rep.warningCount);
                logMessage(QStringLiteral("[约束自由度诊断] ") + msg.simplified());
                MechMainWindow::mFramelessMessageBox::information(
                    m_host.mainWindow, QStringLiteral("约束与自由度诊断"), msg);
            });
            addBtn(g, QStringLiteral("线性化与频响"), "Motion/solve_frf.svg", 0, 3, true, [this] {
                MotionOcc::LinearizedStateSpaceResult ss;
                MotionOcc::FrequencyResponseResult frf;
                QString err;
                if (!runLinearizationAndFrf(ss, frf, &err))
                    MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow, QStringLiteral("状态空间线性化"), err);
                else
                {
                    const QString msg = QStringLiteral("状态空间阶数: %1  |  系统特征模态数: %2\n首阶固有频率: %3 Hz (阻尼比 %4%)")
                        .arg(ss.A.rows())
                        .arg(ss.modes.size())
                        .arg(ss.modes.isEmpty() ? 0.0 : ss.modes.front().undampedFreqHz, 0, 'f', 2)
                        .arg(ss.modes.isEmpty() ? 0.0 : ss.modes.front().dampingRatioPct, 0, 'f', 2);
                    MechMainWindow::mFramelessMessageBox::information(
                        m_host.mainWindow, QStringLiteral("状态空间线性化与频响结果"), msg);
                }
            });
            g->updateLayout();
        }

        // 10) 运动结果页（前后处理同视口大一统动画、20 物理量云图、同步曲线与载荷导出）
        ribbonHost->createRibbonPage(QStringLiteral("运动结果"));
        if (auto* g = ribbonHost->addGroup(QStringLiteral("运动结果"), QStringLiteral("动画云图与曲线")))
        {
            addBtn(g, QStringLiteral("动画与柔性云图"), "post/animation.png",                    0, 0, true, [this] { openAnimationAndContourPanel(false); });
            addBtn(g, QStringLiteral("动应力云图"),     "post/svg/moxingyanse.svg",              0, 1, true, [this] { openAnimationAndContourPanel(true); });
            addBtn(g, QStringLiteral("结果曲线"),       "BrowserTree/motion_curveChildItem.png", 0, 2, true, [this] { showCurvePlotDock(false); });
            addBtn(g, QStringLiteral("频谱分析"),       "Motion/post_fft_spectrum.svg",          0, 3, true, [this] { showCurvePlotDock(true); });
            g->updateLayout();
        }
        if (auto* g = ribbonHost->addGroup(QStringLiteral("运动结果"), QStringLiteral("载荷传递与报告")))
        {
            addBtn(g, QStringLiteral("MxSim 载荷导出"), "Motion/fea_mxsim.svg", 0, 0, true, [this] {
                if (!m_hasSolvedResult)
                    return;
                const QString path = QFileDialog::getSaveFileName(
                    m_host.mainWindow, QStringLiteral("导出 MxSim 结构工况 (.mx)"),
                    QStringLiteral("load_cases.mx"), QStringLiteral("MxSim 求解文件 (*.mx)"));
                if (!path.isEmpty())
                    exportMxStructuralLoadCases(path, -1);
            });
            addBtn(g, QStringLiteral("CSV 载荷导出"), "Motion/io_excel_csv.svg", 0, 1, true, [this] {
                if (!m_hasSolvedResult)
                    return;
                const QString path = QFileDialog::getSaveFileName(
                    m_host.mainWindow, QStringLiteral("导出关节载荷时程 (.csv)"),
                    QStringLiteral("joint_loads.csv"), QStringLiteral("CSV 文件 (*.csv)"));
                if (!path.isEmpty())
                    exportJointLoadsToFile(path, -1, MotionOcc::NativeLoadFormat::Csv);
            });
            addBtn(g, QStringLiteral("导出高清视图"), "post/kuaisujieping.png", 0, 2, true, [this] {
                if (!m_host.primaryViewport)
                    return;
                const QString path = QFileDialog::getSaveFileName(
                    m_host.mainWindow, QStringLiteral("导出视口高清截图"),
                    QStringLiteral("motion_viewport.png"), QStringLiteral("PNG 图像 (*.png)"));
                if (!path.isEmpty())
                    m_host.primaryViewport->grabFramebufferImage().save(path);
            });
            g->updateLayout();
        }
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

        QJsonObject row{{QStringLiteral("id"), newId}, {QStringLiteral("enabled"), true}};
        if (collection == QLatin1String("bodies"))
        {
            row[QStringLiteral("name")] = QStringLiteral("运动体_%1").arg(newId + 1);
            row[QStringLiteral("isFixed")] = false;
            row[QStringLiteral("useCustomMass")] = true;
            row[QStringLiteral("mass")] = 1.0;
            row[QStringLiteral("centerOfMass")] = vec3Json(0, 0, 0);
            row[QStringLiteral("inertia")] = QJsonArray{100.0, 100.0, 100.0, 0.0, 0.0, 0.0};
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
            row[QStringLiteral("name")] = QStringLiteral("自动柔性体_%1").arg(newId + 1);
            row[QStringLiteral("targetBodyId")] = movBody;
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
            row[QStringLiteral("origin")] = vec3Json(0, 0, 0);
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
        else if (collection == QLatin1String("bodyDrives"))
        {
            const QString bMode = subType.isEmpty() ? QStringLiteral("RotationSpeed") : subType;
            row[QStringLiteral("name")] = QStringLiteral("体驱动_%1").arg(newId + 1);
            row[QStringLiteral("bodyDriveMode")] = bMode;
            row[QStringLiteral("targetBodyId")] = movBody;
            row[QStringLiteral("referenceBodyId")] = -1;
            row[QStringLiteral("origin")] = vec3Json(0, 0, 0);
            row[QStringLiteral("axis")] = vec3Json(0, 0, 1);
            QJsonObject ch;
            const QString axes = (bMode == QLatin1String("Pose")) ? QStringLiteral("XYZABC") : QStringLiteral("X");
            for (QChar c : axes)
                ch[QString(c)] = QJsonObject{{QStringLiteral("expression"), QStringLiteral("90.0")}};
            row[QStringLiteral("channels")] = ch;
        }
        else if (collection == QLatin1String("springs"))
        {
            const QString st = subType.isEmpty() ? QStringLiteral("BodyPoint") : subType;
            row[QStringLiteral("name")] = QStringLiteral("弹簧阻尼_%1").arg(newId + 1);
            row[QStringLiteral("springType")] = st;
            row[QStringLiteral("bodyIId")] = movBody;
            row[QStringLiteral("bodyJId")] = baseBody;
            row[QStringLiteral("jointId")] = firstJoint;
            row[QStringLiteral("localI")] = vec3Json(0, 0, 0);
            row[QStringLiteral("localJ")] = vec3Json(0, 0, -40);
            row[QStringLiteral("stiffness")] = 25.0;
            row[QStringLiteral("damping")] = 0.35;
            row[QStringLiteral("freeValue")] = 40.0;
        }
        else if (collection == QLatin1String("vectorForces"))
        {
            const QString lt = subType.isEmpty() ? QStringLiteral("Force") : subType;
            row[QStringLiteral("name")] = (lt == QLatin1String("Bushing") ? QStringLiteral("衬套_%1") : QStringLiteral("载荷力_%1")).arg(newId + 1);
            row[QStringLiteral("loadType")] = lt;
            row[QStringLiteral("bodyId")] = movBody;
            row[QStringLiteral("baseBodyId")] = baseBody;
            row[QStringLiteral("actionPoint")] = vec3Json(0, 0, 0);
            row[QStringLiteral("direction")] = vec3Json(0, 0, -1);
            row[QStringLiteral("magnitude")] = 50.0;
            row[QStringLiteral("magnitudeMode")] = QStringLiteral("Constant");
            row[QStringLiteral("directionMode")] = QStringLiteral("GlobalFixed");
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
            row[QStringLiteral("name")] = QStringLiteral("传感器_%1").arg(newId + 1);
            row[QStringLiteral("sensorType")] = st;
            row[QStringLiteral("targetBodyId")] = movBody;
            row[QStringLiteral("targetJointId")] = firstJoint;
            row[QStringLiteral("targetDriveId")] = firstDrive;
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
            row[QStringLiteral("name")] = QStringLiteral("%1_%2").arg(subType.isEmpty() ? collection : subType).arg(newId + 1);
            if (!subType.isEmpty())
            {
                if (collection == QLatin1String("hydraulicNodes"))
                    row[QStringLiteral("nodeType")] = subType;
                else if (collection == QLatin1String("hydraulicComponents"))
                    row[QStringLiteral("componentType")] = subType;
            }
        }

        MotionOcc::completeNativeTypedRecord(row, collection, m_motionDoc);
        return row;
    }

    int MxMotionWorkbench::createDefaultEntity(const QString& collection, const QString& subType, bool openPanel)
    {
        QJsonObject row = buildDefaultEntityObject(collection, subType);
        MotionOcc::NativeMotionDocument next = m_motionDoc;
        const int id = MxMotionCore::MxNextMotionBridge::upsertEntity(next, collection, row);
        commitMotionDocument(std::move(next), QStringLiteral("创建 %1").arg(row.value(QStringLiteral("name")).toString()));
        if (openPanel)
            openEntityEditorPanel(collection, id);
        return id;
    }

    void MxMotionWorkbench::populateMotionTreeNodes(QTreeWidgetItem* rootItem, const QString& textFilter)
    {
        if (!rootItem)
            return;

        struct GroupDef
        {
            QString title;
            const char* iconRel;
            QStringList collections;
            bool alwaysShow;
        };
        static const std::vector<GroupDef> kGroups = {
            {QStringLiteral("运动体"),     "BrowserTree/motion_movingBodyParentItem.png", {QStringLiteral("bodies"), QStringLiteral("markers")}, true},
            {QStringLiteral("柔性体"),     "Motion/mnf.png",                              {QStringLiteral("autoFlexBodies"), QStringLiteral("importedMnfBodies")}, false},
            {QStringLiteral("运动副与约束"),"BrowserTree/motion_connectorParentItem.png",  {QStringLiteral("joints"), QStringLiteral("couplings")}, true},
            {QStringLiteral("驱动"),       "BrowserTree/motion_driveParentItem.png",      {QStringLiteral("drives"), QStringLiteral("bodyDrives")}, false},
            {QStringLiteral("连接与力元"), "BrowserTree/motion_liYuanParentItem.png",     {QStringLiteral("springs"), QStringLiteral("softStops"), QStringLiteral("tensionCables"), QStringLiteral("vectorForces"), QStringLiteral("contacts")}, false},
            {QStringLiteral("传感与控制"), "Motion/controlCalculation.png",               {QStringLiteral("sensors"), QStringLiteral("controllers"), QStringLiteral("controlInputs")}, false},
            {QStringLiteral("机电液系统"), "Motion/mp_schematic.svg",                     {QStringLiteral("hydraulicCylinders"), QStringLiteral("hydraulicMotors"), QStringLiteral("hydraulicNodes"), QStringLiteral("hydraulicComponents"), QStringLiteral("electricMotors"), QStringLiteral("powerSupplies"), QStringLiteral("inverters"), QStringLiteral("ehaActuators"), QStringLiteral("emaActuators")}, false},
            {QStringLiteral("求解方案与结果"), "BrowserTree/motion_solveParentItem.png",  {QStringLiteral("scenarios")}, true}
        };

        for (const auto& g : kGroups)
        {
            int totalInGroup = 0;
            for (const QString& col : g.collections)
                totalInGroup += m_motionDoc.collection(col).size();
            if (!g.alwaysShow && totalInGroup == 0)
                continue;

            auto* folder = new QTreeWidgetItem(rootItem);
            folder->setText(0, g.title);
            folder->setIcon(0, motionIcon(g.iconRel));

            int addedChildren = 0;
            for (const QString& col : g.collections)
            {
                for (const auto& v : m_motionDoc.collection(col))
                {
                    const QJsonObject row = v.toObject();
                    const int id = row.value(QStringLiteral("id")).toInt(-1);
                    const QString name = row.value(QStringLiteral("name")).toString(QStringLiteral("%1_%2").arg(col).arg(id));
                    if (!textFilter.isEmpty() && !name.contains(textFilter, Qt::CaseInsensitive))
                        continue;

                    auto* child = new QTreeWidgetItem(folder);
                    child->setText(0, name);
                    child->setIcon(0, motionIcon(entityCategoryIconRel(col, row).toUtf8().constData()));
                    child->setData(0, kMotionTreeCollectionRole, col);
                    child->setData(0, kMotionTreeEntityIdRole, id);
                    ++addedChildren;

                    // 若为已完成求解的方案，在方案节点下挂载“动画与云图结果”和“响应曲线结果”快捷子节点
                    if (col == QLatin1String("scenarios") && m_hasSolvedResult && m_lastResult.scenarioId == id)
                    {
                        auto* animItem = new QTreeWidgetItem(child);
                        animItem->setText(0, QStringLiteral("变形云图与运动动画"));
                        animItem->setIcon(0, motionIcon("post/animation.png"));
                        animItem->setData(0, kMotionTreeCollectionRole, QStringLiteral("__post_animation__"));
                        animItem->setData(0, kMotionTreeEntityIdRole, id);

                        auto* curveItem = new QTreeWidgetItem(child);
                        curveItem->setText(0, QStringLiteral("时程与频谱响应曲线"));
                        curveItem->setIcon(0, motionIcon("BrowserTree/motion_curveChildItem.png"));
                        curveItem->setData(0, kMotionTreeCollectionRole, QStringLiteral("__post_curves__"));
                        curveItem->setData(0, kMotionTreeEntityIdRole, id);
                        child->setExpanded(true);
                    }
                }
            }
            folder->setExpanded(addedChildren > 0);
        }
    }

    bool MxMotionWorkbench::handleMotionTreeItemClicked(QTreeWidgetItem* item)
    {
        if (!item)
            return false;
        const QString col = item->data(0, kMotionTreeCollectionRole).toString();
        if (col.isEmpty())
            return false;
        const int id = item->data(0, kMotionTreeEntityIdRole).toInt();

        if (col == QLatin1String("__post_animation__"))
        {
            openAnimationAndContourPanel(false);
            return true;
        }
        if (col == QLatin1String("__post_curves__"))
        {
            showCurvePlotDock(false);
            return true;
        }
        openEntityEditorPanel(col, id);
        return true;
    }

    bool MxMotionWorkbench::buildMotionTreeContextMenu(QTreeWidgetItem* item, QMenu* menu)
    {
        if (!item || !menu)
            return false;
        const QString col = item->data(0, kMotionTreeCollectionRole).toString();
        if (col.isEmpty() || col.startsWith(QLatin1String("__")))
            return false;
        const int id = item->data(0, kMotionTreeEntityIdRole).toInt();

        menu->addAction(QStringLiteral("编辑参数"), this, [this, col, id] { openEntityEditorPanel(col, id); });
        if (col == QLatin1String("scenarios"))
        {
            menu->addAction(QStringLiteral("立即求解此方案"), this, [this, id] {
                QString err;
                if (runSolveScenario(id, &err))
                    openAnimationAndContourPanel(false);
            });
        }
        if (col == QLatin1String("autoFlexBodies"))
        {
            menu->addAction(QStringLiteral("检查固有模态振型"), this, [this, id] { openModalInspectorPanel(id); });
        }
        menu->addSeparator();
        menu->addAction(QStringLiteral("删除"), this, [this, col, id] {
            MotionOcc::NativeMotionDocument next = m_motionDoc;
            if (MxMotionCore::MxNextMotionBridge::removeEntity(next, col, id))
            {
                if (auto* ph = MechCommon::panelHostRef())
                    ph->unEditInfoWindow();
                commitMotionDocument(std::move(next), QStringLiteral("删除多体对象"));
            }
        });
        return true;
    }

    bool MxMotionWorkbench::onViewportPickForActivePanel(const MxGeo::SmartPickHit& hit)
    {
        if (!m_activePanelPickReceiver || !m_host.assemblyDoc || !hit.isValid())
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
        if (!m_host.assemblyDoc || !m_host.prototypeMeshes)
        {
            if (outError) *outError = QStringLiteral("工作区几何或网格容器未绑定");
            return false;
        }

        m_animTimer.stop();
        m_modalPreviewActive = false;
        m_stopRequested.store(false);

        MotionOcc::NativeMotionInput prepared;
        QString err;
        if (!MxMotionCore::MxNextMotionBridge::prepareMotionInput(
                *m_host.assemblyDoc, *m_host.prototypeMeshes, m_motionDoc, scenarioId, prepared, err,
                [this](const QString& l) { logMessage(l); }))
        {
            if (outError) *outError = err;
            logMessage(QStringLiteral("[求解准备失败] ") + err);
            return false;
        }

        MotionOcc::SolverCallbacks cbs;
        cbs.stopRequested = [this] { return m_stopRequested.load(); };
        cbs.progress = [this](double frac) {
            if (m_host.setStatusBanner)
                m_host.setStatusBanner(QStringLiteral("正在求解多体动力学... %1%").arg(static_cast<int>(std::lround(frac * 100.0))));
        };

        MotionOcc::RigidResult solved;
        const auto status = MotionOcc::solveNativeMotion(prepared, solved, err, cbs);
        if (status != MotionOcc::SolveStatus::Completed || solved.frames.empty())
        {
            if (outError) *outError = err.isEmpty() ? QStringLiteral("求解器未产出有效结果帧") : err;
            logMessage(QStringLiteral("[求解失败] ") + (outError ? *outError : err));
            return false;
        }

        m_lastPreparedInput = std::move(prepared);
        m_lastResult = std::move(solved);
        m_hasSolvedResult = true;

        rebuildFlexEvaluatorsAndTrajectories();
        seekAnimationFrame(0);

        ensurePlotDockCreated();
        if (m_plotWidget)
        {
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
        }

        if (m_host.requestTreeRefresh)
            m_host.requestTreeRefresh();
        if (m_host.setStatusBanner)
            m_host.setStatusBanner(QStringLiteral("求解完成（共 %1 帧，终止时刻 %2 s）")
                .arg(m_lastResult.frames.size())
                .arg(m_lastResult.frames.back().seconds, 0, 'f', 3));

        logMessage(QStringLiteral("[求解成功] 《%1》产出 %2 帧，%3 条响应通道，%4 个柔性体结果")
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
                if (outError) *outError = QStringLiteral("当前未定义自动柔性体");
                return false;
            }
            targetId = arr.first().toObject().value(QStringLiteral("id")).toInt(-1);
        }

        MotionOcc::NativeMotionInput prepared;
        QString err;
        if (!MxMotionCore::MxNextMotionBridge::prepareMotionInput(
                *m_host.assemblyDoc, *m_host.prototypeMeshes, m_motionDoc, -1, prepared, err,
                [this](const QString& l) { logMessage(l); }))
        {
            if (outError) *outError = err;
            return false;
        }

        const auto st = MotionOcc::inspectNativeFlexModes(prepared, targetId, outModalRes, err);
        if (st != MotionOcc::SolveStatus::Completed || outModalRes.modalBasis.frequenciesHz.empty())
        {
            if (outError) *outError = err.isEmpty() ? QStringLiteral("未能提取有效固有模态") : err;
            return false;
        }
        return true;
    }

    MotionOcc::MotionDiagnosticReport MxMotionWorkbench::runFullDiagnostics(int scenarioId)
    {
        return MotionOcc::diagnoseNativeMotion(
            m_motionDoc, scenarioId,
            [this](int scId, MotionOcc::NativeMotionInput& outIn, QString& outErr) -> bool {
                if (!m_host.assemblyDoc || !m_host.prototypeMeshes)
                    return false;
                return MxMotionCore::MxNextMotionBridge::prepareMotionInput(
                    *m_host.assemblyDoc, *m_host.prototypeMeshes, m_motionDoc, scId, outIn, outErr);
            });
    }

    bool MxMotionWorkbench::runLinearizationAndFrf(MotionOcc::LinearizedStateSpaceResult& outStateSpace,
                                                   MotionOcc::FrequencyResponseResult& outFrf,
                                                   QString* outError)
    {
        if (!m_host.assemblyDoc || !m_host.prototypeMeshes)
            return false;

        MotionOcc::NativeMotionInput prepared;
        QString err;
        if (!MxMotionCore::MxNextMotionBridge::prepareMotionInput(
                *m_host.assemblyDoc, *m_host.prototypeMeshes, m_motionDoc, -1, prepared, err))
        {
            if (outError) *outError = err;
            return false;
        }

        MotionOcc::LinearizationConfig cfg;
        cfg.operatingPointMode = m_hasSolvedResult
            ? MotionOcc::LinearizationOperatingPointMode::SolvedFrame
            : MotionOcc::LinearizationOperatingPointMode::InitialAssembled;
        cfg.solvedFrameIndex = 0;

        QVector<MotionOcc::LinearizationChannelSpec> ins, outs;
        MotionOcc::MotionLinearizationEngine::discoverChannels(m_motionDoc, ins, outs);
        cfg.selectedInputs = ins;
        cfg.selectedOutputs = outs;

        if (!MotionOcc::MotionLinearizationEngine::compute(
                prepared, cfg, outStateSpace, err, m_hasSolvedResult ? &m_lastResult : nullptr))
        {
            if (outError) *outError = err;
            return false;
        }

        if (!outStateSpace.inputKeys.isEmpty() && !outStateSpace.outputKeys.isEmpty())
        {
            MotionOcc::FrequencyResponseConfig frfCfg;
            MotionOcc::MotionLinearizationEngine::computeFrequencyResponse(outStateSpace, frfCfg, outFrf, err);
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
        QString err;
        const bool ok = MotionOcc::exportNativeLoads(filePath, m_lastPreparedInput, m_lastResult, src, opts, err);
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
        QString err;
        bool ok = MotionOcc::exportNativeLoadCasesMx(
            filePath, m_lastPreparedInput, m_lastResult, opts, 900001, err);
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
        if (MxMotionCore::isSignedFlexQuantity(quantity) &&
            m_colormapKind == MxRender::ContourColormapKind::CaeRainbow)
        {
            // 正负有符号物理量保留用户选择，同时实时刷新标量场
        }
        syncViewportSymbolsAndPostFrame();
    }

    void MxMotionWorkbench::setContourColormap(MxRender::ContourColormapKind cmap, bool discreteBands)
    {
        m_colormapKind = cmap;
        m_discreteIsoBands = discreteBands;
        syncViewportSymbolsAndPostFrame();
    }

    void MxMotionWorkbench::setDeformationScale(double scale)
    {
        m_deformScale = std::clamp(scale, 0.0, 1000.0);
        syncViewportSymbolsAndPostFrame();
    }

    void MxMotionWorkbench::seekAnimationFrame(int frameIndex)
    {
        if (!m_hasSolvedResult || m_lastResult.frames.empty())
            return;
        const int clamped = std::clamp(frameIndex, 0, static_cast<int>(m_lastResult.frames.size()) - 1);
        m_modalPreviewActive = false;
        m_currentAnimTimeSec = m_lastResult.frames[static_cast<std::size_t>(clamped)].seconds;
        syncViewportSymbolsAndPostFrame();
        if (m_plotWidget)
            m_plotWidget->setPlaybackCursorTime(m_currentAnimTimeSec);
    }

    void MxMotionWorkbench::seekAnimationTime(double timeSec)
    {
        if (!m_hasSolvedResult || m_lastResult.frames.empty())
            return;
        m_modalPreviewActive = false;
        m_currentAnimTimeSec = std::clamp(timeSec,
                                          m_lastResult.frames.front().seconds,
                                          m_lastResult.frames.back().seconds);
        syncViewportSymbolsAndPostFrame();
        if (m_plotWidget)
            m_plotWidget->setPlaybackCursorTime(m_currentAnimTimeSec);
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
            m_animTimer.start();
        else
            m_animTimer.stop();
    }

    void MxMotionWorkbench::syncViewportSymbolsAndPostFrame()
    {
        if (!m_host.postRenderState || !m_host.assemblyDoc)
            return;

        auto& post = *m_host.postRenderState;
        post.jointGlyphs.clear();
        post.springs.clear();
        post.forceVectors.clear();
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
        else if (m_hasSolvedResult && !m_lastResult.frames.empty())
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

            // 柔性体动态变形网格与 20 物理量科学色标云图合成
            float globalMin = std::numeric_limits<float>::max();
            float globalMax = std::numeric_limits<float>::lowest();
            QVector3D bestHotPos;
            float bestHotVal = 0.0f;
            bool anyFlexDrawn = false;

            const auto& vpSet = m_host.primaryViewport
                ? m_host.primaryViewport->renderSettings()
                : MxRender::ViewportRenderSettings{};

            for (std::size_t fi = 0; fi < m_lastResult.flexBodies.size() && fi < m_flexEvaluators.size(); ++fi)
            {
                const auto& fb = m_lastResult.flexBodies[fi];
                const auto& ev = m_flexEvaluators[fi];
                if (!ev.isValid())
                    continue;

                std::vector<float> defXyz, scalars;
                float fMin = 0.0f, fMax = 0.0f;
                QVector3D hotPos;
                if (!ev.evaluateFrame(fb, leftF, rightF, alpha, m_deformScale, m_contourQuantity,
                                      defXyz, scalars, fMin, fMax, hotPos))
                {
                    continue;
                }

                for (int pid : m_lastPreparedInput.document.bodyPartBindings.value(fb.bodyId))
                {
                    if (pid > 0)
                        post.hiddenRigidNodeIds.insert(static_cast<uint32_t>(pid));
                }

                MxRender::DeformedBodyRenderBatch batch;
                batch.bodyId = fb.bodyId;
                batch.hasHotspot = true;
                batch.hotspotWorldPos = hotPos;
                MxRender::MxPostOverlayBuilder::buildDeformedContourPrimitives(
                    defXyz, scalars, fb.tetrahedra, fb.surfaceTriangles,
                    fMin, fMax, m_colormapKind, m_discreteIsoBands, 12,
                    vpSet.sectionEnabled, vpSet.sectionNormal, vpSet.sectionOffset,
                    post.showDeformedWireframe, batch.solidTris, batch.wireLines);
                post.deformedFlexBatches.push_back(std::move(batch));

                globalMin = std::min(globalMin, fMin);
                globalMax = std::max(globalMax, fMax);
                if (!anyFlexDrawn || std::abs(fMax) >= std::abs(bestHotVal))
                {
                    bestHotVal = (std::abs(fMax) >= std::abs(fMin)) ? fMax : fMin;
                    bestHotPos = hotPos;
                }
                anyFlexDrawn = true;
            }

            if (anyFlexDrawn)
            {
                const QString unit = MxMotionCore::flexQuantityUnit(m_contourQuantity);
                post.legendHud.visible = true;
                post.legendHud.quantityTitle = MxMotionCore::flexQuantityDisplayName(m_contourQuantity);
                post.legendHud.unitText = unit;
                post.legendHud.timeStepBanner = QStringLiteral("时间: %1 s  [帧 %2/%3]  变形: %4×")
                    .arg(m_currentAnimTimeSec, 0, 'f', 3)
                    .arg(leftF + 1)
                    .arg(frames.size())
                    .arg(m_deformScale, 0, 'f', 0);
                post.legendHud.hotspotBanner = QStringLiteral("当前帧极值: %1 %2")
                    .arg(bestHotVal, 0, 'g', 4)
                    .arg(unit == QLatin1String("-") ? QString() : unit);
                post.legendHud.minValue = globalMin;
                post.legendHud.maxValue = std::max(globalMin + 1.0e-6f, globalMax);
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

        const float sceneDiag = m_host.assemblyDoc->computeSceneWorldBounds(0.0f).diagonal();
        const float glyphScale = std::clamp(sceneDiag * 0.055f, 8.0f, 26.0f);

        for (const auto& jv : m_motionDoc.collection(QStringLiteral("joints")))
        {
            const QJsonObject j = jv.toObject();
            if (!j.value(QStringLiteral("enabled")).toBool(true))
                continue;
            const int jid = j.value(QStringLiteral("id")).toInt(-1);
            const int aBody = j.value(QStringLiteral("actionBodyId")).toInt(-1);
            const QString jt = j.value(QStringLiteral("jointType")).toString();

            MxRender::JointGlyph3D g;
            g.originWorld = transformBodyPoint(aBody, vec3FromJson(j.value(QStringLiteral("origin"))));
            g.axisWorld   = transformBodyDir(aBody, vec3FromJson(j.value(QStringLiteral("axis")), QVector3D(0, 0, 1)));
            g.scaleMm     = glyphScale;
            g.highlighted = (m_activeEditCollection == QLatin1String("joints") && m_activeEditEntityId == jid);

            if (jt == QLatin1String("Revolute"))             g.kind = MxRender::JointGlyph3D::Kind::Revolute;
            else if (jt == QLatin1String("Translational"))   g.kind = MxRender::JointGlyph3D::Kind::Prismatic;
            else if (jt == QLatin1String("Cylindrical"))     g.kind = MxRender::JointGlyph3D::Kind::Cylindrical;
            else if (jt == QLatin1String("Spherical"))       g.kind = MxRender::JointGlyph3D::Kind::Spherical;
            else if (jt == QLatin1String("Fixed"))           g.kind = MxRender::JointGlyph3D::Kind::Fixed;
            else                                             g.kind = MxRender::JointGlyph3D::Kind::Generic;
            post.jointGlyphs.push_back(g);
        }

        for (const auto& sv : m_motionDoc.collection(QStringLiteral("springs")))
        {
            const QJsonObject s = sv.toObject();
            if (!s.value(QStringLiteral("enabled")).toBool(true))
                continue;
            if (s.value(QStringLiteral("springType")).toString() == QLatin1String("Torsional"))
                continue;
            const int sid = s.value(QStringLiteral("id")).toInt(-1);
            const int bi = s.value(QStringLiteral("bodyIId")).toInt(-1);
            const int bj = s.value(QStringLiteral("bodyJId")).toInt(-1);

            MxRender::HelicalSpring3D sp;
            sp.endAWorld    = transformBodyPoint(bi, vec3FromJson(s.value(QStringLiteral("localI"))));
            sp.endBWorld    = transformBodyPoint(bj, vec3FromJson(s.value(QStringLiteral("localJ"))));
            sp.coilRadiusMm = std::clamp(glyphScale * 0.36f, 3.2f, 11.0f);
            sp.coilTurns    = 8;
            sp.highlighted  = (m_activeEditCollection == QLatin1String("springs") && m_activeEditEntityId == sid);
            post.springs.push_back(sp);
        }

        for (const auto& fv : m_motionDoc.collection(QStringLiteral("vectorForces")))
        {
            const QJsonObject f = fv.toObject();
            if (!f.value(QStringLiteral("enabled")).toBool(true))
                continue;
            const QString lt = f.value(QStringLiteral("loadType")).toString();
            if (lt == QLatin1String("Bushing"))
                continue;
            const int aBody = f.contains(QStringLiteral("bodyId"))
                ? f.value(QStringLiteral("bodyId")).toInt(-1)
                : f.value(QStringLiteral("actionBodyId")).toInt(-1);
            const QJsonValue dirVal = f.contains(QStringLiteral("direction"))
                ? f.value(QStringLiteral("direction"))
                : f.value(QStringLiteral("vector"));
            const QJsonValue ptVal = f.contains(QStringLiteral("actionPoint"))
                ? f.value(QStringLiteral("actionPoint"))
                : f.value(QStringLiteral("origin"));
            const QVector3D rawVec = vec3FromJson(dirVal, QVector3D(0, 0, -1));
            if (rawVec.lengthSquared() <= 1.0e-8f)
                continue;

            MxRender::ForceVectorGlyph3D fg;
            fg.originWorld    = transformBodyPoint(aBody, vec3FromJson(ptVal));
            fg.directionWorld = (f.value(QStringLiteral("directionMode")).toString() == QLatin1String("BodyFixed"))
                ? transformBodyDir(aBody, rawVec)
                : rawVec.normalized();
            fg.lengthMm       = std::clamp(glyphScale * 1.65f, 16.0f, 48.0f);
            fg.isTorque       = lt.contains(QStringLiteral("Torque"));
            fg.color          = fg.isTorque ? QColor(168, 76, 232) : QColor(228, 62, 54);
            post.forceVectors.push_back(fg);
        }

        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMotionWorkbench::ensurePlotDockCreated()
    {
        if (m_plotDock || !m_host.dockManager)
            return;

        m_plotWidget = new MxMotionPlotDockWidget(m_host.mainWindow);
        connect(m_plotWidget, &MxMotionPlotDockWidget::timeScrubRequested, this, [this](double sec) {
            m_animTimer.stop();
            seekAnimationTime(sec);
        });

        m_plotDock = new ads::CDockWidget(QStringLiteral("响应曲线"), m_host.mainWindow);
        m_plotDock->setObjectName(QStringLiteral("dock_motion_curves"));
        m_plotDock->setWidget(m_plotWidget);
        m_plotDock->setFeature(ads::CDockWidget::DockWidgetFloatable, true);
        m_plotDock->setFeature(ads::CDockWidget::DockWidgetMovable, true);
        m_plotDock->setFeature(ads::CDockWidget::DockWidgetClosable, true);

        ads::CDockAreaWidget* targetArea = m_host.centralViewportDock
            ? m_host.centralViewportDock->dockAreaWidget()
            : nullptr;
        auto* plotArea = m_host.dockManager->addDockWidget(ads::BottomDockWidgetArea, m_plotDock, targetArea);
        if (plotArea)
            m_host.dockManager->setSplitterSizes(plotArea, {960, 250});
        // 默认不强行占据全屏视口空间，点击“结果曲线/频谱分析”或显式打开时弹出
        m_plotDock->toggleView(false);
    }

    void MxMotionWorkbench::showCurvePlotDock(bool fftSpectrumMode)
    {
        ensurePlotDockCreated();
        if (!m_plotDock || !m_plotWidget)
            return;
        m_plotWidget->setSpectrumMode(fftSpectrumMode);
        m_plotDock->toggleView(true);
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
}
