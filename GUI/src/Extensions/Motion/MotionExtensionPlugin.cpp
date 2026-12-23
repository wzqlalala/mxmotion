#pragma execution_character_set("utf-8")

#include "mMotionElectroImport.h"
#include "mMotionElectroExport.h"
#include "IRibbonHost.h"
#include "mPanelHostProvider.h"
#include "mWorkbenchExtensionProvider.h"

#include "MotionExeSelfTest.h"
#include "MotionExtendedPanels.h"
#include "MotionFeatureVisibilityConfig.h"
#include "MotionFloatingTheme.h"
#include "MotionJsonBridge.h"
#include "MotionModeInspectorDialog.h"
#include "MotionModelStore.h"
#include "MotionResultArchive.h"
#include "MotionTrial.h"
#include "UI/MotionReferenceDialog.h"
#include <QApplication>
#include "MotionTrialRibbon.h"
#include "NativeMeasurementReplay.h"
#include "NativeCableReferences.h"
#include "NativeCableInspection.h"
#include <QToolTip>
#include <QHelpEvent>
#include "TrialAdvanced.h"
#include "TrialAssemblyMap.h"
#include "MxMateJointRules.h"
#include "TrialMateModel.h"
#include "TrialAssemblyNames.h"
#include "TrialPlacementSelection.h"
#include "TrialVehicleView.h"
#include "TrialReferenceGeometry.h"
#include "MotionMeasurementPanels.h"
namespace MxMotionExt::Trial {void placePartsFromTree(const std::vector<int>&,bool);}
#include "MotionViewportNavigation.h"
#include "MotionPanelHub.h"
#include "MotionJsonTemplateExporter.h"
#include "MotionSolverController.h"
#include "MotionTreeIcons.h"
#include "MotionWorkbenchSignals.h"
#include "MotionXiaoMaiController.h"
#include "NativeMotionTypedPanels.h"
#include "mMotionCouplingBase.h"
#include "mMotionCouplingGear.h"
#include "mMotionCouplingGearRack.h"
#include "mMotionDistanceSensor.h"
#include "mMotionDriveBase.h"
#include "mMotionFlexBridge.h"
#include "mMotionForceElement.h"
#include "mMotionJointBasic.h"
#include "mMotionJointScrew.h"
#include "mMotionJointSymbolHelper.h"
#include "mMotionRefMap.h"
#include "mMotionScenario.h"
#include "mMotionSpringPanel.h"
#include "mMotionVectorSymbolHelper.h"

#include "ThemeManager.h"
#include "UiPalette.h"
#include "mAppConfiguration.h"
#include "mFoldSection.h"
#include "mFramelessMessageBox.h"
#include "mGeoManager.h"
#include "mGlobalSignals.h"
#include "mIOFileManager.h"
#include "mDataStatusManager.h"
#include "mMaterialBase.h"
#include "mMaterialManager.h"
#include "mMechGlobalSignals.h"
#include "mMechMainWindow.h"
#include "mRibbonButton.h"
#include "mRibbonWidget.h"
#include "mTreeModel.h"
#include "mUiMenu.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mxr/label/mSymbolController.h"
#include "mxr/view/CCSMRendWidget.h"

#include <QAction>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QFileInfo>
#include <QFormLayout>
#include <QIcon>
#include <QItemSelectionModel>
#include <QScopedValueRollback>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMainWindow>
#include <QAbstractButton>
#include <QMenu>
#include <QMessageBox>
#include <QObject>
#include <QPixmap>
#include <QPointer>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QSignalBlocker>
#include <QStyle>
#include <QTabBar>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <QUrl>
#include <initializer_list>

static void initMotionQrcResources()
{
    // Q_INIT_RESOURCE 必须在全局命名空间调用
    Q_INIT_RESOURCE(MotionResources);
}

#include "UI/MotionCableRibbon.h"

namespace MxMotionExt
{
    namespace
    {
        static void chooseRouteCable(QToolButton* source, const QJsonArray& cables, int selectedId,
                                     const std::function<void(int)>& open)
        {
            if (cables.isEmpty()) {
                open(-1);
                return;
            }
            if (selectedId >= 0 || cables.size() == 1) {
                const int id = selectedId >= 0 ? selectedId : cables.first().toObject()["id"].toInt(-1);
                if (id >= 0)
                    open(id);
                return;
            }
            auto* menu = new QMenu(source);
            QObject::connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
            const auto labels = MxMateJoints::objectLabels(cables, QStringLiteral("柔性线缆"));
            for (const auto& value : cables) {
                const auto row = value.toObject();
                const int id = row["id"].toInt(-1);
                if (id < 0)
                    continue;
                auto name = labels.value(id);
                auto* item = menu->addAction(name.replace("&", "&&"));
                item->setData(id);
                QObject::connect(item, &QAction::triggered, source, [open, id] { open(id); });
            }
            menu->popup(source->mapToGlobal(QPoint(0, source->height())));
        }

        // 本地扩展树节点类型（>= 20000，零侵入公共库 MxFunctions::BrowserTreeType）
        enum LocalMotionTreeType : int
        {
            ExtTree_BodyDriveParent    = 20001,
            ExtTree_BodyDriveChild     = 20002,
            ExtTree_MnfFlexChild       = 20003,
            ExtTree_SoftStopChild      = 20004,
            ExtTree_TensionCableChild  = 20005,
            ExtTree_AircraftStrutChild = 20006,

            ExtTree_HydCylinderParent  = 20010,
            ExtTree_HydCylinderChild   = 20011,
            ExtTree_HydMotorParent     = 20012,
            ExtTree_HydMotorChild      = 20013,
            ExtTree_HydNodeParent      = 20014,
            ExtTree_HydNodeChild       = 20015,
            ExtTree_HydCompParent      = 20016,
            ExtTree_HydCompChild       = 20017,
            ExtTree_ElecMotorParent    = 20018,
            ExtTree_ElecMotorChild     = 20019,
            ExtTree_PowerSupplyParent  = 20020,
            ExtTree_PowerSupplyChild   = 20021,
            ExtTree_InverterParent     = 20022,
            ExtTree_InverterChild      = 20023,
            ExtTree_EhaParent          = 20024,
            ExtTree_EhaChild           = 20025,
            ExtTree_EmaParent          = 20026,
            ExtTree_EmaChild           = 20027,
            ExtTree_NativeExportChild  = 20028,
            ExtTree_ElectroImportParent = 20029,
            ExtTree_ElectroImportChild  = 20030,
            ExtTree_ElectroExportChild  = 20031,
            ExtTree_FlexibleCableParent = 20032,
            ExtTree_FlexibleCableChild  = 20033,
            ExtTree_PulleyCableParent   = 20034,
            ExtTree_PulleyCableChild    = 20035,
            ExtTree_RefGeomParent       = 20036,
            ExtTree_RefGeomChild        = 20037,
            ExtTree_MateParent           = 20038,
            ExtTree_MateChild            = 20039,
            ExtTree_RoadParent           = 20040,
            ExtTree_RoadChild            = 20041,
            ExtTree_TireParent           = 20042,
            ExtTree_TireChild            = 20043,
            ExtTree_ActionChild          = 20044,
            ExtTree_DatumParent           = 20045,
            ExtTree_DatumChild            = 20046,
            ExtTree_MateMoving            = 20047,
            ExtTree_MateReference         = 20048,
            ExtTree_AssemblyParent        = 20049,
            ExtTree_AssemblyGroup         = 20050,
            ExtTree_AssemblyPart          = 20051,
            ExtTree_MateThird             = 20052
        };

        QString iconResPath(const char* rel)
        {
            return QStringLiteral(":/mMainWidgets/Icon/") + QString::fromUtf8(rel);
        }

        QIcon iconRes(const char* rel)
        {
            return QIcon(iconResPath(rel));
        }

        QString entityIconPath(const QString& collection, const QJsonObject& row)
        {
            if (collection == QLatin1String("bodies"))
                return iconResPath(row.value("isFixed").toBool() ? "Motion/FixedDeputy.png" : "Motion/movingBody.png");
            if (collection == QLatin1String("joints"))
            {
                static const QMap<QString, const char*> jp{
                    {"Revolute", "Motion/joint_revolute.svg"},
                    {"Translational", "Motion/joint_prismatic.svg"},
                    {"Cylindrical", "Motion/joint_cylindrical.svg"},
                    {"Spherical", "Motion/joint_spherical.svg"},
                    {"Fixed", "Motion/joint_fixed.svg"},
                    {"Universal", "Motion/joint_universal.svg"},
                    {"PointPlane", "Motion/joint_pointPlane.svg"},
                    {"Line", "Motion/joint_pointLine.svg"},
                    {"Parallel", "Motion/joint_parallel.svg"},
                    {"Perpendicular", "Motion/joint_perpendicular.svg"},
                    {"Direction", "Motion/joint_direction.svg"},
                    {"Centripetal", "Motion/joint_direction.svg"},
                    {"ConstantVelocity", "Motion/joint_cv.svg"},
                    {"Hooke", "Motion/joint_universal.svg"},
                    {"Screw", "Motion/joint_screw.svg"},
                    {"Planar", "Motion/joint_planar.svg"},
                    {"Coupling", "Motion/coupling_cable.svg"},
                    {"Gear", "Motion/coupling_gear.svg"},
                    {"PointLine", "Motion/joint_pointLine.svg"},
                    {"PointOnCurve", "Motion/joint_pointOnCurve.svg"},
                    {"PointOnSurface", "Motion/joint_pointOnSurface.svg"},
                    {"CurveOnCurve", "Motion/joint_curveOnCurve.svg"}
                };
                return iconResPath(jp.value(row.value("jointType").toString(), "BrowserTree/motion_connectorParentItem.png"));
            }
            if (collection == QLatin1String("couplings"))
            {
                const QString ct = row.value("couplingType").toString();
                if (ct == QLatin1String("Gear")) return iconResPath("Motion/coupling_gear.svg");
                if (ct == QLatin1String("GearRack")) return iconResPath("Motion/coupling_gearRack.svg");
                if (ct == QLatin1String("Cable")) return iconResPath("Motion/coupling_cable.svg");
                return iconResPath("Motion/coupling_cam.svg");
            }
            if (collection == QLatin1String("drives") || collection == QLatin1String("bodyDrives"))
                return iconResPath("Motion/drive.png");
            if (collection == QLatin1String("springs"))
            {
                const QString st = row.value("springType").toString();
                if (st == QLatin1String("Translational")) return iconResPath("Motion/conn_spring_axial.svg");
                if (st == QLatin1String("Torsional")) return iconResPath("Motion/conn_spring_torsion.svg");
                return iconResPath("Motion/conn_spring_point.svg");
            }
            if (collection == QLatin1String("softStops")) return iconResPath("Motion/conn_soft_stop.svg");
            if (collection == QLatin1String("tensionCables")) return iconResPath("Motion/conn_tension_cable.svg");
            if (collection == QLatin1String("flexibleCables"))
                return iconResPath(MotionOcc::cableInstallationOverLimit(row)?"Motion/cable_limit.svg":"Motion/conn_flexible_cable.svg");
            if (collection == QLatin1String("pulleyCables")) return iconResPath("Motion/conn_pulley_cable.svg");
            if (collection == QLatin1String("vectorForces"))
            {
                static const QMap<QString, const char*> fp{
                    {"Force", "Motion/load_vector_force.svg"}, {"Torque", "Motion/load_vector_torque.svg"},
                    {"TriForce", "Motion/load_tri_force.svg"}, {"TriTorque", "Motion/load_tri_torque.svg"},
                    {"Bushing", "Motion/conn_bushing.svg"}, {"ScalarForce", "Motion/load_scalar_force.svg"}, {"ScalarTorque", "Motion/load_scalar_torque.svg"}
                };
                return iconResPath(fp.value(row.value("loadType").toString(), "Motion/load_vector_force.svg"));
            }
            if (collection == QLatin1String("scalarForces")) return iconResPath("Motion/load_scalar_force.svg");
            if (collection == QLatin1String("scalarTorques")) return iconResPath("Motion/load_scalar_torque.svg");
            if (collection == QLatin1String("threePointForces")) return iconResPath("Motion/load_tri_force.svg");
            if (collection == QLatin1String("threePointTorques")) return iconResPath("Motion/load_tri_torque.svg");
            if (collection == QLatin1String("contacts")) return iconResPath("Motion/load_contact.svg");
            if (collection == QLatin1String("markers")) return iconResPath("caotu/dian.png");
            if (collection == QLatin1String("sensors"))
            {
                static const QMap<QString, const char*> sp{
                    {"BodyDisplacement", "Motion/sensor_displacement.png"},
                    {"BodyVelocity", "Motion/sensor_velocity.png"},
                    {"BodyAcceleration", "Motion/sensor_acceleration.png"},
                    {"JointReaction", "Motion/sensor_jointReaction.png"},
                    {"DriveActuation", "Motion/sensor_driveActuation.png"},
                    {"Distance", "Motion/sensor_distance.png"},
                    {"Angle", "Motion/sensor_angle.png"}
                };
                return iconResPath(sp.value(row.value("sensorType").toString(), "Motion/sensor.png"));
            }
            if (collection == QLatin1String("controllers")) return iconResPath("Motion/controlCalculation.png");
            if (collection == QLatin1String("controlInputs")) return iconResPath("Motion/controlInput.png");
            if (collection == QLatin1String("autoFlexBodies") || collection == QLatin1String("importedMnfBodies"))
                return iconResPath("Motion/mnf.png");
            if (collection == QLatin1String("hydraulicCylinders")) return iconResPath("Motion/mp_hyd_cylinder.svg");
            if (collection == QLatin1String("hydraulicMotors")) return iconResPath("Motion/mp_hyd_motor.svg");
            if (collection == QLatin1String("hydraulicNodes"))
            {
                const QString nt = row.value("nodeType").toString("Chamber");
                if (nt == QLatin1String("Tank")) return iconResPath("Motion/mp_hyd_tank.svg");
                if (nt == QLatin1String("PressureSource")) return iconResPath("Motion/mp_hyd_pressure_source.svg");
                return iconResPath("Motion/mp_hyd_chamber.svg");
            }
            if (collection == QLatin1String("hydraulicComponents"))
            {
                static const QMap<QString, const char*> cp{
                    {"Pump", "Motion/mp_hyd_pump.svg"},
                    {"FlowSource", "Motion/mp_hyd_flow_source.svg"},
                    {"DirectionalValve", "Motion/mp_valve_directional.svg"},
                    {"ServoValve", "Motion/mp_valve_servo.svg"},
                    {"ReliefValve", "Motion/mp_valve_relief.svg"},
                    {"PressureReducingValve", "Motion/mp_valve_reducing.svg"},
                    {"SequenceValve", "Motion/mp_valve_sequence.svg"},
                    {"CheckValve", "Motion/mp_valve_check.svg"},
                    {"ThrottleValve", "Motion/mp_valve_throttle.svg"},
                    {"Pipe", "Motion/mp_hyd_pipe.svg"},
                    {"Filter", "Motion/mp_hyd_filter.svg"},
                    {"Accumulator", "Motion/mp_hyd_accumulator.svg"},
                    {"PortConnection", "Motion/mp_port_connection.svg"}
                };
                return iconResPath(cp.value(row.value("componentType").toString(), "Motion/mp_hyd_comp_group.svg"));
            }
            if (collection == QLatin1String("electricMotors")) return iconResPath("Motion/mp_elec_motor.svg");
            if (collection == QLatin1String("powerSupplies")) return iconResPath("Motion/mp_power_supply.svg");
            if (collection == QLatin1String("inverters")) return iconResPath("Motion/mp_inverter.svg");
            if (collection == QLatin1String("ehaActuators")) return iconResPath("Motion/mp_eha_actuator.svg");
            if (collection == QLatin1String("emaActuators")) return iconResPath("Motion/mp_ema_actuator.svg");
            if (collection == QLatin1String("electroImports")) return iconResPath("Motion/mech_electro_import.png");
            if (collection == QLatin1String("electroExports")) return iconResPath("Motion/mech_electro_export.png");
            if (collection == QLatin1String("scenarios")) return iconResPath("BrowserTree/motion_solveParentItem.png");
            return iconResPath("BrowserTree/motion.png");
        }

        MechPreData::mTreeItem* makeItem(int modelID,
                                         int rawTreeType,
                                         const QString& text,
                                         int phyID,
                                         const QString& iconPath,
                                         decltype(MxFunctions::Tree_Yes) status = MxFunctions::Tree_Yes)
        {
            return new MechPreData::mTreeItem(
                modelID,
                static_cast<MxFunctions::BrowserTreeType>(rawTreeType),
                text,
                phyID,
                status,
                iconPath);
        }

        int childTreeTypeForCollection(const QString& col)
        {
            if (col == QLatin1String("bodies")) return MxFunctions::Motion_MovingBodyChildItem;
            if (col == QLatin1String("autoFlexBodies")) return MxFunctions::Motion_AutoFlexChildItem;
            if (col == QLatin1String("importedMnfBodies")) return ExtTree_MnfFlexChild;
            if (col == QLatin1String("joints")) return MxFunctions::Motion_ConnectorChildItem;
            if (col == QLatin1String("couplings")) return MxFunctions::Motion_CouplingChildItem;
            if (col == QLatin1String("drives")) return MxFunctions::Motion_DriveChildItem;
            if (col == QLatin1String("bodyDrives")) return ExtTree_BodyDriveChild;
            if (col == QLatin1String("springs")) return MxFunctions::Motion_SpringChildItem;
            if (col == QLatin1String("vectorForces") || col == QLatin1String("scalarForces")
                || col == QLatin1String("scalarTorques") || col == QLatin1String("threePointForces")
                || col == QLatin1String("threePointTorques"))
                return MxFunctions::Motion_LiYuanChildItem;
            if (col == QLatin1String("softStops")) return ExtTree_SoftStopChild;
            if (col == QLatin1String("tensionCables")) return ExtTree_TensionCableChild;
            if (col == QLatin1String("flexibleCables")) return ExtTree_FlexibleCableChild;
            if (col == QLatin1String("pulleyCables")) return ExtTree_PulleyCableChild;
            if (col == QLatin1String("contacts")) return MxFunctions::Motion_ContactChildItem;
            if (col == QLatin1String("markers")) return MxFunctions::Motion_MarkerChildItem;
            if (col == QLatin1String("sensors")) return MxFunctions::Motion_SensorChildItem;
            if (col == QLatin1String("controllers")) return MxFunctions::Motion_ControllerChildItem;
            if (col == QLatin1String("controlInputs")) return MxFunctions::Motion_ControlInputChildItem;
            if (col == QLatin1String("scenarios")) return MxFunctions::Motion_ScenarioChildItem;
            if (col == QLatin1String("hydraulicCylinders")) return ExtTree_HydCylinderChild;
            if (col == QLatin1String("hydraulicMotors")) return ExtTree_HydMotorChild;
            if (col == QLatin1String("hydraulicNodes")) return ExtTree_HydNodeChild;
            if (col == QLatin1String("hydraulicComponents")) return ExtTree_HydCompChild;
            if (col == QLatin1String("electricMotors")) return ExtTree_ElecMotorChild;
            if (col == QLatin1String("powerSupplies")) return ExtTree_PowerSupplyChild;
            if (col == QLatin1String("inverters")) return ExtTree_InverterChild;
            if (col == QLatin1String("ehaActuators")) return ExtTree_EhaChild;
            if (col == QLatin1String("emaActuators")) return ExtTree_EmaChild;
            if (col == QLatin1String("electroImports")) return ExtTree_ElectroImportChild;
            if (col == QLatin1String("electroExports")) return ExtTree_ElectroExportChild;
            return 0;
        }

        decltype(MxFunctions::Tree_Yes) computeMotionEntityTreeState(
            const MotionOcc::NativeMotionDocument& doc,
            const QString& col,
            const QJsonObject& row)
        {
            const auto ok = MxFunctions::Tree_Yes;
            const auto fail = MxFunctions::Tree_Failure;
            if (row.isEmpty())
                return fail;

            auto hasBody = [&](int bid) {
                return bid >= 0 && !doc.entity(QStringLiteral("bodies"), bid).isEmpty();
            };
            auto hasBodyOrGround = [&](int bid) {
                return bid == -1 || hasBody(bid);
            };
            auto hasJoint = [&](int jid) {
                return jid >= 0 && !doc.entity(QStringLiteral("joints"), jid).isEmpty();
            };
            auto hasHydNode = [&](int nid) {
                if (nid < 0)
                    return false;
                const QJsonObject n = doc.entity(QStringLiteral("hydraulicNodes"), nid);
                return !n.isEmpty() && n.value("enabled").toBool(true);
            };
            auto hasPortConnectionFor = [&](bool isMotor, int actId, const QString& portName) {
                for (const auto& cv : doc.collection(QStringLiteral("hydraulicComponents")))
                {
                    const auto c = cv.toObject();
                    if (!c.value("enabled").toBool(true) || c.value("componentType").toString() != QLatin1String("PortConnection"))
                        continue;
                    const bool cMotor = c.value("actuatorType").toString(QStringLiteral("Cylinder")) == QLatin1String("Motor");
                    if (cMotor == isMotor && c.value("actuatorId").toInt(-1) == actId
                        && c.value("actuatorPort").toString(QStringLiteral("A")) == portName
                        && hasHydNode(c.value("targetNodeId").toInt(-1)))
                    {
                        return true;
                    }
                }
                return false;
            };
            auto validTwoPointsMount = [&](const QJsonObject& o) {
                const int bi = o.value("bodyIId").toInt(-1);
                const int bj = o.value("bodyJId").toInt(-1);
                if (bi == bj || (bi < 0 && bj < 0) || !hasBodyOrGround(bi) || !hasBodyOrGround(bj))
                    return false;
                if (o.value("localI").isObject() && o.value("localJ").isObject())
                {
                    const auto pi = o.value("localI").toObject();
                    const auto pj = o.value("localJ").toObject();
                    const double dx = pi.value("x").toDouble() - pj.value("x").toDouble();
                    const double dy = pi.value("y").toDouble() - pj.value("y").toDouble();
                    const double dz = pi.value("z").toDouble() - pj.value("z").toDouble();
                    if (std::hypot(dx, std::hypot(dy, dz)) <= 1e-6)
                        return false;
                }
                return true;
            };

            const int id = row.value("id").toInt(-1);

            if (col == QLatin1String("bodies"))
            {
                const bool hasParts = !doc.bodyPartBindings.value(id).isEmpty();
                const bool customMass = row.value("useCustomMass").toBool(false) && row.value("mass").toDouble(0.0) > 0.0;
                return (hasParts || customMass) ? ok : fail;
            }
            if (col == QLatin1String("autoFlexBodies"))
            {
                const int bid = row.value("targetBodyId").toInt(-1);
                if (!hasBody(bid) || doc.entity(QStringLiteral("bodies"), bid).value("isFixed").toBool(false))
                    return fail;
                const bool hasMesh = !doc.bodyPartBindings.value(bid).isEmpty()
                                     || !row.value("meshFile").toString().isEmpty()
                                     || !row.value("mesh").toObject().isEmpty();
                return hasMesh ? ok : fail;
            }
            if (col == QLatin1String("importedMnfBodies"))
            {
                const int bid = row.value("targetBodyId").toInt(-1);
                if (!hasBody(bid) || doc.entity(QStringLiteral("bodies"), bid).value("isFixed").toBool(false))
                    return fail;
                return !row.value("mnfFile").toString().trimmed().isEmpty() ? ok : fail;
            }
            if (col == QLatin1String("joints"))
            {
                const int a = row.value("actionBodyId").toInt(-1);
                const int b = row.value("baseBodyId").toInt(-1);
                if (!hasBody(a) || a == b || !hasBodyOrGround(b))
                    return fail;
                const QString jt = row.value("jointType").toString();
                if (jt == QLatin1String("PointOnSurface") && !hasBody(b))
                    return fail;
                if (jt == QLatin1String("PointOnCurve") && row.value("curveEdgeIds").toArray().isEmpty())
                    return fail;
                if (jt == QLatin1String("CurveOnCurve")
                    && (row.value("curveIEdgeIds").toArray().isEmpty() || row.value("curveJEdgeIds").toArray().isEmpty()))
                    return fail;
                return ok;
            }
            if (col == QLatin1String("couplings"))
            {
                const int j1 = row.value("firstJointId").toInt(-1);
                const int j2 = row.value("secondJointId").toInt(-1);
                return (hasJoint(j1) && hasJoint(j2) && j1 != j2) ? ok : fail;
            }
            if (col == QLatin1String("drives"))
            {
                const int tj = row.value("targetJointId").toInt(-1);
                if (!hasJoint(tj))
                    return fail;
                return MotionOcc::nativeTypedRecordIssue(row, QStringLiteral("drives"), doc).isEmpty() ? ok : fail;
            }
            if (col == QLatin1String("bodyDrives"))
            {
                const int tb = row.value("targetBodyId").toInt(-1);
                const int rb = row.value("referenceBodyId").toInt(-1);
                return (hasBody(tb) && tb != rb && hasBodyOrGround(rb)) ? ok : fail;
            }
            if (col == QLatin1String("springs"))
            {
                const QString st = row.value("springType").toString();
                if (st == QLatin1String("BodyPoint"))
                {
                    if (row.contains("markerIId") || row.contains("markerJId"))
                    {
                        const int mi = row.value("markerIId").toInt(-1);
                        const int mj = row.value("markerJId").toInt(-1);
                        return (!doc.entity(QStringLiteral("markers"), mi).isEmpty()
                                && !doc.entity(QStringLiteral("markers"), mj).isEmpty() && mi != mj) ? ok : fail;
                    }
                    const int bi = row.value("bodyIId").toInt(-1);
                    const int bj = row.value("bodyJId").toInt(-1);
                    return ((bi >= 0 || bj >= 0) && bi != bj && hasBodyOrGround(bi) && hasBodyOrGround(bj)) ? ok : fail;
                }
                const int jid = row.value("jointId").toInt(row.value("targetJointId").toInt(-1));
                return hasJoint(jid) ? ok : fail;
            }
            if (col == QLatin1String("vectorForces"))
            {
                const int bid = row.value("bodyId").toInt(-1);
                if (!hasBody(bid))
                    return fail;
                if (row.value("loadType").toString() == QLatin1String("Bushing"))
                {
                    const int baseId = row.value("baseBodyId").toInt(-1);
                    if (bid == baseId || !hasBodyOrGround(baseId))
                        return fail;
                }
                return ok;
            }
            if (col == QLatin1String("scalarForces") || col == QLatin1String("scalarTorques")
                || col == QLatin1String("softStops") || col == QLatin1String("tensionCables"))
            {
                if (row.contains("markerIId") || row.contains("markerJId"))
                {
                    const int mi = row.value("markerIId").toInt(-1);
                    const int mj = row.value("markerJId").toInt(-1);
                    return (!doc.entity(QStringLiteral("markers"), mi).isEmpty()
                            && !doc.entity(QStringLiteral("markers"), mj).isEmpty() && mi != mj) ? ok : fail;
                }
                const int bi = row.value("bodyIId").toInt(-1);
                const int bj = row.value("bodyJId").toInt(-1);
                return ((bi >= 0 || bj >= 0) && bi != bj && hasBodyOrGround(bi) && hasBodyOrGround(bj)) ? ok : fail;
            }
            if (col == QLatin1String("flexibleCables"))
                return MotionOcc::flexibleMountIssue(row,doc).isEmpty() && MotionOcc::cableAnalysisIssue(row).isEmpty()?ok:fail;
            if (col == QLatin1String("pulleyCables"))
                return MotionOcc::pulleyMountIssue(row,doc.collection("bodies")).isEmpty()
                    && MotionOcc::pulleyPathIssue(row).isEmpty()?ok:fail;
            if (col == QLatin1String("threePointForces") || col == QLatin1String("threePointTorques"))
            {
                const int bi = row.value("bodyIId").toInt(-1);
                const int tb = row.value("targetBodyId").toInt(-1);
                const int ob = row.value("originBodyId").toInt(-1);
                return (hasBody(bi) && hasBodyOrGround(tb) && hasBodyOrGround(ob)) ? ok : fail;
            }
            if (col == QLatin1String("contacts"))
            {
                const int a = row.value("actionBodyId").toInt(-1);
                const int b = row.value("baseBodyId").toInt(-1);
                return (hasBody(a) && hasBody(b) && a != b) ? ok : fail;
            }
            if (col == QLatin1String("markers"))
            {
                return hasBodyOrGround(row.value("bodyId").toInt(-1)) ? ok : fail;
            }
            if (col == QLatin1String("sensors"))
            {
                const QString st = row.value("sensorType").toString();
                if (st.startsWith(QLatin1String("Body")))
                {
                    if (!hasBody(row.value("targetBodyId").toInt(-1)))
                        return fail;
                }
                else if (st == QLatin1String("JointReaction"))
                {
                    if (!hasJoint(row.value("targetJointId").toInt(-1)))
                        return fail;
                }
                else if (st == QLatin1String("DriveActuation"))
                {
                    if (doc.entity(QStringLiteral("drives"), row.value("targetDriveId").toInt(-1)).isEmpty())
                        return fail;
                }
                else if (st == QLatin1String("Distance"))
                {
                    const int ba = row.value("pointA").toObject().value("bodyId").toInt(-1);
                    const int bb = row.value("pointB").toObject().value("bodyId").toInt(-1);
                    if ((ba < 0 && bb < 0) || !hasBodyOrGround(ba) || !hasBodyOrGround(bb))
                        return fail;
                }
                else if (st == QLatin1String("Angle"))
                {
                    const int ba = row.value("bodyAId").toInt(-1);
                    const int bb = row.value("bodyBId").toInt(-1);
                    if ((ba < 0 && bb < 0) || ba == bb || !hasBodyOrGround(ba) || !hasBodyOrGround(bb))
                        return fail;
                }
                return MotionOcc::nativeTypedRecordIssue(row, QStringLiteral("sensors"), doc).isEmpty() ? ok : fail;
            }
            if (col == QLatin1String("controllers"))
            {
                if (doc.entity(QStringLiteral("drives"), row.value("targetDriveId").toInt(-1)).isEmpty())
                    return fail;
                return MotionOcc::nativeTypedRecordIssue(row, QStringLiteral("controllers"), doc).isEmpty() ? ok : fail;
            }
            if (col == QLatin1String("controlInputs") || col == QLatin1String("scenarios"))
            {
                return MotionOcc::nativeTypedRecordIssue(row, col, doc).isEmpty() ? ok : fail;
            }
            if (col == QLatin1String("hydraulicCylinders"))
            {
                if (row.value("mountMode").toString(QStringLiteral("Points")) == QLatin1String("Joint"))
                {
                    const int jid = row.value("targetJointId").toInt(-1);
                    const QString jt = doc.entity(QStringLiteral("joints"), jid).value("jointType").toString();
                    if (jt != QLatin1String("Translational") && jt != QLatin1String("Cylindrical"))
                        return fail;
                }
                else if (!validTwoPointsMount(row))
                {
                    return fail;
                }
                if (row.value("supplyMode").toString() == QLatin1String("ExternalCircuit"))
                {
                    const bool okA = hasHydNode(row.value("portANodeId").toInt(-1)) || hasPortConnectionFor(false, id, QStringLiteral("A"));
                    const bool okB = hasHydNode(row.value("portBNodeId").toInt(-1)) || hasPortConnectionFor(false, id, QStringLiteral("B"));
                    if (!okA || !okB)
                        return fail;
                }
                return MotionOcc::nativeTypedRecordIssue(row, col, doc).isEmpty() ? ok : fail;
            }
            if (col == QLatin1String("hydraulicMotors"))
            {
                const int jid = row.value("targetJointId").toInt(-1);
                const QString jt = doc.entity(QStringLiteral("joints"), jid).value("jointType").toString();
                if (jt != QLatin1String("Revolute") && jt != QLatin1String("Cylindrical"))
                    return fail;
                if (row.value("supplyMode").toString() == QLatin1String("ExternalCircuit"))
                {
                    const bool okA = hasHydNode(row.value("portANodeId").toInt(-1)) || hasPortConnectionFor(true, id, QStringLiteral("A"));
                    const bool okB = hasHydNode(row.value("portBNodeId").toInt(-1)) || hasPortConnectionFor(true, id, QStringLiteral("B"));
                    if (!okA || !okB)
                        return fail;
                }
                return MotionOcc::nativeTypedRecordIssue(row, col, doc).isEmpty() ? ok : fail;
            }
            if (col == QLatin1String("hydraulicNodes"))
            {
                bool referenced = false;
                for (const auto& cv : doc.collection(QStringLiteral("hydraulicComponents")))
                {
                    const auto c = cv.toObject();
                    if (!c.value("enabled").toBool(true))
                        continue;
                    for (const char* k : {"inletNodeId", "outletNodeId", "suctionNodeId", "deliveryNodeId",
                                          "portPNodeId", "portTNodeId", "portANodeId", "portBNodeId", "targetNodeId"})
                    {
                        if (c.value(QLatin1String(k)).toInt(-1) == id)
                        {
                            referenced = true;
                            break;
                        }
                    }
                    if (referenced)
                        break;
                }
                if (!referenced)
                {
                    for (const char* actCol : {"hydraulicCylinders", "hydraulicMotors"})
                    {
                        for (const auto& av : doc.collection(QLatin1String(actCol)))
                        {
                            const auto a = av.toObject();
                            if (!a.value("enabled").toBool(true) || a.value("supplyMode").toString() != QLatin1String("ExternalCircuit"))
                                continue;
                            if (a.value("portANodeId").toInt(-1) == id || a.value("portBNodeId").toInt(-1) == id)
                            {
                                referenced = true;
                                break;
                            }
                        }
                        if (referenced)
                            break;
                    }
                }
                return referenced ? ok : fail;
            }
            if (col == QLatin1String("hydraulicComponents"))
            {
                const QString ct = row.value("componentType").toString();
                if (ct == QLatin1String("PortConnection"))
                {
                    if (!hasHydNode(row.value("targetNodeId").toInt(-1)))
                        return fail;
                    const bool isMot = row.value("actuatorType").toString(QStringLiteral("Cylinder")) == QLatin1String("Motor");
                    const int aid = row.value("actuatorId").toInt(-1);
                    const QJsonObject act = doc.entity(isMot ? QStringLiteral("hydraulicMotors") : QStringLiteral("hydraulicCylinders"), aid);
                    return (!act.isEmpty() && act.value("enabled").toBool(true)) ? ok : fail;
                }
                if (ct == QLatin1String("Accumulator"))
                    return hasHydNode(row.value("targetNodeId").toInt(-1)) ? ok : fail;
                if (ct == QLatin1String("Pump"))
                {
                    const int s = row.value("suctionNodeId").toInt(-1);
                    const int d = row.value("deliveryNodeId").toInt(-1);
                    return (hasHydNode(s) && hasHydNode(d) && s != d) ? ok : fail;
                }
                if (ct == QLatin1String("DirectionalValve") || ct == QLatin1String("ServoValve"))
                {
                    return (hasHydNode(row.value("portPNodeId").toInt(-1))
                            && hasHydNode(row.value("portTNodeId").toInt(-1))
                            && hasHydNode(row.value("portANodeId").toInt(-1))
                            && hasHydNode(row.value("portBNodeId").toInt(-1))) ? ok : fail;
                }
                const int inN = row.value("inletNodeId").toInt(-1);
                const int outN = row.value("outletNodeId").toInt(-1);
                return (hasHydNode(inN) && hasHydNode(outN) && inN != outN) ? ok : fail;
            }
            if (col == QLatin1String("electricMotors"))
            {
                const int jid = row.value("targetJointId").toInt(-1);
                const QString jt = doc.entity(QStringLiteral("joints"), jid).value("jointType").toString();
                if (jt != QLatin1String("Revolute") && jt != QLatin1String("Cylindrical"))
                    return fail;
                if (row.value("controlMode").toString() == QLatin1String("ExternalInverter"))
                {
                    if (doc.entity(QStringLiteral("inverters"), row.value("inverterId").toInt(-1)).isEmpty())
                        return fail;
                }
                return MotionOcc::nativeTypedRecordIssue(row, col, doc).isEmpty() ? ok : fail;
            }
            if (col == QLatin1String("ehaActuators") || col == QLatin1String("emaActuators"))
            {
                if (row.value("mountMode").toString(QStringLiteral("Points")) == QLatin1String("Joint"))
                {
                    const int jid = row.value("targetJointId").toInt(-1);
                    const QString jt = doc.entity(QStringLiteral("joints"), jid).value("jointType").toString();
                    if (jt != QLatin1String("Translational") && jt != QLatin1String("Cylindrical"))
                        return fail;
                }
                else if (!validTwoPointsMount(row))
                {
                    return fail;
                }
                if (row.value("controlMode").toString() == QLatin1String("ExternalInverter"))
                {
                    if (doc.entity(QStringLiteral("inverters"), row.value("inverterId").toInt(-1)).isEmpty())
                        return fail;
                }
                return MotionOcc::nativeTypedRecordIssue(row, col, doc).isEmpty() ? ok : fail;
            }
            if (col == QLatin1String("inverters"))
            {
                const int sid = row.value("supplyId").toInt(-1);
                if (sid >= 0 && doc.entity(QStringLiteral("powerSupplies"), sid).isEmpty())
                    return fail;
                bool bound = false;
                for (const char* actCol : {"electricMotors", "ehaActuators", "emaActuators"})
                {
                    for (const auto& av : doc.collection(QLatin1String(actCol)))
                    {
                        const auto a = av.toObject();
                        if (a.value("enabled").toBool(true)
                            && a.value("controlMode").toString() == QLatin1String("ExternalInverter")
                            && a.value("inverterId").toInt(-1) == id)
                        {
                            bound = true;
                            break;
                        }
                    }
                    if (bound)
                        break;
                }
                return bound ? ok : fail;
            }
            if (col == QLatin1String("powerSupplies"))
            {
                for (const auto& iv : doc.collection(QStringLiteral("inverters")))
                {
                    const auto inv = iv.toObject();
                    if (inv.value("enabled").toBool(true) && inv.value("supplyId").toInt(-1) == id)
                        return ok;
                }
                return fail;
            }
            return ok;
        }

        QString collectionForChildTreeType(int treeType)
        {
            switch (treeType)
            {
            case MxFunctions::Motion_MovingBodyChildItem: return QStringLiteral("bodies");
            case MxFunctions::Motion_AutoFlexChildItem: return QStringLiteral("autoFlexBodies");
            case ExtTree_MnfFlexChild: return QStringLiteral("importedMnfBodies");
            case MxFunctions::Motion_ConnectorChildItem: return QStringLiteral("joints");
            case MxFunctions::Motion_CouplingChildItem: return QStringLiteral("couplings");
            case MxFunctions::Motion_DriveChildItem: return QStringLiteral("drives");
            case ExtTree_BodyDriveChild: return QStringLiteral("bodyDrives");
            case MxFunctions::Motion_SpringChildItem: return QStringLiteral("springs");
            case MxFunctions::Motion_LiYuanChildItem: return QStringLiteral("vectorForces");
            case ExtTree_SoftStopChild: return QStringLiteral("softStops");
            case ExtTree_TensionCableChild: return QStringLiteral("tensionCables");
            case ExtTree_FlexibleCableChild: return QStringLiteral("flexibleCables");
            case ExtTree_PulleyCableChild: return QStringLiteral("pulleyCables");
            case MxFunctions::Motion_ContactChildItem: return QStringLiteral("contacts");
            case MxFunctions::Motion_MarkerChildItem: return QStringLiteral("markers");
            case MxFunctions::Motion_SensorChildItem: return QStringLiteral("sensors");
            case MxFunctions::Motion_ControllerChildItem: return QStringLiteral("controllers");
            case MxFunctions::Motion_ControlInputChildItem: return QStringLiteral("controlInputs");
            case MxFunctions::Motion_ScenarioChildItem: return QStringLiteral("scenarios");
            case ExtTree_HydCylinderChild: return QStringLiteral("hydraulicCylinders");
            case ExtTree_HydMotorChild: return QStringLiteral("hydraulicMotors");
            case ExtTree_HydNodeChild: return QStringLiteral("hydraulicNodes");
            case ExtTree_HydCompChild: return QStringLiteral("hydraulicComponents");
            case ExtTree_ElecMotorChild: return QStringLiteral("electricMotors");
            case ExtTree_PowerSupplyChild: return QStringLiteral("powerSupplies");
            case ExtTree_InverterChild: return QStringLiteral("inverters");
            case ExtTree_EhaChild: return QStringLiteral("ehaActuators");
            case ExtTree_EmaChild: return QStringLiteral("emaActuators");
            case ExtTree_ElectroImportChild: return QStringLiteral("electroImports");
            case ExtTree_ElectroExportChild: return QStringLiteral("electroExports");
            default: return {};
            }
        }

        QStringList candidateCollectionsForChildTreeType(int treeType)
        {
            if (treeType == MxFunctions::Motion_LiYuanChildItem)
            {
                return {
                    QStringLiteral("vectorForces"),
                    QStringLiteral("scalarForces"),
                    QStringLiteral("scalarTorques"),
                    QStringLiteral("threePointForces"),
                    QStringLiteral("threePointTorques")
                };
            }
            const QString single = collectionForChildTreeType(treeType);
            return single.isEmpty() ? QStringList{} : QStringList{single};
        }

        QString resolveActualEntityCollection(const MotionOcc::NativeMotionDocument& doc, int treeType, int phyID)
        {
            const QStringList candidates = candidateCollectionsForChildTreeType(treeType);
            if (phyID >= 0)
            {
                for (const QString& c : candidates)
                {
                    if (!doc.entity(c, phyID).isEmpty())
                        return c;
                }
            }
            return candidates.value(0);
        }

        MxFunctions::PhysicalFieldType physicalTypeForTreeType(int treeType)
        {
            switch (treeType)
            {
            case MxFunctions::Motion_MovingBodyChildItem: return MxFunctions::Physical_MotionBody;
            case MxFunctions::Motion_AutoFlexChildItem: return MxFunctions::Physical_MotionAutoFlex;
            case MxFunctions::Motion_ConnectorChildItem: return MxFunctions::Physical_MotionJoint;
            case MxFunctions::Motion_CouplingChildItem: return MxFunctions::Physical_MotionCoupling;
            case MxFunctions::Motion_DriveChildItem: return MxFunctions::Physical_MotionDrive;
            case MxFunctions::Motion_SpringChildItem: return MxFunctions::Physical_MotionSpring;
            case MxFunctions::Motion_LiYuanChildItem: return MxFunctions::Physical_MotionVectorForce;
            case MxFunctions::Motion_ContactChildItem: return MxFunctions::Physical_MotionContact;
            case MxFunctions::Motion_MarkerChildItem: return MxFunctions::Physical_MotionMarker;
            case MxFunctions::Motion_SensorChildItem: return MxFunctions::Physical_MotionSensor;
            case MxFunctions::Motion_ControllerChildItem: return MxFunctions::Physical_MotionController;
            case MxFunctions::Motion_ControlInputChildItem: return MxFunctions::Physical_MotionControlInput;
            case ExtTree_ElectroImportChild: return MxFunctions::Physical_MotionElectroImport;
            case ExtTree_ElectroExportChild: return MxFunctions::Physical_MotionElectroExport;
            case MxFunctions::Motion_ScenarioChildItem: return MxFunctions::Physical_MotionScenario;
            default: return MxFunctions::Physical_Error;
            }
        }

        ModelData::mModelData* lookupModelById(int modelID)
        {
            if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getViewportModel(modelID))
                return vm->getModelData();
            if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
                return vm->getModelData();
            return nullptr;
        }

        void recordImportedCadPathForModel(int modelID, const QString& rawHint)
        {
            if (modelID < 0)
                return;
            const QString trimmed = rawHint.trimmed();
            QString resolved;
            if (!trimmed.isEmpty() && QFileInfo(trimmed).isAbsolute() && QFileInfo::exists(trimmed))
            {
                resolved = QFileInfo(trimmed).absoluteFilePath();
            }
            if (resolved.isEmpty() && !trimmed.isEmpty())
            {
                const QString recentDir = MAppConfiguration::mAppConfiguration::getInstance()->_recentDir;
                if (!recentDir.isEmpty())
                {
                    const QString cand = QDir(recentDir).filePath(QFileInfo(trimmed).fileName());
                    if (QFileInfo::exists(cand))
                        resolved = QFileInfo(cand).absoluteFilePath();
                }
            }
            if (resolved.isEmpty())
            {
                const QString iniPath = QCoreApplication::applicationDirPath() + QStringLiteral("/../Setting/Settings.ini");
                if (QFileInfo::exists(iniPath))
                {
                    QSettings settings(iniPath, QSettings::IniFormat);
                    settings.beginGroup(QStringLiteral("recent"));
                    QStringList keys = settings.childKeys();
                    keys.sort();
                    for (int i = keys.size() - 1; i >= 0; --i)
                    {
                        const QString val = settings.value(keys[i]).toString().trimmed();
                        if (!val.isEmpty() && QFileInfo::exists(val))
                        {
                            if (trimmed.isEmpty()
                                || QFileInfo(val).fileName().compare(QFileInfo(trimmed).fileName(), Qt::CaseInsensitive) == 0)
                            {
                                resolved = QFileInfo(val).absoluteFilePath();
                                break;
                            }
                        }
                    }
                    settings.endGroup();
                }
            }
            if (resolved.isEmpty())
                return;
            const QString ext = QFileInfo(resolved).suffix().toLower();
            if (ext == QLatin1String("step") || ext == QLatin1String("stp")
                || ext == QLatin1String("iges") || ext == QLatin1String("igs")
                || ext == QLatin1String("brep"))
            {
                auto& rec=MotionModelStore::instance().ensure(modelID);
                // 追加导入时，已定位零件仍以原装配为基准。
                const auto gx=rec.extDoc.root.value("geometryExchange").toObject();
                if(gx.value("instanceOrder")=="step" && !gx.value("parts").toArray().isEmpty() &&
                   !MotionModelStore::resolveSourceCadPath(rec).isEmpty() &&
                   !MotionPanelHub::instance()->isImportingMotionJson())return;
                rec.sourceCadFilePath = resolved;
            }
        }

        bool isManagedMotionLevel1Group(int treeType);

        // 多体产品形态下：顶层根下除“部件”(ModelParentItem)与多体/机电液/求解方案一级分组外，其余隐式结构分组一律经 HiddenRole 隐藏
        bool isHiddenImplicitGroupType(int treeType)
        {
            if (treeType == MxFunctions::ModelParentItem)
                return false;
            if (isManagedMotionLevel1Group(treeType) || treeType >= 20000)
                return false;
            return true;
        }

        // 兜底摘除宿主部件属性面板（mGeoInfoPanel）“设置”栏中的结构残留“截面属性”与“材料”行，保留可见性、透明度与颜色
        void sanitizeActiveGeoInfoPanel()
        {
            auto* host = MechCommon::panelHostRef();
            QWidget* panel = host ? host->mainWidget() : nullptr;
            if (!panel || panel->property("mxMotionGeoInfoCleaned").toBool())
                return;
            const QString clsName = QString::fromLatin1(panel->metaObject()->className());
            if (!clsName.endsWith(QLatin1String("mGeoInfoPanel")))
                return;

            for (auto* fold : panel->findChildren<MechMainWindow::FoldSection*>())
            {
                if (!fold || fold->title().trimmed() != QStringLiteral("设置"))
                    continue;
                QFormLayout* form = fold->layout();
                if (!form)
                    continue;
                bool removedAny = false;
                for (int row = form->rowCount() - 1; row >= 0; --row)
                {
                    QLayoutItem* lblItem = form->itemAt(row, QFormLayout::LabelRole);
                    auto* lbl = lblItem ? qobject_cast<QLabel*>(lblItem->widget()) : nullptr;
                    if (!lbl)
                        continue;
                    const QString labelText = lbl->text().trimmed();
                    if (labelText != QStringLiteral("截面属性") && labelText != QStringLiteral("材料"))
                        continue;

                    QFormLayout::TakeRowResult taken = form->takeRow(row);
                    if (taken.labelItem)
                    {
                        if (QWidget* w = taken.labelItem->widget())
                            w->hide();
                        delete taken.labelItem;
                    }
                    if (taken.fieldItem)
                    {
                        if (QWidget* w = taken.fieldItem->widget())
                        {
                            w->hide();
                        }
                        else if (QLayout* subLayout = taken.fieldItem->layout())
                        {
                            while (QLayoutItem* subItem = subLayout->takeAt(0))
                            {
                                if (QWidget* subW = subItem->widget())
                                    subW->hide();
                                delete subItem;
                            }
                        }
                        delete taken.fieldItem;
                    }
                    removedAny = true;
                }
                if (removedAny)
                {
                    form->invalidate();
                    form->activate();
                    if (QWidget* cw = fold->contentWidget())
                    {
                        cw->updateGeometry();
                        if (fold->isExpanded())
                            cw->setMaximumHeight(cw->sizeHint().height());
                    }
                }
            }
            panel->setProperty("mxMotionGeoInfoCleaned", true);
        }

        // 动作编号仅在所属方案内唯一，树节点按当前文档顺序映射，写回沿用原方案与动作编号。
        QPair<int,int> actionOwner(const MotionOcc::NativeMotionDocument& doc,int key) {
            if(key>0)for(const auto& value:doc.collection("scenarios")){
                const auto scenario=value.toObject();
                const int count=scenario.value("actionSequence").toArray().size();
                if(key<=count)return {scenario["id"].toInt(),key-1};
                key-=count;
            }
            return {-1,-1};
        }
        bool renameSupplement(ModelData::mModelData* md,int treeType,int id,const QString& name) {
            if(!md || id<0 || name.isEmpty())return false;
            auto& rec=MotionModelStore::instance().ensure(md);
            syncRecordToDocument(md,rec);
            auto doc=rec.extDoc;
            const bool vehicle=treeType==ExtTree_RoadChild || treeType==ExtTree_TireChild;
            const bool action=treeType==ExtTree_ActionChild;
            const auto owner=action?actionOwner(doc,id):QPair<int,int>(-1,-1);
            const QString key=vehicle?"entities":action?"actionSequence":
                treeType==ExtTree_AircraftStrutChild?"aircraftStruts":
                treeType==ExtTree_RefGeomChild?"motionReferenceGeometry":treeType==ExtTree_DatumChild?"assemblyDatums":"assemblyOffsets";
            auto ext=doc.root.value("pluginExtensions").toObject();
            auto parent=vehicle?ext.value("vehicle").toObject():action?doc.entity("scenarios",owner.first):doc.root;
            auto records=parent.value(key).toArray();
            int index=treeType==ExtTree_RefGeomChild?id-1:action?owner.second:-1;
            if(!action && treeType!=ExtTree_RefGeomChild)
                for(int i=0;i<records.size();++i)if(records[i].toObject()["id"].toInt()==id){index=i;break;}
            if(index<0 || index>=records.size())return false;
            auto row=records.at(index).toObject();
            if(name==row["name"].toString())return true;
            for(int i=0;i<records.size();++i)if(i!=index && records.at(i).toObject()["name"].toString().compare(name,Qt::CaseInsensitive)==0){
                MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,QString("名称 %1 已存在。").arg(name),true);
                return false;
            }
            row["name"]=name;records[index]=row;parent[key]=records;
            if(vehicle){ext["vehicle"]=parent;doc.root["pluginExtensions"]=ext;}
            else if(action)replaceMeasurementRow(doc,"scenarios",parent);
            else doc.root=parent;
            commitTrialEdit(md,doc,"重命名"+name);
            return true;
        }

        struct MotionGroupSpec
        {
            int parentType;
            int defaultChildType;
            const char* title;
            const char* iconRel;
            QStringList collections;
            bool alwaysShow;
        };

        const QVector<MotionGroupSpec>& motionGroupSpecs()
        {
            static const QVector<MotionGroupSpec> specs{
                {ExtTree_AssemblyParent,                     ExtTree_AssemblyPart,                       "装配结构", "Motion/joint_smart_assembly.svg",          {}, false},
                {ExtTree_DatumParent,                        ExtTree_DatumChild,                         "装配基准", "Motion/controlInput.png",                  {}, false},
                {ExtTree_MateParent,                         ExtTree_MateChild,                          "装配配合", "Connector/duiqi.png",                      {}, false},
                {ExtTree_RoadParent,                         ExtTree_RoadChild,                          "道面",     "Motion/pavement.png",                         {}, false},
                {ExtTree_TireParent,                         ExtTree_TireChild,                          "轮胎",     "Motion/load_tire.svg",                         {}, false},
                // 12 个常驻核心多体分组（与原多体工作台单根树一级分组一致）
                {MxFunctions::Motion_MovingBodyParentItem,   MxFunctions::Motion_MovingBodyChildItem,   "运动体",   "BrowserTree/motion_movingBodyParentItem.png", {"bodies"}, true},
                {MxFunctions::Motion_AutoFlexParentItem,     MxFunctions::Motion_AutoFlexChildItem,     "柔性体",   "Motion/mnf.png",                              {"autoFlexBodies", "importedMnfBodies"}, true},
                {MxFunctions::Motion_ConnectorParentItem,    MxFunctions::Motion_ConnectorChildItem,    "运动副",   "BrowserTree/motion_connectorParentItem.png",  {"joints"}, true},
                {MxFunctions::Motion_CouplingParentItem,     MxFunctions::Motion_CouplingChildItem,     "耦合副",   "BrowserTree/motion_couplingParentItem.png",   {"couplings"}, true},
                {MxFunctions::Motion_DriveParentItem,        MxFunctions::Motion_DriveChildItem,        "驱动",     "BrowserTree/motion_driveParentItem.png",      {"drives", "bodyDrives"}, true},
                {MxFunctions::Motion_SpringParentItem,       MxFunctions::Motion_SpringChildItem,       "弹簧",     "Motion/force_spring.png",                     {"springs"}, true},
                {MxFunctions::Motion_LiYuanParentItem,       MxFunctions::Motion_LiYuanChildItem,       "力元",     "BrowserTree/motion_liYuanParentItem.png",     {"vectorForces", "scalarForces", "scalarTorques", "threePointForces", "threePointTorques", "softStops", "tensionCables"}, true},
                {ExtTree_FlexibleCableParent,                ExtTree_FlexibleCableChild,                "柔性线缆", "Motion/conn_flexible_cable.svg",                        {"flexibleCables"}, false},
                {ExtTree_PulleyCableParent,                  ExtTree_PulleyCableChild,                  "滑轮拉索", "Motion/conn_pulley_cable.svg",                   {"pulleyCables"}, false},
                {ExtTree_RefGeomParent,                      ExtTree_RefGeomChild,                       "装配参考几何", "BrowserTree/motion_curveChildItem.png",     {}, false},
                {MxFunctions::Motion_SensorParentItem,       MxFunctions::Motion_SensorChildItem,       "测量",     "Motion/sensor.png",                           {"sensors"}, true},
                {MxFunctions::Motion_ControllerParentItem,   MxFunctions::Motion_ControllerChildItem,   "控制器",   "Motion/controlCalculation.png",               {"controllers"}, true},
                {MxFunctions::Motion_MarkerParentItem,       MxFunctions::Motion_MarkerChildItem,       "标记点",   "caotu/dian.png",                              {"markers"}, true},
                {MxFunctions::Motion_ContactParentItem,      MxFunctions::Motion_ContactChildItem,      "接触",     "Motion/contact.png",                          {"contacts"}, true},
                {MxFunctions::Motion_ControlInputParentItem, MxFunctions::Motion_ControlInputChildItem, "控制输入", "Motion/controlInput.png",                     {"controlInputs"}, true},

                // 机电液多物理场分组（有对象时自动挂载在一级分组中）
                {ExtTree_HydCylinderParent, ExtTree_HydCylinderChild, "液压缸",         "Motion/mp_hyd_cylinder.svg",   {"hydraulicCylinders"},  false},
                {ExtTree_HydMotorParent,    ExtTree_HydMotorChild,    "液压马达",       "Motion/mp_hyd_motor.svg",      {"hydraulicMotors"},     false},
                {ExtTree_HydNodeParent,     ExtTree_HydNodeChild,     "液压节点",       "Motion/mp_hyd_node_group.svg", {"hydraulicNodes"},      false},
                {ExtTree_HydCompParent,     ExtTree_HydCompChild,     "液压元件",       "Motion/mp_hyd_comp_group.svg", {"hydraulicComponents"}, false},
                {ExtTree_ElecMotorParent,   ExtTree_ElecMotorChild,   "伺服电机",       "Motion/mp_elec_motor.svg",     {"electricMotors"},      false},
                {ExtTree_PowerSupplyParent, ExtTree_PowerSupplyChild, "直流电源",       "Motion/mp_power_supply.svg",   {"powerSupplies"},       false},
                {ExtTree_InverterParent,    ExtTree_InverterChild,    "伺服逆变器",     "Motion/mp_inverter.svg",       {"inverters"},           false},
                {ExtTree_EhaParent,         ExtTree_EhaChild,         "电液作动器 EHA", "Motion/mp_eha_actuator.svg",   {"ehaActuators"},        false},
                {ExtTree_EmaParent,         ExtTree_EmaChild,         "机电作动器 EMA", "Motion/mp_ema_actuator.svg",   {"emaActuators"},        false},
                {ExtTree_ElectroImportParent, ExtTree_ElectroImportChild, "一维联合模型", "Motion/mech_electro_import.png", {"electroImports", "electroExports"}, false}
            };
            return specs;
        }

        bool isManagedMotionLevel1Group(int treeType)
        {
            if (treeType == MxFunctions::Motion_ScenarioParentItem || treeType == MxFunctions::Motion_RootItem)
                return true;
            for (const auto& sp : motionGroupSpecs())
            {
                if (sp.parentType == treeType)
                    return true;
            }
            return false;
        }
    } // namespace

    // =========================================================================
    // 1. 前处理模型树贡献者 MotionTreeContributor
    //    单根多体树形态：顶层根“多体动力学-N”下仅展示“部件”与多体/机电液/求解方案分组
    // =========================================================================
    class MotionTreeContributor final : public QObject, public MechCommon::IPreTreeContributor
    {
    public:
        MotionTreeContributor()
        {
            MotionModelStore::normalizeApplicationWorkingDirectories();
            QTimer::singleShot(0, this, []() {
                MotionModelStore::normalizeApplicationWorkingDirectories();
            });
            auto* bus = MotionWorkbenchSignals::instance();

            connect(bus, &MotionWorkbenchSignals::createUpdateMotionBodySig, this,
                    [this](bool isCreate, int id) {
                        syncSingleEntityTreeItem(MxFunctions::Motion_MovingBodyParentItem,
                                                 MxFunctions::Motion_MovingBodyChildItem,
                                                 {QStringLiteral("bodies")}, id, isCreate);
                    });
            connect(bus, &MotionWorkbenchSignals::createUpdateMotionBodyBatchSig, this,
                    [this](const QVector<int>& ids) { syncBodyBatchTreeItems(ids); });
            connect(bus, &MotionWorkbenchSignals::createUpdateMotionJointSig, this,
                    [this](bool isCreate, int id) {
                        syncSingleEntityTreeItem(MxFunctions::Motion_ConnectorParentItem,
                                                 MxFunctions::Motion_ConnectorChildItem,
                                                 {QStringLiteral("joints")}, id, isCreate);
                    });
            connect(bus, &MotionWorkbenchSignals::createUpdateMotionCouplingSig, this,
                    [this](bool isCreate, int id) {
                        syncSingleEntityTreeItem(MxFunctions::Motion_CouplingParentItem,
                                                 MxFunctions::Motion_CouplingChildItem,
                                                 {QStringLiteral("couplings")}, id, isCreate);
                    });
            connect(bus, &MotionWorkbenchSignals::createUpdateMotionDriveSig, this,
                    [this](bool isCreate, int id) {
                        syncSingleEntityTreeItem(MxFunctions::Motion_DriveParentItem,
                                                 MxFunctions::Motion_DriveChildItem,
                                                 {QStringLiteral("drives")}, id, isCreate);
                    });
            connect(bus, &MotionWorkbenchSignals::createUpdateMotionMarkerSig, this,
                    [this](bool isCreate, int id) {
                        syncSingleEntityTreeItem(MxFunctions::Motion_MarkerParentItem,
                                                 MxFunctions::Motion_MarkerChildItem,
                                                 {QStringLiteral("markers")}, id, isCreate);
                    });
            connect(bus, &MotionWorkbenchSignals::createUpdateMotionVectorForceSig, this,
                    [this](bool isCreate, int id) {
                        syncSingleEntityTreeItem(MxFunctions::Motion_LiYuanParentItem,
                                                 MxFunctions::Motion_LiYuanChildItem,
                                                 {QStringLiteral("vectorForces"),
                                                  QStringLiteral("scalarForces"),
                                                  QStringLiteral("scalarTorques"),
                                                  QStringLiteral("threePointForces"),
                                                  QStringLiteral("threePointTorques")},
                                                 id, isCreate);
                    });
            connect(bus, &MotionWorkbenchSignals::createUpdateMotionContactSig, this,
                    [this](bool isCreate, int id) {
                        syncSingleEntityTreeItem(MxFunctions::Motion_ContactParentItem,
                                                 MxFunctions::Motion_ContactChildItem,
                                                 {QStringLiteral("contacts")}, id, isCreate);
                    });
            connect(bus, &MotionWorkbenchSignals::createUpdateMotionSpringSig, this,
                    [this](bool isCreate, int id) {
                        syncSingleEntityTreeItem(MxFunctions::Motion_SpringParentItem,
                                                 MxFunctions::Motion_SpringChildItem,
                                                 {QStringLiteral("springs")}, id, isCreate);
                    });
            connect(bus, &MotionWorkbenchSignals::createUpdateMotionControlInputSig, this,
                    [this](bool isCreate, int id) {
                        syncSingleEntityTreeItem(MxFunctions::Motion_ControlInputParentItem,
                                                 MxFunctions::Motion_ControlInputChildItem,
                                                 {QStringLiteral("controlInputs")}, id, isCreate);
                    });
            connect(bus, &MotionWorkbenchSignals::createUpdateMotionSensorSig, this,
                    [this](bool isCreate, int id) {
                        syncSingleEntityTreeItem(MxFunctions::Motion_SensorParentItem,
                                                 MxFunctions::Motion_SensorChildItem,
                                                 {QStringLiteral("sensors")}, id, isCreate);
                    });
            connect(bus, &MotionWorkbenchSignals::createUpdateMotionControllerSig, this,
                    [this](bool isCreate, int id) {
                        syncSingleEntityTreeItem(MxFunctions::Motion_ControllerParentItem,
                                                 MxFunctions::Motion_ControllerChildItem,
                                                 {QStringLiteral("controllers")}, id, isCreate);
                    });
            connect(bus, &MotionWorkbenchSignals::createUpdateMotionAutoFlexSig, this,
                    [this](bool isCreate, int id) {
                        syncSingleEntityTreeItem(MxFunctions::Motion_AutoFlexParentItem,
                                                 MxFunctions::Motion_AutoFlexChildItem,
                                                 {QStringLiteral("autoFlexBodies")}, id, isCreate);
                    });
            connect(bus, &MotionWorkbenchSignals::createUpdateMotionScenarioSig, this,
                    [this](bool isCreate, int id) {
                        syncSingleEntityTreeItem(MxFunctions::Motion_ScenarioParentItem,
                                                 MxFunctions::Motion_ScenarioChildItem,
                                                 {QStringLiteral("scenarios")}, id, isCreate);
                    });
            connect(bus, &MotionWorkbenchSignals::createUpdateMotionElectroImportSig, this,
                    [this](bool isCreate, int id) {
                        syncSingleEntityTreeItem(ExtTree_ElectroImportParent,
                                                 ExtTree_ElectroImportChild,
                                                 {QStringLiteral("electroImports")}, id, isCreate);
                    });
            connect(bus, &MotionWorkbenchSignals::createUpdateMotionElectroExportSig, this,
                    [this](bool isCreate, int id) {
                        syncSingleEntityTreeItem(ExtTree_ElectroImportParent,
                                                 ExtTree_ElectroExportChild,
                                                 {QStringLiteral("electroExports")}, id, isCreate);
                    });
            connect(bus, &MotionWorkbenchSignals::createUpdateExtendedEntitySig, this,
                    [this](const QString& col, int id, bool isCreate) {
                        int parentType = 0;
                        int childType = 0;
                        for (const auto& sp : motionGroupSpecs())
                        {
                            if (sp.collections.contains(col))
                            {
                                parentType = sp.parentType;
                                childType = sp.defaultChildType;
                                if (col == QLatin1String("importedMnfBodies")) childType = ExtTree_MnfFlexChild;
                                else if (col == QLatin1String("bodyDrives")) childType = ExtTree_BodyDriveChild;
                                else if (col == QLatin1String("softStops")) childType = ExtTree_SoftStopChild;
                                else if (col == QLatin1String("tensionCables")) childType = ExtTree_TensionCableChild;
                                else if (col == QLatin1String("flexibleCables")) childType = ExtTree_FlexibleCableChild;
                                else if (col == QLatin1String("pulleyCables")) childType = ExtTree_PulleyCableChild;
                                break;
                            }
                        }
                        if (parentType != 0 && childType != 0)
                            syncSingleEntityTreeItem(parentType, childType, {col}, id, isCreate);
                        else
                            queueSubtreeRefresh();
                    });
            connect(bus, &MotionWorkbenchSignals::solveFinishedSig, this,
                    [this](int scenarioId, bool ok) {
                        ensureScenarioResultLeavesInTree(scenarioId);
                        if (!ok)
                            return;
                        int mid = -1;
                        if (auto* curVm = MechPreData::mViewportModelManager::getInstance()
                                ? MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel() : nullptr)
                        {
                            if (curVm->getModelData())
                                mid = curVm->getModelData()->getModelDataID();
                        }
                        if (mid < 0)
                            mid = activeTreeModelId();
                        if (auto* rec = MotionModelStore::instance().findRecord(mid))
                        {
                            QString projPath = rec->lastProjectOrJsonPath.trimmed();
                            if (projPath.isEmpty())
                            {
                                if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getViewportModel(mid))
                                    projPath = vm->getMxcaePath().trimmed();
                            }
                            // 当当前模型关联已保存的 .mxcae 工程时，求解完成后自动将完整结果刷新至同目录 *.mxmres
                            if (projPath.endsWith(QStringLiteral(".mxcae"), Qt::CaseInsensitive))
                            {
                                const QString resPath = MotionResultArchive::companionResultPath(projPath);
                                if (!resPath.isEmpty() && MotionResultArchive::saveToFile(resPath, lookupModelById(mid), *rec))
                                {
                                    MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                                        0, QStringLiteral("求解结果已自动归档至：%1").arg(resPath), false);
                                }
                            }
                        }
                    });
            if (auto* gSig = MxFunctions::mGlobalSignals::getInstance())
            {
                auto onGlobalMsg = [this](const QString& msg) {
                    const QString prefix = QStringLiteral("几何导入完成：");
                    if (!msg.startsWith(prefix))
                        return;
                    int mid = -1;
                    if (auto* curVm = MechPreData::mViewportModelManager::getInstance()
                            ? MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel() : nullptr)
                    {
                        if (curVm->getModelData())
                            mid = curVm->getModelData()->getModelDataID();
                    }
                    if (mid < 0)
                        mid = activeTreeModelId();
                    recordImportedCadPathForModel(mid, msg.mid(prefix.size()));
                };
                connect(gSig, QOverload<const QString&, bool, bool>::of(&MxFunctions::mGlobalSignals::outputMessageSig),
                        this, [onGlobalMsg](const QString& msg, bool, bool) { onGlobalMsg(msg); });
                connect(gSig, QOverload<int, const QString&, bool, bool>::of(&MxFunctions::mGlobalSignals::outputMessageSig),
                        this, [onGlobalMsg](int, const QString& msg, bool, bool) { onGlobalMsg(msg); });
            }
            if (auto* mechSig = MechCommon::mMechGlobalSignals::getInstance())
            {
                connect(mechSig, &MechCommon::mMechGlobalSignals::browsertreeSelectedChanged,
                        this, [](const QList<mItemKey>&, bool) {
                            sanitizeActiveGeoInfoPanel();
                        });
                // 后台写工程线程 (mOMxCaeFile::run) 序列化前在主线程预先刷新完整运动文档、装配树多锚点签名与伴生几何引用
                connect(mechSig, &MechCommon::mMechGlobalSignals::requestPrepareWriteFile,
                        this, [this]() {
                            int mid = -1;
                            if (auto* curVm = MechPreData::mViewportModelManager::getInstance()
                                    ? MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel() : nullptr)
                            {
                                if (curVm->getModelData())
                                    mid = curVm->getModelData()->getModelDataID();
                            }
                            if (mid < 0)
                                mid = activeTreeModelId();
                            ModelData::mModelData* md = lookupModelById(mid);
                            auto* rec = MotionModelStore::instance().findRecord(mid);
                            // 只导入 STEP 就保存的工程也要在主线程记录各叶件边界和装配路径。
                            if (md && rec && !rec->hasAnyData() && !rec->sourceCadFilePath.isEmpty())
                            {
                                QString issue;
                                if (!prepareAddedAssemblyParts(md,issue)){
                                    MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,issue,true);
                                    return;
                                }
                            }
                            if (md && rec && rec->hasAnyData())
                            {
                                syncRecordToDocument(md, *rec);
                                if (auto* ioMgr = MechIOFile::mIOFileManager::getInstance())
                                {
                                    const QString wPath = ioMgr->getWriteMxcaeFileName().trimmed();
                                    if (!wPath.isEmpty())
                                    {
                                        QString geometryIssue;
                                        if (!prepareAddedAssemblyParts(md,geometryIssue))
                                        {
                                            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,geometryIssue,true);
                                            return;
                                        }
                                        MotionModelStore::prepareCompanionCadReference(
                                            md, *rec,
                                            MotionResultArchive::companionMotionJsonPath(wPath),
                                            /*portableCopyOrExport=*/false);
                                    }
                                }
                            }
                            else if (md && mid >= 0)
                            {
                                captureCadAssemblyTransforms(md, MotionModelStore::instance().record(mid));
                            }
                        }, Qt::BlockingQueuedConnection);
            }
            if (auto* ioMgr = MechIOFile::mIOFileManager::getInstance())
            {
                connect(ioMgr, &MechIOFile::mIOFileManager::writeMxcaeFinishedSig, this, [this]() {
                    int mid = -1;
                    if (auto* curVm = MechPreData::mViewportModelManager::getInstance()
                            ? MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel() : nullptr)
                    {
                        if (curVm->getModelData())
                            mid = curVm->getModelData()->getModelDataID();
                    }
                    if (mid < 0)
                        mid = activeTreeModelId();
                    ModelData::mModelData* md = lookupModelById(mid);
                    auto* rec = MotionModelStore::instance().findRecord(mid);
                    if (!md || !rec || !rec->hasAnyData())
                        return;
                    QString mxcaePath = rec->lastProjectOrJsonPath.trimmed();
                    if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getViewportModel(mid))
                    {
                        if (!mxcaePath.endsWith(QStringLiteral(".mxcae"), Qt::CaseInsensitive)
                            && !vm->getMxcaePath().trimmed().isEmpty())
                        {
                            mxcaePath = vm->getMxcaePath().trimmed();
                        }
                        if (mxcaePath.endsWith(QStringLiteral(".mxcae"), Qt::CaseInsensitive)
                            && vm->getMxcaePath().trimmed() != mxcaePath)
                        {
                            vm->setMxcaePath(mxcaePath);
                        }
                    }
                    if (!mxcaePath.endsWith(QStringLiteral(".mxcae"), Qt::CaseInsensitive))
                        return;
                    rec->lastProjectOrJsonPath = mxcaePath;
                    // 在主线程刷新完整的装配树多锚点几何指纹并同步伴生 *.motion.json 与 *.mxmres
                    syncRecordToDocument(md, *rec);
                    const QString companionJson = MotionResultArchive::companionMotionJsonPath(mxcaePath);
                    if (!companionJson.isEmpty())
                    {
                        QString ignoreErr;
                        if (!MotionOcc::writeNativeMotionDocument(companionJson, rec->extDoc, ignoreErr, false))
                        {
                            QSaveFile rawBackup(companionJson);
                            if (rawBackup.open(QIODevice::WriteOnly))
                            {
                                rawBackup.write(QJsonDocument(rec->extDoc.root).toJson(QJsonDocument::Indented));
                                rawBackup.commit();
                            }
                        }
                    }
                    if (MotionResultArchive::hasSolvedResults(*rec))
                    {
                        const QString companionRes = MotionResultArchive::companionResultPath(mxcaePath);
                        if (!companionRes.isEmpty())
                            MotionResultArchive::saveToFile(companionRes, md, *rec);
                    }
                });
            }
            connect(bus,&MotionWorkbenchSignals::extendedDocumentChangedSig,this,[this](int modelID){
                if (activeTreeModelId()==modelID) queueSubtreeRefresh();
            });
            connect(bus, &MotionWorkbenchSignals::selectEntityInTreeRequestedSig, this,
                    [this](const QString& col, int id) {
                        if (!m_lastTreeView || !m_lastTreeModel || id < 0 || QCoreApplication::closingDown())
                            return;
                        const int childType = MxMotionExt::childTreeTypeForCollection(col);
                        if (childType == 0)
                            return;
                        mItemKey k;
                        k._modelID = activeTreeModelId();
                        k._treeType = childType;
                        k._phyID = id;
                        auto* item = m_lastTreeModel->treeItemFromKey(k);
                        if (!item)
                        {
                            if (auto* md = lookupModelById(k._modelID))
                            {
                                m_refreshQueued = false;
                                populateModelTree(m_lastTreeView, m_lastTreeModel, md, k._modelID);
                                item = m_lastTreeModel->treeItemFromKey(k);
                            }
                        }
                        if (!item || !m_lastTreeView->selectionModel())
                            return;
                        const QModelIndex srcIdx = m_lastTreeModel->indexFromItem(item);
                        if (!srcIdx.isValid())
                            return;
                        QModelIndex viewIdx = srcIdx;
                        if (auto* proxy = qobject_cast<MechPreData::mTreeProxyModel*>(m_lastTreeView->model()))
                            viewIdx = proxy->mapFromSource(srcIdx);
                        if (!viewIdx.isValid())
                            return;
                        if (viewIdx.parent().isValid())
                            m_lastTreeView->expand(viewIdx.parent());
                        m_lastTreeView->scrollTo(viewIdx, QAbstractItemView::PositionAtCenter);
                        {
                            auto* sm = m_lastTreeView->selectionModel();
                            const QSignalBlocker blocker(sm);
                            sm->setCurrentIndex(viewIdx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
                        }
                        if (m_lastTreeView->viewport())
                            m_lastTreeView->viewport()->update();
                    });
        }

        int selectedCableId() const
        {
            const int modelId = activeTreeModelId();
            int id = -1;
            if (m_lastTreeView && m_lastTreeView->selectionModel()) {
                const auto rows = m_lastTreeView->selectionModel()->selectedRows();
                if (rows.size() == 1 && rows.first().data(MechPreData::Roles::ModelRole).toInt() == modelId &&
                    rows.first().data(MechPreData::Roles::TypeRole).toInt() == ExtTree_FlexibleCableChild)
                    id = rows.first().data(MechPreData::Roles::PhyidRole).toInt();
            }
            return id;
        }

        void routeCable(QToolButton* source, const QString& command)
        {
            const int modelId = activeTreeModelId();
            auto* host = MechCommon::panelHostRef();
            if (!host)
                return;
            const auto& doc = MotionModelStore::instance().ensure(modelId).extDoc;
            const QString collection = QStringLiteral("flexibleCables");
            int id = selectedCableId();
            auto* editor = qobject_cast<MotionExtendedEntityPanel*>(host->mainWidget());
            if (id < 0 && editor && editor->currentCollection() == collection)
                id = editor->currentEntityId();
            if (id >= 0 && doc.entity(collection, id).isEmpty())
                id = -1;

            chooseRouteCable(source, doc.collection(collection), id, [this, modelId, collection, command](int target) {
                auto* dock = MechCommon::panelHostRef();
                if (!dock || activeTreeModelId() != modelId)
                    return;
                // 菜单打开期间模型可能已更新，避免用失效 ID 关闭当前编辑器。
                const auto* record = MotionModelStore::instance().findRecord(modelId);
                if (target >= 0 && (!record || record->extDoc.entity(collection, target).isEmpty()))
                    return;
                auto* panel = qobject_cast<MotionExtendedEntityPanel*>(dock->mainWidget());
                auto* hub = MotionPanelHub::instance();
                if (target < 0)
                    hub->openNewExtendedEntity(collection);
                else if (!panel || panel->currentCollection() != collection || panel->currentEntityId() != target)
                    hub->openEditExtendedEntity(collection, target);
                else
                    dock->activatePanelDock();
                panel = qobject_cast<MotionExtendedEntityPanel*>(dock->mainWidget());
                if (panel && panel->currentCollection() == collection &&
                    (target < 0 || panel->currentEntityId() == target))
                    MotionCableRibbon::activate(panel, command);
            });
        }

        // 主窗口创建完成后立即接管已提前构造的初始模型树（弥补扩展加载晚于 mMechMainWindow 构造的时序）
        void attachToMainWindowTree(QMainWindow* mainWindow)
        {
            if (!mainWindow)
                return;
            QTreeView* foundTree = nullptr;
            for (auto* tv : mainWindow->findChildren<QTreeView*>())
            {
                if (tv && tv->property("mechPreTreeView").toBool())
                {
                    foundTree = tv;
                    break;
                }
            }
            if (!foundTree)
                return;

            auto* proxy = qobject_cast<MechPreData::mTreeProxyModel*>(foundTree->model());
            auto* treeModel = proxy ? qobject_cast<MechPreData::mTreeModel*>(proxy->sourceModel())
                                    : qobject_cast<MechPreData::mTreeModel*>(foundTree->model());
            if (!treeModel)
                return;

            m_lastTreeView = foundTree;
            m_lastTreeModel = treeModel;
            installModelHooks(foundTree, treeModel, proxy);

            const int topRows = treeModel->rowCount(QModelIndex());
            for (int r = 0; r < topRows; ++r)
            {
                const QModelIndex rootIdx = treeModel->index(r, 0, QModelIndex());
                if (!rootIdx.isValid() || rootIdx.data(MechPreData::Roles::TypeRole).toInt() != MxFunctions::ModelRootItem)
                    continue;
                const int modelID = rootIdx.data(MechPreData::Roles::ModelRole).toInt();
                m_lastModelId = modelID;
                ModelData::mModelData* md = lookupModelById(modelID);
                if (md)
                    populateModelTree(foundTree, treeModel, md, modelID);
                else
                    enforceSingleRootMotionTree(foundTree, treeModel, modelID);
            }
        }

        bool isCustomTreeType(int treeType) const override
        {
            return (treeType >= MxFunctions::Motion_RootItem && treeType <= MxFunctions::Motion_ControllerChildItem)
                || (treeType >= 20000 && treeType < 21000);
        }

        void customizeModelGroupItems(int modelID, QVector<MechPreData::mTreeItem*>& groups) override
        {
            // 紧随“部件”（ModelParentItem）之后直接挂载常驻多体一级分组，无需多一层子文件夹
            int insertPos = 0;
            for (int i = 0; i < groups.size(); ++i)
            {
                if (groups[i])
                {
                    insertPos = 1; // groups[0] 恒为 ModelParentItem("部件")
                    break;
                }
            }

            for (const auto& sp : motionGroupSpecs())
            {
                if (!sp.alwaysShow)
                    continue;
                groups.insert(insertPos++, makeItem(modelID, sp.parentType, QString::fromUtf8(sp.title), 0, iconResPath(sp.iconRel)));
            }
            groups.insert(insertPos++, makeItem(modelID, MxFunctions::Motion_ScenarioParentItem,
                                                QStringLiteral("求解方案"), 0, iconResPath("BrowserTree/motion_solveParentItem.png")));

            m_lastModelId = modelID;
            QTimer::singleShot(0, this, [this, modelID] {
                if (!m_lastTreeModel || QCoreApplication::closingDown())
                    return;
                enforceSingleRootMotionTree(m_lastTreeView, m_lastTreeModel, modelID);
            });
        }

        void populateModelTree(QTreeView* treeView,
                               MechPreData::mTreeModel* treeModel,
                               ModelData::mModelData* modelData,
                               int modelID) override
        {
            if (treeView)
                m_lastTreeView = treeView;
            if (treeModel)
                m_lastTreeModel = treeModel;
            m_lastModelId = modelID;
            if (!m_lastTreeModel || !modelData)
                return;

            auto* proxy = m_lastTreeView ? qobject_cast<MechPreData::mTreeProxyModel*>(m_lastTreeView->model()) : nullptr;
            installModelHooks(m_lastTreeView, m_lastTreeModel, proxy);

            if (auto* geoMgr = modelData->getGeoManager())
            {
                if (!geoMgr->property("mxMotionCadPathHooked").toBool())
                {
                    geoMgr->setProperty("mxMotionCadPathHooked", true);
                    connect(geoMgr, &MGeoManager::GeoManager::geoImportFinished,
                            this, [this,modelID](bool success, const QString& displayName, const std::set<int>&) {
                                if (!success)return;
                                recordImportedCadPathForModel(modelID, displayName);
                                if(activeTreeModelId()==modelID && !MotionPanelHub::instance()->isImportingMotionJson())
                                    queueSubtreeRefresh();
                            });
                }
            }

            mItemKey modelRootKey;
            modelRootKey._modelID = modelID;
            modelRootKey._treeType = MxFunctions::ModelRootItem;
            modelRootKey._phyID = 0;
            MechPreData::mTreeItem* modelRoot = m_lastTreeModel->treeItemFromKey(modelRootKey);
            if (!modelRoot)
                return;

            if (auto* rec = MotionModelStore::instance().findRecord(modelID))
            {
                if (rec->pendingCompanionMount)
                {
                    rec->pendingCompanionMount = false;
                    QVector<int> loadedScenarioIds;
                    if (MotionModelStore::instance().mountCompanionResultsAndRebind(modelID, rec->lastProjectOrJsonPath, &loadedScenarioIds)
                        && !loadedScenarioIds.isEmpty())
                    {
                        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                            0, QStringLiteral("已自动挂载同名运动结果库 %1（共 %2 个求解方案结果就绪）。")
                                   .arg(QFileInfo(MotionResultArchive::companionResultPath(rec->lastProjectOrJsonPath)).fileName())
                                   .arg(loadedScenarioIds.size()), false);
                    }
                    // 同步修正模型树“部件”分组中因编号重排产生的旧部件名或空壳残留节点
                    if (auto* partGroup = m_lastTreeModel->getParentItem(MxFunctions::ModelParentItem))
                    {
                        const QModelIndex partParentIdx = m_lastTreeModel->indexFromItem(partGroup);
                        const std::vector<int> livePartIds = modelData->getAllPhyID(MxFunctions::Physical_Part);
                        bool needRebuildPartTree = (m_lastTreeModel->rowCount(partParentIdx) != static_cast<int>(livePartIds.size()));
                        if (!needRebuildPartTree)
                        {
                            for (int row = 0; row < static_cast<int>(livePartIds.size()); ++row)
                            {
                                const QModelIndex cIdx = m_lastTreeModel->index(row, 0, partParentIdx);
                                const int rowPhyId = cIdx.data(MechPreData::Roles::PhyidRole).toInt();
                                const QString rowText = cIdx.data(Qt::DisplayRole).toString().trimmed();
                                const QString expName = modelData->getNameByPhyID(MxFunctions::Physical_Part, livePartIds[static_cast<size_t>(row)]).trimmed();
                                if (rowPhyId != livePartIds[static_cast<size_t>(row)] || (!expName.isEmpty() && rowText != expName))
                                {
                                    needRebuildPartTree = true;
                                    break;
                                }
                            }
                        }
                        if (needRebuildPartTree)
                        {
                            m_lastTreeModel->removeTreeChildrenItem(partGroup);
                            QVector<MechPreData::mTreeItem*> newPartItems;
                            newPartItems.reserve(static_cast<int>(livePartIds.size()));
                            for (int pid : livePartIds)
                            {
                                const QString pname = modelData->getNameByPhyID(MxFunctions::Physical_Part, pid).trimmed();
                                newPartItems.push_back(new MechPreData::mTreeItem(
                                    modelID, MxFunctions::ModelChildItem,
                                    pname.isEmpty() ? QStringLiteral("Part_%1").arg(pid) : pname, pid));
                            }
                            if (!newPartItems.isEmpty())
                                m_lastTreeModel->appendChildren(partGroup, std::move(newPartItems));
                        }
                    }
                    // 待 slot_readMxCaeFinished 后续 updateAllModelOperate 完成后，再执行一次装配位姿与包围盒复核对账
                    QTimer::singleShot(0, this, [this, modelID]() {
                        ModelData::mModelData* md = lookupModelById(modelID);
                        auto* r = MotionModelStore::instance().findRecord(modelID);
                        if (!md || !r)
                            return;
                        bool partTableChanged = false;
                        const bool poseFixed = restoreCadAssemblyTransforms(md, *r, &partTableChanged);
                        const bool rebound = reconcileAssemblyPartBindings(md, *r);
                        if (poseFixed || partTableChanged)
                        {
                            if (auto* vmm = MechPreData::mViewportModelManager::getInstance())
                            {
                                if (auto* vm = vmm->getViewportModel(modelID))
                                    vm->updateAllModelOperate();
                            }
                        }
                        if (poseFixed || partTableChanged || rebound)
                            queueSubtreeRefresh();
                    });
                }
            }

            buildMotionSubtree(m_lastTreeView, m_lastTreeModel, modelData, modelID, modelRoot);
            enforceSingleRootMotionTree(m_lastTreeView, m_lastTreeModel, modelID);
        }

        bool handleRename(MechPreData::mTreeModel* /*treeModel*/,
                          MechPreData::mTreeItem* /*item*/,
                          int modelID,
                          int treeType,
                          int phyID,
                          const QString& oldName,
                          QString& inOutNewName) override
        {
            const QString trimmed = inOutNewName.trimmed();
            if (treeType==ExtTree_MateChild || treeType==ExtTree_RoadChild || treeType==ExtTree_TireChild ||
                treeType==ExtTree_RefGeomChild || treeType==ExtTree_DatumChild || treeType==ExtTree_ActionChild ||
                treeType==ExtTree_AircraftStrutChild) {
                inOutNewName=trimmed;
                return renameSupplement(lookupModelById(modelID),treeType,phyID,trimmed);
            }
            if (trimmed.isEmpty() || phyID < 0 || collectionForChildTreeType(treeType).isEmpty())
                return false;
            if (trimmed == oldName.trimmed())
            {
                inOutNewName = trimmed;
                return true;
            }
            ModelData::mModelData* md = lookupModelById(modelID);
            if (!md)
                return false;

            auto& rec = MotionModelStore::instance().ensure(modelID);
            syncRecordToDocument(md, rec);
            const QString actualCol = resolveActualEntityCollection(rec.extDoc, treeType, phyID);
            const auto phyType = physicalTypeForTreeType(treeType);
            if (phyType != MxFunctions::Physical_Error)
            {
                if (rec.isExistMotionName(phyType, trimmed) && rec.getMotionIDByName(phyType, trimmed) != phyID)
                {
                    MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                        1, QStringLiteral("名称 %1 已存在，请使用其他名称").arg(trimmed), true);
                    return false;
                }
            }
            else if (!actualCol.isEmpty())
            {
                for (const auto& v : rec.extDoc.collection(actualCol))
                {
                    const QJsonObject r = v.toObject();
                    if (r.value("id").toInt(-1) != phyID && r.value("name").toString().trimmed() == trimmed)
                    {
                        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                            1, QStringLiteral("名称 %1 已存在，请使用其他名称").arg(trimmed), true);
                        return false;
                    }
                }
            }
            inOutNewName = trimmed;

            bool renamed = false;
            switch (treeType)
            {
            case MxFunctions::Motion_MovingBodyChildItem:
                if (auto* d = rec.bodies.getData(phyID)) { d->setName(trimmed); renamed = true; }
                break;
            case MxFunctions::Motion_AutoFlexChildItem:
                if (auto* d = rec.autoFlexes.getData(phyID)) { d->setName(trimmed); renamed = true; }
                break;
            case MxFunctions::Motion_ConnectorChildItem:
                if (auto* d = rec.joints.getData(phyID)) { d->setName(trimmed, true); renamed = true; }
                break;
            case MxFunctions::Motion_CouplingChildItem:
                if (auto* d = rec.couplings.getData(phyID)) { d->setName(trimmed); renamed = true; }
                break;
            case MxFunctions::Motion_DriveChildItem:
                if (auto* d = rec.drives.getData(phyID)) { d->setName(trimmed); renamed = true; }
                break;
            case MxFunctions::Motion_SpringChildItem:
                if (auto* d = rec.springs.getData(phyID)) { d->setName(trimmed); renamed = true; }
                break;
            case MxFunctions::Motion_LiYuanChildItem:
                if (auto* d = rec.forceElements.getData(phyID)) { d->setName(trimmed, true); renamed = true; }
                break;
            case MxFunctions::Motion_ContactChildItem:
                if (auto* d = rec.contacts.getData(phyID)) { d->setName(trimmed); renamed = true; }
                break;
            case MxFunctions::Motion_MarkerChildItem:
                if (auto* d = rec.markers.getData(phyID)) { d->setName(trimmed); renamed = true; }
                break;
            case MxFunctions::Motion_SensorChildItem:
                if (auto* d = rec.sensors.getData(phyID)) { d->setName(trimmed, true); renamed = true; }
                break;
            case MxFunctions::Motion_ControllerChildItem:
                if (auto* d = rec.controllers.getData(phyID)) { d->setName(trimmed); renamed = true; }
                break;
            case ExtTree_ElectroImportChild:
                if (auto* d = rec.electroImports.getData(phyID)) { d->setName(trimmed); renamed = true; }
                break;
            case ExtTree_ElectroExportChild:
                if (auto* d = rec.electroExports.getData(phyID)) { d->setName(trimmed); renamed = true; }
                break;
            case MxFunctions::Motion_ControlInputChildItem:
                if (auto* d = rec.controlInputs.getData(phyID)) { d->setName(trimmed); renamed = true; }
                break;
            case MxFunctions::Motion_ScenarioChildItem:
                if (auto* d = rec.scenarios.getData(phyID)) { d->setName(trimmed); renamed = true; }
                break;
            default:
            {
                if (!actualCol.isEmpty())
                {
                    QJsonObject row = rec.extDoc.entity(actualCol, phyID);
                    if (!row.isEmpty())
                    {
                        row.insert("name", trimmed);
                        upsertExtendedEntity(md, rec, actualCol, row);
                        renamed = true;
                    }
                }
                break;
            }
            }

            if (renamed)
            {
                syncRecordToDocument(md, rec);
                MotionPanelHub::instance()->refreshMultiphysicsSchematic();
                if (!actualCol.isEmpty())
                {
                    QTimer::singleShot(0, this, [this, treeType, phyID, actualCol] {
                        if (QCoreApplication::closingDown() || !m_lastTreeView || !m_lastTreeView->selectionModel())
                            return;
                        auto* host = MechCommon::panelHostRef();
                        if (!host || !host->mainWidget() || !host->mainWidget()->isVisible())
                            return;
                        const QModelIndexList sel = m_lastTreeView->selectionModel()->selectedRows();
                        if (sel.size() != 1)
                            return;
                        auto* proxy = qobject_cast<MechPreData::mTreeProxyModel*>(m_lastTreeView->model());
                        const QModelIndex src = proxy ? proxy->mapToSource(sel[0]) : sel[0];
                        if (src.isValid()
                            && src.data(MechPreData::Roles::TypeRole).toInt() == treeType
                            && src.data(MechPreData::Roles::PhyidRole).toInt() == phyID)
                        {
                            MotionPanelHub::instance()->openEntityByCollection(actualCol, phyID);
                        }
                    });
                }
            }
            return renamed;
        }

        bool handleSingleClick(QTreeView* /*treeView*/,
                               MechPreData::mTreeModel* /*treeModel*/,
                               int modelID,
                               int treeType,
                               int phyID,
                               QString& outRibbonTabName) override
        {
            auto* hub = MotionPanelHub::instance();
            auto* vmm = MechPreData::mViewportModelManager::getInstance();
            auto* vm = vmm->getCurrentViewportModel();
            if (isCustomTreeType(treeType) && modelID > 0)
            {
                if (!vm || !vm->getModelData() || vm->getModelData()->getModelDataID() != modelID)
                {
                    if (vmm->getViewportModel(modelID))
                    {
                        vmm->setCurrentViewportModel(modelID);
                        vmm->activatePreViewport();
                        vm = vmm->getCurrentViewportModel();
                    }
                }
                m_lastModelId = modelID;
            }
            auto* rendWidget = vm ? vm->getPreRenderWidget() : nullptr;
            auto* symbolController = rendWidget ? rendWidget->GetSymbolController() : nullptr;
            const int resolvedModelID = (modelID >= 0) ? modelID : (vm && vm->getModelData() ? vm->getModelData()->getModelDataID() : 0);

            switch (treeType)
            {
            case MxFunctions::Motion_RootItem:
                outRibbonTabName = QStringLiteral("体定义");
                return true;
            case MxFunctions::Motion_MovingBodyParentItem:
                outRibbonTabName = QStringLiteral("体定义");
                return true;
            case MxFunctions::Motion_MovingBodyChildItem:
                outRibbonTabName = QStringLiteral("体定义");
                hub->openEditBody(phyID);
                return true;
            case MxFunctions::Motion_AutoFlexParentItem:
                outRibbonTabName = QStringLiteral("柔性体");
                return true;
            case MxFunctions::Motion_AutoFlexChildItem:
                outRibbonTabName = QStringLiteral("柔性体");
                hub->openEditAutoFlex(phyID);
                return true;
            case ExtTree_MnfFlexChild:
                outRibbonTabName = QStringLiteral("柔性体");
                hub->openEditExtendedEntity(QStringLiteral("importedMnfBodies"), phyID);
                return true;
            case MxFunctions::Motion_MarkerParentItem:
                outRibbonTabName = QStringLiteral("体定义");
                return true;
            case MxFunctions::Motion_MarkerChildItem:
                outRibbonTabName = QStringLiteral("体定义");
                hub->openEditMarker(phyID);
                return true;
            case MxFunctions::Motion_ConnectorParentItem:
            {
                // 对齐原版 mTreeView：点击“运动副”父节点时为全部运动副补建符号（未进过面板的也能渲染），
                // 已存在的保持原样，显隐由末尾 setSymbolShow -> collectVisibleSymbols 统一控制
                if (symbolController && rendWidget)
                {
                    auto& rec = MotionModelStore::instance().ensure(resolvedModelID);
                    for (int id : rec.joints.getAllIDs())
                    {
                        MechMainWindow::mMotionJointSymbolHelper::ensureJointSymbolByData(
                            symbolController, rec.joints.getData(id), rendWidget);
                    }
                }
                outRibbonTabName = QStringLiteral("运动副与约束");
                return true;
            }
            case MxFunctions::Motion_CouplingParentItem:
            {
                // 耦合副父节点：为两侧运动副补建符号，并补建耦合副自身符号
                if (symbolController && rendWidget)
                {
                    auto& rec = MotionModelStore::instance().ensure(resolvedModelID);
                    for (int id : rec.couplings.getAllIDs())
                    {
                        auto* coupling = rec.couplings.getData(id);
                        if (!coupling)
                            continue;
                        const int firstId = MechMainWindow::mMotionRefMap::get(
                            MxFunctions::Physical_MotionCoupling, id, MxFunctions::Physical_MotionJoint, MxFunctions::MapRelation_MotionFirstJoint);
                        const int secondId = MechMainWindow::mMotionRefMap::get(
                            MxFunctions::Physical_MotionCoupling, id, MxFunctions::Physical_MotionJoint, MxFunctions::MapRelation_MotionSecondJoint);
                        MechMainWindow::mMotionJointSymbolHelper::ensureJointSymbolByData(
                            symbolController, rec.joints.getData(firstId), rendWidget);
                        MechMainWindow::mMotionJointSymbolHelper::ensureJointSymbolByData(
                            symbolController, rec.joints.getData(secondId), rendWidget);

                        if (firstId >= 0 && secondId >= 0
                            && !symbolController->isExistSymbol(QStringLiteral("motionCoupling_%1").arg(id)))
                        {
                            auto* firstJoint = dynamic_cast<MechMotionData::mMotionJointBasic*>(rec.joints.getData(firstId));
                            auto* secondJoint = dynamic_cast<MechMotionData::mMotionJointBasic*>(rec.joints.getData(secondId));
                            if (firstJoint && secondJoint)
                            {
                                double ratio = 1.0;
                                if (coupling->getType() == MxFunctions::CouplingType::Gear)
                                {
                                    if (auto* gear = dynamic_cast<MechMotionData::mMotionCouplingGear*>(coupling))
                                        ratio = gear->getGearRatio();
                                }
                                else if (coupling->getType() == MxFunctions::CouplingType::GearRack)
                                {
                                    if (auto* gearRack = dynamic_cast<MechMotionData::mMotionCouplingGearRack*>(coupling))
                                        ratio = gearRack->getRadius();
                                }
                                MechMainWindow::mMotionJointSymbolHelper::createOrUpdateCouplingSymbol(
                                    symbolController, id, coupling->getType(),
                                    firstJoint->getOrigin(), firstJoint->getAxis(),
                                    secondJoint->getOrigin(), secondJoint->getAxis(),
                                    ratio, rendWidget);
                            }
                        }
                    }
                }
                outRibbonTabName = QStringLiteral("运动副与约束");
                return true;
            }
            case MxFunctions::Motion_ConnectorChildItem:
                outRibbonTabName = QStringLiteral("运动副与约束");
                hub->openEditJoint(phyID);
                return true;
            case MxFunctions::Motion_CouplingChildItem:
                outRibbonTabName = QStringLiteral("运动副与约束");
                hub->openEditCoupling(phyID);
                return true;
            case MxFunctions::Motion_DriveParentItem:
            {
                // 驱动父节点：为其目标运动副及驱动正方向箭头补建符号
                if (symbolController && rendWidget)
                {
                    auto& rec = MotionModelStore::instance().ensure(resolvedModelID);
                    for (int id : rec.drives.getAllIDs())
                    {
                        auto* driveData = rec.drives.getData(id);
                        if (!driveData || driveData->getTargetType() != MxFunctions::DriveTargetType::Joint)
                            continue;
                        const int tj = MechMainWindow::mMotionRefMap::get(
                            MxFunctions::Physical_MotionDrive, id, MxFunctions::Physical_MotionJoint);
                        if (tj >= 0)
                        {
                            auto* jData = rec.joints.getData(tj);
                            MechMainWindow::mMotionJointSymbolHelper::ensureJointSymbolByData(
                                symbolController, jData, rendWidget);
                            const QString driveSym = QStringLiteral("motionDrive_%1").arg(id);
                            if (!symbolController->isExistSymbol(driveSym))
                            {
                                const bool isRot = (driveData->getMotionType() == MechMotionData::DriveMotionType::Rotation);
                                if (auto* bj = dynamic_cast<MechMotionData::mMotionJointBasic*>(jData))
                                {
                                    MechMainWindow::mMotionJointSymbolHelper::createOrUpdateDriveSymbol(
                                        symbolController, id, isRot, bj->getOrigin(), bj->getAxis(), rendWidget);
                                }
                                else if (auto* sj = dynamic_cast<MechMotionData::mMotionJointScrew*>(jData))
                                {
                                    MechMainWindow::mMotionJointSymbolHelper::createOrUpdateDriveSymbol(
                                        symbolController, id, isRot, sj->getOrigin(), sj->getAxis(), rendWidget);
                                }
                            }
                        }
                    }
                }
                outRibbonTabName = QStringLiteral("驱动");
                return true;
            }
            case ExtTree_BodyDriveParent:
                outRibbonTabName = QStringLiteral("驱动");
                return true;
            case MxFunctions::Motion_DriveChildItem:
                outRibbonTabName = QStringLiteral("驱动");
                hub->openEditDrive(phyID);
                return true;
            case ExtTree_BodyDriveChild:
                outRibbonTabName = QStringLiteral("驱动");
                hub->openEditExtendedEntity(QStringLiteral("bodyDrives"), phyID);
                return true;
            case MxFunctions::Motion_SpringParentItem:
            {
                // 弹簧父节点：批量补建弹簧符号
                if (symbolController && rendWidget)
                {
                    auto& rec = MotionModelStore::instance().ensure(resolvedModelID);
                    for (int id : rec.springs.getAllIDs())
                    {
                        MechMainWindow::mMotionSpringPanel::ensureSpringSymbolByData(
                            symbolController, rec.springs.getData(id), rendWidget);
                    }
                }
                outRibbonTabName = QStringLiteral("连接与力元");
                return true;
            }
            case MxFunctions::Motion_LiYuanParentItem:
            {
                // 力元父节点：批量补建力元符号
                if (symbolController && rendWidget)
                {
                    auto& rec = MotionModelStore::instance().ensure(resolvedModelID);
                    for (int id : rec.forceElements.getAllIDs())
                    {
                        MechMainWindow::mMotionVectorSymbolHelper::ensureForceElementSymbolByData(
                            symbolController, rec.forceElements.getData(id), rendWidget);
                    }
                }
                outRibbonTabName = QStringLiteral("连接与力元");
                return true;
            }
            case MxFunctions::Motion_ContactParentItem:
                outRibbonTabName = QStringLiteral("连接与力元");
                return true;
            case MxFunctions::Motion_SpringChildItem:
                outRibbonTabName = QStringLiteral("连接与力元");
                hub->openEditSpring(phyID);
                return true;
            case MxFunctions::Motion_LiYuanChildItem:
                outRibbonTabName = QStringLiteral("连接与力元");
                hub->openEditVectorForce(phyID);
                return true;
            case ExtTree_SoftStopChild:
                outRibbonTabName = QStringLiteral("连接与力元");
                hub->openEditExtendedEntity(QStringLiteral("softStops"), phyID);
                return true;
            case ExtTree_FlexibleCableParent:
            case ExtTree_PulleyCableParent:
                outRibbonTabName = QStringLiteral("线缆");
                return true;
            case ExtTree_AircraftStrutChild:
                outRibbonTabName = QStringLiteral("航空");
                return true;
            case ExtTree_TensionCableChild:
                outRibbonTabName = QStringLiteral("线缆");
                hub->openEditExtendedEntity(QStringLiteral("tensionCables"), phyID);
                return true;
            case ExtTree_FlexibleCableChild:
                outRibbonTabName = QStringLiteral("线缆");
                hub->openEditExtendedEntity(QStringLiteral("flexibleCables"), phyID);
                return true;
            case ExtTree_PulleyCableChild:
                outRibbonTabName = QStringLiteral("线缆");
                hub->openEditExtendedEntity(QStringLiteral("pulleyCables"), phyID);
                return true;
            case MxFunctions::Motion_ContactChildItem:
                outRibbonTabName = QStringLiteral("连接与力元");
                hub->openEditContact(phyID);
                return true;
            case MxFunctions::Motion_SensorParentItem:
            case MxFunctions::Motion_ControllerParentItem:
            case MxFunctions::Motion_ControlInputParentItem:
                outRibbonTabName = QStringLiteral("传感与控制");
                return true;
            case MxFunctions::Motion_SensorChildItem:
                outRibbonTabName = QStringLiteral("传感与控制");
                hub->openEditSensor(phyID);
                return true;
            case MxFunctions::Motion_ControllerChildItem:
                outRibbonTabName = QStringLiteral("传感与控制");
                hub->openEditController(phyID);
                return true;
            case MxFunctions::Motion_ControlInputChildItem:
                outRibbonTabName = QStringLiteral("传感与控制");
                hub->openEditControlInput(phyID);
                return true;
            case ExtTree_HydCylinderParent:
            case ExtTree_HydMotorParent:
            case ExtTree_HydNodeParent:
            case ExtTree_HydCompParent:
            case ExtTree_ElecMotorParent:
            case ExtTree_PowerSupplyParent:
            case ExtTree_InverterParent:
            case ExtTree_EhaParent:
            case ExtTree_EmaParent:
            {
                if (symbolController && rendWidget)
                {
                    auto& rec = MotionModelStore::instance().ensure(resolvedModelID);
                    for (int id : rec.joints.getAllIDs())
                        MechMainWindow::mMotionJointSymbolHelper::ensureJointSymbolByData(
                            symbolController, rec.joints.getData(id), rendWidget);
                }
                outRibbonTabName = QStringLiteral("机电液");
                return true;
            }
            case ExtTree_HydCylinderChild:
            case ExtTree_HydMotorChild:
            case ExtTree_HydNodeChild:
            case ExtTree_HydCompChild:
            case ExtTree_ElecMotorChild:
            case ExtTree_PowerSupplyChild:
            case ExtTree_InverterChild:
            case ExtTree_EhaChild:
            case ExtTree_EmaChild:
            {
                if (symbolController && rendWidget)
                {
                    auto& rec = MotionModelStore::instance().ensure(resolvedModelID);
                    for (int id : rec.joints.getAllIDs())
                        MechMainWindow::mMotionJointSymbolHelper::ensureJointSymbolByData(
                            symbolController, rec.joints.getData(id), rendWidget);
                }
                outRibbonTabName = QStringLiteral("机电液");
                const QString col = collectionForChildTreeType(treeType);
                hub->openEditExtendedEntity(col, phyID);
                return true;
            }
            case ExtTree_ElectroImportParent:
                outRibbonTabName = QStringLiteral("机电液");
                return true;
            case ExtTree_ElectroImportChild:
                outRibbonTabName = QStringLiteral("机电液");
                hub->openElectroImport(phyID);
                return true;
            case ExtTree_ElectroExportChild:
                outRibbonTabName = QStringLiteral("机电液");
                hub->openElectroExport(phyID);
                return true;
            case MxFunctions::Motion_ScenarioParentItem:
            {
                if (symbolController && rendWidget)
                {
                    auto& rec = MotionModelStore::instance().ensure(resolvedModelID);
                    for (int id : rec.scenarios.getAllIDs())
                    {
                        if (auto* sc = rec.scenarios.getData(id))
                        {
                            if (!symbolController->isExistSymbol(QStringLiteral("motionGravity_%1").arg(id)))
                            {
                                MechMainWindow::mMotionJointSymbolHelper::createOrUpdateGravitySymbol(
                                    symbolController, id, sc->getGravity(), rendWidget);
                            }
                        }
                    }
                }
                outRibbonTabName = QStringLiteral("求解");
                return true;
            }
            case MxFunctions::Motion_ScenarioChildItem:
                outRibbonTabName = QStringLiteral("求解");
                hub->openEditScenario(phyID);
                return true;
            case MxFunctions::Motion_AnimationChildItem:
                outRibbonTabName = QStringLiteral("运动结果");
                hub->openAnimation(phyID);
                return true;
            case MxFunctions::Motion_CurveChildItem:
                outRibbonTabName = QStringLiteral("运动结果");
                hub->openCurvePanel(phyID);
                return true;
            case MxFunctions::Motion_LoadExportChildItem:
                outRibbonTabName = QStringLiteral("运动结果");
                hub->openLoadExportPanel(phyID);
                return true;
            case ExtTree_ActionChild:
                outRibbonTabName=QStringLiteral("驱动");return true;
            case ExtTree_DatumParent:
            case ExtTree_DatumChild:
            case ExtTree_AssemblyParent:
            case ExtTree_AssemblyGroup:
            case ExtTree_AssemblyPart:
            case ExtTree_MateParent:
            case ExtTree_MateChild:
            case ExtTree_MateMoving:
            case ExtTree_MateReference:
            case ExtTree_MateThird:
                outRibbonTabName = QStringLiteral("装配");
                return true;
            case ExtTree_RoadParent:
            case ExtTree_RoadChild:
            case ExtTree_TireParent:
            case ExtTree_TireChild:
                outRibbonTabName = QStringLiteral("车辆");
                return true;
            case ExtTree_RefGeomParent:
            case ExtTree_RefGeomChild:
                outRibbonTabName = QStringLiteral("运动结果");
                return true;
            case ExtTree_NativeExportChild:
                outRibbonTabName = QStringLiteral("运动结果");
                hub->openNativeLoadExportPanel(phyID);
                return true;
            default:
                break;
            }
            return isCustomTreeType(treeType);
        }

        bool handleDoubleClick(QTreeView* treeView,
                               MechPreData::mTreeModel* /*treeModel*/,
                               int modelID,
                               int treeType,
                               int phyID) override
        {
            if(treeType==ExtTree_AircraftStrutChild){
                if(treeView && activeTreeModelId()==modelID)
                    openAdvanced(QString("aircraft:mount:%1").arg(phyID),treeView->window());
                return true;
            }
            if(treeType==ExtTree_AssemblyPart){
                if(activeTreeModelId()==modelID)Trial::placePartsFromTree({phyID},true);
                return true;
            }
            if(treeType==ExtTree_MateMoving || treeType==ExtTree_MateReference || treeType==ExtTree_MateThird){
                openAdvanced(QString("assembly:%1").arg(phyID),treeView->window());
                return true;
            }
            if(treeType==ExtTree_DatumParent || treeType==ExtTree_DatumChild) {
                openAdvanced(treeType==ExtTree_DatumChild?QString("datum:%1").arg(phyID):QStringLiteral("datum"),treeView->window());
                return true;
            }
            if (treeType==ExtTree_ActionChild) {
                const auto owner=actionOwner(measurementDocument(),phyID);
                if(owner.first>=0){
                    auto* hub=MotionPanelHub::instance();
                    hub->setProperty("mxRequestedAction",owner.second);
                    hub->openActionSequence(owner.first);
                }
                return true;
            }
            if (treeType >= ExtTree_MateParent && treeType <= ExtTree_TireChild)
            {
                const QString op = treeType <= ExtTree_MateChild ? "assembly" : treeType <= ExtTree_RoadChild ? "road" : "tire";
                const bool child = treeType == ExtTree_MateChild || treeType == ExtTree_RoadChild || treeType == ExtTree_TireChild;
                openAdvanced(child ? op + ":" + QString::number(phyID) : op, treeView->window());
                return true;
            }
            if (treeType == ExtTree_RefGeomParent || treeType == ExtTree_RefGeomChild)
            {
                openAdvanced(QString("referenceGeometry:%1").arg(treeType == ExtTree_RefGeomChild ? phyID - 1 : -1),treeView->window());
                return true;
            }
            if (treeType == ExtTree_MnfFlexChild)
            {
                MotionPanelHub::instance()->importMnf(QString(), phyID);
                return true;
            }
            if (treeType == MxFunctions::Motion_AutoFlexChildItem)
            {
                inspectAutoFlexModesInteractive(treeView, phyID);
                return true;
            }
            if (treeType >= ExtTree_HydCylinderParent && treeType <= ExtTree_EmaChild)
            {
                const QString col = collectionForChildTreeType(treeType);
                MotionPanelHub::instance()->showMultiphysicsSchematic(false);
                if (!col.isEmpty() && phyID >= 0)
                    MotionPanelHub::instance()->syncSchematicSelection(col, phyID, true);
                return true;
            }
            return false;
        }

        bool buildContextMenu(QTreeView* treeView,
                              MechPreData::mTreeModel* /*treeModel*/,
                              QMenu* menu,
                              int modelID,
                              int treeType,
                              const std::vector<int>& phyIDs) override
        {
            if (!menu || !isCustomTreeType(treeType))
                return false;

            if (modelID > 0)
            {
                auto* vmm = MechPreData::mViewportModelManager::getInstance();
                auto* curVm = vmm->getCurrentViewportModel();
                if (!curVm || !curVm->getModelData() || curVm->getModelData()->getModelDataID() != modelID)
                {
                    if (vmm->getViewportModel(modelID))
                    {
                        vmm->setCurrentViewportModel(modelID);
                        vmm->activatePreViewport();
                    }
                }
                m_lastModelId = modelID;
            }
            const int resolvedModelID = (modelID > 0) ? modelID : activeTreeModelId();

            auto* hub = MotionPanelHub::instance();
            const int phyID = phyIDs.empty() ? -1 : phyIDs.front();

            const auto addAct = [&](const char* iconPath, const QString& text, std::function<void()> fn) {
                return bindMenuAction(menu, iconPath, text, std::move(fn));
            };

            const auto addRename=[&]{
                if(!treeView || phyIDs.size()!=1)return;
                addAct("BrowserTree/chongminmin.png","重命名",[treeView]{
                    auto rows=treeView->selectionModel()->selectedRows();
                    const auto item=rows.isEmpty()?treeView->currentIndex():rows.first();
                    startTreeRename(treeView,item);
                });
            };
            if(treeType==ExtTree_AssemblyParent || treeType==ExtTree_AssemblyGroup || treeType==ExtTree_AssemblyPart){
                const auto& doc=MotionModelStore::instance().ensure(resolvedModelID).extDoc;
                const auto tree=Trial::assemblyStructure(lookupModelById(resolvedModelID),doc);
                QSet<int> selected;
                if(treeType==ExtTree_AssemblyParent){
                    for(auto it=tree.liveToSlot.cbegin();it!=tree.liveToSlot.cend();++it)selected.insert(it.key());
                }else for(int id:phyIDs){
                    if(treeType==ExtTree_AssemblyGroup){
                        for(int live:tree.branches.value(id).leaves)selected.insert(live);
                    }else if(tree.liveToSlot.contains(id))selected.insert(id);
                }
                if(selected.isEmpty())return false;
                std::vector<int> liveIds;
                for(auto i=tree.liveToSlot.cbegin();i!=tree.liveToSlot.cend();++i)
                    if(selected.contains(i.key()))liveIds.push_back(i.key());
                addAct("geometry/旋转_小@3x-2.png","移动与旋转",[liveIds]{Trial::placePartsFromTree(liveIds,true);});
                addAct("geometry/移动_小@3x.png","精确移动",[liveIds]{Trial::placePartsFromTree(liveIds,false);});
                const auto rows=doc.root.value("assemblyOffsets").toArray();
                QVector<int> locked,free;
                for(int live:liveIds){
                    const int id=tree.liveToSlot.value(live);
                    (Trial::fixedInstance(rows,id)?locked:free).append(id);
                }
                if(!free.isEmpty())addAct("Motion/FixedDeputy.png","固定零件",[free,resolvedModelID]{
                    Trial::setAssemblyFixed(resolvedModelID,free,true);
                });
                if(!locked.isEmpty())addAct("Motion/FixedDeputy.png","解除固定",[locked,resolvedModelID]{
                    Trial::setAssemblyFixed(resolvedModelID,locked,false);
                });
                addAct("Connector/duiqi.png","新建配合",[treeView]{openAdvanced("assembly",treeView->window());});
                addAct("Motion/joint_smart_assembly.svg","智能识别配合",[selected,resolvedModelID]{
                    if(activeMeasurementModel()==lookupModelById(resolvedModelID))
                        Trial::startMateRecognition(selected.values().toVector());
                });
                for(auto entry:rows){
                    const auto row=entry.toObject();
                    const auto match=[&](int id){return free.contains(id) || locked.contains(id);};
                    if(!match(row["moving"].toInt()) && !match(row["reference"].toInt()) && !match(row["third"].toInt()))continue;
                    const auto id=row["id"].toInt();
                    addAct("Connector/duiqi.png","编辑 "+row["name"].toString(),[treeView,id]{
                        openAdvanced(QString("assembly:%1").arg(id),treeView->window());
                    });
                }
                return true;
            }
            if(treeType==ExtTree_DatumParent) {
                addAct("Motion/controlInput.png","新建装配基准",[treeView]{openAdvanced("datum",treeView->window());});
                return true;
            }
            if(treeType==ExtTree_MateMoving || treeType==ExtTree_MateReference || treeType==ExtTree_MateThird){
                addAct("Connector/duiqi.png","编辑配合",[treeView,phyID]{
                    openAdvanced(QString("assembly:%1").arg(phyID),treeView->window());
                });
                const auto& doc=MotionModelStore::instance().ensure(resolvedModelID).extDoc;
                const auto rows=doc.root.value("assemblyOffsets").toArray();
                for(const auto& entry:rows){
                    const auto row=entry.toObject();
                    if(row["id"].toInt()!=phyID)continue;
                    const int id=row[treeType==ExtTree_MateMoving?"moving":treeType==ExtTree_MateThird?"third":"reference"].toInt();
                    if(id<=0)break;
                    const auto map=sourcePartMap(lookupModelById(resolvedModelID),doc);
                    const int live=map.key(id,-1);
                    if(live<0)break;
                    const bool locked=Trial::fixedInstance(rows,id);
                    addAct("Motion/FixedDeputy.png",locked?"解除固定":"固定零件",[resolvedModelID,id,locked]{
                        Trial::setAssemblyFixed(resolvedModelID,{id},!locked);
                    });
                    addAct("geometry/移动_小@3x.png","移动与旋转",[live]{Trial::placePartsFromTree({live},true);});
                    break;
                }
                return true;
            }
            if(treeType==ExtTree_RefGeomChild || treeType==ExtTree_DatumChild || treeType==ExtTree_ActionChild ||
               treeType==ExtTree_AircraftStrutChild){
                addAct("BrowserTree/jiemianshuxing.png","编辑",[this,treeView,resolvedModelID,treeType,phyID]{
                    handleDoubleClick(treeView,nullptr,resolvedModelID,treeType,phyID);
                });
                addRename();return true;
            }
            if (treeType >= ExtTree_MateParent && treeType <= ExtTree_TireChild)
            {
                const bool mate = treeType <= ExtTree_MateChild;
                const bool road = !mate && treeType <= ExtTree_RoadChild;
                const QString op = mate ? "assembly" : road ? "road" : "tire";
                const QString name = mate ? "配合" : road ? "道面" : "轮胎";
                const auto icon = mate ? "Connector/duiqi.png" : road ? "Motion/pavement.png" : "Motion/load_tire.svg";
                const bool child = treeType == ExtTree_MateChild || treeType == ExtTree_RoadChild || treeType == ExtTree_TireChild;
                if (child) {
                    addAct(icon, "编辑" + name, [treeView, op, phyID]{openAdvanced(op + ":" + QString::number(phyID),treeView->window());});
                    if (!mate) {
                        const auto& rec=MotionModelStore::instance().ensure(resolvedModelID);
                        const bool shown=Trial::vehicleVisible(rec.extDoc,phyID);
                        addAct(icon,shown?"隐藏":"显示",[resolvedModelID,phyID,shown]{
                            Trial::setVehicleVisible(resolvedModelID,phyID,!shown);
                        });
                        if(!road)addAct(icon,"单轮试验台",[treeView,phyID]{openAdvanced("bench:"+QString::number(phyID),treeView->window());});
                    }
                }
                if(child)addRename();
                addAct(icon,"新建"+name,[treeView,op]{openAdvanced(op,treeView->window());});
                if(mate)addAct("Motion/joint_smart_assembly.svg","配合转运动副",[treeView]{
                    openAdvanced("mateJoints",treeView->window());
                });
                return true;
            }
            if (treeType == MxFunctions::Motion_RootItem)
            {
                populateRootCreationActions(treeView, menu, nullptr, resolvedModelID);
                menu->addSeparator();
                addAct("BrowserTree/shanchu.png", QStringLiteral("清空全部运动数据"), [this, treeView, resolvedModelID] {
                    const auto ans = MechMainWindow::mFramelessMessageBox::warning(
                        treeView, QStringLiteral("警告"),
                        QStringLiteral("将清空当前模型下的全部多体与机电液数据（几何与网格保留）。是否继续？"),
                        QMessageBox::Ok | QMessageBox::Cancel,
                        QMessageBox::Cancel);
                    if (ans == QMessageBox::Ok)
                    {
                        if (auto* host = MechCommon::panelHostRef())
                            host->unEditInfoWindow();
                        if (auto* md = lookupModelById(resolvedModelID))
                        {
                            auto& rec = MotionModelStore::instance().ensure(resolvedModelID);
                            std::set<int> flexPartIds;
                            for (int fid : rec.autoFlexes.getAllIDs())
                            {
                                const int bid = MechMainWindow::mMotionRefMap::get(
                                    MxFunctions::Physical_MotionAutoFlex, fid, MxFunctions::Physical_MotionBody);
                                if (bid >= 0)
                                {
                                    const auto pSet = MechMainWindow::mMotionRefMap::getSet(
                                        MxFunctions::Physical_MotionBody, bid, MxFunctions::Physical_Part);
                                    flexPartIds.insert(pSet.begin(), pSet.end());
                                }
                            }
                            if (!flexPartIds.empty())
                                mMotionFlexBridge::cleanPartsTetraMesh(md, flexPartIds, true);
                        }
                        mMotionFlexBridge::invalidateFlexPreviewCache(resolvedModelID, -1);
                        mMotionFlexBridge::invalidateMnfSurfacePreview(resolvedModelID, -1);
                        MotionModelStore::instance().clearModel(resolvedModelID);
                        queueSubtreeRefresh();
                    }
                });
                return true;
            }

            // 分组父节点右键菜单（与顶部功能区动作与顺序严格一致，非空时附带“清空本组”）
            bool isGroupMenu = true;
            switch (treeType)
            {
            case MxFunctions::Motion_MovingBodyParentItem:
                addAct("Motion/movingBody.png", QStringLiteral("新建运动体…"), [hub] { hub->openNewBody(); });
                addAct("Motion/bodyBatch.png", QStringLiteral("批量定义运动体…"), [hub] { hub->openBodyBatch(); });
                addAct("xuanzequanbu.png", QStringLiteral("一键生成全部运动体"), [hub] { hub->createBodiesOneKey(false); });
                break;
            case MxFunctions::Motion_AutoFlexParentItem:
                addAct("Motion/mnf.png", QStringLiteral("新建自动柔性体…"), [hub] { hub->openNewAutoFlex(); });
                addAct("Motion/mech_electro_import.png", QStringLiteral("导入外部 MNF 柔性体…"), [hub] { hub->importMnf(); });
                menu->addSeparator();
                addAct("BrowserTree/motion_chartChildItem.png", QStringLiteral("模态检查器…"), [treeView] { inspectAutoFlexModesInteractive(treeView, -1); });
                break;
            case MxFunctions::Motion_ConnectorParentItem:
                appendAllJointActions(menu, true);
                break;
            case MxFunctions::Motion_CouplingParentItem:
                appendAllCouplingActions(menu, true);
                break;
            case MxFunctions::Motion_DriveParentItem:
                appendAllDriveActions(menu, true, true);
                break;
            case ExtTree_BodyDriveParent:
                appendAllDriveActions(menu, false, true);
                break;
            case MxFunctions::Motion_SpringParentItem:
                appendAllSpringActions(menu, true);
                break;
            case MxFunctions::Motion_LiYuanParentItem:
                appendAllForceAndConnActions(menu, true, false);
                break;
            case MxFunctions::Motion_ContactParentItem:
                addAct("Motion/contact.png", QStringLiteral("新建接触力…"), [hub] { hub->openNewContact(); });
                addAct("Motion/contact.png", QStringLiteral("批量创建接触…"), [hub] { hub->openBatchContactPanel(); });
                break;
            case MxFunctions::Motion_MarkerParentItem:
                addAct("caotu/dian.png", QStringLiteral("新建标记点…"), [hub] { hub->openNewMarker(); });
                break;
            case MxFunctions::Motion_SensorParentItem:
                appendAllSensorActions(menu, true);
                break;
            case MxFunctions::Motion_ControllerParentItem:
                addAct("Motion/controlCalculation.png", QStringLiteral("新建 PID 控制器…"), [hub] { hub->openNewController(); });
                break;
            case MxFunctions::Motion_ControlInputParentItem:
                addAct("Motion/controlInput.png", QStringLiteral("新建控制输入…"), [hub] { hub->openNewControlInput(); });
                break;
            case MxFunctions::Motion_ScenarioParentItem:
                addAct("BrowserTree/motion_solveParentItem.png", QStringLiteral("新建求解方案…"), [hub] { hub->openNewScenario(); });
                addAct("Motion/solve.png", QStringLiteral("立即求解当前方案"), [treeView] { MotionSolverController::instance()->startSolve(-1, treeView); });
                menu->addSeparator();
                addAct("Motion/joint_fixed.png", QStringLiteral("约束与自由度诊断…"), [treeView] { MotionSolverController::instance()->showDiagnosticsDialog(treeView, -1, QStringLiteral("约束与自由度")); });
                addAct("Motion/mp_circuit_check.svg", QStringLiteral("全模型完整性检查…"), [treeView] { MotionSolverController::instance()->showDiagnosticsDialog(treeView, -1, QString()); });
                break;
            case ExtTree_HydCylinderParent:
                addAct("Motion/mp_hyd_cylinder.svg", QStringLiteral("新建液压缸…"), [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicCylinders")); });
                menu->addSeparator();
                appendMultiphysicsCircuitToolActions(menu, treeView);
                break;
            case ExtTree_HydMotorParent:
                addAct("Motion/mp_hyd_motor.svg", QStringLiteral("新建液压马达…"), [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicMotors")); });
                menu->addSeparator();
                appendMultiphysicsCircuitToolActions(menu, treeView);
                break;
            case ExtTree_HydNodeParent:
                addAct("Motion/mp_hyd_chamber.svg", QStringLiteral("新建液压容腔节点…"), [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicNodes"), QStringLiteral("Chamber")); });
                addAct("Motion/mp_hyd_tank.svg", QStringLiteral("新建油箱节点…"), [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicNodes"), QStringLiteral("Tank")); });
                addAct("Motion/mp_hyd_pressure_source.svg", QStringLiteral("新建压力源节点…"), [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicNodes"), QStringLiteral("PressureSource")); });
                menu->addSeparator();
                appendMultiphysicsCircuitToolActions(menu, treeView);
                break;
            case ExtTree_HydCompParent:
                appendAllHydraulicComponentActions(menu, true);
                menu->addSeparator();
                appendMultiphysicsCircuitToolActions(menu, treeView);
                break;
            case ExtTree_ElecMotorParent:
                addAct("Motion/mp_elec_motor.svg", QStringLiteral("新建伺服电机…"), [hub] { hub->openNewExtendedEntity(QStringLiteral("electricMotors")); });
                menu->addSeparator();
                appendMultiphysicsCircuitToolActions(menu, treeView);
                break;
            case ExtTree_PowerSupplyParent:
                addAct("Motion/mp_power_supply.svg", QStringLiteral("新建直流电源…"), [hub] { hub->openNewExtendedEntity(QStringLiteral("powerSupplies")); });
                menu->addSeparator();
                appendMultiphysicsCircuitToolActions(menu, treeView);
                break;
            case ExtTree_InverterParent:
                addAct("Motion/mp_inverter.svg", QStringLiteral("新建伺服逆变器…"), [hub] { hub->openNewExtendedEntity(QStringLiteral("inverters")); });
                menu->addSeparator();
                appendMultiphysicsCircuitToolActions(menu, treeView);
                break;
            case ExtTree_EhaParent:
                addAct("Motion/mp_eha_actuator.svg", QStringLiteral("新建电液作动器 EHA…"), [hub] { hub->openNewExtendedEntity(QStringLiteral("ehaActuators")); });
                menu->addSeparator();
                appendMultiphysicsCircuitToolActions(menu, treeView);
                break;
            case ExtTree_EmaParent:
                addAct("Motion/mp_ema_actuator.svg", QStringLiteral("新建机电作动器 EMA…"), [hub] { hub->openNewExtendedEntity(QStringLiteral("emaActuators")); });
                menu->addSeparator();
                appendMultiphysicsCircuitToolActions(menu, treeView);
                break;
            case ExtTree_ElectroImportParent:
                addAct("Motion/mech_electro_import.png", QStringLiteral("导入与审查一维模型参数…"), [hub] { hub->openElectroImport(-1); });
                addAct("Motion/mech_electro_export.png", QStringLiteral("新建 Simulink 联合仿真配置…"), [hub] { hub->openElectroExport(-1, true); });
                break;
            default:
                isGroupMenu = false;
                break;
            }
            if (isGroupMenu)
            {
                appendGroupClearAction(treeView, menu, resolvedModelID, treeType);
                return true;
            }

            // 结果子节点快捷操作（动画回放、结果曲线、载荷与工况导出；单击本身已打开对应面板，右键提供快捷导出与重求解）
            if (treeType == MxFunctions::Motion_AnimationChildItem || treeType == MxFunctions::Motion_CurveChildItem
                || treeType == MxFunctions::Motion_LoadExportChildItem || treeType == ExtTree_NativeExportChild)
            {
                if (treeType == MxFunctions::Motion_AnimationChildItem)
                {
                    addAct("post/animation.png", QStringLiteral("导出运动动画…"), [hub, phyID] {
                        hub->exportAnimationInteractive(phyID);
                    });
                    addAct("post/kuaisujieping.png", QStringLiteral("导出当前帧图片…"), [hub, phyID] {
                        hub->openAnimation(phyID);
                        hub->exportViewportImageInteractive();
                    });
                }
                else if (treeType == MxFunctions::Motion_CurveChildItem)
                {
                    addAct("BrowserTree/motion_curveChildItem.png", QStringLiteral("导出曲线图…"), [hub, phyID] {
                        hub->exportCurveImageInteractive(phyID);
                    });
                }
                else if (treeType == MxFunctions::Motion_LoadExportChildItem || treeType == ExtTree_NativeExportChild)
                {
                    addAct("Motion/fea_mxsim.svg", QStringLiteral("导出 MxSim 结构载荷与工况…"), [hub, phyID] {
                        hub->openNativeLoadExportPanel(phyID, QStringLiteral("MxSim"));
                        emit MechCommon::mMechGlobalSignals::getInstance()->switchMenuBarWindow(QStringLiteral("运动结果"));
                    });
                }
                if (phyID >= 0)
                {
                    if (!menu->actions().isEmpty())
                        menu->addSeparator();
                    addAct("Motion/solve.png", QStringLiteral("重新求解所属方案"), [treeView, phyID] {
                        MotionSolverController::instance()->startSolve(phyID, treeView);
                    });
                }
                return !menu->actions().isEmpty();
            }

            // 具体实体子节点右键菜单（专属动作、重命名、复制、删除；单击即进入编辑面板，不再重复提供无用的“编辑”项）
            const QString fallbackCol = collectionForChildTreeType(treeType);
            if (!fallbackCol.isEmpty() && phyID >= 0)
            {
                QString col = fallbackCol;
                if (auto* md = lookupModelById(resolvedModelID))
                {
                    auto& rec = MotionModelStore::instance().ensure(resolvedModelID);
                    syncRecordToDocument(md, rec);
                    col = resolveActualEntityCollection(rec.extDoc, treeType, phyID);
                }

                if (phyIDs.size() > 1)
                {
                    addAct("BrowserTree/shanchu.png",
                           QStringLiteral("删除选中项 (%1)").arg(phyIDs.size()),
                           [this, resolvedModelID, treeType, col, phyIDs] {
                               deleteTreeEntities(resolvedModelID, treeType, col, phyIDs);
                           });
                    return true;
                }

                if (col=="joints" || col=="couplings" || col=="drives") {
                    auto& rec=MotionModelStore::instance().ensure(resolvedModelID);
                    const auto row=rec.extDoc.entity(col,phyID);
                    const bool enabled=row["enabled"].toBool(true);
                    if(!row.isEmpty()) {
                        const QString title=enabled?"禁用该对象":"启用该对象";
                        auto* action=addAct("Motion/joint_fixed.png",title,[=]{
                            auto* model=lookupModelById(resolvedModelID);
                            if(!model)return;
                            auto& live=mxMotionRecord(model);
                            syncRecordToDocument(model,live);
                            auto doc=live.extDoc;
                            auto data=doc.root["motionData"].toObject();
                            auto rows=data[col].toArray();
                            for(int index=0;index<rows.size();++index) {
                                auto obj=rows.at(index).toObject();
                                if(obj["id"].toInt(-1)!=phyID)continue;
                                obj["enabled"]=!enabled;
                                rows[index]=obj;data[col]=rows;doc.root["motionData"]=data;
                                commitTrialEdit(model,doc,title);
                                emit MotionWorkbenchSignals::instance()->selectEntityInTreeRequestedSig(col,phyID);
                                break;
                            }
                        });
                        if(action)action->setObjectName("mxToggleMotionEntity");
                    }
                }
                const auto addSepIfNeeded = [menu] {
                    if (!menu->actions().isEmpty() && !menu->actions().back()->isSeparator())
                        menu->addSeparator();
                };

                if (treeType == MxFunctions::Motion_MovingBodyChildItem)
                {
                    if (auto* md = lookupModelById(resolvedModelID)) {
                        auto& rec = MotionModelStore::instance().ensure(resolvedModelID);
                        syncRecordToDocument(md, rec);
                        auto* bodyObj = rec.bodies.getData(phyID);
                        const bool isFixed = bodyObj && bodyObj->getIsFixed();
                        int activeAf = -1, anyAf = -1, activeMnf = -1, anyMnf = -1;
                        for (int fid : rec.autoFlexes.getAllIDs()) {
                            if (MechMainWindow::mMotionRefMap::get(
                                    MxFunctions::Physical_MotionAutoFlex, fid, MxFunctions::Physical_MotionBody) == phyID) {
                                anyAf = fid;
                                if (auto* af = rec.autoFlexes.getData(fid); af && af->isEnabled())
                                    activeAf = fid;
                            }
                        }
                        for (const auto& v : rec.extDoc.collection(QStringLiteral("importedMnfBodies"))) {
                            const auto row = v.toObject();
                            if (row.value(QStringLiteral("targetBodyId")).toInt(-1) == phyID) {
                                anyMnf = row.value(QStringLiteral("id")).toInt(-1);
                                if (row.value(QStringLiteral("enabled")).toBool(true))
                                    activeMnf = anyMnf;
                            }
                        }
                        if (activeAf >= 0 || activeMnf >= 0) {
                            addSepIfNeeded();
                            addAct("Motion/movingBody.png", QStringLiteral("切换为刚体构件"),
                                   [this, md, resolvedModelID, phyID, activeAf, activeMnf, hub] {
                                auto& r = MotionModelStore::instance().ensure(resolvedModelID);
                                if (activeAf >= 0) {
                                    if (auto* af = r.autoFlexes.getData(activeAf))
                                        af->setEnabled(false);
                                    syncRecordToDocument(md, r);
                                    emit MotionWorkbenchSignals::instance()->createUpdateMotionAutoFlexSig(false, activeAf);
                                } else if (activeMnf >= 0) {
                                    syncRecordToDocument(md, r);
                                    QJsonObject row = r.extDoc.entity(QStringLiteral("importedMnfBodies"), activeMnf);
                                    if (!row.isEmpty()) {
                                        row.insert(QStringLiteral("enabled"), false);
                                        upsertExtendedEntity(md, r, QStringLiteral("importedMnfBodies"), row);
                                        emit MotionWorkbenchSignals::instance()->createUpdateExtendedEntitySig(
                                            QStringLiteral("importedMnfBodies"), activeMnf, false);
                                    }
                                }
                                populateModelTree(m_lastTreeView, m_lastTreeModel, md, resolvedModelID);
                                hub->openEditBody(phyID);
                            });
                        } else if (!isFixed && (anyAf >= 0 || anyMnf >= 0)) {
                            addSepIfNeeded();
                            addAct("Motion/mnf.png", QStringLiteral("切换为柔性体构件"),
                                   [this, md, resolvedModelID, phyID, anyAf, anyMnf, hub] {
                                auto& r = MotionModelStore::instance().ensure(resolvedModelID);
                                if (anyAf >= 0) {
                                    if (auto* af = r.autoFlexes.getData(anyAf))
                                        af->setEnabled(true);
                                    enforceBodyFlexMutualExclusion(md, r, phyID, /*useImportedMnf=*/false, anyAf);
                                    syncRecordToDocument(md, r);
                                    emit MotionWorkbenchSignals::instance()->createUpdateMotionAutoFlexSig(false, anyAf);
                                } else if (anyMnf >= 0) {
                                    syncRecordToDocument(md, r);
                                    QJsonObject row = r.extDoc.entity(QStringLiteral("importedMnfBodies"), anyMnf);
                                    if (!row.isEmpty()) {
                                        row.insert(QStringLiteral("enabled"), true);
                                        upsertExtendedEntity(md, r, QStringLiteral("importedMnfBodies"), row);
                                        enforceBodyFlexMutualExclusion(md, r, phyID, /*useImportedMnf=*/true, anyMnf);
                                        emit MotionWorkbenchSignals::instance()->createUpdateExtendedEntitySig(
                                            QStringLiteral("importedMnfBodies"), anyMnf, false);
                                    }
                                }
                                populateModelTree(m_lastTreeView, m_lastTreeModel, md, resolvedModelID);
                                hub->openEditBody(phyID);
                            });
                        } else if (!isFixed) {
                            addSepIfNeeded();
                            addAct("Motion/mnf.png", QStringLiteral("创建自动柔性体…"), [hub, phyID] {
                                hub->openNewAutoFlex(phyID);
                                emit MechCommon::mMechGlobalSignals::getInstance()->switchMenuBarWindow(QStringLiteral("柔性体"));
                            });
                        }
                    }
                }
                if (treeType == MxFunctions::Motion_ScenarioChildItem)
                {
                    addSepIfNeeded();
                    addAct("Motion/solve.png", QStringLiteral("立即求解"), [treeView, phyID] {
                        MotionSolverController::instance()->startSolve(phyID, treeView);
                    });
                    addAct("Motion/controlCalculation.png", "动作时序…", [hub,phyID]{hub->openActionSequence(phyID);});
                    addAct("Motion/sensor_distance.png", "数值监测…", [treeView,phyID]{showTrialMonitor(treeView->window(),phyID);});
                    addAct("Motion/joint_fixed.png", QStringLiteral("约束与自由度诊断…"), [treeView, phyID] {
                        MotionSolverController::instance()->showDiagnosticsDialog(treeView, phyID, QStringLiteral("约束与自由度"));
                    });
                    addAct("Motion/post_multi_compare.svg", QStringLiteral("外部结果对照…"), [treeView,phyID] {
                        Migration::showResultComparison(treeView->window(),phyID);
                    });
                    addAct("homepage/daochu3x.png", QStringLiteral("导出运动结果…"), [hub, phyID] {
                        hub->exportMotionResultInteractive({}, phyID);
                    });
                    addAct("homepage/daoru3x.png", QStringLiteral("加载运动结果…"), [hub] {
                        hub->importMotionResultInteractive();
                    });
                }
                if (treeType == MxFunctions::Motion_AutoFlexChildItem)
                {
                    addSepIfNeeded();
                    if (auto* md = lookupModelById(resolvedModelID)) {
                        auto& rec = MotionModelStore::instance().ensure(resolvedModelID);
                        if (auto* af = rec.autoFlexes.getData(phyID)) {
                            const bool curEn = af->isEnabled();
                            addAct("Motion/mnf.png", curEn ? QStringLiteral("停用当前自动柔性体") : QStringLiteral("启用为当前柔性体"),
                                   [this, md, resolvedModelID, phyID, curEn, hub] {
                                auto& r = MotionModelStore::instance().ensure(resolvedModelID);
                                if (auto* targetAf = r.autoFlexes.getData(phyID)) {
                                    targetAf->setEnabled(!curEn);
                                    const int bId = MechMainWindow::mMotionRefMap::get(
                                        MxFunctions::Physical_MotionAutoFlex, phyID, MxFunctions::Physical_MotionBody);
                                    if (!curEn && bId >= 0)
                                        enforceBodyFlexMutualExclusion(md, r, bId, /*useImportedMnf=*/false, phyID);
                                    syncRecordToDocument(md, r);
                                    emit MotionWorkbenchSignals::instance()->createUpdateMotionAutoFlexSig(false, phyID);
                                    populateModelTree(m_lastTreeView, m_lastTreeModel, md, resolvedModelID);
                                    hub->openEditAutoFlex(phyID);
                                }
                            });
                        }
                    }
                    addAct("BrowserTree/motion_chartChildItem.png", QStringLiteral("检查真实模态振型…"), [treeView, phyID] {
                        inspectAutoFlexModesInteractive(treeView, phyID);
                    });
                }
                if (treeType == ExtTree_MnfFlexChild)
                {
                    addSepIfNeeded();
                    if (auto* md = lookupModelById(resolvedModelID)) {
                        auto& rec = MotionModelStore::instance().ensure(resolvedModelID);
                        syncRecordToDocument(md, rec);
                        const auto row = rec.extDoc.entity(QStringLiteral("importedMnfBodies"), phyID);
                        if (!row.isEmpty()) {
                            const bool curEn = row.value("enabled").toBool(true);
                            addAct("Motion/mnf.png", curEn ? QStringLiteral("停用当前 MNF 柔性体") : QStringLiteral("启用为当前柔性体"),
                                   [this, md, resolvedModelID, phyID, curEn, hub] {
                                auto& r = MotionModelStore::instance().ensure(resolvedModelID);
                                syncRecordToDocument(md, r);
                                auto next = r.extDoc.entity(QStringLiteral("importedMnfBodies"), phyID);
                                if (!next.isEmpty()) {
                                    next["enabled"] = !curEn;
                                    upsertExtendedEntity(md, r, QStringLiteral("importedMnfBodies"), next);
                                    const int bId = next.value("targetBodyId").toInt(-1);
                                    if (!curEn && bId >= 0)
                                        enforceBodyFlexMutualExclusion(md, r, bId, /*useImportedMnf=*/true, phyID);
                                    emit MotionWorkbenchSignals::instance()->createUpdateExtendedEntitySig(QStringLiteral("importedMnfBodies"), phyID, false);
                                    populateModelTree(m_lastTreeView, m_lastTreeModel, md, resolvedModelID);
                                    hub->openEditExtendedEntity(QStringLiteral("importedMnfBodies"), phyID);
                                }
                            });
                        }
                    }
                    addAct("Motion/mech_electro_import.png", QStringLiteral("查看振型 / 调整接口…"), [hub, phyID] {
                        hub->importMnf(QString(), phyID);
                    });
                }
                if (isMultiphysicsCircuitCollection(col))
                {
                    addSepIfNeeded();
                    addAct("Motion/mp_schematic.svg", QStringLiteral("在回路原理图中定位"), [hub, col, phyID] {
                        hub->showMultiphysicsSchematic(false);
                        hub->syncSchematicSelection(col, phyID, true);
                    });
                }

                addSepIfNeeded();
                if (treeView)
                {
                    addAct("BrowserTree/chongminmin.png", QStringLiteral("重命名"), [treeView] {
                        QModelIndex targetIdx = treeView->currentIndex();
                        if (treeView->selectionModel())
                        {
                            const QModelIndexList rows = treeView->selectionModel()->selectedRows();
                            if (!rows.isEmpty())
                                targetIdx = rows.front();
                        }
                        if (targetIdx.isValid())
                        {
                            treeView->setCurrentIndex(targetIdx);
                            startTreeRename(treeView,targetIdx);
                        }
                    });
                }

                addAct("BrowserTree/fuzhi.png", QStringLiteral("复制"), [this, resolvedModelID, treeType, col, phyID] {
                    copyTreeEntity(resolvedModelID, treeType, col, phyID);
                });

                addAct("BrowserTree/shanchu.png", QStringLiteral("删除"), [this, resolvedModelID, treeType, col, phyIDs] {
                    deleteTreeEntities(resolvedModelID, treeType, col, phyIDs);
                });
                return true;
            }
            return false;
        }

        void extendBuiltInContextMenu(QTreeView* treeView,
                                      MechPreData::mTreeModel* /*treeModel*/,
                                      QMenu* menu,
                                      int modelID,
                                      int treeType,
                                      const std::vector<int>& phyIDs) override
        {
            if (!menu)
                return;
            auto* hub = MotionPanelHub::instance();
            const int resolvedModelID = (modelID > 0) ? modelID : activeTreeModelId();
            if (treeType == MxFunctions::ModelRootItem)
            {
                // 替换底座结构隐式“创建(工况/属性/坐标系/集合/接触)”子菜单为多体完整创建入口，保留重命名/复制模型/清空/删除模型
                QAction* firstKeptAction = nullptr;
                for (QAction* act : menu->actions())
                {
                    if (!act)
                        continue;
                    if (act->text().trimmed() == QStringLiteral("创建"))
                    {
                        act->setVisible(false);
                    }
                    else if (!firstKeptAction)
                    {
                        firstKeptAction = act;
                    }
                }
                populateRootCreationActions(treeView, menu, firstKeptAction, resolvedModelID);
                if (firstKeptAction)
                    menu->insertSeparator(firstKeptAction);
            }
            else if (treeType == MxFunctions::ModelParentItem)
            {
                for (QAction* act : menu->actions())
                {
                    if (act && act->menu() && act->text().trimmed() == QStringLiteral("颜色"))
                    {
                        for (QAction* subAct : act->menu()->actions())
                        {
                            if (subAct && subAct->text().trimmed() == QStringLiteral("材料颜色"))
                                subAct->setVisible(false);
                        }
                    }
                }
                menu->addSeparator();
                QAction* n = menu->addAction(iconRes("Motion/movingBody.png"), QStringLiteral("新建运动体…"));
                QObject::connect(n, &QAction::triggered, menu, [hub] { hub->openNewBody(); });
                QAction* b = menu->addAction(iconRes("Motion/bodyBatch.png"), QStringLiteral("批量定义运动体…"));
                QObject::connect(b, &QAction::triggered, menu, [hub] { hub->openBodyBatch(); });
                QAction* a = menu->addAction(iconRes("xuanzequanbu.png"), QStringLiteral("一键生成全部运动体"));
                QObject::connect(a, &QAction::triggered, menu, [hub] { hub->createBodiesOneKey(false); });
            }
            else if (treeType == MxFunctions::ModelChildItem && !phyIDs.empty())
            {
                // 隐藏部件节点上的结构隐式“生成网格 / 删除网格”菜单项
                const auto acts = menu->actions();
                for (int i = 0; i < acts.size(); ++i)
                {
                    QAction* act = acts[i];
                    if (!act)
                        continue;
                    const QString t = act->text().trimmed();
                    if (t == QStringLiteral("生成网格") || t == QStringLiteral("删除网格"))
                    {
                        act->setVisible(false);
                        if (i + 1 < acts.size() && acts[i + 1] && acts[i + 1]->isSeparator())
                            acts[i + 1]->setVisible(false);
                    }
                }
                menu->addSeparator();
                auto* position=menu->addMenu(iconRes("geometry/移动_大@3x.png"),"装配定位");
                auto* drag=position->addAction(iconRes("geometry/rotate.png"),"移动与旋转");
                auto* precise=position->addAction(iconRes("geometry/移动_大@3x.png"),"精确移动");
                QObject::connect(drag,&QAction::triggered,menu,[phyIDs]{Trial::placePartsFromTree(phyIDs,true);});
                QObject::connect(precise,&QAction::triggered,menu,[phyIDs]{Trial::placePartsFromTree(phyIDs,false);});
                auto* mate=position->addAction(iconRes("Connector/duiqi.png"),"新建配合");
                QObject::connect(mate,&QAction::triggered,menu,[treeView]{openAdvanced("assembly",treeView->window());});
                auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                if (vm && vm->getModelData() && vm->getModelData()->getModelDataID()==resolvedModelID) {
                    const auto& d=MotionModelStore::instance().ensure(resolvedModelID).extDoc;
                    const auto map=sourcePartMap(vm->getModelData(),d);
                    QSet<int> selected;
                    for(int id:phyIDs)if(map.contains(id))selected.insert(map.value(id));
                    const auto rows=d.root.value("assemblyOffsets").toArray();
                    QVector<int> unlocked,locked;
                    for(int id:selected)(Trial::fixedInstance(rows,id)?locked:unlocked).append(id);
                    const auto addFix=[&](const QVector<int>& ids,bool freeze){
                        if(ids.isEmpty())return;
                        auto* action=position->addAction(iconRes("Motion/FixedDeputy.png"),freeze?"固定零件":"解除固定");
                        action->setObjectName(freeze?"mxFixAssemblyParts":"mxUnfixAssemblyParts");
                        action->setToolTip("仅影响装配定位。求解时的运动体类型保持不变。");
                        QObject::connect(action,&QAction::triggered,menu,[resolvedModelID,ids,freeze]{
                            Trial::setAssemblyFixed(resolvedModelID,ids,freeze);
                        });
                    };
                    addFix(unlocked,true);addFix(locked,false);
                    bool first=true;
                    const auto editLabels=MxMateJoints::objectLabels(rows,"装配配合");
                    for(const auto& entry:d.root.value("assemblyOffsets").toArray()) {
                        const auto row=entry.toObject();
                        if(!selected.contains(row["moving"].toInt()) && !selected.contains(row["reference"].toInt()) && !selected.contains(row["third"].toInt()))continue;
                        if(first){position->addSeparator();first=false;}
                        const int id=row["id"].toInt();
                        auto editLabel=editLabels.value(id);
                        auto* edit=position->addAction("编辑 "+editLabel.replace("&","&&"));
                        QObject::connect(edit,&QAction::triggered,menu,[treeView,id]{openAdvanced("assembly:"+QString::number(id),treeView->window());});
                    }
                }
                QAction* actMove = menu->addAction(iconRes("Motion/movingBody.png"), QStringLiteral("设为活动运动体"));
                QObject::connect(actMove, &QAction::triggered, menu, [hub, phyIDs] { hub->createBodiesOneKey(false, phyIDs); });
                QAction* actFix = menu->addAction(iconRes("Motion/FixedDeputy.png"), QStringLiteral("设为固定运动体"));
                QObject::connect(actFix, &QAction::triggered, menu, [hub, phyIDs] { hub->createBodiesOneKey(true, phyIDs); });

                if (phyIDs.size() == 1)
                {
                    const int partId = phyIDs.front();
                    int boundBodyId = -1;
                    auto& rec = MotionModelStore::instance().ensure(resolvedModelID);
                    for (int bid : rec.bodies.getAllIDs())
                    {
                        const auto pSet = MechMainWindow::mMotionRefMap::getSet(
                            MxFunctions::Physical_MotionBody, bid, MxFunctions::Physical_Part);
                        if (pSet.count(partId) > 0)
                        {
                            boundBodyId = bid;
                            break;
                        }
                    }
                    if (boundBodyId >= 0)
                    {
                        QAction* actEditBody = menu->addAction(iconRes("BrowserTree/jiemianshuxing.png"), QStringLiteral("编辑所属运动体…"));
                        QObject::connect(actEditBody, &QAction::triggered, menu, [hub, boundBodyId] {
                            hub->openEditBody(boundBodyId);
                            emit MechCommon::mMechGlobalSignals::getInstance()->switchMenuBarWindow(QStringLiteral("体定义"));
                        });
                        auto* boundBody = rec.bodies.getData(boundBodyId);
                        if (boundBody && !boundBody->getIsFixed())
                        {
                            int existingFlexId = -1;
                            for (int fid : rec.autoFlexes.getAllIDs())
                            {
                                if (MechMainWindow::mMotionRefMap::get(
                                        MxFunctions::Physical_MotionAutoFlex, fid, MxFunctions::Physical_MotionBody) == boundBodyId)
                                {
                                    existingFlexId = fid;
                                    break;
                                }
                            }
                            if (existingFlexId >= 0)
                            {
                                QAction* actFlex = menu->addAction(iconRes("Motion/mnf.png"), QStringLiteral("编辑自动柔性体…"));
                                QObject::connect(actFlex, &QAction::triggered, menu, [hub, existingFlexId] {
                                    hub->openEditAutoFlex(existingFlexId);
                                    emit MechCommon::mMechGlobalSignals::getInstance()->switchMenuBarWindow(QStringLiteral("柔性体"));
                                });
                            }
                            else
                            {
                                QAction* actFlex = menu->addAction(iconRes("Motion/mnf.png"), QStringLiteral("创建自动柔性体…"));
                                QObject::connect(actFlex, &QAction::triggered, menu, [hub, boundBodyId] {
                                    hub->openNewAutoFlex(boundBodyId);
                                    emit MechCommon::mMechGlobalSignals::getInstance()->switchMenuBarWindow(QStringLiteral("柔性体"));
                                });
                            }
                        }
                    }
                }
            }
        }

        void collectVisibleSymbols(int modelID,
                                   int treeType,
                                   int phyID,
                                   std::vector<QString>& outShowSymbols) override
        {
            auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            const int resolvedModelID = (modelID >= 0) ? modelID : (vm && vm->getModelData() ? vm->getModelData()->getModelDataID() : 0);
            auto& rec = MotionModelStore::instance().ensure(resolvedModelID);

            const auto appendForceSymbolByData = [&](int feId) {
                auto* fe = rec.forceElements.getData(feId);
                if (!fe)
                    return;
                switch (fe->getLoadType())
                {
                case MechMotionData::VectorLoadType::ScalarForce:
                    outShowSymbols.push_back(QStringLiteral("scalarForce_%1").arg(feId));
                    break;
                case MechMotionData::VectorLoadType::ScalarTorque:
                    outShowSymbols.push_back(QStringLiteral("scalarTorque_%1").arg(feId));
                    break;
                case MechMotionData::VectorLoadType::TriForce:
                    outShowSymbols.push_back(QStringLiteral("threePointForce_%1").arg(feId));
                    break;
                case MechMotionData::VectorLoadType::TriTorque:
                    outShowSymbols.push_back(QStringLiteral("threePointTorque_%1").arg(feId));
                    break;
                default:
                    outShowSymbols.push_back(QStringLiteral("vectorForce_%1").arg(feId));
                    break;
                }
            };

            switch (treeType)
            {
            case MxFunctions::Motion_ConnectorParentItem:
                for (int id : rec.joints.getAllIDs())
                    outShowSymbols.push_back(QStringLiteral("motionJoint_%1").arg(id));
                break;
            case MxFunctions::Motion_ConnectorChildItem:
                if (phyID >= 0)
                    outShowSymbols.push_back(QStringLiteral("motionJoint_%1").arg(phyID));
                break;
            case MxFunctions::Motion_SpringParentItem:
                for (int id : rec.springs.getAllIDs())
                    outShowSymbols.push_back(QStringLiteral("motionSpring_%1").arg(id));
                break;
            case MxFunctions::Motion_SpringChildItem:
                if (phyID >= 0)
                    outShowSymbols.push_back(QStringLiteral("motionSpring_%1").arg(phyID));
                break;
            case MxFunctions::Motion_DriveParentItem:
                for (int id : rec.drives.getAllIDs())
                {
                    auto* drive = rec.drives.getData(id);
                    const int tj = MechMainWindow::mMotionRefMap::get(
                        MxFunctions::Physical_MotionDrive, id, MxFunctions::Physical_MotionJoint);
                    if (drive && drive->getTargetType() == MxFunctions::DriveTargetType::Joint && tj >= 0)
                    {
                        outShowSymbols.push_back(QStringLiteral("motionJoint_%1").arg(tj));
                        outShowSymbols.push_back(QStringLiteral("motionDrive_%1").arg(id));
                    }
                }
                break;
            case MxFunctions::Motion_DriveChildItem:
                if (phyID >= 0)
                {
                    auto* drive = rec.drives.getData(phyID);
                    const int tj = MechMainWindow::mMotionRefMap::get(
                        MxFunctions::Physical_MotionDrive, phyID, MxFunctions::Physical_MotionJoint);
                    if (drive && drive->getTargetType() == MxFunctions::DriveTargetType::Joint && tj >= 0)
                    {
                        outShowSymbols.push_back(QStringLiteral("motionJoint_%1").arg(tj));
                        outShowSymbols.push_back(QStringLiteral("motionDrive_%1").arg(phyID));
                    }
                }
                break;
            case MxFunctions::Motion_CouplingParentItem:
                for (int id : rec.couplings.getAllIDs())
                {
                    auto* coupling = rec.couplings.getData(id);
                    if (!coupling)
                        continue;
                    const int firstId = MechMainWindow::mMotionRefMap::get(
                        MxFunctions::Physical_MotionCoupling, id, MxFunctions::Physical_MotionJoint, MxFunctions::MapRelation_MotionFirstJoint);
                    const int secondId = MechMainWindow::mMotionRefMap::get(
                        MxFunctions::Physical_MotionCoupling, id, MxFunctions::Physical_MotionJoint, MxFunctions::MapRelation_MotionSecondJoint);
                    if (firstId >= 0)
                        outShowSymbols.push_back(QStringLiteral("motionJoint_%1").arg(firstId));
                    if (secondId >= 0)
                        outShowSymbols.push_back(QStringLiteral("motionJoint_%1").arg(secondId));
                    outShowSymbols.push_back(QStringLiteral("motionCoupling_%1").arg(id));
                }
                break;
            case MxFunctions::Motion_CouplingChildItem:
                if (phyID >= 0 && rec.couplings.getData(phyID))
                {
                    const int firstId = MechMainWindow::mMotionRefMap::get(
                        MxFunctions::Physical_MotionCoupling, phyID, MxFunctions::Physical_MotionJoint, MxFunctions::MapRelation_MotionFirstJoint);
                    const int secondId = MechMainWindow::mMotionRefMap::get(
                        MxFunctions::Physical_MotionCoupling, phyID, MxFunctions::Physical_MotionJoint, MxFunctions::MapRelation_MotionSecondJoint);
                    if (firstId >= 0)
                        outShowSymbols.push_back(QStringLiteral("motionJoint_%1").arg(firstId));
                    if (secondId >= 0)
                        outShowSymbols.push_back(QStringLiteral("motionJoint_%1").arg(secondId));
                    outShowSymbols.push_back(QStringLiteral("motionCoupling_%1").arg(phyID));
                }
                break;
            case MxFunctions::Motion_LiYuanParentItem:
                for (int id : rec.forceElements.getAllIDs())
                    appendForceSymbolByData(id);
                break;
            case MxFunctions::Motion_LiYuanChildItem:
                if (phyID >= 0)
                    appendForceSymbolByData(phyID);
                break;
            case MxFunctions::Motion_ScenarioParentItem:
            {
                auto* rw = vm ? vm->getPreRenderWidget() : nullptr;
                auto* scCtrl = rw ? rw->GetSymbolController() : nullptr;
                for (int id : rec.scenarios.getAllIDs())
                {
                    const QString symName = QStringLiteral("motionGravity_%1").arg(id);
                    if (scCtrl && rw && !scCtrl->isExistSymbol(symName))
                    {
                        if (auto* sc = rec.scenarios.getData(id))
                            MechMainWindow::mMotionJointSymbolHelper::createOrUpdateGravitySymbol(
                                scCtrl, id, sc->getGravity(), rw);
                    }
                    outShowSymbols.push_back(symName);
                }
                break;
            }
            case MxFunctions::Motion_ScenarioChildItem:
                if (phyID >= 0)
                {
                    const QString symName = QStringLiteral("motionGravity_%1").arg(phyID);
                    auto* rw = vm ? vm->getPreRenderWidget() : nullptr;
                    auto* scCtrl = rw ? rw->GetSymbolController() : nullptr;
                    if (scCtrl && rw && !scCtrl->isExistSymbol(symName))
                    {
                        if (auto* sc = rec.scenarios.getData(phyID))
                            MechMainWindow::mMotionJointSymbolHelper::createOrUpdateGravitySymbol(
                                scCtrl, phyID, sc->getGravity(), rw);
                    }
                    outShowSymbols.push_back(symName);
                }
                break;
            case MxFunctions::Motion_AnimationChildItem:
                for (int id : rec.springs.getAllIDs())
                    outShowSymbols.push_back(QStringLiteral("motionSpring_%1").arg(id));
                break;
            case ExtTree_HydCylinderParent:
            case ExtTree_HydMotorParent:
            case ExtTree_ElecMotorParent:
            case ExtTree_EhaParent:
            case ExtTree_EmaParent:
            {
                ModelData::mModelData* md = lookupModelById(modelID);
                if (md)
                    syncRecordToDocument(md, rec);
                const QString col = (treeType == ExtTree_HydCylinderParent) ? QStringLiteral("hydraulicCylinders")
                                  : (treeType == ExtTree_HydMotorParent)    ? QStringLiteral("hydraulicMotors")
                                  : (treeType == ExtTree_ElecMotorParent)   ? QStringLiteral("electricMotors")
                                  : (treeType == ExtTree_EhaParent)         ? QStringLiteral("ehaActuators")
                                                                            : QStringLiteral("emaActuators");
                for (const auto& v : rec.extDoc.collection(col))
                {
                    const auto o = v.toObject();
                    if (col == QLatin1String("hydraulicMotors") || col == QLatin1String("electricMotors")
                        || o.value("mountMode").toString(QStringLiteral("Points")) == QLatin1String("Joint"))
                    {
                        const int jid = o.value("targetJointId").toInt(-1);
                        if (jid >= 0)
                            outShowSymbols.push_back(QStringLiteral("motionJoint_%1").arg(jid));
                    }
                }
                break;
            }
            case ExtTree_HydCylinderChild:
            case ExtTree_HydMotorChild:
            case ExtTree_ElecMotorChild:
            case ExtTree_EhaChild:
            case ExtTree_EmaChild:
            case ExtTree_HydCompChild:
            case ExtTree_InverterChild:
                if (phyID >= 0)
                {
                    ModelData::mModelData* md = lookupModelById(modelID);
                    if (md)
                        syncRecordToDocument(md, rec);
                    const QString col = collectionForChildTreeType(treeType);
                    const QJsonObject o = rec.extDoc.entity(col, phyID);
                    if (!o.isEmpty())
                    {
                        if (col == QLatin1String("hydraulicMotors") || col == QLatin1String("electricMotors")
                            || ((col == QLatin1String("hydraulicCylinders") || col == QLatin1String("ehaActuators") || col == QLatin1String("emaActuators"))
                                && o.value("mountMode").toString(QStringLiteral("Points")) == QLatin1String("Joint")))
                        {
                            const int jid = o.value("targetJointId").toInt(-1);
                            if (jid >= 0)
                                outShowSymbols.push_back(QStringLiteral("motionJoint_%1").arg(jid));
                        }
                        else if (col == QLatin1String("hydraulicComponents") && o.value("componentType").toString() == QLatin1String("PortConnection"))
                        {
                            const bool isMot = o.value("actuatorType").toString(QStringLiteral("Cylinder")) == QLatin1String("Motor");
                            const QJsonObject act = rec.extDoc.entity(isMot ? QStringLiteral("hydraulicMotors") : QStringLiteral("hydraulicCylinders"),
                                                                      o.value("actuatorId").toInt(-1));
                            if (isMot || act.value("mountMode").toString(QStringLiteral("Points")) == QLatin1String("Joint"))
                            {
                                const int jid = act.value("targetJointId").toInt(-1);
                                if (jid >= 0)
                                    outShowSymbols.push_back(QStringLiteral("motionJoint_%1").arg(jid));
                            }
                        }
                        else if (col == QLatin1String("inverters"))
                        {
                            for (const char* actCol : {"electricMotors", "ehaActuators", "emaActuators"})
                            {
                                for (const auto& av : rec.extDoc.collection(QLatin1String(actCol)))
                                {
                                    const auto a = av.toObject();
                                    if (a.value("controlMode").toString() == QLatin1String("ExternalInverter")
                                        && a.value("inverterId").toInt(-1) == phyID)
                                    {
                                        if (QLatin1String(actCol) == QLatin1String("electricMotors")
                                            || a.value("mountMode").toString(QStringLiteral("Points")) == QLatin1String("Joint"))
                                        {
                                            const int jid = a.value("targetJointId").toInt(-1);
                                            if (jid >= 0)
                                                outShowSymbols.push_back(QStringLiteral("motionJoint_%1").arg(jid));
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                break;
            default:
                break;
            }
        }

        void onTreeSelectionUpdated(int modelID, const QList<mItemKey>& selectedKeys) override
        {
            auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            if(vm && vm->getModelData() && vm->getModelData()->getModelDataID()==modelID && vm->getPreRenderWidget() &&
               !m_inTreeUpdate && !m_updatingAssemblySelection){
                QScopedValueRollback<bool> guard(m_updatingAssemblySelection,true);
                QSet<int> ids,groups;
                for(const auto& key:selectedKeys)if(key._modelID==modelID){
                    if(key._treeType==ExtTree_AssemblyPart)ids.insert(key._phyID);
                    if(key._treeType==ExtTree_AssemblyGroup)groups.insert(key._phyID);
                }
                if(!groups.isEmpty()){
                    const auto& doc=MotionModelStore::instance().ensure(modelID).extDoc;
                    const auto tree=Trial::assemblyStructure(vm->getModelData(),doc);
                    for(int id:groups)for(int part:tree.branches.value(id).leaves)ids.insert(part);
                }
                auto* view=vm->getPreRenderWidget();
                if(!ids.isEmpty()){
                    if(!Trial::selectAssemblyParts(view,ids))m_assemblyHighlight[modelID].set(view,ids);
                }
                else if(m_assemblyHighlight.contains(modelID))m_assemblyHighlight.take(modelID).restore(view);
            }
            QSet<int> vehicleIds;
            for (const auto& item : selectedKeys)
                if (item._modelID == modelID && (item._treeType == ExtTree_RoadChild || item._treeType == ExtTree_TireChild))
                    vehicleIds.insert(item._phyID);
            Trial::selectVehicleObjects(modelID, vehicleIds);
            Trial::refreshReferences(modelID);
            sanitizeActiveGeoInfoPanel();
            MechMainWindow::mMotionJointSymbolHelper::syncVisibleMotionSymbolsToViewport();
        }

        void onPartsDeleted(int modelID, const std::set<int>& deletedPartIDs) override
        {
            ModelData::mModelData* md = lookupModelById(modelID);
            if (!md || deletedPartIDs.empty())
                return;
            auto proxy = mxMotionModel(md);
            auto& rec = MotionModelStore::instance().ensure(modelID);
            for (int pid : deletedPartIDs)
            {
                for (int bid : rec.bodies.getAllIDs())
                {
                    const auto pSet = MechMainWindow::mMotionRefMap::getSet(MxFunctions::Physical_MotionBody, bid, MxFunctions::Physical_Part);
                    if (pSet.count(pid) > 0)
                    {
                        proxy->getMapRelationManager().deleteMapRelation(
                            {MxFunctions::Physical_MotionBody, bid},
                            {MxFunctions::Physical_Part, pid});
                    }
                    rec.extDoc.bodyPartBindings[bid].removeAll(pid);
                }
            }
            mMotionFlexBridge::invalidateFlexPreviewCache(modelID, -1);
            syncRecordToDocument(md, rec);
            queueSubtreeRefresh();
        }

        void onModelCleared(int oldModelID, int newModelID) override
        {
            MotionPanelHub::instance()->uneditAll(false);
            mMotionFlexBridge::invalidateFlexPreviewCache(oldModelID, -1);
            mMotionFlexBridge::invalidateMnfSurfacePreview(oldModelID, -1);
            MotionModelStore::instance().clearModel(oldModelID);
            MechMainWindow::mMotionJointSymbolHelper::syncVisibleMotionSymbolsToViewport();
            if (newModelID >= 0)
            {
                MotionModelStore::instance().ensure(newModelID);
                m_lastModelId = newModelID;
                if (m_lastTreeModel)
                    enforceSingleRootMotionTree(m_lastTreeView, m_lastTreeModel, newModelID);
            }
        }

        void onModelRemoved(int modelID) override
        {
            m_assemblyHighlight.remove(modelID);
            MotionPanelHub::instance()->uneditAll(false);
            mMotionFlexBridge::invalidateFlexPreviewCache(modelID, -1);
            mMotionFlexBridge::invalidateMnfSurfacePreview(modelID, -1);
            MotionModelStore::instance().removeModel(modelID);
        }

    private:
        static void startTreeRename(QTreeView* view,const QModelIndex& index)
        {
            if(!view || !index.isValid())return;
            const auto type=index.data(MechPreData::Roles::TypeRole).toInt();
            const auto original=index.data(Qt::EditRole).toString();
            view->setCurrentIndex(index);
            view->edit(index);
            if(type!=ExtTree_MateChild && type!=ExtTree_RoadChild && type!=ExtTree_TireChild && type!=ExtTree_RefGeomChild)
                return;
            // 隐藏、停用是显示状态，不应随名称一起进入输入框。
            auto title=original;
            if(title.endsWith(QStringLiteral("（隐藏）")))title.chop(4);
            if(title.endsWith(QStringLiteral("（停用）")))title.chop(4);
            if(title==original)return;
            for(auto* edit:view->viewport()->findChildren<QLineEdit*>())
                if(edit->isVisible() && edit->text()==original){edit->setText(title);edit->selectAll();break;}
        }
        bool eventFilter(QObject* watched,QEvent* e) override
        {
            if (e->type()==QEvent::ToolTip && m_lastTreeView && watched==m_lastTreeView->viewport()) {
                const auto* help=static_cast<QHelpEvent*>(e);
                const auto idx=m_lastTreeView->indexAt(help->pos());
                const int type=idx.data(MechPreData::Roles::TypeRole).toInt();
                if (type==ExtTree_FlexibleCableChild || type==ExtTree_PulleyCableChild) {
                    const int mid=idx.data(MechPreData::Roles::ModelRole).toInt();
                    const int id=idx.data(MechPreData::Roles::PhyidRole).toInt();
                    const auto* rec=MotionModelStore::instance().findRecord(mid);
                    if (!rec || id<0) return false;
                    const auto col=collectionForChildTreeType(type);
                    const auto row=rec->extDoc.entity(col,id);
                    if (row.isEmpty()) return false;
                    const auto hint=MotionOcc::cableTreeHint(col,row,rec->extDoc)+MotionCableRibbon::relationHint(row);
                    if (hint.isEmpty()) return false;
                    QToolTip::showText(help->globalPos(),hint,m_lastTreeView->viewport(),m_lastTreeView->visualRect(idx));
                    return true;
                }
            }
            if((e->type()!=QEvent::ShortcutOverride && e->type()!=QEvent::KeyPress) || !m_lastTreeView || watched!=m_lastTreeView)
                return false;
            auto* key=static_cast<QKeyEvent*>(e);
            if(key->key()!=Qt::Key_F2 || key->modifiers()!=Qt::NoModifier)return false;
            const auto current=m_lastTreeView->currentIndex();
            const int type=current.data(MechPreData::Roles::TypeRole).toInt();
            if(!current.isValid() || !isCustomTreeType(type))return false;
            e->accept();
            if(e->type()==QEvent::ShortcutOverride || key->isAutoRepeat())return true;
            if(type==ExtTree_MateChild || type==ExtTree_RoadChild || type==ExtTree_TireChild ||
               type==ExtTree_RefGeomChild || type==ExtTree_DatumChild || type==ExtTree_ActionChild ||
               type==ExtTree_AircraftStrutChild || !collectionForChildTreeType(type).isEmpty())
                startTreeRename(m_lastTreeView,current);
            return true;
        }
        void installModelHooks(QTreeView* treeView,
                               MechPreData::mTreeModel* treeModel,
                               MechPreData::mTreeProxyModel* proxyModel)
        {
            if(treeView && m_labelTree!=treeView){
                if (m_labelTree) {
                    m_labelTree->removeEventFilter(this);
                    if (m_labelTree->viewport()) m_labelTree->viewport()->removeEventFilter(this);
                }
                if (treeView->viewport()) treeView->viewport()->installEventFilter(this);
                m_labelTree=treeView;
                treeView->installEventFilter(this);
            }
            if (treeView && treeView->selectionModel() && treeView->selectionModel()!=m_selectionHook)
            {
                if (m_selectionHook) QObject::disconnect(m_selectionConnection);
                m_selectionHook=treeView->selectionModel();
                // 部分宿主在编辑状态下跳过视口符号重建。直接监听树的有效选区。
                m_selectionConnection=QObject::connect(m_selectionHook,&QItemSelectionModel::selectionChanged,this,[this]{
                    if(!m_selectionHook || m_inTreeUpdate || QCoreApplication::closingDown())return;
                    const int id=activeTreeModelId();
                    if(id<0)return;
                    QSet<int> selected;
                    for(const auto& index:m_selectionHook->selectedRows()){
                        const int kind=index.data(MechPreData::Roles::TypeRole).toInt();
                        if((kind==ExtTree_RoadChild || kind==ExtTree_TireChild) && index.data(MechPreData::Roles::ModelRole).toInt()==id)
                            selected.insert(index.data(MechPreData::Roles::PhyidRole).toInt());
                    }
                    Trial::selectVehicleObjects(id,selected);
                });
            }
            if (treeModel && m_hookedTreeModel != treeModel)
            {
                m_hookedTreeModel = treeModel;
                QObject::connect(treeModel, &QAbstractItemModel::rowsInserted, this,
                                 [this, treeModel](const QModelIndex& parent, int /*first*/, int /*last*/) {
                                     if (m_inTreeUpdate)
                                         return;
                                     // 仅在 ModelRootItem 下挂入一级分组节点后收口（不可在 m_root 初次插入空 ModelRootItem 时提前插组，否则会与 customizeModelGroupItems 重复）
                                     if (parent.isValid() && parent.data(MechPreData::Roles::TypeRole).toInt() == MxFunctions::ModelRootItem)
                                     {
                                         const int mid = parent.data(MechPreData::Roles::ModelRole).toInt();
                                         enforceSingleRootMotionTree(m_lastTreeView, treeModel, mid);
                                     }
                                 });
            }

            if (proxyModel && m_hookedProxyModel != proxyModel)
            {
                m_hookedProxyModel = proxyModel;
                // 搜索过滤或状态过滤刷新代理模型前，确保隐式结构分组始终保持隐藏
                QObject::connect(proxyModel, &QAbstractItemModel::layoutAboutToBeChanged, this, [this] {
                    if (!m_lastTreeModel || m_inTreeUpdate)
                        return;
                    hideAllImplicitGroups(m_lastTreeModel);
                });
            }
            Q_UNUSED(treeView);
        }

        void hideAllImplicitGroups(MechPreData::mTreeModel* treeModel)
        {
            if (!treeModel)
                return;
            m_inTreeUpdate = true;
            const int topRows = treeModel->rowCount(QModelIndex());
            for (int r = 0; r < topRows; ++r)
            {
                const QModelIndex rootIdx = treeModel->index(r, 0, QModelIndex());
                if (!rootIdx.isValid() || rootIdx.data(MechPreData::Roles::TypeRole).toInt() != MxFunctions::ModelRootItem)
                    continue;
                const int childRows = treeModel->rowCount(rootIdx);
                for (int c = 0; c < childRows; ++c)
                {
                    const QModelIndex childIdx = treeModel->index(c, 0, rootIdx);
                    if (!childIdx.isValid())
                        continue;
                    const int cType = childIdx.data(MechPreData::Roles::TypeRole).toInt();
                    if (isHiddenImplicitGroupType(cType) && !childIdx.data(MechPreData::Roles::HiddenRole).toBool())
                        treeModel->setData(childIdx, true, MechPreData::Roles::HiddenRole);
                }
            }
            m_inTreeUpdate = false;
        }

        void enforceSingleRootMotionTree(QTreeView* treeView,
                                         MechPreData::mTreeModel* treeModel,
                                         int modelID)
        {
            if (!treeModel || m_inTreeUpdate)
                return;

            mItemKey rootKey;
            rootKey._modelID = modelID;
            rootKey._treeType = MxFunctions::ModelRootItem;
            rootKey._phyID = 0;
            MechPreData::mTreeItem* modelRoot = treeModel->treeItemFromKey(rootKey);
            if (!modelRoot)
                return;

            m_inTreeUpdate = true;
            const QModelIndex rootIdx = treeModel->indexFromItem(modelRoot);
            if (rootIdx.isValid())
            {
                // 将默认“模型-N”顶层根显示为不冲突的“多体动力学-N”并赋予多体图标，对齐原单根多体工作台
                static const QRegularExpression defaultModelRe(QStringLiteral("^模型-(\\d+)$"));
                const QString curTitle = rootIdx.data(Qt::DisplayRole).toString();
                const auto match = defaultModelRe.match(curTitle);
                if (match.hasMatch() || curTitle == QStringLiteral("模型"))
                {
                    int nextIdx = match.hasMatch() ? qMax(1, match.captured(1).toInt()) : 1;
                    auto isTitleUsed = [&](const QString& candidate) -> bool {
                        if (MechPreData::mViewportModelManager::getInstance()->isExistModelDataName(candidate, modelID))
                            return true;
                        const int topCount = treeModel->rowCount(QModelIndex());
                        for (int r = 0; r < topCount; ++r)
                        {
                            const QModelIndex other = treeModel->index(r, 0, QModelIndex());
                            if (!other.isValid() || other == rootIdx)
                                continue;
                            if (other.data(Qt::DisplayRole).toString() == candidate)
                                return true;
                        }
                        return false;
                    };
                    QString motionTitle = QStringLiteral("多体动力学-%1").arg(nextIdx);
                    while (isTitleUsed(motionTitle))
                    {
                        ++nextIdx;
                        motionTitle = QStringLiteral("多体动力学-%1").arg(nextIdx);
                    }
                    treeModel->setData(rootIdx, motionTitle, Qt::EditRole);
                }
                const QString wantedIcon = iconResPath("BrowserTree/motion.png");
                if (rootIdx.data(MechPreData::Roles::Icon2Role).toString() != wantedIcon)
                    treeModel->setData(rootIdx, wantedIcon, MechPreData::Roles::Icon2Role);
            }

            // 若是在插件注册前已建好的初始树（如模型-1），补齐缺失的常驻多体一级分组
            mItemKey partKey;
            partKey._modelID = modelID;
            partKey._treeType = MxFunctions::ModelParentItem;
            partKey._phyID = 0;
            MechPreData::mTreeItem* anchor = treeModel->treeItemFromKey(partKey);

            for (const auto& sp : motionGroupSpecs())
            {
                if (!sp.alwaysShow)
                    continue;
                mItemKey gk;
                gk._modelID = modelID;
                gk._treeType = sp.parentType;
                gk._phyID = 0;
                MechPreData::mTreeItem* grp = treeModel->treeItemFromKey(gk);
                if (!grp)
                {
                    grp = makeItem(modelID, sp.parentType, QString::fromUtf8(sp.title), 0, iconResPath(sp.iconRel));
                    treeModel->insertChildren(modelRoot, grp, anchor);
                }
                anchor = grp;
            }
            {
                mItemKey sk;
                sk._modelID = modelID;
                sk._treeType = MxFunctions::Motion_ScenarioParentItem;
                sk._phyID = 0;
                if (!treeModel->treeItemFromKey(sk))
                {
                    auto* scenGrp = makeItem(modelID, MxFunctions::Motion_ScenarioParentItem,
                                             QStringLiteral("求解方案"), 0, iconResPath("BrowserTree/motion_solveParentItem.png"));
                    treeModel->insertChildren(modelRoot, scenGrp, anchor);
                }
            }

            // 隐藏所有隐式结构一级分组（保留“部件”与全部多体分组）
            if (rootIdx.isValid())
            {
                const int childRows = treeModel->rowCount(rootIdx);
                for (int c = 0; c < childRows; ++c)
                {
                    const QModelIndex childIdx = treeModel->index(c, 0, rootIdx);
                    if (!childIdx.isValid())
                        continue;
                    const int cType = childIdx.data(MechPreData::Roles::TypeRole).toInt();
                    if (isHiddenImplicitGroupType(cType))
                        treeModel->setData(childIdx, true, MechPreData::Roles::HiddenRole);
                }
            }
            m_inTreeUpdate = false;

            if (treeView)
            {
                if (auto* proxy = qobject_cast<MechPreData::mTreeProxyModel*>(treeView->model()))
                {
                    proxy->invalidate();
                    const QModelIndex proxyRoot = proxy->mapFromSource(treeModel->indexFromItem(modelRoot));
                    if (proxyRoot.isValid())
                        treeView->expand(proxyRoot);
                }
                else if (rootIdx.isValid())
                {
                    treeView->expand(rootIdx);
                }
            }
        }

        int activeTreeModelId() const
        {
            int targetModelId = m_lastModelId;
            if (auto* curVm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
            {
                if (curVm->getModelData())
                    targetModelId = curVm->getModelData()->getModelDataID();
            }
            return targetModelId;
        }

        void expandTreeItemInView(QTreeView* treeView, MechPreData::mTreeModel* treeModel, MechPreData::mTreeItem* item)
        {
            if (!treeView || !treeModel || !item)
                return;
            const QModelIndex srcIdx = treeModel->indexFromItem(item);
            if (!srcIdx.isValid())
                return;
            if (auto* proxy = qobject_cast<MechPreData::mTreeProxyModel*>(treeView->model()))
            {
                const QModelIndex pIdx = proxy->mapFromSource(srcIdx);
                if (pIdx.isValid())
                    treeView->expand(pIdx);
            }
            else
            {
                treeView->expand(srcIdx);
            }
        }

        void selectTreeItemInView(QTreeView* treeView, MechPreData::mTreeModel* treeModel, MechPreData::mTreeItem* item)
        {
            if (!treeView || !treeModel || !item || !treeView->selectionModel())
                return;
            const QModelIndex srcIdx = treeModel->indexFromItem(item);
            if (!srcIdx.isValid())
                return;
            QModelIndex viewIdx = srcIdx;
            if (auto* proxy = qobject_cast<MechPreData::mTreeProxyModel*>(treeView->model()))
                viewIdx = proxy->mapFromSource(srcIdx);
            if (!viewIdx.isValid())
                return;

            if (viewIdx.parent().isValid())
                treeView->expand(viewIdx.parent());
            treeView->scrollTo(viewIdx, QAbstractItemView::PositionAtCenter);
            auto* sm = treeView->selectionModel();
            sm->setCurrentIndex(viewIdx, QItemSelectionModel::NoUpdate);
            sm->select(viewIdx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        }

        MechPreData::mTreeItem* ensureMotionGroupItem(MechPreData::mTreeModel* treeModel, int modelID, int parentType)
        {
            if (!treeModel)
                return nullptr;
            mItemKey gk;
            gk._modelID = modelID;
            gk._treeType = parentType;
            gk._phyID = 0;
            if (auto* existing = treeModel->treeItemFromKey(gk))
                return existing;

            mItemKey rootKey;
            rootKey._modelID = modelID;
            rootKey._treeType = MxFunctions::ModelRootItem;
            rootKey._phyID = 0;
            MechPreData::mTreeItem* modelRoot = treeModel->treeItemFromKey(rootKey);
            if (!modelRoot)
                return nullptr;

            mItemKey partKey;
            partKey._modelID = modelID;
            partKey._treeType = MxFunctions::ModelParentItem;
            partKey._phyID = 0;
            MechPreData::mTreeItem* anchor = treeModel->treeItemFromKey(partKey);

            if (parentType == MxFunctions::Motion_ScenarioParentItem)
            {
                for (const auto& sp : motionGroupSpecs())
                {
                    mItemKey k;
                    k._modelID = modelID;
                    k._treeType = sp.parentType;
                    k._phyID = 0;
                    if (auto* g = treeModel->treeItemFromKey(k))
                        anchor = g;
                }
                auto* scenGrp = makeItem(modelID, MxFunctions::Motion_ScenarioParentItem, QStringLiteral("求解方案"), 0,
                                         iconResPath("BrowserTree/motion_solveParentItem.png"));
                treeModel->insertChildren(modelRoot, scenGrp, anchor);
                return scenGrp;
            }

            for (const auto& sp : motionGroupSpecs())
            {
                if (sp.parentType == parentType)
                {
                    auto* grp = makeItem(modelID, sp.parentType, QString::fromUtf8(sp.title), 0, iconResPath(sp.iconRel));
                    treeModel->insertChildren(modelRoot, grp, anchor);
                    return grp;
                }
                mItemKey k;
                k._modelID = modelID;
                k._treeType = sp.parentType;
                k._phyID = 0;
                if (auto* g = treeModel->treeItemFromKey(k))
                    anchor = g;
            }
            return nullptr;
        }

        void appendScenarioLeavesIfMissing(MechPreData::mTreeModel* treeModel,
                                           int modelID,
                                           int scenarioId,
                                           MechPreData::mTreeItem* scenItem)
        {
            if (!treeModel || !scenItem || scenarioId < 0)
                return;
            mItemKey animKey;
            animKey._modelID = modelID;
            animKey._treeType = MxFunctions::Motion_AnimationChildItem;
            animKey._phyID = scenarioId;
            if (treeModel->treeItemFromKey(animKey))
                return;

            QVector<MechPreData::mTreeItem*> resultLeaves;
            auto* animLeaf = makeItem(modelID, MxFunctions::Motion_AnimationChildItem, QStringLiteral("动画回放"), scenarioId,
                                      iconResPath("post/animation.png"));
            animLeaf->setCaseID(scenarioId);
            auto* curveLeaf = makeItem(modelID, MxFunctions::Motion_CurveChildItem, QStringLiteral("结果曲线"), scenarioId,
                                       iconResPath("BrowserTree/motion_curveChildItem.png"));
            curveLeaf->setCaseID(scenarioId);
            auto* expLeaf = makeItem(modelID, ExtTree_NativeExportChild, QStringLiteral("载荷与工况导出"), scenarioId,
                                     iconResPath("BrowserTree/motion_solveParentItem.png"));
            expLeaf->setCaseID(scenarioId);
            resultLeaves << animLeaf << curveLeaf << expLeaf;
            treeModel->appendChildren(scenItem, std::move(resultLeaves));
        }

        void ensureScenarioResultLeavesInTree(int scenarioId)
        {
            if (!m_lastTreeModel || scenarioId < 0 || QCoreApplication::closingDown())
                return;
            const int modelID = activeTreeModelId();
            mItemKey sk;
            sk._modelID = modelID;
            sk._treeType = MxFunctions::Motion_ScenarioChildItem;
            sk._phyID = scenarioId;
            if (auto* scenItem = m_lastTreeModel->treeItemFromKey(sk))
            {
                m_inTreeUpdate = true;
                appendScenarioLeavesIfMissing(m_lastTreeModel, modelID, scenarioId, scenItem);
                m_inTreeUpdate = false;
                expandTreeItemInView(m_lastTreeView, m_lastTreeModel, scenItem);
            }
        }

        void refreshAllMotionTreeStates(MechPreData::mTreeModel* treeModel,
                                        int modelID,
                                        const MotionOcc::NativeMotionDocument& doc)
        {
            if (!treeModel)
                return;
            const bool prevGuard = m_inTreeUpdate;
            m_inTreeUpdate = true;

            for (const auto& sp : motionGroupSpecs())
            {
                for (const QString& col : sp.collections)
                {
                    const int cType = childTreeTypeForCollection(col, sp.defaultChildType);
                    if (cType == 0)
                        continue;
                    for (const auto& v : doc.collection(col))
                    {
                        const auto row = v.toObject();
                        const int eid = row.value("id").toInt(-1);
                        if (eid < 0)
                            continue;
                        mItemKey k;
                        k._modelID = modelID;
                        k._treeType = cType;
                        k._phyID = eid;
                        if (auto* item = treeModel->treeItemFromKey(k))
                        {
                            const QModelIndex idx = treeModel->indexFromItem(item);
                            const auto st = computeMotionEntityTreeState(doc, col, row);
                            if (idx.isValid() && idx.data(MechPreData::Roles::StatusRole).toInt() != st)
                                treeModel->setData(idx, st, MechPreData::Roles::StatusRole);
                        }
                    }
                }
            }
            for (const auto& v : doc.collection(QStringLiteral("scenarios")))
            {
                const auto row = v.toObject();
                const int sid = row.value("id").toInt(-1);
                if (sid < 0)
                    continue;
                mItemKey k;
                k._modelID = modelID;
                k._treeType = MxFunctions::Motion_ScenarioChildItem;
                k._phyID = sid;
                if (auto* item = treeModel->treeItemFromKey(k))
                {
                    const QModelIndex idx = treeModel->indexFromItem(item);
                    const auto st = computeMotionEntityTreeState(doc, QStringLiteral("scenarios"), row);
                    if (idx.isValid() && idx.data(MechPreData::Roles::StatusRole).toInt() != st)
                        treeModel->setData(idx, st, MechPreData::Roles::StatusRole);
                }
            }

            m_inTreeUpdate = prevGuard;
        }

        // 对齐原版 mTreeView::slot_updateMotion*Tree：
        // - isCreate == true：仅在目标分组下追加单个新节点并选中，不拆除其他节点；
        // - isCreate == false：仅就地刷新现有节点的名称与图标，绝不清空重建子树（避免丢失树选中导致参数面板变白）。
        void syncSingleEntityTreeItem(int parentType,
                                      int childType,
                                      const QStringList& candidateCollections,
                                      int id,
                                      bool isCreate)
        {
            if (!m_lastTreeModel || id < 0 || QCoreApplication::closingDown())
                return;
            const int modelID = activeTreeModelId();
            ModelData::mModelData* md = lookupModelById(modelID);
            if (!md)
                return;

            auto& rec = MotionModelStore::instance().ensure(modelID);
            syncRecordToDocument(md, rec);

            QString matchedCol;
            QJsonObject row;
            for (const QString& col : candidateCollections)
            {
                const QJsonObject candidate = rec.extDoc.entity(col, id);
                if (!candidate.isEmpty())
                {
                    matchedCol = col;
                    row = candidate;
                    break;
                }
            }
            if (row.isEmpty())
                return;

            mItemKey itemKey;
            itemKey._modelID = modelID;
            itemKey._treeType = childType;
            itemKey._phyID = id;
            MechPreData::mTreeItem* existingItem = m_lastTreeModel->treeItemFromKey(itemKey);

            const QString wantedName = row.value("name").toString();
            const QString wantedIcon = entityIconPath(matchedCol, row);
            const auto wantedStatus = computeMotionEntityTreeState(rec.extDoc, matchedCol, row);

            if (isCreate && !existingItem)
            {
                m_inTreeUpdate = true;
                MechPreData::mTreeItem* grp = ensureMotionGroupItem(m_lastTreeModel, modelID, parentType);
                if (!grp)
                {
                    m_inTreeUpdate = false;
                    return;
                }
                auto* childItem = makeItem(modelID, childType, wantedName, id, wantedIcon, wantedStatus);
                if (childType == MxFunctions::Motion_ScenarioChildItem)
                    childItem->setCaseID(id);
                m_lastTreeModel->appendChildren(grp, childItem);
                if (childType == MxFunctions::Motion_ScenarioChildItem)
                    appendScenarioLeavesIfMissing(m_lastTreeModel, modelID, id, childItem);
                refreshAllMotionTreeStates(m_lastTreeModel, modelID, rec.extDoc);
                m_inTreeUpdate = false;

                expandTreeItemInView(m_lastTreeView, m_lastTreeModel, grp);
                if (childType == MxFunctions::Motion_ScenarioChildItem)
                    expandTreeItemInView(m_lastTreeView, m_lastTreeModel, childItem);
                selectTreeItemInView(m_lastTreeView, m_lastTreeModel, childItem);
            }
            else if (existingItem)
            {
                const QModelIndex srcIdx = m_lastTreeModel->indexFromItem(existingItem);
                if (srcIdx.isValid())
                {
                    m_inTreeUpdate = true;
                    if (srcIdx.data(Qt::DisplayRole).toString() != wantedName)
                        m_lastTreeModel->setData(srcIdx, wantedName, Qt::EditRole);
                    if (srcIdx.data(MechPreData::Roles::Icon2Role).toString() != wantedIcon)
                        m_lastTreeModel->setData(srcIdx, wantedIcon, MechPreData::Roles::Icon2Role);
                    if (srcIdx.data(MechPreData::Roles::StatusRole).toInt() != wantedStatus)
                        m_lastTreeModel->setData(srcIdx, wantedStatus, MechPreData::Roles::StatusRole);
                    refreshAllMotionTreeStates(m_lastTreeModel, modelID, rec.extDoc);
                    m_inTreeUpdate = false;
                }
            }
        }

        // 对齐原版 mTreeView::slot_updateMotionBodyTreeBatch：批量追加运动体节点并单次选中末尾节点
        void syncBodyBatchTreeItems(const QVector<int>& ids)
        {
            if (!m_lastTreeModel || ids.isEmpty() || QCoreApplication::closingDown())
                return;
            const int modelID = activeTreeModelId();
            ModelData::mModelData* md = lookupModelById(modelID);
            if (!md)
                return;

            auto& rec = MotionModelStore::instance().ensure(modelID);
            syncRecordToDocument(md, rec);

            m_inTreeUpdate = true;
            MechPreData::mTreeItem* grp = ensureMotionGroupItem(m_lastTreeModel, modelID, MxFunctions::Motion_MovingBodyParentItem);
            if (!grp)
            {
                m_inTreeUpdate = false;
                return;
            }

            QVector<MechPreData::mTreeItem*> newChildren;
            MechPreData::mTreeItem* lastItem = nullptr;
            for (int id : ids)
            {
                const QJsonObject row = rec.extDoc.entity(QStringLiteral("bodies"), id);
                if (row.isEmpty())
                    continue;
                const QString wantedName = row.value("name").toString();
                const QString wantedIcon = entityIconPath(QStringLiteral("bodies"), row);

                mItemKey itemKey;
                itemKey._modelID = modelID;
                itemKey._treeType = MxFunctions::Motion_MovingBodyChildItem;
                itemKey._phyID = id;
                if (auto* existing = m_lastTreeModel->treeItemFromKey(itemKey))
                {
                    const QModelIndex srcIdx = m_lastTreeModel->indexFromItem(existing);
                    if (srcIdx.isValid())
                    {
                        if (srcIdx.data(Qt::DisplayRole).toString() != wantedName)
                            m_lastTreeModel->setData(srcIdx, wantedName, Qt::EditRole);
                        if (srcIdx.data(MechPreData::Roles::Icon2Role).toString() != wantedIcon)
                            m_lastTreeModel->setData(srcIdx, wantedIcon, MechPreData::Roles::Icon2Role);
                    }
                    lastItem = existing;
                }
                else
                {
                    const auto st = computeMotionEntityTreeState(rec.extDoc, QStringLiteral("bodies"), row);
                    auto* childItem = makeItem(modelID, MxFunctions::Motion_MovingBodyChildItem, wantedName, id, wantedIcon, st);
                    newChildren.push_back(childItem);
                    lastItem = childItem;
                }
            }
            if (!newChildren.isEmpty())
                m_lastTreeModel->appendChildren(grp, std::move(newChildren));
            refreshAllMotionTreeStates(m_lastTreeModel, modelID, rec.extDoc);
            m_inTreeUpdate = false;

            expandTreeItemInView(m_lastTreeView, m_lastTreeModel, grp);
            if (lastItem)
                selectTreeItemInView(m_lastTreeView, m_lastTreeModel, lastItem);
        }

        void queueSubtreeRefresh()
        {
            if (m_refreshQueued)
                return;
            m_refreshQueued = true;
            QTimer::singleShot(0, this, [this] {
                m_refreshQueued = false;
                if (!m_lastTreeModel || QCoreApplication::closingDown())
                    return;
                const int targetModelId = activeTreeModelId();
                ModelData::mModelData* md = lookupModelById(targetModelId);
                if (!md)
                    return;
                populateModelTree(m_lastTreeView, m_lastTreeModel, md, targetModelId);
            });
        }

        void buildMotionSubtree(QTreeView* treeView,
                                MechPreData::mTreeModel* treeModel,
                                ModelData::mModelData* modelData,
                                int modelID,
                                MechPreData::mTreeItem* modelRoot)
        {
            auto& rec = MotionModelStore::instance().ensure(modelID);
            syncRecordToDocument(modelData, rec);
            const auto& doc = rec.extDoc;

            // 保存重建前树选中项，并在重建期间静默 selectionModel，避免移除子节点时误发空选中冲掉当前编辑面板
            QVector<mItemKey> prevSelectedKeys;
            auto* selModel = treeView ? treeView->selectionModel() : nullptr;
            auto* proxyModel = treeView ? qobject_cast<MechPreData::mTreeProxyModel*>(treeView->model()) : nullptr;
            if (selModel)
            {
                for (const QModelIndex& vIdx : selModel->selectedRows())
                {
                    const QModelIndex sIdx = proxyModel ? proxyModel->mapToSource(vIdx) : vIdx;
                    if (!sIdx.isValid())
                        continue;
                    mItemKey k;
                    k._modelID = sIdx.data(MechPreData::Roles::ModelRole).toInt();
                    k._treeType = sIdx.data(MechPreData::Roles::TypeRole).toInt();
                    k._phyID = sIdx.data(MechPreData::Roles::PhyidRole).toInt();
                    k._caseID = sIdx.data(MechPreData::Roles::CaseidRole).toInt();
                    prevSelectedKeys.push_back(k);
                }
            }
            const bool blockSel = (selModel != nullptr);
            const bool prevSelBlocked = blockSel ? selModel->blockSignals(true) : false;

            m_inTreeUpdate = true;

            // 先清理旧版可能遗留的嵌套 Motion_RootItem，统一收敛到单根“多体动力学-N”下的一级分组
            {
                mItemKey legacyRootKey;
                legacyRootKey._modelID = modelID;
                legacyRootKey._treeType = MxFunctions::Motion_RootItem;
                legacyRootKey._phyID = 0;
                if (auto* legacyRoot = treeModel->treeItemFromKey(legacyRootKey))
                    treeModel->removeTreeItem(legacyRoot);
            }

            mItemKey partKey;
            partKey._modelID = modelID;
            partKey._treeType = MxFunctions::ModelParentItem;
            partKey._phyID = 0;
            MechPreData::mTreeItem* anchor = treeModel->treeItemFromKey(partKey);

            const auto assembly=Trial::assemblyStructure(modelData,doc);
            const auto partRows=doc.root.value("geometryExchange").toObject()["parts"].toArray();
            QMap<int,QString> partNames;
            for(auto it=assembly.liveToSlot.cbegin();it!=assembly.liveToSlot.cend();++it){
                const auto name=modelData->getNameByPhyID(MxFunctions::Physical_Part,it.key());
                const auto original=partRows.at(it.value()-1).toObject()["name"].toString();
                partNames.insert(it.value(),Trial::assemblyPartTitle(name.trimmed().isEmpty()?original:name));
            }
            partNames=MxMateJoints::distinctLabels(partNames);
            const auto datumNames=MxMateJoints::objectLabels(doc.root.value("assemblyDatums").toArray(),"装配基准");
            for (const auto& sp : motionGroupSpecs())
            {
                QVector<MechPreData::mTreeItem*> children;
                QMap<MechPreData::mTreeItem*,QVector<MechPreData::mTreeItem*>> mateRoles;
                if(sp.parentType==ExtTree_AssemblyParent){
                    const auto& tree=assembly;
                    if(tree.liveToSlot.size()>=2){
                        const auto rows=doc.root.value("assemblyOffsets").toArray();
                        QMap<int,MechPreData::mTreeItem*> groups;
                        for(auto i=tree.branches.cbegin();i!=tree.branches.cend();++i)
                            groups[i.key()]=makeItem(modelID,ExtTree_AssemblyGroup,
                                Trial::assemblyPartTitle(i->title,"子装配")+QString("（%1 件）").arg(i->leaves.size()),i.key(),iconResPath(sp.iconRel));
                        auto append=[&](int parent,MechPreData::mTreeItem* item){
                            if(auto* group=groups.value(parent))mateRoles[group].append(item);
                            else children.append(item);
                        };
                        for(auto i=tree.branches.cbegin();i!=tree.branches.cend();++i)
                            append(i->parent,groups.value(i.key()));
                        for(auto i=tree.liveToSlot.cbegin();i!=tree.liveToSlot.cend();++i){
                            const bool fixed=Trial::fixedInstance(rows,i.value());
                            const auto title=partNames.value(i.value())+(fixed?"（固定）":"");
                            append(tree.liveToGroup.value(i.key()),makeItem(modelID,ExtTree_AssemblyPart,title,i.key(),
                                iconResPath(fixed?"Motion/FixedDeputy.png":"Motion/movingBody.png")));
                        }
                    }
                }
                if(sp.parentType==ExtTree_DatumParent) {
                    for(const auto value:doc.root.value("assemblyDatums").toArray()){
                        const auto item=value.toObject();
                        const int id=item["id"].toInt(-1);
                        if(id<0)continue;
                        children.push_back(makeItem(modelID,sp.defaultChildType,datumNames.value(id),id,iconResPath(sp.iconRel)));
                    }
                }
                if (sp.parentType==ExtTree_MateParent) {
                    const auto rows=doc.root.value("assemblyOffsets").toArray();
                    const auto mateNames=MxMateJoints::objectLabels(rows,"装配配合");
                    for(auto entry:rows){
                        auto row=entry.toObject();
                        const int id=row["id"].toInt();
                        QString label=mateNames.value(id);
                        if(row["suppressed"].toBool())label+="（停用）";
                        auto* item=makeItem(modelID,sp.defaultChildType,label,id,iconResPath(sp.iconRel));
                        children.push_back(item);
                        for(int side=0;side<3;++side){
                            const QString key=side==2?"third":side?"reference":"moving";
                            const int instance=row[key].toInt();
                            const int datum=side==2?row["thirdDatum"].toInt():side?row["datum"].toInt():0;
                            if(instance<=0 && datum<=0)continue;
                            const int kind=row["type"].toInt();
                            const QString role=side==2?(kind==MxGeo::Symmetry?"对称面":"终点"):
                                kind==MxGeo::EqualSpacing?(side?"起点":"中间点"):
                                kind==MxGeo::Width?(side?"槽内面":"插入件"):
                                side?(datum?"参考基准":"参考件"):"移动件";
                            QString title=role+"  "+(datum>0?datumNames.value(datum,"装配基准"):partNames.value(instance,"零件"));
                            const int index=row[key+"Index"].toInt();
                            const int dim=row[key+"Dimension"].toInt(2);
                            if(index>0 && kind!=int(MxGeo::Fixed) && kind!=int(MxGeo::Translation))
                                title+=QString(" · %1").arg(dim==2?(row[key+"SecondIndex"].toInt()>0?"两面":"面"):dim==1?"边":"顶点");
                            if(instance>0 && Trial::fixedInstance(rows,instance))title+="（固定）";
                            mateRoles[item].append(makeItem(modelID,side==2?ExtTree_MateThird:side?ExtTree_MateReference:ExtTree_MateMoving,
                                title,id,iconResPath(datum>0?"Motion/controlInput.png":"Connector/duiqi.png")));
                        }
                    }
                }
                if (sp.parentType==ExtTree_RoadParent || sp.parentType==ExtTree_TireParent) {
                    const bool road=sp.parentType==ExtTree_RoadParent;
                    const auto section=doc.root.value("pluginExtensions").toObject()["vehicle"].toObject();
                    for(auto entry:section["entities"].toArray()){
                        const auto row=entry.toObject();
                        if(row["kind"].toInt()!=(road?2:1))continue;
                        const int id=row["id"].toInt();
                        auto label=row["name"].toString();
                        if(!row["enabled"].toBool(true))label+="（停用）";
                        if(!Trial::vehicleVisible(doc,id))label+="（隐藏）";
                        children.push_back(makeItem(modelID,sp.defaultChildType,label,id,iconResPath(sp.iconRel)));
                    }
                }
                if (sp.parentType == MxFunctions::Motion_LiYuanParentItem)
                {
                    for (const auto& value : doc.collection("aircraftStruts")) {
                        const auto strut=value.toObject();
                        const int id=strut.value("id").toInt(-1);
                        if(id<0) continue;
                        children.push_back(makeItem(modelID,ExtTree_AircraftStrutChild,
                            strut.value("name").toString("油气支柱"),id,iconResPath("Motion/conn_spring_point.svg")));
                    }
                }
                if (sp.parentType == ExtTree_RefGeomParent)
                {
                    const auto ref = doc.root.value("motionReferenceGeometry").toArray();
                    for (int j = 0; j < ref.size(); ++j)
                    {
                        const auto item = ref.at(j).toObject();
                        const auto label = item.value("name").toString() + (item.value("visible").toBool(true) ? QString() : QStringLiteral("（隐藏）"));
                        children.push_back(makeItem(modelID, ExtTree_RefGeomChild, label, j + 1,
                            iconResPath(item.value("kind") == "Sweep" ? "post/animation.png" : "BrowserTree/motion_curveChildItem.png")));
                    }
                }
                for (const QString& col : sp.collections)
                {
                    int actualChildType = sp.defaultChildType;
                    if (col == QLatin1String("importedMnfBodies")) actualChildType = ExtTree_MnfFlexChild;
                    else if (col == QLatin1String("bodyDrives")) actualChildType = ExtTree_BodyDriveChild;
                    else if (col == QLatin1String("softStops")) actualChildType = ExtTree_SoftStopChild;
                    else if (col == QLatin1String("tensionCables")) actualChildType = ExtTree_TensionCableChild;
                    else if (col == QLatin1String("flexibleCables")) actualChildType = ExtTree_FlexibleCableChild;
                    else if (col == QLatin1String("pulleyCables")) actualChildType = ExtTree_PulleyCableChild;

                    const auto rows = doc.collection(col);
                    const auto names = MxMateJoints::objectLabels(rows, QStringLiteral("未命名"));
                    for (const auto& v : rows)
                    {
                        const auto row = v.toObject();
                        const int id = row.value("id").toInt(-1);
                        if (id < 0)
                            continue;
                        const auto st = computeMotionEntityTreeState(doc, col, row);
                        children.push_back(makeItem(modelID, actualChildType, names.value(id), id, entityIconPath(col, row), st));
                    }
                }

                mItemKey gk;
                gk._modelID = modelID;
                gk._treeType = sp.parentType;
                gk._phyID = 0;
                MechPreData::mTreeItem* grp = treeModel->treeItemFromKey(gk);

                const bool firstAssembly=sp.parentType==ExtTree_AssemblyParent && !grp;
                if (!sp.alwaysShow && children.isEmpty())
                {
                    if (grp)
                        treeModel->removeTreeItem(grp);
                    continue;
                }

                if (!grp)
                {
                    grp = makeItem(modelID, sp.parentType, QString::fromUtf8(sp.title), 0, iconResPath(sp.iconRel));
                    treeModel->insertChildren(modelRoot, grp, anchor);
                }
                else
                {
                    treeModel->removeTreeChildrenItem(grp);
                }
                anchor = grp;

                if (!children.isEmpty())
                {
                    auto pending=children;
                    treeModel->appendChildren(grp, std::move(children));
                    for(int i=0;!mateRoles.isEmpty() && i<pending.size();++i){
                        auto* item=pending.at(i);
                        if(!mateRoles.contains(item))continue;
                        auto nested=mateRoles.take(item);pending+=nested;
                        treeModel->appendChildren(item,std::move(nested));
                    }
                    if(sp.parentType!=ExtTree_AssemblyParent || firstAssembly)
                        expandTreeItemInView(treeView, treeModel, grp);
                    if(firstAssembly && assembly.liveToSlot.size()<=8 && assembly.branches.size()==1)
                        expandTreeItemInView(treeView,treeModel,pending.first());
                }
            }

            // 求解方案（常驻一级分组）及其动画回放 / 结果曲线 / 载荷与工况导出子节点
            mItemKey scenKey;
            scenKey._modelID = modelID;
            scenKey._treeType = MxFunctions::Motion_ScenarioParentItem;
            scenKey._phyID = 0;
            MechPreData::mTreeItem* scenGroup = treeModel->treeItemFromKey(scenKey);
            if (!scenGroup)
            {
                scenGroup = makeItem(modelID, MxFunctions::Motion_ScenarioParentItem, QStringLiteral("求解方案"), 0,
                                     iconResPath("BrowserTree/motion_solveParentItem.png"));
                treeModel->insertChildren(modelRoot, scenGroup, anchor);
            }
            else
            {
                treeModel->removeTreeChildrenItem(scenGroup);
            }

            int actionKey=0;
            for (const auto& v : doc.collection("scenarios"))
            {
                const auto row = v.toObject();
                const int sid = row.value("id").toInt(-1);
                if (sid < 0)
                    continue;
                const auto st = computeMotionEntityTreeState(doc, QStringLiteral("scenarios"), row);
                auto* scenItem = makeItem(modelID, MxFunctions::Motion_ScenarioChildItem, row.value("name").toString(), sid,
                                          iconResPath("BrowserTree/motion_solveParentItem.png"), st);
                scenItem->setCaseID(sid);
                treeModel->appendChildren(scenGroup, scenItem);
                for(auto a:row.value("actionSequence").toArray()){
                    const auto action=a.toObject();
                    const QString name=action["name"].toString(QString("动作 %1").arg(action["id"].toInt()));
                    auto* item=makeItem(modelID,ExtTree_ActionChild,name,++actionKey,iconResPath("Motion/controlCalculation.png"));
                    item->setCaseID(sid);treeModel->appendChildren(scenItem,item);
                }
                appendScenarioLeavesIfMissing(treeModel, modelID, sid, scenItem);
                expandTreeItemInView(treeView, treeModel, scenItem);
            }
            refreshAllMotionTreeStates(treeModel, modelID, doc);
            if (!doc.collection("scenarios").isEmpty())
                expandTreeItemInView(treeView, treeModel, scenGroup);
            expandTreeItemInView(treeView, treeModel, modelRoot);

            m_inTreeUpdate = false;

            if (selModel)
            {
                for (const mItemKey& k : prevSelectedKeys)
                {
                    if (auto* restored = treeModel->treeItemFromKey(k))
                    {
                        const QModelIndex sIdx = treeModel->indexFromItem(restored);
                        const QModelIndex vIdx = proxyModel ? proxyModel->mapFromSource(sIdx) : sIdx;
                        if (vIdx.isValid())
                        {
                            selModel->setCurrentIndex(vIdx, QItemSelectionModel::NoUpdate);
                            selModel->select(vIdx, QItemSelectionModel::Select | QItemSelectionModel::Rows);
                        }
                    }
                }
                if (blockSel)
                    selModel->blockSignals(prevSelBlocked);
            }
        }

        static QString makeUniqueExtendedCopyName(const MotionOcc::NativeMotionDocument& doc,
                                                  const QString& col,
                                                  const QString& srcName)
        {
            QSet<QString> used;
            for (const auto& v : doc.collection(col))
                used.insert(v.toObject().value("name").toString().trimmed());

            QString base = srcName.trimmed();
            const QRegularExpression tailRe(QStringLiteral("^(.*)_(\\d+)$"));
            const auto m = tailRe.match(base);
            if (m.hasMatch())
                base = m.captured(1);
            if (base.isEmpty())
                base = col;

            int idx = 1;
            QString cand;
            do
            {
                cand = QStringLiteral("%1_%2").arg(base).arg(idx++);
            } while (used.contains(cand));
            return cand;
        }

        static void cleanDanglingExtendedReferences(MotionOcc::NativeMotionDocument& doc,
                                                    const QString& deletedCol,
                                                    int deletedId)
        {
            if (deletedId < 0)
                return;

            auto clearRefFields = [&](const QString& targetCol, const QStringList& keys, bool clearJointBindingKey = false) {
                QJsonArray arr = doc.collection(targetCol);
                bool changed = false;
                for (int i = 0; i < arr.size(); ++i)
                {
                    QJsonObject row = arr[i].toObject();
                    bool rowChanged = false;
                    for (const QString& k : keys)
                    {
                        if (row.value(k).toInt(-1) == deletedId)
                        {
                            row.insert(k, -1);
                            if (targetCol == QLatin1String("importedMnfBodies") && k == QLatin1String("targetBodyId"))
                                row.insert("enabled", false);
                            rowChanged = true;
                        }
                    }
                    if (clearJointBindingKey && row.contains("jointBindings"))
                    {
                        QJsonObject jb = row.value("jointBindings").toObject();
                        const QString kStr = QString::number(deletedId);
                        if (jb.contains(kStr))
                        {
                            jb.remove(kStr);
                            row.insert("jointBindings", jb);
                            rowChanged = true;
                        }
                    }
                    if (rowChanged)
                    {
                        arr[i] = row;
                        changed = true;
                    }
                }
                if (changed)
                {
                    QJsonObject mdObj = doc.root.value("motionData").toObject();
                    mdObj.insert(targetCol, arr);
                    doc.root.insert("motionData", mdObj);
                }
            };

            if (deletedCol == QLatin1String("bodies"))
            {
                clearRefFields(QStringLiteral("bodyDrives"), {QStringLiteral("targetBodyId"), QStringLiteral("referenceBodyId")});
                clearRefFields(QStringLiteral("softStops"), {QStringLiteral("bodyIId"), QStringLiteral("bodyJId")});
                MotionOcc::clearUnusedCableBindings(doc,deletedId);
                clearRefFields(QStringLiteral("importedMnfBodies"), {QStringLiteral("targetBodyId")});
                clearRefFields(QStringLiteral("hydraulicCylinders"), {QStringLiteral("bodyIId"), QStringLiteral("bodyJId")});
                clearRefFields(QStringLiteral("ehaActuators"), {QStringLiteral("bodyIId"), QStringLiteral("bodyJId")});
                clearRefFields(QStringLiteral("emaActuators"), {QStringLiteral("bodyIId"), QStringLiteral("bodyJId")});
            }
            else if (deletedCol == QLatin1String("joints"))
            {
                clearRefFields(QStringLiteral("importedMnfBodies"), {}, true);
                clearRefFields(QStringLiteral("hydraulicCylinders"), {QStringLiteral("targetJointId")});
                clearRefFields(QStringLiteral("hydraulicMotors"), {QStringLiteral("targetJointId")});
                clearRefFields(QStringLiteral("electricMotors"), {QStringLiteral("targetJointId")});
                clearRefFields(QStringLiteral("ehaActuators"), {QStringLiteral("targetJointId")});
                clearRefFields(QStringLiteral("emaActuators"), {QStringLiteral("targetJointId")});
            }
            else if (deletedCol == QLatin1String("hydraulicNodes"))
            {
                clearRefFields(QStringLiteral("hydraulicCylinders"), {QStringLiteral("portANodeId"), QStringLiteral("portBNodeId")});
                clearRefFields(QStringLiteral("hydraulicMotors"), {QStringLiteral("portANodeId"), QStringLiteral("portBNodeId")});
                clearRefFields(QStringLiteral("hydraulicComponents"),
                               {QStringLiteral("suctionNodeId"), QStringLiteral("deliveryNodeId"),
                                QStringLiteral("portPNodeId"), QStringLiteral("portTNodeId"),
                                QStringLiteral("portANodeId"), QStringLiteral("portBNodeId"),
                                QStringLiteral("inletNodeId"), QStringLiteral("outletNodeId"),
                                QStringLiteral("nodeId"), QStringLiteral("targetNodeId")});
            }
            else if (deletedCol == QLatin1String("powerSupplies"))
            {
                clearRefFields(QStringLiteral("inverters"), {QStringLiteral("supplyId")});
                clearRefFields(QStringLiteral("ehaActuators"), {QStringLiteral("supplyId")});
                clearRefFields(QStringLiteral("emaActuators"), {QStringLiteral("supplyId")});
            }
            else if (deletedCol == QLatin1String("inverters"))
            {
                clearRefFields(QStringLiteral("electricMotors"), {QStringLiteral("inverterId")});
            }
            else if (deletedCol == QLatin1String("hydraulicCylinders") || deletedCol == QLatin1String("hydraulicMotors"))
            {
                clearRefFields(QStringLiteral("hydraulicComponents"), {QStringLiteral("actuatorId")});
            }
            else if (deletedCol == QLatin1String("controlInputs"))
            {
                clearRefFields(QStringLiteral("hydraulicCylinders"), {QStringLiteral("valveInputId")});
                clearRefFields(QStringLiteral("hydraulicMotors"), {QStringLiteral("valveInputId")});
                clearRefFields(QStringLiteral("hydraulicComponents"), {QStringLiteral("commandInputId")});
                clearRefFields(QStringLiteral("inverters"), {QStringLiteral("commandInputId")});
                clearRefFields(QStringLiteral("electricMotors"), {QStringLiteral("commandInputId")});
                clearRefFields(QStringLiteral("ehaActuators"), {QStringLiteral("commandInputId")});
                clearRefFields(QStringLiteral("emaActuators"), {QStringLiteral("commandInputId")});
            }
            else if (deletedCol == QLatin1String("sensors"))
            {
                clearRefFields(QStringLiteral("electricMotors"), {QStringLiteral("feedbackSensorId")});
                clearRefFields(QStringLiteral("ehaActuators"), {QStringLiteral("feedbackSensorId")});
                clearRefFields(QStringLiteral("emaActuators"), {QStringLiteral("feedbackSensorId")});
            }
        }

        static int childTreeTypeForCollection(const QString& col, int fallbackChildType)
        {
            if (col == QLatin1String("importedMnfBodies")) return ExtTree_MnfFlexChild;
            if (col == QLatin1String("bodyDrives")) return ExtTree_BodyDriveChild;
            if (col == QLatin1String("softStops")) return ExtTree_SoftStopChild;
            if (col == QLatin1String("tensionCables")) return ExtTree_TensionCableChild;
            if (col == QLatin1String("flexibleCables")) return ExtTree_FlexibleCableChild;
            if (col == QLatin1String("pulleyCables")) return ExtTree_PulleyCableChild;
            return fallbackChildType;
        }

        static MechMainWindow::mUiMenu* createStyledSubMenu(QMenu* parentMenu, const char* iconPath, const QString& title)
        {
            auto* sub = new MechMainWindow::mUiMenu(title, parentMenu);
            if (iconPath && *iconPath)
                sub->setIcon(iconRes(iconPath));
            MechMainWindow::ThemeManager::applyMenuStyle(sub);
            return sub;
        }

        static QAction* bindMenuAction(QMenu* target, const char* iconPath, const QString& text, std::function<void()> fn)
        {
            QAction* a = target->addAction((iconPath && *iconPath) ? iconRes(iconPath) : QIcon(), text);
            QObject::connect(a, &QAction::triggered, target, std::move(fn));
            return a;
        }

        static void appendAllJointActions(QMenu* target, bool withNewPrefix)
        {
            auto* hub = MotionPanelHub::instance();
            const auto fmt = [withNewPrefix](const QString& base) {
                return withNewPrefix ? QStringLiteral("新建%1…").arg(base) : base;
            };
            bindMenuAction(target, "Motion/joint_smart_assembly.svg", QStringLiteral("智能建立运动副…"), [hub] { hub->openAssemblyJointPanel(); });
            target->addSeparator();
            // 11 种基本运动副（与功能区“运动副与约束 -> 基本运动副”严格对齐）
            bindMenuAction(target, "Motion/joint_revolute.svg",      fmt(QStringLiteral("旋转副")), [hub] { hub->openNewJoint(MxFunctions::JointType::Revolute); });
            bindMenuAction(target, "Motion/joint_prismatic.svg",     fmt(QStringLiteral("移动副")), [hub] { hub->openNewJoint(MxFunctions::JointType::Translational); });
            bindMenuAction(target, "Motion/joint_cylindrical.svg",   fmt(QStringLiteral("柱面副")), [hub] { hub->openNewJoint(MxFunctions::JointType::Cylindrical); });
            bindMenuAction(target, "Motion/joint_spherical.svg",     fmt(QStringLiteral("球面副")), [hub] { hub->openNewJoint(MxFunctions::JointType::Spherical); });
            bindMenuAction(target, "Motion/joint_fixed.svg",         fmt(QStringLiteral("固定副")), [hub] { hub->openNewJoint(MxFunctions::JointType::Fixed); });
            bindMenuAction(target, "Motion/joint_universal.svg",     fmt(QStringLiteral("万向节")), [hub] { hub->openNewJoint(MxFunctions::JointType::Universal); });
            bindMenuAction(target, "Motion/joint_cv.svg",            fmt(QStringLiteral("恒速副")), [hub] { hub->openNewJoint(MxFunctions::JointType::ConstantVelocity); });
            bindMenuAction(target, "Motion/joint_screw.svg",         fmt(QStringLiteral("螺纹副")), [hub] { hub->openNewJoint(MxFunctions::JointType::Screw); });
            bindMenuAction(target, "Motion/joint_planar.svg",        fmt(QStringLiteral("平面副")), [hub] { hub->openNewJoint(MxFunctions::JointType::Planar); });
            bindMenuAction(target, "Motion/joint_pointLine.svg",     fmt(QStringLiteral("点线副")), [hub] { hub->openNewJoint(MxFunctions::JointType::PointLine); });
            bindMenuAction(target, "Motion/joint_pointPlane.svg",    fmt(QStringLiteral("点面副")), [hub] { hub->openNewJoint(MxFunctions::JointType::PointPlane); });
            target->addSeparator();
            // 6 种几何与姿态约束（与功能区“运动副与约束 -> 几何约束”严格对齐）
            bindMenuAction(target, "Motion/joint_pointOnSurface.svg", fmt(QStringLiteral("点在面上副")), [hub] { hub->openNewJoint(MxFunctions::JointType::PointOnSurface); });
            bindMenuAction(target, "Motion/joint_pointOnCurve.svg",   fmt(QStringLiteral("点在线上副")), [hub] { hub->openNewJoint(MxFunctions::JointType::PointOnCurve); });
            bindMenuAction(target, "Motion/joint_curveOnCurve.svg",   fmt(QStringLiteral("线在线上副")), [hub] { hub->openNewJoint(MxFunctions::JointType::CurveOnCurve); });
            bindMenuAction(target, "Motion/joint_parallel.svg",       fmt(QStringLiteral("平行约束")),   [hub] { hub->openNewJoint(MxFunctions::JointType::Parallel); });
            bindMenuAction(target, "Motion/joint_perpendicular.svg",  fmt(QStringLiteral("垂直约束")),   [hub] { hub->openNewJoint(MxFunctions::JointType::Perpendicular); });
            bindMenuAction(target, "Motion/joint_direction.svg",      fmt(QStringLiteral("方向约束")),   [hub] { hub->openNewJoint(MxFunctions::JointType::Direction); });
        }

        static void appendAllCouplingActions(QMenu* target, bool withNewPrefix)
        {
            auto* hub = MotionPanelHub::instance();
            const auto fmt = [withNewPrefix](const QString& base) {
                return withNewPrefix ? QStringLiteral("新建%1…").arg(base) : base;
            };
            bindMenuAction(target, "Motion/coupling_gear.svg",     fmt(QStringLiteral("齿轮副")),     [hub] { hub->openNewCoupling(MxFunctions::CouplingType::Gear); });
            bindMenuAction(target, "Motion/coupling_gearRack.svg", fmt(QStringLiteral("齿轮齿条副")), [hub] { hub->openNewCoupling(MxFunctions::CouplingType::GearRack); });
            bindMenuAction(target, "Motion/coupling_cable.svg",    fmt(QStringLiteral("线缆副")),     [hub] { hub->openNewCoupling(MxFunctions::CouplingType::Cable); });
        }

        static void appendAllDriveActions(QMenu* target, bool includeJointDrives, bool withNewPrefix)
        {
            auto* hub = MotionPanelHub::instance();
            const auto fmt = [withNewPrefix](const QString& base) {
                return withNewPrefix ? QStringLiteral("新建%1…").arg(base) : base;
            };
            if (includeJointDrives)
            {
                bindMenuAction(target, "Motion/drive.png",              fmt(QStringLiteral("关节位置驱动")),   [hub] { hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Position); });
                bindMenuAction(target, "Motion/sensor_velocity.png",    fmt(QStringLiteral("关节速度驱动")),   [hub] { hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Velocity); });
                bindMenuAction(target, "Motion/load_vector_torque.svg", fmt(QStringLiteral("关节力/力矩驱动")), [hub] { hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Force); });
                target->addSeparator();
            }
            const QString bodyPrefix = includeJointDrives ? QStringLiteral("运动体") : QString();
            bindMenuAction(target, "Motion/joint_prismatic.svg", fmt(bodyPrefix + QStringLiteral("平移位移驱动")),     [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("LinearPosition")); });
            bindMenuAction(target, "Motion/direction.png",       fmt(bodyPrefix + QStringLiteral("线速度驱动")),       [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("LinearSpeed")); });
            bindMenuAction(target, "Motion/joint_revolute.svg",  fmt(bodyPrefix + QStringLiteral("转角驱动")),         [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("RotationAngle")); });
            bindMenuAction(target, "Motion/rotaryJoint.png",     fmt(bodyPrefix + QStringLiteral("角速度驱动")),       [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("RotationSpeed")); });
            bindMenuAction(target, "Motion/parallel.png",        fmt(bodyPrefix + QStringLiteral("六自由度位姿驱动")), [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("Pose")); });
        }

        static void appendAllSpringActions(QMenu* target, bool withNewPrefix)
        {
            auto* hub = MotionPanelHub::instance();
            const auto fmt = [withNewPrefix](const QString& base) {
                return withNewPrefix ? QStringLiteral("新建%1…").arg(base) : base;
            };
            bindMenuAction(target, "Motion/conn_spring_point.svg",   fmt(QStringLiteral("体点弹簧")), [hub] { hub->openNewSpring(MechMotionData::SpringType::BodyPoint); });
            bindMenuAction(target, "Motion/conn_spring_axial.svg",   fmt(QStringLiteral("拉压弹簧")), [hub] { hub->openNewSpring(MechMotionData::SpringType::Translational); });
            bindMenuAction(target, "Motion/conn_spring_torsion.svg", fmt(QStringLiteral("扭转弹簧")), [hub] { hub->openNewSpring(MechMotionData::SpringType::Torsional); });
        }

        static void appendAllForceAndConnActions(QMenu* target, bool withNewPrefix, bool includeSpringsAndContact)
        {
            auto* hub = MotionPanelHub::instance();
            const auto fmt = [withNewPrefix](const QString& base) {
                return withNewPrefix ? QStringLiteral("新建%1…").arg(base) : base;
            };
            if (includeSpringsAndContact)
            {
                appendAllSpringActions(target, withNewPrefix);
                target->addSeparator();
            }
            bindMenuAction(target, "Motion/load_custom.svg", fmt(QStringLiteral("自定义力")), [hub] { hub->openCustomForce(); });
            // 6 种加载力/力矩（矢量力、矢量力矩、三点力、三点力矩、标量力、标量力矩）
            bindMenuAction(target, "Motion/load_vector_force.svg",  fmt(QStringLiteral("矢量力")),   [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::Force); });
            bindMenuAction(target, "Motion/load_vector_torque.svg", fmt(QStringLiteral("矢量力矩")), [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::Torque); });
            bindMenuAction(target, "Motion/load_tri_force.svg",     fmt(QStringLiteral("三点力")),   [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::TriForce); });
            bindMenuAction(target, "Motion/load_tri_torque.svg",    fmt(QStringLiteral("三点力矩")), [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::TriTorque); });
            bindMenuAction(target, "Motion/load_scalar_force.svg",  fmt(QStringLiteral("标量力")),   [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::ScalarForce); });
            bindMenuAction(target, "Motion/load_scalar_torque.svg", fmt(QStringLiteral("标量力矩")), [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::ScalarTorque); });
            target->addSeparator();
            // 柔性衬套与单边连接力元
            bindMenuAction(target, "Motion/conn_bushing.svg",       fmt(QStringLiteral("衬套力")),   [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::Bushing); });
            bindMenuAction(target, "Motion/conn_soft_stop.svg",     fmt(QStringLiteral("单边止挡")), [hub] { hub->openNewExtendedEntity(QStringLiteral("softStops")); });
            bindMenuAction(target, "Motion/conn_tension_cable.svg", fmt(QStringLiteral("只拉绳索")), [hub] { hub->openNewExtendedEntity(QStringLiteral("tensionCables")); });
            bindMenuAction(target, "Motion/conn_flexible_cable.svg",          fmt(QStringLiteral("柔性线缆")), [hub] { hub->openNewExtendedEntity(QStringLiteral("flexibleCables")); });
            bindMenuAction(target, "Motion/conn_pulley_cable.svg",     fmt(QStringLiteral("滑轮拉索")), [hub] { hub->openNewExtendedEntity(QStringLiteral("pulleyCables")); });
            if (includeSpringsAndContact)
            {
                target->addSeparator();
                bindMenuAction(target, "Motion/load_contact.svg",       fmt(QStringLiteral("接触力")), [hub] { hub->openNewContact(); });
                bindMenuAction(target, "Motion/load_contact_batch.svg", QStringLiteral("批量创建接触…"), [hub] { hub->openBatchContactPanel(); });
            }
        }

        static void appendAllSensorActions(QMenu* target, bool withNewPrefix)
        {
            auto* hub = MotionPanelHub::instance();
            const auto fmt = [withNewPrefix](const QString& base) {
                return withNewPrefix ? QStringLiteral("新建%1…").arg(base) : base;
            };
            bindMenuAction(target, "Motion/sensor_displacement.png",   fmt(QStringLiteral("体位移测量")),   [hub] { hub->openNewSensor(MechMotionData::SensorType::BodyDisplacement); });
            bindMenuAction(target, "Motion/sensor_velocity.png",       fmt(QStringLiteral("体速度测量")),   [hub] { hub->openNewSensor(MechMotionData::SensorType::BodyVelocity); });
            bindMenuAction(target, "Motion/sensor_acceleration.png",   fmt(QStringLiteral("体加速度测量")), [hub] { hub->openNewSensor(MechMotionData::SensorType::BodyAcceleration); });
            bindMenuAction(target, "Motion/sensor_jointReaction.png",  fmt(QStringLiteral("关节反力测量")), [hub] { hub->openNewSensor(MechMotionData::SensorType::JointReaction); });
            bindMenuAction(target, "Motion/sensor_driveActuation.png", fmt(QStringLiteral("驱动输出测量")), [hub] { hub->openNewSensor(MechMotionData::SensorType::DriveActuation); });
            bindMenuAction(target, "Motion/sensor_distance.png",       fmt(QStringLiteral("距离测量")),     [hub] { hub->openNewSensor(MechMotionData::SensorType::Distance); });
            bindMenuAction(target, "Motion/sensor_angle.png",          fmt(QStringLiteral("角度测量")),     [hub] { hub->openNewSensor(MechMotionData::SensorType::Angle); });
            bindMenuAction(target, "Motion/controlCalculation.png", fmt(QStringLiteral("元件输出")), [hub] { hub->openNewSensor(MechMotionData::SensorType::Output); });
            bindMenuAction(target, "BrowserTree/motion_curveChildItem.png", fmt(QStringLiteral("自定义测量")), [hub] { hub->openNewSensor(MechMotionData::SensorType::Expression); });
        }

        static void appendAllHydraulicComponentActions(QMenu* target, bool withNewPrefix)
        {
            auto* hub = MotionPanelHub::instance();
            const auto fmt = [withNewPrefix](const QString& base) {
                return withNewPrefix ? QStringLiteral("新建%1…").arg(base) : base;
            };
            bindMenuAction(target, "Motion/mp_hyd_pump.svg",        fmt(QStringLiteral("液压泵")),   [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("Pump")); });
            bindMenuAction(target, "Motion/mp_hyd_flow_source.svg", fmt(QStringLiteral("流量源")),   [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("FlowSource")); });
            target->addSeparator();
            bindMenuAction(target, "Motion/mp_valve_directional.svg", fmt(QStringLiteral("换向阀")), [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("DirectionalValve")); });
            bindMenuAction(target, "Motion/mp_valve_servo.svg",       fmt(QStringLiteral("伺服阀")), [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("ServoValve")); });
            bindMenuAction(target, "Motion/mp_valve_relief.svg",      fmt(QStringLiteral("溢流阀")), [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("ReliefValve")); });
            bindMenuAction(target, "Motion/mp_valve_reducing.svg",    fmt(QStringLiteral("减压阀")), [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("PressureReducingValve")); });
            bindMenuAction(target, "Motion/mp_valve_check.svg",       fmt(QStringLiteral("单向阀")), [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("CheckValve")); });
            bindMenuAction(target, "Motion/mp_valve_throttle.svg",    fmt(QStringLiteral("节流阀")), [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("ThrottleValve")); });
            bindMenuAction(target, "Motion/mp_valve_sequence.svg",    fmt(QStringLiteral("顺序阀")), [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("SequenceValve")); });
            target->addSeparator();
            bindMenuAction(target, "Motion/mp_hyd_pipe.svg",        fmt(QStringLiteral("液压管路")), [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("Pipe")); });
            bindMenuAction(target, "Motion/mp_hyd_accumulator.svg", fmt(QStringLiteral("蓄能器")),   [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("Accumulator")); });
            bindMenuAction(target, "Motion/mp_hyd_filter.svg",      fmt(QStringLiteral("过滤器")),   [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("Filter")); });
            bindMenuAction(target, "Motion/mp_port_connection.svg", fmt(QStringLiteral("端口连接")), [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("PortConnection")); });
        }

        static void appendMultiphysicsCircuitToolActions(QMenu* target, QWidget* parentWidget)
        {
            auto* hub = MotionPanelHub::instance();
            bindMenuAction(target, "Motion/mp_schematic.svg",     QStringLiteral("打开回路原理图…"), [hub] { hub->showMultiphysicsSchematic(false); });
            bindMenuAction(target, "Motion/mp_circuit_check.svg", QStringLiteral("机电液回路检查…"), [parentWidget] { MotionSolverController::instance()->showDiagnosticsDialog(parentWidget, -1, QStringLiteral("液压回路")); });
            bindMenuAction(target, "Motion/mp_hyd_fluid.svg",     QStringLiteral("全局油液设置…"),   [hub] { hub->openHydraulicFluidPanel(); });
        }

        void populateRootCreationActions(QTreeView* treeView,
                                         QMenu* menu,
                                         QAction* beforeAction,
                                         int /*modelID*/)
        {
            auto* hub = MotionPanelHub::instance();
            const auto addTopAct = [&](const char* iconPath, const QString& text, std::function<void()> fn) {
                auto* a = new QAction((iconPath && *iconPath) ? iconRes(iconPath) : QIcon(), text, menu);
                QObject::connect(a, &QAction::triggered, menu, std::move(fn));
                if (beforeAction)
                    menu->insertAction(beforeAction, a);
                else
                    menu->addAction(a);
                return a;
            };
            const auto addTopSub = [&](MechMainWindow::mUiMenu* sub) {
                MechMainWindow::ThemeManager::applyMenuStyle(sub);
                if (beforeAction)
                    menu->insertMenu(beforeAction, sub);
                else
                    menu->addMenu(sub);
            };
            const auto addTopSep = [&] {
                if (beforeAction)
                    menu->insertSeparator(beforeAction);
                else
                    menu->addSeparator();
            };

            // 1) 体定义与柔性体
            addTopAct("Motion/movingBody.png", QStringLiteral("新建运动体…"), [hub] { hub->openNewBody(); });
            addTopAct("Motion/bodyBatch.png", QStringLiteral("批量定义运动体…"), [hub] { hub->openBodyBatch(); });
            addTopAct("xuanzequanbu.png", QStringLiteral("一键生成全部运动体"), [hub] { hub->createBodiesOneKey(false); });
            addTopAct("caotu/dian.png", QStringLiteral("新建标记点…"), [hub] { hub->openNewMarker(); });

            auto* flexSub = createStyledSubMenu(menu, "Motion/mnf.png", QStringLiteral("新建柔性体"));
            bindMenuAction(flexSub, "Motion/mnf.png",                 QStringLiteral("自动柔性体…"),       [hub] { hub->openNewAutoFlex(); });
            bindMenuAction(flexSub, "Motion/mech_electro_import.png", QStringLiteral("导入外部 MNF 柔性体…"), [hub] { hub->importMnf(); });
            flexSub->addSeparator();
            bindMenuAction(flexSub, "BrowserTree/motion_chartChildItem.png", QStringLiteral("模态检查器…"), [treeView] { inspectAutoFlexModesInteractive(treeView, -1); });
            addTopSub(flexSub);

            addTopSep();

            // 2) 运动副与约束（全部 17 种）+ 耦合副（全部 3 种）+ 驱动（全部 8 种）+ 连接与力元（全部 13 种）+ 传感与控制（全部 9 种）
            auto* jntSub = createStyledSubMenu(menu, "BrowserTree/motion_connectorParentItem.png", QStringLiteral("新建运动副与约束"));
            appendAllJointActions(jntSub, false);
            addTopSub(jntSub);

            auto* cplSub = createStyledSubMenu(menu, "BrowserTree/motion_couplingParentItem.png", QStringLiteral("新建耦合副"));
            appendAllCouplingActions(cplSub, false);
            addTopSub(cplSub);

            auto* drvSub = createStyledSubMenu(menu, "BrowserTree/motion_driveParentItem.png", QStringLiteral("新建驱动"));
            appendAllDriveActions(drvSub, true, false);
            addTopSub(drvSub);

            auto* loadSub = createStyledSubMenu(menu, "BrowserTree/motion_liYuanParentItem.png", QStringLiteral("新建连接与力元"));
            appendAllForceAndConnActions(loadSub, false, true);
            addTopSub(loadSub);

            auto* senSub = createStyledSubMenu(menu, "Motion/sensor.png", QStringLiteral("新建传感与控制"));
            appendAllSensorActions(senSub, false);
            senSub->addSeparator();
            bindMenuAction(senSub, "Motion/controlCalculation.png", QStringLiteral("PID 控制器"), [hub] { hub->openNewController(); });
            bindMenuAction(senSub, "Motion/controlInput.png",       QStringLiteral("控制输入"),   [hub] { hub->openNewControlInput(); });
            addTopSub(senSub);

            // 3) 机电液多物理场元件（全量覆盖液压执行/油源/控制阀/管路辅件/电气集成）
            auto* mpSub = createStyledSubMenu(menu, "Motion/mp_schematic.svg", QStringLiteral("新建机电液元件"));
            auto* hydActSub = createStyledSubMenu(mpSub, "Motion/mp_hyd_cylinder.svg", QStringLiteral("液压执行与节点"));
            bindMenuAction(hydActSub, "Motion/mp_hyd_cylinder.svg",        QStringLiteral("液压缸"),       [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicCylinders")); });
            bindMenuAction(hydActSub, "Motion/mp_hyd_motor.svg",           QStringLiteral("液压马达"),     [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicMotors")); });
            hydActSub->addSeparator();
            bindMenuAction(hydActSub, "Motion/mp_hyd_chamber.svg",         QStringLiteral("液压容腔节点"), [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicNodes"), QStringLiteral("Chamber")); });
            bindMenuAction(hydActSub, "Motion/mp_hyd_tank.svg",            QStringLiteral("油箱节点"),     [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicNodes"), QStringLiteral("Tank")); });
            bindMenuAction(hydActSub, "Motion/mp_hyd_pressure_source.svg", QStringLiteral("压力源节点"),   [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicNodes"), QStringLiteral("PressureSource")); });
            mpSub->addMenu(hydActSub);

            auto* hydCompSub = createStyledSubMenu(mpSub, "Motion/mp_hyd_comp_group.svg", QStringLiteral("液压泵阀与辅件"));
            appendAllHydraulicComponentActions(hydCompSub, false);
            mpSub->addMenu(hydCompSub);

            auto* elecSub = createStyledSubMenu(mpSub, "Motion/mp_elec_motor.svg", QStringLiteral("电气与集成作动"));
            bindMenuAction(elecSub, "Motion/mp_elec_motor.svg",   QStringLiteral("伺服电机"),       [hub] { hub->openNewExtendedEntity(QStringLiteral("electricMotors")); });
            bindMenuAction(elecSub, "Motion/mp_power_supply.svg", QStringLiteral("直流电源"),       [hub] { hub->openNewExtendedEntity(QStringLiteral("powerSupplies")); });
            bindMenuAction(elecSub, "Motion/mp_inverter.svg",     QStringLiteral("伺服逆变器"),     [hub] { hub->openNewExtendedEntity(QStringLiteral("inverters")); });
            elecSub->addSeparator();
            bindMenuAction(elecSub, "Motion/mp_eha_actuator.svg", QStringLiteral("电液作动器 EHA"), [hub] { hub->openNewExtendedEntity(QStringLiteral("ehaActuators")); });
            bindMenuAction(elecSub, "Motion/mp_ema_actuator.svg", QStringLiteral("机电作动器 EMA"), [hub] { hub->openNewExtendedEntity(QStringLiteral("emaActuators")); });
            elecSub->addSeparator();
            bindMenuAction(elecSub, "Motion/mech_electro_import.png", QStringLiteral("一维模型参数导入与直编…"), [hub] { hub->openElectroImport(-1); });
            bindMenuAction(elecSub, "Motion/mech_electro_export.png", QStringLiteral("MATLAB/Simulink 联合仿真导出…"), [hub] { hub->openElectroExport(-1); });
            mpSub->addMenu(elecSub);

            mpSub->addSeparator();
            appendMultiphysicsCircuitToolActions(mpSub, treeView);
            addTopSub(mpSub);

            addTopAct("Motion/mp_schematic.svg", QStringLiteral("打开机电液二维原理图…"), [hub] { hub->showMultiphysicsSchematic(false); });

            addTopSep();

            // 4) 求解、模型检查与 JSON 数据导入导出
            addTopAct("BrowserTree/motion_solveParentItem.png", QStringLiteral("新建求解方案…"), [hub] { hub->openNewScenario(); });
            addTopAct("Motion/mp_circuit_check.svg", QStringLiteral("全模型完整性检查…"), [treeView] { MotionSolverController::instance()->showDiagnosticsDialog(treeView, -1, QString()); });
            addTopSep();
            addTopAct("homepage/daoru3x.png", QStringLiteral("导入外部模型…"), [hub] { hub->importExternalModelInteractive(); });
            addTopAct("Motion/mp_circuit_check.svg", QStringLiteral("导入参数…"), [hub] { hub->editImportedDesignInteractive(); });
            addTopAct("homepage/daoru3x.png", QStringLiteral("导入运动数据 (*.motion.json)…"), [hub] { hub->importMotionJsonInteractive(); });
            addTopAct("homepage/daochu3x.png", QStringLiteral("导出运动数据 (*.motion.json)…"), [hub] { hub->exportMotionJsonInteractive(); });
        }

        void appendGroupClearAction(QTreeView* treeView, QMenu* menu, int modelID, int parentTreeType)
        {
            ModelData::mModelData* md = lookupModelById(modelID);
            if (!md || !menu)
                return;
            auto& rec = MotionModelStore::instance().ensure(modelID);
            syncRecordToDocument(md, rec);

            QString groupTitle;
            QVector<QPair<QString, int>> colAndChildTypes;
            if (parentTreeType == MxFunctions::Motion_ScenarioParentItem)
            {
                groupTitle = QStringLiteral("求解方案");
                colAndChildTypes.push_back({QStringLiteral("scenarios"), MxFunctions::Motion_ScenarioChildItem});
            }
            else if (parentTreeType == ExtTree_BodyDriveParent)
            {
                groupTitle = QStringLiteral("运动体驱动");
                colAndChildTypes.push_back({QStringLiteral("bodyDrives"), ExtTree_BodyDriveChild});
            }
            else
            {
                for (const auto& sp : motionGroupSpecs())
                {
                    if (sp.parentType == parentTreeType)
                    {
                        groupTitle = QString::fromUtf8(sp.title);
                        for (const QString& c : sp.collections)
                            colAndChildTypes.push_back({c, childTreeTypeForCollection(c, sp.defaultChildType)});
                        break;
                    }
                }
            }
            if (colAndChildTypes.isEmpty())
                return;

            int totalCount = 0;
            for (const auto& kv : colAndChildTypes)
                totalCount += rec.extDoc.collection(kv.first).size();
            if (totalCount <= 0)
                return;

            menu->addSeparator();
            bindMenuAction(menu, "BrowserTree/shanchu.png",
                           QStringLiteral("清空本组 (%1)").arg(totalCount),
                           [this, treeView, modelID, groupTitle, colAndChildTypes, totalCount] {
                               if (!qApp->property("mxmotion_silent_ui").toBool())
                               {
                                   const auto ans = MechMainWindow::mFramelessMessageBox::warning(
                                       treeView, QStringLiteral("警告"),
                                       QStringLiteral("确定删除 %1 分组下的全部 %2 个对象？").arg(groupTitle).arg(totalCount),
                                       QMessageBox::Ok | QMessageBox::Cancel,
                                       QMessageBox::Cancel);
                                   if (ans != QMessageBox::Ok && ans != QDialog::Accepted)
                                       return;
                               }
                               ModelData::mModelData* liveMd = lookupModelById(modelID);
                               if (!liveMd)
                                   return;
                               auto& liveRec = MotionModelStore::instance().ensure(modelID);
                               syncRecordToDocument(liveMd, liveRec);
                               for (const auto& kv : colAndChildTypes)
                               {
                                   std::vector<int> ids;
                                   for (const auto& v : liveRec.extDoc.collection(kv.first))
                                   {
                                       const int id = v.toObject().value("id").toInt(-1);
                                       if (id >= 0)
                                           ids.push_back(id);
                                   }
                                   if (!ids.empty())
                                       deleteTreeEntities(modelID, kv.second, kv.first, ids);
                               }
                           });
        }

        void copyTreeEntity(int modelID, int treeType, const QString& col, int phyID)
        {
            ModelData::mModelData* md = lookupModelById(modelID);
            if (!md)
                return;
            if (auto* host = MechCommon::panelHostRef())
                host->unEditInfoWindow();

            auto proxy = mxMotionModel(md);
            auto& rec = MotionModelStore::instance().ensure(modelID);
            syncRecordToDocument(md, rec);
            const QString actualCol = resolveActualEntityCollection(rec.extDoc, treeType, phyID).isEmpty()
                                          ? col
                                          : resolveActualEntityCollection(rec.extDoc, treeType, phyID);

            const auto physType = physicalTypeForTreeType(treeType);
            if (physType != MxFunctions::Physical_Error)
            {
                QJsonObject extFields = rec.extDoc.entity(actualCol, phyID);
                extFields.remove("id");
                extFields.remove("name");
                const int newId = proxy->copyPhysicalField(physType, phyID);
                if (newId >= 0)
                {
                    if (physType == MxFunctions::Physical_MotionBody)
                    {
                        // 运动体复制不共享原几何部件归属，避免两个刚体绑定同一批几何部件产生动画与质量冲突
                        proxy->getMapRelationManager().clearMotionRole(
                            MxFunctions::Physical_MotionBody, newId, MxFunctions::Physical_Part, MxFunctions::MapRelation_None);
                        rec.extDoc.bodyPartBindings.remove(newId);
                        extFields.remove("partIds");
                        extFields.remove("geoEntityNames");
                        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                            0, QStringLiteral("已复制运动体（几何部件归属未复制，请为新运动体选择部件）。"), false);
                    }
                    else if (physType == MxFunctions::Physical_MotionAutoFlex)
                    {
                        proxy->getMapRelationManager().clearMotionRole(
                            MxFunctions::Physical_MotionAutoFlex, newId, MxFunctions::Physical_MotionBody, MxFunctions::MapRelation_None);
                        extFields.remove("targetBodyId");
                        extFields.remove("attachPoints");
                        extFields.remove("attachGroups");
                        extFields.remove("attachPointPositions");
                        extFields.insert("enabled", false);
                        if (auto* copiedAf = rec.autoFlexes.getData(newId))
                        {
                            copiedAf->setEnabled(false);
                            copiedAf->setAttachPoints({});
                            auto& matMgr = md->getManager<MaterialData::mMaterialManager>(MxFunctions::Physical_Material);
                            if (auto oldMat = matMgr.getMaterialData(copiedAf->getMaterialId()))
                            {
                                const int newMatId = matMgr.createID();
                                matMgr.AddMaterialData(readBaseMaterial(writeBaseMaterial(*oldMat), newMatId));
                                copiedAf->setMaterialId(newMatId);
                                extFields.insert("materialId", newMatId);
                            }
                        }
                    }
                    syncRecordToDocument(md, rec);
                    setRecordExtensionFields(md, rec, actualCol, newId, extFields);
                    populateModelTree(m_lastTreeView, m_lastTreeModel, md, modelID);
                    mItemKey newKey;
                    newKey._modelID = modelID;
                    newKey._treeType = treeType;
                    newKey._phyID = newId;
                    if (m_lastTreeModel)
                    {
                        if (auto* copiedItem = m_lastTreeModel->treeItemFromKey(newKey))
                            selectTreeItemInView(m_lastTreeView, m_lastTreeModel, copiedItem);
                    }
                    MotionPanelHub::instance()->openEntityByCollection(actualCol, newId);
                }
            }
            else
            {
                QJsonObject copyRow = rec.extDoc.entity(actualCol, phyID);
                if (copyRow.isEmpty())
                    return;
                const int newId = nextExtendedEntityId(rec.extDoc, actualCol);
                copyRow.insert("id", newId);
                copyRow.insert("name", makeUniqueExtendedCopyName(rec.extDoc, actualCol, copyRow.value("name").toString()));
                if (actualCol == QLatin1String("importedMnfBodies"))
                {
                    copyRow.insert("targetBodyId", -1);
                    copyRow.insert("enabled", false);
                    copyRow.insert("jointBindings", QJsonObject{});
                }
                upsertExtendedEntity(md, rec, actualCol, copyRow);
                populateModelTree(m_lastTreeView, m_lastTreeModel, md, modelID);
                mItemKey newKey;
                newKey._modelID = modelID;
                newKey._treeType = treeType;
                newKey._phyID = newId;
                if (m_lastTreeModel)
                {
                    if (auto* copiedItem = m_lastTreeModel->treeItemFromKey(newKey))
                        selectTreeItemInView(m_lastTreeView, m_lastTreeModel, copiedItem);
                }
                MotionPanelHub::instance()->openEntityByCollection(actualCol, newId);
            }
        }

        void deleteTreeEntities(int modelID, int treeType, const QString& col, const std::vector<int>& phyIDs)
        {
            ModelData::mModelData* md = lookupModelById(modelID);
            if (!md || phyIDs.empty())
                return;
            if (auto* host = MechCommon::panelHostRef())
                host->unEditInfoWindow();

            auto* vm = MechPreData::mViewportModelManager::getInstance()->getViewportModel(modelID);
            if (!vm)
                vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* symbolController = (vm && vm->getPreRenderWidget()) ? vm->getPreRenderWidget()->GetSymbolController() : nullptr;

            auto proxy = mxMotionModel(md);
            auto& rec = MotionModelStore::instance().ensure(modelID);
            syncRecordToDocument(md, rec);

            for(int id:phyIDs) {
                auto source=resolveActualEntityCollection(rec.extDoc,treeType,id);
                if(source.isEmpty())source=col;
                const auto users=MotionOcc::expressionDependents(rec.extDoc,source,id);
                if(!users.isEmpty()){
                    MechMainWindow::mFramelessMessageBox::warning(m_lastTreeView,"对象仍被引用",
                        QString("请先修改以下引用，再删除对象。\n%1").arg(users.join("\n")));
                    return;
                }
            }
            const auto physType = physicalTypeForTreeType(treeType);
            for (int id : phyIDs)
            {
                const QString actualCol = resolveActualEntityCollection(rec.extDoc, treeType, id).isEmpty()
                                              ? col
                                              : resolveActualEntityCollection(rec.extDoc, treeType, id);
                if (physType != MxFunctions::Physical_Error)
                    MotionPanelHub::instance()->notifyEntityAboutToBeDestroyed(physType, id);

                if (symbolController)
                {
                    if (physType == MxFunctions::Physical_MotionJoint)
                        MechMainWindow::mMotionJointSymbolHelper::clearJointSymbol(symbolController, id);
                    else if (physType == MxFunctions::Physical_MotionCoupling)
                        MechMainWindow::mMotionJointSymbolHelper::clearCouplingSymbol(symbolController, id);
                    else if (physType == MxFunctions::Physical_MotionSpring)
                        MechMainWindow::mMotionSpringPanel::clearSpringSymbol(symbolController, id);
                    else if (physType == MxFunctions::Physical_MotionVectorForce)
                    {
                        for (const char* prefix : {"vectorForce_", "scalarForce_", "scalarTorque_", "threePointForce_", "threePointTorque_"})
                            MechMainWindow::mMotionVectorSymbolHelper::clearVectorSymbol(symbolController, QString::fromLatin1(prefix) + QString::number(id));
                    }
                }

                if (physType == MxFunctions::Physical_MotionBody)
                {
                    rec.extDoc.bodyPartBindings.remove(id);
                    // 清理自动柔性体对已删除运动体的绑定与启用状态
                    for (int fid : rec.autoFlexes.getAllIDs())
                    {
                        if (MechMainWindow::mMotionRefMap::get(
                                MxFunctions::Physical_MotionAutoFlex, fid, MxFunctions::Physical_MotionBody) == id)
                        {
                            MechMainWindow::mMotionRefMap::set(
                                MxFunctions::Physical_MotionAutoFlex, fid, MxFunctions::Physical_MotionBody, MxFunctions::MapRelation_None, -1);
                            if (auto* af = rec.autoFlexes.getData(fid))
                                af->setEnabled(false);
                        }
                    }
                    // 清理距离传感器直接持有的 bodyId 成员引用
                    for (int sid : rec.sensors.getAllIDs())
                    {
                        if (auto* distSen = dynamic_cast<MechMotionData::mMotionDistanceSensor*>(rec.sensors.getData(sid)))
                        {
                            auto ptA = distSen->getPointA();
                            if (ptA.bodyId == id)
                            {
                                ptA.bodyId = -1;
                                distSen->setPointA(ptA);
                            }
                            auto ptB = distSen->getPointB();
                            if (ptB.bodyId == id)
                            {
                                ptB.bodyId = -1;
                                distSen->setPointB(ptB);
                            }
                        }
                    }
                    cleanDanglingExtendedReferences(rec.extDoc, QStringLiteral("bodies"), id);
                }
                else if (physType == MxFunctions::Physical_MotionJoint)
                {
                    cleanDanglingExtendedReferences(rec.extDoc, QStringLiteral("joints"), id);
                }
                else if (physType == MxFunctions::Physical_MotionControlInput)
                {
                    cleanDanglingExtendedReferences(rec.extDoc, QStringLiteral("controlInputs"), id);
                }
                else if (physType == MxFunctions::Physical_MotionSensor)
                {
                    cleanDanglingExtendedReferences(rec.extDoc, QStringLiteral("sensors"), id);
                }

                int autoFlexDeletedBodyId = -1;
                if (physType == MxFunctions::Physical_MotionAutoFlex)
                {
                    autoFlexDeletedBodyId = MechMainWindow::mMotionRefMap::get(
                        MxFunctions::Physical_MotionAutoFlex, id, MxFunctions::Physical_MotionBody);
                }

                if (physType != MxFunctions::Physical_Error)
                    proxy->deleteByPhysicalType(physType, id);
                else
                {
                    if (actualCol == QLatin1String("importedMnfBodies"))
                        mMotionFlexBridge::invalidateMnfSurfacePreview(modelID, id);
                    removeExtendedEntity(md, rec, actualCol, id);
                    cleanDanglingExtendedReferences(rec.extDoc, actualCol, id);
                }

                if (physType == MxFunctions::Physical_MotionAutoFlex)
                {
                    // 删除自动柔性体后同步清理对应运动体不再被引用的底层体网格与剖分状态，防止残留导致后续剖分失败
                    mMotionFlexBridge::cleanBodyTetraMeshIfUnused(md, autoFlexDeletedBodyId);
                    QJsonObject mdObj = rec.extDoc.root.value(QStringLiteral("motionData")).toObject();
                    QJsonArray afArr = mdObj.value(QStringLiteral("autoFlexBodies")).toArray();
                    for (int ai = afArr.size() - 1; ai >= 0; --ai)
                    {
                        if (afArr[ai].toObject().value(QStringLiteral("id")).toInt(-1) == id)
                            afArr.removeAt(ai);
                    }
                    mdObj.insert(QStringLiteral("autoFlexBodies"), afArr);
                    rec.extDoc.root.insert(QStringLiteral("motionData"), mdObj);
                }

                if (physType == MxFunctions::Physical_MotionScenario)
                {
                    rec.solvedResults.erase(id);
                    rec.solvedInputs.erase(id);
                }
            }
            if (symbolController && vm && vm->getPreRenderWidget())
            {
                symbolController->UpdateAllSymbol();
                MechMainWindow::mMotionJointSymbolHelper::syncVisibleMotionSymbolsToViewport(vm->getPreRenderWidget());
                vm->getPreRenderWidget()->updatePaint();
            }
            syncRecordToDocument(md, rec);
            MotionPanelHub::instance()->refreshMultiphysicsSchematic();
            populateModelTree(m_lastTreeView, m_lastTreeModel, md, modelID);
        }

        QPointer<QTreeView> m_lastTreeView;
        QPointer<QTreeView> m_labelTree;
        QPointer<QItemSelectionModel> m_selectionHook;
        QMap<int,Trial::PartHighlight> m_assemblyHighlight;
        bool m_updatingAssemblySelection=false;
        QMetaObject::Connection m_selectionConnection;
        QPointer<MechPreData::mTreeModel> m_lastTreeModel;
        QPointer<MechPreData::mTreeModel> m_hookedTreeModel;
        QPointer<MechPreData::mTreeProxyModel> m_hookedProxyModel;
        int m_lastModelId = 0;
        bool m_refreshQueued = false;
        bool m_inTreeUpdate = false;
    };

    // =========================================================================
    // 2. 工作台菜单与生命周期模块 MotionWorkbenchModule
    // =========================================================================
    class MotionWorkbenchModule final : public QObject, public MechCommon::IWorkbenchModule
    {
    public:
        explicit MotionWorkbenchModule(MotionTreeContributor* treeContributor)
            : m_treeContributor(treeContributor)
        {
        }

        QString moduleId() const override
        {
            return QStringLiteral("MxMotion");
        }

        QString splashImagePath() const override
        {
            return QStringLiteral(":/mMainWidgets/Icon/start_Motion.png");
        }

        void onStartupFinished(const QStringList& /*startupFiles*/, bool /*pythonInitialized*/) override
        {
            disableUnitSwitchingControls();
            scheduleMotionExeSelfTestIfRequested(
                m_mainWindow,
                m_ribbonHost,
                [this](bool hideDisabled) { applyPlannedFeatureVisibility(hideDisabled); });
        }

        bool eventFilter(QObject* watched, QEvent* event) override
        {
            if (watched == m_statusUnitBtn && !m_syncingUnitBtnStyle && event)
            {
                const auto t = event->type();
                if (t == QEvent::EnabledChange || t == QEvent::StyleChange || t == QEvent::PaletteChange)
                    enforceStatusUnitButtonDisabled();
            }
            return QObject::eventFilter(watched, event);
        }

        void onMainWindowCreated(QMainWindow* mainWindow, MechMainWindow::IRibbonHost* ribbonHost) override
        {
            if (!ribbonHost)
                return;

            m_mainWindow = mainWindow;
            m_ribbonHost = ribbonHost;
            installViewNavigation(mainWindow);

            // 0) 产品窗口标题与关于弹窗品牌信息（对齐原多体工作台 MxSim.Motion V1.0 与多体专属横幅图）
            if (mainWindow && MAppConfiguration::mAppConfiguration::getInstance()->_softwareName.isEmpty())
            {
                mainWindow->setWindowTitle(QStringLiteral("MxSim.Motion V1.0"));
            }
            ribbonHost->setAboutBranding(
                QStringLiteral("关于MxSim.Motion"),
                QStringLiteral("关于MxSim.Motion"),
                QStringLiteral("产品名称:MxSim.Motion多体动力学仿真软件\n版本号:V1.0\n发布时间：2026年01月01日\n版权所有：湖南迈曦软件有限责任公司\n公司官网：https://mxcae.com/"),
                QStringLiteral("　　迈曦软件成立于2020年8月10日，是由湖南大学通过科技成果转化的一家致力于工业CAE软件开发和技术服务的国家高新技术企业、国家科技型中小企业、湖南省专精特新中小企业。公司获得中车、三一、深创投等行业龙头企业战略投资。公司推出了多款面向复杂产品分析和设计的CAE工业软件MxSim、MxDesign、MxCloud、MxEdu，形成了“仿真+设计+云服务+教育”的多层次产品体系，为我国民用和军用复杂装备产品设计提供工程计算软件支撑。\n　　MxSim.Motion多体动力学仿真软件面向航空航天、汽车工业、轨道交通、工程机械与机器人等行业复杂运动机构及多物理场系统的仿真需求，提供从刚体运动学/动力学到刚柔耦合动力学、从三维接触碰撞到机电液控协同仿真的全方位解决方案。"));

            {
                const QPixmap motionAboutPic(QStringLiteral(":/mMainWidgets/Icon/关于_Motion.png"));
                if (!motionAboutPic.isNull())
                {
                    QList<QDialog*> aboutDialogs;
                    if (auto* ribbonWidget = dynamic_cast<QWidget*>(ribbonHost))
                        aboutDialogs.append(ribbonWidget->findChildren<QDialog*>());
                    if (mainWindow)
                    {
                        for (auto* d : mainWindow->findChildren<QDialog*>())
                        {
                            if (!aboutDialogs.contains(d))
                                aboutDialogs.append(d);
                        }
                    }
                    for (auto* dlg : aboutDialogs)
                    {
                        if (!dlg || !dlg->windowTitle().contains(QStringLiteral("MxSim.Motion")))
                            continue;
                        for (auto* lbl : dlg->findChildren<QLabel*>())
                        {
                            // 跳过 mFramelessDialog 自绘标题栏内的 16x16 小图标 QLabel，精准定位顶部 600x179 横幅图控件
                            if (lbl && lbl->pixmap() && !lbl->pixmap()->isNull() && lbl->pixmap()->width() >= 200)
                            {
                                lbl->setPixmap(motionAboutPic);
                                lbl->setFixedHeight(motionAboutPic.height());
                                break;
                            }
                        }
                        for (auto* tb : dlg->findChildren<QToolButton*>())
                        {
                            if (tb && tb->text().contains(QStringLiteral("致谢信息")))
                                tb->setVisible(false);
                        }
                    }
                }
            }

            // 装配紧随几何，其余页签保留既有次序。
            m_managedMotionPages = QStringList{
                QStringLiteral("装配"),
                QStringLiteral("体定义"),
                QStringLiteral("柔性体"),
                QStringLiteral("运动副与约束"),
                QStringLiteral("驱动"),
                QStringLiteral("连接与力元"),
                QStringLiteral("传感与控制"),
                QStringLiteral("机电液"),
                QStringLiteral("求解"),
                QStringLiteral("运动结果"),
                QStringLiteral("航空"),
                QStringLiteral("线缆"),
                QStringLiteral("车辆"),
                QStringLiteral("传动"),
                QStringLiteral("机器人"),
                QStringLiteral("振动耐久"),
                QStringLiteral("设计分析"),
                QStringLiteral("自动化")
            };

            const QStringList fullPlannedTabs = buildFullPlannedTabOrder();

            // 清理历史 Settings.ini 中可能残留的非法常驻页隐藏项
            {
                QSettings settings(motionSettingsFilePath(), QSettings::IniFormat);
                const QStringList oldHidden = settings.value(QStringLiteral("menubar/hiddenResidentMenus")).toStringList();
                if (!oldHidden.isEmpty())
                {
                    QStringList cleaned;
                    for (const QString& h : oldHidden)
                    {
                        if (fullPlannedTabs.contains(h))
                            cleaned << h;
                    }
                    settings.setValue(QStringLiteral("menubar/hiddenResidentMenus"), cleaned);
                }
            }

            auto* hub = MotionPanelHub::instance();
            auto* solver = MotionSolverController::instance();

            const auto addBtn = [&](MechMainWindow::mGroupWidget* grp, const QString& text, const char* iconRel,
                                    std::function<void()> onClick, int row = -1, int col = -1, bool large = true,
                                    bool enabled = true) -> QToolButton* {
                if (!grp)
                    return nullptr;
                const QString imgPath = iconResPath(iconRel);
                const int rowSpan = (large && row >= 0) ? 2 : 1;
                QToolButton* btn = grp->addToolBtn(text, imgPath, row, col, rowSpan, 1,
                                                   large ? QSize(30, 30) : QSize(20, 20));
                if (btn && btn->icon().isNull())
                    btn->setIcon(QIcon(imgPath));
                const QString tip = enabled ? text : (text + QStringLiteral("（规划功能，暂未启用）"));
                ribbonHost->setQToolButton(btn, text, imgPath, tip,
                                           large ? Qt::ToolButtonTextUnderIcon : Qt::ToolButtonTextBesideIcon);
                btn->setObjectName(large ? QStringLiteral("narrowButton") : QStringLiteral("wideButton"));
                btn->setEnabled(enabled);
                if (!enabled)
                {
                    btn->setProperty("mxPlannedDisabled", true);
                    btn->setToolTip(tip);
                    m_plannedDisabledButtons.push_back(btn);
                }
                else if (onClick)
                {
                    QObject::connect(btn, &QToolButton::clicked, this, std::move(onClick));
                }
                return btn;
            };

            const auto addPlannedBtn = [&](MechMainWindow::mGroupWidget* grp, const QString& text, const char* iconRel,
                                           int row = -1, int col = -1, bool large = false) -> QToolButton* {
                return addBtn(grp, text, iconRel, nullptr, row, col, large, false);
            };

            const auto addPlannedGroup = [&](const QString& pageName, const QString& groupTitle, const char* iconRel,
                                             std::initializer_list<const char*> items) {
                ribbonHost->createRibbonPage(pageName);
                if (auto* grp = ribbonHost->addGroup(pageName, groupTitle))
                {
                    int idx = 0;
                    for (const char* cmd : items)
                    {
                        addPlannedBtn(grp, QString::fromUtf8(cmd), iconRel, idx % 2, idx / 2, false);
                        ++idx;
                    }
                    grp->updateLayout();
                }
            };

            // 1) 顶部“文件”菜单与“主页 / 显示 / 选择”隐式结构项精简，并将“帮助文档”重定向到多体操作手册
            const auto resolveMotionManualFile = []() -> QString {
                const QString appDir = QCoreApplication::applicationDirPath();
                const QStringList candidates{
                    QDir(appDir).filePath(QStringLiteral("../docs/MxSim_Motion_操作手册.pdf")),
                    QDir(appDir).filePath(QStringLiteral("Help/MxSim_Motion_操作手册.pdf")),
                    QDir(appDir).filePath(QStringLiteral("docs/MxSim_Motion_操作手册.pdf")),
                    QDir(appDir).filePath(QStringLiteral("../../docs/MxSim_Motion_操作手册.pdf")),
                    QDir(appDir).filePath(QStringLiteral("../docs/MxSim_Motion_操作手册.md")),
                    QDir(appDir).filePath(QStringLiteral("../../docs/MxSim_Motion_操作手册.md"))
                };
                for (const QString& cand : candidates)
                {
                    const QFileInfo fi(cand);
                    if (fi.exists() && fi.isFile())
                        return QDir::cleanPath(fi.absoluteFilePath());
                }
                return QDir::cleanPath(QDir(appDir).filePath(QStringLiteral("../docs/MxSim_Motion_操作手册.pdf")));
            };
            initAdvanced();
            if (QMenu* fileMenu = ribbonHost->fileMenu())
            {
                auto* trial = fileMenu->addAction(iconRes("Motion/controlInput.png"), QStringLiteral("试用练习..."));
                trial->setObjectName("mxTrialExercises");
                connect(trial, &QAction::triggered, this, [mainWindow] { showTrialExercises(mainWindow); });
                for (QAction* act : fileMenu->actions())
                {
                    if (!act)
                        continue;
                    const QString t = act->text().trimmed();
                    if (t == QStringLiteral("后处理"))
                    {
                        act->setVisible(false);
                    }
                    else if (t == QStringLiteral("帮助文档"))
                    {
                        QObject::disconnect(act, &QAction::triggered, nullptr, nullptr);
                        act->setToolTip(QStringLiteral("打开《MxSim.Motion V1.0 多体动力学与机电液耦合仿真软件操作手册》"));
                        act->setProperty("mxMotionManualBound", true);
                        act->setProperty("mxMotionManualPath", resolveMotionManualFile());
                        QObject::connect(act, &QAction::triggered, this, [mainWindow, resolveMotionManualFile]() {
                            const QString helpFile = resolveMotionManualFile();
                            if (!QFileInfo::exists(helpFile))
                            {
                                MechMainWindow::mFramelessMessageBox::warning(
                                    mainWindow,
                                    QStringLiteral("帮助文档"),
                                    QStringLiteral("操作手册不存在：%1").arg(helpFile));
                                return;
                            }
                            if (!QDesktopServices::openUrl(QUrl::fromLocalFile(helpFile)))
                            {
                                MechMainWindow::mFramelessMessageBox::warning(
                                    mainWindow,
                                    QStringLiteral("帮助文档"),
                                    QStringLiteral("无法打开操作手册，请检查系统 PDF 阅读器或浏览器是否可用：\n%1").arg(helpFile));
                            }
                        });
                    }
                }
            }
            if (QMenu* impMenu = ribbonHost->fileImportMenu())
            {
                for (QAction* act : impMenu->actions())
                {
                    if (!act)
                        continue;
                    const QString t = act->text().trimmed();
                    if (t == QStringLiteral("网格模型") || t == QStringLiteral("计算模型"))
                        act->setVisible(false);
                }
                impMenu->addSeparator();
                QObject::connect(impMenu->addAction(iconRes("homepage/daoru3x.png"), QStringLiteral("外部模型…")),
                                 &QAction::triggered, this, [hub] { hub->importExternalModelInteractive(); });
            QObject::connect(impMenu->addAction(iconRes("Motion/mp_circuit_check.svg"), QStringLiteral("导入参数…")),
                                 &QAction::triggered, this, [hub] { hub->editImportedDesignInteractive(); });
            QObject::connect(impMenu->addAction(iconRes("Motion/movingBody.png"), QStringLiteral("运动数据…")),
                                 &QAction::triggered, this, [hub] { hub->importMotionJsonInteractive(); });
                QObject::connect(impMenu->addAction(iconRes("post/animation.png"), QStringLiteral("运动结果文件…")),
                                 &QAction::triggered, this, [hub] { hub->importMotionResultInteractive(); });
                QObject::connect(impMenu->addAction(iconRes("Motion/mnf.png"), QStringLiteral("外部模态中性文件…")),
                                 &QAction::triggered, this, [hub] { hub->importMnf(); });
                QObject::connect(impMenu->addAction(iconRes("Motion/mnf.png"), QStringLiteral("有限元柔性体网格…")),
                                 &QAction::triggered, this, [hub] { hub->openNativeLoadExportPanel(-1); });
            }
            if (QMenu* expMenu = ribbonHost->fileExportMenu())
            {
                for (QAction* act : expMenu->actions())
                {
                    if (!act)
                        continue;
                    const QString t = act->text().trimmed();
                    if (t == QStringLiteral("网格模型") || t == QStringLiteral("计算模型"))
                        act->setVisible(false);
                }
                expMenu->addSeparator();
                QObject::connect(expMenu->addAction(iconRes("Motion/movingBody.png"), QStringLiteral("运动数据…")),
                                 &QAction::triggered, this, [hub] { hub->exportMotionJsonInteractive(); });
                QObject::connect(expMenu->addAction(iconRes("Motion/movingBody.png"), QStringLiteral("运动数据 JSON 模板与 Schema…")),
                                 &QAction::triggered, this, [] { MxMotionExt::exportMotionJsonTemplatesInteractive(); });
                QObject::connect(expMenu->addAction(iconRes("post/animation.png"), QStringLiteral("运动结果文件…")),
                                 &QAction::triggered, this, [hub] { hub->exportMotionResultInteractive(); });
                QObject::connect(expMenu->addAction(iconRes("BrowserTree/motion_solveParentItem.png"), QStringLiteral("特征载荷工况…")),
                                 &QAction::triggered, this, [hub] { hub->openNativeLoadExportPanel(); });
                QObject::connect(expMenu->addAction(iconRes("Motion/aircraftReport.png"), QStringLiteral("后处理分析报告…")),
                                 &QAction::triggered, this, [hub] { hub->exportAnalysisReportInteractive(); });
            }

            // 主页 -> 文件组：隐藏隐式后处理/计算模型/网格模型按钮，紧随几何模型后并排放置运动数据导入导出
            if (auto* homeFiles = ribbonHost->homeGroup(0))
            {
                static const QSet<QString> kHiddenHomeFileBtns{
                    QStringLiteral("后处理"),
                    QStringLiteral("导入计算模型"),
                    QStringLiteral("导出计算模型"),
                    QStringLiteral("导入网格模型"),
                    QStringLiteral("导出网格模型"),
                    QStringLiteral("测试按钮")
                };
                for (auto* btn : homeFiles->findChildren<QToolButton*>())
                {
                    if (btn && kHiddenHomeFileBtns.contains(btn->text().trimmed()))
                        btn->setVisible(false);
                }
                addBtn(homeFiles, QStringLiteral("导入运动数据"), "homepage/daoru3x.png", [hub] { hub->importMotionJsonInteractive(); }, 0, 6, false);
                addBtn(homeFiles, QStringLiteral("导出运动数据"), "homepage/daochu3x.png", [hub] { hub->exportMotionJsonInteractive(); }, 1, 6, false);
                addBtn(homeFiles, QStringLiteral("导入外部模型"), "homepage/daoru3x.png", [hub] { hub->importExternalModelInteractive(); }, 2, 6, false);
                homeFiles->updateLayout();
            }

            // 主页 -> 创建组：隐藏隐式结构“分析 / 集合 / 优化”，暂时禁用“单位”（多体暂不支持单位切换），保留“剖面”并提供多体快速建模向导
            if (auto* homeCreate = ribbonHost->homeGroup(1))
            {
                static const QSet<QString> kHiddenHomeCreateBtns{
                    QStringLiteral("分析"),
                    QStringLiteral("集合"),
                    QStringLiteral("优化")
                };
                for (auto* btn : homeCreate->findChildren<QToolButton*>())
                {
                    if (!btn)
                        continue;
                    const QString btnText = btn->text().trimmed();
                    if (kHiddenHomeCreateBtns.contains(btnText))
                    {
                        btn->setVisible(false);
                    }
                    else if (btnText == QStringLiteral("单位"))
                    {
                        if (QMenu* m = btn->menu())
                            m->setEnabled(false);
                        btn->setMenu(nullptr);
                        btn->setEnabled(false);
                        btn->setAttribute(Qt::WA_AlwaysShowToolTips, true);
                        btn->setToolTip(QStringLiteral("单位（多体模块当前暂不支持单位切换）"));
                    }
                }
                addBtn(homeCreate, QStringLiteral("快速建模向导"), "Motion/aircraftReport.png", [hub] { hub->openQuickWizardPanel(); }, 0, 4, true);
                homeCreate->updateLayout();
            }

            // 同步禁用主页与主窗口右下角状态栏的单位切换入口（状态栏在菜单栏之后挂载，需延迟 0ms 并在主题刷新时维持禁用样式）
            disableUnitSwitchingControls();
            QTimer::singleShot(0, this, [this] { disableUnitSwitchingControls(); });
            {
                QPointer<MotionWorkbenchModule> guard(this);
                MechMainWindow::ThemeManager::addDockThemeExtraApplier([guard] {
                    if (guard)
                        guard->disableUnitSwitchingControls();
                });
            }

            // 显示页：隐藏隐式有限元专属“实体化 / 编号 / 自由节点”分组，保留“视图 / 模型”显隐控制
            if (auto* dispPage = ribbonHost->createRibbonPage(QStringLiteral("显示")))
            {
                static const QSet<QString> kHiddenDisplayGroups{
                    QStringLiteral("实体化"),
                    QStringLiteral("编号"),
                    QStringLiteral("自由节点")
                };
                MechMainWindow::mGroupWidget* lastVisible = nullptr;
                for (auto* grp : dispPage->groups())
                {
                    if (!grp)
                        continue;
                    const QString gTitle = grp->m_groupTitleLabel_ ? grp->m_groupTitleLabel_->text().trimmed() : QString();
                    if (kHiddenDisplayGroups.contains(gTitle))
                    {
                        grp->setVisible(false);
                    }
                    else
                    {
                        grp->setDrawSeparator(true);
                        lastVisible = grp;
                    }
                }
                if (lastVisible)
                    lastVisible->setDrawSeparator(false);
                dispPage->updateMenuGeometry();
            }

            // 选择页：隐藏有限元“网格”选择组及“转换”组内的节点/单元转换按钮，保留纯几何与部件拾取工具
            if (auto* selPage = ribbonHost->createRibbonPage(QStringLiteral("选择")))
            {
                static const QSet<QString> kHiddenMeshExchangeBtns{
                    QStringLiteral("节点"),
                    QStringLiteral("单元边"),
                    QStringLiteral("单元面"),
                    QStringLiteral("单元")
                };
                MechMainWindow::mGroupWidget* lastVisible = nullptr;
                for (auto* grp : selPage->groups())
                {
                    if (!grp)
                        continue;
                    const QString gTitle = grp->m_groupTitleLabel_ ? grp->m_groupTitleLabel_->text().trimmed() : QString();
                    if (gTitle == QStringLiteral("网格"))
                    {
                        grp->setVisible(false);
                        continue;
                    }
                    if (gTitle == QStringLiteral("转换"))
                    {
                        for (auto* btn : grp->findChildren<QToolButton*>())
                        {
                            if (btn && kHiddenMeshExchangeBtns.contains(btn->text().trimmed()))
                                btn->setVisible(false);
                        }
                        grp->updateLayout();
                    }
                    grp->setDrawSeparator(true);
                    lastVisible = grp;
                }
                if (lastVisible)
                    lastVisible->setDrawSeparator(false);
                selPage->updateMenuGeometry();
            }

            // 立即同步主窗口已创建的初始前处理树为单根多体动力学树
            if (m_treeContributor)
                m_treeContributor->attachToMainWindowTree(mainWindow);

            // 2) 体定义页（专职刚体与参考点，消除与“柔性体”页的重复按钮）
            ribbonHost->createRibbonPage(QStringLiteral("装配"));
            if(auto* g=ribbonHost->addGroup("装配","装配配合")){
                auto* mate=addBtn(g,"装配配合","Connector/duiqi.png",[mainWindow]{openAdvanced("assembly",mainWindow);},0,0);
                mate->setObjectName("mxAssemblyPageMate");
                mate->setToolTip("点选或拖放两个特征建立配合，固定件自动作为参考件。Ctrl+Alt+A");
                installTrialEditMenu(mate,mainWindow,"assembly");
                auto* advanced=addBtn(g,"高级配合","Connector/duiqi.png",[]{Trial::startAdvancedMate();},0,4);
                advanced->setObjectName("mxAssemblyAdvanced");
                advanced->setToolTip("居中、对称、相切、槽配合、限位及刚性组合");
                auto* detect=addBtn(g,"智能识别配合","Motion/joint_smart_assembly.svg",[]{Trial::startMateRecognition();},0,1);
                detect->setObjectName("mxAssemblyRecognize");
                detect->setToolTip("查找同轴、贴合、距离、居中、对称和相切。选中候选可预览对应的面，确认后建立配合。");
                auto* snap=addBtn(g,"临时吸附","Motion/sensor_distance.png",[]{Trial::startAssemblyTool(true);},0,2);
                snap->setObjectName("mxAssemblySnap");
                snap->setToolTip("按几何特征定位，只保存位置，保留现有配合。");
                addBtn(g,"固定零件","Motion/FixedDeputy.png",[]{Trial::fixSelectedParts(true);},0,3,false);
                addBtn(g,"解除固定","Motion/movingBody.png",[]{Trial::fixSelectedParts(false);},1,3,false);
                g->updateLayout();
            }
            if(auto* g=ribbonHost->addGroup("装配","装配定位")){
                addBtn(g,"移动与旋转","geometry/旋转_小@3x-2.png",[hub]{hub->openAssemblyPlacement(true);},0,0)
                    ->setToolTip("按 W 显示指南针。拖动轴、平面或圆环进行约束试拖，中心可拖至几何特征。");
                addBtn(g,"精确移动","geometry/移动_大@3x.png",[hub]{hub->openAssemblyPlacement();},0,1);
                g->updateLayout();
            }
            if(auto* g=ribbonHost->addGroup("装配","基准与引用")){
                addBtn(g,"装配基准","Motion/controlInput.png",[mainWindow]{openAdvanced("datum",mainWindow);},0,0);
                addBtn(g,"几何引用","Motion/sensor_distance.png",[mainWindow]{openAdvanced("references",mainWindow);},0,1);
                g->updateLayout();
            }
            if(auto* g=ribbonHost->addGroup("装配","运动副")){
                addBtn(g,"配合转运动副","Motion/joint_revolute.svg",[mainWindow]{openAdvanced("mateJoints",mainWindow);},0,0)
                    ->setToolTip("按已保存的装配配合推荐运动副，勾选后创建。");
                addBtn(g,"智能建立运动副","Motion/joint_smart_assembly.svg",[hub]{hub->openAssemblyJointPanel();},0,1);
                g->updateLayout();
            }
            if(auto* g=ribbonHost->addGroup("装配","编辑")){
                auto history=[mainWindow](bool redo){
                    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    if(!vm || !vm->getModelData() || !undoTrialEdit(vm->getModelData(),redo))
                        MechMainWindow::mFramelessMessageBox::information(mainWindow,"编辑记录","没有可恢复的操作，或模型已在其他面板修改。");
                };
                addBtn(g,"撤销编辑","Motion/controlInput.png",[history]{history(false);},0,0,false);
                addBtn(g,"重做编辑","Motion/controlInput.png",[history]{history(true);},1,0,false);
                g->updateLayout();
            }
            ribbonHost->createRibbonPage(QStringLiteral("体定义"));
            if (auto* grpBodies = ribbonHost->addGroup(QStringLiteral("体定义"), QStringLiteral("运动体")))
            {
                addBtn(grpBodies, QStringLiteral("一键生成运动体"), "xuanzequanbu.png", [hub] { hub->createBodiesOneKey(false); }, 0, 0, true);
                addBtn(grpBodies, QStringLiteral("批量定义运动体"), "Motion/bodyBatch.png", [hub] { hub->openBodyBatch(); }, 0, 1, true);
                addBtn(grpBodies, QStringLiteral("运动体"), "Motion/movingBody.png", [hub] { hub->openNewBody(); }, 0, 2, true);
                grpBodies->updateLayout();
            }
            if (auto* grpRef = ribbonHost->addGroup(QStringLiteral("体定义"), QStringLiteral("参考几何")))
            {
                addBtn(grpRef, QStringLiteral("标记点"), "caotu/dian.png", [hub] { hub->openNewMarker(); }, 0, 0, true);
                grpRef->updateLayout();
            }

            // 3) 柔性体页（唯一柔性体与模态入口 + 规划分组，图标按语义区分）
            ribbonHost->createRibbonPage(QStringLiteral("柔性体"));
            if (auto* grpFlex = ribbonHost->addGroup(QStringLiteral("柔性体"), QStringLiteral("定义柔性体")))
            {
                addBtn(grpFlex, QStringLiteral("导入 MNF…"), "Motion/mech_electro_import.png", [hub] { hub->importMnf(); }, 0, 0, true);
                addBtn(grpFlex, QStringLiteral("自动柔性体"), "Motion/mnf.png", [hub] { hub->openNewAutoFlex(); }, 0, 1, true);
                addBtn(grpFlex, QStringLiteral("模态检查器"), "BrowserTree/motion_chartChildItem.png", [mainWindow] { inspectAutoFlexModesInteractive(mainWindow, -1); }, 0, 2, true);
                grpFlex->updateLayout();
            }
            if (auto* ports=ribbonHost->addGroup("柔性体","接口与计算模型")) {
                if (auto* button=addBtn(ports,"共点识别","Motion/sensor_distance.png",[mainWindow] {openAdvanced("flexGroups",mainWindow);},0,0)) {
                    button->setProperty("mxActionId","mxFlexGroupsCommand");
                    button->setToolTip("识别同一构件上的共点运动副，核对接口分组与附着节点。");
                }
                if (auto* button=addBtn(ports,"计算模型","Motion/mech_electro_export.png",[mainWindow] {openAdvanced("flexDeck",mainWindow);},0,1)) {
                    button->setProperty("mxActionId","mxFlexDeckCommand");
                    button->setToolTip("核对材料和固定边界，导出 BDF、INP 或接口节点表。");
                }
                ports->updateLayout();
            }
            addPlannedGroup(QStringLiteral("柔性体"), QStringLiteral("模态与降阶"), "Motion/mnf.png",
                            {"MNF 生成向导", "模态参与度", "有效模态质量", "预应力模态"});
            addPlannedGroup(QStringLiteral("柔性体"), QStringLiteral("柔性单元"), "Motion/beam.png",
                            {"ANCF 梁", "应力恢复"});
            if (auto* grpFeaIo = ribbonHost->addGroup(QStringLiteral("柔性体"), QStringLiteral("有限元模型与结果接口")))
            {
                addBtn(grpFeaIo, QStringLiteral("MxSim 接口"), "Motion/fea_mxsim.svg", [hub] { hub->openNativeLoadExportPanel(-1, QStringLiteral("MxSim")); }, 0, 0, true);
                addBtn(grpFeaIo, QStringLiteral("INP 接口"), "Motion/fea_abaqus.svg", [hub] { hub->openNativeLoadExportPanel(-1, QStringLiteral("Abaqus")); }, 0, 1, true);
                addBtn(grpFeaIo, QStringLiteral("CDB 接口"), "Motion/fea_ansys.svg", [hub] { hub->openNativeLoadExportPanel(-1, QStringLiteral("ANSYS")); }, 0, 2, true);
                addBtn(grpFeaIo, QStringLiteral("BDF 接口"), "Motion/fea_nastran.svg", [hub] { hub->openNativeLoadExportPanel(-1, QStringLiteral("Nastran")); }, 0, 3, true);
                grpFeaIo->updateLayout();
            }

            // 4) 运动副与约束页
            ribbonHost->createRibbonPage(QStringLiteral("运动副与约束"));
            if (auto* grpSmartJnt = ribbonHost->addGroup(QStringLiteral("运动副与约束"), QStringLiteral("智能装配")))
            {
                addBtn(grpSmartJnt, QStringLiteral("智能建立运动副"), "Motion/joint_smart_assembly.svg", [hub] { hub->openAssemblyJointPanel(); }, 0, 0, true);
                if(auto* b=addBtn(grpSmartJnt,"配合转运动副","Motion/joint_revolute.svg",
                    [mainWindow]{openAdvanced("mateJoints",mainWindow);},0,1,true)){
                    b->setObjectName("mxConvertAssemblyMates");
                    b->setToolTip("按已保存的装配配合推荐运动副，勾选后创建。");
                }
                grpSmartJnt->updateLayout();
            }
            if (auto* grpJoints = ribbonHost->addGroup(QStringLiteral("运动副与约束"), QStringLiteral("基本运动副")))
            {
                addBtn(grpJoints, QStringLiteral("旋转副"), "Motion/joint_revolute.svg", [hub] { hub->openNewJoint(MxFunctions::JointType::Revolute); }, 0, 0, true);
                addBtn(grpJoints, QStringLiteral("移动副"), "Motion/joint_prismatic.svg", [hub] { hub->openNewJoint(MxFunctions::JointType::Translational); }, 0, 1, true);
                addBtn(grpJoints, QStringLiteral("柱面副"), "Motion/joint_cylindrical.svg", [hub] { hub->openNewJoint(MxFunctions::JointType::Cylindrical); }, 0, 2, true);
                addBtn(grpJoints, QStringLiteral("球面副"), "Motion/joint_spherical.svg", [hub] { hub->openNewJoint(MxFunctions::JointType::Spherical); }, 0, 3, true);

                addBtn(grpJoints, QStringLiteral("固定副"), "Motion/joint_fixed.svg", [hub] { hub->openNewJoint(MxFunctions::JointType::Fixed); }, 0, 4, false);
                addBtn(grpJoints, QStringLiteral("万向节"), "Motion/joint_universal.svg", [hub] { hub->openNewJoint(MxFunctions::JointType::Universal); }, 1, 4, false);
                addBtn(grpJoints, QStringLiteral("恒速副"), "Motion/joint_cv.svg", [hub] { hub->openNewJoint(MxFunctions::JointType::ConstantVelocity); }, 0, 5, false);
                addBtn(grpJoints, QStringLiteral("螺纹副"), "Motion/joint_screw.svg", [hub] { hub->openNewJoint(MxFunctions::JointType::Screw); }, 1, 5, false);
                addBtn(grpJoints, QStringLiteral("平面副"), "Motion/joint_planar.svg", [hub] { hub->openNewJoint(MxFunctions::JointType::Planar); }, 0, 6, false);
                addBtn(grpJoints, QStringLiteral("点线副"), "Motion/joint_pointLine.svg", [hub] { hub->openNewJoint(MxFunctions::JointType::PointLine); }, 1, 6, false);
                addBtn(grpJoints, QStringLiteral("点面副"), "Motion/joint_pointPlane.svg", [hub] { hub->openNewJoint(MxFunctions::JointType::PointPlane); }, 0, 7, false);
                grpJoints->updateLayout();
            }
            if (auto* grpGeoC = ribbonHost->addGroup(QStringLiteral("运动副与约束"), QStringLiteral("几何约束")))
            {
                addBtn(grpGeoC, QStringLiteral("点在面上副"), "Motion/joint_pointOnSurface.svg", [hub] { hub->openNewJoint(MxFunctions::JointType::PointOnSurface); }, 0, 0, false);
                addBtn(grpGeoC, QStringLiteral("点在线上副"), "Motion/joint_pointOnCurve.svg", [hub] { hub->openNewJoint(MxFunctions::JointType::PointOnCurve); }, 1, 0, false);
                addBtn(grpGeoC, QStringLiteral("线在线上副"), "Motion/joint_curveOnCurve.svg", [hub] { hub->openNewJoint(MxFunctions::JointType::CurveOnCurve); }, 0, 1, false);
                addBtn(grpGeoC, QStringLiteral("平行约束"), "Motion/joint_parallel.svg", [hub] { hub->openNewJoint(MxFunctions::JointType::Parallel); }, 1, 1, false);
                addBtn(grpGeoC, QStringLiteral("垂直约束"), "Motion/joint_perpendicular.svg", [hub] { hub->openNewJoint(MxFunctions::JointType::Perpendicular); }, 0, 2, false);
                addBtn(grpGeoC, QStringLiteral("方向约束"), "Motion/joint_direction.svg", [hub] { hub->openNewJoint(MxFunctions::JointType::Direction); }, 1, 2, false);
                grpGeoC->updateLayout();
            }
            if (auto* grpCpl = ribbonHost->addGroup(QStringLiteral("运动副与约束"), QStringLiteral("耦合副")))
            {
                addBtn(grpCpl, QStringLiteral("齿轮副"), "Motion/coupling_gear.svg", [hub] { hub->openNewCoupling(MxFunctions::CouplingType::Gear); }, 0, 0, true);
                addBtn(grpCpl, QStringLiteral("齿轮齿条副"), "Motion/coupling_gearRack.svg", [hub] { hub->openNewCoupling(MxFunctions::CouplingType::GearRack); }, 0, 1, true);
                addBtn(grpCpl, QStringLiteral("线缆副"), "Motion/coupling_cable.svg", [hub] { hub->openNewCoupling(MxFunctions::CouplingType::Cable); }, 0, 2, true);
                addPlannedBtn(grpCpl, QStringLiteral("凸轮副"), "Motion/coupling_cam.svg", 0, 3, true);
                grpCpl->updateLayout();
            }

            // 5) 驱动页（按控制物理量区分图标）
            ribbonHost->createRibbonPage(QStringLiteral("驱动"));
            if (auto* grpJDrv = ribbonHost->addGroup(QStringLiteral("驱动"), QStringLiteral("运动副驱动")))
            {
                addBtn(grpJDrv, QStringLiteral("位置驱动"), "Motion/drive.png", [hub] { hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Position); }, 0, 0, true);
                addBtn(grpJDrv, QStringLiteral("速度驱动"), "Motion/sensor_velocity.png", [hub] { hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Velocity); }, 0, 1, true);
                addBtn(grpJDrv, QStringLiteral("力/力矩驱动"), "Motion/load_vector_torque.svg", [hub] { hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Force); }, 0, 2, true);
                addPlannedBtn(grpJDrv, QStringLiteral("加速度驱动"), "Motion/sensor_acceleration.png", 0, 3, true);
                grpJDrv->updateLayout();
            }
            if (auto* grpBDrv = ribbonHost->addGroup(QStringLiteral("驱动"), QStringLiteral("运动体驱动")))
            {
                addBtn(grpBDrv, QStringLiteral("平移位移"), "Motion/joint_prismatic.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("LinearPosition")); }, 0, 0, false);
                addBtn(grpBDrv, QStringLiteral("线速度"), "Motion/direction.png", [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("LinearSpeed")); }, 1, 0, false);
                addBtn(grpBDrv, QStringLiteral("转角"), "Motion/joint_revolute.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("RotationAngle")); }, 0, 1, false);
                addBtn(grpBDrv, QStringLiteral("角速度"), "Motion/rotaryJoint.png", [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("RotationSpeed")); }, 1, 1, false);
                addBtn(grpBDrv, QStringLiteral("六自由度位姿"), "Motion/parallel.png", [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("Pose")); }, 0, 2, true);
                grpBDrv->updateLayout();
            }

            // 6) 连接与力元页
            ribbonHost->createRibbonPage(QStringLiteral("连接与力元"));
            if (auto* grpSpr = ribbonHost->addGroup(QStringLiteral("连接与力元"), QStringLiteral("柔性连接")))
            {
                addBtn(grpSpr, QStringLiteral("体点弹簧"), "Motion/conn_spring_point.svg", [hub] { hub->openNewSpring(MechMotionData::SpringType::BodyPoint); }, 0, 0, false);
                addBtn(grpSpr, QStringLiteral("拉压弹簧"), "Motion/conn_spring_axial.svg", [hub] { hub->openNewSpring(MechMotionData::SpringType::Translational); }, 1, 0, false);
                addBtn(grpSpr, QStringLiteral("扭转弹簧"), "Motion/conn_spring_torsion.svg", [hub] { hub->openNewSpring(MechMotionData::SpringType::Torsional); }, 0, 1, false);
                addBtn(grpSpr, QStringLiteral("衬套"), "Motion/conn_bushing.svg", [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::Bushing); }, 1, 1, false);
                addBtn(grpSpr, QStringLiteral("止挡"), "Motion/conn_soft_stop.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("softStops")); }, 0, 2, false);
                addPlannedBtn(grpSpr, QStringLiteral("轴承"), "Motion/conn_bearing.svg", 1, 2, false);
                grpSpr->updateLayout();
            }
            const auto addCableCommands = [&](MechMainWindow::mGroupWidget* g, bool large) {
                if (auto* b=addBtn(g,"柔性线缆","Motion/conn_flexible_cable.svg",
                                  [hub]{hub->openNewExtendedEntity("flexibleCables");},0,0,large))
                    b->setToolTip("定义安装路径、截面、材料与夹具，计算弯曲、扭转和端部载荷。");
                if (auto* b=addBtn(g,"滑轮拉索","Motion/conn_pulley_cable.svg",
                                  [hub]{hub->openNewExtendedEntity("pulleyCables");},large ? 0 : 1,large ? 1 : 0,large))
                    b->setToolTip("沿多个滑轮布置拉索，设置包绕方向、摩擦和卷筒收放。");
                if (auto* b=addBtn(g,"只拉绳索","Motion/conn_tension_cable.svg",
                                  [hub]{hub->openNewExtendedEntity("tensionCables");},0,large ? 2 : 1,large))
                    b->setToolTip("设置自由长度或预张力，绳索松弛时不传递压力。");
            };
            const auto addCableInspection = [&](MechMainWindow::mGroupWidget* g, bool large) {
                if (auto* b=addBtn(g,"线缆检查","Motion/cable_limit.svg",[hub] {
                    if (!hub->openCableInspection()) QToolTip::showText(QCursor::pos(),"请先求解包含柔性线缆的运动方案。");
                },large ? 0 : 1,1,large)) {
                    b->setProperty("mxActionId", large ? "mxRouteCableInspection" : "mxOpenCableInspection");
                    b->setToolTip("检查弯曲半径、夹具载荷和运动净距，定位极值并比较两次求解。");
                }
            };
            if (auto* g = ribbonHost->addGroup("连接与力元", "线缆与拉索")) {
                addCableCommands(g, false);
                addCableInspection(g, false);
                g->updateLayout();
            }
            if (auto* g = ribbonHost->addGroup("连接与力元","函数与载荷")) {
                auto* custom=addBtn(g,"自定义力","Motion/load_custom.svg",[hub]{hub->openCustomForce();},0,0);
                auto* aero=addBtn(g,"气动力","Motion/load_aero.svg",[mainWindow]{openAdvanced("aero",mainWindow);},0,1);
                auto* pressure=addBtn(g,"平面压力","Motion/load_pressure.svg",[mainWindow]{openAdvanced("pressure:-1",mainWindow);},0,2);
                if(custom){
                    custom->setObjectName("mxCreateCustomForce");
                    custom->setToolTip("用测量量、运动状态或时间定义力和力矩。展开可编辑已有载荷。");
                }
                if(aero){
                    aero->setObjectName("mxCreateAerodynamic");
                    aero->setToolTip("按相对来流和气动系数计算升力、阻力与力矩。展开可编辑已有载荷。");
                }
                if(pressure){
                    pressure->setObjectName("mxCreatePlanarPressure");
                    pressure->setToolTip("选择刚体平面并施加均布压力。展开可编辑已有压力。");
                }
                installTrialEditMenu(custom,mainWindow,"custom");
                installTrialEditMenu(aero,mainWindow,"aero");
                installTrialEditMenu(pressure,mainWindow,"pressure");
                g->updateLayout();
            }
            if (auto* grpLoads = ribbonHost->addGroup(QStringLiteral("连接与力元"), QStringLiteral("加载力")))
            {
                addBtn(grpLoads, QStringLiteral("矢量力"), "Motion/load_vector_force.svg", [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::Force); }, 0, 0, false);
                addBtn(grpLoads, QStringLiteral("矢量力矩"), "Motion/load_vector_torque.svg", [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::Torque); }, 0, 1, false);
                addBtn(grpLoads, QStringLiteral("三点力"), "Motion/load_tri_force.svg", [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::TriForce); }, 0, 2, false);
                addBtn(grpLoads, QStringLiteral("三点力矩"), "Motion/load_tri_torque.svg", [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::TriTorque); }, 0, 3, false);
                addBtn(grpLoads, QStringLiteral("标量力"), "Motion/load_scalar_force.svg", [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::ScalarForce); }, 0, 4, false);
                addBtn(grpLoads, QStringLiteral("标量力矩"), "Motion/load_scalar_torque.svg", [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::ScalarTorque); }, 0, 5, false);
                addBtn(grpLoads, QStringLiteral("接触力"), "Motion/load_contact.svg", [hub] { hub->openNewContact(); }, 0, 6, false);
                addBtn(grpLoads, QStringLiteral("批量创建接触"), "Motion/load_contact_batch.svg", [hub] { hub->openBatchContactPanel(); }, 0, 7, false);

                addPlannedBtn(grpLoads, QStringLiteral("重力"), "Motion/load_gravity.svg", 1, 0, false);
                addPlannedBtn(grpLoads, QStringLiteral("力场"), "Motion/load_field.svg", 1, 1, false);
                addPlannedBtn(grpLoads, QStringLiteral("一般作用力"), "Motion/load_general.svg", 1, 2, false);
                addPlannedBtn(grpLoads, QStringLiteral("线性弹簧阻尼"), "Motion/load_spring_damper.svg", 1, 3, false);
                addPlannedBtn(grpLoads, QStringLiteral("轮胎力"), "Motion/load_tire.svg", 1, 4, false);
                addPlannedBtn(grpLoads, QStringLiteral("电磁力"), "Motion/load_electromagnetic.svg", 1, 5, false);
                grpLoads->updateLayout();
            }

            // 7) 传感与控制页
            ribbonHost->createRibbonPage(QStringLiteral("传感与控制"));
            if (auto* grpSen = ribbonHost->addGroup(QStringLiteral("传感与控制"), QStringLiteral("测量")))
            {
                addBtn(grpSen, QStringLiteral("体位移"), "Motion/sensor_displacement.png", [hub] { hub->openNewSensor(MechMotionData::SensorType::BodyDisplacement); }, 0, 0, false);
                addBtn(grpSen, QStringLiteral("体速度"), "Motion/sensor_velocity.png", [hub] { hub->openNewSensor(MechMotionData::SensorType::BodyVelocity); }, 1, 0, false);
                addBtn(grpSen, QStringLiteral("体加速度"), "Motion/sensor_acceleration.png", [hub] { hub->openNewSensor(MechMotionData::SensorType::BodyAcceleration); }, 0, 1, false);
                addBtn(grpSen, QStringLiteral("关节反力"), "Motion/sensor_jointReaction.png", [hub] { hub->openNewSensor(MechMotionData::SensorType::JointReaction); }, 1, 1, false);
                addBtn(grpSen, QStringLiteral("驱动输出"), "Motion/sensor_driveActuation.png", [hub] { hub->openNewSensor(MechMotionData::SensorType::DriveActuation); }, 0, 2, false);
                addBtn(grpSen, QStringLiteral("距离"), "Motion/sensor_distance.png", [hub] { hub->openNewSensor(MechMotionData::SensorType::Distance); }, 1, 2, false);
                addBtn(grpSen, QStringLiteral("角度"), "Motion/sensor_angle.png", [hub] { hub->openNewSensor(MechMotionData::SensorType::Angle); }, 0, 3, false);
                addBtn(grpSen, QStringLiteral("元件输出"), "Motion/controlCalculation.png", [hub] { hub->openNewSensor(MechMotionData::SensorType::Output); }, 1, 3, false);
                addBtn(grpSen, QStringLiteral("自定义测量"), "BrowserTree/motion_curveChildItem.png", [hub] { hub->openNewSensor(MechMotionData::SensorType::Expression); }, 0, 4, false);
                addBtn(grpSen, QStringLiteral("全局参数"), "Motion/controlInput.png", [hub] { hub->openGlobalParameters(); }, 1, 4, false);
                grpSen->updateLayout();
            }
            if (auto* grpCtrl = ribbonHost->addGroup(QStringLiteral("传感与控制"), QStringLiteral("控制器")))
            {
                addBtn(grpCtrl, QStringLiteral("PID 控制器"), "Motion/controlCalculation.png", [hub] { hub->openNewController(); }, 0, 0, true);
                grpCtrl->updateLayout();
            }
            if (auto* grpCtrlMod = ribbonHost->addGroup(QStringLiteral("传感与控制"), QStringLiteral("控制模块")))
            {
                addBtn(grpCtrlMod, QStringLiteral("控制输入"), "Motion/controlInput.png", [hub] { hub->openNewControlInput(); }, 0, 0, false);
                addPlannedBtn(grpCtrlMod, QStringLiteral("控制输出"), "Motion/controlOutput.png", 1, 0, false);
                addPlannedBtn(grpCtrlMod, QStringLiteral("控制块图"), "Motion/controlCalculation.png", 0, 1, false);
                grpCtrlMod->updateLayout();
            }
            addPlannedGroup(QStringLiteral("传感与控制"), QStringLiteral("事件与拓扑"), "Motion/controlCalculation.png",
                            {"状态图", "约束切换", "事件回放"});

            // 8) 机电液多物理场页（27 枚专属矢量图标 + 二维交互回路原理图）
            ribbonHost->createRibbonPage(QStringLiteral("机电液"));
            if (auto* grpHydAct = ribbonHost->addGroup(QStringLiteral("机电液"), QStringLiteral("液压执行")))
            {
                addBtn(grpHydAct, QStringLiteral("液压缸"), "Motion/mp_hyd_cylinder.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicCylinders")); }, 0, 0, false);
                addBtn(grpHydAct, QStringLiteral("液压马达"), "Motion/mp_hyd_motor.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicMotors")); }, 1, 0, false);
                grpHydAct->updateLayout();
            }
            if (auto* grpHydPwr = ribbonHost->addGroup(QStringLiteral("机电液"), QStringLiteral("液压动力")))
            {
                addBtn(grpHydPwr, QStringLiteral("液压泵"), "Motion/mp_hyd_pump.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("Pump")); }, 0, 0, false);
                addBtn(grpHydPwr, QStringLiteral("油箱"), "Motion/mp_hyd_tank.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicNodes"), QStringLiteral("Tank")); }, 1, 0, false);
                addBtn(grpHydPwr, QStringLiteral("压力源"), "Motion/mp_hyd_pressure_source.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicNodes"), QStringLiteral("PressureSource")); }, 0, 1, false);
                addBtn(grpHydPwr, QStringLiteral("流量源"), "Motion/mp_hyd_flow_source.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("FlowSource")); }, 1, 1, false);
                grpHydPwr->updateLayout();
            }
            if (auto* grpHydValves = ribbonHost->addGroup(QStringLiteral("机电液"), QStringLiteral("液压控制阀")))
            {
                addBtn(grpHydValves, QStringLiteral("换向阀"), "Motion/mp_valve_directional.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("DirectionalValve")); }, 0, 0, false);
                addBtn(grpHydValves, QStringLiteral("伺服阀"), "Motion/mp_valve_servo.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("ServoValve")); }, 1, 0, false);
                addBtn(grpHydValves, QStringLiteral("溢流阀"), "Motion/mp_valve_relief.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("ReliefValve")); }, 0, 1, false);
                addBtn(grpHydValves, QStringLiteral("减压阀"), "Motion/mp_valve_reducing.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("PressureReducingValve")); }, 1, 1, false);
                addBtn(grpHydValves, QStringLiteral("单向阀"), "Motion/mp_valve_check.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("CheckValve")); }, 0, 2, false);
                addBtn(grpHydValves, QStringLiteral("节流阀"), "Motion/mp_valve_throttle.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("ThrottleValve")); }, 1, 2, false);
                addBtn(grpHydValves, QStringLiteral("顺序阀"), "Motion/mp_valve_sequence.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("SequenceValve")); }, 0, 3, false);
                grpHydValves->updateLayout();
            }
            if (auto* grpHydAux = ribbonHost->addGroup(QStringLiteral("机电液"), QStringLiteral("液压附件")))
            {
                addBtn(grpHydAux, QStringLiteral("管路"), "Motion/mp_hyd_pipe.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("Pipe")); }, 0, 0, false);
                addBtn(grpHydAux, QStringLiteral("蓄能器"), "Motion/mp_hyd_accumulator.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("Accumulator")); }, 1, 0, false);
                addBtn(grpHydAux, QStringLiteral("过滤器"), "Motion/mp_hyd_filter.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("Filter")); }, 0, 1, false);
                addBtn(grpHydAux, QStringLiteral("液压容腔"), "Motion/mp_hyd_chamber.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicNodes"), QStringLiteral("Chamber")); }, 1, 1, false);
                grpHydAux->updateLayout();
            }
            if (auto* grpElec = ribbonHost->addGroup(QStringLiteral("机电液"), QStringLiteral("电气驱动")))
            {
                addBtn(grpElec, QStringLiteral("伺服电机"), "Motion/mp_elec_motor.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("electricMotors")); }, 0, 0, false);
                addBtn(grpElec, QStringLiteral("直流电源"), "Motion/mp_power_supply.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("powerSupplies")); }, 1, 0, false);
                addBtn(grpElec, QStringLiteral("伺服逆变器"), "Motion/mp_inverter.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("inverters")); }, 0, 1, false);
                grpElec->updateLayout();
            }
            if (auto* grpInt = ribbonHost->addGroup(QStringLiteral("机电液"), QStringLiteral("集成作动")))
            {
                addBtn(grpInt, QStringLiteral("电液 EHA"), "Motion/mp_eha_actuator.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("ehaActuators")); }, 0, 0, false);
                addBtn(grpInt, QStringLiteral("机电 EMA"), "Motion/mp_ema_actuator.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("emaActuators")); }, 1, 0, false);
                grpInt->updateLayout();
            }
            if (auto* grpCircuit = ribbonHost->addGroup(QStringLiteral("机电液"), QStringLiteral("回路工具与油液")))
            {
                addBtn(grpCircuit, QStringLiteral("回路原理图"), "Motion/mp_schematic.svg", [hub] { hub->showMultiphysicsSchematic(false); }, 0, 0, true);
                addBtn(grpCircuit, QStringLiteral("端口连接"), "Motion/mp_port_connection.svg", [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("PortConnection")); }, 0, 1, false);
                addBtn(grpCircuit, QStringLiteral("回路检查"), "Motion/mp_circuit_check.svg", [solver, mainWindow] { solver->showDiagnosticsDialog(mainWindow, -1, QStringLiteral("液压回路")); }, 1, 1, false);
                addBtn(grpCircuit, QStringLiteral("油液设置"), "Motion/mp_hyd_fluid.svg", [hub] { hub->openHydraulicFluidPanel(); }, 0, 2, true);
                grpCircuit->updateLayout();
            }
            if (auto* grpCoSim1D = ribbonHost->addGroup(QStringLiteral("机电液"), QStringLiteral("一维模型与联合")))
            {
                addBtn(grpCoSim1D, QStringLiteral("一维模型参数"), "Motion/mech_electro_import.png", [hub] { hub->openElectroImport(-1); }, 0, 0, true);
                addBtn(grpCoSim1D, QStringLiteral("联合仿真导出"), "Motion/mech_electro_export.png", [hub] { hub->openElectroExport(-1); }, 0, 1, false);
                grpCoSim1D->updateLayout();
            }

            // 9) 求解页
            const auto solveNow = [solver, mainWindow] { solver->startSolve(-1, mainWindow); };
            ribbonHost->createRibbonPage(QStringLiteral("求解"));
            if (auto* grpSolve = ribbonHost->addGroup(QStringLiteral("求解"), QStringLiteral("求解")))
            {
                addBtn(grpSolve, QStringLiteral("新建求解方案"), "BrowserTree/motion_solveParentItem.png", [hub] { hub->openNewScenario(); }, 0, 0, true);
                addBtn(grpSolve, QStringLiteral("立即求解"), "Motion/solve.png", solveNow, 0, 1, true);
                addBtn(grpSolve, QStringLiteral("停止求解"), "BrowserTree/shanchu.png", [solver] { solver->stopSolve(); }, 0, 2, true);
                grpSolve->updateLayout();
            }
            if (auto* g = ribbonHost->addGroup("求解", "时序与记录")) {
                addBtn(g, "动作时序", "Motion/controlCalculation.png", [hub] {hub->openActionSequence();}, 0, 0);
                addBtn(g, "求解记录", "BrowserTree/motion_solveParentItem.png", [mainWindow] {showTrialHistory(mainWindow);}, 0, 1);
                g->updateLayout();
            }
            if (auto* grpDiag = ribbonHost->addGroup(QStringLiteral("求解"), QStringLiteral("工况与检查")))
            {
                addBtn(grpDiag, QStringLiteral("约束自由度诊断"), "Motion/joint_fixed.svg", [solver, mainWindow] { solver->showDiagnosticsDialog(mainWindow, -1, QStringLiteral("约束与自由度")); }, 0, 0, true);
                addBtn(grpDiag, QStringLiteral("全模型检查"), "Motion/mp_circuit_check.svg", [solver, mainWindow] { solver->showDiagnosticsDialog(mainWindow, -1, QString()); }, 0, 1, true);
                addBtn(grpDiag, QStringLiteral("工况库"), "Motion/concurrent.png", [hub] { hub->openBatchScenarioPanel(0); }, 0, 2, false);
                addBtn(grpDiag, QStringLiteral("模板向导"), "Motion/aircraftReport.png", [hub] { hub->openTemplateLibraryPanel(0); }, 1, 2, false);
                grpDiag->updateLayout();
            }
            if (auto* grpSolveTools = ribbonHost->addGroup(QStringLiteral("求解"), QStringLiteral("分析工具")))
            {
                addBtn(grpSolveTools, QStringLiteral("运动学分析"), "Motion/solve_kinematic.svg", [hub] { hub->openKinematicScenario(); }, 0, 0, true);
                addBtn(grpSolveTools, QStringLiteral("准静态分析"), "Motion/solve.png", [hub] { hub->openQuasiStaticScenario(); }, 0, 1, true);
                addBtn(grpSolveTools, QStringLiteral("线性化"), "BrowserTree/motion_curveChildItem.png", [hub] { hub->openLinearizationPanel(); }, 0, 2, true);
                addPlannedBtn(grpSolveTools, QStringLiteral("线性动力学"), "Motion/solve.png", 0, 3, false);
                addBtn(grpSolveTools, QStringLiteral("频率响应"), "Motion/solve_frf.svg", [hub] { hub->openLinearizationPanel(); }, 1, 3, false);
                grpSolveTools->updateLayout();
            }

            // 10) 运动结果页（独立于底座 PostWindow 的“结果”页，在三维前处理视口下始终可用）
            ribbonHost->createRibbonPage(QStringLiteral("运动结果"));
            if (auto* g = ribbonHost->addGroup("运动结果", "测量与轨迹")) {
                if(auto* monitor=addBtn(g,"数值监测","Motion/sensor_distance.png",[mainWindow]{showTrialMonitor(mainWindow);},0,0))
                    monitor->setProperty("mxActionId","mxOpenNumericalMonitor");
                addBtn(g, "测点轨迹", "BrowserTree/motion_curveChildItem.png", [mainWindow]{openAdvanced("geometry",mainWindow);}, 0, 1);
                addBtn(g, "运动包络", "geometry/扫掠_大@3x.png", [mainWindow]{openAdvanced("sweep",mainWindow);}, 0, 2);
                addBtn(g, "装配参考几何", "Motion/controlInput.png", [mainWindow]{openAdvanced("referenceGeometry",mainWindow);}, 0, 3,false);
                addBtn(g, "柔性接口与应力", "Motion/solve.png", [mainWindow]{openAdvanced("flex",mainWindow);}, 1, 3,false);
                g->updateLayout();
            }
            if (auto* grpRes = ribbonHost->addGroup(QStringLiteral("运动结果"), QStringLiteral("动画云图与曲线")))
            {
                addBtn(grpRes, QStringLiteral("动画与柔性云图"), "post/animation.png", [hub] { hub->openAnimation(); }, 0, 0, true);
                addBtn(grpRes, QStringLiteral("结果曲线"), "BrowserTree/motion_curveChildItem.png", [hub] { hub->openCurvePanel(); }, 0, 1, true);
                addBtn(grpRes, QStringLiteral("导出动画"), "Motion/export_video.svg", [hub] { hub->exportAnimationInteractive(); }, 0, 2, true);
                addBtn(grpRes, QStringLiteral("导出图片"), "post/kuaisujieping.png", [hub] { hub->exportViewportImageInteractive(); }, 0, 3, true);
                grpRes->updateLayout();
            }
            if (auto* grpExp = ribbonHost->addGroup(QStringLiteral("运动结果"), QStringLiteral("载荷传递与数据导出")))
            {
                installLoadTransferMenu(addBtn(grpExp, QStringLiteral("载荷与工况导出"), "Motion/mech_electro_export.png", [hub] { hub->openNativeLoadExportPanel(); }, 0, 0, true));
                addBtn(grpExp, QStringLiteral("MxSim 载荷导出"), "Motion/fea_mxsim.svg", [hub] { hub->openNativeLoadExportPanel(-1, QStringLiteral("MxSim")); }, 0, 1, true);
                grpExp->updateLayout();
            }
            if (auto* grpResAna = ribbonHost->addGroup(QStringLiteral("运动结果"), QStringLiteral("结果分析")))
            {
                addBtn(grpResAna, QStringLiteral("应力云图"), "post/animation.png", [hub] { hub->openStressContour(); }, 0, 0, true);
                addBtn(grpResAna, QStringLiteral("干涉与间隙检查"), "Motion/sensor_distance.png", [hub] { hub->openClearancePanel(); }, 0, 1, true);
                addPlannedBtn(grpResAna, QStringLiteral("速度云图"), "BrowserTree/motion_curveChildItem.png", 0, 2, false);
                addPlannedBtn(grpResAna, QStringLiteral("加速度云图"), "BrowserTree/motion_curveChildItem.png", 1, 2, false);
                addBtn(grpResAna, QStringLiteral("多工况对比"), "Motion/post_multi_compare.svg", [hub] { hub->openBatchScenarioPanel(1); }, 0, 3, false);
                addBtn(grpResAna, QStringLiteral("频谱分析"), "Motion/post_fft_spectrum.svg", [hub] { hub->openCurveSpectrumAnalysis(); }, 1, 3, false);
                addBtn(grpResAna, QStringLiteral("外部结果对照"), "Motion/post_multi_compare.svg",
                    [] { Migration::showResultComparison(QApplication::activeWindow()); }, 2, 3, false);
                grpResAna->updateLayout();
            }
            if (auto* grpReportIo = ribbonHost->addGroup(QStringLiteral("运动结果"), QStringLiteral("交换与报告")))
            {
                addBtn(grpReportIo, QStringLiteral("Excel 接口"), "Motion/io_excel_csv.svg", [hub] { hub->openNativeLoadExportPanel(); }, 0, 0, false);
                addBtn(grpReportIo, QStringLiteral("MATLAB 接口"), "Motion/electromechanicalCoupling.png", [hub] { hub->openElectroExport(-1); }, 1, 0, false);
                addBtn(grpReportIo, QStringLiteral("分析报告"), "Motion/aircraftReport.png", [hub] { hub->exportAnalysisReportInteractive(); }, 0, 1, true);
                grpReportIo->updateLayout();
            }

            // 航空页的各入口共用同一工程方案，定位到对应试验及参数组。
            ribbonHost->createRibbonPage(QStringLiteral("航空"));
            const auto airButton = [&](MechMainWindow::mGroupWidget* group, const QString& title,
                                       const char* icon, const QString& key, const QString& page,
                                       int row, int column, bool large = false) {
                auto* button = addBtn(group, title, icon, [mainWindow, page] {
                    openAdvanced("aircraft:" + page, mainWindow);
                }, row, column, large);
                if (button) button->setProperty("mxActionId", "mxAircraft" + key);
            };
            if (auto* g = ribbonHost->addGroup("航空", "航空系统")) {
                airButton(g,"航空装配","Motion/undercart.png","System","system:assembly",0,0,true);
                airButton(g,"三维落震台","Motion/conn_spring_axial.svg","Rig","system:rig",0,1);
                airButton(g,"工况批算","Motion/aircraftReport.png","Batch","system:batch",1,1);
                airButton(g,"液压收放","Motion/sensor_driveActuation.png","Hydraulics","system:lower",0,2);
                airButton(g,"飞行与甲板","Motion/controlCalculation.png","Airframe","system:flight",1,2);
                g->updateLayout();
            }
            if (auto* g = ribbonHost->addGroup("航空", "起落架")) {
                airButton(g,"起落架模板","Motion/undercart.png","Layout","trim:支承布置",0,0,true);
                airButton(g,"收放序列","Motion/sensor_driveActuation.png","Sequence","extend:收放顺序",0,1);
                airButton(g,"上锁与下锁","Motion/joint_fixed.svg","Latches","retract:上锁与下锁",1,1);
                airButton(g,"应急放下","Motion/load_gravity.svg","Emergency","emergency:应急放下",0,2);
                airButton(g,"转向机构","Motion/joint_revolute.svg","Steering","taxi:转向与制动",1,2);
                airButton(g,"安装支柱","Motion/conn_spring_point.svg","Mount","mount",0,3,true);
                g->updateLayout();
            }
            if (auto* g = ribbonHost->addGroup("航空", "着陆与滑行")) {
                airButton(g,"地面静载","Motion/sensor_jointReaction.png","Trim","trim:机体",0,0);
                airButton(g,"单轮试验","Motion/load_tire.svg","Tire","tire:单轮条件",1,0);
                airButton(g,"落震","Motion/conn_spring_axial.svg","Drop","drop:接地条件",0,1,true);
                airButton(g,"着陆工况","Motion/undercart.png","Landing","landing:接地姿态",0,2);
                airButton(g,"滑行工况","Motion/force_tire.png","Taxi","taxi:滑行条件",1,2);
                airButton(g,"摆振速度扫描","Motion/post_fft_spectrum.svg","Shimmy","shimmy:速度扫描",0,3);
                airButton(g,"油气支柱","Motion/load_spring_damper.svg","Strut","drop:油气支柱",1,3);
                g->updateLayout();
            }
            if (auto* g = ribbonHost->addGroup("航空", "舱门")) {
                airButton(g,"舱门模板","Motion/rotaryJoint.png","Door","doors:舱门",0,0,true);
                airButton(g,"开关门顺序","Motion/sensor_angle.png","DoorSequence","doors:开关门顺序",0,1);
                airButton(g,"舱门联动","Motion/controlCalculation.png","Interlock","extend:收放顺序",1,1);
                airButton(g,"密封条","Motion/conn_bushing.svg","Seal","doors:密封条",0,2);
                airButton(g,"舱压载荷","Motion/load_pressure.svg","Pressure","doors:舱压载荷",1,2);
                g->updateLayout();
            }
            if (auto* g = ribbonHost->addGroup("航空", "报告")) {
                airButton(g,"报告生成","Motion/aircraftReport.png","Report","report",0,0,true);
                g->updateLayout();
            }

            auto* cablePage = ribbonHost->createRibbonPage(QStringLiteral("线缆"));
            MotionCableRibbon::populate(this,
                [&](const char* title){return ribbonHost->addGroup("线缆",title);},
                [&](auto* g,const MotionCableRibbon::Command& c,int row,int column,bool large){
                    return addBtn(g,c.label,c.icon,nullptr,row,column,large);
                },
                [this,hub,mainWindow,solveNow](QToolButton* source,const MotionCableRibbon::Command& c){
                    using A=MotionCableRibbon::Action;
                    if (c.editor) {
                        if (m_treeContributor) m_treeContributor->routeCable(source,c.editor);
                        return;
                    }
                    switch (c.action) {
                    case A::Create:hub->openNewExtendedEntity("flexibleCables");return;
                    case A::Pulley:hub->openNewExtendedEntity("pulleyCables");return;
                    case A::Tension:hub->openNewExtendedEntity("tensionCables");return;
                    case A::Solve:solveNow();return;
                    default:break;
                    }
                    const int selected=m_treeContributor?m_treeContributor->selectedCableId():-1;
                    if (c.action==A::Sweep) {
                        openAdvanced("sweep",mainWindow);
                        MotionCableRibbon::sweep(selected);
                        return;
                    }
                    if (!MotionCableRibbon::studyOpen()) {
                        if (!hub->openCableInspection()) {
                            QToolTip::showText(QCursor::pos(),"请先求解包含柔性线缆的运动方案。");
                            return;
                        }
                    }
                    MotionCableRibbon::study(c.action,selected);
                });
            if (cablePage)
                cablePage->updateMenuGeometry();

            // 12) 车辆页（原规划行业模块）
            addPlannedGroup(QStringLiteral("车辆"), QStringLiteral("悬架"), "Motion/force_spring.png",
                            {"悬架试验台模板", "悬架 K&C"});
            if(auto* g=ribbonHost->addGroup("车辆","轮胎与路面")) {
                const bool available=hasVehicleCommands();
                auto command=[&](const QString& label,const char* icon,const QString& key,int col,const QString& tip){
                    auto* b=addBtn(g,label,icon,[mainWindow,key]{openAdvanced(key,mainWindow);},0,col,true,available);
                    if(!b)return;
                    b->setToolTip(available?tip:QStringLiteral("未载入配套车辆模块。"));
                    if(available && (key=="tire" || key=="road"))installTrialEditMenu(b,mainWindow,key);
                };
                command("轮胎模型","Motion/force_tire.png","tire",0,"新建简化轮胎或联合滑移轮胎。展开可编辑已有轮胎。");
                command("道面模型","Motion/pavement.png","road",1,"新建道面，设置坡度、不平度或高程网格。展开可编辑已有道面。");
                command("单轮试验台","BrowserTree/motion_chartChildItem.png","bench",2,"扫描垂向压缩、转向、侧偏、扭转或纵向滑移，导入参考曲线标定参数。");
                command("对象管理","Motion/controlCalculation.png","vehicle",3,"查找、编辑、显示或删除轮胎与道面。在模型树中按 F2 重命名。");
                g->updateLayout();
            }
            addPlannedGroup(QStringLiteral("车辆"), QStringLiteral("整车分析"), "Motion/automobileReport.png",
                            {"平顺性", "操纵稳定性", "制动"});

            // 13) 传动页（精密齿轮/减速器参数化建模 + 原规划行业模块；基础齿轮副/齿条副统一在“运动副与约束”页定义，避免跨页重复）
            ribbonHost->createRibbonPage(QStringLiteral("传动"));
            if (auto* grpGearTpl = ribbonHost->addGroup(QStringLiteral("传动"), QStringLiteral("传动建模")))
            {
                addBtn(grpGearTpl, QStringLiteral("齿轮传动模板"), "Motion/coupling_gear.svg", [hub] { hub->openTemplateLibraryPanel(2); }, 0, 0, true);
                addPlannedBtn(grpGearTpl, QStringLiteral("带传动模板"), "Motion/GearPair.png", 0, 1, false);
                addPlannedBtn(grpGearTpl, QStringLiteral("链传动模板"), "Motion/GearPair.png", 1, 1, false);
                grpGearTpl->updateLayout();
            }
            addPlannedGroup(QStringLiteral("传动"), QStringLiteral("传动分析"), "Motion/GearPair.png",
                            {"传递误差", "传动载荷", "传动效率"});

            // 14) 机器人页（原规划行业模块）
            addPlannedGroup(QStringLiteral("机器人"), QStringLiteral("伺服机械臂"), "Motion/rotaryJoint.png",
                            {"机械臂模板", "轨迹定义", "末端定位", "末端挠度"});
            addPlannedGroup(QStringLiteral("机器人"), QStringLiteral("足式机器人"), "Motion/contact.png",
                            {"足地接触", "稳定性分析"});

            // 15) 振动耐久页（系统复模态特征分析 + 原规划分析模块）
            ribbonHost->createRibbonPage(QStringLiteral("振动耐久"));
            if (auto* grpVib = ribbonHost->addGroup(QStringLiteral("振动耐久"), QStringLiteral("振动分析")))
            {
                addBtn(grpVib, QStringLiteral("系统模态"), "BrowserTree/motion_curveChildItem.png", [hub] { hub->openSystemModalPanel(); }, 0, 0, true);
                addPlannedBtn(grpVib, QStringLiteral("振动传递"), "BrowserTree/motion_curveChildItem.png", 0, 1, false);
                addPlannedBtn(grpVib, QStringLiteral("功率谱密度"), "BrowserTree/motion_curveChildItem.png", 1, 1, false);
                addPlannedBtn(grpVib, QStringLiteral("阶次分析"), "BrowserTree/motion_curveChildItem.png", 0, 2, false);
                grpVib->updateLayout();
            }
            if (auto* grpDur = ribbonHost->addGroup(QStringLiteral("振动耐久"), QStringLiteral("耐久分析")))
            {
                addBtn(grpDur, QStringLiteral("试验数据关联"), "Motion/aircraftReport.png", [hub] { hub->openCurveTestCsvCompare(); }, 0, 0, true);
                addPlannedBtn(grpDur, QStringLiteral("载荷谱"), "Motion/aircraftReport.png", 0, 1, false);
                addPlannedBtn(grpDur, QStringLiteral("应力时程"), "Motion/aircraftReport.png", 1, 1, false);
                addPlannedBtn(grpDur, QStringLiteral("疲劳分析"), "Motion/aircraftReport.png", 0, 2, false);
                grpDur->updateLayout();
            }

            // 16) 设计分析页（参数化设计变量、防死点与轨迹约束、DOE、灵敏度与非线性寻优）
            ribbonHost->createRibbonPage(QStringLiteral("设计分析"));
            if (auto* grpOptVar = ribbonHost->addGroup(QStringLiteral("设计分析"), QStringLiteral("设计变量")))
            {
                addBtn(grpOptVar, QStringLiteral("设计变量"), "Motion/controlInput.png", [hub] { hub->openOptimizationPanel(0); }, 0, 0, true);
                addBtn(grpOptVar, QStringLiteral("目标与约束"), "Motion/sensor_distance.png", [hub] { hub->openOptimizationPanel(1); }, 0, 1, true);
                grpOptVar->updateLayout();
            }
            if (auto* grpOptRun = ribbonHost->addGroup(QStringLiteral("设计分析"), QStringLiteral("设计分析")))
            {
                addBtn(grpOptRun, QStringLiteral("试验设计"), "Motion/concurrent.png", [hub] { hub->openOptimizationPanel(2); }, 0, 0, true);
                addBtn(grpOptRun, QStringLiteral("灵敏度分析"), "BrowserTree/motion_curveChildItem.png", [hub] { hub->openOptimizationPanel(3); }, 0, 1, true);
                addBtn(grpOptRun, QStringLiteral("设计优化"), "Motion/solve.png", [hub] { hub->openOptimizationPanel(4); }, 0, 2, true);
                grpOptRun->updateLayout();
            }
            addPlannedGroup(QStringLiteral("设计分析"), QStringLiteral("不确定性"), "Motion/aircraftReport.png",
                            {"蒙特卡洛分析", "公差分析"});

            // 17) 自动化页（脚本控制台、小迈 AI 智能体、全局参数表、批量工况求解与规划联合仿真模块）
            ribbonHost->createRibbonPage(QStringLiteral("自动化"));
            if (auto* grpAutoScript = ribbonHost->addGroup(QStringLiteral("自动化"), QStringLiteral("脚本与宏")))
            {
                addBtn(grpAutoScript, QStringLiteral("脚本控制台"), "Motion/custom.png", [hub] { hub->openScriptAutomationPanel(0); }, 0, 0, true);
                addBtn(grpAutoScript, QStringLiteral("小迈助手"), "Motion/XiaoMai/xiaomai_avatar.png", [] {
                    MotionXiaoMaiController::instance()->showAndOpenChat();
                }, 0, 1, false);
                addBtn(grpAutoScript, QStringLiteral("AI 模型配置"), "Motion/controlCalculation.png", [mainWindow] {
                    MotionXiaoMaiController::instance()->openConfigDialog(mainWindow);
                }, 1, 1, false);
                addPlannedBtn(grpAutoScript, QStringLiteral("宏录制"), "Motion/custom.png", 0, 2, false);
                addPlannedBtn(grpAutoScript, QStringLiteral("宏回放"), "Motion/custom.png", 1, 2, false);
                grpAutoScript->updateLayout();
            }
            auto advancedTool = [&](const QString& page,const QString& name,const QString& command,const char* icon) {
                if (auto* g = ribbonHost->addGroup(page, name)) {
                    addBtn(g, name, icon, [mainWindow,command]{openAdvanced(command,mainWindow);},0,0);
                    g->updateLayout();
                }
            };
            advancedTool("设计分析","空间寻优","study","Motion/controlCalculation.png");
            // 与几何变换相邻。窄屏也能直接选择配合、精确移动和视口拖动。
            auto* geometryPage=ribbonHost->createRibbonPage(QStringLiteral("几何"));
            MechMainWindow::mGroupWidget* placementGroup=nullptr;
            int startColumn=0;
            if(geometryPage)for(auto* group:geometryPage->groups()) {
                if(!group || !group->m_groupTitleLabel_ || !group->m_R_gridLayout_ ||
                   group->m_groupTitleLabel_->text().trimmed()!=QStringLiteral("变换"))continue;
                placementGroup=group;
                startColumn=group->m_R_gridLayout_->columnCount();
                group->m_groupTitleLabel_->setText(QStringLiteral("变换与装配定位"));
                break;
            }
            if(!placementGroup)placementGroup=ribbonHost->addGroup("几何","装配定位");
            if(auto* assembly=placementGroup) {
                auto* mate=addBtn(assembly,"装配配合","Connector/duiqi.png",[mainWindow]{openAdvanced("assembly",mainWindow);},0,startColumn);
                auto* precise=addBtn(assembly,"精确移动","geometry/移动_小@3x.png",[hub]{hub->openAssemblyPlacement();},0,startColumn+1,false);
                auto* drag=addBtn(assembly,"移动与旋转","geometry/旋转_小@3x-2.png",[hub]{hub->openAssemblyPlacement(true);},1,startColumn+1,false);
                if(mate){
                    mate->setObjectName("mxCreateAssemblyMate");
                    mate->setToolTip("建立约束或临时吸附。可点选或拖放特征，自动以固定件为参考。");
                    installTrialEditMenu(mate,mainWindow,"assembly");
                }
                if(precise)precise->setToolTip("按世界、局部或基准坐标系移动多个零件，支持指定旋转中心");
                if(drag)drag->setToolTip("拖动视口中的轴或圆环，调整装配位置和方向");
                assembly->updateLayout();
                if(geometryPage)geometryPage->updateMenuGeometry();
            }
            if(auto* assembly=ribbonHost->addGroup("体定义","装配")) {
                installTrialEditMenu(addBtn(assembly,"装配配合","Motion/joint_revolute.svg",[mainWindow]{openAdvanced("assembly",mainWindow);},0,0),mainWindow,"assembly");
                addBtn(assembly,"装配基准","Motion/controlInput.png",[mainWindow]{openAdvanced("datum",mainWindow);},0,1,false);
                addBtn(assembly,"几何引用","Motion/sensor_distance.png",[mainWindow]{openAdvanced("references",mainWindow);},1,1,false);
                addBtn(assembly,"配合转运动副","Motion/joint_smart_assembly.svg",[mainWindow]{openAdvanced("mateJoints",mainWindow);},0,2,true);
                assembly->updateLayout();
            }
            if(auto* tires=ribbonHost->addGroup("体定义","轮胎模型")) {
                const bool enabled=hasVehicleCommands();
                if(auto* button=addBtn(tires,"轮胎模型","Motion/force_tire.png",[mainWindow]{openAdvanced("tire",mainWindow);},0,0,true,enabled)){
                    button->setToolTip(enabled?"新建简化轮胎或联合滑移轮胎。展开可编辑已有轮胎。":"未载入配套车辆模块。");
                    if(enabled)installTrialEditMenu(button,mainWindow,"tire");
                }
                tires->updateLayout();
            }
            if (auto* g = ribbonHost->addGroup("自动化","测量与时序编辑")) {
                auto undo=[mainWindow](bool redo) {
                    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    if(!vm || !undoTrialEdit(vm->getModelData(),redo))
                        MechMainWindow::mFramelessMessageBox::information(mainWindow,"编辑记录","没有可恢复的操作，或模型已在其他面板修改。");
                };
                addBtn(g, "撤销编辑", "Motion/controlInput.png", [undo]{undo(false);},0,0,false);
                addBtn(g, "重做编辑", "Motion/controlInput.png", [undo]{undo(true);},1,0,false);
                g->updateLayout();
            }
            if (auto* grpAutoParam = ribbonHost->addGroup(QStringLiteral("自动化"), QStringLiteral("参数化")))
            {
                addBtn(grpAutoParam, QStringLiteral("参数表"), "Motion/controlInput.png", [hub] { hub->openScriptAutomationPanel(1); }, 0, 0, true);
                addPlannedBtn(grpAutoParam, QStringLiteral("参数关联"), "Motion/controlInput.png", 0, 1, false);
                grpAutoParam->updateLayout();
            }
            if (auto* grpAutoBatch = ribbonHost->addGroup(QStringLiteral("自动化"), QStringLiteral("批量工况")))
            {
                addBtn(grpAutoBatch, QStringLiteral("批量求解"), "Motion/concurrent.png", [hub] { hub->openBatchScenarioPanel(0); }, 0, 0, true);
                addPlannedBtn(grpAutoBatch, QStringLiteral("任务队列"), "Motion/concurrent.png", 0, 1, false);
                addPlannedBtn(grpAutoBatch, QStringLiteral("并行运行"), "Motion/concurrent.png", 1, 1, false);
                grpAutoBatch->updateLayout();
            }
            addPlannedGroup(QStringLiteral("自动化"), QStringLiteral("联合仿真接口"), "Motion/electromechanicalCoupling.png",
                            {"导入模型交换 FMU", "导出协同仿真 FMU", "协同变量", "协同诊断"});

            // 按 MotionFeatureVisibilityConfig 中的显隐判断开关应用禁用规划功能显隐，并在左上角“视图”菜单挂载即时切换项
            const bool initialHideDisabled = shouldHideDisabledPlannedFeatures();
            applyPlannedFeatureVisibility(initialHideDisabled);

            // 整窗悬浮岛美化暂不启用（保留 MotionFloatingTheme 源码供后续专项规划）；
            // 「小迈」改为纯按需懒加载（启动零构造、零开销，点击自动化→小迈助手或按 F2 时创建）
            MotionXiaoMaiController::instance()->install(mainWindow);

            if (auto* ribbonWidget = dynamic_cast<QWidget*>(ribbonHost))
            {
                if (auto* viewBtn = ribbonWidget->findChild<QToolButton*>(QStringLiteral("ViewButton")))
                {
                    if (QMenu* vMenu = viewBtn->menu())
                    {
                        vMenu->addSeparator();
                        m_hideDisabledAction = vMenu->addAction(QStringLiteral("隐藏禁用规划功能"));
                        m_hideDisabledAction->setCheckable(true);
                        m_hideDisabledAction->setChecked(initialHideDisabled);
                        QObject::connect(m_hideDisabledAction, &QAction::toggled, this, [this](bool hide) {
                            setHideDisabledPlannedFeatures(hide);
                            applyPlannedFeatureVisibility(hide);
                        });
                    }
                }

                // 拦截隐式结构菜单页动态占位及“模型”页重名引发的后处理模式误切
                if (auto* tabBar = ribbonWidget->findChild<QTabBar*>(QStringLiteral("MenuTabBar")))
                {
                    tabBar->setUsesScrollButtons(true);
                    m_lastValidTab = QStringLiteral("主页");
                    QObject::connect(tabBar, &QTabBar::currentChanged, this, [this, tabBar](int idx) {
                        if (idx < 0 || idx >= tabBar->count())
                            return;
                        const QString t = tabBar->tabText(idx);
                        if (!isBlockedImplicitTab(t))
                            m_lastValidTab = t;
                    });
                    QObject::connect(MechCommon::mMechGlobalSignals::getInstance(),
                                     &MechCommon::mMechGlobalSignals::switchMenuBarWindow,
                                     this,
                                     [this, mainWindow, tabBar, ribbonHost](const QString& requested) {
                                         if (!isBlockedImplicitTab(requested))
                                             return;
                                         auto* curVm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                                         if (curVm && curVm->isPostModel())
                                             return;
                                         const QString fallback = m_lastValidTab.isEmpty() ? QStringLiteral("主页") : m_lastValidTab;
                                         if (auto* mw = qobject_cast<MechMainWindow::mMechMainWindow*>(mainWindow))
                                             mw->alignContextToActiveViewport();
                                         for (int i = tabBar->count() - 1; i >= 0; --i)
                                         {
                                             if (isBlockedImplicitTab(tabBar->tabText(i)))
                                                 tabBar->removeTab(i);
                                         }
                                         ribbonHost->switchToPage(fallback);
                                     });
                }
            }
        }

    private:
        QStringList buildFullPlannedTabOrder() const
        {
            QStringList tabs{QStringLiteral("主页"), QStringLiteral("几何")};
            tabs.append(m_managedMotionPages);
            tabs << QStringLiteral("显示") << QStringLiteral("选择");
            return tabs;
        }

        // 统一判断并执行未启用（禁用态）规划按钮、分组及纯规划页签的显隐切换
        void applyPlannedFeatureVisibility(bool hideDisabled)
        {
            if (!m_ribbonHost)
                return;

            if (m_hideDisabledAction && m_hideDisabledAction->isChecked() != hideDisabled)
            {
                m_hideDisabledAction->blockSignals(true);
                m_hideDisabledAction->setChecked(hideDisabled);
                m_hideDisabledAction->blockSignals(false);
            }

            for (auto& btn : m_plannedDisabledButtons)
            {
                if (btn)
                    btn->setVisible(!hideDisabled);
            }

            QStringList visibleMotionPages;
            for (const QString& pageName : m_managedMotionPages)
            {
                auto* page = m_ribbonHost->createRibbonPage(pageName);
                if (!page)
                    continue;
                MechMainWindow::mGroupWidget* lastVisGrp = nullptr;
                int visibleGroupCount = 0;
                for (auto* grp : page->groups())
                {
                    if (!grp)
                        continue;
                    bool hasVisibleBtn = false;
                    for (auto* b : grp->findChildren<QToolButton*>())
                    {
                        if (b && !b->isHidden())
                        {
                            hasVisibleBtn = true;
                            break;
                        }
                    }
                    grp->setVisible(hasVisibleBtn);
                    if (hasVisibleBtn)
                    {
                        grp->updateLayout();
                        grp->setDrawSeparator(true);
                        lastVisGrp = grp;
                        ++visibleGroupCount;
                    }
                }
                if (lastVisGrp)
                    lastVisGrp->setDrawSeparator(false);
                page->updateMenuGeometry();
                if (visibleGroupCount > 0)
                    visibleMotionPages << pageName;
            }

            QStringList targetResidentTabs{QStringLiteral("主页"), QStringLiteral("几何")};
            targetResidentTabs.append(visibleMotionPages);
            targetResidentTabs << QStringLiteral("显示") << QStringLiteral("选择");

            const QString curTab = m_ribbonHost->currentTabText();
            const QString landingTab = targetResidentTabs.contains(curTab) ? curTab : QStringLiteral("主页");
            m_ribbonHost->setPreResidentTabNames(targetResidentTabs, landingTab);
        }

        static bool isBlockedImplicitTab(const QString& tab)
        {
            static const QSet<QString> kBlocked{
                QStringLiteral("模型"),
                QStringLiteral("网格"),
                QStringLiteral("材料"),
                QStringLiteral("属性"),
                QStringLiteral("相互作用"),
                QStringLiteral("分析工况"),
                QStringLiteral("载荷"),
                QStringLiteral("边界"),
                QStringLiteral("NVH"),
                QStringLiteral("优化")
            };
            return kBlocked.contains(tab.trimmed());
        }

        void disableUnitSwitchingControls()
        {
            if (m_ribbonHost)
            {
                if (auto* homeCreate = m_ribbonHost->homeGroup(1))
                {
                    for (auto* btn : homeCreate->findChildren<QToolButton*>())
                    {
                        if (btn && btn->text().trimmed() == QStringLiteral("单位"))
                        {
                            if (QMenu* m = btn->menu())
                                m->setEnabled(false);
                            btn->setMenu(nullptr);
                            btn->setEnabled(false);
                            btn->setAttribute(Qt::WA_AlwaysShowToolTips, true);
                            btn->setToolTip(QStringLiteral("单位（多体模块当前暂不支持单位切换）"));
                        }
                    }
                }
            }

            if (m_mainWindow)
            {
                if (auto* statusUnitBtn = m_mainWindow->findChild<QToolButton*>(QStringLiteral("statusUnitButton")))
                {
                    if (m_statusUnitBtn != statusUnitBtn)
                    {
                        m_statusUnitBtn = statusUnitBtn;
                        statusUnitBtn->installEventFilter(this);
                    }
                    enforceStatusUnitButtonDisabled();
                }
            }
        }

        void enforceStatusUnitButtonDisabled()
        {
            if (!m_statusUnitBtn || m_syncingUnitBtnStyle)
                return;
            m_syncingUnitBtnStyle = true;
            if (QMenu* m = m_statusUnitBtn->menu())
                m->setEnabled(false);
            if (m_statusUnitBtn->menu() != nullptr)
                m_statusUnitBtn->setMenu(nullptr);
            if (m_statusUnitBtn->isEnabled())
                m_statusUnitBtn->setEnabled(false);
            m_statusUnitBtn->setAttribute(Qt::WA_AlwaysShowToolTips, true);
            m_statusUnitBtn->setToolTip(QStringLiteral("多体模块当前暂不支持单位切换"));

            const QString disabledRule = QStringLiteral(
                " QToolButton#statusUnitButton:disabled { color:%1; background:transparent; }")
                .arg(MxFunctions::UiPalette::disabledHex());
            const QString curQss = m_statusUnitBtn->styleSheet();
            if (!curQss.contains(QStringLiteral("QToolButton#statusUnitButton:disabled")))
            {
                m_statusUnitBtn->setStyleSheet(curQss + disabledRule);
                if (QStyle* st = m_statusUnitBtn->style())
                {
                    st->unpolish(m_statusUnitBtn);
                    st->polish(m_statusUnitBtn);
                }
                m_statusUnitBtn->update();
            }
            m_syncingUnitBtnStyle = false;
        }

        MotionTreeContributor* m_treeContributor = nullptr;
        QPointer<QMainWindow> m_mainWindow;
        MechMainWindow::IRibbonHost* m_ribbonHost = nullptr;
        QStringList m_managedMotionPages;
        QVector<QPointer<QToolButton>> m_plannedDisabledButtons;
        QPointer<QAction> m_hideDisabledAction;
        QPointer<QToolButton> m_statusUnitBtn;
        bool m_syncingUnitBtnStyle = false;
        QString m_lastValidTab;
    };
} // namespace MxMotionExt

extern "C" Q_DECL_EXPORT void mxRegisterWorkbenchExtension()
{
    static bool s_registered = false;
    if (s_registered)
        return;
    s_registered = true;

    initMotionQrcResources();

    // 多体部件的质量和柔体接口由运动模型诊断，几何部件无需结构截面。
    MechPreData::mDataStatusManager::setWorkbenchValidation(
        {MxFunctions::Physical_Part, MxFunctions::Physical_Property},
        [](QWidget* parent) { MxMotionExt::MotionSolverController::instance()->showDiagnosticsDialog(parent, -1, QString()); });

    static MxMotionExt::MotionTreeContributor s_treeContributor;
    static MxMotionExt::MotionWorkbenchModule s_module(&s_treeContributor);
    static MxMotionExt::MotionStreamParticipant s_streamParticipant;

    MechCommon::registerWorkbenchModule(&s_module);
    MechCommon::registerPreTreeContributor(&s_treeContributor);
    MechCommon::registerModelStreamParticipant(&s_streamParticipant);
    MechCommon::registerPanelUneditCallback([](bool clearPicked) {
        MxMotionExt::MotionPanelHub::instance()->uneditAll(clearPicked);
    });
}
